// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstring>
#include <string>

namespace livekit {
namespace dx11 {

using Microsoft::WRL::ComPtr;

// ----------------------------------------------------
// HLSL source constants
// ----------------------------------------------------

inline const char* kVertexShaderSource = R"(
struct VS_INPUT {
    float3 pos : POSITION;
    float2 uv  : TEXCOORD0;
};

cbuffer FrameTransform : register(b1) {
    int g_rotation;
    float3 g_transform_padding;
};

struct PS_INPUT {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

PS_INPUT main(VS_INPUT input) {
    PS_INPUT output;
    output.pos = float4(input.pos, 1.0f);
    if (g_rotation == 90) {
        output.uv = float2(input.uv.y, 1.0f - input.uv.x);
    } else if (g_rotation == 180) {
        output.uv = float2(1.0f - input.uv.x, 1.0f - input.uv.y);
    } else if (g_rotation == 270) {
        output.uv = float2(1.0f - input.uv.y, input.uv.x);
    } else {
        output.uv = input.uv;
    }
    return output;
}
)";

// I420 (YUV420P: 3 single-channel R8 grayscale textures)
inline const char* kPixelShaderI420Source = R"(
Texture2D    g_texY       : register(t0);
Texture2D    g_texU       : register(t1);
Texture2D    g_texV       : register(t2);
SamplerState g_sampler    : register(s0);
cbuffer DrawColor : register(b2) { float4 g_modulation; float g_opaque; float3 g_draw_padding; };

cbuffer YuvConversion : register(b0) {
    float4 g_yuv_to_rgb_row0;
    float4 g_yuv_to_rgb_row1;
    float4 g_yuv_to_rgb_row2;
    float4 g_yuv_offset;
};

struct PS_INPUT {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

float4 main(PS_INPUT input) : SV_TARGET {
    float3 yuv = float3(g_texY.Sample(g_sampler, input.uv).r,
                         g_texU.Sample(g_sampler, input.uv).r,
                         g_texV.Sample(g_sampler, input.uv).r) + g_yuv_offset.xyz;
    float3 rgb = float3(dot(g_yuv_to_rgb_row0.xyz, yuv),
                         dot(g_yuv_to_rgb_row1.xyz, yuv),
                         dot(g_yuv_to_rgb_row2.xyz, yuv));
    return float4(saturate(rgb), 1.0f) * g_modulation;
}
)";

// NV12 (Y as R8, UV as interleaved R8G8)
inline const char* kPixelShaderNV12Source = R"(
Texture2D    g_texY       : register(t0);
Texture2D    g_texUV      : register(t1);
SamplerState g_sampler    : register(s0);
cbuffer DrawColor : register(b2) { float4 g_modulation; float g_opaque; float3 g_draw_padding; };

cbuffer YuvConversion : register(b0) {
    float4 g_yuv_to_rgb_row0;
    float4 g_yuv_to_rgb_row1;
    float4 g_yuv_to_rgb_row2;
    float4 g_yuv_offset;
};

struct PS_INPUT {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

float4 main(PS_INPUT input) : SV_TARGET {
    float2 uv = g_texUV.Sample(g_sampler, input.uv).rg;
    float3 yuv = float3(g_texY.Sample(g_sampler, input.uv).r, uv.x, uv.y) + g_yuv_offset.xyz;
    float3 rgb = float3(dot(g_yuv_to_rgb_row0.xyz, yuv),
                         dot(g_yuv_to_rgb_row1.xyz, yuv),
                         dot(g_yuv_to_rgb_row2.xyz, yuv));
    return float4(saturate(rgb), 1.0f) * g_modulation;
}
)";

// Direct single-texture RGBA sampling
inline const char* kPixelShaderRGBASource = R"(
Texture2D    g_texRGBA    : register(t0);
SamplerState g_sampler    : register(s0);
cbuffer DrawColor : register(b2) { float4 g_modulation; float g_opaque; float3 g_draw_padding; };

struct PS_INPUT {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

float4 main(PS_INPUT input) : SV_TARGET {
    float4 rgba = g_texRGBA.Sample(g_sampler, input.uv);
    if (g_opaque != 0) rgba.a = 1;
    return rgba * g_modulation;
}
)";

// Tile chrome stays inside the native DX11 surface so Qt widgets never need
// to overlap the child HWND (the Windows airspace constraint).
inline const char* kPixelShaderSolidColorSource = R"(
cbuffer TileColor : register(b2) {
    float4 g_tile_color;
};

struct PS_INPUT {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

float4 main(PS_INPUT input) : SV_TARGET {
    return g_tile_color;
}
)";

inline const char* kVertexShaderSolidInstancedSource = R"(
struct VS_INST_INPUT {
    float3 pos      : POSITION;
    float2 uv       : TEXCOORD0;
    float4 ndc_rect : TEXCOORD1;
    float4 color    : COLOR0;
};
struct PS_INST_INPUT {
    float4 pos   : SV_POSITION;
    float4 color : COLOR0;
};
PS_INST_INPUT main(VS_INST_INPUT input) {
    PS_INST_INPUT output;
    float x = input.ndc_rect.x + input.uv.x * input.ndc_rect.z;
    float y = input.ndc_rect.y - input.uv.y * input.ndc_rect.w;
    output.pos = float4(x, y, 0.0f, 1.0f);
    output.color = input.color;
    return output;
}
)";

inline const char* kPixelShaderSolidInstancedSource = R"(
struct PS_INST_INPUT {
    float4 pos   : SV_POSITION;
    float4 color : COLOR0;
};
float4 main(PS_INST_INPUT input) : SV_TARGET {
    return input.color;
}
)";

// ----------------------------------------------------
// Compilation helper function
// ----------------------------------------------------
inline bool CompileShader(const char* source, const char* entryPoint, const char* target, ID3DBlob** blobOut) {
    ComPtr<ID3DBlob> errorBlob;
    UINT flags = D3DCOMPILE_ENABLE_STRICTNESS;
#if defined(_DEBUG)
    flags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#else
    flags |= D3DCOMPILE_OPTIMIZATION_LEVEL3;
#endif

    HRESULT hr = D3DCompile(
        source,
        strlen(source),
        nullptr,
        nullptr,
        D3D_COMPILE_STANDARD_FILE_INCLUDE,
        entryPoint,
        target,
        flags,
        0,
        blobOut,
        errorBlob.GetAddressOf()
    );

    if (FAILED(hr)) return false;
    return true;
}

} // namespace dx11
} // namespace livekit
