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
    float4 frame_size;        // x=width, y=height, z=1/width, w=1/height
    uint4  meta_counts;       // x=active_faces (0..2), y=beauty_enabled, z=has_semantic_mask, w=has_lowfreq
    float4 extra_beauty;      // x=eff_backlight, y=shadow_cap, z=teeth_whiten, w=eye_brighten
    float4 adaptive_params;   // x=tracking_confidence_fade, y=estimated_noise, z=0, w=0
    float4 ellipses[12];      // xy=center, zw=radius
    float4 ellipse_trig[12];  // x=cos(a), y=sin(a), z=inv_rx, w=inv_ry
};

static inline float3 decode_input_rgb(
    float2 uv,
    constant Pass1Uniforms& u,
    texture2d<float> plane0,
    texture2d<float> plane1,
    texture2d<float> plane2,
    sampler linear_clamp) {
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

constant float2 kPrepassOffsets[8] = {
    float2( 1.0f,  0.0f), float2(-1.0f,  0.0f),
    float2( 0.0f,  1.0f), float2( 0.0f, -1.0f),
    float2( 1.0f,  1.0f), float2(-1.0f,  1.0f),
    float2( 1.0f, -1.0f), float2(-1.0f, -1.0f)
};

fragment float4 ps_prepass_skin_lowfreq(
    VSQuadOut in [[stage_in]],
    constant Pass1Uniforms& u [[buffer(0)]],
    texture2d<float> plane0 [[texture(0)]],
    texture2d<float> plane1 [[texture(1)]],
    texture2d<float> plane2 [[texture(2)]],
    sampler linear_clamp [[sampler(0)]]) {
    float2 uv = in.uv;
    float3 center = decode_input_rgb(uv, u, plane0, plane1, plane2, linear_clamp);
    float smooth_amt = saturate(u.beauty_params.x);
    float noise_amt = saturate(u.adaptive_params.y);
    float sigma_r = 0.08f + 0.06f * smooth_amt + 0.06f * noise_amt;
    float inv_two_sigma2 = 1.0f / max(0.004f, 2.0f * sigma_r * sigma_r);
    float2 px = u.frame_size.zw;
    float2 s1 = px * 2.5f;
    float2 s2 = px * 4.5f;

    float3 sum = center * 1.5f;
    float wsum = 1.5f;
    for (int i = 0; i < 8; ++i) {
        float2 off = (i < 4) ? (kPrepassOffsets[i] * s1) : (kPrepassOffsets[i] * s2);
        float3 s = decode_input_rgb(clamp(uv + off, 0.0f, 1.0f), u, plane0, plane1, plane2, linear_clamp);
        float3 d = s - center;
        float spatial = (i < 4) ? 1.0f : 0.75f;
        float w = spatial * exp(-dot(d, d) * inv_two_sigma2);
        sum += s * w;
        wsum += w;
    }
    return float4(saturate(sum / max(wsum, 1e-4f)), 1.0f);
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
    float noise_amt = saturate(u.adaptive_params.y);
    bool has_sem = (u.meta_counts.z != 0u);
    bool has_lowfreq = (u.meta_counts.w != 0u);
    float4 sem = has_sem ? semantic_mask_tex.sample(linear_clamp, uv, level(0)) : float4(0.0f);
    float3 low_freq = has_lowfreq ? skin_lowfreq_tex.sample(linear_clamp, uv, level(0)).rgb : orig;

    float3 mask_rgb = has_lowfreq ? low_freq : orig;
    float mask_luma = dot(mask_rgb, float3(0.299f, 0.587f, 0.114f));
    float skin_core = compute_skin_core(mask_rgb);
    float skin_prob = has_sem
        ? saturate(skin_core + 0.15f * smoothstep(0.08f, 0.25f, mask_luma))
        : skin_core;
    // Joint semantic skin mask: FaceOval * skin_prob * (1 - protect) * conf_fade
    float face_oval = has_sem ? sem.r : 1.0f;
    float skin_mask = saturate(face_oval * skin_prob * (1.0f - feat_prot) * conf_fade);
    float lip_score = (mask_rgb.r - mask_rgb.g) - 1.3f * max(0.0f, mask_rgb.g - mask_rgb.b);
    float lip_guard = 1.0f - 0.85f * mouth_region * smoothstep(0.145f, 0.225f, lip_score);
    float orig_luma = dot(orig, float3(0.299f, 0.587f, 0.114f));
    float orig_cb = 0.5f - 0.168736f * orig.r - 0.331264f * orig.g + 0.5f * orig.b;
    float orig_cr = 0.5f + 0.5f * orig.r - 0.418688f * orig.g - 0.081312f * orig.b;
    float dark_achrom = (1.0f - smoothstep(0.18f, 0.36f, orig_luma)) *
                        (1.0f - smoothstep(0.08f, 0.15f, orig_cr - orig_cb));
    float near_black = 1.0f - smoothstep(0.10f, 0.21f, orig_luma);
    float dark_hair_guard = max(dark_achrom, near_black);
    float tone_skin_mask = has_sem
        ? saturate(face_oval * (0.08f + 0.92f * skin_prob) * lip_guard * (1.0f - 0.78f * dark_hair_guard) * conf_fade)
        : saturate(skin_prob * lip_guard * (1.0f - 0.78f * dark_hair_guard));

    float3 result = orig;
    float3 blur4 = orig;
    float2 px = u.frame_size.zw;

    // 1. Noise-adaptive dual-frequency skin smoothing + local detail basis
    if (smooth_amt > 1e-4f || sharp_amt > 1e-4f || eye_amt > 1e-4f) {
        float2 step1 = px * (1.15f + 1.85f * smooth_amt);
        float2 step2 = step1 * 1.75f;
        float3 s0 = decode_input_rgb(clamp(uv + float2(step1.x, 0.0f), 0.0f, 1.0f), u, plane0, plane1, plane2, linear_clamp);
        float3 s1 = decode_input_rgb(clamp(uv - float2(step1.x, 0.0f), 0.0f, 1.0f), u, plane0, plane1, plane2, linear_clamp);
        float3 s2 = decode_input_rgb(clamp(uv + float2(0.0f, step1.y), 0.0f, 1.0f), u, plane0, plane1, plane2, linear_clamp);
        float3 s3 = decode_input_rgb(clamp(uv - float2(0.0f, step1.y), 0.0f, 1.0f), u, plane0, plane1, plane2, linear_clamp);
        blur4 = 0.25f * (s0 + s1 + s2 + s3);

        if (smooth_amt > 1e-4f) {
            float3 s4 = decode_input_rgb(clamp(uv + float2( step2.x,  step2.y), 0.0f, 1.0f), u, plane0, plane1, plane2, linear_clamp);
            float3 s5 = decode_input_rgb(clamp(uv + float2(-step2.x,  step2.y), 0.0f, 1.0f), u, plane0, plane1, plane2, linear_clamp);
            float3 s6 = decode_input_rgb(clamp(uv + float2( step2.x, -step2.y), 0.0f, 1.0f), u, plane0, plane1, plane2, linear_clamp);
            float3 s7 = decode_input_rgb(clamp(uv + float2(-step2.x, -step2.y), 0.0f, 1.0f), u, plane0, plane1, plane2, linear_clamp);

            float sigma_r = 0.045f + 0.11f * smooth_amt + 0.075f * noise_amt;
            float inv_two_sigma2 = 1.0f / max(0.003f, 2.0f * sigma_r * sigma_r);
            float3 sum_bilat = orig;
            float w_sum = 1.0f;
            float3 d;
            float w;

            d = s0 - orig; w = exp(-dot(d, d) * inv_two_sigma2); sum_bilat += s0 * w; w_sum += w;
            d = s1 - orig; w = exp(-dot(d, d) * inv_two_sigma2); sum_bilat += s1 * w; w_sum += w;
            d = s2 - orig; w = exp(-dot(d, d) * inv_two_sigma2); sum_bilat += s2 * w; w_sum += w;
            d = s3 - orig; w = exp(-dot(d, d) * inv_two_sigma2); sum_bilat += s3 * w; w_sum += w;
            d = s4 - orig; w = exp(-dot(d, d) * inv_two_sigma2) * 0.75f; sum_bilat += s4 * w; w_sum += w;
            d = s5 - orig; w = exp(-dot(d, d) * inv_two_sigma2) * 0.75f; sum_bilat += s5 * w; w_sum += w;
            d = s6 - orig; w = exp(-dot(d, d) * inv_two_sigma2) * 0.75f; sum_bilat += s6 * w; w_sum += w;
            d = s7 - orig; w = exp(-dot(d, d) * inv_two_sigma2) * 0.75f; sum_bilat += s7 * w; w_sum += w;

            float3 bilat = sum_bilat / max(w_sum, 1e-4f);
            float3 lf_ref = has_lowfreq ? low_freq : bilat;
            float3 lf_diff = lf_ref - bilat;
            float lf_edge_w = exp(-dot(lf_diff, lf_diff) * (inv_two_sigma2 * 1.4f));
            float3 guided_base = mix(bilat, lf_ref, lf_edge_w * (0.45f + 0.35f * smooth_amt));

            float micro_y = dot(orig - bilat, float3(0.299f, 0.587f, 0.114f));
            float tex_clamp = mix(0.045f, 0.015f, noise_amt);
            float clean_tex = clamp(micro_y, -tex_clamp, tex_clamp);
            float tex_keep = mix(0.32f, 0.06f, noise_amt) * (1.0f - 0.45f * smooth_amt);

            float3 smoothed = saturate(guided_base + float3(clean_tex * tex_keep));
            result = mix(result, smoothed, clamp(smooth_amt * skin_mask, 0.0f, 0.94f));
        }
    }

    // 2. Soft-Knee face backlight exposure compensation (excludes dark pupils, no black floor haze)
    if (bl_amt > 1e-4f) {
        float bl_w = saturate(bl_amt * tone_skin_mask);
        if (bl_w > 1e-4f) {
            float y = dot(result, float3(0.299f, 0.587f, 0.114f));
            float dark_guard = smoothstep(0.06f, 0.18f, y);
            float knee = (1.0f - y) * (1.0f - y) / (1.0f + 1.5f * y);
            float target_y = clamp(y + bl_w * dark_guard * 0.52f * knee, 0.0f, 0.98f);
            float max_gain = mix(2.15f, 1.55f, noise_amt);
            float gain = clamp(target_y / max(y, 0.025f), 1.0f, max_gain);
            float lift_blend = saturate((gain - 1.0f) * 3.0f);
            float3 lifted = result * gain;
            float3 soft_out = lifted / (float3(1.0f) + max(lifted - float3(0.88f), float3(0.0f)) * 0.65f);
            float3 final_lift = mix(lifted, soft_out, lift_blend);
            result = saturate(mix(result, final_lift, saturate(bl_w * dark_guard * 1.35f)));
        }
    }

    // 3. Under-eye tear-trough / nasolabial unidirectional dark-region low-frequency compensation
    if (has_sem && shadow_cap > 1e-4f) {
        float shadow_w = min(sem.g, shadow_cap) * conf_fade * (1.0f - 0.75f * feat_prot);
        if (shadow_w > 1e-4f) {
            float3 ref_skin = has_lowfreq ? low_freq : result;
            float cur_y = dot(result, float3(0.299f, 0.587f, 0.114f));
            float ref_y = dot(ref_skin, float3(0.299f, 0.587f, 0.114f));
            float deficit = max(0.0f, ref_y - cur_y);
            float fill_w = clamp(shadow_w * (0.45f + 2.4f * deficit), 0.0f, 0.78f);
            float3 target_col = mix(result, max(result, ref_skin), fill_w);
            float dark_w = smoothstep(0.05f, 0.18f, cur_y) * smoothstep(0.04f, 0.60f, 1.0f - cur_y);
            target_col += float3(0.058f, 0.048f, 0.035f) *
                          (shadow_w * dark_w * (0.55f + 1.8f * deficit));
            result = saturate(max(result, target_col));
        }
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
        result.r = saturate(result.r + r_weight * 0.112f * (1.0f - result.r * 0.5f));
        result.g = saturate(result.g - r_weight * 0.014f);
        result.b = saturate(result.b - r_weight * 0.026f);
        float lip_sel = saturate((1.0f - lip_guard) / 0.85f);
        float face_gate = has_sem ? saturate(max(sem.r, feat_prot) * conf_fade) : 1.0f;
        float lip_y = dot(result, float3(0.299f, 0.587f, 0.114f));
        float lip_v = rosy_amt * lip_sel * face_gate * smoothstep(0.14f, 0.32f, lip_y);
        result.r = saturate(result.r + lip_v * 0.055f * (1.0f - result.r * 0.5f));
        result.g = saturate(result.g + lip_v * 0.004f);
        result.b = saturate(result.b - lip_v * 0.024f);
    }

    // 6. Noise-attenuated detail sharpen (portrait/feature masked)
    if (sharp_amt > 1e-4f) {
        float raw_detail_y = dot(orig - blur4, float3(0.299f, 0.587f, 0.114f));
        float sharp_noise = saturate((noise_amt - 0.22f) / 0.55f) * (1.0f - feat_prot);
        float sharp_clamp = mix(0.16f, 0.022f, sharp_noise);
        float detail_y = clamp(raw_detail_y, -sharp_clamp, sharp_clamp);
        float sharp_mask = has_sem
            ? saturate(max(sem.r * 0.55f, feat_prot) * conf_fade)
            : saturate(max(skin_prob * 0.45f, feat_prot));
        float noise_atten = 1.0f - 0.65f * noise_amt * (1.0f - feat_prot);
        float detail_gain = sharp_amt * (0.45f + 0.35f * feat_prot) * sharp_mask * noise_atten;
        result = saturate(result + float3(detail_y * detail_gain));
    }

    // 7. 2D Hald/Strip LUT (applied BEFORE teeth/eye brightening so warm LUTs never yellow teeth; strict passthrough when has_lut < 0.5)
    if (lut_amt > 1e-4f) {
        float3 graded = sample_2d_lut(result, u.lut_params.y, lut_tex, linear_clamp);
        float lut_w = has_sem
            ? lut_amt * mix(0.30f, 1.0f, saturate(max(sem.r, feat_prot) * conf_fade))
            : lut_amt;
        lut_w *= (0.30f + 0.70f * lip_guard);
        result = mix(result, graded, lut_w);
    }

    // 8. Conservative teeth de-yellowing (post-LUT; excludes dark-red tongue, gums & dark cavity)
    if (has_sem && teeth_amt > 1e-4f) {
        float raw_teeth = min(sem.b, teeth_amt) * conf_fade;
        if (raw_teeth > 1e-4f) {
            float ty = dot(result, float3(0.299f, 0.587f, 0.114f));
            float cmax = max(result.r, max(result.g, result.b));
            float cmin = min(result.r, min(result.g, result.b));
            float sat = (cmax > 1e-4f) ? ((cmax - cmin) / cmax) : 0.0f;
            float w_luma = smoothstep(0.26f, 0.45f, ty);
            float w_not_red = 1.0f - smoothstep(0.06f, 0.16f, result.r - result.g);
            float w_sat = 1.0f - smoothstep(0.32f, 0.55f, sat);
            float teeth_w = raw_teeth * w_luma * w_not_red * w_sat;
            if (teeth_w > 1e-4f) {
                float3 deyellow = mix(result, float3(ty), clamp(teeth_w * 0.66f, 0.0f, 0.72f));
                deyellow.b = min(1.0f, deyellow.b + teeth_w * 0.055f * (1.0f - deyellow.b));
                deyellow += float3(teeth_w * 0.125f * (1.0f - ty));
                result = saturate(deyellow);
            }
        }
    }

    // 9. Subtle eye brightening (post-LUT; sclera clean-up + iris clarity + catchlight)
    if (has_sem && eye_amt > 1e-4f) {
        float eye_w = min(sem.a, eye_amt) * conf_fade;
        if (eye_w > 1e-4f) {
            float ey = dot(result, float3(0.299f, 0.587f, 0.114f));
            float cmax = max(result.r, max(result.g, result.b));
            float cmin = min(result.r, min(result.g, result.b));
            float sat = (cmax > 1e-4f) ? ((cmax - cmin) / cmax) : 0.0f;
            float sclera_w = smoothstep(0.35f, 0.65f, ey) * (1.0f - smoothstep(0.22f, 0.45f, sat));
            float3 eye_col = result + float3(eye_w * sclera_w * 0.12f * (1.0f - ey));
            eye_col = mix(eye_col, float3(dot(eye_col, float3(0.299f, 0.587f, 0.114f))), eye_w * sclera_w * 0.28f);
            float iris_w = smoothstep(0.08f, 0.25f, ey) * (1.0f - 0.5f * sclera_w);
            float3 eye_detail = orig - blur4;
            eye_col += eye_detail * (eye_w * iris_w * 0.72f * (1.0f - 0.5f * noise_amt));
            float catchlight = smoothstep(0.60f, 0.90f, ey);
            eye_col += float3(eye_w * catchlight * 0.11f);
            result = saturate(eye_col);
        }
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
    float feather = mix(0.03f, 0.24f, saturate(u.bg_params.z));
    return smoothstep(0.50f - feather, 0.50f + feather, guided);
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
    return float4(mix(bg, fg, alpha), 1.0f);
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
