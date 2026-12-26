// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

cbuffer BenchParams : register(b0)
{
    float4 param0; // x = frame_seed, y = inv_w, z = inv_h, w = gain
};

Texture2D<float4> gInputTex : register(t0);
SamplerState gLinearWrap : register(s0);

struct VSOut
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

VSOut VS_BenchQuad(uint vertexId : SV_VertexID)
{
    VSOut o;
    float2 uv = float2((vertexId << 1) & 2, vertexId & 2);
    o.uv = uv;
    o.pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}

float4 PS_BenchAluTex(VSOut input) : SV_Target
{
    const float2 invRes = param0.yz;
    const float seed = param0.x;
    const float gain = param0.w;

    const float2 off0 = float2(seed * 0.173, seed * 0.291);
    const float2 off1 = float2(invRes.x * 1.5, invRes.y * 0.5) + off0 * 0.5;
    const float2 off2 = float2(-invRes.x * 0.5, invRes.y * 1.5) - off0 * 0.25;
    const float2 off3 = float2(invRes.x * 2.5, -invRes.y * 1.5) + off0 * 0.75;

    // 4 bilinear texture samples exercising TMU and texture cache.
    const float4 t0 = gInputTex.Sample(gLinearWrap, input.uv + off0);
    const float4 t1 = gInputTex.Sample(gLinearWrap, input.uv + off1);
    const float4 t2 = gInputTex.Sample(gLinearWrap, input.uv + off2);
    const float4 t3 = gInputTex.Sample(gLinearWrap, input.uv + off3);

    float4 acc = t0 * 0.35 + t1 * 0.30 + t2 * 0.20 + t3 * 0.15;
    float4 kA = float4(1.000123, 0.999871, 1.000241, 0.999753) + seed * 0.0001;
    float4 kB = float4(0.00137, -0.00119, 0.00097, 0.00061) * gain;
    float4 kC = t1.yzwx * 0.01 + t2.zwxy * 0.01;

    // 64 float4 FMA iterations with swizzles and dynamic mixing (64 * 4 * 2 = 512 FLOPs/px).
    [loop]
    for (int i = 0; i < 64; ++i)
    {
        acc = mad(acc.yzxw, kA, kB);
        kB = mad(acc.wxyz, float4(0.9991, 1.0007, 0.9989, 1.0005), kC);
        acc = mad(acc, float4(0.9997, 0.9995, 1.0003, 0.9999), kB * 0.0005);
    }

    return saturate(abs(acc) * 0.5 + (t0 + t3) * 0.25);
}
