// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>

#if __has_include("api/video/encoded_image.h") && __has_include("api/video/video_codec_type.h")
#include "api/video/encoded_image.h"
#include "api/video/video_codec_type.h"
#define COHAVORA_HAS_WEBRTC_ENCODED_IMAGE_HEADER 1
#endif

namespace livekit::rtc {

namespace detail {

class SvcBitReader {
public:
    SvcBitReader(const uint8_t* data, size_t size) noexcept
        : data_(data), size_(size) {}

    bool ReadBits(int count, uint32_t* out) noexcept {
        if (count < 0 || count > 32) return false;
        const size_t total_bits = size_ * 8u;
        if (static_cast<size_t>(count) > total_bits - bit_pos_) return false;
        uint32_t value = 0;
        for (int i = 0; i < count; ++i) {
            const size_t byte_index = bit_pos_ >> 3;
            const int bit_shift = 7 - static_cast<int>(bit_pos_ & 7u);
            value = (value << 1) | ((data_[byte_index] >> bit_shift) & 1u);
            ++bit_pos_;
        }
        if (out) *out = value;
        return true;
    }

    bool SkipBits(int count) noexcept {
        if (count < 0) return false;
        const size_t total_bits = size_ * 8u;
        if (static_cast<size_t>(count) > total_bits - bit_pos_) return false;
        bit_pos_ += static_cast<size_t>(count);
        return true;
    }

    bool SkipUvlc() noexcept {
        int leading_zeros = 0;
        while (leading_zeros < 32) {
            uint32_t bit = 0;
            if (!ReadBits(1, &bit)) return false;
            if (bit != 0) break;
            ++leading_zeros;
        }
        if (leading_zeros >= 32) return true;
        return SkipBits(leading_zeros);
    }

private:
    const uint8_t* data_ = nullptr;
    size_t size_ = 0;
    size_t bit_pos_ = 0;
};

inline bool ReadAv1Leb128(
        const uint8_t* data, size_t size, size_t* pos, uint64_t* value) noexcept {
    uint64_t result = 0;
    for (int i = 0; i < 8; ++i) {
        if (*pos >= size) return false;
        const uint8_t byte = data[(*pos)++];
        result |= static_cast<uint64_t>(byte & 0x7Fu) << (i * 7);
        if ((byte & 0x80u) == 0) {
            *value = result;
            return true;
        }
    }
    return false;
}

inline bool ParseAv1SeqHeaderHasMultiSpatial(const uint8_t* data, size_t size) noexcept {
    SvcBitReader br(data, size);
    uint32_t seq_profile = 0;
    uint32_t still_picture = 0;
    uint32_t reduced_still_picture_header = 0;
    if (!br.ReadBits(3, &seq_profile) ||
        !br.ReadBits(1, &still_picture) ||
        !br.ReadBits(1, &reduced_still_picture_header)) {
        return false;
    }
    (void)seq_profile;
    (void)still_picture;
    if (reduced_still_picture_header != 0) {
        return false;
    }

    uint32_t timing_info_present_flag = 0;
    if (!br.ReadBits(1, &timing_info_present_flag)) return false;
    uint32_t decoder_model_info_present_flag = 0;
    uint32_t buffer_delay_length_minus_1 = 0;
    if (timing_info_present_flag != 0) {
        if (!br.SkipBits(64)) return false;
        uint32_t equal_picture_interval = 0;
        if (!br.ReadBits(1, &equal_picture_interval)) return false;
        if (equal_picture_interval != 0 && !br.SkipUvlc()) return false;
        if (!br.ReadBits(1, &decoder_model_info_present_flag)) return false;
        if (decoder_model_info_present_flag != 0) {
            if (!br.ReadBits(5, &buffer_delay_length_minus_1)) return false;
            if (!br.SkipBits(32 + 5 + 5)) return false;
        }
    }

    uint32_t initial_display_delay_present_flag = 0;
    uint32_t operating_points_cnt_minus_1 = 0;
    if (!br.ReadBits(1, &initial_display_delay_present_flag) ||
        !br.ReadBits(5, &operating_points_cnt_minus_1)) {
        return false;
    }

    bool has_multi_spatial = false;
    for (uint32_t i = 0; i <= operating_points_cnt_minus_1; ++i) {
        uint32_t operating_point_idc = 0;
        uint32_t seq_level_idx = 0;
        if (!br.ReadBits(12, &operating_point_idc) ||
            !br.ReadBits(5, &seq_level_idx)) {
            return false;
        }
        // AV1 Spec 6.4.1: bits [11:8] are spatial layer mask; bit 0 is S0, bits [3:1] are S1..S3.
        const uint32_t spatial_mask = (operating_point_idc >> 8) & 0x0Fu;
        if ((spatial_mask & ~1u) != 0) {
            has_multi_spatial = true;
        }
        if (seq_level_idx > 7 && !br.SkipBits(1)) return false;
        if (decoder_model_info_present_flag != 0) {
            uint32_t present = 0;
            if (!br.ReadBits(1, &present)) return false;
            if (present != 0) {
                const int n = static_cast<int>(buffer_delay_length_minus_1) + 1;
                if (!br.SkipBits(n + n + 1)) return false;
            }
        }
        if (initial_display_delay_present_flag != 0) {
            uint32_t present = 0;
            if (!br.ReadBits(1, &present)) return false;
            if (present != 0 && !br.SkipBits(4)) return false;
        }
    }
    return has_multi_spatial;
}

}  // namespace detail

inline bool HasAv1MultiSpatialOperatingPoints(const uint8_t* data, size_t size) noexcept {
    if (!data || size == 0) return false;
    size_t pos = 0;
    while (pos < size) {
        const uint8_t header = data[pos++];
        if ((header & 0x80u) != 0) return false;  // forbidden_bit must be 0
        const uint8_t obu_type = (header >> 3) & 0x0Fu;
        const bool extension_flag = (header & 0x04u) != 0;
        const bool has_size_field = (header & 0x02u) != 0;
        if (extension_flag) {
            if (pos >= size) return false;
            ++pos;
        }
        uint64_t obu_size = size - pos;
        if (has_size_field) {
            if (!detail::ReadAv1Leb128(data, size, &pos, &obu_size)) return false;
            if (obu_size > size - pos) return false;
        }
        if (obu_type == 1u) {
            return detail::ParseAv1SeqHeaderHasMultiSpatial(
                data + pos, static_cast<size_t>(obu_size));
        }
        pos += static_cast<size_t>(obu_size);
    }
    return false;
}

inline bool IsMultiSpatialLayerSvcMetadata(
        bool is_vp9_or_av1,
        bool is_av1,
        int spatial_index,
        int spatial_layer_count,
        const uint8_t* data,
        size_t size) noexcept {
    if (!is_vp9_or_av1) return false;
    if (spatial_index > 0 || spatial_layer_count >= 2) return true;
    if (is_av1 && data != nullptr && size > 0 &&
        HasAv1MultiSpatialOperatingPoints(data, size)) {
        return true;
    }
    return false;
}

#if defined(COHAVORA_HAS_WEBRTC_ENCODED_IMAGE_HEADER)
inline int CountEncodedSpatialLayers(const webrtc::EncodedImage& input) noexcept {
    int count = 0;
    for (int i = 0; i < webrtc::kMaxSpatialLayers; ++i) {
        if (input.SpatialLayerFrameSize(i).value_or(0) > 0) {
            ++count;
        }
    }
    return count;
}

// Hardware decoders (D3D11VA MFT, Android MediaCodec Surface, HarmonyOS AVCodec)
// do not reliably consume WebRTC's CombineAndDeleteFrames un-indexed multi-spatial-layer
// buffers or K-SVC cross-spatial reference scaling. Single-spatial-layer streams
// (L1T1/L1T2/L1T3) stay on hardware; multi-spatial-layer VP9/AV1 SVC triggers
// synchronous software fallback on the first spatial-SVC keyframe with zero frame loss.
inline bool IsMultiSpatialLayerSvcFrame(
        webrtc::VideoCodecType codec_type,
        const webrtc::EncodedImage& input) noexcept {
    const bool is_vp9 = (codec_type == webrtc::kVideoCodecVP9);
    const bool is_av1 = (codec_type == webrtc::kVideoCodecAV1);
    return IsMultiSpatialLayerSvcMetadata(
        is_vp9 || is_av1,
        is_av1,
        input.SpatialIndex().value_or(0),
        CountEncodedSpatialLayers(input),
        input.data(),
        input.size());
}
#endif

}  // namespace livekit::rtc
