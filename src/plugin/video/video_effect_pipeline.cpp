// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/video/video_effect_pipeline.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <utility>

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#include <emmintrin.h>
#define COHAVORA_VEP_SIMD_SSE2 1
#elif defined(__ARM_NEON) || defined(__aarch64__)
#include <arm_neon.h>
#define COHAVORA_VEP_SIMD_NEON 1
#endif

#include "src/plugin/plugin_safe_mode.h"
#include "src/plugin/video/video_effect_simd_avx2.h"

namespace cohavora::plugin {
namespace {

uint64_t ElapsedUsSince(const std::chrono::steady_clock::time_point& t0) noexcept {
    const auto dt = std::chrono::steady_clock::now() - t0;
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(dt).count();
    return us > 0 ? static_cast<uint64_t>(us) : 0ULL;
}

uint32_t NativeKindToEffectCap(uint32_t frame_kind) noexcept {
    switch (frame_kind) {
        case LK_NATIVE_FRAME_DX11_SHARED_NV12:
            return COHAVORA_VIDEO_EFFECT_CAP_DX11_NATIVE;
        case LK_NATIVE_FRAME_ANDROID_AHARDWAREBUFFER:
        case LK_NATIVE_FRAME_OHOS_NATIVEBUFFER:
            return COHAVORA_VIDEO_EFFECT_CAP_GLES3_NATIVE;
        case LK_NATIVE_FRAME_LINUX_DMABUF:
            return COHAVORA_VIDEO_EFFECT_CAP_DMABUF_NATIVE;
        case LK_NATIVE_FRAME_METAL_CVPIXELBUFFER:
            return COHAVORA_VIDEO_EFFECT_CAP_METAL_NATIVE;
        default:
            return 0;
    }
}

void SampleCpuPixelRgb(const cohavora_video_cpu_frame_v1& frame,
                       uint32_t sx,
                       uint32_t sy,
                       uint8_t& out_r,
                       uint8_t& out_g,
                       uint8_t& out_b) noexcept {
    const uint32_t x = std::min(sx, frame.width - 1u);
    const uint32_t y = std::min(sy, frame.height - 1u);
    if (frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA &&
        frame.plane_count >= 1 && frame.planes[0].data != nullptr) {
        const uint8_t* p =
            frame.planes[0].data + size_t{y} * frame.planes[0].stride_bytes + size_t{x} * 4u;
        out_r = p[0];
        out_g = p[1];
        out_b = p[2];
        return;
    }
    if (frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_NV12 &&
        frame.plane_count >= 2 &&
        frame.planes[0].data != nullptr && frame.planes[1].data != nullptr) {
        const int y_val = static_cast<int>(
            frame.planes[0].data[size_t{y} * frame.planes[0].stride_bytes + x]);
        const uint8_t* uv = frame.planes[1].data +
                            size_t{y / 2u} * frame.planes[1].stride_bytes + size_t{x & ~1u};
        const int u = static_cast<int>(uv[0]) - 128;
        const int v = static_cast<int>(uv[1]) - 128;
        const int c = y_val - 16;
        out_r = static_cast<uint8_t>(std::clamp((298 * c + 409 * v + 128) >> 8, 0, 255));
        out_g = static_cast<uint8_t>(std::clamp((298 * c - 100 * u - 208 * v + 128) >> 8, 0, 255));
        out_b = static_cast<uint8_t>(std::clamp((298 * c + 516 * u + 128) >> 8, 0, 255));
        return;
    }
    if (frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_I420 &&
        frame.plane_count >= 3 &&
        frame.planes[0].data != nullptr &&
        frame.planes[1].data != nullptr &&
        frame.planes[2].data != nullptr) {
        const int y_val = static_cast<int>(
            frame.planes[0].data[size_t{y} * frame.planes[0].stride_bytes + x]);
        const uint32_t ux = x / 2u;
        const uint32_t uy = y / 2u;
        const int u = static_cast<int>(
            frame.planes[1].data[size_t{uy} * frame.planes[1].stride_bytes + ux]) - 128;
        const int v = static_cast<int>(
            frame.planes[2].data[size_t{uy} * frame.planes[2].stride_bytes + ux]) - 128;
        const int c = y_val - 16;
        out_r = static_cast<uint8_t>(std::clamp((298 * c + 409 * v + 128) >> 8, 0, 255));
        out_g = static_cast<uint8_t>(std::clamp((298 * c - 100 * u - 208 * v + 128) >> 8, 0, 255));
        out_b = static_cast<uint8_t>(std::clamp((298 * c + 516 * u + 128) >> 8, 0, 255));
        return;
    }
    out_r = 0;
    out_g = 0;
    out_b = 0;
}

uint8_t RgbToY(uint8_t r, uint8_t g, uint8_t b) noexcept {
    const int y = ((66 * r + 129 * g + 25 * b + 128) >> 8) + 16;
    return static_cast<uint8_t>(std::clamp(y, 16, 235));
}

void RgbToUv(uint8_t r, uint8_t g, uint8_t b, uint8_t& out_u, uint8_t& out_v) noexcept {
    const int u = ((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128;
    const int v = ((112 * r - 94 * g - 18 * b + 128) >> 8) + 128;
    out_u = static_cast<uint8_t>(std::clamp(u, 16, 240));
    out_v = static_cast<uint8_t>(std::clamp(v, 16, 240));
}

bool ValidateCpuFrameInput(const cohavora_video_cpu_frame_v1& frame) noexcept {
    if (frame.struct_size != sizeof(cohavora_video_cpu_frame_v1) ||
        frame.width == 0 || frame.height == 0) {
        return false;
    }
    const uint32_t cw = (frame.width + 1u) / 2u;
    const uint32_t ch = (frame.height + 1u) / 2u;
    if (frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA) {
        return frame.plane_count >= 1 &&
               frame.planes[0].data != nullptr &&
               frame.planes[0].stride_bytes >= frame.width * 4u;
    }
    if (frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_NV12) {
        return frame.plane_count >= 2 &&
               frame.planes[0].data != nullptr &&
               frame.planes[1].data != nullptr &&
               frame.planes[0].stride_bytes >= frame.width &&
               frame.planes[1].stride_bytes >= cw * 2u &&
               (frame.planes[1].height_samples == 0 || frame.planes[1].height_samples >= ch);
    }
    if (frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_I420) {
        return frame.plane_count >= 3 &&
               frame.planes[0].data != nullptr &&
               frame.planes[1].data != nullptr &&
               frame.planes[2].data != nullptr &&
               frame.planes[0].stride_bytes >= frame.width &&
               frame.planes[1].stride_bytes >= cw &&
               frame.planes[2].stride_bytes >= cw;
    }
    return false;
}

void CopyPlaneRowsLocal(uint8_t* dst,
                        uint32_t dst_stride,
                        const uint8_t* src,
                        uint32_t src_stride,
                        uint32_t rows,
                        uint32_t row_bytes) noexcept {
    for (uint32_t y = 0; y < rows; ++y) {
        std::memcpy(dst + size_t{y} * dst_stride, src + size_t{y} * src_stride, row_bytes);
    }
}

[[maybe_unused]] uint8_t SampleBilinearMask(const VideoEffectMaskView& mask,
                           uint32_t dst_x,
                           uint32_t dst_y,
                           uint32_t dst_w,
                           uint32_t dst_h,
                           float feather) noexcept {
    if (!mask.data || mask.width == 0 || mask.height == 0 || dst_w == 0 || dst_h == 0) {
        return 255u;
    }
    const uint32_t stride = mask.stride_bytes > 0 ? mask.stride_bytes : mask.width;
    const float fx = ((static_cast<float>(dst_x) + 0.5f) / static_cast<float>(dst_w)) *
                     static_cast<float>(mask.width) - 0.5f;
    const float fy = ((static_cast<float>(dst_y) + 0.5f) / static_cast<float>(dst_h)) *
                     static_cast<float>(mask.height) - 0.5f;
    const float cx = std::clamp(fx, 0.0f, static_cast<float>(mask.width - 1u));
    const float cy = std::clamp(fy, 0.0f, static_cast<float>(mask.height - 1u));
    const uint32_t x0 = static_cast<uint32_t>(cx);
    const uint32_t y0 = static_cast<uint32_t>(cy);
    const uint32_t x1 = std::min(x0 + 1u, mask.width - 1u);
    const uint32_t y1 = std::min(y0 + 1u, mask.height - 1u);
    const float tx = cx - static_cast<float>(x0);
    const float ty = cy - static_cast<float>(y0);

    const float v00 = static_cast<float>(mask.data[size_t{y0} * stride + x0]);
    const float v10 = static_cast<float>(mask.data[size_t{y0} * stride + x1]);
    const float v01 = static_cast<float>(mask.data[size_t{y1} * stride + x0]);
    const float v11 = static_cast<float>(mask.data[size_t{y1} * stride + x1]);
    const float top = v00 + (v10 - v00) * tx;
    const float bot = v01 + (v11 - v01) * tx;
    float alpha = (top + (bot - top) * ty) / 255.0f;

    const float edge_width = 0.08f + 0.25f * std::clamp(feather, 0.0f, 1.0f);
    const float low = std::max(0.0f, 0.5f - edge_width);
    const float high = std::min(1.0f, 0.5f + edge_width);
    if (high > low + 1e-4f) {
        if (alpha <= low) return 0u;
        if (alpha >= high) return 255u;
        const float t = std::clamp((alpha - low) / (high - low), 0.0f, 1.0f);
        alpha = t * t * (3.0f - 2.0f * t);
    }
    return static_cast<uint8_t>(std::clamp(std::lround(alpha * 255.0f), 0L, 255L));
}

struct BoxBlurDivParams {
    uint16_t mult;
    uint8_t shift;
};

// Exhaustively verified exact for all count in [2, 25] and sum in [0, count * 255]:
// (((uint32_t(sum) * mult) >> 16) >> shift) == sum / count.
inline constexpr std::array<BoxBlurDivParams, 26> kBoxBlurDivTable{{
    {0u, 0u},
    {0u, 0u},
    {32768u, 0u}, // c=2
    {21846u, 0u}, // c=3
    {16384u, 0u}, // c=4
    {13108u, 0u}, // c=5
    {10923u, 0u}, // c=6
    {9363u, 0u},  // c=7
    {8192u, 0u},  // c=8
    {7282u, 0u},  // c=9
    {6554u, 0u},  // c=10
    {5958u, 0u},  // c=11
    {5462u, 0u},  // c=12
    {5042u, 0u},  // c=13
    {4682u, 0u},  // c=14
    {4370u, 0u},  // c=15
    {4096u, 0u},  // c=16
    {7711u, 1u},  // c=17
    {3641u, 0u},  // c=18
    {6899u, 1u},  // c=19
    {3277u, 0u},  // c=20
    {3121u, 0u},  // c=21
    {2979u, 0u},  // c=22
    {5699u, 1u},  // c=23
    {2731u, 0u},  // c=24
    {5243u, 1u},  // c=25
}};

inline uint8_t ExactBoxBlurDiv(uint32_t sum, uint32_t count) noexcept {
    if (count <= 1u) {
        return static_cast<uint8_t>(sum);
    }
    const auto p = kBoxBlurDivTable[count];
    return static_cast<uint8_t>(((sum * p.mult) >> 16) >> p.shift);
}

inline uint8_t BlendPixelScalar(uint8_t fg, uint8_t bg, uint8_t alpha) noexcept {
    const uint32_t u = uint32_t{fg} * alpha + uint32_t{bg} * (255u - alpha) + 127u;
    return static_cast<uint8_t>((u + 1u + (u >> 8)) >> 8);
}

void BlendRowUniformBg(uint8_t* dst,
                       const uint8_t* src,
                       const uint8_t* alpha,
                       uint32_t width,
                       uint8_t bg) noexcept {
    uint32_t x = 0;
#if defined(COHAVORA_VEP_SIMD_SSE2)
    const __m128i zero = _mm_setzero_si128();
    const __m128i bg16 = _mm_set1_epi16(static_cast<short>(bg));
    const __m128i c255 = _mm_set1_epi16(255);
    const __m128i c127 = _mm_set1_epi16(127);
    const __m128i c1 = _mm_set1_epi16(1);
    for (; x + 16u <= width; x += 16u) {
        const __m128i fg8 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + x));
        const __m128i a8 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(alpha + x));
        const __m128i fg_lo = _mm_unpacklo_epi8(fg8, zero);
        const __m128i fg_hi = _mm_unpackhi_epi8(fg8, zero);
        const __m128i a_lo = _mm_unpacklo_epi8(a8, zero);
        const __m128i a_hi = _mm_unpackhi_epi8(a8, zero);

        const __m128i u_lo = _mm_add_epi16(
            _mm_add_epi16(_mm_mullo_epi16(fg_lo, a_lo), _mm_mullo_epi16(bg16, _mm_sub_epi16(c255, a_lo))),
            c127);
        const __m128i r_lo = _mm_srli_epi16(
            _mm_add_epi16(u_lo, _mm_add_epi16(c1, _mm_srli_epi16(u_lo, 8))), 8);

        const __m128i u_hi = _mm_add_epi16(
            _mm_add_epi16(_mm_mullo_epi16(fg_hi, a_hi), _mm_mullo_epi16(bg16, _mm_sub_epi16(c255, a_hi))),
            c127);
        const __m128i r_hi = _mm_srli_epi16(
            _mm_add_epi16(u_hi, _mm_add_epi16(c1, _mm_srli_epi16(u_hi, 8))), 8);

        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + x), _mm_packus_epi16(r_lo, r_hi));
    }
#elif defined(COHAVORA_VEP_SIMD_NEON)
    const uint8x8_t bg8 = vdup_n_u8(bg);
    const uint8x16_t v255 = vdupq_n_u8(255);
    const uint16x8_t c127 = vdupq_n_u16(127);
    const uint16x8_t c1 = vdupq_n_u16(1);
    for (; x + 16u <= width; x += 16u) {
        const uint8x16_t fg = vld1q_u8(src + x);
        const uint8x16_t a = vld1q_u8(alpha + x);
        const uint8x16_t inv = vsubq_u8(v255, a);

        const uint16x8_t u_lo = vaddq_u16(vmlal_u8(vmull_u8(vget_low_u8(fg), vget_low_u8(a)), bg8, vget_low_u8(inv)), c127);
        const uint8x8_t r_lo = vshrn_n_u16(vaddq_u16(u_lo, vaddq_u16(c1, vshrq_n_u16(u_lo, 8))), 8);

        const uint16x8_t u_hi = vaddq_u16(vmlal_u8(vmull_u8(vget_high_u8(fg), vget_high_u8(a)), bg8, vget_high_u8(inv)), c127);
        const uint8x8_t r_hi = vshrn_n_u16(vaddq_u16(u_hi, vaddq_u16(c1, vshrq_n_u16(u_hi, 8))), 8);

        vst1q_u8(dst + x, vcombine_u8(r_lo, r_hi));
    }
#endif
    for (; x < width; ++x) {
        dst[x] = BlendPixelScalar(src[x], bg, alpha[x]);
    }
}

void BlendRowPlanarBg(uint8_t* dst,
                      const uint8_t* src,
                      const uint8_t* alpha,
                      const uint8_t* bg,
                      uint32_t width) noexcept {
    if (cohavora::platform::HasAvx2() && width >= 16u) {
        cohavora::simd::BlendPlaneU8Avx2(src, bg, alpha, dst, width);
        return;
    }
    uint32_t x = 0;
#if defined(COHAVORA_VEP_SIMD_SSE2)
    const __m128i zero = _mm_setzero_si128();
    const __m128i c255 = _mm_set1_epi16(255);
    const __m128i c127 = _mm_set1_epi16(127);
    const __m128i c1 = _mm_set1_epi16(1);
    for (; x + 16u <= width; x += 16u) {
        const __m128i fg8 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + x));
        const __m128i bg8 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(bg + x));
        const __m128i a8 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(alpha + x));
        const __m128i fg_lo = _mm_unpacklo_epi8(fg8, zero);
        const __m128i fg_hi = _mm_unpackhi_epi8(fg8, zero);
        const __m128i bg_lo = _mm_unpacklo_epi8(bg8, zero);
        const __m128i bg_hi = _mm_unpackhi_epi8(bg8, zero);
        const __m128i a_lo = _mm_unpacklo_epi8(a8, zero);
        const __m128i a_hi = _mm_unpackhi_epi8(a8, zero);

        const __m128i u_lo = _mm_add_epi16(
            _mm_add_epi16(_mm_mullo_epi16(fg_lo, a_lo), _mm_mullo_epi16(bg_lo, _mm_sub_epi16(c255, a_lo))),
            c127);
        const __m128i r_lo = _mm_srli_epi16(
            _mm_add_epi16(u_lo, _mm_add_epi16(c1, _mm_srli_epi16(u_lo, 8))), 8);

        const __m128i u_hi = _mm_add_epi16(
            _mm_add_epi16(_mm_mullo_epi16(fg_hi, a_hi), _mm_mullo_epi16(bg_hi, _mm_sub_epi16(c255, a_hi))),
            c127);
        const __m128i r_hi = _mm_srli_epi16(
            _mm_add_epi16(u_hi, _mm_add_epi16(c1, _mm_srli_epi16(u_hi, 8))), 8);

        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + x), _mm_packus_epi16(r_lo, r_hi));
    }
#elif defined(COHAVORA_VEP_SIMD_NEON)
    const uint8x16_t v255 = vdupq_n_u8(255);
    const uint16x8_t c127 = vdupq_n_u16(127);
    const uint16x8_t c1 = vdupq_n_u16(1);
    for (; x + 16u <= width; x += 16u) {
        const uint8x16_t fg = vld1q_u8(src + x);
        const uint8x16_t bgv = vld1q_u8(bg + x);
        const uint8x16_t a = vld1q_u8(alpha + x);
        const uint8x16_t inv = vsubq_u8(v255, a);

        const uint16x8_t u_lo = vaddq_u16(vmlal_u8(vmull_u8(vget_low_u8(fg), vget_low_u8(a)), vget_low_u8(bgv), vget_low_u8(inv)), c127);
        const uint8x8_t r_lo = vshrn_n_u16(vaddq_u16(u_lo, vaddq_u16(c1, vshrq_n_u16(u_lo, 8))), 8);

        const uint16x8_t u_hi = vaddq_u16(vmlal_u8(vmull_u8(vget_high_u8(fg), vget_high_u8(a)), vget_high_u8(bgv), vget_high_u8(inv)), c127);
        const uint8x8_t r_hi = vshrn_n_u16(vaddq_u16(u_hi, vaddq_u16(c1, vshrq_n_u16(u_hi, 8))), 8);

        vst1q_u8(dst + x, vcombine_u8(r_lo, r_hi));
    }
#endif
    for (; x < width; ++x) {
        dst[x] = BlendPixelScalar(src[x], bg[x], alpha[x]);
    }
}

void BlendI420ChromaRow(uint8_t* dst_u,
                       uint8_t* dst_v,
                       const uint8_t* src_u,
                       const uint8_t* src_v,
                       const uint8_t* luma_alpha_row,
                       uint32_t luma_w,
                       uint32_t cw,
                       bool uniform_bg,
                       uint8_t bg_u_const,
                       uint8_t bg_v_const,
                       const uint8_t* bg_u_row,
                       const uint8_t* bg_v_row) noexcept {
    uint32_t cx = 0;
#if defined(COHAVORA_VEP_SIMD_SSE2)
    const __m128i zero = _mm_setzero_si128();
    const __m128i mask_lo_byte = _mm_set1_epi16(0x00FF);
    const __m128i c255 = _mm_set1_epi16(255);
    const __m128i c127 = _mm_set1_epi16(127);
    const __m128i c1 = _mm_set1_epi16(1);
    const __m128i bgu_const16 = _mm_set1_epi16(static_cast<short>(bg_u_const));
    const __m128i bgv_const16 = _mm_set1_epi16(static_cast<short>(bg_v_const));
    const uint32_t simd_limit = std::min(cw, luma_w / 2u);
    for (; cx + 16u <= simd_limit; cx += 16u) {
        const __m128i raw0 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(luma_alpha_row + cx * 2u));
        const __m128i raw1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(luma_alpha_row + cx * 2u + 16u));
        const __m128i a_lo = _mm_and_si128(raw0, mask_lo_byte);
        const __m128i a_hi = _mm_and_si128(raw1, mask_lo_byte);
        const __m128i inv_lo = _mm_sub_epi16(c255, a_lo);
        const __m128i inv_hi = _mm_sub_epi16(c255, a_hi);

        const __m128i su = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src_u + cx));
        const __m128i sv = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src_v + cx));
        __m128i bgu_lo = bgu_const16;
        __m128i bgu_hi = bgu_const16;
        __m128i bgv_lo = bgv_const16;
        __m128i bgv_hi = bgv_const16;
        if (!uniform_bg) {
            const __m128i bu8 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(bg_u_row + cx));
            const __m128i bv8 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(bg_v_row + cx));
            bgu_lo = _mm_unpacklo_epi8(bu8, zero);
            bgu_hi = _mm_unpackhi_epi8(bu8, zero);
            bgv_lo = _mm_unpacklo_epi8(bv8, zero);
            bgv_hi = _mm_unpackhi_epi8(bv8, zero);
        }

        auto finish16 = [&](__m128i src8, __m128i b_lo, __m128i b_hi, uint8_t* out) noexcept {
            const __m128i s_lo = _mm_unpacklo_epi8(src8, zero);
            const __m128i s_hi = _mm_unpackhi_epi8(src8, zero);
            const __m128i u_lo = _mm_add_epi16(_mm_add_epi16(_mm_mullo_epi16(s_lo, a_lo), _mm_mullo_epi16(b_lo, inv_lo)), c127);
            const __m128i r_lo = _mm_srli_epi16(_mm_add_epi16(u_lo, _mm_add_epi16(c1, _mm_srli_epi16(u_lo, 8))), 8);
            const __m128i u_hi = _mm_add_epi16(_mm_add_epi16(_mm_mullo_epi16(s_hi, a_hi), _mm_mullo_epi16(b_hi, inv_hi)), c127);
            const __m128i r_hi = _mm_srli_epi16(_mm_add_epi16(u_hi, _mm_add_epi16(c1, _mm_srli_epi16(u_hi, 8))), 8);
            _mm_storeu_si128(reinterpret_cast<__m128i*>(out), _mm_packus_epi16(r_lo, r_hi));
        };
        finish16(su, bgu_lo, bgu_hi, dst_u + cx);
        finish16(sv, bgv_lo, bgv_hi, dst_v + cx);
    }
#elif defined(COHAVORA_VEP_SIMD_NEON)
    const uint8x16_t v255 = vdupq_n_u8(255);
    const uint16x8_t c127 = vdupq_n_u16(127);
    const uint16x8_t c1 = vdupq_n_u16(1);
    const uint8x16_t bgu_c = vdupq_n_u8(bg_u_const);
    const uint8x16_t bgv_c = vdupq_n_u8(bg_v_const);
    const uint32_t simd_limit = std::min(cw, luma_w / 2u);
    for (; cx + 16u <= simd_limit; cx += 16u) {
        const uint8x16x2_t loaded = vld2q_u8(luma_alpha_row + cx * 2u);
        const uint8x16_t a = loaded.val[0];
        const uint8x16_t inv = vsubq_u8(v255, a);
        const uint8x16_t su = vld1q_u8(src_u + cx);
        const uint8x16_t sv = vld1q_u8(src_v + cx);
        const uint8x16_t bu = uniform_bg ? bgu_c : vld1q_u8(bg_u_row + cx);
        const uint8x16_t bv = uniform_bg ? bgv_c : vld1q_u8(bg_v_row + cx);
        auto finish16 = [&](uint8x16_t fg, uint8x16_t bgv, uint8_t* out) noexcept {
            const uint16x8_t u_lo = vaddq_u16(vmlal_u8(vmull_u8(vget_low_u8(fg), vget_low_u8(a)), vget_low_u8(bgv), vget_low_u8(inv)), c127);
            const uint8x8_t r_lo = vshrn_n_u16(vaddq_u16(u_lo, vaddq_u16(c1, vshrq_n_u16(u_lo, 8))), 8);
            const uint16x8_t u_hi = vaddq_u16(vmlal_u8(vmull_u8(vget_high_u8(fg), vget_high_u8(a)), vget_high_u8(bgv), vget_high_u8(inv)), c127);
            const uint8x8_t r_hi = vshrn_n_u16(vaddq_u16(u_hi, vaddq_u16(c1, vshrq_n_u16(u_hi, 8))), 8);
            vst1q_u8(out, vcombine_u8(r_lo, r_hi));
        };
        finish16(su, bu, dst_u + cx);
        finish16(sv, bv, dst_v + cx);
    }
#endif
    for (; cx < cw; ++cx) {
        const uint8_t alpha = luma_alpha_row[std::min(luma_w - 1u, cx * 2u)];
        const uint8_t bu = uniform_bg ? bg_u_const : bg_u_row[cx];
        const uint8_t bv = uniform_bg ? bg_v_const : bg_v_row[cx];
        dst_u[cx] = BlendPixelScalar(src_u[cx], bu, alpha);
        dst_v[cx] = BlendPixelScalar(src_v[cx], bv, alpha);
    }
}

void BlendNv12ChromaRow(uint8_t* dst_uv,
                       const uint8_t* src_uv,
                       const uint8_t* luma_alpha_row,
                       uint32_t luma_w,
                       uint32_t cw,
                       bool uniform_bg,
                       uint8_t bg_u_const,
                       uint8_t bg_v_const,
                       const uint8_t* bg_uv_row) noexcept {
    uint32_t cx = 0;
#if defined(COHAVORA_VEP_SIMD_SSE2)
    const __m128i zero = _mm_setzero_si128();
    const __m128i mask_lo_byte = _mm_set1_epi16(0x00FF);
    const __m128i c255 = _mm_set1_epi16(255);
    const __m128i c127 = _mm_set1_epi16(127);
    const __m128i c1 = _mm_set1_epi16(1);
    const uint16_t uv_pair = static_cast<uint16_t>(bg_u_const) | (static_cast<uint16_t>(bg_v_const) << 8);
    const __m128i bg_const8 = _mm_set1_epi16(static_cast<short>(uv_pair));
    const __m128i bg_const_lo = _mm_unpacklo_epi8(bg_const8, zero);
    const __m128i bg_const_hi = _mm_unpackhi_epi8(bg_const8, zero);
    const uint32_t simd_limit = std::min(cw, luma_w / 2u);
    for (; cx + 8u <= simd_limit; cx += 8u) {
        const __m128i raw_a = _mm_loadu_si128(reinterpret_cast<const __m128i*>(luma_alpha_row + cx * 2u));
        const __m128i even_a = _mm_and_si128(raw_a, mask_lo_byte);
        const __m128i a8 = _mm_or_si128(even_a, _mm_slli_epi16(even_a, 8));
        const __m128i a_lo = _mm_unpacklo_epi8(a8, zero);
        const __m128i a_hi = _mm_unpackhi_epi8(a8, zero);
        const __m128i inv_lo = _mm_sub_epi16(c255, a_lo);
        const __m128i inv_hi = _mm_sub_epi16(c255, a_hi);

        const __m128i suv = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src_uv + cx * 2u));
        const __m128i s_lo = _mm_unpacklo_epi8(suv, zero);
        const __m128i s_hi = _mm_unpackhi_epi8(suv, zero);
        __m128i b_lo = bg_const_lo;
        __m128i b_hi = bg_const_hi;
        if (!uniform_bg) {
            const __m128i buv = _mm_loadu_si128(reinterpret_cast<const __m128i*>(bg_uv_row + cx * 2u));
            b_lo = _mm_unpacklo_epi8(buv, zero);
            b_hi = _mm_unpackhi_epi8(buv, zero);
        }
        const __m128i u_lo = _mm_add_epi16(_mm_add_epi16(_mm_mullo_epi16(s_lo, a_lo), _mm_mullo_epi16(b_lo, inv_lo)), c127);
        const __m128i r_lo = _mm_srli_epi16(_mm_add_epi16(u_lo, _mm_add_epi16(c1, _mm_srli_epi16(u_lo, 8))), 8);
        const __m128i u_hi = _mm_add_epi16(_mm_add_epi16(_mm_mullo_epi16(s_hi, a_hi), _mm_mullo_epi16(b_hi, inv_hi)), c127);
        const __m128i r_hi = _mm_srli_epi16(_mm_add_epi16(u_hi, _mm_add_epi16(c1, _mm_srli_epi16(u_hi, 8))), 8);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst_uv + cx * 2u), _mm_packus_epi16(r_lo, r_hi));
    }
#elif defined(COHAVORA_VEP_SIMD_NEON)
    const uint8x16_t v255 = vdupq_n_u8(255);
    const uint16x8_t c127 = vdupq_n_u16(127);
    const uint16x8_t c1 = vdupq_n_u16(1);
    const uint16_t uv_pair = static_cast<uint16_t>(bg_u_const) | (static_cast<uint16_t>(bg_v_const) << 8);
    const uint8x16_t bg_c = vreinterpretq_u8_u16(vdupq_n_u16(uv_pair));
    const uint32_t simd_limit = std::min(cw, luma_w / 2u);
    for (; cx + 8u <= simd_limit; cx += 8u) {
        const uint8x16_t raw_a = vld1q_u8(luma_alpha_row + cx * 2u);
        const uint8x16_t a = vtrn1q_u8(raw_a, raw_a);
        const uint8x16_t inv = vsubq_u8(v255, a);
        const uint8x16_t suv = vld1q_u8(src_uv + cx * 2u);
        const uint8x16_t buv = uniform_bg ? bg_c : vld1q_u8(bg_uv_row + cx * 2u);
        const uint16x8_t u_lo = vaddq_u16(vmlal_u8(vmull_u8(vget_low_u8(suv), vget_low_u8(a)), vget_low_u8(buv), vget_low_u8(inv)), c127);
        const uint8x8_t r_lo = vshrn_n_u16(vaddq_u16(u_lo, vaddq_u16(c1, vshrq_n_u16(u_lo, 8))), 8);
        const uint16x8_t u_hi = vaddq_u16(vmlal_u8(vmull_u8(vget_high_u8(suv), vget_high_u8(a)), vget_high_u8(buv), vget_high_u8(inv)), c127);
        const uint8x8_t r_hi = vshrn_n_u16(vaddq_u16(u_hi, vaddq_u16(c1, vshrq_n_u16(u_hi, 8))), 8);
        vst1q_u8(dst_uv + cx * 2u, vcombine_u8(r_lo, r_hi));
    }
#endif
    for (; cx < cw; ++cx) {
        const uint8_t alpha = luma_alpha_row[std::min(luma_w - 1u, cx * 2u)];
        const size_t cidx = size_t{cx} * 2u;
        const uint8_t bu = uniform_bg ? bg_u_const : bg_uv_row[cidx];
        const uint8_t bv = uniform_bg ? bg_v_const : bg_uv_row[cidx + 1u];
        dst_uv[cidx] = BlendPixelScalar(src_uv[cidx], bu, alpha);
        dst_uv[cidx + 1u] = BlendPixelScalar(src_uv[cidx + 1u], bv, alpha);
    }
}

void BoxBlurPlane2D(const uint8_t* src,
                    uint32_t src_stride,
                    uint8_t* dst,
                    uint32_t dst_stride,
                    uint8_t* tmp,
                    std::vector<uint16_t>& col_sums,
                    uint32_t w,
                    uint32_t h,
                    uint32_t radius) noexcept {
    if (w == 0 || h == 0 || radius == 0) {
        CopyPlaneRowsLocal(dst, dst_stride, src, src_stride, h, w);
        return;
    }
    const uint32_t r = std::min<uint32_t>(radius, 12u);
    const uint32_t full_count = 2u * r + 1u;
    const auto full_div = kBoxBlurDivTable[full_count];

    // Horizontal pass into tmp (stride = w)
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* row = src + size_t{y} * src_stride;
        uint8_t* out_row = tmp + size_t{y} * w;
        uint32_t sum = 0;
        uint32_t count = 0;
        for (uint32_t x = 0; x <= std::min(r, w - 1u); ++x) {
            sum += row[x];
            ++count;
        }
        if (w > full_count) {
            for (uint32_t x = 0; x < r; ++x) {
                out_row[x] = ExactBoxBlurDiv(sum, count);
                sum += row[x + r + 1u];
                ++count;
            }
            const uint32_t mid_end = w - r - 1u;
            for (uint32_t x = r; x < mid_end; ++x) {
                out_row[x] = static_cast<uint8_t>(((sum * full_div.mult) >> 16) >> full_div.shift);
                sum += row[x + r + 1u];
                sum -= row[x - r];
            }
            for (uint32_t x = mid_end; x < w; ++x) {
                out_row[x] = ExactBoxBlurDiv(sum, count);
                if (x + r + 1u < w) {
                    sum += row[x + r + 1u];
                    ++count;
                }
                if (x >= r) {
                    sum -= row[x - r];
                    --count;
                }
            }
        } else {
            for (uint32_t x = 0; x < w; ++x) {
                out_row[x] = ExactBoxBlurDiv(sum, count);
                if (x + r + 1u < w) {
                    sum += row[x + r + 1u];
                    ++count;
                }
                if (x >= r) {
                    sum -= row[x - r];
                    --count;
                }
            }
        }
    }

    // Row-major vertical pass into dst (eliminates stride-w cache misses and integer division).
    col_sums.assign(w, 0u);
    uint16_t* sums = col_sums.data();
    const uint32_t init_rows = std::min(r, h - 1u);
    uint32_t count = 0;
    for (uint32_t y = 0; y <= init_rows; ++y) {
        const uint8_t* row = tmp + size_t{y} * w;
        for (uint32_t x = 0; x < w; ++x) {
            sums[x] = static_cast<uint16_t>(sums[x] + row[x]);
        }
        ++count;
    }

    for (uint32_t y = 0; y < h; ++y) {
        uint8_t* out_row = dst + size_t{y} * dst_stride;
        if (count <= 1u) {
            for (uint32_t x = 0; x < w; ++x) {
                out_row[x] = static_cast<uint8_t>(sums[x]);
            }
        } else {
            const auto div_p = kBoxBlurDivTable[count];
            uint32_t x = 0;
#if defined(COHAVORA_VEP_SIMD_SSE2)
            const __m128i mult_v = _mm_set1_epi16(static_cast<short>(div_p.mult));
            if (div_p.shift == 0u) {
                for (; x + 16u <= w; x += 16u) {
                    const __m128i s0 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(sums + x));
                    const __m128i s1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(sums + x + 8u));
                    const __m128i q0 = _mm_mulhi_epu16(s0, mult_v);
                    const __m128i q1 = _mm_mulhi_epu16(s1, mult_v);
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(out_row + x), _mm_packus_epi16(q0, q1));
                }
            } else {
                for (; x + 16u <= w; x += 16u) {
                    const __m128i s0 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(sums + x));
                    const __m128i s1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(sums + x + 8u));
                    const __m128i q0 = _mm_srli_epi16(_mm_mulhi_epu16(s0, mult_v), 1);
                    const __m128i q1 = _mm_srli_epi16(_mm_mulhi_epu16(s1, mult_v), 1);
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(out_row + x), _mm_packus_epi16(q0, q1));
                }
            }
#elif defined(COHAVORA_VEP_SIMD_NEON)
            const uint16x4_t mult4 = vdup_n_u16(div_p.mult);
            if (div_p.shift == 0u) {
                for (; x + 8u <= w; x += 8u) {
                    const uint16x8_t s = vld1q_u16(sums + x);
                    const uint16x4_t q0 = vshrn_n_u32(vmull_u16(vget_low_u16(s), mult4), 16);
                    const uint16x4_t q1 = vshrn_n_u32(vmull_u16(vget_high_u16(s), mult4), 16);
                    vst1_u8(out_row + x, vqmovn_u16(vcombine_u16(q0, q1)));
                }
            } else {
                for (; x + 8u <= w; x += 8u) {
                    const uint16x8_t s = vld1q_u16(sums + x);
                    const uint16x4_t q0 = vshrn_n_u32(vmull_u16(vget_low_u16(s), mult4), 16);
                    const uint16x4_t q1 = vshrn_n_u32(vmull_u16(vget_high_u16(s), mult4), 16);
                    vst1_u8(out_row + x, vqmovn_u16(vshrq_n_u16(vcombine_u16(q0, q1), 1)));
                }
            }
#endif
            for (; x < w; ++x) {
                out_row[x] = static_cast<uint8_t>(((uint32_t{sums[x]} * div_p.mult) >> 16) >> div_p.shift);
            }
        }

        const bool do_add = (y + r + 1u < h);
        const bool do_sub = (y >= r);
        if (do_add && do_sub) {
            const uint8_t* add_row = tmp + size_t{y + r + 1u} * w;
            const uint8_t* sub_row = tmp + size_t{y - r} * w;
            uint32_t x = 0;
#if defined(COHAVORA_VEP_SIMD_SSE2)
            const __m128i zero = _mm_setzero_si128();
            for (; x + 16u <= w; x += 16u) {
                const __m128i a8 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(add_row + x));
                const __m128i b8 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(sub_row + x));
                __m128i s0 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(sums + x));
                __m128i s1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(sums + x + 8u));
                s0 = _mm_sub_epi16(_mm_add_epi16(s0, _mm_unpacklo_epi8(a8, zero)), _mm_unpacklo_epi8(b8, zero));
                s1 = _mm_sub_epi16(_mm_add_epi16(s1, _mm_unpackhi_epi8(a8, zero)), _mm_unpackhi_epi8(b8, zero));
                _mm_storeu_si128(reinterpret_cast<__m128i*>(sums + x), s0);
                _mm_storeu_si128(reinterpret_cast<__m128i*>(sums + x + 8u), s1);
            }
#elif defined(COHAVORA_VEP_SIMD_NEON)
            for (; x + 16u <= w; x += 16u) {
                const uint8x16_t a8 = vld1q_u8(add_row + x);
                const uint8x16_t b8 = vld1q_u8(sub_row + x);
                uint16x8_t s0 = vld1q_u16(sums + x);
                uint16x8_t s1 = vld1q_u16(sums + x + 8u);
                s0 = vsubw_u8(vaddw_u8(s0, vget_low_u8(a8)), vget_low_u8(b8));
                s1 = vsubw_u8(vaddw_u8(s1, vget_high_u8(a8)), vget_high_u8(b8));
                vst1q_u16(sums + x, s0);
                vst1q_u16(sums + x + 8u, s1);
            }
#endif
            for (; x < w; ++x) {
                sums[x] = static_cast<uint16_t>(sums[x] + add_row[x] - sub_row[x]);
            }
        } else if (do_add) {
            const uint8_t* add_row = tmp + size_t{y + r + 1u} * w;
            for (uint32_t x = 0; x < w; ++x) {
                sums[x] = static_cast<uint16_t>(sums[x] + add_row[x]);
            }
            ++count;
        } else if (do_sub) {
            const uint8_t* sub_row = tmp + size_t{y - r} * w;
            for (uint32_t x = 0; x < w; ++x) {
                sums[x] = static_cast<uint16_t>(sums[x] - sub_row[x]);
            }
            --count;
        }
    }
}

} // namespace

struct VideoEffectPipeline::CpuEffectCache {
    struct AxisCoord {
        uint32_t i0 = 0;
        uint32_t i1 = 0;
        float t = 0.0f;
    };
    struct XSpan {
        uint32_t x_begin = 0;
        uint32_t x_end = 0;
        uint32_t x0 = 0;
        uint32_t x1 = 0;
    };

    // Cached bilinear coordinate & span tables
    uint32_t coord_dst_w = 0;
    uint32_t coord_dst_h = 0;
    uint32_t coord_mask_w = 0;
    uint32_t coord_mask_h = 0;
    std::vector<AxisCoord> x_coords;
    std::vector<AxisCoord> y_coords;
    std::vector<XSpan> x_spans;

    // Cached upsampled alpha plane (reused across Y & UV planes and across frames with same revision)
    uint64_t alpha_mask_rev = 0;
    uint32_t alpha_dst_w = 0;
    uint32_t alpha_dst_h = 0;
    uint32_t alpha_mask_w = 0;
    uint32_t alpha_mask_h = 0;
    uint32_t alpha_mask_stride = 0;
    uint32_t alpha_feather_bits = 0;
    std::vector<uint8_t> alpha_plane;

    // Cached pre-scaled & pre-converted static background planes
    uint64_t bg_rev = 0;
    uint32_t bg_src_w = 0;
    uint32_t bg_src_h = 0;
    uint32_t bg_src_stride = 0;
    uint32_t bg_dst_w = 0;
    uint32_t bg_dst_h = 0;
    uint32_t bg_format_cap = 0;
    std::vector<uint8_t> bg_y;
    std::vector<uint8_t> bg_u;
    std::vector<uint8_t> bg_v;
    std::vector<uint8_t> bg_uv;
    std::vector<uint8_t> bg_rgba;

    // Row-major box blur accumulator scratch
    std::vector<uint16_t> blur_col_sums;

    void EnsureCoords(uint32_t dst_w, uint32_t dst_h, uint32_t mask_w, uint32_t mask_h) {
        if (coord_dst_w == dst_w && coord_dst_h == dst_h &&
            coord_mask_w == mask_w && coord_mask_h == mask_h) {
            return;
        }
        coord_dst_w = dst_w;
        coord_dst_h = dst_h;
        coord_mask_w = mask_w;
        coord_mask_h = mask_h;

        x_coords.resize(dst_w);
        y_coords.resize(dst_h);
        x_spans.clear();
        x_spans.reserve(std::min<uint32_t>(dst_w, mask_w + 1u));

        const float inv_dw = static_cast<float>(dst_w);
        const float mw_f = static_cast<float>(mask_w);
        const float mw_max = static_cast<float>(mask_w - 1u);
        for (uint32_t x = 0; x < dst_w; ++x) {
            const float fx = ((static_cast<float>(x) + 0.5f) / inv_dw) * mw_f - 0.5f;
            const float cx = std::clamp(fx, 0.0f, mw_max);
            const uint32_t x0 = static_cast<uint32_t>(cx);
            const uint32_t x1 = std::min(x0 + 1u, mask_w - 1u);
            const float tx = cx - static_cast<float>(x0);
            x_coords[x] = {x0, x1, tx};
            if (!x_spans.empty() && x_spans.back().x0 == x0 && x_spans.back().x1 == x1) {
                x_spans.back().x_end = x + 1u;
            } else {
                x_spans.push_back({x, x + 1u, x0, x1});
            }
        }

        const float inv_dh = static_cast<float>(dst_h);
        const float mh_f = static_cast<float>(mask_h);
        const float mh_max = static_cast<float>(mask_h - 1u);
        for (uint32_t y = 0; y < dst_h; ++y) {
            const float fy = ((static_cast<float>(y) + 0.5f) / inv_dh) * mh_f - 0.5f;
            const float cy = std::clamp(fy, 0.0f, mh_max);
            const uint32_t y0 = static_cast<uint32_t>(cy);
            const uint32_t y1 = std::min(y0 + 1u, mask_h - 1u);
            const float ty = cy - static_cast<float>(y0);
            y_coords[y] = {y0, y1, ty};
        }
    }

    const uint8_t* EnsureUpsampledAlpha(const VideoEffectMaskView& mask,
                                        uint32_t dst_w,
                                        uint32_t dst_h,
                                        float feather) {
        const size_t total = size_t{dst_w} * dst_h;
        if (!mask.data || mask.width == 0 || mask.height == 0 || dst_w == 0 || dst_h == 0) {
            alpha_mask_rev = 0;
            alpha_plane.assign(total, 255u);
            return alpha_plane.data();
        }
        const uint32_t stride = mask.stride_bytes > 0 ? mask.stride_bytes : mask.width;
        uint32_t feather_bits = 0;
        std::memcpy(&feather_bits, &feather, sizeof(feather_bits));

        if (mask.revision != 0 &&
            mask.revision == alpha_mask_rev &&
            dst_w == alpha_dst_w && dst_h == alpha_dst_h &&
            mask.width == alpha_mask_w && mask.height == alpha_mask_h &&
            stride == alpha_mask_stride && feather_bits == alpha_feather_bits &&
            alpha_plane.size() == total) {
            return alpha_plane.data();
        }

        EnsureCoords(dst_w, dst_h, mask.width, mask.height);
        alpha_plane.resize(total);

        const float edge_width = 0.08f + 0.25f * std::clamp(feather, 0.0f, 1.0f);
        const float low = std::max(0.0f, 0.5f - edge_width);
        const float high = std::min(1.0f, 0.5f + edge_width);
        const bool has_band = (high > low + 1e-4f);
        const float inv_band = has_band ? (1.0f / (high - low)) : 0.0f;

        int fast_zero_u8 = -1;
        int fast_full_u8 = 256;
        if (has_band) {
            int cz = static_cast<int>(std::floor(low * 255.0f));
            while (cz >= 0 && (static_cast<float>(cz) / 255.0f) >= low) {
                --cz;
            }
            fast_zero_u8 = cz;

            int cf = static_cast<int>(std::ceil(high * 255.0f));
            while (cf <= 255 && (static_cast<float>(cf) / 255.0f) <= high) {
                ++cf;
            }
            fast_full_u8 = cf;
        }

        const AxisCoord* xc = x_coords.data();
        for (uint32_t y = 0; y < dst_h; ++y) {
            const auto& yc = y_coords[y];
            const uint8_t* r0 = mask.data + size_t{yc.i0} * stride;
            const uint8_t* r1 = mask.data + size_t{yc.i1} * stride;
            const float ty = yc.t;
            uint8_t* out_row = alpha_plane.data() + size_t{y} * dst_w;

            for (const auto& sp : x_spans) {
                const uint8_t b00 = r0[sp.x0];
                const uint8_t b10 = r0[sp.x1];
                const uint8_t b01 = r1[sp.x0];
                const uint8_t b11 = r1[sp.x1];
                if (has_band) {
                    const uint8_t mx = std::max(std::max(b00, b10), std::max(b01, b11));
                    if (static_cast<int>(mx) <= fast_zero_u8) {
                        std::memset(out_row + sp.x_begin, 0, sp.x_end - sp.x_begin);
                        continue;
                    }
                    const uint8_t mn = std::min(std::min(b00, b10), std::min(b01, b11));
                    if (static_cast<int>(mn) >= fast_full_u8) {
                        std::memset(out_row + sp.x_begin, 255, sp.x_end - sp.x_begin);
                        continue;
                    }
                }

                const float v00 = static_cast<float>(b00);
                const float v10 = static_cast<float>(b10);
                const float v01 = static_cast<float>(b01);
                const float v11 = static_cast<float>(b11);
                const float d0 = v10 - v00;
                const float d1 = v11 - v01;
                for (uint32_t x = sp.x_begin; x < sp.x_end; ++x) {
                    const float tx = xc[x].t;
                    const float top = v00 + d0 * tx;
                    const float bot = v01 + d1 * tx;
                    float alpha = (top + (bot - top) * ty) / 255.0f;
                    if (has_band) {
                        if (alpha <= low) {
                            out_row[x] = 0u;
                            continue;
                        }
                        if (alpha >= high) {
                            out_row[x] = 255u;
                            continue;
                        }
                        const float t = std::clamp((alpha - low) / (high - low), 0.0f, 1.0f);
                        alpha = t * t * (3.0f - 2.0f * t);
                    }
                    (void)inv_band;
                    out_row[x] = static_cast<uint8_t>(std::clamp(std::lround(alpha * 255.0f), 0L, 255L));
                }
            }
        }

        alpha_mask_rev = mask.revision;
        alpha_dst_w = dst_w;
        alpha_dst_h = dst_h;
        alpha_mask_w = mask.width;
        alpha_mask_h = mask.height;
        alpha_mask_stride = stride;
        alpha_feather_bits = feather_bits;
        return alpha_plane.data();
    }

    void EnsurePreparedBackground(const VideoEffectImageView& bg,
                                  uint32_t dst_w,
                                  uint32_t dst_h,
                                  uint32_t format_cap) {
        if (bg.revision != 0 &&
            bg.revision == bg_rev &&
            bg.width == bg_src_w && bg.height == bg_src_h &&
            bg.stride_bytes == bg_src_stride &&
            dst_w == bg_dst_w && dst_h == bg_dst_h &&
            format_cap == bg_format_cap) {
            return;
        }
        const uint32_t cw = (dst_w + 1u) / 2u;
        const uint32_t ch = (dst_h + 1u) / 2u;
        std::vector<uint32_t> bx_map(dst_w);
        for (uint32_t x = 0; x < dst_w; ++x) {
            bx_map[x] = std::min(bg.width - 1u, static_cast<uint32_t>((uint64_t{x} * bg.width) / dst_w));
        }

        if (format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_I420 ||
            format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_NV12) {
            bg_y.resize(size_t{dst_w} * dst_h);
            for (uint32_t y = 0; y < dst_h; ++y) {
                const uint32_t by = std::min(bg.height - 1u, static_cast<uint32_t>((uint64_t{y} * bg.height) / dst_h));
                const uint8_t* src_row = bg.rgba_data + size_t{by} * bg.stride_bytes;
                uint8_t* dst_row = bg_y.data() + size_t{y} * dst_w;
                for (uint32_t x = 0; x < dst_w; ++x) {
                    const uint8_t* bp = src_row + size_t{bx_map[x]} * 4u;
                    dst_row[x] = RgbToY(bp[0], bp[1], bp[2]);
                }
            }
            if (format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_I420) {
                bg_u.resize(size_t{cw} * ch);
                bg_v.resize(size_t{cw} * ch);
                std::vector<uint8_t>{}.swap(bg_uv);
                for (uint32_t cy = 0; cy < ch; ++cy) {
                    const uint32_t y = std::min(dst_h - 1u, cy * 2u);
                    const uint32_t by = std::min(bg.height - 1u, static_cast<uint32_t>((uint64_t{y} * bg.height) / dst_h));
                    const uint8_t* src_row = bg.rgba_data + size_t{by} * bg.stride_bytes;
                    uint8_t* u_row = bg_u.data() + size_t{cy} * cw;
                    uint8_t* v_row = bg_v.data() + size_t{cy} * cw;
                    for (uint32_t cx = 0; cx < cw; ++cx) {
                        const uint32_t x = std::min(dst_w - 1u, cx * 2u);
                        const uint8_t* bp = src_row + size_t{bx_map[x]} * 4u;
                        RgbToUv(bp[0], bp[1], bp[2], u_row[cx], v_row[cx]);
                    }
                }
            } else {
                bg_uv.resize(size_t{cw} * 2u * ch);
                std::vector<uint8_t>{}.swap(bg_u);
                std::vector<uint8_t>{}.swap(bg_v);
                for (uint32_t cy = 0; cy < ch; ++cy) {
                    const uint32_t y = std::min(dst_h - 1u, cy * 2u);
                    const uint32_t by = std::min(bg.height - 1u, static_cast<uint32_t>((uint64_t{y} * bg.height) / dst_h));
                    const uint8_t* src_row = bg.rgba_data + size_t{by} * bg.stride_bytes;
                    uint8_t* uv_row = bg_uv.data() + size_t{cy} * cw * 2u;
                    for (uint32_t cx = 0; cx < cw; ++cx) {
                        const uint32_t x = std::min(dst_w - 1u, cx * 2u);
                        const uint8_t* bp = src_row + size_t{bx_map[x]} * 4u;
                        RgbToUv(bp[0], bp[1], bp[2], uv_row[size_t{cx} * 2u], uv_row[size_t{cx} * 2u + 1u]);
                    }
                }
            }
            std::vector<uint8_t>{}.swap(bg_rgba);
        } else if (format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA) {
            bg_rgba.resize(size_t{dst_w} * 4u * dst_h);
            for (uint32_t y = 0; y < dst_h; ++y) {
                const uint32_t by = std::min(bg.height - 1u, static_cast<uint32_t>((uint64_t{y} * bg.height) / dst_h));
                const uint8_t* src_row = bg.rgba_data + size_t{by} * bg.stride_bytes;
                uint8_t* dst_row = bg_rgba.data() + size_t{y} * dst_w * 4u;
                for (uint32_t x = 0; x < dst_w; ++x) {
                    const uint8_t* bp = src_row + size_t{bx_map[x]} * 4u;
                    uint8_t* dp = dst_row + size_t{x} * 4u;
                    dp[0] = bp[0];
                    dp[1] = bp[1];
                    dp[2] = bp[2];
                    dp[3] = bp[3];
                }
            }
            std::vector<uint8_t>{}.swap(bg_y);
            std::vector<uint8_t>{}.swap(bg_u);
            std::vector<uint8_t>{}.swap(bg_v);
            std::vector<uint8_t>{}.swap(bg_uv);
        }

        bg_rev = bg.revision;
        bg_src_w = bg.width;
        bg_src_h = bg.height;
        bg_src_stride = bg.stride_bytes;
        bg_dst_w = dst_w;
        bg_dst_h = dst_h;
        bg_format_cap = format_cap;
    }
};

void VideoEffectPipeline::ExternalPluginInstanceState::Release() noexcept {
    if (desc && instance) {
        if (activated && desc->deactivate) {
            try {
                desc->deactivate(instance);
            } catch (...) {
            }
        }
        if (desc->destroy_instance) {
            try {
                desc->destroy_instance(instance);
            } catch (...) {
            }
        }
    }
    plugin_id.clear();
    desc = nullptr;
    instance = nullptr;
    activated = false;
    last_params_json.clear();
    lease.Release();
}

VideoEffectPipeline::VideoEffectPipeline(
    std::shared_ptr<VideoEffectController> controller,
    VideoEffectPipelineOptions options)
    : controller_(controller ? std::move(controller) : std::make_shared<VideoEffectController>()),
      options_(std::move(options)) {
    e2ee_required_.store(options_.e2ee_required, std::memory_order_release);
}

VideoEffectPipeline::~VideoEffectPipeline() {
    Stop();
}

void VideoEffectPipeline::SetController(std::shared_ptr<VideoEffectController> controller) {
    if (controller) {
        controller_ = std::move(controller);
    }
}

void VideoEffectPipeline::SetRenderer(std::shared_ptr<IVideoEffectRenderer> renderer) {
    std::lock_guard<std::mutex> lock(renderer_mutex_);
    if (renderer_ && renderer_ != renderer) {
        renderer_->ReleaseResources();
    }
    renderer_ = std::move(renderer);
    renderer_warmed_up_.store(false, std::memory_order_release);
}

void VideoEffectPipeline::SetInferenceBackend(std::unique_ptr<IInferenceBackend> backend) {
    std::lock_guard<std::mutex> lock(backend_mutex_);
    if (active_backend_) {
        active_backend_->Shutdown();
        active_backend_.reset();
    }
    injected_backend_ = std::move(backend);
    backend_initialized_ = false;
    backend_kind_ = InferenceBackendKind::Unknown;
    hardware_accelerated_ = false;
}

void VideoEffectPipeline::SetE2eeRequired(bool required) noexcept {
    e2ee_required_.store(required, std::memory_order_release);
    if (!required) {
        return;
    }
    try {
        std::lock_guard<std::mutex> lock(plugin_mutex_);
        if (ext_plugin_.instance && !ext_plugin_.plugin_id.empty()) {
            const auto catalog = PluginHost::Instance().ListCatalog();
            bool is_builtin = false;
            bool is_signed = false;
            for (const auto& entry : catalog) {
                if (entry.plugin_id == ext_plugin_.plugin_id) {
                    is_builtin = entry.is_builtin;
                    is_signed = entry.is_signed_verified;
                    break;
                }
            }
            if (PluginSafeMode::Instance().CheckAdmission(
                    ext_plugin_.plugin_id, is_builtin, is_signed, /*e2ee_required=*/true) !=
                COHAVORA_PLUGIN_OK) {
                ext_plugin_.Release();
            }
        }
    } catch (...) {
    }
}

void VideoEffectPipeline::SetBackgroundImageRgba(
    const uint8_t* rgba,
    uint32_t width,
    uint32_t height,
    uint32_t stride_bytes,
    std::string_view source_key) {
    if (!rgba || width == 0 || height == 0 || stride_bytes < width * 4u) {
        return;
    }
    const size_t row_bytes = size_t{width} * 4u;
    auto copy = std::make_shared<std::vector<uint8_t>>(row_bytes * height);
    for (uint32_t y = 0; y < height; ++y) {
        std::memcpy(copy->data() + size_t{y} * row_bytes, rgba + size_t{y} * stride_bytes, row_bytes);
    }
    std::lock_guard<std::mutex> lock(result_mutex_);
    bg_image_rgba_ = std::move(copy);
    bg_source_key_.assign(source_key);
    bg_image_w_ = width;
    bg_image_h_ = height;
    ++bg_image_rev_;
}

void VideoEffectPipeline::ClearBackgroundImage() noexcept {
    std::lock_guard<std::mutex> lock(result_mutex_);
    bg_image_rgba_.reset();
    bg_source_key_.clear();
    bg_image_w_ = 0;
    bg_image_h_ = 0;
    ++bg_image_rev_;
}

bool VideoEffectPipeline::MatchesBackgroundSourceKey(std::string_view source_key) const noexcept {
    if (source_key.empty()) {
        return false;
    }
    std::lock_guard<std::mutex> lock(result_mutex_);
    return bg_image_rgba_ != nullptr && bg_source_key_ == source_key;
}

bool VideoEffectPipeline::HasBackgroundImage() const noexcept {
    std::lock_guard<std::mutex> lock(result_mutex_);
    return bg_image_rgba_ != nullptr;
}

void VideoEffectPipeline::SetLutImageRgba(
    const uint8_t* rgba,
    uint32_t width,
    uint32_t height,
    uint32_t stride_bytes) {
    if (!rgba || width == 0 || height == 0 || stride_bytes < width * 4u) {
        return;
    }
    const size_t row_bytes = size_t{width} * 4u;
    auto copy = std::make_shared<std::vector<uint8_t>>(row_bytes * height);
    for (uint32_t y = 0; y < height; ++y) {
        std::memcpy(copy->data() + size_t{y} * row_bytes, rgba + size_t{y} * stride_bytes, row_bytes);
    }
    std::lock_guard<std::mutex> lock(result_mutex_);
    lut_image_rgba_ = std::move(copy);
    lut_image_w_ = width;
    lut_image_h_ = height;
    ++lut_image_rev_;
}

void VideoEffectPipeline::ClearLutImage() noexcept {
    std::lock_guard<std::mutex> lock(result_mutex_);
    lut_image_rgba_.reset();
    lut_image_w_ = 0;
    lut_image_h_ = 0;
    ++lut_image_rev_;
}

void VideoEffectPipeline::Start() {
    EnsureWorkerStarted();
}

bool VideoEffectPipeline::NeedsAsyncShutdown() const noexcept {
    if (frames_effect_rendered_.load(std::memory_order_acquire) != 0u ||
        render_failures_.load(std::memory_order_acquire) != 0u ||
        inference_submitted_.load(std::memory_order_acquire) != 0u) {
        return true;
    }
    {
        std::lock_guard<std::mutex> lock(mailbox_mutex_);
        if (worker_running_ || inference_thread_.joinable()) {
            return true;
        }
    }
    {
        std::lock_guard<std::mutex> lock(plugin_mutex_);
        if (ext_plugin_.instance != nullptr || ext_plugin_.activated) {
            return true;
        }
    }
    return false;
}

void VideoEffectPipeline::Stop() noexcept {
    try {
        std::lock_guard frame_lock(frame_mutex_);
        {
            std::lock_guard<std::mutex> lock(mailbox_mutex_);
            worker_stopping_ = true;
            pending_slot_.has_frame = false;
            pending_slot_.ReleaseNativeLease();
            std::vector<uint8_t>{}.swap(pending_slot_.rgb24);
        }
        mailbox_cv_.notify_all();
        if (inference_thread_.joinable() &&
            inference_thread_.get_id() != std::this_thread::get_id()) {
            inference_thread_.join();
        }
        {
            std::lock_guard<std::mutex> lock(mailbox_mutex_);
            worker_running_ = false;
            worker_stopping_ = false;
            last_submitted_ts_us_ = -1;
            has_last_submitted_wall_ = false;
        }
        {
            std::lock_guard<std::mutex> lock(plugin_mutex_);
            ext_plugin_.Release();
        }
        {
            std::lock_guard<std::mutex> lock(renderer_mutex_);
            if (renderer_) {
                renderer_->ReleaseResources();
            }
            renderer_warmed_up_.store(false, std::memory_order_release);
        }
        {
            std::lock_guard<std::mutex> lock(backend_mutex_);
            if (active_backend_) {
                active_backend_->Shutdown();
                if (!injected_backend_) {
                    injected_backend_ = std::move(active_backend_);
                } else {
                    active_backend_.reset();
                }
            }
            backend_initialized_ = false;
        }
        ReleaseAllStagingBuffersLocked();
    } catch (...) {
    }
}

void VideoEffectPipeline::ReleaseAllStagingBuffersLocked() noexcept {
    std::vector<uint8_t>{}.swap(capture_downsample_rgb24_);
    std::vector<InferencePoint2f>{}.swap(solver_points_tmp_);
    std::vector<uint8_t>{}.swap(cpu_out_storage_);
    std::vector<uint8_t>{}.swap(cpu_temp_storage_);
    std::vector<uint8_t>{}.swap(cpu_mask_upsampled_);
    cpu_effect_cache_.reset();
    mesh_solver_.Reset();

    std::lock_guard<std::mutex> rlock(result_mutex_);
    latest_seg_result_.reset();
    latest_seg_revision_ = 0;
    latest_mesh_.reset();
}

void VideoEffectPipeline::ResetCircuitBreakerAtomic() const noexcept {
    circuit_broken_.store(false, std::memory_order_release);
    circuit_broken_config_rev_.store(0, std::memory_order_release);
    consecutive_inference_failures_.store(0, std::memory_order_release);
    consecutive_render_failures_.store(0, std::memory_order_release);
    throttled_to_15fps_.store(false, std::memory_order_release);
    consecutive_fast_inferences_.store(0, std::memory_order_release);
}

void VideoEffectPipeline::ResetCircuitBreaker() noexcept {
    ResetCircuitBreakerAtomic();
}

bool VideoEffectPipeline::ShouldProcess() const noexcept {
    if (!controller_) {
        return false;
    }
    const VideoEffectConfig cfg = controller_->GetConfig();
    if (!cfg.HasAnyActiveEffect()) {
        if (circuit_broken_.load(std::memory_order_acquire)) {
            ResetCircuitBreakerAtomic();
        }
        return false;
    }
    if (circuit_broken_.load(std::memory_order_acquire)) {
        if (controller_->GetRevision() !=
            circuit_broken_config_rev_.load(std::memory_order_acquire)) {
            ResetCircuitBreakerAtomic();
            return true;
        }
        return false;
    }
    return true;
}

bool VideoEffectPipeline::CanProcessNativeFrame(uint32_t frame_kind) const noexcept {
    if (!ShouldProcess()) {
        return false;
    }
    const VideoEffectConfig cfg = controller_->GetConfig();
    if (cfg.IsExternalPluginActive()) {
        auto lease = PluginHost::Instance().AcquireLease();
        const auto* desc = PluginHost::Instance().FindVideoProcessor(
            cfg.external_plugin.active_plugin_id);
        const uint32_t cap = NativeKindToEffectCap(frame_kind);
        if (desc && desc->process_native_frame && (desc->supported_frame_caps & cap) != 0) {
            return true;
        }
    }
    std::lock_guard<std::mutex> lock(renderer_mutex_);
    return renderer_ && renderer_->SupportsNativeFrameKind(frame_kind);
}

void VideoEffectPipeline::EnsureWorkerStarted() {
    std::lock_guard<std::mutex> lock(mailbox_mutex_);
    if (worker_running_) {
        return;
    }
    worker_stopping_ = false;
    worker_running_ = true;
    inference_thread_ = std::thread([this]() { InferenceWorkerLoop(); });
}

void VideoEffectPipeline::InferenceWorkerLoop() {
    PendingInferenceSlot local_slot;
    for (;;) {
        {
            std::unique_lock<std::mutex> lock(mailbox_mutex_);
            mailbox_cv_.wait(lock, [this]() {
                return worker_stopping_ || pending_slot_.has_frame;
            });
            if (worker_stopping_) {
                break;
            }
            local_slot.has_frame = pending_slot_.has_frame;
            local_slot.has_native_frame = pending_slot_.has_native_frame;
            local_slot.owns_native_lease = pending_slot_.owns_native_lease;
            local_slot.native_frame = pending_slot_.native_frame;
            local_slot.width = pending_slot_.width;
            local_slot.height = pending_slot_.height;
            local_slot.timestamp_us = pending_slot_.timestamp_us;
            local_slot.frame_index = pending_slot_.frame_index;
            local_slot.need_seg = pending_slot_.need_seg;
            local_slot.need_landmarks = pending_slot_.need_landmarks;
            local_slot.max_faces = pending_slot_.max_faces;
            local_slot.reshape_params = pending_slot_.reshape_params;
            local_slot.rgb24.swap(pending_slot_.rgb24);
            pending_slot_.has_frame = false;
            pending_slot_.has_native_frame = false;
            pending_slot_.owns_native_lease = false;
            pending_slot_.native_frame = {};
        }
        if (local_slot.has_frame) {
            RunSingleInferenceStep(local_slot);
            local_slot.ReleaseNativeLease();
            local_slot.has_frame = false;
        }
    }
    local_slot.ReleaseNativeLease();
    std::vector<uint8_t>{}.swap(local_slot.rgb24);
}

void VideoEffectPipeline::RunSingleInferenceStep(PendingInferenceSlot& slot) {
    if (circuit_broken_.load(std::memory_order_acquire)) {
        return;
    }

    IInferenceBackend* backend = nullptr;
    {
        std::lock_guard<std::mutex> lock(backend_mutex_);
        if (!active_backend_) {
            if (injected_backend_) {
                active_backend_ = std::move(injected_backend_);
            } else {
                active_backend_ = CreatePlatformInferenceBackend();
            }
        }
        if (active_backend_ && !backend_initialized_) {
            InferenceSessionOptions opts;
            opts.seg_input_width = options_.inference_width;
            opts.seg_input_height = options_.inference_height;
            opts.optimized_model_cache_dir = options_.optimized_model_cache_dir;
            std::string err;
            backend_initialized_ = active_backend_->Initialize(opts, InferenceModelAssets{}, &err);
            const auto info = active_backend_->Info();
            backend_kind_ = info.backend_kind;
            hardware_accelerated_ = info.hardware_accelerated;
        }
        backend = backend_initialized_ ? active_backend_.get() : nullptr;
    }

    if (!backend) {
        RecordFailure(true);
        return;
    }

    const bool use_native =
        slot.has_native_frame &&
        backend->SupportsNativeFrameKind(slot.native_frame.frame_kind);

    InferenceFrameView view;
    if (!use_native) {
        view.data[0] = slot.rgb24.data();
        view.stride_bytes[0] = slot.width * 3u;
        view.width = slot.width;
        view.height = slot.height;
        view.format = InferencePixelFormat::Rgb24;
        view.timestamp_us = slot.timestamp_us;
        view.frame_index = slot.frame_index;
    }

    const auto t0 = std::chrono::steady_clock::now();
    bool any_ok = true;
    SegmentationResult seg_res;
    FaceLandmarksResult lm_res;
    bool ran_seg = false;
    bool ran_lm = false;

    try {
        if (slot.need_seg) {
            ran_seg = true;
            std::string err;
            const bool seg_ok = use_native
                ? backend->RunSegmentationNative(slot.native_frame, seg_res, &err)
                : backend->RunSegmentation(view, seg_res, &err);
            if (!seg_ok) {
                any_ok = false;
            }
        }
        if (any_ok && slot.need_landmarks) {
            ran_lm = true;
            std::string err;
            const bool lm_ok = use_native
                ? backend->RunFaceLandmarksNative(slot.native_frame, lm_res, &err)
                : backend->RunFaceLandmarks(view, lm_res, &err);
            if (!lm_ok) {
                any_ok = false;
            }
        }
    } catch (...) {
        any_ok = false;
    }

    const uint64_t elapsed_us = ElapsedUsSince(t0);
    last_inference_us_.store(elapsed_us, std::memory_order_release);

    if (!any_ok) {
        RecordFailure(true);
        return;
    }

    inference_completed_.fetch_add(1, std::memory_order_relaxed);
    RecordSuccess(elapsed_us, true);
    if (circuit_broken_.load(std::memory_order_acquire)) {
        return;
    }

    FaceReshapeMeshOutput solved_mesh;
    bool has_mesh = false;
    if (ran_lm && lm_res.detected && !lm_res.points.empty()) {
        solver_points_tmp_.resize(lm_res.points.size());
        // Interleaved xy buffer stored as pairs inside float array via temporary vector-free pointer?
        // FaceLandmarkView takes interleaved float* xy; convert in a small fixed stack/member buffer.
        std::vector<float> xy;
        xy.resize(lm_res.points.size() * 2u);
        for (size_t i = 0; i < lm_res.points.size(); ++i) {
            xy[i * 2u + 0u] = lm_res.points[i].x;
            xy[i * 2u + 1u] = lm_res.points[i].y;
        }
        FaceLandmarkView lm_view;
        lm_view.points_xy = xy.data();
        lm_view.point_count = static_cast<uint32_t>(lm_res.points.size());
        lm_view.yaw_deg = lm_res.yaw_deg;
        lm_view.confidence = lm_res.confidence;
        lm_view.face_id = 1;
        lm_view.format = FaceLandmarkFormat::Auto;

        mesh_solver_.SetMaxFaces(slot.max_faces);
        has_mesh = mesh_solver_.SolveStabilized(
            &lm_view, 1, slot.reshape_params, 1.0f / 30.0f, &solved_mesh);
    }

    std::shared_ptr<const SegmentationResult> seg_snapshot;
    if (ran_seg) {
        seg_snapshot = std::make_shared<const SegmentationResult>(std::move(seg_res));
    }
    std::shared_ptr<const FaceReshapeMeshOutput> mesh_snapshot;
    if (ran_lm && has_mesh) {
        mesh_snapshot = std::make_shared<const FaceReshapeMeshOutput>(std::move(solved_mesh));
    }

    std::lock_guard<std::mutex> lock(result_mutex_);
    if (ran_seg) {
        latest_seg_result_ = std::move(seg_snapshot);
        ++latest_seg_revision_;
    }
    if (ran_lm) {
        if (mesh_snapshot) {
            latest_mesh_ = std::move(mesh_snapshot);
        } else if (!lm_res.detected) {
            latest_mesh_.reset();
        }
    }
}

bool VideoEffectPipeline::ShouldSubmitForCadence(int64_t timestamp_us) noexcept {
    if (!throttled_to_15fps_.load(std::memory_order_acquire)) {
        if (timestamp_us > 0) {
            last_submitted_ts_us_ = timestamp_us;
        }
        last_submitted_wall_ = std::chrono::steady_clock::now();
        has_last_submitted_wall_ = true;
        return true;
    }

    if (timestamp_us > 0 && last_submitted_ts_us_ >= 0 && timestamp_us >= last_submitted_ts_us_) {
        const uint64_t dt_us = static_cast<uint64_t>(timestamp_us - last_submitted_ts_us_);
        if (dt_us < options_.throttled_interval_us) {
            return false;
        }
        last_submitted_ts_us_ = timestamp_us;
        return true;
    }

    const auto now = std::chrono::steady_clock::now();
    if (has_last_submitted_wall_) {
        const auto dt_us = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(now - last_submitted_wall_).count());
        if (dt_us < options_.throttled_interval_us) {
            return false;
        }
    }
    last_submitted_wall_ = now;
    has_last_submitted_wall_ = true;
    if (timestamp_us > 0) {
        last_submitted_ts_us_ = timestamp_us;
    }
    return true;
}

void VideoEffectPipeline::DownsampleToRgb24(const cohavora_video_cpu_frame_v1& src,
                                            uint32_t dst_w,
                                            uint32_t dst_h,
                                            std::vector<uint8_t>& out_rgb24) const {
    out_rgb24.resize(size_t{dst_w} * dst_h * 3u);
    for (uint32_t dy = 0; dy < dst_h; ++dy) {
        const uint32_t sy = std::min(
            src.height - 1u,
            static_cast<uint32_t>((uint64_t{dy} * src.height) / dst_h));
        for (uint32_t dx = 0; dx < dst_w; ++dx) {
            const uint32_t sx = std::min(
                src.width - 1u,
                static_cast<uint32_t>((uint64_t{dx} * src.width) / dst_w));
            uint8_t r = 0, g = 0, b = 0;
            SampleCpuPixelRgb(src, sx, sy, r, g, b);
            const size_t idx = (size_t{dy} * dst_w + dx) * 3u;
            out_rgb24[idx + 0] = r;
            out_rgb24[idx + 1] = g;
            out_rgb24[idx + 2] = b;
        }
    }
}

void VideoEffectPipeline::MaybeSubmitCpuInference(const cohavora_video_cpu_frame_v1& frame,
                                                  const VideoEffectConfig& cfg) {
    const bool need_seg = cfg.RequiresPortraitSegmentation();
    const bool need_lm = cfg.RequiresFaceLandmarks();
    if (!need_seg && !need_lm) {
        return;
    }
    if (!ShouldSubmitForCadence(frame.timestamp_us)) {
        return;
    }

    EnsureWorkerStarted();

    const uint32_t inf_w = std::max<uint32_t>(16u, options_.inference_width);
    const uint32_t inf_h = std::max<uint32_t>(16u, options_.inference_height);
    DownsampleToRgb24(frame, inf_w, inf_h, capture_downsample_rgb24_);

    // Never block capture thread: try_to_lock drops rather than stalling capture.
    std::unique_lock<std::mutex> lock(mailbox_mutex_, std::try_to_lock);
    if (!lock.owns_lock()) {
        inference_dropped_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    if (worker_stopping_) {
        return;
    }
    if (pending_slot_.has_frame) {
        pending_slot_.ReleaseNativeLease();
        inference_dropped_.fetch_add(1, std::memory_order_relaxed);
    }
    pending_slot_.has_frame = true;
    pending_slot_.has_native_frame = false;
    pending_slot_.owns_native_lease = false;
    pending_slot_.native_frame = {};
    pending_slot_.width = inf_w;
    pending_slot_.height = inf_h;
    pending_slot_.timestamp_us = frame.timestamp_us;
    pending_slot_.frame_index = ++next_frame_index_;
    pending_slot_.need_seg = need_seg;
    pending_slot_.need_landmarks = need_lm;
    pending_slot_.max_faces = cfg.reshape.max_faces;
    pending_slot_.reshape_params = cfg.reshape.params;
    pending_slot_.rgb24.swap(capture_downsample_rgb24_);
    inference_submitted_.fetch_add(1, std::memory_order_relaxed);
    lock.unlock();
    mailbox_cv_.notify_one();
}

void VideoEffectPipeline::SubmitInferenceHintFrame(const cohavora_video_cpu_frame_v1& lowres_cpu_frame) {
    if (!controller_ || circuit_broken_.load(std::memory_order_acquire)) {
        return;
    }
    if (!ValidateCpuFrameInput(lowres_cpu_frame)) {
        return;
    }
    const VideoEffectConfig cfg = controller_->GetConfig();
    if (!cfg.HasAnyActiveEffect()) {
        return;
    }
    MaybeSubmitCpuInference(lowres_cpu_frame, cfg);
}

void VideoEffectPipeline::SubmitNativeInferenceFrame(const lk_native_frame_descriptor& native_frame,
                                                     bool transfer_lease) {
    auto release_if_owned = [&]() noexcept {
        if (transfer_lease && native_frame.release_fn) {
            native_frame.release_fn(native_frame.release_owner, nullptr);
        }
    };
    if (!controller_ || circuit_broken_.load(std::memory_order_acquire) ||
        native_frame.struct_size != sizeof(lk_native_frame_descriptor) ||
        native_frame.native_handle == 0 ||
        native_frame.width == 0 || native_frame.height == 0) {
        release_if_owned();
        return;
    }
    const VideoEffectConfig cfg = controller_->GetConfig();
    const bool need_seg = cfg.RequiresPortraitSegmentation();
    const bool need_lm = cfg.RequiresFaceLandmarks();
    if (!need_seg && !need_lm) {
        release_if_owned();
        return;
    }
    if (!ShouldSubmitForCadence(native_frame.timestamp_us)) {
        release_if_owned();
        return;
    }

    EnsureWorkerStarted();

    std::unique_lock<std::mutex> lock(mailbox_mutex_, std::try_to_lock);
    if (!lock.owns_lock() || worker_stopping_) {
        inference_dropped_.fetch_add(1, std::memory_order_relaxed);
        release_if_owned();
        return;
    }
    if (pending_slot_.has_frame) {
        pending_slot_.ReleaseNativeLease();
        inference_dropped_.fetch_add(1, std::memory_order_relaxed);
    }
    pending_slot_.has_frame = true;
    pending_slot_.has_native_frame = true;
    pending_slot_.owns_native_lease = transfer_lease;
    pending_slot_.native_frame = native_frame;
    pending_slot_.width = native_frame.width;
    pending_slot_.height = native_frame.height;
    pending_slot_.timestamp_us = native_frame.timestamp_us;
    pending_slot_.frame_index = ++next_frame_index_;
    pending_slot_.need_seg = need_seg;
    pending_slot_.need_landmarks = need_lm;
    pending_slot_.max_faces = cfg.reshape.max_faces;
    pending_slot_.reshape_params = cfg.reshape.params;
    inference_submitted_.fetch_add(1, std::memory_order_relaxed);
    lock.unlock();
    mailbox_cv_.notify_one();
}

bool VideoEffectPipeline::EnsureExternalPluginLocked(const VideoEffectConfig& cfg) {
    const std::string& desired_id = cfg.external_plugin.active_plugin_id;
    if (desired_id.empty()) {
        ext_plugin_.Release();
        return false;
    }

    auto& host = PluginHost::Instance();
    const bool e2ee_req = e2ee_required_.load(std::memory_order_acquire);

    const auto is_admitted = [&]() -> bool {
        const auto catalog = host.ListCatalog();
        bool is_builtin = false;
        bool is_signed = false;
        for (const auto& entry : catalog) {
            if (entry.plugin_id == desired_id) {
                is_builtin = entry.is_builtin;
                is_signed = entry.is_signed_verified;
                break;
            }
        }
        return PluginSafeMode::Instance().CheckAdmission(
                   desired_id, is_builtin, is_signed, e2ee_req) == COHAVORA_PLUGIN_OK;
    };

    if (ext_plugin_.instance && ext_plugin_.plugin_id == desired_id) {
        if (!is_admitted()) {
            ext_plugin_.Release();
            return false;
        }
        if (ext_plugin_.desc && ext_plugin_.desc->update_parameters_json &&
            ext_plugin_.last_params_json != cfg.external_plugin.plugin_params_json) {
            if (ext_plugin_.desc->update_parameters_json(
                    ext_plugin_.instance,
                    cfg.external_plugin.plugin_params_json.c_str()) == COHAVORA_PLUGIN_OK) {
                ext_plugin_.last_params_json = cfg.external_plugin.plugin_params_json;
            }
        }
        return true;
    }

    ext_plugin_.Release();

    auto lease = host.AcquireLease();
    const auto* desc = host.FindVideoProcessor(desired_id);
    if (!desc) {
        return false;
    }
    if (!is_admitted()) {
        return false;
    }

    void* inst = nullptr;
    if (!desc->create_instance ||
        desc->create_instance(
            cfg.external_plugin.plugin_params_json.c_str(), &inst, desc->descriptor_ctx) !=
            COHAVORA_PLUGIN_OK ||
        !inst) {
        return false;
    }
    if (desc->activate && desc->activate(inst) != COHAVORA_PLUGIN_OK) {
        if (desc->destroy_instance) {
            desc->destroy_instance(inst);
        }
        return false;
    }

    ext_plugin_.plugin_id = desired_id;
    ext_plugin_.lease = std::move(lease);
    ext_plugin_.desc = desc;
    ext_plugin_.instance = inst;
    ext_plugin_.activated = true;
    ext_plugin_.last_params_json = cfg.external_plugin.plugin_params_json;
    return true;
}

bool VideoEffectPipeline::TryProcessExternalPluginCpu(const cohavora_video_cpu_frame_v1& in_frame,
                                                      const VideoEffectConfig& cfg,
                                                      cohavora_video_cpu_frame_v1& out_frame) {
    std::lock_guard<std::mutex> lock(plugin_mutex_);
    if (!EnsureExternalPluginLocked(cfg) ||
        !ext_plugin_.desc || !ext_plugin_.desc->process_cpu_frame ||
        (ext_plugin_.desc->supported_frame_caps & in_frame.format_cap) == 0) {
        return false;
    }

    // Prepare reusable output buffer sized like input planes.
    const uint32_t w = in_frame.width;
    const uint32_t h = in_frame.height;
    const uint32_t cw = (w + 1u) / 2u;
    const uint32_t ch = (h + 1u) / 2u;

    out_frame = {};
    out_frame.struct_size = sizeof(out_frame);
    out_frame.format_cap = in_frame.format_cap;
    out_frame.width = w;
    out_frame.height = h;
    out_frame.rotation_degrees = in_frame.rotation_degrees;
    out_frame.timestamp_us = in_frame.timestamp_us;

    if (in_frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA) {
        cpu_out_storage_.resize(size_t{w} * h * 4u);
        out_frame.plane_count = 1;
        out_frame.planes[0] = {cpu_out_storage_.data(), w * 4u, w, h, 0};
    } else if (in_frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_NV12) {
        const size_t y_sz = size_t{w} * h;
        const size_t uv_stride = size_t{cw} * 2u;
        const size_t uv_sz = uv_stride * ch;
        cpu_out_storage_.resize(y_sz + uv_sz);
        out_frame.plane_count = 2;
        out_frame.planes[0] = {cpu_out_storage_.data(), w, w, h, 0};
        out_frame.planes[1] = {cpu_out_storage_.data() + y_sz, static_cast<uint32_t>(uv_stride), cw, ch, 0};
    } else if (in_frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_I420) {
        const size_t y_sz = size_t{w} * h;
        const size_t uv_sz = size_t{cw} * ch;
        cpu_out_storage_.resize(y_sz + uv_sz * 2u);
        out_frame.plane_count = 3;
        out_frame.planes[0] = {cpu_out_storage_.data(), w, w, h, 0};
        out_frame.planes[1] = {cpu_out_storage_.data() + y_sz, cw, cw, ch, 0};
        out_frame.planes[2] = {cpu_out_storage_.data() + y_sz + uv_sz, cw, cw, ch, 0};
    } else {
        return false;
    }

    const auto t0 = std::chrono::steady_clock::now();
    int32_t rc = COHAVORA_PLUGIN_INTERNAL_ERROR;
    try {
        rc = ext_plugin_.desc->process_cpu_frame(ext_plugin_.instance, &in_frame, &out_frame);
    } catch (...) {
        rc = COHAVORA_PLUGIN_INTERNAL_ERROR;
    }
    const uint64_t elapsed_us = ElapsedUsSince(t0);
    last_render_us_.store(elapsed_us, std::memory_order_release);

    if (rc != COHAVORA_PLUGIN_OK) {
        RecordFailure(false);
        return false;
    }
    RecordSuccess(elapsed_us, false);
    return !circuit_broken_.load(std::memory_order_acquire);
}

bool VideoEffectPipeline::TryProcessExternalPluginNative(const lk_native_frame_descriptor& in_frame,
                                                         const VideoEffectConfig& cfg,
                                                         lk_native_frame_descriptor& out_frame) {
    std::lock_guard<std::mutex> lock(plugin_mutex_);
    const uint32_t cap = NativeKindToEffectCap(in_frame.frame_kind);
    if (!EnsureExternalPluginLocked(cfg) ||
        !ext_plugin_.desc || !ext_plugin_.desc->process_native_frame ||
        (ext_plugin_.desc->supported_frame_caps & cap) == 0) {
        return false;
    }

    out_frame = {};
    out_frame.struct_size = sizeof(out_frame);
    const auto t0 = std::chrono::steady_clock::now();
    int32_t rc = COHAVORA_PLUGIN_INTERNAL_ERROR;
    try {
        rc = ext_plugin_.desc->process_native_frame(ext_plugin_.instance, &in_frame, &out_frame);
    } catch (...) {
        rc = COHAVORA_PLUGIN_INTERNAL_ERROR;
    }
    const uint64_t elapsed_us = ElapsedUsSince(t0);
    last_render_us_.store(elapsed_us, std::memory_order_release);

    if (rc != COHAVORA_PLUGIN_OK) {
        RecordFailure(false);
        return false;
    }
    RecordSuccess(elapsed_us, false);
    return !circuit_broken_.load(std::memory_order_acquire);
}

bool VideoEffectPipeline::ApplyBuiltinCpuEffects(const cohavora_video_cpu_frame_v1& in_frame,
                                                 const VideoEffectRenderInput& render_input,
                                                 cohavora_video_cpu_frame_v1& out_frame) {
    const uint32_t w = in_frame.width;
    const uint32_t h = in_frame.height;
    const uint32_t cw = (w + 1u) / 2u;
    const uint32_t ch = (h + 1u) / 2u;

    out_frame = {};
    out_frame.struct_size = sizeof(out_frame);
    out_frame.format_cap = in_frame.format_cap;
    out_frame.width = w;
    out_frame.height = h;
    out_frame.rotation_degrees = in_frame.rotation_degrees;
    out_frame.timestamp_us = in_frame.timestamp_us;

    const auto& cfg = render_input.config;
    const bool do_vb = (cfg.virtual_background.mode == VirtualBackgroundMode::Blur ||
                        cfg.virtual_background.mode == VirtualBackgroundMode::Image);
    const bool has_mask =
        do_vb && render_input.segmentation_mask.data != nullptr &&
        render_input.segmentation_mask.width > 0 && render_input.segmentation_mask.height > 0;
    const bool do_beauty = !cfg.beauty.IsIdentity();

    if (has_mask && !cpu_effect_cache_) {
        cpu_effect_cache_ = std::make_unique<CpuEffectCache>();
    }

    if (in_frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_I420) {
        const size_t y_sz = size_t{w} * h;
        const size_t uv_sz = size_t{cw} * ch;
        cpu_out_storage_.resize(y_sz + uv_sz * 2u);
        uint8_t* dst_y = cpu_out_storage_.data();
        uint8_t* dst_u = dst_y + y_sz;
        uint8_t* dst_v = dst_u + uv_sz;

        if (has_mask && cfg.virtual_background.mode == VirtualBackgroundMode::Image) {
            const uint8_t* alpha_plane = cpu_effect_cache_->EnsureUpsampledAlpha(
                render_input.segmentation_mask, w, h, cfg.virtual_background.edge_feather);
            const auto& bg = render_input.background_image;
            const bool has_bg = bg.rgba_data != nullptr && bg.width > 0 && bg.height > 0;
            const bool uniform_bg = !has_bg || (bg.width == 1u && bg.height == 1u);
            uint8_t bg_y_const = 40u;
            uint8_t bg_u_const = 136u;
            uint8_t bg_v_const = 122u;
            if (has_bg && uniform_bg) {
                bg_y_const = RgbToY(bg.rgba_data[0], bg.rgba_data[1], bg.rgba_data[2]);
                RgbToUv(bg.rgba_data[0], bg.rgba_data[1], bg.rgba_data[2], bg_u_const, bg_v_const);
            } else if (!uniform_bg) {
                cpu_effect_cache_->EnsurePreparedBackground(bg, w, h, COHAVORA_VIDEO_EFFECT_CAP_CPU_I420);
            }
            for (uint32_t y = 0; y < h; ++y) {
                const uint8_t* src_y = in_frame.planes[0].data + size_t{y} * in_frame.planes[0].stride_bytes;
                const uint8_t* a_row = alpha_plane + size_t{y} * w;
                uint8_t* out_y = dst_y + size_t{y} * w;
                if (uniform_bg) {
                    BlendRowUniformBg(out_y, src_y, a_row, w, bg_y_const);
                } else {
                    BlendRowPlanarBg(out_y, src_y, a_row, cpu_effect_cache_->bg_y.data() + size_t{y} * w, w);
                }
            }
            for (uint32_t cy = 0; cy < ch; ++cy) {
                const uint32_t y = std::min(h - 1u, cy * 2u);
                const uint8_t* src_u = in_frame.planes[1].data + size_t{cy} * in_frame.planes[1].stride_bytes;
                const uint8_t* src_v = in_frame.planes[2].data + size_t{cy} * in_frame.planes[2].stride_bytes;
                const uint8_t* a_row = alpha_plane + size_t{y} * w;
                const uint8_t* bgu = uniform_bg ? nullptr : (cpu_effect_cache_->bg_u.data() + size_t{cy} * cw);
                const uint8_t* bgv = uniform_bg ? nullptr : (cpu_effect_cache_->bg_v.data() + size_t{cy} * cw);
                BlendI420ChromaRow(dst_u + size_t{cy} * cw, dst_v + size_t{cy} * cw,
                                   src_u, src_v, a_row, w, cw,
                                   uniform_bg, bg_u_const, bg_v_const, bgu, bgv);
            }
        } else if (has_mask && cfg.virtual_background.mode == VirtualBackgroundMode::Blur) {
            CopyPlaneRowsLocal(dst_u, cw, in_frame.planes[1].data, in_frame.planes[1].stride_bytes, ch, cw);
            CopyPlaneRowsLocal(dst_v, cw, in_frame.planes[2].data, in_frame.planes[2].stride_bytes, ch, cw);
            cpu_temp_storage_.resize(y_sz);
            cpu_mask_upsampled_.resize(y_sz);
            const uint32_t radius = 2u + static_cast<uint32_t>(
                std::lround(cfg.virtual_background.blur_strength * 8.0f));
            BoxBlurPlane2D(
                in_frame.planes[0].data, in_frame.planes[0].stride_bytes,
                cpu_mask_upsampled_.data(), w, cpu_temp_storage_.data(),
                cpu_effect_cache_->blur_col_sums, w, h, radius);
            const uint8_t* alpha_plane = cpu_effect_cache_->EnsureUpsampledAlpha(
                render_input.segmentation_mask, w, h, cfg.virtual_background.edge_feather);
            for (uint32_t y = 0; y < h; ++y) {
                BlendRowPlanarBg(
                    dst_y + size_t{y} * w,
                    in_frame.planes[0].data + size_t{y} * in_frame.planes[0].stride_bytes,
                    alpha_plane + size_t{y} * w,
                    cpu_mask_upsampled_.data() + size_t{y} * w,
                    w);
            }
        } else {
            CopyPlaneRowsLocal(dst_y, w, in_frame.planes[0].data, in_frame.planes[0].stride_bytes, h, w);
            CopyPlaneRowsLocal(dst_u, cw, in_frame.planes[1].data, in_frame.planes[1].stride_bytes, ch, cw);
            CopyPlaneRowsLocal(dst_v, cw, in_frame.planes[2].data, in_frame.planes[2].stride_bytes, ch, cw);
        }

        if (do_beauty) {
            const int whiten_delta = static_cast<int>(std::lround(cfg.beauty.whiten * 18.0f));
            const int rosy_delta = static_cast<int>(std::lround(cfg.beauty.rosiness * 10.0f));
            if (whiten_delta != 0) {
                for (size_t i = 0; i < y_sz; ++i) {
                    dst_y[i] = static_cast<uint8_t>(std::clamp(int{dst_y[i]} + whiten_delta, 16, 235));
                }
            }
            if (rosy_delta != 0) {
                for (size_t i = 0; i < uv_sz; ++i) {
                    dst_v[i] = static_cast<uint8_t>(std::clamp(int{dst_v[i]} + rosy_delta, 16, 240));
                }
            }
        }

        out_frame.plane_count = 3;
        out_frame.planes[0] = {dst_y, w, w, h, 0};
        out_frame.planes[1] = {dst_u, cw, cw, ch, 0};
        out_frame.planes[2] = {dst_v, cw, cw, ch, 0};
        return true;
    }

    if (in_frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_NV12) {
        const size_t y_sz = size_t{w} * h;
        const uint32_t uv_stride = cw * 2u;
        const size_t uv_sz = size_t{uv_stride} * ch;
        cpu_out_storage_.resize(y_sz + uv_sz);
        uint8_t* dst_y = cpu_out_storage_.data();
        uint8_t* dst_uv = dst_y + y_sz;

        if (has_mask && cfg.virtual_background.mode == VirtualBackgroundMode::Image) {
            const uint8_t* alpha_plane = cpu_effect_cache_->EnsureUpsampledAlpha(
                render_input.segmentation_mask, w, h, cfg.virtual_background.edge_feather);
            const auto& bg = render_input.background_image;
            const bool has_bg = bg.rgba_data != nullptr && bg.width > 0 && bg.height > 0;
            const bool uniform_bg = !has_bg || (bg.width == 1u && bg.height == 1u);
            uint8_t bg_y_const = 40u;
            uint8_t bg_u_const = 136u;
            uint8_t bg_v_const = 122u;
            if (has_bg && uniform_bg) {
                bg_y_const = RgbToY(bg.rgba_data[0], bg.rgba_data[1], bg.rgba_data[2]);
                RgbToUv(bg.rgba_data[0], bg.rgba_data[1], bg.rgba_data[2], bg_u_const, bg_v_const);
            } else if (!uniform_bg) {
                cpu_effect_cache_->EnsurePreparedBackground(bg, w, h, COHAVORA_VIDEO_EFFECT_CAP_CPU_NV12);
            }
            for (uint32_t y = 0; y < h; ++y) {
                const uint8_t* src_y = in_frame.planes[0].data + size_t{y} * in_frame.planes[0].stride_bytes;
                const uint8_t* a_row = alpha_plane + size_t{y} * w;
                uint8_t* out_y = dst_y + size_t{y} * w;
                if (uniform_bg) {
                    BlendRowUniformBg(out_y, src_y, a_row, w, bg_y_const);
                } else {
                    BlendRowPlanarBg(out_y, src_y, a_row, cpu_effect_cache_->bg_y.data() + size_t{y} * w, w);
                }
            }
            for (uint32_t cy = 0; cy < ch; ++cy) {
                const uint32_t y = std::min(h - 1u, cy * 2u);
                const uint8_t* src_uv = in_frame.planes[1].data + size_t{cy} * in_frame.planes[1].stride_bytes;
                const uint8_t* a_row = alpha_plane + size_t{y} * w;
                const uint8_t* bguv = uniform_bg ? nullptr : (cpu_effect_cache_->bg_uv.data() + size_t{cy} * uv_stride);
                BlendNv12ChromaRow(dst_uv + size_t{cy} * uv_stride, src_uv, a_row, w, cw,
                                   uniform_bg, bg_u_const, bg_v_const, bguv);
            }
        } else if (has_mask && cfg.virtual_background.mode == VirtualBackgroundMode::Blur) {
            CopyPlaneRowsLocal(dst_uv, uv_stride, in_frame.planes[1].data, in_frame.planes[1].stride_bytes, ch, uv_stride);
            cpu_temp_storage_.resize(y_sz);
            cpu_mask_upsampled_.resize(y_sz);
            const uint32_t radius = 2u + static_cast<uint32_t>(
                std::lround(cfg.virtual_background.blur_strength * 8.0f));
            BoxBlurPlane2D(
                in_frame.planes[0].data, in_frame.planes[0].stride_bytes,
                cpu_mask_upsampled_.data(), w, cpu_temp_storage_.data(),
                cpu_effect_cache_->blur_col_sums, w, h, radius);
            const uint8_t* alpha_plane = cpu_effect_cache_->EnsureUpsampledAlpha(
                render_input.segmentation_mask, w, h, cfg.virtual_background.edge_feather);
            for (uint32_t y = 0; y < h; ++y) {
                BlendRowPlanarBg(
                    dst_y + size_t{y} * w,
                    in_frame.planes[0].data + size_t{y} * in_frame.planes[0].stride_bytes,
                    alpha_plane + size_t{y} * w,
                    cpu_mask_upsampled_.data() + size_t{y} * w,
                    w);
            }
        } else {
            CopyPlaneRowsLocal(dst_y, w, in_frame.planes[0].data, in_frame.planes[0].stride_bytes, h, w);
            CopyPlaneRowsLocal(dst_uv, uv_stride, in_frame.planes[1].data, in_frame.planes[1].stride_bytes, ch, uv_stride);
        }

        if (do_beauty) {
            const int whiten_delta = static_cast<int>(std::lround(cfg.beauty.whiten * 18.0f));
            const int rosy_delta = static_cast<int>(std::lround(cfg.beauty.rosiness * 10.0f));
            if (whiten_delta != 0) {
                for (size_t i = 0; i < y_sz; ++i) {
                    dst_y[i] = static_cast<uint8_t>(std::clamp(int{dst_y[i]} + whiten_delta, 16, 235));
                }
            }
            if (rosy_delta != 0) {
                for (size_t i = 1; i < uv_sz; i += 2) {
                    dst_uv[i] = static_cast<uint8_t>(std::clamp(int{dst_uv[i]} + rosy_delta, 16, 240));
                }
            }
        }

        out_frame.plane_count = 2;
        out_frame.planes[0] = {dst_y, w, w, h, 0};
        out_frame.planes[1] = {dst_uv, uv_stride, cw, ch, 0};
        return true;
    }

    if (in_frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA) {
        const uint32_t stride = w * 4u;
        const size_t total = size_t{stride} * h;
        cpu_out_storage_.resize(total);
        CopyPlaneRowsLocal(
            cpu_out_storage_.data(), stride,
            in_frame.planes[0].data, in_frame.planes[0].stride_bytes, h, stride);

        if (has_mask) {
            const uint8_t* alpha_plane = cpu_effect_cache_->EnsureUpsampledAlpha(
                render_input.segmentation_mask, w, h, cfg.virtual_background.edge_feather);
            const auto& bg = render_input.background_image;
            const bool is_image_mode = (cfg.virtual_background.mode == VirtualBackgroundMode::Image);
            const bool has_bg = is_image_mode && bg.rgba_data != nullptr && bg.width > 0 && bg.height > 0;
            const bool uniform_bg = !has_bg || (bg.width == 1u && bg.height == 1u);
            if (has_bg && !uniform_bg) {
                cpu_effect_cache_->EnsurePreparedBackground(bg, w, h, COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA);
            }
            const uint8_t const_r = (has_bg && uniform_bg) ? bg.rgba_data[0] : 28u;
            const uint8_t const_g = (has_bg && uniform_bg) ? bg.rgba_data[1] : 34u;
            const uint8_t const_b = (has_bg && uniform_bg) ? bg.rgba_data[2] : 46u;

            for (uint32_t y = 0; y < h; ++y) {
                const uint8_t* a_row = alpha_plane + size_t{y} * w;
                uint8_t* dst_row = cpu_out_storage_.data() + size_t{y} * stride;
                if (is_image_mode) {
                    const uint8_t* bg_row = (has_bg && !uniform_bg)
                        ? (cpu_effect_cache_->bg_rgba.data() + size_t{y} * stride)
                        : nullptr;
                    for (uint32_t x = 0; x < w; ++x) {
                        const uint8_t alpha = a_row[x];
                        if (alpha == 255u) continue;
                        uint8_t* p = dst_row + size_t{x} * 4u;
                        const uint8_t br = bg_row ? bg_row[size_t{x} * 4u + 0u] : const_r;
                        const uint8_t bg_c = bg_row ? bg_row[size_t{x} * 4u + 1u] : const_g;
                        const uint8_t bb = bg_row ? bg_row[size_t{x} * 4u + 2u] : const_b;
                        if (alpha == 0u) {
                            p[0] = br;
                            p[1] = bg_c;
                            p[2] = bb;
                        } else {
                            p[0] = BlendPixelScalar(p[0], br, alpha);
                            p[1] = BlendPixelScalar(p[1], bg_c, alpha);
                            p[2] = BlendPixelScalar(p[2], bb, alpha);
                        }
                    }
                } else {
                    const uint32_t sy0 = (y >= 4u) ? (y - 4u) : 0u;
                    const uint32_t sy1 = std::min(h - 1u, y + 4u);
                    const uint8_t* in_r0 = in_frame.planes[0].data + size_t{sy0} * in_frame.planes[0].stride_bytes;
                    const uint8_t* in_r1 = in_frame.planes[0].data + size_t{sy1} * in_frame.planes[0].stride_bytes;
                    for (uint32_t x = 0; x < w; ++x) {
                        const uint8_t alpha = a_row[x];
                        if (alpha == 255u) continue;
                        const uint32_t sx0 = (x >= 4u) ? (x - 4u) : 0u;
                        const uint32_t sx1 = std::min(w - 1u, x + 4u);
                        const uint8_t* tl = in_r0 + size_t{sx0} * 4u;
                        const uint8_t* tr = in_r0 + size_t{sx1} * 4u;
                        const uint8_t* bl = in_r1 + size_t{sx0} * 4u;
                        const uint8_t* br = in_r1 + size_t{sx1} * 4u;
                        const uint8_t b_r = static_cast<uint8_t>((int{tl[0]} + tr[0] + bl[0] + br[0]) >> 2);
                        const uint8_t b_g = static_cast<uint8_t>((int{tl[1]} + tr[1] + bl[1] + br[1]) >> 2);
                        const uint8_t b_b = static_cast<uint8_t>((int{tl[2]} + tr[2] + bl[2] + br[2]) >> 2);
                        uint8_t* p = dst_row + size_t{x} * 4u;
                        p[0] = BlendPixelScalar(p[0], b_r, alpha);
                        p[1] = BlendPixelScalar(p[1], b_g, alpha);
                        p[2] = BlendPixelScalar(p[2], b_b, alpha);
                    }
                }
            }
        }

        if (do_beauty) {
            const int whiten_delta = static_cast<int>(std::lround(cfg.beauty.whiten * 18.0f));
            const int rosy_delta = static_cast<int>(std::lround(cfg.beauty.rosiness * 10.0f));
            if (whiten_delta != 0 || rosy_delta != 0) {
                for (size_t i = 0; i < total; i += 4u) {
                    cpu_out_storage_[i + 0] = static_cast<uint8_t>(
                        std::clamp(int{cpu_out_storage_[i + 0]} + whiten_delta + rosy_delta, 0, 255));
                    cpu_out_storage_[i + 1] = static_cast<uint8_t>(
                        std::clamp(int{cpu_out_storage_[i + 1]} + whiten_delta, 0, 255));
                    cpu_out_storage_[i + 2] = static_cast<uint8_t>(
                        std::clamp(int{cpu_out_storage_[i + 2]} + whiten_delta, 0, 255));
                }
            }
        }

        out_frame.plane_count = 1;
        out_frame.planes[0] = {cpu_out_storage_.data(), stride, w, h, 0};
        return true;
    }

    return false;
}

bool VideoEffectPipeline::ProcessCpuFrame(const cohavora_video_cpu_frame_v1& in_frame,
                                          cohavora_video_cpu_frame_v1& out_frame) {
    frames_processed_.fetch_add(1, std::memory_order_relaxed);
    if (!controller_ || !ValidateCpuFrameInput(in_frame)) {
        frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    const VideoEffectConfig cfg = controller_->GetConfig();
    if (!cfg.HasAnyActiveEffect()) {
        // Recover cleanly when effects are explicitly turned off.
        if (circuit_broken_.load(std::memory_order_acquire)) {
            ResetCircuitBreaker();
        }
        frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    if (circuit_broken_.load(std::memory_order_acquire)) {
        if (controller_->GetRevision() !=
            circuit_broken_config_rev_.load(std::memory_order_acquire)) {
            ResetCircuitBreaker();
        } else {
            frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
    }

    if (cfg.IsExternalPluginActive()) {
        if (TryProcessExternalPluginCpu(in_frame, cfg, out_frame)) {
            frames_effect_rendered_.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
        if (circuit_broken_.load(std::memory_order_acquire) ||
            cfg.virtual_background.mode == VirtualBackgroundMode::Plugin) {
            frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
    }

    // Submit latest frame into bounded 1-slot async inference mailbox (non-blocking).
    MaybeSubmitCpuInference(in_frame, cfg);

    VideoEffectRenderInput render_input;
    render_input.config = cfg;
    render_input.rotation_degrees = in_frame.rotation_degrees;
    render_input.timestamp_us = in_frame.timestamp_us;

    std::shared_ptr<const FaceReshapeMeshOutput> mesh_ref;
    std::shared_ptr<const SegmentationResult> seg_ref;
    std::shared_ptr<const std::vector<uint8_t>> bg_copy;
    uint32_t bg_w = 0, bg_h = 0;
    uint64_t bg_rev = 0;
    std::shared_ptr<const std::vector<uint8_t>> lut_copy;
    uint32_t lut_w = 0, lut_h = 0;
    uint64_t lut_rev = 0;
    {
        std::lock_guard<std::mutex> lock(result_mutex_);
        if (latest_mesh_) {
            mesh_ref = latest_mesh_;
            render_input.reshape_mesh = mesh_ref.get();
        }
        if (latest_seg_result_ && !latest_seg_result_->mask_u8.empty() &&
            latest_seg_result_->mask_width > 0 && latest_seg_result_->mask_height > 0) {
            seg_ref = latest_seg_result_;
            render_input.segmentation_mask = {
                seg_ref->mask_u8.data(),
                seg_ref->mask_width,
                seg_ref->mask_height,
                seg_ref->mask_width,
                latest_seg_revision_,
            };
        }
        if (bg_image_rgba_ && !bg_image_rgba_->empty()) {
            bg_copy = bg_image_rgba_;
            bg_w = bg_image_w_;
            bg_h = bg_image_h_;
            bg_rev = bg_image_rev_;
            render_input.background_image = {bg_copy->data(), bg_w, bg_h, bg_w * 4u, bg_rev};
        }
        if (lut_image_rgba_ && !lut_image_rgba_->empty()) {
            lut_copy = lut_image_rgba_;
            lut_w = lut_image_w_;
            lut_h = lut_image_h_;
            lut_rev = lut_image_rev_;
            render_input.lut_image = {lut_copy->data(), lut_w, lut_h, lut_w * 4u, lut_rev};
        }
    }

    std::shared_ptr<IVideoEffectRenderer> renderer;
    {
        std::lock_guard<std::mutex> lock(renderer_mutex_);
        renderer = renderer_;
    }

    if (renderer) {
        std::string init_err;
        if (renderer->EnsureInitialized(&init_err)) {
            const auto t0 = std::chrono::steady_clock::now();
            std::string err;
            if (renderer->ProcessCpuFrame(in_frame, render_input, &out_frame, &err)) {
                const uint64_t elapsed_us = ElapsedUsSince(t0);
                last_render_us_.store(elapsed_us, std::memory_order_release);
                const bool is_cold_start =
                    !renderer_warmed_up_.exchange(true, std::memory_order_acq_rel);
                if (is_cold_start) {
                    consecutive_render_failures_.store(0, std::memory_order_release);
                } else {
                    RecordSuccess(elapsed_us, false);
                }
                if (!circuit_broken_.load(std::memory_order_acquire)) {
                    frames_effect_rendered_.fetch_add(1, std::memory_order_relaxed);
                    return true;
                }
                frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
                return false;
            }
        }
    }

    if (!options_.enable_cpu_fallback) {
        frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    const auto t0 = std::chrono::steady_clock::now();
    if (ApplyBuiltinCpuEffects(in_frame, render_input, out_frame)) {
        const uint64_t elapsed_us = ElapsedUsSince(t0);
        last_render_us_.store(elapsed_us, std::memory_order_release);
        RecordSuccess(elapsed_us, false);
        if (!circuit_broken_.load(std::memory_order_acquire)) {
            frames_effect_rendered_.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
    }

    frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
    return false;
}

bool VideoEffectPipeline::ProcessNativeFrame(const lk_native_frame_descriptor& in_frame,
                                             lk_native_frame_descriptor& out_frame) {
    frames_processed_.fetch_add(1, std::memory_order_relaxed);
    if (!controller_ || in_frame.struct_size != sizeof(lk_native_frame_descriptor) ||
        in_frame.width == 0 || in_frame.height == 0) {
        frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    const VideoEffectConfig cfg = controller_->GetConfig();
    if (!cfg.HasAnyActiveEffect()) {
        if (circuit_broken_.load(std::memory_order_acquire)) {
            ResetCircuitBreaker();
        }
        frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    if (circuit_broken_.load(std::memory_order_acquire)) {
        if (controller_->GetRevision() !=
            circuit_broken_config_rev_.load(std::memory_order_acquire)) {
            ResetCircuitBreaker();
        } else {
            frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
    }

    if (cfg.IsExternalPluginActive()) {
        if (TryProcessExternalPluginNative(in_frame, cfg, out_frame)) {
            frames_effect_rendered_.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
        if (circuit_broken_.load(std::memory_order_acquire)) {
            frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
    }

    std::shared_ptr<IVideoEffectRenderer> renderer;
    {
        std::lock_guard<std::mutex> lock(renderer_mutex_);
        renderer = renderer_;
    }
    if (!renderer || !renderer->SupportsNativeFrameKind(in_frame.frame_kind)) {
        frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    VideoEffectRenderInput render_input;
    render_input.config = cfg;
    render_input.rotation_degrees = in_frame.rotation_degrees;
    render_input.timestamp_us = in_frame.timestamp_us;

    std::shared_ptr<const FaceReshapeMeshOutput> mesh_ref;
    std::shared_ptr<const SegmentationResult> seg_ref;
    std::shared_ptr<const std::vector<uint8_t>> bg_copy;
    uint32_t bg_w = 0, bg_h = 0;
    uint64_t bg_rev = 0;
    std::shared_ptr<const std::vector<uint8_t>> lut_copy;
    uint32_t lut_w = 0, lut_h = 0;
    uint64_t lut_rev = 0;
    {
        std::lock_guard<std::mutex> lock(result_mutex_);
        if (latest_mesh_) {
            mesh_ref = latest_mesh_;
            render_input.reshape_mesh = mesh_ref.get();
        }
        if (latest_seg_result_ && !latest_seg_result_->mask_u8.empty() &&
            latest_seg_result_->mask_width > 0 && latest_seg_result_->mask_height > 0) {
            seg_ref = latest_seg_result_;
            render_input.segmentation_mask = {
                seg_ref->mask_u8.data(),
                seg_ref->mask_width,
                seg_ref->mask_height,
                seg_ref->mask_width,
                latest_seg_revision_,
            };
        }
        if (bg_image_rgba_ && !bg_image_rgba_->empty()) {
            bg_copy = bg_image_rgba_;
            bg_w = bg_image_w_;
            bg_h = bg_image_h_;
            bg_rev = bg_image_rev_;
            render_input.background_image = {bg_copy->data(), bg_w, bg_h, bg_w * 4u, bg_rev};
        }
        if (lut_image_rgba_ && !lut_image_rgba_->empty()) {
            lut_copy = lut_image_rgba_;
            lut_w = lut_image_w_;
            lut_h = lut_image_h_;
            lut_rev = lut_image_rev_;
            render_input.lut_image = {lut_copy->data(), lut_w, lut_h, lut_w * 4u, lut_rev};
        }
    }

    std::string init_err;
    if (!renderer->EnsureInitialized(&init_err)) {
        RecordFailure(false);
        frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    const auto t0 = std::chrono::steady_clock::now();
    std::string err;
    const bool ok = renderer->ProcessNativeFrame(in_frame, render_input, &out_frame, &err);
    const uint64_t elapsed_us = ElapsedUsSince(t0);
    last_render_us_.store(elapsed_us, std::memory_order_release);

    if (!ok) {
        RecordFailure(false);
        frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    const bool is_cold_start = !renderer_warmed_up_.exchange(true, std::memory_order_acq_rel);
    if (is_cold_start) {
        consecutive_render_failures_.store(0, std::memory_order_release);
    } else {
        RecordSuccess(elapsed_us, false);
    }
    if (circuit_broken_.load(std::memory_order_acquire)) {
        if (out_frame.release_fn) {
            out_frame.release_fn(out_frame.release_owner, nullptr);
        }
        out_frame = {};
        frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    frames_effect_rendered_.fetch_add(1, std::memory_order_relaxed);
    return true;
}

void VideoEffectPipeline::RecordSuccess(uint64_t elapsed_us, bool is_inference) noexcept {
    std::atomic<uint32_t>* const streak =
        is_inference ? &consecutive_inference_failures_ : &consecutive_render_failures_;
    if (elapsed_us > options_.circuit_break_threshold_us) {
        streak->store(options_.max_consecutive_failures, std::memory_order_release);
        circuit_broken_.store(true, std::memory_order_release);
        if (controller_) {
            circuit_broken_config_rev_.store(controller_->GetRevision(), std::memory_order_release);
        }
        return;
    }

    streak->store(0, std::memory_order_release);
    if (is_inference) {
        if (elapsed_us > options_.step_down_threshold_us) {
            throttled_to_15fps_.store(true, std::memory_order_release);
            consecutive_fast_inferences_.store(0, std::memory_order_release);
        } else if (throttled_to_15fps_.load(std::memory_order_acquire)) {
            if (elapsed_us <= 20000ULL) {
                const uint32_t fast_count =
                    consecutive_fast_inferences_.fetch_add(1, std::memory_order_acq_rel) + 1u;
                if (fast_count >= options_.recovery_fast_frames) {
                    throttled_to_15fps_.store(false, std::memory_order_release);
                    consecutive_fast_inferences_.store(0, std::memory_order_release);
                }
            } else {
                consecutive_fast_inferences_.store(0, std::memory_order_release);
            }
        }
    }
}

void VideoEffectPipeline::RecordFailure(bool is_inference) noexcept {
    if (is_inference) {
        inference_failures_.fetch_add(1, std::memory_order_relaxed);
    } else {
        render_failures_.fetch_add(1, std::memory_order_relaxed);
    }
    std::atomic<uint32_t>* const streak =
        is_inference ? &consecutive_inference_failures_ : &consecutive_render_failures_;
    const uint32_t failures = streak->fetch_add(1, std::memory_order_acq_rel) + 1u;
    if (failures >= options_.max_consecutive_failures) {
        circuit_broken_.store(true, std::memory_order_release);
        if (controller_) {
            circuit_broken_config_rev_.store(controller_->GetRevision(), std::memory_order_release);
        }
    }
}

VideoEffectPipelineDiagnostics VideoEffectPipeline::GetDiagnostics() const {
    VideoEffectPipelineDiagnostics d;
    d.frames_processed = frames_processed_.load(std::memory_order_relaxed);
    d.frames_effect_rendered = frames_effect_rendered_.load(std::memory_order_relaxed);
    d.frames_passed_through = frames_passed_through_.load(std::memory_order_relaxed);
    d.inference_submitted = inference_submitted_.load(std::memory_order_relaxed);
    d.inference_completed = inference_completed_.load(std::memory_order_relaxed);
    d.inference_dropped = inference_dropped_.load(std::memory_order_relaxed);
    d.inference_failures = inference_failures_.load(std::memory_order_relaxed);
    d.render_failures = render_failures_.load(std::memory_order_relaxed);
    d.last_inference_us = last_inference_us_.load(std::memory_order_relaxed);
    d.last_render_us = last_render_us_.load(std::memory_order_relaxed);
    d.consecutive_failures = std::max(
        consecutive_inference_failures_.load(std::memory_order_acquire),
        consecutive_render_failures_.load(std::memory_order_acquire));
    d.throttled_to_15fps = throttled_to_15fps_.load(std::memory_order_acquire);
    d.circuit_broken = circuit_broken_.load(std::memory_order_acquire);
    d.backend_kind = backend_kind_;
    d.hardware_accelerated = hardware_accelerated_;
    return d;
}

} // namespace cohavora::plugin
