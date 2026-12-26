// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

// Cohavora Desktop DirectX 11 PrePass + 3-Pass Zero-Readback Video Effect Shaders (SM 5.0).
// Passes:
//   PrePass (PS_PrePass_SkinDown + PS_PrePass_SkinGuided): On-demand W/4xH/4 variance-guided
//                             low-frequency skin base + 640x360 async inference downsample.
//   Pass 1 (PS_Pass1_Beauty): YUV/RGBA decode + semantic/chroma joint skin mask
//                             + adaptive dual-frequency smoothing + under-eye/nasolabial shadow lift
//                             + soft-knee face backlight + whiten/rosiness/sharpen
//                             + conservative teeth whitening & subtle eye brightening
//                             + unified 2D Hald/Strip LUT (strict passthrough when no LUT bound).
//   Pass 2 (VS_MeshWarp + PS_Pass2_ReshapeWarp): 264-triangle 2D facial reshape mesh warp
//                             + quadratic radial eye enlargement, warping color & mask synchronously.
//   Pass 3 (PS_MaskTemporalEma + PS_KawaseDownBgPremul + PS_KawaseDown/Up + PS_Pass3_Composite + PS_RgbaToNv12_Y/UV):
//                             Temporal EMA mask stabilization + foreground-stripped normalized Dual-Kawase
//                             blur pyramid + luma-guided bilateral mask feathering + fail-closed privacy shield
//                             + virtual bg compositing + zero-readback GPU RGBA->NV12 encoding.

SamplerState g_linear_clamp : register(s0);
SamplerState g_point_clamp  : register(s1);

struct VSQuadOut {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

struct VSMeshIn {
    float2 dst_xy : POSITION;
    float2 src_uv : TEXCOORD0;
};

struct VSMeshOut {
    float4 pos    : SV_Position;
    float2 src_uv : TEXCOORD0;
    float2 dst_uv : TEXCOORD1;
};

VSQuadOut VS_Fullscreen(uint vid : SV_VertexID) {
    VSQuadOut o;
    float2 p = float2((vid << 1) & 2, vid & 2);
    o.uv  = p;
    o.pos = float4(p.x * 2.0f - 1.0f, 1.0f - p.y * 2.0f, 0.0f, 1.0f);
    return o;
}

VSMeshOut VS_MeshWarp(VSMeshIn input) {
    VSMeshOut o;
    o.pos    = float4(input.dst_xy.x * 2.0f - 1.0f, 1.0f - input.dst_xy.y * 2.0f, 0.0f, 1.0f);
    o.src_uv = input.src_uv;
    o.dst_uv = input.dst_xy;
    return o;
}

// -----------------------------------------------------------------------------
// Pass 1: Skin Beauty + Semantic Mask + Adaptive Dual-Freq + Backlight + LUT
// -----------------------------------------------------------------------------
cbuffer Pass1Params : register(b0) {
    float4 p1_yuv_row0;
    float4 p1_yuv_row1;
    float4 p1_yuv_row2;
    float4 p1_yuv_offset;
    float4 p1_beauty_params;    // x=smooth, y=whiten, z=rosiness, w=sharpen
    float4 p1_lut_params;       // x=lut_strength, y=lut_grid_size, z=has_lut, w=input_format (0=RGBA,1=NV12,2=I420)
    float4 p1_frame_size;       // x=width, y=height, z=1/width, w=1/height
    uint4  p1_meta_counts;      // x=active_faces (0..2), y=beauty_enabled, z=0, w=0
    float4 p1_adv_params;       // x=backlight, y=under_eye_scale, z=teeth_whiten, w=eye_brighten
    float4 p1_adapt_params;     // x=confidence_fade, y=backlight_lift, z=estimated_noise, w=has_semantic_mask
    float4 p1_extra_flags;      // x=has_skin_lowfreq, y=face_area_scale, z=0, w=0
    float4 p1_ellipses[12];     // xy=center, zw=radius_xy (aspect handled via trig/inv_r)
    float4 p1_ellipse_trig[12]; // x=cos(a), y=sin(a), z=inv_rx, w=inv_ry
};

Texture2D<float4> g_p1_plane0        : register(t0);
Texture2D<float4> g_p1_plane1        : register(t1);
Texture2D<float4> g_p1_plane2        : register(t2);
Texture2D<float4> g_p1_lut           : register(t3);
Texture2D<float4> g_p1_skin_lowfreq  : register(t4);
Texture2D<float4> g_p1_semantic_mask : register(t5);

float3 DecodeInputRgb(float2 uv) {
    int fmt = (int)p1_lut_params.w;
    float3 rgb = float3(0.0f, 0.0f, 0.0f);
    if (fmt == 0) {
        rgb = g_p1_plane0.SampleLevel(g_linear_clamp, uv, 0).rgb;
    } else {
        float3 yuv = float3(0.0f, 0.0f, 0.0f);
        yuv.x = g_p1_plane0.SampleLevel(g_linear_clamp, uv, 0).r;
        if (fmt == 1) {
            yuv.yz = g_p1_plane1.SampleLevel(g_linear_clamp, uv, 0).rg;
        } else {
            yuv.y = g_p1_plane1.SampleLevel(g_linear_clamp, uv, 0).r;
            yuv.z = g_p1_plane2.SampleLevel(g_linear_clamp, uv, 0).r;
        }
        yuv += p1_yuv_offset.xyz;
        rgb = float3(
            dot(p1_yuv_row0.xyz, yuv),
            dot(p1_yuv_row1.xyz, yuv),
            dot(p1_yuv_row2.xyz, yuv));
    }
    return saturate(rgb);
}

float ComputeFeatureProtection(float2 uv) {
    uint face_count = min(p1_meta_counts.x, 2u);
    float max_prot = 0.0f;
    [loop]
    for (uint f = 0u; f < face_count; ++f) {
        uint base_idx = f * 6u;
        [unroll]
        for (uint e = 0u; e < 6u; ++e) {
            float4 ell  = p1_ellipses[base_idx + e];
            float4 trig = p1_ellipse_trig[base_idx + e];
            if (trig.z <= 0.0f || trig.w <= 0.0f) {
                continue;
            }
            float2 d = uv - ell.xy;
            float lx =  d.x * trig.x + d.y * trig.y;
            float ly = -d.x * trig.y + d.y * trig.x;
            float q  = sqrt((lx * trig.z) * (lx * trig.z) + (ly * trig.w) * (ly * trig.w));
            float prot = 1.0f - smoothstep(0.65f, 1.18f, q);
            max_prot = max(max_prot, prot);
        }
    }
    return max_prot;
}

float ComputeMouthRegion(float2 uv) {
    uint face_count = min(p1_meta_counts.x, 2u);
    float max_m = 0.0f;
    [loop]
    for (uint f = 0u; f < face_count; ++f) {
        uint idx = f * 6u + 4u; // mouth slot
        float4 ell  = p1_ellipses[idx];
        float4 trig = p1_ellipse_trig[idx];
        if (trig.z <= 0.0f || trig.w <= 0.0f) {
            continue;
        }
        float2 d = uv - ell.xy;
        float lx =  d.x * trig.x + d.y * trig.y;
        float ly = -d.x * trig.y + d.y * trig.x;
        float q  = sqrt((lx * trig.z) * (lx * trig.z) + (ly * trig.w) * (ly * trig.w));
        max_m = max(max_m, 1.0f - smoothstep(0.95f, 1.85f, q));
    }
    return max_m;
}

float ComputeSkinProbability(float3 rgb) {
    // BT.601 Cb/Cr normalized in [0, 1] centered at 0.5
    float cb = 0.5f - 0.168736f * rgb.r - 0.331264f * rgb.g + 0.5f * rgb.b;
    float cr = 0.5f + 0.5f * rgb.r - 0.418688f * rgb.g - 0.081312f * rgb.b;
    float w_cb = smoothstep(70.0f / 255.0f, 82.0f / 255.0f, cb) *
                 (1.0f - smoothstep(125.0f / 255.0f, 136.0f / 255.0f, cb));
    float w_cr = smoothstep(128.0f / 255.0f, 138.0f / 255.0f, cr) *
                 (1.0f - smoothstep(182.0f / 255.0f, 198.0f / 255.0f, cr));
    return saturate(w_cb * w_cr);
}

float3 Sample2DLut(float3 rgb, float grid_size) {
    // Supports 512x512 Hald CLUT (grid=64, 8x8 tiles) or horizontal Nx1 strip (grid=16 or 32)
    float3 c = saturate(rgb);
    if (grid_size > 48.0f) {
        // 512x512 Hald CLUT (8x8 grid of 64x64 slices)
        float n = 64.0f;
        float b_slice = c.b * (n - 1.0f);
        float b0 = floor(b_slice);
        float b1 = min(n - 1.0f, b0 + 1.0f);
        float f  = b_slice - b0;

        float2 uv_in_tile = (c.rg * (n - 1.0f) + 0.5f) / 512.0f;
        float2 t0 = float2(fmod(b0, 8.0f), floor(b0 / 8.0f)) / 8.0f;
        float2 t1 = float2(fmod(b1, 8.0f), floor(b1 / 8.0f)) / 8.0f;

        float3 s0 = g_p1_lut.SampleLevel(g_linear_clamp, t0 + uv_in_tile, 0).rgb;
        float3 s1 = g_p1_lut.SampleLevel(g_linear_clamp, t1 + uv_in_tile, 0).rgb;
        return lerp(s0, s1, f);
    } else {
        // Horizontal strip LUT (e.g., 256x16 grid=16, or 1024x32 grid=32)
        float n = max(grid_size, 16.0f);
        float b_slice = c.b * (n - 1.0f);
        float b0 = floor(b_slice);
        float b1 = min(n - 1.0f, b0 + 1.0f);
        float f  = b_slice - b0;

        float tex_w = n * n;
        float u_off = (c.r * (n - 1.0f) + 0.5f) / tex_w;
        float v_coord = (c.g * (n - 1.0f) + 0.5f) / n;

        float3 s0 = g_p1_lut.SampleLevel(g_linear_clamp, float2(b0 / n + u_off, v_coord), 0).rgb;
        float3 s1 = g_p1_lut.SampleLevel(g_linear_clamp, float2(b1 / n + u_off, v_coord), 0).rgb;
        return lerp(s0, s1, f);
    }
}

float4 PS_DecodeInputRgb(VSQuadOut input) : SV_Target {
    return float4(DecodeInputRgb(input.uv), 1.0f);
}

// PrePass 1A: 4-tap anti-aliased downsample from raw YUV/RGBA input to W/2xH/2 or 640x360 RGBA8.
float4 PS_PrePass_SkinDown(VSQuadOut input) : SV_Target {
    float2 uv = input.uv;
    float2 hs = 0.5f * p1_frame_size.zw;
    float3 c0 = DecodeInputRgb(clamp(uv + float2(-hs.x, -hs.y), 0.0f, 1.0f));
    float3 c1 = DecodeInputRgb(clamp(uv + float2( hs.x, -hs.y), 0.0f, 1.0f));
    float3 c2 = DecodeInputRgb(clamp(uv + float2(-hs.x,  hs.y), 0.0f, 1.0f));
    float3 c3 = DecodeInputRgb(clamp(uv + float2( hs.x,  hs.y), 0.0f, 1.0f));
    return float4(0.25f * (c0 + c1 + c2 + c3), 1.0f);
}

float4 PS_Pass1_Beauty(VSQuadOut input) : SV_Target {
    float2 uv = input.uv;
    float3 orig = DecodeInputRgb(uv);

    bool beauty_on = (p1_meta_counts.y != 0u);
    float smooth_amt     = beauty_on ? p1_beauty_params.x : 0.0f;
    float whiten_amt     = beauty_on ? p1_beauty_params.y : 0.0f;
    float rosy_amt       = beauty_on ? p1_beauty_params.z : 0.0f;
    float sharp_amt      = beauty_on ? p1_beauty_params.w : 0.0f;
    float lut_amt        = beauty_on ? p1_lut_params.x    : 0.0f;
    float backlight_amt  = beauty_on ? p1_adv_params.x    : 0.0f;
    float under_eye_amt  = beauty_on ? p1_adv_params.y    : 0.0f;
    float teeth_amt      = beauty_on ? p1_adv_params.z    : 0.0f;
    float eye_bright_amt = beauty_on ? p1_adv_params.w    : 0.0f;

    if (smooth_amt <= 1e-4f && whiten_amt <= 1e-4f && rosy_amt <= 1e-4f &&
        sharp_amt <= 1e-4f && lut_amt <= 1e-4f && backlight_amt <= 1e-4f &&
        under_eye_amt <= 1e-4f && teeth_amt <= 1e-4f && eye_bright_amt <= 1e-4f) {
        return float4(orig, 1.0f);
    }

    float conf_fade       = saturate(p1_adapt_params.x);
    float backlight_lift  = saturate(p1_adapt_params.y);
    float est_noise       = saturate(p1_adapt_params.z);
    bool  has_sem         = (p1_adapt_params.w > 0.5f);
    bool  has_lowfreq     = (p1_extra_flags.x > 0.5f);
    float face_area_scale = clamp(p1_extra_flags.y, 0.25f, 1.0f);

    float4 sem = has_sem
        ? g_p1_semantic_mask.SampleLevel(g_linear_clamp, uv, 0)
        : float4(0.0f, 0.0f, 0.0f, 0.0f);
    float3 low_freq = has_lowfreq
        ? g_p1_skin_lowfreq.SampleLevel(g_linear_clamp, uv, 0).rgb
        : orig;
    float3 mask_rgb = has_lowfreq ? low_freq : orig;
    float mask_luma = dot(mask_rgb, float3(0.299f, 0.587f, 0.114f));
    float feat_prot = ComputeFeatureProtection(uv);
    float mouth_region = ComputeMouthRegion(uv);
    float skin_prob = ComputeSkinProbability(mask_rgb);

    // Joint semantic + chroma skin mask: evaluate chroma/lip/hair guards on denoised mask_rgb and
    // gate lip_guard strictly inside mouth_region so dim noisy cheeks never flicker magenta dots.
    float orig_luma = dot(orig, float3(0.299f, 0.587f, 0.114f));
    float skin_mask = has_sem
        ? (sem.r * (0.06f + 0.94f * skin_prob) * (1.0f - 0.95f * feat_prot) * conf_fade)
        : (skin_prob * (1.0f - 0.92f * feat_prot));
    float mask_cb = 0.5f - 0.168736f * mask_rgb.r - 0.331264f * mask_rgb.g + 0.5f * mask_rgb.b;
    float mask_cr = 0.5f + 0.5f * mask_rgb.r - 0.418688f * mask_rgb.g - 0.081312f * mask_rgb.b;
    float lip_score = (mask_rgb.r - mask_rgb.g) - 1.3f * max(0.0f, mask_rgb.g - mask_rgb.b);
    float lip_guard = 1.0f - 0.85f * mouth_region * smoothstep(0.145f, 0.225f, lip_score);
    float orig_cb = 0.5f - 0.168736f * orig.r - 0.331264f * orig.g + 0.5f * orig.b;
    float orig_cr = 0.5f + 0.5f * orig.r - 0.418688f * orig.g - 0.081312f * orig.b;
    float dark_achrom = (1.0f - smoothstep(0.18f, 0.36f, orig_luma)) *
                        (1.0f - smoothstep(0.08f, 0.15f, orig_cr - orig_cb));
    float near_black = 1.0f - smoothstep(0.10f, 0.21f, orig_luma);
    float dark_hair_guard = max(dark_achrom, near_black);
    float tone_skin_mask = has_sem
        ? (sem.r * (0.08f + 0.92f * skin_prob) * lip_guard * (1.0f - 0.78f * dark_hair_guard) * conf_fade)
        : (skin_prob * lip_guard * (1.0f - 0.78f * dark_hair_guard));

    float3 result = orig;
    float3 small_blur = orig;
    float3 blur4 = orig;
    bool has_blur4 = false;
    float2 px = p1_frame_size.zw;

    // 1. Adaptive dual-frequency skin smoothing + micro-detail preservation
    if (smooth_amt > 1e-4f || sharp_amt > 1e-4f) {
        static const float2 kInnerOffsets[4] = {
            float2(0.0f, -1.25f), float2(-1.25f, 0.0f),
            float2(1.25f,  0.0f), float2(0.0f,  1.25f)
        };
        static const float2 kDiagOffsets[4] = {
            float2(-2.0f, -2.0f), float2(2.0f, -2.0f),
            float2(-2.0f,  2.0f), float2(2.0f,  2.0f)
        };
        float low_light = 1.0f - smoothstep(0.12f, 0.45f, mask_luma);
        float noise_suppress = saturate(
            est_noise * 0.85f + low_light * est_noise * 0.35f + low_light * 0.08f);
        float hi_noise = smoothstep(0.26f, 0.40f, noise_suppress);
        float smooth_curve = lerp(smooth_amt * (0.48f + 0.52f * smooth_amt * smooth_amt), smooth_amt, hi_noise);
        float eff_smooth = smooth_curve * face_area_scale;
        float3 sum_bilat = orig;
        float w_sum = 1.0f;
        float3 sum_blur4 = float3(0.0f, 0.0f, 0.0f);
        float grad_sum = 0.0f;
        float inv_sigma2 = 1.0f / max(0.004f, 0.018f + 0.055f * eff_smooth + 0.025f * est_noise);
        float step_scale = 1.0f + 0.65f * eff_smooth;

        [unroll]
        for (int i = 0; i < 4; ++i) {
            float3 s = DecodeInputRgb(clamp(uv + kInnerOffsets[i] * px * step_scale, 0.0f, 1.0f));
            float3 d = s - orig;
            float w = exp(-dot(d, d) * inv_sigma2);
            sum_bilat += s * w;
            w_sum += w;
            sum_blur4 += s;
            float s_luma = dot(s, float3(0.299f, 0.587f, 0.114f));
            grad_sum += abs(s_luma - orig_luma);
        }
        [unroll]
        for (int j = 0; j < 4; ++j) {
            float3 s = DecodeInputRgb(clamp(uv + kDiagOffsets[j] * px * step_scale, 0.0f, 1.0f));
            float3 d = s - orig;
            float w = 0.75f * exp(-dot(d, d) * inv_sigma2);
            sum_bilat += s * w;
            w_sum += w;
        }
        small_blur = sum_bilat / w_sum;
        blur4 = sum_blur4 * 0.25f;
        has_blur4 = true;

        if (smooth_amt > 1e-4f) {
            float local_grad = grad_sum * 0.25f;
            // Noise-floor-aware protection for dark high-gradient structures (beard, brows, lashes).
            // Never attenuate tone_skin_mask with high-frequency pixel gradient (avoids dark noise holes).
            float dark_factor = max(
                (1.0f - smoothstep(0.18f, 0.48f, orig_luma)) *
                (1.0f - smoothstep(0.13f, 0.19f, orig_cr - orig_cb)),
                1.0f - smoothstep(0.12f, 0.23f, orig_luma));
            float grad_factor = smoothstep(0.022f, 0.10f, local_grad);
            float hair_prot = max(dark_factor * grad_factor, dark_hair_guard * 0.85f);
            float local_smooth = min(eff_smooth * skin_mask * (1.0f - 0.92f * hair_prot), 0.74f);

            float hf_clamp = lerp(0.065f, 0.018f, noise_suppress);
            float chroma_strip = saturate(local_smooth * (1.15f + 0.50f * noise_suppress));

            float3 raw_hf = orig - small_blur;
            float hf_y = clamp(dot(raw_hf, float3(0.299f, 0.587f, 0.114f)), -hf_clamp, hf_clamp);
            float3 high_freq = lerp(raw_hf, float3(hf_y, hf_y, hf_y), chroma_strip);
            float3 lf = has_lowfreq ? low_freq : small_blur;
            float3 raw_mf = small_blur - lf;
            float mf_y = dot(raw_mf, float3(0.299f, 0.587f, 0.114f));
            float3 mid_freq = lerp(raw_mf, float3(mf_y, mf_y, mf_y), saturate(local_smooth * (0.75f + 0.35f * noise_suppress)));

            float blemish_keep = 1.0f - local_smooth * 0.70f;
            float max_hf_retain = lerp(0.68f, 0.22f, noise_suppress);
            float texture_keep = lerp(1.0f, max_hf_retain, local_smooth);

            float3 base = lf + mid_freq * blemish_keep + high_freq * texture_keep;
            result = saturate(base);
        }

        if (sharp_amt > 1e-4f) {
            float raw_detail_y = dot(orig - blur4, float3(0.299f, 0.587f, 0.114f));
            float sharp_noise = saturate((est_noise - 0.22f) / 0.55f) * (1.0f - feat_prot);
            float sharp_clamp = lerp(0.16f, 0.022f, sharp_noise);
            float detail_y = clamp(raw_detail_y, -sharp_clamp, sharp_clamp);
            float sharp_mask = has_sem
                ? saturate(max(sem.r * 0.55f, feat_prot) * conf_fade)
                : saturate(max(skin_prob * 0.45f, feat_prot));
            float noise_sharp_damp = lerp(1.0f, 0.35f, saturate(est_noise * (1.0f - feat_prot)));
            float detail_gain = sharp_amt * (0.45f + 0.35f * feat_prot) * sharp_mask * noise_sharp_damp;
            result = saturate(result + detail_y * detail_gain);
        }
    }

    // 2. Under-eye tear-trough & nasolabial shadow softening (unilateral dark lift + warm shadow fill)
    if (under_eye_amt > 1e-4f && has_sem && sem.g > 0.01f) {
        float3 lf_ref = has_lowfreq ? low_freq : small_blur;
        float low_luma = dot(lf_ref, float3(0.299f, 0.587f, 0.114f));
        float cur_luma = dot(result, float3(0.299f, 0.587f, 0.114f));
        float ue_w = sem.g * (0.45f + 0.55f * under_eye_amt) * conf_fade * (1.0f - 0.75f * feat_prot);
        float deficit = max(0.0f, low_luma - cur_luma);
        float fill_w = clamp(ue_w * (0.45f + 2.4f * deficit), 0.0f, 0.78f);
        float3 ref_blend = lerp(result, max(result, lf_ref), fill_w);
        float dark_w = smoothstep(0.05f, 0.18f, cur_luma) * smoothstep(0.04f, 0.60f, 1.0f - cur_luma);
        float3 warm_fill = float3(0.062f, 0.052f, 0.038f) * (ue_w * dark_w * (0.55f + 1.8f * deficit));
        result = saturate(max(result, ref_blend) + warm_fill);
    }

    // 3. Soft-knee hue-preserving face backlight exposure compensation (no global white-point drop, preserves dark pupils)
    float auto_bl = (has_sem && (smooth_amt > 1e-4f || whiten_amt > 1e-4f))
        ? saturate((backlight_lift - 0.04f) * 2.2f) * 0.55f
        : 0.0f;
    if (backlight_amt > 1e-4f || auto_bl > 1e-4f) {
        float eff_bl = max(backlight_amt * (0.58f + 0.42f * backlight_lift), auto_bl);
        float cur_luma = dot(result, float3(0.299f, 0.587f, 0.114f));
        float shadow_w = (1.0f - smoothstep(0.42f, 0.78f, cur_luma)) *
                         smoothstep(0.08f, 0.22f, cur_luma);
        float gain = 1.0f + eff_bl * tone_skin_mask * 0.72f * shadow_w;
        float lift_blend = saturate((gain - 1.0f) * 3.0f);
        float3 lifted = result * gain;
        float max_ch = max(lifted.r, max(lifted.g, lifted.b));
        float3 soft_knee = lifted / (1.0f + max(float3(0.0f, 0.0f, 0.0f), lifted - 0.88f) * 1.15f);
        result = saturate(lerp(lifted, soft_knee, smoothstep(0.85f, 1.05f, max_ch) * lift_blend));
    }

    // 4. Whitening (tone-mapped luminance lift anchored at blacks & highlights)
    if (whiten_amt > 1e-4f) {
        float w_eff = saturate(whiten_amt) / (1.0f + 0.15f * saturate(whiten_amt));
        float cur_y = dot(result, float3(0.299f, 0.587f, 0.114f));
        float dark_anchor = smoothstep(0.06f, 0.20f, cur_y);
        float hi_guard = 1.0f - smoothstep(0.68f, 0.90f, cur_y);
        float w_weight = w_eff * tone_skin_mask * dark_anchor * hi_guard;
        float luma_lift = w_weight * 0.190f * (1.0f - cur_y) * (0.38f + 0.62f * cur_y);
        float3 chroma_lift = w_weight * 0.048f * (1.0f - result) * (0.35f + 0.65f * result);
        float3 gain_dir = (result / max(cur_y, 0.08f)) * 0.60f + 0.40f;
        float3 lifted = result + luma_lift * gain_dir + chroma_lift;
        result = saturate(lifted);
    }

    // 5. Rosiness (subtle warm cheek/skin blush)
    if (rosy_amt > 1e-4f) {
        float r_weight = rosy_amt * tone_skin_mask;
        result.r = saturate(result.r + r_weight * 0.120f * (1.0f - result.r * 0.5f));
        result.g = saturate(result.g - r_weight * 0.015f);
        result.b = saturate(result.b - r_weight * 0.028f);
        float lip_sel = saturate((1.0f - lip_guard) / 0.85f);
        float face_gate = has_sem ? saturate(max(sem.r, feat_prot) * conf_fade) : 1.0f;
        float lip_y = dot(result, float3(0.299f, 0.587f, 0.114f));
        float lip_v = rosy_amt * lip_sel * face_gate * smoothstep(0.14f, 0.32f, lip_y);
        result.r = saturate(result.r + lip_v * 0.055f * (1.0f - result.r * 0.5f));
        result.g = saturate(result.g + lip_v * 0.004f);
        result.b = saturate(result.b - lip_v * 0.024f);
    }

    // 6. Unified 2D Hald/Strip LUT (applied BEFORE teeth/eye brightening so warm LUTs never yellow teeth)
    if (lut_amt > 1e-4f && p1_lut_params.z > 0.5f) {
        float3 graded = Sample2DLut(result, p1_lut_params.y);
        float lut_w = has_sem
            ? lut_amt * lerp(0.30f, 1.0f, saturate(max(sem.r, feat_prot) * conf_fade))
            : lut_amt;
        lut_w *= (0.30f + 0.70f * lip_guard);
        result = lerp(result, graded, lut_w);
    }

    // 7. Conservative teeth de-yellowing & brightening (post-LUT; gated against dark mouth / red tongue)
    if (teeth_amt > 1e-4f && has_sem && sem.b > 0.05f) {
        float cur_luma = dot(result, float3(0.299f, 0.587f, 0.114f));
        float rb_diff = result.r - result.b;
        if (cur_luma > 0.25f && rb_diff < 0.34f) {
            float luma_gate = smoothstep(0.25f, 0.42f, cur_luma);
            float red_gate = 1.0f - smoothstep(0.20f, 0.34f, rb_diff);
            float t_w = sem.b * (0.40f + 0.60f * teeth_amt) * conf_fade * luma_gate * red_gate;
            float3 neutral = float3(cur_luma, cur_luma, cur_luma);
            float3 deyellow = lerp(result, neutral, t_w * 0.65f);
            deyellow.b = saturate(deyellow.b + t_w * 0.075f * (1.0f - deyellow.b));
            result = saturate(deyellow + t_w * 0.175f * (1.0f - deyellow));
        }
    }

    // 8. Subtle eye brightening (post-LUT; iris micro-contrast + sclera clarity + catchlight)
    if (eye_bright_amt > 1e-4f && has_sem && sem.a > 0.02f) {
        float3 eye_blur = blur4;
        if (!has_blur4) {
            float3 e0 = DecodeInputRgb(clamp(uv + float2(0.0f, -1.25f) * px, 0.0f, 1.0f));
            float3 e1 = DecodeInputRgb(clamp(uv + float2(-1.25f, 0.0f) * px, 0.0f, 1.0f));
            float3 e2 = DecodeInputRgb(clamp(uv + float2( 1.25f, 0.0f) * px, 0.0f, 1.0f));
            float3 e3 = DecodeInputRgb(clamp(uv + float2(0.0f,  1.25f) * px, 0.0f, 1.0f));
            eye_blur = 0.25f * (e0 + e1 + e2 + e3);
        }
        float e_w = sem.a * (0.40f + 0.60f * eye_bright_amt) * conf_fade;
        float3 eye_detail = orig - eye_blur;
        float3 brightened = saturate(result + eye_detail * (e_w * 0.90f));
        float e_luma = dot(brightened, float3(0.299f, 0.587f, 0.114f));
        float max_c = max(brightened.r, max(brightened.g, brightened.b));
        float min_c = min(brightened.r, min(brightened.g, brightened.b));
        float sat = (max_c > 1e-4f) ? ((max_c - min_c) / max_c) : 0.0f;
        float sclera_w = smoothstep(0.38f, 0.65f, e_luma) * (1.0f - smoothstep(0.18f, 0.40f, sat));
        brightened = lerp(brightened, float3(e_luma, e_luma, e_luma), e_w * sclera_w * 0.36f);
        brightened += (e_w * sclera_w * 0.125f) * (1.0f - brightened);
        float catchlight = smoothstep(0.55f, 0.88f, e_luma);
        brightened += (e_w * catchlight * 0.14f) * (1.0f - brightened);
        float3 contrasted = (brightened - 0.5f) * (1.0f + e_w * 0.24f) + 0.5f;
        result = saturate(lerp(brightened, contrasted, 0.55f));
    }

    return float4(saturate(result), 1.0f);
}

// -----------------------------------------------------------------------------
// Pass 2: 264-Triangle Facial Reshape Mesh + Quadratic Radial Eye Enlargement
// Outputs MRT0 = RGBA8 warped frame, MRT1 = R8 synchronously warped mask.
// -----------------------------------------------------------------------------
cbuffer Pass2Params : register(b0) {
    float4 p2_eye_warps[4]; // Up to 2 faces x 2 eyes: xy=center, z=radius, w=strength
    float4 p2_frame_info;   // x=height/width aspect, y=has_mask, z=0, w=0
};

Texture2D<float4> g_p2_color : register(t0);
Texture2D<float>  g_p2_mask  : register(t1);

struct PS2Out {
    float4 color : SV_Target0;
    float  mask  : SV_Target1;
};

float2 ApplyEyeRadialOffset(float2 dst_uv, float4 warp, float aspect_h_over_w) {
    float radius   = warp.z;
    float strength = warp.w;
    if (radius <= 1e-5f || strength <= 1e-5f) {
        return float2(0.0f, 0.0f);
    }
    float2 d = dst_uv - warp.xy;
    float2 d_iso = float2(d.x, d.y * aspect_h_over_w);
    float dist = length(d_iso);
    if (dist >= radius) {
        return float2(0.0f, 0.0f);
    }
    float rn = dist / radius;
    float t  = 1.0f - rn * rn;
    float factor = -strength * t * t;
    return d * factor;
}

PS2Out PS_Pass2_ReshapeWarp(VSMeshOut input) {
    float2 uv = input.src_uv;
    float aspect_hw = max(0.1f, p2_frame_info.x);
    [unroll]
    for (int i = 0; i < 4; ++i) {
        uv += ApplyEyeRadialOffset(input.dst_uv, p2_eye_warps[i], aspect_hw);
    }
    uv = clamp(uv, 0.0f, 1.0f);

    PS2Out o;
    o.color = g_p2_color.SampleLevel(g_linear_clamp, uv, 0);
    o.mask  = (p2_frame_info.y > 0.5f) ? g_p2_mask.SampleLevel(g_linear_clamp, uv, 0) : 1.0f;
    return o;
}

// -----------------------------------------------------------------------------
// Pass 3A: Mask Temporal EMA Stabilization + Dual-Kawase Downsample / Upsample
// -----------------------------------------------------------------------------
cbuffer KawaseParams : register(b0) {
    float4 k_params; // x=1/dst_w, y=1/dst_h, z=offset_scale, w=has_prev_mask
};

Texture2D<float4> g_k_src0 : register(t0);
Texture2D<float>  g_k_prev : register(t1);

float PS_MaskTemporalEma(VSQuadOut input) : SV_Target {
    float cur = g_k_src0.SampleLevel(g_linear_clamp, input.uv, 0).r;
    if (k_params.w < 0.5f) {
        return cur;
    }
    float prev = g_k_prev.SampleLevel(g_linear_clamp, input.uv, 0).r;
    float diff = abs(cur - prev);
    // Motion-adaptive EMA: fast response on motion, heavy temporal smoothing on static edges.
    float alpha = clamp(0.28f + 2.4f * diff, 0.28f, 0.96f);
    return lerp(prev, cur, alpha);
}

// PrePass 1B: 9-tap variance-preserving self-guided filter at W/4xH/4 for skin low-frequency base.
float4 PS_PrePass_SkinGuided(VSQuadOut input) : SV_Target {
    float2 uv = input.uv;
    float2 step_uv = k_params.xy * max(k_params.w, 1.0f);
    float eps = max(k_params.z, 0.002f);

    float3 center = g_k_src0.SampleLevel(g_linear_clamp, uv, 0).rgb;
    float3 mean_rgb = float3(0.0f, 0.0f, 0.0f);
    float3 mean_sq  = float3(0.0f, 0.0f, 0.0f);

    [unroll]
    for (int dy = -1; dy <= 1; ++dy) {
        [unroll]
        for (int dx = -1; dx <= 1; ++dx) {
            float w = (dx == 0 && dy == 0) ? 0.25f : ((dx == 0 || dy == 0) ? 0.125f : 0.0625f);
            float2 suv = clamp(uv + float2((float)dx, (float)dy) * step_uv, 0.0f, 1.0f);
            float3 s = g_k_src0.SampleLevel(g_linear_clamp, suv, 0).rgb;
            mean_rgb += s * w;
            mean_sq  += (s * s) * w;
        }
    }

    float3 var_rgb = max(float3(0.0f, 0.0f, 0.0f), mean_sq - mean_rgb * mean_rgb);
    float var_luma = dot(var_rgb, float3(0.299f, 0.587f, 0.114f));
    float3 eff_var = max(var_rgb, float3(var_luma, var_luma, var_luma));
    float3 a = eff_var / (eff_var + eps);
    float3 guided = lerp(mean_rgb, center, a);
    return float4(saturate(guided), 1.0f);
}

float4 SampleBgPremul(float2 uv) {
    float3 rgb = g_k_src0.SampleLevel(g_linear_clamp, uv, 0).rgb;
    float fg_m = g_k_prev.SampleLevel(g_linear_clamp, uv, 0);
    float bg_w = 1.0f - smoothstep(0.02f, 0.20f, fg_m);
    return float4(rgb * bg_w, bg_w);
}

// First-level background-premultiplied Kawase downsample to eliminate foreground halo bleeding.
float4 PS_KawaseDownBgPremul(VSQuadOut input) : SV_Target {
    float2 uv = input.uv;
    float2 hp = k_params.xy * k_params.z;
    float4 sum = SampleBgPremul(uv) * 4.0f;
    sum += SampleBgPremul(clamp(uv + float2(-hp.x, -hp.y), 0.0f, 1.0f));
    sum += SampleBgPremul(clamp(uv + float2( hp.x, -hp.y), 0.0f, 1.0f));
    sum += SampleBgPremul(clamp(uv + float2(-hp.x,  hp.y), 0.0f, 1.0f));
    sum += SampleBgPremul(clamp(uv + float2( hp.x,  hp.y), 0.0f, 1.0f));
    return sum * 0.125f;
}

float4 PS_KawaseDown(VSQuadOut input) : SV_Target {
    float2 uv = input.uv;
    float2 hp = k_params.xy * k_params.z;
    float4 sum = g_k_src0.SampleLevel(g_linear_clamp, uv, 0) * 4.0f;
    sum += g_k_src0.SampleLevel(g_linear_clamp, uv + float2(-hp.x, -hp.y), 0);
    sum += g_k_src0.SampleLevel(g_linear_clamp, uv + float2( hp.x, -hp.y), 0);
    sum += g_k_src0.SampleLevel(g_linear_clamp, uv + float2(-hp.x,  hp.y), 0);
    sum += g_k_src0.SampleLevel(g_linear_clamp, uv + float2( hp.x,  hp.y), 0);
    return sum * 0.125f;
}

float4 PS_KawaseUp(VSQuadOut input) : SV_Target {
    float2 uv = input.uv;
    float2 hp = k_params.xy * k_params.z;
    float4 sum = 0.0f;
    sum += g_k_src0.SampleLevel(g_linear_clamp, uv + float2(-hp.x * 2.0f, 0.0f), 0);
    sum += g_k_src0.SampleLevel(g_linear_clamp, uv + float2(-hp.x,  hp.y), 0) * 2.0f;
    sum += g_k_src0.SampleLevel(g_linear_clamp, uv + float2( 0.0f,  hp.y * 2.0f), 0);
    sum += g_k_src0.SampleLevel(g_linear_clamp, uv + float2( hp.x,  hp.y), 0) * 2.0f;
    sum += g_k_src0.SampleLevel(g_linear_clamp, uv + float2( hp.x * 2.0f, 0.0f), 0);
    sum += g_k_src0.SampleLevel(g_linear_clamp, uv + float2( hp.x, -hp.y), 0) * 2.0f;
    sum += g_k_src0.SampleLevel(g_linear_clamp, uv + float2( 0.0f, -hp.y * 2.0f), 0);
    sum += g_k_src0.SampleLevel(g_linear_clamp, uv + float2(-hp.x, -hp.y), 0) * 2.0f;
    return sum / 12.0f;
}

// -----------------------------------------------------------------------------
// Pass 3B: Guided Bilateral Feathering + Virtual Background Compositing
// -----------------------------------------------------------------------------
cbuffer Pass3Params : register(b0) {
    float4 p3_bg_params;     // x=mode (0=off,1=blur,2=image,3=plugin), y=blur_strength, z=edge_feather, w=has_mask
    float4 p3_tex_info;      // x=frame_w, y=frame_h, z=mask_w, w=mask_h
    float4 p3_bg_uv_xform;   // x=scale_x, y=scale_y, z=offset_x, w=offset_y (aspect cover)
    float4 p3_flags;         // x=has_bg_image, y=has_pre_guided_mask, z=privacy_shield, w=blur_premul_bg
};

Texture2D<float4> g_p3_fg       : register(t0);
Texture2D<float>  g_p3_mask     : register(t1);
Texture2D<float4> g_p3_blur     : register(t2);
Texture2D<float4> g_p3_bg_image : register(t3);

float GuidedBilateralMask(float2 uv, float3 fg_rgb) {
    if (p3_bg_params.w < 0.5f) {
        return 1.0f;
    }
    float center_luma = dot(fg_rgb, float3(0.299f, 0.587f, 0.114f));
    float2 mask_step = 1.0f / max(p3_tex_info.zw, float2(64.0f, 64.0f));

    float sum_w = 0.0f;
    float sum_m = 0.0f;
    const float inv_sigma_luma2 = 1.0f / 0.020f;

    [unroll]
    for (int dy = -1; dy <= 1; ++dy) {
        [unroll]
        for (int dx = -1; dx <= 1; ++dx) {
            float2 off = float2((float)dx, (float)dy) * mask_step;
            float2 sample_uv = clamp(uv + off, 0.0f, 1.0f);
            float m = g_p3_mask.SampleLevel(g_linear_clamp, sample_uv, 0);
            float3 n_rgb = g_p3_fg.SampleLevel(g_linear_clamp, sample_uv, 0).rgb;
            float n_luma = dot(n_rgb, float3(0.299f, 0.587f, 0.114f));
            float dl = n_luma - center_luma;
            float w_spatial = (dx == 0 && dy == 0) ? 0.25f : ((dx == 0 || dy == 0) ? 0.125f : 0.0625f);
            float w = w_spatial * exp(-dl * dl * inv_sigma_luma2);
            sum_m += m * w;
            sum_w += w;
        }
    }
    float guided = (sum_w > 1e-5f) ? (sum_m / sum_w) : g_p3_mask.SampleLevel(g_linear_clamp, uv, 0);
    float ef = saturate(p3_bg_params.z);
    float lo = lerp(0.46f, 0.28f, ef);
    float hi = lerp(0.66f, 0.94f, ef);
    return smoothstep(lo, hi, guided);
}

float4 PS_Pass3_Composite(VSQuadOut input) : SV_Target {
    float2 uv = input.uv;
    float3 fg = g_p3_fg.SampleLevel(g_linear_clamp, uv, 0).rgb;
    int mode = (int)p3_bg_params.x;

    if (mode != 1 && mode != 2) {
        return float4(fg, 1.0f);
    }

    bool has_mask = (p3_bg_params.w > 0.5f);
    bool privacy_shield = (p3_flags.z > 0.5f);

    float alpha = 1.0f;
    if (privacy_shield && !has_mask) {
        alpha = 0.0f;
    } else if (p3_flags.y > 0.5f && has_mask) {
        alpha = g_p3_mask.SampleLevel(g_linear_clamp, uv, 0);
    } else {
        alpha = GuidedBilateralMask(uv, fg);
    }

    float3 bg = fg;
    if (mode == 1) {
        float4 blur_s = g_p3_blur.SampleLevel(g_linear_clamp, uv, 0);
        float3 blurred = blur_s.rgb;
        if (p3_flags.w > 0.5f) {
            float3 unpremul = saturate(blur_s.rgb / max(0.02f, blur_s.a));
            blurred = lerp(fg, unpremul, smoothstep(0.005f, 0.04f, blur_s.a));
        }
        float eff_blur = (privacy_shield && !has_mask) ? 1.0f : saturate(p3_bg_params.y);
        bg = lerp(fg, blurred, eff_blur);
    } else if (mode == 2) {
        if (p3_flags.x > 0.5f) {
            float2 bg_uv = uv * p3_bg_uv_xform.xy + p3_bg_uv_xform.zw;
            bg = g_p3_bg_image.SampleLevel(g_linear_clamp, clamp(bg_uv, 0.0f, 1.0f), 0).rgb;
        } else {
            float4 blur_s = g_p3_blur.SampleLevel(g_linear_clamp, uv, 0);
            float3 blurred = blur_s.rgb;
            if (p3_flags.w > 0.5f) {
                float3 unpremul = saturate(blur_s.rgb / max(0.02f, blur_s.a));
                blurred = lerp(fg, unpremul, smoothstep(0.005f, 0.04f, blur_s.a));
            }
            bg = blurred;
        }
    }
    // 8-tap Color-Line Despill along hair/edge alpha band
    float3 fg_clean = fg;
    if (has_mask && alpha > 0.02f && alpha < 0.992f) {
        float px_scale = max(1.0f, p3_tex_info.y / 720.0f);
        float2 fg_px = px_scale / max(p3_tex_info.xy, float2(64.0f, 64.0f));
        static const float2 kDecontamOffs[8] = {
            float2(-4.0f,  0.0f), float2( 4.0f,  0.0f),
            float2( 0.0f, -4.0f), float2( 0.0f,  4.0f),
            float2(-5.6f, -5.6f), float2( 5.6f, -5.6f),
            float2(-5.6f,  5.6f), float2( 5.6f,  5.6f)
        };
        float3 s_rgbs[8];
        float s_ms[8];
        float3 b_sum = float3(0.0f, 0.0f, 0.0f);
        float b_w = 0.0f;
        [unroll]
        for (int i = 0; i < 8; ++i) {
            float2 s_uv = clamp(uv + kDecontamOffs[i] * fg_px, 0.0f, 1.0f);
            s_ms[i] = g_p3_mask.SampleLevel(g_linear_clamp, s_uv, 0);
            s_rgbs[i] = g_p3_fg.SampleLevel(g_linear_clamp, s_uv, 0).rgb;
            float bw = 1.0f - smoothstep(0.02f, 0.18f, s_ms[i]);
            b_sum += s_rgbs[i] * bw;
            b_w += bw;
        }
        float3 b_mean = (b_w > 0.15f) ? (b_sum / b_w) : float3(0.0f, 0.0f, 0.0f);
        float3 f_sum = float3(0.0f, 0.0f, 0.0f);
        float f_w = 0.0f;
        [unroll]
        for (int j = 0; j < 8; ++j) {
            float bg_sep = (b_w > 0.15f)
                ? smoothstep(0.08f, 0.24f, length(s_rgbs[j] - b_mean))
                : 1.0f;
            float fw = smoothstep(0.72f, 0.95f, s_ms[j]) * bg_sep;
            f_sum += s_rgbs[j] * fw;
            f_w += fw;
        }
        if (f_w > 0.15f) {
            float3 f_mean = f_sum / f_w;
            if (b_w > 0.15f) {
                float3 f_unmix = saturate((fg - (1.0f - alpha) * b_mean) / max(alpha, 0.22f));
                float3 despill_target = lerp(f_mean, f_unmix, smoothstep(0.15f, 0.55f, alpha));
                float decontam_mix = (1.0f - smoothstep(0.32f, 0.96f, alpha)) * 0.84f;
                float fg_y = dot(fg, float3(0.299f, 0.587f, 0.114f));
                float fm_y = dot(f_mean, float3(0.299f, 0.587f, 0.114f));
                float bm_y = dot(b_mean, float3(0.299f, 0.587f, 0.114f));
                float backlit_rim = smoothstep(0.18f, 0.38f, bm_y - fm_y) *
                                    smoothstep(0.04f, 0.16f, fg_y - fm_y) *
                                    (1.0f - smoothstep(0.18f, 0.42f, fm_y));
                float rim_mix = max(decontam_mix, backlit_rim * (1.0f - smoothstep(0.88f, 0.992f, alpha)) * 0.78f);
                float3 clean_target = lerp(despill_target, f_mean, backlit_rim * 0.75f);
                fg_clean = lerp(fg, clean_target, rim_mix);
            } else {
                float decontam_mix = (1.0f - smoothstep(0.25f, 0.92f, alpha)) * 0.72f;
                fg_clean = lerp(fg, f_mean, decontam_mix);
            }
        }
    }
    return float4(lerp(bg, fg_clean, alpha), 1.0f);
}

// -----------------------------------------------------------------------------
// Pass 3C: GPU-only RGB -> NV12 (Y + UV planes) for zero-readback DX11_SHARED_NV12
// -----------------------------------------------------------------------------
cbuffer Nv12EncodeParams : register(b0) {
    float4 nv12_params; // x=1/width, y=1/height, z=matrix (0=601,1=709,2=2020), w=full_range (0/1)
};

Texture2D<float4> g_nv12_src_rgba : register(t0);

void GetRgbToYuvRow(int matrix_id, out float3 ky, out float3 ku, out float3 kv) {
    if (matrix_id == 2) {
        // BT.709
        ky = float3(0.2126f, 0.7152f, 0.0722f);
        ku = float3(-0.114572f, -0.385428f, 0.5f);
        kv = float3(0.5f, -0.454153f, -0.045847f);
    } else if (matrix_id == 3) {
        // BT.2020 NCL
        ky = float3(0.2627f, 0.6780f, 0.0593f);
        ku = float3(-0.139630f, -0.360370f, 0.5f);
        kv = float3(0.5f, -0.459786f, -0.040214f);
    } else {
        // BT.601
        ky = float3(0.299f, 0.587f, 0.114f);
        ku = float3(-0.168736f, -0.331264f, 0.5f);
        kv = float3(0.5f, -0.418688f, -0.081312f);
    }
}

float PS_RgbaToNv12_Y(VSQuadOut input) : SV_Target {
    float3 rgb = g_nv12_src_rgba.SampleLevel(g_linear_clamp, input.uv, 0).rgb;
    float3 ky, ku, kv;
    GetRgbToYuvRow((int)nv12_params.z, ky, ku, kv);
    float y = dot(ky, rgb);
    if (nv12_params.w < 0.5f) {
        y = (16.0f / 255.0f) + y * (219.0f / 255.0f);
    }
    return saturate(y);
}

float2 PS_RgbaToNv12_UV(VSQuadOut input) : SV_Target {
    float2 hs = 0.5f * nv12_params.xy;
    float3 c0 = g_nv12_src_rgba.SampleLevel(g_linear_clamp, clamp(input.uv + float2(-hs.x, -hs.y), 0.0f, 1.0f), 0).rgb;
    float3 c1 = g_nv12_src_rgba.SampleLevel(g_linear_clamp, clamp(input.uv + float2( hs.x, -hs.y), 0.0f, 1.0f), 0).rgb;
    float3 c2 = g_nv12_src_rgba.SampleLevel(g_linear_clamp, clamp(input.uv + float2(-hs.x,  hs.y), 0.0f, 1.0f), 0).rgb;
    float3 c3 = g_nv12_src_rgba.SampleLevel(g_linear_clamp, clamp(input.uv + float2( hs.x,  hs.y), 0.0f, 1.0f), 0).rgb;
    float3 rgb = 0.25f * (c0 + c1 + c2 + c3);

    float3 ky, ku, kv;
    GetRgbToYuvRow((int)nv12_params.z, ky, ku, kv);
    float u = dot(ku, rgb);
    float v = dot(kv, rgb);
    if (nv12_params.w < 0.5f) {
        u = (128.0f / 255.0f) + u * (224.0f / 255.0f);
        v = (128.0f / 255.0f) + v * (224.0f / 255.0f);
    } else {
        u = 0.5f + u;
        v = 0.5f + v;
    }
    return saturate(float2(u, v));
}

// -----------------------------------------------------------------------------
// Pass 3D: CS_5_0 groupshared separable luma-guided bilateral mask refinement
// Eliminates redundant 2D 9-tap VRAM fetches inside PS_Pass3_Composite.
// -----------------------------------------------------------------------------
cbuffer GuidedCsParams : register(b0) {
    uint4  g_cs_dims;   // x=width, y=height, z=0, w=0
    float4 g_cs_params; // x=1/width, y=1/height, z=edge_feather, w=inv_sigma_luma2
};

Texture2D<float4>        g_cs_fg       : register(t0);
Texture2D<float>         g_cs_mask_in  : register(t1);
RWTexture2D<unorm float> g_cs_mask_out : register(u0);

static const float kGuidedSepWeights[5] = { 0.0625f, 0.25f, 0.375f, 0.25f, 0.0625f };

groupshared float4 gs_h_tile[16][24]; // xyz=rgb, w=mask (stride 2px -> +/-4px covers 5px mask texel at 720p)

float4 SampleGuidedHorizSource(int2 coord, int2 max_coord) {
    int2 c = clamp(coord, int2(0, 0), max_coord);
    float3 rgb = g_cs_fg.Load(int3(c, 0)).rgb;
    float2 uv = (float2(c) + 0.5f) * g_cs_params.xy;
    float m = g_cs_mask_in.SampleLevel(g_linear_clamp, uv, 0);
    return float4(rgb, m);
}

[numthreads(16, 16, 1)]
void CS_GuidedMaskHoriz(
    uint3 dtid : SV_DispatchThreadID,
    uint3 gtid : SV_GroupThreadID) {
    int2 max_coord = max(int2(0, 0), int2((int)g_cs_dims.x - 1, (int)g_cs_dims.y - 1));
    int2 base_coord = int2((int)dtid.x, (int)dtid.y);

    gs_h_tile[gtid.y][gtid.x + 4] = SampleGuidedHorizSource(base_coord, max_coord);
    if (gtid.x < 4u) {
        gs_h_tile[gtid.y][gtid.x] =
            SampleGuidedHorizSource(base_coord - int2(4, 0), max_coord);
    }
    if (gtid.x >= 12u) {
        gs_h_tile[gtid.y][gtid.x + 8] =
            SampleGuidedHorizSource(base_coord + int2(4, 0), max_coord);
    }

    GroupMemoryBarrierWithGroupSync();

    if (dtid.x >= g_cs_dims.x || dtid.y >= g_cs_dims.y) {
        return;
    }

    float3 center_rgb = gs_h_tile[gtid.y][gtid.x + 4].xyz;
    float rgb_inv_sigma2 = g_cs_params.w * 0.45f;
    float sum_w = 0.0f;
    float sum_m = 0.0f;
    [unroll]
    for (int k = -2; k <= 2; ++k) {
        float4 s = gs_h_tile[gtid.y][(int)gtid.x + 4 + k * 2];
        float3 d_rgb = s.xyz - center_rgb;
        float w = kGuidedSepWeights[k + 2] * exp(-dot(d_rgb, d_rgb) * rgb_inv_sigma2);
        sum_m += s.w * w;
        sum_w += w;
    }
    float out_m = (sum_w > 1e-5f) ? (sum_m / sum_w) : gs_h_tile[gtid.y][gtid.x + 4].w;
    g_cs_mask_out[dtid.xy] = saturate(out_m);
}

groupshared float4 gs_v_tile[24][16]; // xyz=rgb, w=horiz_mask

float4 SampleGuidedVertSource(int2 coord, int2 max_coord) {
    int2 c = clamp(coord, int2(0, 0), max_coord);
    float3 rgb = g_cs_fg.Load(int3(c, 0)).rgb;
    float m = g_cs_mask_in.Load(int3(c, 0));
    return float4(rgb, m);
}

[numthreads(16, 16, 1)]
void CS_GuidedMaskVert(
    uint3 dtid : SV_DispatchThreadID,
    uint3 gtid : SV_GroupThreadID) {
    int2 max_coord = max(int2(0, 0), int2((int)g_cs_dims.x - 1, (int)g_cs_dims.y - 1));
    int2 base_coord = int2((int)dtid.x, (int)dtid.y);

    gs_v_tile[gtid.y + 4][gtid.x] = SampleGuidedVertSource(base_coord, max_coord);
    if (gtid.y < 4u) {
        gs_v_tile[gtid.y][gtid.x] =
            SampleGuidedVertSource(base_coord - int2(0, 4), max_coord);
    }
    if (gtid.y >= 12u) {
        gs_v_tile[gtid.y + 8][gtid.x] =
            SampleGuidedVertSource(base_coord + int2(0, 4), max_coord);
    }

    GroupMemoryBarrierWithGroupSync();

    if (dtid.x >= g_cs_dims.x || dtid.y >= g_cs_dims.y) {
        return;
    }

    float4 center_s = gs_v_tile[gtid.y + 4][gtid.x];
    float3 center_rgb = center_s.xyz;
    float rgb_inv_sigma2 = g_cs_params.w * 0.45f;
    float sum_w = 0.0f;
    float sum_m = 0.0f;
    [unroll]
    for (int k = -2; k <= 2; ++k) {
        float4 s = gs_v_tile[(int)gtid.y + 4 + k * 2][gtid.x];
        float3 d_rgb = s.xyz - center_rgb;
        float w = kGuidedSepWeights[k + 2] * exp(-dot(d_rgb, d_rgb) * rgb_inv_sigma2);
        sum_m += s.w * w;
        sum_w += w;
    }
    float guided = (sum_w > 1e-5f) ? (sum_m / sum_w) : center_s.w;
    float ef = saturate(g_cs_params.z);
    float lo = lerp(0.46f, 0.28f, ef);
    float hi = lerp(0.66f, 0.94f, ef);
    float base_alpha = saturate(smoothstep(lo, hi, guided));
    float out_alpha = base_alpha;

    // Fast 4-tap cardinal probe gates Trimap Color-Line Alpha Matting strictly to boundary & hair-gap bands.
    float px_scale = max(1.0f, (float)g_cs_dims.y / 720.0f);
    int probe_r = (int)round(20.0f * px_scale);
    float pm0 = g_cs_mask_in.Load(int3(clamp(base_coord + int2( probe_r, 0), int2(0, 0), max_coord), 0));
    float pm1 = g_cs_mask_in.Load(int3(clamp(base_coord + int2(-probe_r, 0), int2(0, 0), max_coord), 0));
    float pm2 = g_cs_mask_in.Load(int3(clamp(base_coord + int2(0,  probe_r), int2(0, 0), max_coord), 0));
    float pm3 = g_cs_mask_in.Load(int3(clamp(base_coord + int2(0, -probe_r), int2(0, 0), max_coord), 0));
    float min_far_m = min(min(pm0, pm1), min(pm2, pm3));

    if ((guided > 0.08f && guided < 0.96f) ||
        (guided >= 0.96f && min_far_m < 0.25f)) {
        static const float2 kDirs8[8] = {
            float2( 1.0f,  0.0f), float2(-1.0f,  0.0f),
            float2( 0.0f,  1.0f), float2( 0.0f, -1.0f),
            float2( 0.7071f,  0.7071f), float2(-0.7071f,  0.7071f),
            float2( 0.7071f, -0.7071f), float2(-0.7071f, -0.7071f)
        };
        float r1 = 8.0f * px_scale;
        float r2 = 22.0f * px_scale;
        float3 s_rgbs[16];
        float s_ms[16];
        float s_rw[16];
        float3 b_sum = float3(0.0f, 0.0f, 0.0f);
        float b_w = 0.0f;
        [unroll]
        for (int i = 0; i < 8; ++i) {
            int2 c1 = clamp(base_coord + int2((int)round(kDirs8[i].x * r1), (int)round(kDirs8[i].y * r1)), int2(0, 0), max_coord);
            s_rgbs[i] = g_cs_fg.Load(int3(c1, 0)).rgb;
            s_ms[i] = g_cs_mask_in.Load(int3(c1, 0));
            s_rw[i] = 1.0f;
            float bw1 = (1.0f - smoothstep(0.02f, 0.22f, s_ms[i])) * s_rw[i];
            b_sum += s_rgbs[i] * bw1;
            b_w += bw1;

            int2 c2 = clamp(base_coord + int2((int)round(kDirs8[i].x * r2), (int)round(kDirs8[i].y * r2)), int2(0, 0), max_coord);
            s_rgbs[i + 8] = g_cs_fg.Load(int3(c2, 0)).rgb;
            s_ms[i + 8] = g_cs_mask_in.Load(int3(c2, 0));
            s_rw[i + 8] = 0.65f;
            float bw2 = (1.0f - smoothstep(0.02f, 0.22f, s_ms[i + 8])) * s_rw[i + 8];
            b_sum += s_rgbs[i + 8] * bw2;
            b_w += bw2;
        }

        if (b_w > 0.15f) {
            float3 b_mean = b_sum / b_w;
            float3 f_sum = float3(0.0f, 0.0f, 0.0f);
            float f_w = 0.0f;
            [unroll]
            for (int j = 0; j < 16; ++j) {
                float bg_sep = smoothstep(0.08f, 0.24f, length(s_rgbs[j] - b_mean));
                float fw = smoothstep(0.72f, 0.95f, s_ms[j]) * bg_sep * s_rw[j];
                f_sum += s_rgbs[j] * fw;
                f_w += fw;
            }
            if (f_w > 0.15f) {
                float3 f_mean = f_sum / f_w;
                float3 fb = f_mean - b_mean;
                float fb_len = length(fb);
                if (fb_len > 0.14f) {
                    float alpha_color = saturate(dot(center_rgb - b_mean, fb) / max(dot(fb, fb), 1e-4f));
                    float off_line = length(center_rgb - (b_mean + alpha_color * fb));
                    float matte_conf = smoothstep(0.14f, 0.34f, fb_len) *
                                       (1.0f - smoothstep(0.08f, 0.22f, off_line));
                    float band_w = smoothstep(0.08f, 0.26f, guided) * (1.0f - smoothstep(0.76f, 0.94f, guided)) * matte_conf * 0.80f;
                    out_alpha = lerp(base_alpha, alpha_color, band_w);
                    if (guided < 0.35f) {
                        out_alpha = min(out_alpha, base_alpha);
                    }

                    // Trapped curly-hair background gap carving (strictly guarded against eroding skin/ear/white-shirt).
                    float dist_b = length(center_rgb - b_mean);
                    float gap_w = smoothstep(0.22f, 0.38f, fb_len) *
                                  (1.0f - smoothstep(0.08f, 0.22f, dist_b)) *
                                  (1.0f - smoothstep(0.20f, 0.36f, alpha_color)) *
                                  (1.0f - smoothstep(0.06f, 0.14f, off_line));
                    out_alpha = min(out_alpha, lerp(out_alpha, alpha_color, gap_w * 0.92f));
                }
            }
        }
    }

    g_cs_mask_out[dtid.xy] = saturate(out_alpha);
}
