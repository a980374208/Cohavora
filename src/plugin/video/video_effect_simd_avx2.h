// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/platform/cpu_simd_dispatch.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace cohavora::simd {

// Isolated /arch:AVX2 translation unit entry points; callers MUST check
// cohavora::platform::HasAvx2() in a baseline TU before invoking directly.
void BlendPlaneU8Avx2(
    const uint8_t* fg,
    const uint8_t* bg,
    const uint8_t* alpha,
    uint8_t* dst,
    size_t count) noexcept;

void FloatToS16Avx2(
    const float* src,
    int16_t* dst,
    size_t count) noexcept;

void S16ToFloatAvx2(
    const int16_t* src,
    float* dst,
    size_t count) noexcept;

inline void BlendPlaneU8Scalar(
    const uint8_t* fg,
    const uint8_t* bg,
    const uint8_t* alpha,
    uint8_t* dst,
    size_t count) noexcept {
    for (size_t i = 0; i < count; ++i) {
        const uint32_t u = uint32_t{fg[i]} * alpha[i] + uint32_t{bg[i]} * (255u - alpha[i]) + 127u;
        dst[i] = static_cast<uint8_t>((u + 1u + (u >> 8)) >> 8);
    }
}

inline void FloatToS16Scalar(const float* src, int16_t* dst, size_t count) noexcept {
    for (size_t i = 0; i < count; ++i) {
        const float clamped = (std::clamp)(src[i], -1.0f, 1.0f);
        const int v = static_cast<int>(std::lrintf(clamped * 32767.0f));
        dst[i] = static_cast<int16_t>((std::clamp)(v, -32768, 32767));
    }
}

inline void S16ToFloatScalar(const int16_t* src, float* dst, size_t count) noexcept {
    constexpr float kScale = 1.0f / 32768.0f;
    for (size_t i = 0; i < count; ++i) {
        dst[i] = static_cast<float>(src[i]) * kScale;
    }
}

inline void BlendPlaneU8(
    const uint8_t* fg,
    const uint8_t* bg,
    const uint8_t* alpha,
    uint8_t* dst,
    size_t count) noexcept {
    if (platform::HasAvx2()) {
        BlendPlaneU8Avx2(fg, bg, alpha, dst, count);
    } else {
        BlendPlaneU8Scalar(fg, bg, alpha, dst, count);
    }
}

inline void FloatToS16(const float* src, int16_t* dst, size_t count) noexcept {
    if (platform::HasAvx2()) {
        FloatToS16Avx2(src, dst, count);
    } else {
        FloatToS16Scalar(src, dst, count);
    }
}

inline void S16ToFloat(const int16_t* src, float* dst, size_t count) noexcept {
    if (platform::HasAvx2()) {
        S16ToFloatAvx2(src, dst, count);
    } else {
        S16ToFloatScalar(src, dst, count);
    }
}

} // namespace cohavora::simd
