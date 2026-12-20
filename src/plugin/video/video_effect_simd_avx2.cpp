// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/video/video_effect_simd_avx2.h"

#if defined(__AVX2__)
#include <immintrin.h>
#endif

namespace cohavora::simd {

void BlendPlaneU8Avx2(
    const uint8_t* fg,
    const uint8_t* bg,
    const uint8_t* alpha,
    uint8_t* dst,
    size_t count) noexcept {
#if defined(__AVX2__)
    size_t i = 0;
    const __m256i v255 = _mm256_set1_epi16(255);
    const __m256i v127 = _mm256_set1_epi16(127);
    const __m256i v1 = _mm256_set1_epi16(1);
    for (; i + 16 <= count; i += 16) {
        const __m128i fg8 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(fg + i));
        const __m128i bg8 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(bg + i));
        const __m128i al8 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(alpha + i));
        const __m256i fg16 = _mm256_cvtepu8_epi16(fg8);
        const __m256i bg16 = _mm256_cvtepu8_epi16(bg8);
        const __m256i al16 = _mm256_cvtepu8_epi16(al8);
        const __m256i inv16 = _mm256_sub_epi16(v255, al16);
        __m256i u = _mm256_add_epi16(
            _mm256_add_epi16(_mm256_mullo_epi16(fg16, al16), _mm256_mullo_epi16(bg16, inv16)),
            v127);
        const __m256i res16 = _mm256_srli_epi16(
            _mm256_add_epi16(_mm256_add_epi16(u, v1), _mm256_srli_epi16(u, 8)), 8);
        const __m128i lo = _mm256_castsi256_si128(res16);
        const __m128i hi = _mm256_extracti128_si256(res16, 1);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i), _mm_packus_epi16(lo, hi));
    }
    if (i < count) {
        BlendPlaneU8Scalar(fg + i, bg + i, alpha + i, dst + i, count - i);
    }
#else
    BlendPlaneU8Scalar(fg, bg, alpha, dst, count);
#endif
}

void FloatToS16Avx2(const float* src, int16_t* dst, size_t count) noexcept {
#if defined(__AVX2__)
    size_t i = 0;
    const __m256 vmin = _mm256_set1_ps(-1.0f);
    const __m256 vmax = _mm256_set1_ps(1.0f);
    const __m256 vscale = _mm256_set1_ps(32767.0f);
    for (; i + 16 <= count; i += 16) {
        const __m256 f0 = _mm256_mul_ps(_mm256_min_ps(_mm256_max_ps(_mm256_loadu_ps(src + i), vmin), vmax), vscale);
        const __m256 f1 = _mm256_mul_ps(_mm256_min_ps(_mm256_max_ps(_mm256_loadu_ps(src + i + 8), vmin), vmax), vscale);
        const __m256i i0 = _mm256_cvtps_epi32(f0);
        const __m256i i1 = _mm256_cvtps_epi32(f1);
        __m256i packed = _mm256_packs_epi32(i0, i1);
        packed = _mm256_permute4x64_epi64(packed, _MM_SHUFFLE(3, 1, 2, 0));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i), packed);
    }
    if (i < count) {
        FloatToS16Scalar(src + i, dst + i, count - i);
    }
#else
    FloatToS16Scalar(src, dst, count);
#endif
}

void S16ToFloatAvx2(const int16_t* src, float* dst, size_t count) noexcept {
#if defined(__AVX2__)
    size_t i = 0;
    const __m256 vscale = _mm256_set1_ps(1.0f / 32768.0f);
    for (; i + 8 <= count; i += 8) {
        const __m128i s16 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i));
        const __m256i s32 = _mm256_cvtepi16_epi32(s16);
        const __m256 f32 = _mm256_mul_ps(_mm256_cvtepi32_ps(s32), vscale);
        _mm256_storeu_ps(dst + i, f32);
    }
    if (i < count) {
        S16ToFloatScalar(src + i, dst + i, count - i);
    }
#else
    S16ToFloatScalar(src, dst, count);
#endif
}

} // namespace cohavora::simd
