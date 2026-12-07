// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace livekit::android {

constexpr int32_t kAndroidColorFormatYuv420Planar = 19;
constexpr int32_t kAndroidColorFormatYuv420PackedPlanar = 20;
constexpr int32_t kAndroidColorFormatYuv420SemiPlanar = 21;
constexpr int32_t kAndroidColorFormatYuv420PackedSemiPlanar = 39;
constexpr int32_t kAndroidColorFormatTiYuv420PackedSemiPlanar = 0x7f000100;
constexpr int32_t kAndroidColorFormatYuv420Flexible = 0x7f420888;
constexpr int32_t kAndroidColorFormatYv12 = 0x32315659;
constexpr int32_t kAndroidColorFormatNv21 = 17;

struct AndroidCodecCandidate {
    std::string name;
    bool has_codec_flags = false;
    bool hardware_accelerated = false;
    bool software_only = false;
    bool is_alias = false;
};

struct KeyFrameInfo {
    bool is_keyframe = false;
    int width = 0;
    int height = 0;
    int bit_depth = 8;
    bool supported_by_surface = false;
};

enum class AndroidYuvPixelLayout {
    kUnknown = 0,
    kPlanarI420 = 1,
    kPlanarYv12 = 2,
    kSemiPlanarNv12 = 3,
    kSemiPlanarNv21 = 4,
};

struct AndroidYuvLayout {
    int32_t color_format = 0;
    int coded_width = 0;
    int coded_height = 0;
    int stride = 0;
    int slice_height = 0;
    bool has_crop = false;
    int crop_left = 0;
    int crop_top = 0;
    int crop_right = 0;
    int crop_bottom = 0;
};

namespace detail {

inline bool StartsWithIgnoreCase(std::string_view value, std::string_view prefix) {
    if (value.size() < prefix.size()) return false;
    for (size_t i = 0; i < prefix.size(); ++i) {
        const auto a = static_cast<unsigned char>(value[i]);
        const auto b = static_cast<unsigned char>(prefix[i]);
        if (std::tolower(a) != std::tolower(b)) return false;
    }
    return true;
}

inline bool EndsWithIgnoreCase(std::string_view value, std::string_view suffix) {
    if (value.size() < suffix.size()) return false;
    const size_t offset = value.size() - suffix.size();
    for (size_t i = 0; i < suffix.size(); ++i) {
        const auto a = static_cast<unsigned char>(value[offset + i]);
        const auto b = static_cast<unsigned char>(suffix[i]);
        if (std::tolower(a) != std::tolower(b)) return false;
    }
    return true;
}

inline bool ContainsIgnoreCase(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) return true;
    if (haystack.size() < needle.size()) return false;
    for (size_t i = 0; i <= haystack.size() - needle.size(); ++i) {
        if (StartsWithIgnoreCase(haystack.substr(i), needle)) return true;
    }
    return false;
}

class BitReader {
public:
    BitReader(const uint8_t* data, size_t size) : data_(data), size_(size) {}

    bool ReadBits(int count, uint32_t* out) {
        if (count < 0 || count > 32) return false;
        uint32_t value = 0;
        for (int i = 0; i < count; ++i) {
            const size_t byte_index = bit_pos_ >> 3;
            if (byte_index >= size_) return false;
            const int bit_shift = 7 - static_cast<int>(bit_pos_ & 7);
            value = (value << 1) | ((data_[byte_index] >> bit_shift) & 1U);
            ++bit_pos_;
        }
        if (out) *out = value;
        return true;
    }

    bool SkipBits(int count) {
        if (count < 0) return false;
        const size_t total_bits = size_ * 8;
        if (static_cast<size_t>(count) > total_bits - bit_pos_) return false;
        bit_pos_ += static_cast<size_t>(count);
        return true;
    }

    bool SkipUvlc() {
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

inline bool ReadLeb128(const uint8_t* data, size_t size, size_t* pos, uint64_t* value) {
    uint64_t result = 0;
    for (int i = 0; i < 8; ++i) {
        if (*pos >= size) return false;
        const uint8_t byte = data[(*pos)++];
        result |= static_cast<uint64_t>(byte & 0x7FU) << (i * 7);
        if ((byte & 0x80U) == 0) {
            *value = result;
            return true;
        }
    }
    return false;
}

inline bool ParseAv1SequenceHeaderObu(const uint8_t* data, size_t size, KeyFrameInfo* out) {
    BitReader br(data, size);
    uint32_t seq_profile = 0;
    uint32_t still_picture = 0;
    uint32_t reduced_still_picture_header = 0;
    if (!br.ReadBits(3, &seq_profile) ||
        !br.ReadBits(1, &still_picture) ||
        !br.ReadBits(1, &reduced_still_picture_header)) {
        return false;
    }
    (void)still_picture;

    if (reduced_still_picture_header != 0) {
        if (!br.SkipBits(5)) return false;
    } else {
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
        for (uint32_t i = 0; i <= operating_points_cnt_minus_1; ++i) {
            uint32_t seq_level_idx = 0;
            if (!br.SkipBits(12) || !br.ReadBits(5, &seq_level_idx)) return false;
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
    }

    uint32_t frame_width_bits_minus_1 = 0;
    uint32_t frame_height_bits_minus_1 = 0;
    if (!br.ReadBits(4, &frame_width_bits_minus_1) ||
        !br.ReadBits(4, &frame_height_bits_minus_1)) {
        return false;
    }
    uint32_t max_frame_width_minus_1 = 0;
    uint32_t max_frame_height_minus_1 = 0;
    if (!br.ReadBits(static_cast<int>(frame_width_bits_minus_1) + 1, &max_frame_width_minus_1) ||
        !br.ReadBits(static_cast<int>(frame_height_bits_minus_1) + 1, &max_frame_height_minus_1)) {
        return false;
    }

    if (reduced_still_picture_header == 0) {
        uint32_t frame_id_numbers_present_flag = 0;
        if (!br.ReadBits(1, &frame_id_numbers_present_flag)) return false;
        if (frame_id_numbers_present_flag != 0 && !br.SkipBits(7)) return false;
    }
    if (!br.SkipBits(3)) return false;

    if (reduced_still_picture_header == 0) {
        if (!br.SkipBits(4)) return false;
        uint32_t enable_order_hint = 0;
        if (!br.ReadBits(1, &enable_order_hint)) return false;
        if (enable_order_hint != 0 && !br.SkipBits(2)) return false;
        uint32_t seq_choose_screen_content_tools = 0;
        if (!br.ReadBits(1, &seq_choose_screen_content_tools)) return false;
        uint32_t seq_force_screen_content_tools = 2;
        if (seq_choose_screen_content_tools == 0) {
            if (!br.ReadBits(1, &seq_force_screen_content_tools)) return false;
        }
        if (seq_force_screen_content_tools > 0) {
            uint32_t seq_choose_integer_mv = 0;
            if (!br.ReadBits(1, &seq_choose_integer_mv)) return false;
            if (seq_choose_integer_mv == 0 && !br.SkipBits(1)) return false;
        }
        if (enable_order_hint != 0 && !br.SkipBits(3)) return false;
    }
    if (!br.SkipBits(3)) return false;

    uint32_t high_bitdepth = 0;
    if (!br.ReadBits(1, &high_bitdepth)) return false;
    int bit_depth = 8;
    if (seq_profile == 2 && high_bitdepth != 0) {
        uint32_t twelve_bit = 0;
        if (!br.ReadBits(1, &twelve_bit)) return false;
        bit_depth = (twelve_bit != 0) ? 12 : 10;
    } else if (seq_profile <= 2) {
        bit_depth = (high_bitdepth != 0) ? 10 : 8;
    }
    uint32_t mono_chrome = 0;
    if (seq_profile != 1) {
        if (!br.ReadBits(1, &mono_chrome)) return false;
    }

    out->width = static_cast<int>(max_frame_width_minus_1 + 1);
    out->height = static_cast<int>(max_frame_height_minus_1 + 1);
    out->bit_depth = bit_depth;
    out->supported_by_surface = (seq_profile == 0 && bit_depth == 8 && mono_chrome == 0);
    return out->width > 0 && out->height > 0;
}

}  // namespace detail

inline bool IsSoftwareAndroidCodecName(std::string_view name) {
    return detail::StartsWithIgnoreCase(name, "OMX.google.") ||
           detail::StartsWithIgnoreCase(name, "c2.android.") ||
           detail::StartsWithIgnoreCase(name, "c2.google.");
}

inline bool IsSecureAndroidCodecName(std::string_view name) {
    return detail::EndsWithIgnoreCase(name, ".secure") ||
           detail::ContainsIgnoreCase(name, ".secure.");
}

inline bool IsCodec2Name(std::string_view name) {
    return detail::StartsWithIgnoreCase(name, "c2.");
}

inline bool IsHardwareDecoderCandidate(const AndroidCodecCandidate& candidate) {
    if (candidate.name.empty() || candidate.is_alias || IsSecureAndroidCodecName(candidate.name)) {
        return false;
    }
    if (IsSoftwareAndroidCodecName(candidate.name)) {
        return false;
    }
    if (candidate.has_codec_flags) {
        return candidate.hardware_accelerated && !candidate.software_only;
    }
    return true;
}

inline bool IsSystemSoftwareDecoderCandidate(const AndroidCodecCandidate& candidate) {
    if (candidate.name.empty() || candidate.is_alias || IsSecureAndroidCodecName(candidate.name)) {
        return false;
    }
    if (!IsSoftwareAndroidCodecName(candidate.name)) {
        return false;
    }
    if (candidate.has_codec_flags) {
        return !candidate.hardware_accelerated;
    }
    return true;
}

inline std::optional<std::string> SelectPreferredHardwareDecoder(
        const std::vector<AndroidCodecCandidate>& candidates) {
    std::optional<std::string> omx_fallback;
    for (const auto& candidate : candidates) {
        if (!IsHardwareDecoderCandidate(candidate)) continue;
        if (IsCodec2Name(candidate.name)) {
            return candidate.name;
        }
        if (!omx_fallback.has_value()) {
            omx_fallback = candidate.name;
        }
    }
    return omx_fallback;
}

inline std::optional<std::string> SelectPreferredSoftwareDecoder(
        const std::vector<AndroidCodecCandidate>& candidates) {
    std::optional<std::string> omx_fallback;
    for (const auto& candidate : candidates) {
        if (!IsSystemSoftwareDecoderCandidate(candidate)) continue;
        if (IsCodec2Name(candidate.name)) {
            return candidate.name;
        }
        if (!omx_fallback.has_value()) {
            omx_fallback = candidate.name;
        }
    }
    return omx_fallback;
}

inline bool IsVp9ProfileSupportedByHardwareSurface(std::string_view profile_id) {
    return profile_id.empty() || profile_id == "0";
}

inline bool IsAv1ProfileSupportedByHardwareSurface(std::string_view profile) {
    return profile.empty() || profile == "0";
}

inline KeyFrameInfo ParseVp8KeyFrameInfo(const uint8_t* data, size_t size) {
    KeyFrameInfo info;
    if (!data || size < 10) return info;
    const uint32_t frame_tag = static_cast<uint32_t>(data[0]) |
                               (static_cast<uint32_t>(data[1]) << 8) |
                               (static_cast<uint32_t>(data[2]) << 16);
    if ((frame_tag & 0x01U) != 0) return info;
    if (data[3] != 0x9DU || data[4] != 0x01U || data[5] != 0x2AU) return info;

    const int width = static_cast<int>((static_cast<uint32_t>(data[6]) |
                                        (static_cast<uint32_t>(data[7]) << 8)) & 0x3FFFU);
    const int height = static_cast<int>((static_cast<uint32_t>(data[8]) |
                                         (static_cast<uint32_t>(data[9]) << 8)) & 0x3FFFU);
    if (width <= 0 || height <= 0) return info;

    info.is_keyframe = true;
    info.width = width;
    info.height = height;
    info.bit_depth = 8;
    info.supported_by_surface = true;
    return info;
}

inline KeyFrameInfo ParseAv1KeyFrameInfo(const uint8_t* data, size_t size) {
    KeyFrameInfo info;
    if (!data || size == 0) return info;

    bool saw_sequence_header = false;
    size_t pos = 0;
    while (pos < size) {
        const uint8_t header = data[pos++];
        if ((header & 0x80U) != 0) return KeyFrameInfo{};
        const uint8_t obu_type = (header >> 3) & 0x0FU;
        const bool extension_flag = (header & 0x04U) != 0;
        const bool has_size_field = (header & 0x02U) != 0;
        if (extension_flag) {
            if (pos >= size) return KeyFrameInfo{};
            ++pos;
        }
        uint64_t obu_size = size - pos;
        if (has_size_field) {
            if (!detail::ReadLeb128(data, size, &pos, &obu_size)) return KeyFrameInfo{};
            if (obu_size > size - pos) return KeyFrameInfo{};
        }
        if (obu_type == 1U) {
            if (!detail::ParseAv1SequenceHeaderObu(data + pos, static_cast<size_t>(obu_size), &info)) {
                return KeyFrameInfo{};
            }
            saw_sequence_header = true;
        }
        pos += static_cast<size_t>(obu_size);
    }

    if (!saw_sequence_header) return KeyFrameInfo{};
    info.is_keyframe = true;
    return info;
}

inline AndroidYuvPixelLayout ClassifyAndroidYuvColorFormat(int32_t color_format) {
    switch (color_format) {
        case kAndroidColorFormatYuv420Planar:
        case kAndroidColorFormatYuv420PackedPlanar:
        case kAndroidColorFormatYuv420Flexible:
            return AndroidYuvPixelLayout::kPlanarI420;
        case kAndroidColorFormatYv12:
            return AndroidYuvPixelLayout::kPlanarYv12;
        case kAndroidColorFormatYuv420SemiPlanar:
        case kAndroidColorFormatYuv420PackedSemiPlanar:
        case kAndroidColorFormatTiYuv420PackedSemiPlanar:
            return AndroidYuvPixelLayout::kSemiPlanarNv12;
        case kAndroidColorFormatNv21:
            return AndroidYuvPixelLayout::kSemiPlanarNv21;
        default:
            return AndroidYuvPixelLayout::kUnknown;
    }
}

inline bool ComputeVisibleRect(
        const AndroidYuvLayout& layout,
        int* out_left,
        int* out_top,
        int* out_width,
        int* out_height) {
    if (layout.coded_width <= 0 || layout.coded_height <= 0) return false;
    int left = 0;
    int top = 0;
    int right = layout.coded_width - 1;
    int bottom = layout.coded_height - 1;
    if (layout.has_crop &&
        layout.crop_left >= 0 &&
        layout.crop_top >= 0 &&
        layout.crop_right >= layout.crop_left &&
        layout.crop_bottom >= layout.crop_top) {
        left = layout.crop_left;
        top = layout.crop_top;
        right = std::min(layout.crop_right, layout.coded_width - 1);
        bottom = std::min(layout.crop_bottom, layout.coded_height - 1);
    }
    const int width = right - left + 1;
    const int height = bottom - top + 1;
    if (width <= 0 || height <= 0) return false;
    if (out_left) *out_left = left;
    if (out_top) *out_top = top;
    if (out_width) *out_width = width;
    if (out_height) *out_height = height;
    return true;
}

inline bool CopyAndroidYuvToI420Planes(
        const uint8_t* src,
        size_t src_size,
        const AndroidYuvLayout& layout,
        uint8_t* dst_y,
        int dst_stride_y,
        uint8_t* dst_u,
        int dst_stride_u,
        uint8_t* dst_v,
        int dst_stride_v) {
    if (!src || !dst_y || !dst_u || !dst_v) return false;

    const AndroidYuvPixelLayout pixel_layout = ClassifyAndroidYuvColorFormat(layout.color_format);
    if (pixel_layout == AndroidYuvPixelLayout::kUnknown) return false;

    int crop_left = 0;
    int crop_top = 0;
    int visible_width = 0;
    int visible_height = 0;
    if (!ComputeVisibleRect(layout, &crop_left, &crop_top, &visible_width, &visible_height)) {
        return false;
    }

    const int stride = std::max(layout.stride, layout.coded_width);
    const int slice_height = std::max(layout.slice_height, layout.coded_height);
    const int uv_visible_width = (visible_width + 1) / 2;
    const int uv_visible_height = (visible_height + 1) / 2;
    const int uv_crop_left = crop_left / 2;
    const int uv_crop_top = crop_top / 2;
    if (dst_stride_y < visible_width ||
        dst_stride_u < uv_visible_width ||
        dst_stride_v < uv_visible_width) {
        return false;
    }

    const size_t y_plane_bytes = static_cast<size_t>(stride) * static_cast<size_t>(slice_height);
    if (y_plane_bytes > src_size) return false;
    const size_t y_last_row_end =
        static_cast<size_t>(crop_top + visible_height - 1) * static_cast<size_t>(stride) +
        static_cast<size_t>(crop_left + visible_width);
    if (y_last_row_end > src_size) return false;

    const bool semi_planar = (pixel_layout == AndroidYuvPixelLayout::kSemiPlanarNv12 ||
                              pixel_layout == AndroidYuvPixelLayout::kSemiPlanarNv21);
    if (!semi_planar) {
        const int uv_stride = (stride + 1) / 2;
        const int uv_slice_height = (slice_height + 1) / 2;
        const size_t uv_plane_bytes =
            static_cast<size_t>(uv_stride) * static_cast<size_t>(uv_slice_height);
        const size_t plane1_offset = y_plane_bytes;
        const size_t plane2_offset = plane1_offset + uv_plane_bytes;
        const size_t uv_last_row_end =
            static_cast<size_t>(uv_crop_top + uv_visible_height - 1) * static_cast<size_t>(uv_stride) +
            static_cast<size_t>(uv_crop_left + uv_visible_width);
        if (plane2_offset > src_size || uv_last_row_end > src_size - plane2_offset) {
            return false;
        }

        for (int row = 0; row < visible_height; ++row) {
            const uint8_t* y_src = src + static_cast<size_t>(crop_top + row) * stride + crop_left;
            std::memcpy(dst_y + static_cast<size_t>(row) * dst_stride_y, y_src, visible_width);
        }

        const bool swap_uv = (pixel_layout == AndroidYuvPixelLayout::kPlanarYv12);
        uint8_t* plane1_dst = swap_uv ? dst_v : dst_u;
        int plane1_dst_stride = swap_uv ? dst_stride_v : dst_stride_u;
        uint8_t* plane2_dst = swap_uv ? dst_u : dst_v;
        int plane2_dst_stride = swap_uv ? dst_stride_u : dst_stride_v;

        const uint8_t* plane1_src = src + plane1_offset;
        const uint8_t* plane2_src = src + plane2_offset;
        for (int row = 0; row < uv_visible_height; ++row) {
            const size_t src_off = static_cast<size_t>(uv_crop_top + row) * uv_stride + uv_crop_left;
            std::memcpy(plane1_dst + static_cast<size_t>(row) * plane1_dst_stride,
                        plane1_src + src_off,
                        uv_visible_width);
            std::memcpy(plane2_dst + static_cast<size_t>(row) * plane2_dst_stride,
                        plane2_src + src_off,
                        uv_visible_width);
        }
        return true;
    }

    const int uv_stride = stride;
    const size_t uv_offset = y_plane_bytes;
    const size_t uv_last_row_end =
        static_cast<size_t>(uv_crop_top + uv_visible_height - 1) * static_cast<size_t>(uv_stride) +
        static_cast<size_t>(uv_crop_left + uv_visible_width) * 2;
    if (uv_offset > src_size || uv_last_row_end > src_size - uv_offset) {
        return false;
    }

    for (int row = 0; row < visible_height; ++row) {
        const uint8_t* y_src = src + static_cast<size_t>(crop_top + row) * stride + crop_left;
        std::memcpy(dst_y + static_cast<size_t>(row) * dst_stride_y, y_src, visible_width);
    }

    const bool swap_uv = (pixel_layout == AndroidYuvPixelLayout::kSemiPlanarNv21);
    const uint8_t* uv_src = src + uv_offset;
    for (int row = 0; row < uv_visible_height; ++row) {
        const uint8_t* row_src =
            uv_src + static_cast<size_t>(uv_crop_top + row) * uv_stride +
            static_cast<size_t>(uv_crop_left) * 2;
        uint8_t* u_row = dst_u + static_cast<size_t>(row) * dst_stride_u;
        uint8_t* v_row = dst_v + static_cast<size_t>(row) * dst_stride_v;
        for (int col = 0; col < uv_visible_width; ++col) {
            const uint8_t first = row_src[col * 2];
            const uint8_t second = row_src[col * 2 + 1];
            u_row[col] = swap_uv ? second : first;
            v_row[col] = swap_uv ? first : second;
        }
    }
    return true;
}

}  // namespace livekit::android
