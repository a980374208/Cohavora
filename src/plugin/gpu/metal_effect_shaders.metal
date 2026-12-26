// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

// Cohavora Apple Metal 3-Pass Zero-Readback Video Effect Shaders (iOS 13+ / macOS 13+).
// Shared 95%+ shader pipeline matching dx11_effect_shaders.hlsl & gles3_effect_renderer.cpp:
//   Pass 1 (ps_pass1_beauty): YUV/RGBA/BGRA decode + 6-ellipse facial feature protection
//                             + edge-preserving bilateral skin smoothing + whiten/rosiness/sharpen
//                             + 2D Hald/Strip LUT color grading.
//   Pass 2 (vs_mesh_warp + ps_pass2_reshape_color_only / ps_pass2_reshape_mrt):
//                             264-triangle 2D facial reshape mesh warp + quadratic radial eye
//                             enlargement, warping color & segmentation mask synchronously.
//   Pass 3 (ps_mask_temporal_ema + ps_kawase_down / ps_kawase_up + ps_pass3_composite +
//           ps_rgba_to_nv12_y / ps_rgba_to_nv12_uv):
//                             Temporal EMA mask stabilization + Dual-Kawase blur pyramid
//                             + luma-guided bilateral mask feathering + virtual bg compositing
//                             + zero-readback GPU RGBA->NV12 encoding into CVPixelBufferPool.

#include <metal_stdlib>
using namespace metal;

struct VSQuadOut {
    float4 pos [[position]];
    float2 uv;
};

struct MeshVertexIn {
    float2 dst_xy [[attribute(0)]];
    float2 src_uv [[attribute(1)]];
};

struct VSMeshOut {
    float4 pos [[position]];
    float2 src_uv;
    float2 dst_uv;
};

vertex VSQuadOut vs_fullscreen(uint vid [[vertex_id]]) {
    VSQuadOut o;
    float2 p = float2((vid << 1) & 2, vid & 2);
    o.uv = p;
    o.pos = float4(p.x * 2.0f - 1.0f, 1.0f - p.y * 2.0f, 0.0f, 1.0f);
    return o;
}

vertex VSMeshOut vs_mesh_warp(MeshVertexIn in [[stage_in]]) {
    VSMeshOut o;
    o.pos = float4(in.dst_xy.x * 2.0f - 1.0f, 1.0f - in.dst_xy.y * 2.0f, 0.0f, 1.0f);
    o.src_uv = in.src_uv;
    o.dst_uv = in.dst_xy;
    return o;
}

// -----------------------------------------------------------------------------
// PrePass & Pass 1: Guided Low-Freq Skin + Dual-Freq Adaptive Skin Beauty
//                   + Semantic Mask (FaceOval/UnderEye/Teeth/Eyes) + Backlight
//                   + Strict-Passthrough 2D Hald/Strip LUT
// -----------------------------------------------------------------------------
struct Pass1Uniforms {
    float4 yuv_row0;
    float4 yuv_row1;
    float4 yuv_row2;
    float4 yuv_offset;
    float4 beauty_params;     // x=smooth, y=whiten, z=rosiness, w=sharpen
    float4 lut_params;        // x=lut_strength, y=lut_grid_size, z=has_lut, w=input_format (0=RGBA/BGRA,1=NV12,2=I420)
    float4 frame_size;        // x=dst_width, y=dst_height, z=1/dst_width, w=1/dst_height
    uint4  meta_counts;       // x=active_faces (0..2), y=beauty_enabled, z=has_semantic_mask, w=has_lowfreq
    float4 extra_beauty;      // x=backlight, y=under_eye_scale, z=teeth_whiten, w=eye_brighten
    float4 adaptive_params;   // x=tracking_confidence_fade, y=backlight_lift, z=estimated_noise, w=0
    float4 extra_flags;       // x=face_area_scale, y=rotation_mode (0:0,1:90,2:180,3:270), z=0, w=0
    float4 ellipses[12];      // xy=center, zw=radius
    float4 ellipse_trig[12];  // x=cos(a), y=sin(a), z=inv_rx, w=inv_ry
};

static inline float2 rotate_dst_uv_to_src(float2 uv, int rot_mode) {
    if (rot_mode == 1) {
        return float2(uv.y, 1.0f - uv.x);
    } else if (rot_mode == 2) {
        return float2(1.0f - uv.x, 1.0f - uv.y);
    } else if (rot_mode == 3) {
        return float2(1.0f - uv.y, uv.x);
    }
    return uv;
}

static inline float3 decode_input_rgb(
    float2 dst_uv,
    constant Pass1Uniforms& u,
    texture2d<float> plane0,
    texture2d<float> plane1,
    texture2d<float> plane2,
    sampler linear_clamp) {
    float2 uv = rotate_dst_uv_to_src(clamp(dst_uv, 0.0f, 1.0f), int(u.extra_flags.y + 0.5f));
    int fmt = int(u.lut_params.w);
    float3 rgb = float3(0.0f);
    if (fmt == 0) {
        rgb = plane0.sample(linear_clamp, uv, level(0)).rgb;
    } else {
        float3 yuv = float3(0.0f);
        yuv.x = plane0.sample(linear_clamp, uv, level(0)).r;
        if (fmt == 1) {
            yuv.yz = plane1.sample(linear_clamp, uv, level(0)).rg;
        } else {
            yuv.y = plane1.sample(linear_clamp, uv, level(0)).r;
            yuv.z = plane2.sample(linear_clamp, uv, level(0)).r;
        }
        yuv += u.yuv_offset.xyz;
        rgb = float3(
            dot(u.yuv_row0.xyz, yuv),
            dot(u.yuv_row1.xyz, yuv),
            dot(u.yuv_row2.xyz, yuv));
    }
    return saturate(rgb);
}

fragment float4 ps_decode_input_bgra(
    VSQuadOut in [[stage_in]],
    constant Pass1Uniforms& u [[buffer(0)]],
    texture2d<float> plane0 [[texture(0)]],
    texture2d<float> plane1 [[texture(1)]],
    texture2d<float> plane2 [[texture(2)]],
    sampler linear_clamp [[sampler(0)]]) {
    float3 rgb = decode_input_rgb(in.uv, u, plane0, plane1, plane2, linear_clamp);
    return float4(rgb, 1.0f);
}

// PrePass 1A: 4-tap anti-aliased downsample raw input -> W/2 x H/2 upright RGBA8.
fragment float4 ps_prepass_skin_down(
    VSQuadOut in [[stage_in]],
    constant Pass1Uniforms& u [[buffer(0)]],
    texture2d<float> plane0 [[texture(0)]],
    texture2d<float> plane1 [[texture(1)]],
    texture2d<float> plane2 [[texture(2)]],
    sampler linear_clamp [[sampler(0)]]) {
    float2 uv = in.uv;
    float2 hs = 0.5f * u.frame_size.zw;
    float3 c0 = decode_input_rgb(clamp(uv + float2(-hs.x, -hs.y), 0.0f, 1.0f), u, plane0, plane1, plane2, linear_clamp);
    float3 c1 = decode_input_rgb(clamp(uv + float2( hs.x, -hs.y), 0.0f, 1.0f), u, plane0, plane1, plane2, linear_clamp);
    float3 c2 = decode_input_rgb(clamp(uv + float2(-hs.x,  hs.y), 0.0f, 1.0f), u, plane0, plane1, plane2, linear_clamp);
    float3 c3 = decode_input_rgb(clamp(uv + float2( hs.x,  hs.y), 0.0f, 1.0f), u, plane0, plane1, plane2, linear_clamp);
    return float4(0.25f * (c0 + c1 + c2 + c3), 1.0f);
}

struct GuidedUniforms {
    float4 k_params; // x=1/w2, y=1/h2, z=eps, w=step_scale
};

// PrePass 1B: 9-tap variance-preserving self-guided filter W/2 -> W/4 (matches DX11/GL desktop).
fragment float4 ps_prepass_skin_guided(
    VSQuadOut in [[stage_in]],
    constant GuidedUniforms& u [[buffer(0)]],
    texture2d<float> src_tex [[texture(0)]],
    sampler linear_clamp [[sampler(0)]]) {
    float2 uv = in.uv;
    float2 step_uv = u.k_params.xy * max(u.k_params.w, 1.0f);
    float eps = max(u.k_params.z, 0.002f);

    float3 center = src_tex.sample(linear_clamp, uv, level(0)).rgb;
    float3 mean_rgb = float3(0.0f);
    float3 mean_sq  = float3(0.0f);

    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            float w = (dx == 0 && dy == 0) ? 0.25f : ((dx == 0 || dy == 0) ? 0.125f : 0.0625f);
            float2 suv = clamp(uv + float2(float(dx), float(dy)) * step_uv, 0.0f, 1.0f);
            float3 s = src_tex.sample(linear_clamp, suv, level(0)).rgb;
            mean_rgb += s * w;
            mean_sq  += (s * s) * w;
        }
    }

    float3 var_rgb = max(float3(0.0f), mean_sq - mean_rgb * mean_rgb);
    float var_luma = dot(var_rgb, float3(0.299f, 0.587f, 0.114f));
    float3 eff_var = max(var_rgb, float3(var_luma));
    float3 a = eff_var / (eff_var + eps);
    float3 guided = mix(mean_rgb, center, a);
    return float4(saturate(guided), 1.0f);
}

static inline float compute_feature_protection(float2 uv, constant Pass1Uniforms& u) {
    uint face_count = min(u.meta_counts.x, 2u);
    float max_prot = 0.0f;
    for (uint f = 0u; f < face_count; ++f) {
        uint base_idx = f * 6u;
        for (uint e = 0u; e < 6u; ++e) {
            float4 ell  = u.ellipses[base_idx + e];
            float4 trig = u.ellipse_trig[base_idx + e];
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

static inline float compute_mouth_region(float2 uv, constant Pass1Uniforms& u) {
    uint face_count = min(u.meta_counts.x, 2u);
    float max_m = 0.0f;
    for (uint f = 0u; f < face_count; ++f) {
        uint idx = f * 6u + 4u;
        float4 ell  = u.ellipses[idx];
        float4 trig = u.ellipse_trig[idx];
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

static inline float compute_skin_core(float3 rgb) {
    float cb = 0.5f - 0.168736f * rgb.r - 0.331264f * rgb.g + 0.5f * rgb.b;
    float cr = 0.5f + 0.5f * rgb.r - 0.418688f * rgb.g - 0.081312f * rgb.b;
    float w_cb = smoothstep(70.0f / 255.0f, 82.0f / 255.0f, cb) *
                 (1.0f - smoothstep(125.0f / 255.0f, 136.0f / 255.0f, cb));
    float w_cr = smoothstep(128.0f / 255.0f, 138.0f / 255.0f, cr) *
                 (1.0f - smoothstep(182.0f / 255.0f, 198.0f / 255.0f, cr));
    return saturate(w_cb * w_cr);
}

static inline float3 sample_2d_lut(
    float3 rgb,
    float grid_size,
    texture2d<float> lut_tex,
    sampler linear_clamp) {
    float3 c = saturate(rgb);
    if (grid_size > 48.0f) {
        float n = 64.0f;
        float b_slice = c.b * (n - 1.0f);
        float b0 = floor(b_slice);
        float b1 = min(n - 1.0f, b0 + 1.0f);
        float f  = b_slice - b0;

        float2 uv_in_tile = (c.rg * (n - 1.0f) + 0.5f) / 512.0f;
        float2 t0 = float2(fmod(b0, 8.0f), floor(b0 / 8.0f)) / 8.0f;
        float2 t1 = float2(fmod(b1, 8.0f), floor(b1 / 8.0f)) / 8.0f;

        float3 s0 = lut_tex.sample(linear_clamp, t0 + uv_in_tile, level(0)).rgb;
        float3 s1 = lut_tex.sample(linear_clamp, t1 + uv_in_tile, level(0)).rgb;
        return mix(s0, s1, f);
    } else {
        float n = max(grid_size, 16.0f);
        float b_slice = c.b * (n - 1.0f);
        float b0 = floor(b_slice);
        float b1 = min(n - 1.0f, b0 + 1.0f);
        float f  = b_slice - b0;

        float tex_w = n * n;
        float u_off = (c.r * (n - 1.0f) + 0.5f) / tex_w;
        float v_coord = (c.g * (n - 1.0f) + 0.5f) / n;

        float3 s0 = lut_tex.sample(linear_clamp, float2(b0 / n + u_off, v_coord), level(0)).rgb;
        float3 s1 = lut_tex.sample(linear_clamp, float2(b1 / n + u_off, v_coord), level(0)).rgb;
        return mix(s0, s1, f);
    }
}

fragment float4 ps_pass1_beauty(
    VSQuadOut in [[stage_in]],
    constant Pass1Uniforms& u [[buffer(0)]],
    texture2d<float> plane0 [[texture(0)]],
    texture2d<float> plane1 [[texture(1)]],
    texture2d<float> plane2 [[texture(2)]],
    texture2d<float> lut_tex [[texture(3)]],
    texture2d<float> skin_lowfreq_tex [[texture(4)]],
    texture2d<float> semantic_mask_tex [[texture(5)]],
    sampler linear_clamp [[sampler(0)]]) {
    float2 uv = in.uv;
    float3 orig = decode_input_rgb(uv, u, plane0, plane1, plane2, linear_clamp);

    bool beauty_on = (u.meta_counts.y != 0u);
    float smooth_amt = beauty_on ? u.beauty_params.x : 0.0f;
    float whiten_amt = beauty_on ? u.beauty_params.y : 0.0f;
    float rosy_amt   = beauty_on ? u.beauty_params.z : 0.0f;
    float sharp_amt  = beauty_on ? u.beauty_params.w : 0.0f;
    float lut_amt    = (beauty_on && u.lut_params.z > 0.5f) ? u.lut_params.x : 0.0f;
    float bl_amt     = beauty_on ? u.extra_beauty.x : 0.0f;
    float shadow_cap = beauty_on ? u.extra_beauty.y : 0.0f;
    float teeth_amt  = beauty_on ? u.extra_beauty.z : 0.0f;
    float eye_amt    = beauty_on ? u.extra_beauty.w : 0.0f;

    if (smooth_amt <= 1e-4f && whiten_amt <= 1e-4f && rosy_amt <= 1e-4f &&
        sharp_amt <= 1e-4f && lut_amt <= 1e-4f && bl_amt <= 1e-4f &&
        shadow_cap <= 1e-4f && teeth_amt <= 1e-4f && eye_amt <= 1e-4f) {
        return float4(orig, 1.0f);
    }

    float feat_prot = compute_feature_protection(uv, u);
    float mouth_region = compute_mouth_region(uv, u);
    float conf_fade = saturate(u.adaptive_params.x);
    float backlight_lift = saturate(u.adaptive_params.y);
    float noise_amt = saturate(u.adaptive_params.z);
    bool has_sem = (u.meta_counts.z != 0u);
    bool has_lowfreq = (u.meta_counts.w != 0u);
    float face_area_scale = clamp(u.extra_flags.x, 0.25f, 1.0f);
    float4 sem = has_sem ? semantic_mask_tex.sample(linear_clamp, uv, level(0)) : float4(0.0f);
    float3 low_freq = has_lowfreq ? skin_lowfreq_tex.sample(linear_clamp, uv, level(0)).rgb : orig;

    float3 mask_rgb = has_lowfreq ? low_freq : orig;
    float mask_luma = dot(mask_rgb, float3(0.299f, 0.587f, 0.114f));
    float skin_prob = compute_skin_core(mask_rgb);

    // Joint semantic + chroma skin mask matching DX11/GL desktop reference.
    float orig_luma = dot(orig, float3(0.299f, 0.587f, 0.114f));
    float skin_mask = has_sem
        ? (sem.r * (0.06f + 0.94f * skin_prob) * (1.0f - 0.95f * feat_prot) * conf_fade)
        : (skin_prob * (1.0f - 0.92f * feat_prot));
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
    float2 px = u.frame_size.zw;

    // 1. Adaptive dual/triple-frequency skin smoothing + micro-detail preservation
    if (smooth_amt > 1e-4f || sharp_amt > 1e-4f) {
        constant float2 kInnerOffsets[4] = {
            float2(0.0f, -1.25f), float2(-1.25f, 0.0f),
            float2(1.25f,  0.0f), float2(0.0f,  1.25f)
        };
        constant float2 kDiagOffsets[4] = {
            float2(-2.0f, -2.0f), float2(2.0f, -2.0f),
            float2(-2.0f,  2.0f), float2(2.0f,  2.0f)
        };
        float low_light = 1.0f - smoothstep(0.12f, 0.45f, mask_luma);
        float noise_suppress = saturate(
            noise_amt * 0.85f + low_light * noise_amt * 0.35f + low_light * 0.08f);
        float hi_noise = smoothstep(0.26f, 0.40f, noise_suppress);
        float smooth_curve = mix(smooth_amt * (0.48f + 0.52f * smooth_amt * smooth_amt), smooth_amt, hi_noise);
        float eff_smooth = smooth_curve * face_area_scale;
        float3 sum_bilat = orig;
        float w_sum = 1.0f;
        float3 sum_blur4 = float3(0.0f);
        float grad_sum = 0.0f;
        float inv_sigma2 = 1.0f / max(0.004f, 0.018f + 0.055f * eff_smooth + 0.025f * noise_amt);
        float step_scale = 1.0f + 0.65f * eff_smooth;

        for (int i = 0; i < 4; ++i) {
            float3 s = decode_input_rgb(clamp(uv + kInnerOffsets[i] * px * step_scale, 0.0f, 1.0f), u, plane0, plane1, plane2, linear_clamp);
            float3 d = s - orig;
            float w = exp(-dot(d, d) * inv_sigma2);
            sum_bilat += s * w;
            w_sum += w;
            sum_blur4 += s;
            float s_luma = dot(s, float3(0.299f, 0.587f, 0.114f));
            grad_sum += abs(s_luma - orig_luma);
        }
        for (int j = 0; j < 4; ++j) {
            float3 s = decode_input_rgb(clamp(uv + kDiagOffsets[j] * px * step_scale, 0.0f, 1.0f), u, plane0, plane1, plane2, linear_clamp);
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
            float dark_factor = max(
                (1.0f - smoothstep(0.18f, 0.48f, orig_luma)) *
                (1.0f - smoothstep(0.13f, 0.19f, orig_cr - orig_cb)),
                1.0f - smoothstep(0.12f, 0.23f, orig_luma));
            float grad_factor = smoothstep(0.022f, 0.10f, local_grad);
            float hair_prot = max(dark_factor * grad_factor, dark_hair_guard * 0.85f);
            float local_smooth = min(eff_smooth * skin_mask * (1.0f - 0.92f * hair_prot), 0.74f);

            float hf_clamp = mix(0.065f, 0.018f, noise_suppress);
            float chroma_strip = saturate(local_smooth * (1.15f + 0.50f * noise_suppress));

            float3 raw_hf = orig - small_blur;
            float hf_y = clamp(dot(raw_hf, float3(0.299f, 0.587f, 0.114f)), -hf_clamp, hf_clamp);
            float3 high_freq = mix(raw_hf, float3(hf_y), chroma_strip);
            float3 lf = has_lowfreq ? low_freq : small_blur;
            float3 raw_mf = small_blur - lf;
            float mf_y = dot(raw_mf, float3(0.299f, 0.587f, 0.114f));
            float3 mid_freq = mix(raw_mf, float3(mf_y), saturate(local_smooth * (0.75f + 0.35f * noise_suppress)));

            float blemish_keep = 1.0f - local_smooth * 0.70f;
            float max_hf_retain = mix(0.68f, 0.22f, noise_suppress);
            float texture_keep = mix(1.0f, max_hf_retain, local_smooth);

            float3 base = lf + mid_freq * blemish_keep + high_freq * texture_keep;
            result = saturate(base);
        }

        if (sharp_amt > 1e-4f) {
            float raw_detail_y = dot(orig - blur4, float3(0.299f, 0.587f, 0.114f));
            float sharp_noise = saturate((noise_amt - 0.22f) / 0.55f) * (1.0f - feat_prot);
            float sharp_clamp = mix(0.16f, 0.022f, sharp_noise);
            float detail_y = clamp(raw_detail_y, -sharp_clamp, sharp_clamp);
            float sharp_mask = has_sem
                ? saturate(max(sem.r * 0.55f, feat_prot) * conf_fade)
                : saturate(max(skin_prob * 0.45f, feat_prot));
            float noise_sharp_damp = mix(1.0f, 0.35f, saturate(noise_amt * (1.0f - feat_prot)));
            float detail_gain = sharp_amt * (0.45f + 0.35f * feat_prot) * sharp_mask * noise_sharp_damp;
            result = saturate(result + detail_y * detail_gain);
        }
    }

    // 2. Under-eye tear-trough & nasolabial shadow softening (unilateral dark lift + warm shadow fill)
    if (shadow_cap > 1e-4f && has_sem && sem.g > 0.01f) {
        float3 lf_ref = has_lowfreq ? low_freq : small_blur;
        float low_luma = dot(lf_ref, float3(0.299f, 0.587f, 0.114f));
        float cur_luma = dot(result, float3(0.299f, 0.587f, 0.114f));
        float ue_w = sem.g * (0.45f + 0.55f * shadow_cap) * conf_fade * (1.0f - 0.75f * feat_prot);
        float deficit = max(0.0f, low_luma - cur_luma);
        float fill_w = clamp(ue_w * (0.45f + 2.4f * deficit), 0.0f, 0.78f);
        float3 ref_blend = mix(result, max(result, lf_ref), fill_w);
        float dark_w = smoothstep(0.05f, 0.18f, cur_luma) * smoothstep(0.04f, 0.60f, 1.0f - cur_luma);
        float3 warm_fill = float3(0.062f, 0.052f, 0.038f) * (ue_w * dark_w * (0.55f + 1.8f * deficit));
        result = saturate(max(result, ref_blend) + warm_fill);
    }

    // 3. Soft-knee hue-preserving face backlight exposure compensation
    float auto_bl = (has_sem && (smooth_amt > 1e-4f || whiten_amt > 1e-4f))
        ? saturate((backlight_lift - 0.04f) * 2.2f) * 0.55f
        : 0.0f;
    if (bl_amt > 1e-4f || auto_bl > 1e-4f) {
        float eff_bl = max(bl_amt * (0.58f + 0.42f * backlight_lift), auto_bl);
        float cur_luma = dot(result, float3(0.299f, 0.587f, 0.114f));
        float shadow_w = (1.0f - smoothstep(0.42f, 0.78f, cur_luma)) *
                         smoothstep(0.08f, 0.22f, cur_luma);
        float gain = 1.0f + eff_bl * tone_skin_mask * 0.72f * shadow_w;
        float lift_blend = saturate((gain - 1.0f) * 3.0f);
        float3 lifted = result * gain;
        float max_ch = max(lifted.r, max(lifted.g, lifted.b));
        float3 soft_knee = lifted / (1.0f + max(float3(0.0f), lifted - 0.88f) * 1.15f);
        result = saturate(mix(lifted, soft_knee, smoothstep(0.85f, 1.05f, max_ch) * lift_blend));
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
    if (lut_amt > 1e-4f) {
        float3 graded = sample_2d_lut(result, u.lut_params.y, lut_tex, linear_clamp);
        float lut_w = has_sem
            ? lut_amt * mix(0.30f, 1.0f, saturate(max(sem.r, feat_prot) * conf_fade))
            : lut_amt;
        lut_w *= (0.30f + 0.70f * lip_guard);
        result = mix(result, graded, lut_w);
    }

    // 7. Conservative teeth de-yellowing & brightening (post-LUT; gated against dark mouth / red tongue)
    if (teeth_amt > 1e-4f && has_sem && sem.b > 0.05f) {
        float cur_luma = dot(result, float3(0.299f, 0.587f, 0.114f));
        float rb_diff = result.r - result.b;
        if (cur_luma > 0.25f && rb_diff < 0.34f) {
            float luma_gate = smoothstep(0.25f, 0.42f, cur_luma);
            float red_gate = 1.0f - smoothstep(0.20f, 0.34f, rb_diff);
            float t_w = sem.b * (0.40f + 0.60f * teeth_amt) * conf_fade * luma_gate * red_gate;
            float3 neutral = float3(cur_luma);
            float3 deyellow = mix(result, neutral, t_w * 0.65f);
            deyellow.b = saturate(deyellow.b + t_w * 0.075f * (1.0f - deyellow.b));
            result = saturate(deyellow + t_w * 0.175f * (1.0f - deyellow));
        }
    }

    // 8. Subtle eye brightening (post-LUT; iris micro-contrast + sclera clarity + catchlight)
    if (eye_amt > 1e-4f && has_sem && sem.a > 0.02f) {
        float3 eye_blur = blur4;
        if (!has_blur4) {
            float3 e0 = decode_input_rgb(clamp(uv + float2(0.0f, -1.25f) * px, 0.0f, 1.0f), u, plane0, plane1, plane2, linear_clamp);
            float3 e1 = decode_input_rgb(clamp(uv + float2(-1.25f, 0.0f) * px, 0.0f, 1.0f), u, plane0, plane1, plane2, linear_clamp);
            float3 e2 = decode_input_rgb(clamp(uv + float2( 1.25f, 0.0f) * px, 0.0f, 1.0f), u, plane0, plane1, plane2, linear_clamp);
            float3 e3 = decode_input_rgb(clamp(uv + float2(0.0f,  1.25f) * px, 0.0f, 1.0f), u, plane0, plane1, plane2, linear_clamp);
            eye_blur = 0.25f * (e0 + e1 + e2 + e3);
        }
        float e_w = sem.a * (0.40f + 0.60f * eye_amt) * conf_fade;
        float3 eye_detail = orig - eye_blur;
        float3 brightened = saturate(result + eye_detail * (e_w * 0.90f));
        float e_luma = dot(brightened, float3(0.299f, 0.587f, 0.114f));
        float max_c = max(brightened.r, max(brightened.g, brightened.b));
        float min_c = min(brightened.r, min(brightened.g, brightened.b));
        float sat = (max_c > 1e-4f) ? ((max_c - min_c) / max_c) : 0.0f;
        float sclera_w = smoothstep(0.38f, 0.65f, e_luma) * (1.0f - smoothstep(0.18f, 0.40f, sat));
        brightened = mix(brightened, float3(e_luma), e_w * sclera_w * 0.36f);
        brightened += (e_w * sclera_w * 0.125f) * (1.0f - brightened);
        float catchlight = smoothstep(0.55f, 0.88f, e_luma);
        brightened += (e_w * catchlight * 0.14f) * (1.0f - brightened);
        float3 contrasted = (brightened - 0.5f) * (1.0f + e_w * 0.24f) + 0.5f;
        result = saturate(mix(brightened, contrasted, 0.55f));
    }

    return float4(saturate(result), 1.0f);
}

// -----------------------------------------------------------------------------
// Pass 2: 264-Triangle Facial Reshape Mesh + Quadratic Radial Eye Enlargement
// -----------------------------------------------------------------------------
struct Pass2Uniforms {
    float4 eye_warps[4]; // Up to 2 faces x 2 eyes: xy=center, z=radius, w=strength
    float4 frame_info;   // x=height/width aspect, y=has_mask, z=0, w=0
};

struct Pass2Out {
    float4 color [[color(0)]];
    float  mask  [[color(1)]];
};

static inline float2 apply_eye_radial_offset(float2 dst_uv, float4 warp, float aspect_h_over_w) {
    float radius   = warp.z;
    float strength = warp.w;
    if (radius <= 1e-5f || strength <= 1e-5f) {
        return float2(0.0f);
    }
    float2 d = dst_uv - warp.xy;
    float2 d_iso = float2(d.x, d.y * aspect_h_over_w);
    float dist = length(d_iso);
    if (dist >= radius) {
        return float2(0.0f);
    }
    float rn = dist / radius;
    float t  = 1.0f - rn * rn;
    float factor = -strength * t * t;
    return d * factor;
}

fragment float4 ps_pass2_reshape_color_only(
    VSMeshOut in [[stage_in]],
    constant Pass2Uniforms& u [[buffer(0)]],
    texture2d<float> p2_color [[texture(0)]],
    sampler linear_clamp [[sampler(0)]]) {
    float2 uv = in.src_uv;
    float aspect_hw = max(0.1f, u.frame_info.x);
    for (int i = 0; i < 4; ++i) {
        uv += apply_eye_radial_offset(in.dst_uv, u.eye_warps[i], aspect_hw);
    }
    uv = clamp(uv, 0.0f, 1.0f);
    return p2_color.sample(linear_clamp, uv, level(0));
}

fragment Pass2Out ps_pass2_reshape_mrt(
    VSMeshOut in [[stage_in]],
    constant Pass2Uniforms& u [[buffer(0)]],
    texture2d<float> p2_color [[texture(0)]],
    texture2d<float> p2_mask  [[texture(1)]],
    sampler linear_clamp [[sampler(0)]]) {
    float2 uv = in.src_uv;
    float aspect_hw = max(0.1f, u.frame_info.x);
    for (int i = 0; i < 4; ++i) {
        uv += apply_eye_radial_offset(in.dst_uv, u.eye_warps[i], aspect_hw);
    }
    uv = clamp(uv, 0.0f, 1.0f);

    Pass2Out o;
    o.color = p2_color.sample(linear_clamp, uv, level(0));
    o.mask  = (u.frame_info.y > 0.5f) ? p2_mask.sample(linear_clamp, uv, level(0)).r : 1.0f;
    return o;
}

// -----------------------------------------------------------------------------
// Pass 3A: Mask Temporal EMA Stabilization + Dual-Kawase Downsample / Upsample
// -----------------------------------------------------------------------------
struct KawaseUniforms {
    float4 k_params; // x=1/dst_w, y=1/dst_h, z=offset_scale, w=has_prev_mask
};

fragment float ps_mask_temporal_ema(
    VSQuadOut in [[stage_in]],
    constant KawaseUniforms& u [[buffer(0)]],
    texture2d<float> src0 [[texture(0)]],
    texture2d<float> prev_tex [[texture(1)]],
    sampler linear_clamp [[sampler(0)]]) {
    float cur = src0.sample(linear_clamp, in.uv, level(0)).r;
    if (u.k_params.w < 0.5f) {
        return cur;
    }
    float prev = prev_tex.sample(linear_clamp, in.uv, level(0)).r;
    float diff = abs(cur - prev);
    float alpha = clamp(0.28f + 2.4f * diff, 0.28f, 0.96f);
    return mix(prev, cur, alpha);
}

constant float2 kKawasePremulTaps[5] = {
    float2( 0.0f,  0.0f),
    float2(-1.0f, -1.0f),
    float2( 1.0f, -1.0f),
    float2(-1.0f,  1.0f),
    float2( 1.0f,  1.0f)
};
constant float kKawasePremulWeights[5] = { 4.0f, 1.0f, 1.0f, 1.0f, 1.0f };

// Foreground-stripped premultiplied Kawase first downsample: (rgb*(1-m), 1-m)
fragment float4 ps_kawase_down_bg_premul(
    VSQuadOut in [[stage_in]],
    constant KawaseUniforms& u [[buffer(0)]],
    texture2d<float> src_color [[texture(0)]],
    texture2d<float> src_mask  [[texture(1)]],
    sampler linear_clamp [[sampler(0)]]) {
    float2 uv = in.uv;
    float2 hp = u.k_params.xy * u.k_params.z;
    bool has_mask = (u.k_params.w > 0.5f);
    float3 sum_rgb = float3(0.0f);
    float sum_w = 0.0f;
    for (int i = 0; i < 5; ++i) {
        float2 suv = clamp(uv + kKawasePremulTaps[i] * hp, 0.0f, 1.0f);
        float3 c = src_color.sample(linear_clamp, suv, level(0)).rgb;
        float bg_w = has_mask
            ? saturate(1.0f - src_mask.sample(linear_clamp, suv, level(0)).r)
            : 1.0f;
        float w = kKawasePremulWeights[i] * bg_w;
        sum_rgb += c * w;
        sum_w += w;
    }
    return float4(sum_rgb * 0.125f, sum_w * 0.125f);
}

fragment float4 ps_kawase_down(
    VSQuadOut in [[stage_in]],
    constant KawaseUniforms& u [[buffer(0)]],
    texture2d<float> src0 [[texture(0)]],
    sampler linear_clamp [[sampler(0)]]) {
    float2 uv = in.uv;
    float2 hp = u.k_params.xy * u.k_params.z;
    float4 sum = src0.sample(linear_clamp, uv, level(0)) * 4.0f;
    sum += src0.sample(linear_clamp, uv + float2(-hp.x, -hp.y), level(0));
    sum += src0.sample(linear_clamp, uv + float2( hp.x, -hp.y), level(0));
    sum += src0.sample(linear_clamp, uv + float2(-hp.x,  hp.y), level(0));
    sum += src0.sample(linear_clamp, uv + float2( hp.x,  hp.y), level(0));
    return sum * 0.125f;
}

fragment float4 ps_kawase_up(
    VSQuadOut in [[stage_in]],
    constant KawaseUniforms& u [[buffer(0)]],
    texture2d<float> src0 [[texture(0)]],
    sampler linear_clamp [[sampler(0)]]) {
    float2 uv = in.uv;
    float2 hp = u.k_params.xy * u.k_params.z;
    float4 sum = float4(0.0f);
    sum += src0.sample(linear_clamp, uv + float2(-hp.x * 2.0f, 0.0f), level(0));
    sum += src0.sample(linear_clamp, uv + float2(-hp.x,  hp.y), level(0)) * 2.0f;
    sum += src0.sample(linear_clamp, uv + float2( 0.0f,  hp.y * 2.0f), level(0));
    sum += src0.sample(linear_clamp, uv + float2( hp.x,  hp.y), level(0)) * 2.0f;
    sum += src0.sample(linear_clamp, uv + float2( hp.x * 2.0f, 0.0f), level(0));
    sum += src0.sample(linear_clamp, uv + float2( hp.x, -hp.y), level(0)) * 2.0f;
    sum += src0.sample(linear_clamp, uv + float2( 0.0f, -hp.y * 2.0f), level(0));
    sum += src0.sample(linear_clamp, uv + float2(-hp.x, -hp.y), level(0)) * 2.0f;
    return sum / 12.0f;
}

// -----------------------------------------------------------------------------
// Pass 3B: Guided Bilateral Feathering + Virtual Background Compositing
// -----------------------------------------------------------------------------
struct Pass3Uniforms {
    float4 bg_params;   // x=mode (0=off,1=blur,2=image,3=plugin), y=blur_strength, z=edge_feather, w=has_mask
    float4 tex_info;    // x=frame_w, y=frame_h, z=mask_w, w=mask_h
    float4 bg_uv_xform; // x=scale_x, y=scale_y, z=offset_x, w=offset_y
    float4 flags;       // x=has_bg_image, y=privacy_shield, z=0, w=0
};

static inline float guided_bilateral_mask(
    float2 uv,
    float3 fg_rgb,
    constant Pass3Uniforms& u,
    texture2d<float> fg_tex,
    texture2d<float> mask_tex,
    sampler linear_clamp) {
    if (u.bg_params.w < 0.5f) {
        return 1.0f;
    }
    float center_luma = dot(fg_rgb, float3(0.299f, 0.587f, 0.114f));
    float2 mask_step = 1.0f / max(u.tex_info.zw, float2(64.0f, 64.0f));
    float2 fg_step   = 1.0f / max(u.tex_info.xy, float2(64.0f, 64.0f));

    float sum_w = 0.0f;
    float sum_m = 0.0f;
    const float inv_sigma_luma2 = 1.0f / 0.020f;

    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            float2 off = float2(float(dx), float(dy));
            float m = mask_tex.sample(linear_clamp, clamp(uv + off * mask_step, 0.0f, 1.0f), level(0)).r;
            float3 n_rgb = fg_tex.sample(linear_clamp, clamp(uv + off * fg_step * 2.0f, 0.0f, 1.0f), level(0)).rgb;
            float n_luma = dot(n_rgb, float3(0.299f, 0.587f, 0.114f));
            float dl = n_luma - center_luma;
            float w_spatial = (dx == 0 && dy == 0) ? 0.25f : ((dx == 0 || dy == 0) ? 0.125f : 0.0625f);
            float w = w_spatial * exp(-dl * dl * inv_sigma_luma2);
            sum_m += m * w;
            sum_w += w;
        }
    }
    float guided = (sum_w > 1e-5f) ? (sum_m / sum_w) : mask_tex.sample(linear_clamp, uv, level(0)).r;
    float ef = saturate(u.bg_params.z);
    float lo = mix(0.46f, 0.28f, ef);
    float hi = mix(0.66f, 0.94f, ef);
    return smoothstep(lo, hi, guided);
}

fragment float4 ps_pass3_composite(
    VSQuadOut in [[stage_in]],
    constant Pass3Uniforms& u [[buffer(0)]],
    texture2d<float> p3_fg       [[texture(0)]],
    texture2d<float> p3_mask     [[texture(1)]],
    texture2d<float> p3_blur     [[texture(2)]],
    texture2d<float> p3_bg_image [[texture(3)]],
    sampler linear_clamp [[sampler(0)]]) {
    float2 uv = in.uv;
    float3 fg = p3_fg.sample(linear_clamp, uv, level(0)).rgb;
    int mode = int(u.bg_params.x);

    if (mode != 1 && mode != 2) {
        return float4(fg, 1.0f);
    }

    bool shield_active = (u.flags.y > 0.5f && u.bg_params.w < 0.5f);
    float alpha = shield_active
        ? 0.0f
        : guided_bilateral_mask(uv, fg, u, p3_fg, p3_mask, linear_clamp);
    float3 bg = fg;
    if (mode == 1) {
        float4 blur_premul = p3_blur.sample(linear_clamp, uv, level(0));
        float bw = blur_premul.a;
        float3 unpremul = saturate(blur_premul.rgb / max(bw, 0.015f));
        float3 blurred = mix(fg, unpremul, smoothstep(0.005f, 0.04f, bw));
        float blur_amt = shield_active ? 1.0f : saturate(u.bg_params.y);
        bg = mix(fg, blurred, blur_amt);
    } else if (mode == 2) {
        if (u.flags.x > 0.5f) {
            float2 bg_uv = uv * u.bg_uv_xform.xy + u.bg_uv_xform.zw;
            bg = p3_bg_image.sample(linear_clamp, clamp(bg_uv, 0.0f, 1.0f), level(0)).rgb;
        } else {
            float4 blur_premul = p3_blur.sample(linear_clamp, uv, level(0));
            float bw = blur_premul.a;
            float3 unpremul = saturate(blur_premul.rgb / max(bw, 0.015f));
            bg = mix(fg, unpremul, smoothstep(0.005f, 0.04f, bw));
        }
    }
    // 8-tap Color-Line Despill along hair/edge alpha band (matches DX11/GL desktop).
    bool has_mask_on = (u.bg_params.w > 0.5f);
    float3 fg_clean = fg;
    if (has_mask_on && alpha > 0.02f && alpha < 0.992f) {
        float px_scale = max(1.0f, u.tex_info.y / 720.0f);
        float2 fg_px = px_scale / max(u.tex_info.xy, float2(64.0f, 64.0f));
        constant float2 kDecontamOffs[8] = {
            float2(-4.0f,  0.0f), float2( 4.0f,  0.0f),
            float2( 0.0f, -4.0f), float2( 0.0f,  4.0f),
            float2(-5.6f, -5.6f), float2( 5.6f, -5.6f),
            float2(-5.6f,  5.6f), float2( 5.6f,  5.6f)
        };
        float3 s_rgbs[8];
        float s_ms[8];
        float3 b_sum = float3(0.0f);
        float b_w = 0.0f;
        for (int i = 0; i < 8; ++i) {
            float2 s_uv = clamp(uv + kDecontamOffs[i] * fg_px, 0.0f, 1.0f);
            s_ms[i] = p3_mask.sample(linear_clamp, s_uv, level(0)).r;
            s_rgbs[i] = p3_fg.sample(linear_clamp, s_uv, level(0)).rgb;
            float bw = 1.0f - smoothstep(0.02f, 0.18f, s_ms[i]);
            b_sum += s_rgbs[i] * bw;
            b_w += bw;
        }
        float3 b_mean = (b_w > 0.15f) ? (b_sum / b_w) : float3(0.0f);
        float3 f_sum = float3(0.0f);
        float f_w = 0.0f;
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
                float3 despill_target = mix(f_mean, f_unmix, smoothstep(0.15f, 0.55f, alpha));
                float decontam_mix = (1.0f - smoothstep(0.32f, 0.96f, alpha)) * 0.84f;
                float fg_y = dot(fg, float3(0.299f, 0.587f, 0.114f));
                float fm_y = dot(f_mean, float3(0.299f, 0.587f, 0.114f));
                float bm_y = dot(b_mean, float3(0.299f, 0.587f, 0.114f));
                float backlit_rim = smoothstep(0.18f, 0.38f, bm_y - fm_y) *
                                    smoothstep(0.04f, 0.16f, fg_y - fm_y) *
                                    (1.0f - smoothstep(0.18f, 0.42f, fm_y));
                float rim_mix = max(decontam_mix, backlit_rim * (1.0f - smoothstep(0.88f, 0.992f, alpha)) * 0.78f);
                float3 clean_target = mix(despill_target, f_mean, backlit_rim * 0.75f);
                fg_clean = mix(fg, clean_target, rim_mix);
            } else {
                float decontam_mix = (1.0f - smoothstep(0.25f, 0.92f, alpha)) * 0.72f;
                fg_clean = mix(fg, f_mean, decontam_mix);
            }
        }
    }
    return float4(mix(bg, fg_clean, alpha), 1.0f);
}

// -----------------------------------------------------------------------------
// Pass 3C: GPU-only RGB -> NV12 (Y + UV planes) for zero-readback CVPixelBuffer
// -----------------------------------------------------------------------------
struct Nv12Uniforms {
    float4 nv12_params; // x=1/width, y=1/height, z=matrix (1=601,2=709,3=2020), w=full_range (0/1)
};

static inline void get_rgb_to_yuv_row(int matrix_id, thread float3& ky, thread float3& ku, thread float3& kv) {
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

fragment float ps_rgba_to_nv12_y(
    VSQuadOut in [[stage_in]],
    constant Nv12Uniforms& u [[buffer(0)]],
    texture2d<float> src_rgba [[texture(0)]],
    sampler linear_clamp [[sampler(0)]]) {
    float3 rgb = src_rgba.sample(linear_clamp, in.uv, level(0)).rgb;
    float3 ky, ku, kv;
    get_rgb_to_yuv_row(int(u.nv12_params.z), ky, ku, kv);
    float y = dot(ky, rgb);
    if (u.nv12_params.w < 0.5f) {
        y = (16.0f / 255.0f) + y * (219.0f / 255.0f);
    }
    return saturate(y);
}

fragment float2 ps_rgba_to_nv12_uv(
    VSQuadOut in [[stage_in]],
    constant Nv12Uniforms& u [[buffer(0)]],
    texture2d<float> src_rgba [[texture(0)]],
    sampler linear_clamp [[sampler(0)]]) {
    float2 hs = 0.5f * u.nv12_params.xy;
    float3 c0 = src_rgba.sample(linear_clamp, clamp(in.uv + float2(-hs.x, -hs.y), 0.0f, 1.0f), level(0)).rgb;
    float3 c1 = src_rgba.sample(linear_clamp, clamp(in.uv + float2( hs.x, -hs.y), 0.0f, 1.0f), level(0)).rgb;
    float3 c2 = src_rgba.sample(linear_clamp, clamp(in.uv + float2(-hs.x,  hs.y), 0.0f, 1.0f), level(0)).rgb;
    float3 c3 = src_rgba.sample(linear_clamp, clamp(in.uv + float2( hs.x,  hs.y), 0.0f, 1.0f), level(0)).rgb;
    float3 rgb = 0.25f * (c0 + c1 + c2 + c3);

    float3 ky, ku, kv;
    get_rgb_to_yuv_row(int(u.nv12_params.z), ky, ku, kv);
    float u_val = dot(ku, rgb);
    float v_val = dot(kv, rgb);
    if (u.nv12_params.w < 0.5f) {
        u_val = (128.0f / 255.0f) + u_val * (224.0f / 255.0f);
        v_val = (128.0f / 255.0f) + v_val * (224.0f / 255.0f);
    } else {
        u_val = 0.5f + u_val;
        v_val = 0.5f + v_val;
    }
    return saturate(float2(u_val, v_val));
}
