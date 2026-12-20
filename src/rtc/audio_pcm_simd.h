// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

#if defined(__SSE2__) || (defined(_MSC_VER) && (defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)))
#include <emmintrin.h>
#define COHAVORA_AUDIO_SIMD_SSE2 1
#elif defined(__ARM_NEON) || defined(__aarch64__)
#include <arm_neon.h>
#define COHAVORA_AUDIO_SIMD_NEON 1
#endif

namespace cohavora::simd {

inline void S16ToFloatNormalized(const int16_t* src, float* dst, std::size_t count) noexcept {
    if (!src || !dst || count == 0) {
        return;
    }
    constexpr float kInvScale = 1.0f / 32768.0f;
    std::size_t i = 0;

#if defined(COHAVORA_AUDIO_SIMD_SSE2)
    const __m128 v_scale = _mm_set1_ps(kInvScale);
    const __m128i v_zero = _mm_setzero_si128();
    for (; i + 8 <= count; i += 8) {
        const __m128i s16 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i));
        const __m128i lo32 = _mm_srai_epi32(_mm_unpacklo_epi16(v_zero, s16), 16);
        const __m128i hi32 = _mm_srai_epi32(_mm_unpackhi_epi16(v_zero, s16), 16);
        _mm_storeu_ps(dst + i, _mm_mul_ps(_mm_cvtepi32_ps(lo32), v_scale));
        _mm_storeu_ps(dst + i + 4, _mm_mul_ps(_mm_cvtepi32_ps(hi32), v_scale));
    }
#elif defined(COHAVORA_AUDIO_SIMD_NEON)
    for (; i + 8 <= count; i += 8) {
        const int16x8_t s16 = vld1q_s16(src + i);
        const float32x4_t lo = vmulq_n_f32(vcvtq_f32_s32(vmovl_s16(vget_low_s16(s16))), kInvScale);
        const float32x4_t hi = vmulq_n_f32(vcvtq_f32_s32(vmovl_s16(vget_high_s16(s16))), kInvScale);
        vst1q_f32(dst + i, lo);
        vst1q_f32(dst + i + 4, hi);
    }
#endif

    for (; i < count; ++i) {
        dst[i] = static_cast<float>(src[i]) * kInvScale;
    }
}

inline int16_t FloatNormalizedSampleToS16(float sample) noexcept {
    if (!std::isfinite(sample)) {
        return 0;
    }
    const float scaled = sample * 32768.0f;
    if (scaled >= 32767.0f) return 32767;
    if (scaled <= -32768.0f) return -32768;
    const long rounded = std::lrintf(scaled);
    if (rounded > 32767L) return 32767;
    if (rounded < -32768L) return -32768;
    return static_cast<int16_t>(rounded);
}

inline void FloatNormalizedToS16(const float* src, int16_t* dst, std::size_t count) noexcept {
    if (!src || !dst || count == 0) {
        return;
    }
    std::size_t i = 0;

#if defined(COHAVORA_AUDIO_SIMD_SSE2)
    const __m128 v_scale = _mm_set1_ps(32768.0f);
    const __m128 v_min = _mm_set1_ps(-32768.0f);
    const __m128 v_max = _mm_set1_ps(32767.0f);
    for (; i + 8 <= count; i += 8) {
        __m128 a = _mm_loadu_ps(src + i);
        __m128 b = _mm_loadu_ps(src + i + 4);
        // Zero NaN lanes before scaling/clamping.
        a = _mm_and_ps(a, _mm_cmpord_ps(a, a));
        b = _mm_and_ps(b, _mm_cmpord_ps(b, b));
        a = _mm_min_ps(_mm_max_ps(_mm_mul_ps(a, v_scale), v_min), v_max);
        b = _mm_min_ps(_mm_max_ps(_mm_mul_ps(b, v_scale), v_min), v_max);
        const __m128i ia = _mm_cvtps_epi32(a);
        const __m128i ib = _mm_cvtps_epi32(b);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i), _mm_packs_epi32(ia, ib));
    }
#elif defined(COHAVORA_AUDIO_SIMD_NEON)
    const float32x4_t v_min = vdupq_n_f32(-32768.0f);
    const float32x4_t v_max = vdupq_n_f32(32767.0f);
    for (; i + 8 <= count; i += 8) {
        float32x4_t a = vld1q_f32(src + i);
        float32x4_t b = vld1q_f32(src + i + 4);
        a = vreinterpretq_f32_u32(vandq_u32(vreinterpretq_u32_f32(a), vceqq_f32(a, a)));
        b = vreinterpretq_f32_u32(vandq_u32(vreinterpretq_u32_f32(b), vceqq_f32(b, b)));
        a = vminq_f32(vmaxq_f32(vmulq_n_f32(a, 32768.0f), v_min), v_max);
        b = vminq_f32(vmaxq_f32(vmulq_n_f32(b, 32768.0f), v_min), v_max);
#if defined(__aarch64__)
        const int32x4_t ia = vcvtnq_s32_f32(a);
        const int32x4_t ib = vcvtnq_s32_f32(b);
#else
        const int32x4_t ia = vcvtq_s32_f32(a);
        const int32x4_t ib = vcvtq_s32_f32(b);
#endif
        vst1q_s16(dst + i, vcombine_s16(vqmovn_s32(ia), vqmovn_s32(ib)));
    }
#endif

    for (; i < count; ++i) {
        dst[i] = FloatNormalizedSampleToS16(src[i]);
    }
}

} // namespace cohavora::simd
