// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

// Cohavora Desktop DirectX 11 3-Pass Zero-Readback Video Effect Shaders (SM 5.0).
// Passes:
//   Pass 1 (PS_Pass1_Beauty): YUV/RGBA decode + 6-ellipse facial feature protection
//                             + edge-preserving bilateral skin smoothing + whiten/rosiness/sharpen
//                             + 2D Hald/Strip LUT color grading.
//   Pass 2 (VS_MeshWarp + PS_Pass2_ReshapeWarp): 264-triangle 2D facial reshape mesh warp
//                             + quadratic radial eye enlargement, warping color & mask synchronously.
//   Pass 3 (PS_MaskTemporalEma + PS_KawaseDown/Up + PS_Pass3_Composite + PS_RgbaToNv12_Y/UV):
//                             Temporal EMA mask stabilization + Dual-Kawase blur pyramid
//                             + luma-guided bilateral mask feathering + virtual bg compositing
//                             + zero-readback GPU RGBA->NV12 encoding.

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
// Pass 1: Skin Beauty + Feature Protection + 2D Hald/Strip LUT
// -----------------------------------------------------------------------------
cbuffer Pass1Params : register(b0) {
    float4 p1_yuv_row0;
    float4 p1_yuv_row1;
    float4 p1_yuv_row2;
    float4 p1_yuv_offset;
    float4 p1_beauty_params;  // x=smooth, y=whiten, z=rosiness, w=sharpen
    float4 p1_lut_params;     // x=lut_strength, y=lut_grid_size, z=has_lut, w=input_format (0=RGBA,1=NV12,2=I420)
    float4 p1_frame_size;     // x=width, y=height, z=1/width, w=1/height
    uint4  p1_meta_counts;    // x=active_faces (0..2), y=beauty_enabled, z=0, w=0
    float4 p1_ellipses[12];   // xy=center, zw=reserved (aspect handled via trig/inv_r)
    float4 p1_ellipse_trig[12]; // x=cos(a), y=sin(a), z=inv_rx, w=inv_ry
};

Texture2D<float4> g_p1_plane0 : register(t0);
Texture2D<float4> g_p1_plane1 : register(t1);
Texture2D<float4> g_p1_plane2 : register(t2);
Texture2D<float4> g_p1_lut    : register(t3);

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

float ComputeSkinProbability(float3 rgb) {
    // BT.601 Cb/Cr normalized in [0, 1] centered at 0.5
    float cb = 0.5f - 0.168736f * rgb.r - 0.331264f * rgb.g + 0.5f * rgb.b;
    float cr = 0.5f + 0.5f * rgb.r - 0.418688f * rgb.g - 0.081312f * rgb.b;
    float w_cb = smoothstep(70.0f / 255.0f, 82.0f / 255.0f, cb) *
                 (1.0f - smoothstep(125.0f / 255.0f, 136.0f / 255.0f, cb));
    float w_cr = smoothstep(128.0f / 255.0f, 138.0f / 255.0f, cr) *
                 (1.0f - smoothstep(170.0f / 255.0f, 182.0f / 255.0f, cr));
    return saturate(0.25f + 0.75f * (w_cb * w_cr));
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

float4 PS_Pass1_Beauty(VSQuadOut input) : SV_Target {
    float2 uv = input.uv;
    float3 orig = DecodeInputRgb(uv);

    bool beauty_on = (p1_meta_counts.y != 0u);
    float smooth_amt = beauty_on ? p1_beauty_params.x : 0.0f;
    float whiten_amt = beauty_on ? p1_beauty_params.y : 0.0f;
    float rosy_amt   = beauty_on ? p1_beauty_params.z : 0.0f;
    float sharp_amt  = beauty_on ? p1_beauty_params.w : 0.0f;
    float lut_amt    = beauty_on ? p1_lut_params.x    : 0.0f;

    if (smooth_amt <= 1e-4f && whiten_amt <= 1e-4f && rosy_amt <= 1e-4f &&
        sharp_amt <= 1e-4f && lut_amt <= 1e-4f) {
        return float4(orig, 1.0f);
    }

    float feat_prot = ComputeFeatureProtection(uv);
    float skin_prob = ComputeSkinProbability(orig);
    float skin_mask = skin_prob * (1.0f - 0.90f * feat_prot);

    float3 result = orig;
    float2 px = p1_frame_size.zw;

    // 1. Edge-preserving bilateral skin smoothing + micro-detail preservation
    if (smooth_amt > 1e-4f || sharp_amt > 1e-4f) {
        static const float2 kInnerOffsets[4] = {
            float2(0.0f, -1.5f), float2(-1.5f, 0.0f),
            float2(1.5f,  0.0f), float2(0.0f,  1.5f)
        };
        static const float2 kOuterOffsets[8] = {
            float2(-2.2f, -2.2f), float2(0.0f, -3.0f), float2(2.2f, -2.2f),
            float2(-3.0f,  0.0f),                      float2(3.0f,  0.0f),
            float2(-2.2f,  2.2f), float2(0.0f,  3.0f), float2(2.2f,  2.2f)
        };
        float3 sum_bilat = orig;
        float w_sum = 1.0f;
        float3 sum_blur4 = 0.0f;
        float inv_sigma2 = 1.0f / max(0.004f, 0.022f + 0.075f * smooth_amt);
        float step_scale = 1.0f + 1.4f * smooth_amt;

        [unroll]
        for (int i = 0; i < 4; ++i) {
            float3 s = DecodeInputRgb(clamp(uv + kInnerOffsets[i] * px * step_scale, 0.0f, 1.0f));
            float3 d = s - orig;
            float w = exp(-dot(d, d) * inv_sigma2);
            sum_bilat += s * w;
            w_sum += w;
            sum_blur4 += s;
        }
        [unroll]
        for (int j = 0; j < 8; ++j) {
            float3 s = DecodeInputRgb(clamp(uv + kOuterOffsets[j] * px * step_scale, 0.0f, 1.0f));
            float3 d = s - orig;
            float w = 0.85f * exp(-dot(d, d) * inv_sigma2);
            sum_bilat += s * w;
            w_sum += w;
        }
        float3 bilat = sum_bilat / w_sum;
        result = lerp(orig, bilat, smooth_amt * skin_mask);

        if (sharp_amt > 1e-4f) {
            float3 blur4 = (sum_blur4 * 0.25f);
            float3 detail = orig - blur4;
            float detail_gain = sharp_amt * (0.45f + 0.35f * feat_prot);
            result = saturate(result + detail * detail_gain);
        }
    }

    // 2. Whitening (tone-mapped luminance lift preserving highlights)
    if (whiten_amt > 1e-4f) {
        float w_weight = whiten_amt * skin_mask;
        float3 lifted = result + w_weight * 0.25f * (1.0f - result) * (0.45f + 0.55f * result);
        result = saturate(lifted);
    }

    // 3. Rosiness (subtle warm cheek/skin blush)
    if (rosy_amt > 1e-4f) {
        float r_weight = rosy_amt * skin_mask;
        result.r = saturate(result.r + r_weight * 0.11f * (1.0f - result.r * 0.5f));
        result.g = saturate(result.g - r_weight * 0.015f);
        result.b = saturate(result.b - r_weight * 0.028f);
    }

    // 4. 2D Hald/Strip LUT (or clean filmic contrast S-curve fallback if no LUT texture bound)
    if (lut_amt > 1e-4f) {
        float3 graded = result;
        if (p1_lut_params.z > 0.5f) {
            graded = Sample2DLut(result, p1_lut_params.y);
        } else {
            // Subtle built-in clean natural portrait tone curve
            graded = result * result * (3.0f - 2.0f * result);
            graded = lerp(result, graded, 0.35f);
        }
        result = lerp(result, graded, lut_amt);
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
    float4 p3_flags;         // x=has_bg_image, y=has_pre_guided_mask, z=0, w=0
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
    float2 fg_step   = 1.0f / max(p3_tex_info.xy, float2(64.0f, 64.0f));

    float sum_w = 0.0f;
    float sum_m = 0.0f;
    const float inv_sigma_luma2 = 1.0f / 0.020f;

    [unroll]
    for (int dy = -1; dy <= 1; ++dy) {
        [unroll]
        for (int dx = -1; dx <= 1; ++dx) {
            float2 off = float2((float)dx, (float)dy);
            float m = g_p3_mask.SampleLevel(g_linear_clamp, clamp(uv + off * mask_step, 0.0f, 1.0f), 0);
            float3 n_rgb = g_p3_fg.SampleLevel(g_linear_clamp, clamp(uv + off * fg_step * 2.0f, 0.0f, 1.0f), 0).rgb;
            float n_luma = dot(n_rgb, float3(0.299f, 0.587f, 0.114f));
            float dl = n_luma - center_luma;
            float w_spatial = (dx == 0 && dy == 0) ? 0.25f : ((dx == 0 || dy == 0) ? 0.125f : 0.0625f);
            float w = w_spatial * exp(-dl * dl * inv_sigma_luma2);
            sum_m += m * w;
            sum_w += w;
        }
    }
    float guided = (sum_w > 1e-5f) ? (sum_m / sum_w) : g_p3_mask.SampleLevel(g_linear_clamp, uv, 0);
    float feather = lerp(0.03f, 0.24f, saturate(p3_bg_params.z));
    return smoothstep(0.50f - feather, 0.50f + feather, guided);
}

float4 PS_Pass3_Composite(VSQuadOut input) : SV_Target {
    float2 uv = input.uv;
    float3 fg = g_p3_fg.SampleLevel(g_linear_clamp, uv, 0).rgb;
    int mode = (int)p3_bg_params.x;

    if (mode != 1 && mode != 2) {
        return float4(fg, 1.0f);
    }

    float alpha = (p3_flags.y > 0.5f && p3_bg_params.w > 0.5f)
        ? g_p3_mask.SampleLevel(g_linear_clamp, uv, 0)
        : GuidedBilateralMask(uv, fg);
    float3 bg = fg;
    if (mode == 1) {
        float3 blurred = g_p3_blur.SampleLevel(g_linear_clamp, uv, 0).rgb;
        bg = lerp(fg, blurred, saturate(p3_bg_params.y));
    } else if (mode == 2) {
        if (p3_flags.x > 0.5f) {
            float2 bg_uv = uv * p3_bg_uv_xform.xy + p3_bg_uv_xform.zw;
            bg = g_p3_bg_image.SampleLevel(g_linear_clamp, clamp(bg_uv, 0.0f, 1.0f), 0).rgb;
        } else {
            bg = g_p3_blur.SampleLevel(g_linear_clamp, uv, 0).rgb;
        }
    }
    return float4(lerp(bg, fg, alpha), 1.0f);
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

groupshared float2 gs_h_tile[16][20]; // x=luma, y=mask

float2 SampleGuidedHorizSource(int2 coord, int2 max_coord) {
    int2 c = clamp(coord, int2(0, 0), max_coord);
    float3 rgb = g_cs_fg.Load(int3(c, 0)).rgb;
    float luma = dot(rgb, float3(0.299f, 0.587f, 0.114f));
    float2 uv = (float2(c) + 0.5f) * g_cs_params.xy;
    float m = g_cs_mask_in.SampleLevel(g_linear_clamp, uv, 0);
    return float2(luma, m);
}

[numthreads(16, 16, 1)]
void CS_GuidedMaskHoriz(
    uint3 dtid : SV_DispatchThreadID,
    uint3 gtid : SV_GroupThreadID) {
    int2 max_coord = int2((int)g_cs_dims.x - 1, (int)g_cs_dims.y - 1);
    int2 base_coord = int2((int)dtid.x, (int)dtid.y);

    gs_h_tile[gtid.y][gtid.x + 2] = SampleGuidedHorizSource(base_coord, max_coord);
    if (gtid.x < 2u) {
        gs_h_tile[gtid.y][gtid.x] =
            SampleGuidedHorizSource(base_coord - int2(2, 0), max_coord);
    }
    if (gtid.x >= 14u) {
        gs_h_tile[gtid.y][gtid.x + 4] =
            SampleGuidedHorizSource(base_coord + int2(2, 0), max_coord);
    }

    GroupMemoryBarrierWithGroupSync();

    if (dtid.x >= g_cs_dims.x || dtid.y >= g_cs_dims.y) {
        return;
    }

    float center_luma = gs_h_tile[gtid.y][gtid.x + 2].x;
    float inv_sigma2 = g_cs_params.w;
    float sum_w = 0.0f;
    float sum_m = 0.0f;
    [unroll]
    for (int k = -2; k <= 2; ++k) {
        float2 s = gs_h_tile[gtid.y][(int)gtid.x + 2 + k];
        float dl = s.x - center_luma;
        float w = kGuidedSepWeights[k + 2] * exp(-dl * dl * inv_sigma2);
        sum_m += s.y * w;
        sum_w += w;
    }
    float out_m = (sum_w > 1e-5f) ? (sum_m / sum_w) : gs_h_tile[gtid.y][gtid.x + 2].y;
    g_cs_mask_out[dtid.xy] = saturate(out_m);
}

groupshared float2 gs_v_tile[20][16]; // x=luma, y=horiz_mask

float2 SampleGuidedVertSource(int2 coord, int2 max_coord) {
    int2 c = clamp(coord, int2(0, 0), max_coord);
    float3 rgb = g_cs_fg.Load(int3(c, 0)).rgb;
    float luma = dot(rgb, float3(0.299f, 0.587f, 0.114f));
    float m = g_cs_mask_in.Load(int3(c, 0));
    return float2(luma, m);
}

[numthreads(16, 16, 1)]
void CS_GuidedMaskVert(
    uint3 dtid : SV_DispatchThreadID,
    uint3 gtid : SV_GroupThreadID) {
    int2 max_coord = int2((int)g_cs_dims.x - 1, (int)g_cs_dims.y - 1);
    int2 base_coord = int2((int)dtid.x, (int)dtid.y);

    gs_v_tile[gtid.y + 2][gtid.x] = SampleGuidedVertSource(base_coord, max_coord);
    if (gtid.y < 2u) {
        gs_v_tile[gtid.y][gtid.x] =
            SampleGuidedVertSource(base_coord - int2(0, 2), max_coord);
    }
    if (gtid.y >= 14u) {
        gs_v_tile[gtid.y + 4][gtid.x] =
            SampleGuidedVertSource(base_coord + int2(0, 2), max_coord);
    }

    GroupMemoryBarrierWithGroupSync();

    if (dtid.x >= g_cs_dims.x || dtid.y >= g_cs_dims.y) {
        return;
    }

    float center_luma = gs_v_tile[gtid.y + 2][gtid.x].x;
    float inv_sigma2 = g_cs_params.w;
    float sum_w = 0.0f;
    float sum_m = 0.0f;
    [unroll]
    for (int k = -2; k <= 2; ++k) {
        float2 s = gs_v_tile[(int)gtid.y + 2 + k][gtid.x];
        float dl = s.x - center_luma;
        float w = kGuidedSepWeights[k + 2] * exp(-dl * dl * inv_sigma2);
        sum_m += s.y * w;
        sum_w += w;
    }
    float guided = (sum_w > 1e-5f) ? (sum_m / sum_w) : gs_v_tile[gtid.y + 2][gtid.x].y;
    float feather = lerp(0.03f, 0.24f, saturate(g_cs_params.z));
    g_cs_mask_out[dtid.xy] = saturate(smoothstep(0.50f - feather, 0.50f + feather, guided));
}
