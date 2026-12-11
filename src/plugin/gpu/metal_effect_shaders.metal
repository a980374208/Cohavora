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
// Pass 1: Skin Beauty + Feature Protection + 2D Hald/Strip LUT
// -----------------------------------------------------------------------------
struct Pass1Uniforms {
    float4 yuv_row0;
    float4 yuv_row1;
    float4 yuv_row2;
    float4 yuv_offset;
    float4 beauty_params;     // x=smooth, y=whiten, z=rosiness, w=sharpen
    float4 lut_params;        // x=lut_strength, y=lut_grid_size, z=has_lut, w=input_format (0=RGBA/BGRA,1=NV12,2=I420)
    float4 frame_size;        // x=width, y=height, z=1/width, w=1/height
    uint4  meta_counts;       // x=active_faces (0..2), y=beauty_enabled, z=rotation_mode (0..3), w=0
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

static inline float compute_skin_probability(float3 rgb) {
    float cb = 0.5f - 0.168736f * rgb.r - 0.331264f * rgb.g + 0.5f * rgb.b;
    float cr = 0.5f + 0.5f * rgb.r - 0.418688f * rgb.g - 0.081312f * rgb.b;
    float w_cb = smoothstep(70.0f / 255.0f, 82.0f / 255.0f, cb) *
                 (1.0f - smoothstep(125.0f / 255.0f, 136.0f / 255.0f, cb));
    float w_cr = smoothstep(128.0f / 255.0f, 138.0f / 255.0f, cr) *
                 (1.0f - smoothstep(170.0f / 255.0f, 182.0f / 255.0f, cr));
    return saturate(0.25f + 0.75f * (w_cb * w_cr));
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
    sampler linear_clamp [[sampler(0)]]) {
    float2 uv = in.uv;
    float3 orig = decode_input_rgb(uv, u, plane0, plane1, plane2, linear_clamp);

    bool beauty_on = (u.meta_counts.y != 0u);
    float smooth_amt = beauty_on ? u.beauty_params.x : 0.0f;
    float whiten_amt = beauty_on ? u.beauty_params.y : 0.0f;
    float rosy_amt   = beauty_on ? u.beauty_params.z : 0.0f;
    float sharp_amt  = beauty_on ? u.beauty_params.w : 0.0f;
    float lut_amt    = beauty_on ? u.lut_params.x    : 0.0f;

    if (smooth_amt <= 1e-4f && whiten_amt <= 1e-4f && rosy_amt <= 1e-4f &&
        sharp_amt <= 1e-4f && lut_amt <= 1e-4f) {
        return float4(orig, 1.0f);
    }

    float feat_prot = compute_feature_protection(uv, u);
    float skin_prob = compute_skin_probability(orig);
    float skin_mask = skin_prob * (1.0f - 0.90f * feat_prot);

    float3 result = orig;
    float2 px = u.frame_size.zw;

    if (smooth_amt > 1e-4f || sharp_amt > 1e-4f) {
        constant float2 kOffsets[8] = {
            float2(-1.5f, -1.5f), float2(0.0f, -2.0f), float2(1.5f, -1.5f),
            float2(-2.0f,  0.0f),                      float2(2.0f,  0.0f),
            float2(-1.5f,  1.5f), float2(0.0f,  2.0f), float2(1.5f,  1.5f)
        };
        float3 sum_bilat = orig;
        float w_sum = 1.0f;
        float3 sum_blur4 = float3(0.0f);
        float inv_sigma2 = 1.0f / max(0.004f, 0.018f + 0.045f * smooth_amt);

        for (int i = 0; i < 8; ++i) {
            float3 s = decode_input_rgb(
                clamp(uv + kOffsets[i] * px * (1.0f + smooth_amt), 0.0f, 1.0f),
                u, plane0, plane1, plane2, linear_clamp);
            float3 d = s - orig;
            float dist2 = dot(d, d);
            float w = exp(-dist2 * inv_sigma2);
            sum_bilat += s * w;
            w_sum += w;
            if ((i & 1) != 0) {
                sum_blur4 += s;
            }
        }
        float3 bilat = sum_bilat / w_sum;
        result = mix(orig, bilat, smooth_amt * skin_mask);

        if (sharp_amt > 1e-4f) {
            float3 blur4 = sum_blur4 * 0.25f;
            float3 detail = orig - blur4;
            float detail_gain = sharp_amt * (0.45f + 0.35f * feat_prot);
            result = saturate(result + detail * detail_gain);
        }
    }

    if (whiten_amt > 1e-4f) {
        float w_weight = whiten_amt * skin_mask;
        float3 lifted = result + w_weight * 0.16f * (1.0f - result) * (0.45f + 0.55f * result);
        result = saturate(lifted);
    }

    if (rosy_amt > 1e-4f) {
        float r_weight = rosy_amt * skin_mask;
        result.r = saturate(result.r + r_weight * 0.075f * (1.0f - result.r * 0.5f));
        result.g = saturate(result.g - r_weight * 0.012f);
        result.b = saturate(result.b - r_weight * 0.024f);
    }

    if (lut_amt > 1e-4f) {
        float3 graded = result;
        if (u.lut_params.z > 0.5f) {
            graded = sample_2d_lut(result, u.lut_params.y, lut_tex, linear_clamp);
        } else {
            graded = result * result * (3.0f - 2.0f * result);
            graded = mix(result, graded, 0.35f);
        }
        result = mix(result, graded, lut_amt);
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
    float4 flags;       // x=has_bg_image, y=0, z=0, w=0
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

    float alpha = guided_bilateral_mask(uv, fg, u, p3_fg, p3_mask, linear_clamp);
    float3 bg = fg;
    if (mode == 1) {
        float3 blurred = p3_blur.sample(linear_clamp, uv, level(0)).rgb;
        bg = mix(fg, blurred, saturate(u.bg_params.y));
    } else if (mode == 2) {
        if (u.flags.x > 0.5f) {
            float2 bg_uv = uv * u.bg_uv_xform.xy + u.bg_uv_xform.zw;
            bg = p3_bg_image.sample(linear_clamp, clamp(bg_uv, 0.0f, 1.0f), level(0)).rgb;
        } else {
            bg = p3_blur.sample(linear_clamp, uv, level(0)).rgb;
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
