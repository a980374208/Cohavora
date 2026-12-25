// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "ohos_avcodec_video_decoder.h"

#include "ohos_log.h"
#include "ohos_native_image_reader.h"
#include "rtc/retained_vp8_decoder.h"
#include "rtc/svc_decoder_fallback.h"

#include "api/video/encoded_image.h"
#include "api/video/i420_buffer.h"
#include "api/video/video_frame.h"
#include "common_video/h264/h264_common.h"
#include "common_video/h264/sps_parser.h"
#include "libyuv/convert.h"
#include "api/video_codecs/video_decoder_software_fallback_wrapper.h"
#include "modules/video_coding/codecs/av1/dav1d_decoder.h"
#include "modules/video_coding/codecs/h264/include/h264.h"
#include "modules/video_coding/codecs/vp9/include/vp9.h"
#include "modules/video_coding/include/video_error_codes.h"
#include "modules/video_coding/utility/vp9_uncompressed_header_parser.h"

#include <multimedia/player_framework/native_avbuffer.h>
#include <multimedia/player_framework/native_avbuffer_info.h>
#include <multimedia/player_framework/native_avcapability.h>
#include <multimedia/player_framework/native_avcodec_base.h>
#include <multimedia/player_framework/native_avcodec_videodecoder.h>
#include <multimedia/player_framework/native_averrors.h>
#include <multimedia/player_framework/native_avformat.h>
#include <info/application_target_sdk_version.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace livekit::ohos {
namespace {

constexpr size_t kMaxPendingTimestamps = 64;

struct ProbedDecoderNames {
    bool h264_hw = false;
    bool h264_sw = false;
    bool h264_builtin_sw = false;
    bool h265_hw = false;
    bool h265_sw = false;
    bool vp8_hw = false;
    bool vp9_hw = false;
    bool av1_hw = false;
    std::string h264_hw_name;
    std::string h264_sw_name;
    std::string h265_hw_name;
    std::string h265_sw_name;
    std::string vp8_hw_name;
    std::string vp9_hw_name;
    std::string av1_hw_name;
    int32_t h264_hw_pix_fmt = AV_PIXEL_FORMAT_NV12;
    int32_t h264_sw_pix_fmt = AV_PIXEL_FORMAT_NV12;
    int32_t h265_hw_pix_fmt = AV_PIXEL_FORMAT_NV12;
    int32_t h265_sw_pix_fmt = AV_PIXEL_FORMAT_NV12;
    int32_t vp8_hw_pix_fmt = AV_PIXEL_FORMAT_NV12;
    int32_t vp9_hw_pix_fmt = AV_PIXEL_FORMAT_NV12;
    int32_t av1_hw_pix_fmt = AV_PIXEL_FORMAT_NV12;
    int32_t h264_sw_max_w = 0;
    int32_t h264_sw_max_h = 0;
};

bool BuiltinSoftwareH264DecoderAvailable() {
    static const bool available = []() {
        if (!webrtc::H264Decoder::IsSupported()) return false;
        auto dec = webrtc::H264Decoder::Create();
        if (!dec) return false;
        webrtc::VideoDecoder::Settings settings;
        settings.set_codec_type(webrtc::kVideoCodecH264);
        const bool ok = dec->Configure(settings);
        dec->Release();
        return ok;
    }();
    return available;
}

std::string GetParam(const webrtc::CodecParameterMap& params, const char* key) {
    const auto it = params.find(key);
    return it != params.end() ? it->second : std::string{};
}

const char* CodecMimeForDecoder(webrtc::VideoCodecType type) noexcept {
    switch (type) {
    case webrtc::kVideoCodecH264:
        return OH_AVCODEC_MIMETYPE_VIDEO_AVC;
    case webrtc::kVideoCodecH265:
        return OH_AVCODEC_MIMETYPE_VIDEO_HEVC;
    case webrtc::kVideoCodecVP8:
        if (APIAVAILABLE(23, 0, 0)) {
            return OH_AVCODEC_MIMETYPE_VIDEO_VP8;
        }
        return nullptr;
    case webrtc::kVideoCodecVP9:
        if (APIAVAILABLE(23, 0, 0)) {
            return OH_AVCODEC_MIMETYPE_VIDEO_VP9;
        }
        return nullptr;
    case webrtc::kVideoCodecAV1:
        if (APIAVAILABLE(23, 0, 0)) {
            return OH_AVCODEC_MIMETYPE_VIDEO_AV1;
        }
        return nullptr;
    default:
        return nullptr;
    }
}

int32_t PickSupportedPixelFormat(OH_AVCapability* cap) {
    if (!cap) return AV_PIXEL_FORMAT_NV12;
    const int32_t* fmts = nullptr;
    uint32_t num = 0;
    if (OH_AVCapability_GetVideoSupportedPixelFormats(cap, &fmts, &num) != AV_ERR_OK ||
        !fmts || num == 0) {
        return AV_PIXEL_FORMAT_NV12;
    }
    bool has_nv12 = false;
    bool has_i420 = false;
    bool has_nv21 = false;
    for (uint32_t i = 0; i < num; ++i) {
        if (fmts[i] == AV_PIXEL_FORMAT_NV12) has_nv12 = true;
        else if (fmts[i] == AV_PIXEL_FORMAT_YUVI420) has_i420 = true;
        else if (fmts[i] == AV_PIXEL_FORMAT_NV21) has_nv21 = true;
    }
    if (has_nv12) return AV_PIXEL_FORMAT_NV12;
    if (has_i420) return AV_PIXEL_FORMAT_YUVI420;
    if (has_nv21) return AV_PIXEL_FORMAT_NV21;
    return AV_PIXEL_FORMAT_NV12;
}

void ProbeHardwareDecoderMime(const char* mime,
                              bool& out_avail,
                              std::string& out_name,
                              int32_t& out_pix_fmt) {
    if (!mime) return;
    if (OH_AVCapability* cap = OH_AVCodec_GetCapabilityByCategory(mime, false, HARDWARE)) {
        if (OH_AVCapability_IsHardware(cap)) {
            if (const char* name = OH_AVCapability_GetName(cap); name && name[0] != '\0') {
                out_avail = true;
                out_name = name;
                out_pix_fmt = PickSupportedPixelFormat(cap);
            }
        }
    }
}

ProbedDecoderNames ProbeDecoders() {
    ProbedDecoderNames out{};
    ProbeHardwareDecoderMime(OH_AVCODEC_MIMETYPE_VIDEO_AVC, out.h264_hw, out.h264_hw_name, out.h264_hw_pix_fmt);
    if (OH_AVCapability* cap = OH_AVCodec_GetCapabilityByCategory(
            OH_AVCODEC_MIMETYPE_VIDEO_AVC, false, SOFTWARE)) {
        if (!OH_AVCapability_IsHardware(cap)) {
            if (const char* name = OH_AVCapability_GetName(cap); name && name[0] != '\0') {
                out.h264_sw = true;
                out.h264_sw_name = name;
                out.h264_sw_pix_fmt = PickSupportedPixelFormat(cap);
                OH_AVRange w_range{};
                OH_AVRange h_range{};
                if (OH_AVCapability_GetVideoWidthRange(cap, &w_range) == AV_ERR_OK) {
                    out.h264_sw_max_w = w_range.maxVal;
                }
                if (OH_AVCapability_GetVideoHeightRange(cap, &h_range) == AV_ERR_OK) {
                    out.h264_sw_max_h = h_range.maxVal;
                }
            }
        }
    }
    out.h264_builtin_sw = BuiltinSoftwareH264DecoderAvailable();
    ProbeHardwareDecoderMime(OH_AVCODEC_MIMETYPE_VIDEO_HEVC, out.h265_hw, out.h265_hw_name, out.h265_hw_pix_fmt);
    if (OH_AVCapability* cap = OH_AVCodec_GetCapabilityByCategory(
            OH_AVCODEC_MIMETYPE_VIDEO_HEVC, false, SOFTWARE)) {
        if (!OH_AVCapability_IsHardware(cap)) {
            if (const char* name = OH_AVCapability_GetName(cap); name && name[0] != '\0') {
                out.h265_sw = true;
                out.h265_sw_name = name;
                out.h265_sw_pix_fmt = PickSupportedPixelFormat(cap);
            }
        }
    }
    if (APIAVAILABLE(23, 0, 0)) {
        ProbeHardwareDecoderMime(OH_AVCODEC_MIMETYPE_VIDEO_VP8, out.vp8_hw, out.vp8_hw_name, out.vp8_hw_pix_fmt);
        ProbeHardwareDecoderMime(OH_AVCODEC_MIMETYPE_VIDEO_VP9, out.vp9_hw, out.vp9_hw_name, out.vp9_hw_pix_fmt);
        ProbeHardwareDecoderMime(OH_AVCODEC_MIMETYPE_VIDEO_AV1, out.av1_hw, out.av1_hw_name, out.av1_hw_pix_fmt);
    }
    COHAVORA_OHOS_LOGI(
        "OHOS AVCodec decoder probe: h264_hw=%{public}d (%{public}s), h264_sw=%{public}d (%{public}s, pf=%{public}d, max=%{public}dx%{public}d), builtin_h264_sw=%{public}d, h265_hw=%{public}d (%{public}s), h265_sw=%{public}d (%{public}s), vp8_hw=%{public}d (%{public}s), vp9_hw=%{public}d (%{public}s), av1_hw=%{public}d (%{public}s)",
        out.h264_hw ? 1 : 0, out.h264_hw_name.c_str(),
        out.h264_sw ? 1 : 0, out.h264_sw_name.c_str(), out.h264_sw_pix_fmt,
        out.h264_sw_max_w, out.h264_sw_max_h,
        out.h264_builtin_sw ? 1 : 0,
        out.h265_hw ? 1 : 0, out.h265_hw_name.c_str(),
        out.h265_sw ? 1 : 0, out.h265_sw_name.c_str(),
        out.vp8_hw ? 1 : 0, out.vp8_hw_name.c_str(),
        out.vp9_hw ? 1 : 0, out.vp9_hw_name.c_str(),
        out.av1_hw ? 1 : 0, out.av1_hw_name.c_str());
    return out;
}

const ProbedDecoderNames& CachedDecoderProbe() {
    static const ProbedDecoderNames* const cached = new ProbedDecoderNames(ProbeDecoders());
    return *cached;
}

class H265BitReader {
public:
    explicit H265BitReader(const std::vector<uint8_t>& rbsp) noexcept
        : data_(rbsp.data()), size_(rbsp.size()) {}

    bool ReadBits(int n, uint64_t& out) noexcept {
        if (n < 0 || n > 64 || bit_pos_ + static_cast<size_t>(n) > size_ * 8u) {
            return false;
        }
        uint64_t val = 0;
        for (int i = 0; i < n; ++i) {
            const size_t byte_idx = bit_pos_ >> 3;
            const int bit_shift = 7 - static_cast<int>(bit_pos_ & 7u);
            val = (val << 1) | ((data_[byte_idx] >> bit_shift) & 1u);
            ++bit_pos_;
        }
        out = val;
        return true;
    }

    bool SkipBits(int n) noexcept {
        if (n < 0 || bit_pos_ + static_cast<size_t>(n) > size_ * 8u) {
            return false;
        }
        bit_pos_ += static_cast<size_t>(n);
        return true;
    }

    bool ReadUe(uint32_t& out) noexcept {
        int zeros = 0;
        uint64_t bit = 0;
        while (ReadBits(1, bit)) {
            if (bit != 0) break;
            ++zeros;
            if (zeros > 31) return false;
        }
        if (bit == 0) return false;
        if (zeros == 0) {
            out = 0;
            return true;
        }
        uint64_t suffix = 0;
        if (!ReadBits(zeros, suffix)) return false;
        out = static_cast<uint32_t>(((1ULL << zeros) - 1ULL) + suffix);
        return true;
    }

private:
    const uint8_t* data_;
    size_t size_;
    size_t bit_pos_ = 0;
};

struct H265SpsMeta {
    int32_t width = 0;
    int32_t height = 0;
    uint32_t chroma_format_idc = 1;
    uint32_t bit_depth_luma = 8;
    uint32_t bit_depth_chroma = 8;
    bool hw_supported = true;
};

std::optional<H265SpsMeta> ParseH265SpsMeta(
    webrtc::ArrayView<const uint8_t> nal_payload_after_header) {
    if (nal_payload_after_header.size() < 15) return {};
    std::vector<uint8_t> rbsp;
    rbsp.reserve(nal_payload_after_header.size());
    for (size_t i = 0; i < nal_payload_after_header.size(); ++i) {
        if (i >= 2 &&
            nal_payload_after_header[i] == 0x03 &&
            nal_payload_after_header[i - 1] == 0x00 &&
            nal_payload_after_header[i - 2] == 0x00) {
            continue;
        }
        rbsp.push_back(nal_payload_after_header[i]);
    }

    H265BitReader br(rbsp);
    if (!br.SkipBits(4)) return {}; // sps_video_parameter_set_id
    uint64_t max_sub_layers_minus1 = 0;
    if (!br.ReadBits(3, max_sub_layers_minus1)) return {};
    if (!br.SkipBits(1)) return {}; // sps_temporal_id_nesting_flag
    // profile_tier_level(1, max_sub_layers_minus1): 96 bits general tier/profile/level
    if (!br.SkipBits(96)) return {};
    if (max_sub_layers_minus1 > 0) {
        std::vector<uint8_t> profile_present(max_sub_layers_minus1, 0);
        std::vector<uint8_t> level_present(max_sub_layers_minus1, 0);
        for (uint64_t i = 0; i < max_sub_layers_minus1; ++i) {
            uint64_t p = 0;
            uint64_t l = 0;
            if (!br.ReadBits(1, p) || !br.ReadBits(1, l)) return {};
            profile_present[i] = static_cast<uint8_t>(p);
            level_present[i] = static_cast<uint8_t>(l);
        }
        if (max_sub_layers_minus1 < 8) {
            if (!br.SkipBits(static_cast<int>(2 * (8 - max_sub_layers_minus1)))) return {};
        }
        for (uint64_t i = 0; i < max_sub_layers_minus1; ++i) {
            if (profile_present[i] && !br.SkipBits(88)) return {};
            if (level_present[i] && !br.SkipBits(8)) return {};
        }
    }

    uint32_t sps_id = 0;
    uint32_t chroma_format_idc = 0;
    if (!br.ReadUe(sps_id) || !br.ReadUe(chroma_format_idc)) return {};
    if (chroma_format_idc == 3 && !br.SkipBits(1)) return {};

    uint32_t pic_width = 0;
    uint32_t pic_height = 0;
    if (!br.ReadUe(pic_width) || !br.ReadUe(pic_height)) return {};

    uint64_t conf_window_flag = 0;
    if (!br.ReadBits(1, conf_window_flag)) return {};
    uint32_t crop_left = 0;
    uint32_t crop_right = 0;
    uint32_t crop_top = 0;
    uint32_t crop_bottom = 0;
    if (conf_window_flag != 0) {
        if (!br.ReadUe(crop_left) || !br.ReadUe(crop_right) ||
            !br.ReadUe(crop_top) || !br.ReadUe(crop_bottom)) {
            return {};
        }
        const uint32_t sub_w = (chroma_format_idc == 1 || chroma_format_idc == 2) ? 2u : 1u;
        const uint32_t sub_h = (chroma_format_idc == 1) ? 2u : 1u;
        const uint32_t crop_w = (crop_left + crop_right) * sub_w;
        const uint32_t crop_h = (crop_top + crop_bottom) * sub_h;
        if (pic_width > crop_w && pic_height > crop_h) {
            pic_width -= crop_w;
            pic_height -= crop_h;
        }
    }
    uint32_t bit_depth_luma_minus8 = 0;
    uint32_t bit_depth_chroma_minus8 = 0;
    if (!br.ReadUe(bit_depth_luma_minus8) || !br.ReadUe(bit_depth_chroma_minus8)) {
        return {};
    }
    if (pic_width > 0 && pic_width <= 4096 && pic_height > 0 && pic_height <= 4096) {
        H265SpsMeta meta{};
        meta.width = static_cast<int32_t>(pic_width);
        meta.height = static_cast<int32_t>(pic_height);
        meta.chroma_format_idc = chroma_format_idc;
        meta.bit_depth_luma = 8u + bit_depth_luma_minus8;
        meta.bit_depth_chroma = 8u + bit_depth_chroma_minus8;
        meta.hw_supported = (chroma_format_idc == 1u &&
                             bit_depth_luma_minus8 == 0u &&
                             bit_depth_chroma_minus8 == 0u);
        return meta;
    }
    return {};
}

struct ParsedKeyFrameMeta {
    int32_t width = 0;
    int32_t height = 0;
    bool has_dimensions = false;
    bool hw_supported = true;
};

bool ReadAv1Leb128(const uint8_t* data, size_t size, size_t& pos, uint64_t& value) noexcept {
    uint64_t result = 0;
    for (int i = 0; i < 8; ++i) {
        if (pos >= size) return false;
        const uint8_t b = data[pos++];
        result |= static_cast<uint64_t>(b & 0x7FU) << (i * 7);
        if ((b & 0x80U) == 0) {
            value = result;
            return true;
        }
    }
    return false;
}

class Av1BitReader {
public:
    Av1BitReader(const uint8_t* data, size_t size) noexcept : data_(data), size_(size) {}

    bool ReadBits(int count, uint32_t& out) noexcept {
        if (count < 0 || count > 32) return false;
        uint32_t val = 0;
        for (int i = 0; i < count; ++i) {
            const size_t byte_idx = bit_pos_ >> 3;
            if (byte_idx >= size_) return false;
            const int bit_shift = 7 - static_cast<int>(bit_pos_ & 7U);
            val = (val << 1) | ((data_[byte_idx] >> bit_shift) & 1U);
            ++bit_pos_;
        }
        out = val;
        return true;
    }

    bool SkipBits(int count) noexcept {
        if (count < 0) return false;
        if (static_cast<size_t>(count) > size_ * 8U - bit_pos_) return false;
        bit_pos_ += static_cast<size_t>(count);
        return true;
    }

    bool SkipUvlc() noexcept {
        int zeros = 0;
        while (zeros < 32) {
            uint32_t bit = 0;
            if (!ReadBits(1, bit)) return false;
            if (bit != 0) break;
            ++zeros;
        }
        if (zeros >= 32) return true;
        return SkipBits(zeros);
    }

private:
    const uint8_t* data_;
    size_t size_;
    size_t bit_pos_ = 0;
};

bool ParseAv1SequenceHeaderObu(const uint8_t* data, size_t size, ParsedKeyFrameMeta& out) noexcept {
    Av1BitReader br(data, size);
    uint32_t seq_profile = 0;
    uint32_t still_picture = 0;
    uint32_t reduced_hdr = 0;
    if (!br.ReadBits(3, seq_profile) ||
        !br.ReadBits(1, still_picture) ||
        !br.ReadBits(1, reduced_hdr)) {
        return false;
    }
    (void)still_picture;
    if (reduced_hdr != 0) {
        if (!br.SkipBits(5)) return false;
    } else {
        uint32_t timing_info = 0;
        if (!br.ReadBits(1, timing_info)) return false;
        uint32_t decoder_model = 0;
        uint32_t buf_delay_len_m1 = 0;
        if (timing_info != 0) {
            if (!br.SkipBits(64)) return false;
            uint32_t eq_interval = 0;
            if (!br.ReadBits(1, eq_interval)) return false;
            if (eq_interval != 0 && !br.SkipUvlc()) return false;
            if (!br.ReadBits(1, decoder_model)) return false;
            if (decoder_model != 0) {
                if (!br.ReadBits(5, buf_delay_len_m1)) return false;
                if (!br.SkipBits(42)) return false;
            }
        }
        uint32_t init_display_delay = 0;
        uint32_t op_points_m1 = 0;
        if (!br.ReadBits(1, init_display_delay) || !br.ReadBits(5, op_points_m1)) return false;
        for (uint32_t i = 0; i <= op_points_m1; ++i) {
            uint32_t seq_level_idx = 0;
            if (!br.SkipBits(12) || !br.ReadBits(5, seq_level_idx)) return false;
            if (seq_level_idx > 7 && !br.SkipBits(1)) return false;
            if (decoder_model != 0) {
                uint32_t present = 0;
                if (!br.ReadBits(1, present)) return false;
                if (present != 0 && !br.SkipBits(static_cast<int>(buf_delay_len_m1) * 2 + 3)) return false;
            }
            if (init_display_delay != 0) {
                uint32_t present = 0;
                if (!br.ReadBits(1, present)) return false;
                if (present != 0 && !br.SkipBits(4)) return false;
            }
        }
    }
    uint32_t w_bits_m1 = 0;
    uint32_t h_bits_m1 = 0;
    if (!br.ReadBits(4, w_bits_m1) || !br.ReadBits(4, h_bits_m1)) return false;
    uint32_t max_w_m1 = 0;
    uint32_t max_h_m1 = 0;
    if (!br.ReadBits(static_cast<int>(w_bits_m1) + 1, max_w_m1) ||
        !br.ReadBits(static_cast<int>(h_bits_m1) + 1, max_h_m1)) {
        return false;
    }
    if (reduced_hdr == 0) {
        uint32_t frame_id_present = 0;
        if (!br.ReadBits(1, frame_id_present)) return false;
        if (frame_id_present != 0 && !br.SkipBits(7)) return false;
    }
    if (!br.SkipBits(3)) return false;
    if (reduced_hdr == 0) {
        if (!br.SkipBits(4)) return false;
        uint32_t enable_order_hint = 0;
        if (!br.ReadBits(1, enable_order_hint)) return false;
        if (enable_order_hint != 0 && !br.SkipBits(2)) return false;
        uint32_t choose_sct = 0;
        if (!br.ReadBits(1, choose_sct)) return false;
        uint32_t force_sct = 2;
        if (choose_sct == 0 && !br.ReadBits(1, force_sct)) return false;
        if (force_sct > 0) {
            uint32_t choose_int_mv = 0;
            if (!br.ReadBits(1, choose_int_mv)) return false;
            if (choose_int_mv == 0 && !br.SkipBits(1)) return false;
        }
        if (enable_order_hint != 0 && !br.SkipBits(3)) return false;
    }
    if (!br.SkipBits(3)) return false;
    uint32_t high_bitdepth = 0;
    if (!br.ReadBits(1, high_bitdepth)) return false;
    int bit_depth = 8;
    if (seq_profile == 2 && high_bitdepth != 0) {
        uint32_t twelve_bit = 0;
        if (!br.ReadBits(1, twelve_bit)) return false;
        bit_depth = (twelve_bit != 0) ? 12 : 10;
    } else if (seq_profile <= 2) {
        bit_depth = (high_bitdepth != 0) ? 10 : 8;
    }
    uint32_t mono_chrome = 0;
    if (seq_profile != 1 && !br.ReadBits(1, mono_chrome)) return false;
    const int32_t w = static_cast<int32_t>(max_w_m1 + 1);
    const int32_t h = static_cast<int32_t>(max_h_m1 + 1);
    out.hw_supported = (seq_profile == 0 && bit_depth == 8 && mono_chrome == 0);
    if (w > 0 && w <= 4096 && h > 0 && h <= 4096) {
        out.width = w;
        out.height = h;
        out.has_dimensions = true;
    }
    return true;
}

ParsedKeyFrameMeta InspectKeyFrameMeta(
    const webrtc::EncodedImage& input,
    webrtc::VideoCodecType codec_type) {
    ParsedKeyFrameMeta meta{};
    const webrtc::ArrayView<const uint8_t> bytes(input.data(), input.size());
    if (codec_type == webrtc::kVideoCodecH264) {
        for (const auto& nalu : webrtc::H264::FindNaluIndices(bytes)) {
            if (nalu.payload_size < 2) continue;
            if (webrtc::H264::ParseNaluType(bytes[nalu.payload_start_offset]) != webrtc::H264::kSps) {
                continue;
            }
            const auto sps = webrtc::SpsParser::ParseSps(
                bytes.subview(nalu.payload_start_offset + 1, nalu.payload_size - 1));
            if (sps && sps->width > 0 && sps->width <= 4096 &&
                sps->height > 0 && sps->height <= 4096) {
                meta.width = static_cast<int32_t>(sps->width);
                meta.height = static_cast<int32_t>(sps->height);
                meta.has_dimensions = true;
                return meta;
            }
        }
    } else if (codec_type == webrtc::kVideoCodecH265) {
        for (const auto& nalu : webrtc::H264::FindNaluIndices(bytes)) {
            if (nalu.payload_size < 3) continue;
            const uint8_t nal_type = (bytes[nalu.payload_start_offset] >> 1) & 0x3F;
            if (nal_type != 33u) continue;
            if (auto sps = ParseH265SpsMeta(
                    bytes.subview(nalu.payload_start_offset + 2, nalu.payload_size - 2))) {
                meta.width = sps->width;
                meta.height = sps->height;
                meta.has_dimensions = true;
                meta.hw_supported = sps->hw_supported;
                if (!sps->hw_supported) {
                    COHAVORA_OHOS_LOGW(
                        "OHOS AVCodec H.265 SPS unsupported for HW decode (chroma=%{public}u, luma=%{public}ubit, chroma_bd=%{public}ubit); falling back to SW",
                        sps->chroma_format_idc, sps->bit_depth_luma, sps->bit_depth_chroma);
                }
                return meta;
            }
        }
    } else if (codec_type == webrtc::kVideoCodecVP8) {
        if (bytes.size() >= 10 &&
            (bytes[0] & 0x01U) == 0 &&
            bytes[3] == 0x9DU && bytes[4] == 0x01U && bytes[5] == 0x2AU) {
            const int32_t w = static_cast<int32_t>(
                (static_cast<uint32_t>(bytes[6]) | (static_cast<uint32_t>(bytes[7]) << 8)) & 0x3FFFU);
            const int32_t h = static_cast<int32_t>(
                (static_cast<uint32_t>(bytes[8]) | (static_cast<uint32_t>(bytes[9]) << 8)) & 0x3FFFU);
            if (w > 0 && w <= 4096 && h > 0 && h <= 4096) {
                meta.width = w;
                meta.height = h;
                meta.has_dimensions = true;
                return meta;
            }
        }
    } else if (codec_type == webrtc::kVideoCodecVP9) {
        if (const auto hdr = webrtc::ParseUncompressedVp9Header(bytes)) {
            meta.hw_supported = (hdr->profile == 0 && hdr->bit_detph == webrtc::Vp9BitDept::k8Bit);
            if (hdr->frame_width > 0 && hdr->frame_width <= 4096 &&
                hdr->frame_height > 0 && hdr->frame_height <= 4096) {
                meta.width = hdr->frame_width;
                meta.height = hdr->frame_height;
                meta.has_dimensions = true;
                return meta;
            }
        }
    } else if (codec_type == webrtc::kVideoCodecAV1) {
        size_t pos = 0;
        while (pos < bytes.size()) {
            const uint8_t hdr = bytes[pos++];
            if ((hdr & 0x80U) != 0) break;
            const uint8_t obu_type = (hdr >> 3) & 0x0FU;
            const bool ext = (hdr & 0x04U) != 0;
            const bool has_size = (hdr & 0x02U) != 0;
            if (ext) {
                if (pos >= bytes.size()) break;
                ++pos;
            }
            uint64_t obu_size = bytes.size() - pos;
            if (has_size) {
                if (!ReadAv1Leb128(bytes.data(), bytes.size(), pos, obu_size)) break;
                if (obu_size > bytes.size() - pos) break;
            }
            if (obu_type == 1U) {
                ParseAv1SequenceHeaderObu(bytes.data() + pos, static_cast<size_t>(obu_size), meta);
                if (meta.has_dimensions) return meta;
            }
            pos += static_cast<size_t>(obu_size);
        }
    }
    if (input._encodedWidth > 0 && input._encodedWidth <= 4096 &&
        input._encodedHeight > 0 && input._encodedHeight <= 4096) {
        meta.width = static_cast<int32_t>(input._encodedWidth);
        meta.height = static_cast<int32_t>(input._encodedHeight);
        meta.has_dimensions = true;
    }
    return meta;
}

class OhosAvCodecVideoDecoder final : public webrtc::VideoDecoder {
public:
    OhosAvCodecVideoDecoder(webrtc::VideoCodecType codec_type,
                            std::string codec_name,
                            bool is_hardware,
                            int32_t preferred_pixel_format = AV_PIXEL_FORMAT_NV12)
        : codec_type_(codec_type),
          codec_name_(std::move(codec_name)),
          is_hardware_(is_hardware),
          preferred_pixel_format_(preferred_pixel_format) {}

    ~OhosAvCodecVideoDecoder() override {
        Release();
    }

    bool Configure(const Settings& settings) override {
        codec_type_ = settings.codec_type();
        configured_width_ = 1280;
        configured_height_ = 720;
        const auto max_res = settings.max_render_resolution();
        if (max_res.Valid()) {
            configured_width_ = std::clamp(max_res.Width(), 16, 4096);
            configured_height_ = std::clamp(max_res.Height(), 16, 4096);
        }
        need_key_ = true;
        return true;
    }

    int32_t Decode(const webrtc::EncodedImage& input_image,
                   bool /*missing_frames*/,
                   int64_t render_time_ms) override {
        if (!input_image.data() || input_image.size() == 0) {
            return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
        }
        if ((input_image._encodedWidth > 0 && input_image._encodedWidth < 16) ||
            (input_image._encodedHeight > 0 && input_image._encodedHeight < 16)) {
            return WEBRTC_VIDEO_CODEC_OK;
        }
        const bool is_key = (input_image.FrameType() == webrtc::VideoFrameType::kVideoFrameKey);
        if (need_key_ && !is_key) {
            return WEBRTC_VIDEO_CODEC_ERROR;
        }
        if (codec_error_.load(std::memory_order_acquire)) {
            CloseSession();
            need_key_ = true;
            return is_hardware_ ? WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE : WEBRTC_VIDEO_CODEC_ERROR;
        }
        if (is_hardware_ && livekit::rtc::IsMultiSpatialLayerSvcFrame(codec_type_, input_image)) {
            COHAVORA_OHOS_LOGI(
                "Multi-spatial-layer SVC stream on OHOS hardware decoder (codec=%{public}d); "
                "falling back to software decoder",
                static_cast<int>(codec_type_));
            CloseSession();
            need_key_ = true;
            return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
        }
        if (is_key) {
            const ParsedKeyFrameMeta meta = InspectKeyFrameMeta(input_image, codec_type_);
            if (meta.has_dimensions && (meta.width < 16 || meta.height < 16)) {
                return WEBRTC_VIDEO_CODEC_OK;
            }
            if (is_hardware_ && !meta.hw_supported) {
                CloseSession();
                need_key_ = true;
                return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
            }
            const int32_t target_w = meta.has_dimensions ? meta.width : configured_width_;
            const int32_t target_h = meta.has_dimensions ? meta.height : configured_height_;
            int32_t current_w = 0;
            int32_t current_h = 0;
            {
                std::lock_guard<std::mutex> lock(format_mutex_);
                current_w = width_;
                current_h = height_;
            }
            if (!codec_ || !started_ || target_w != current_w || target_h != current_h) {
                CloseSession();
                if (!StartSession(target_w, target_h)) {
                    need_key_ = true;
                    return is_hardware_ ? WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE : WEBRTC_VIDEO_CODEC_ERROR;
                }
            }
        }
        if (!codec_ || !started_ || codec_error_.load(std::memory_order_acquire)) {
            need_key_ = true;
            return is_hardware_ ? WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE : WEBRTC_VIDEO_CODEC_ERROR;
        }

        FreeInputSlot slot{};
        {
            std::unique_lock<std::mutex> lock(input_mutex_);
            if (!input_cv_.wait_for(lock, std::chrono::milliseconds(is_key ? 200 : 40), [this] {
                    return !free_inputs_.empty() || !started_ ||
                           codec_error_.load(std::memory_order_acquire);
                })) {
                if (codec_error_.load(std::memory_order_acquire)) {
                    need_key_ = true;
                    return is_hardware_ ? WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE : WEBRTC_VIDEO_CODEC_ERROR;
                }
                if (is_key) {
                    need_key_ = true;
                    COHAVORA_OHOS_LOGW("OHOS AVCodec decoder timed out waiting for input buffer on keyframe");
                }
                return WEBRTC_VIDEO_CODEC_ERROR;
            }
            if (!started_ || free_inputs_.empty() ||
                codec_error_.load(std::memory_order_acquire)) {
                need_key_ = true;
                return is_hardware_ ? WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE : WEBRTC_VIDEO_CODEC_ERROR;
            }
            slot = free_inputs_.front();
            free_inputs_.pop_front();
        }
        bool pushed_to_codec = false;
        struct InputSlotReturnGuard {
            OhosAvCodecVideoDecoder* self;
            FreeInputSlot slot;
            bool* committed;
            ~InputSlotReturnGuard() {
                if (!*committed) {
                    std::lock_guard<std::mutex> lock(self->input_mutex_);
                    if (self->started_) {
                        self->free_inputs_.push_front(slot);
                        self->input_cv_.notify_one();
                    }
                }
            }
        } slot_guard{this, slot, &pushed_to_codec};

        if (!slot.buffer) {
            if (is_key) need_key_ = true;
            return WEBRTC_VIDEO_CODEC_ERROR;
        }
        uint8_t* dst = OH_AVBuffer_GetAddr(slot.buffer);
        const int32_t cap = OH_AVBuffer_GetCapacity(slot.buffer);
        if (!dst || cap <= 0 || input_image.size() > static_cast<size_t>(cap)) {
            if (is_key) {
                need_key_ = true;
                COHAVORA_OHOS_LOGW("OHOS AVCodec decoder input buffer too small: size=%{public}zu, cap=%{public}d",
                                   input_image.size(), cap);
            }
            return WEBRTC_VIDEO_CODEC_ERROR;
        }
        std::memcpy(dst, input_image.data(), input_image.size());

        const int64_t now_us = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        const int64_t pts_us = pts_seq_ = std::max<int64_t>(pts_seq_ + 1, now_us);

        {
            std::lock_guard<std::mutex> lock(stamp_mutex_);
            pending_stamps_.emplace(pts_us, Stamp{
                input_image.RtpTimestamp(),
                input_image.NtpTimeMs(),
                render_time_ms,
                input_image.ColorSpace() ? std::optional(*input_image.ColorSpace()) : std::nullopt
            });
            if (pending_stamps_.size() > kMaxPendingTimestamps) {
                pending_stamps_.erase(pending_stamps_.begin());
            }
        }

        OH_AVCodecBufferAttr attr{};
        attr.pts = pts_us;
        attr.offset = 0;
        attr.size = static_cast<int32_t>(input_image.size());
        attr.flags = is_key ? AVCODEC_BUFFER_FLAGS_SYNC_FRAME : AVCODEC_BUFFER_FLAGS_NONE;
        const OH_AVErrCode set_rc = OH_AVBuffer_SetBufferAttr(slot.buffer, &attr);
        const OH_AVErrCode push_rc = (set_rc == AV_ERR_OK)
            ? OH_VideoDecoder_PushInputBuffer(codec_, slot.index)
            : set_rc;
        if (push_rc != AV_ERR_OK) {
            {
                std::lock_guard<std::mutex> lock(stamp_mutex_);
                pending_stamps_.erase(pts_us);
            }
            if (is_key) {
                need_key_ = true;
                COHAVORA_OHOS_LOGW("OHOS AVCodec decoder PushInputBuffer failed on keyframe: %{public}d",
                                   static_cast<int32_t>(push_rc));
            }
            return WEBRTC_VIDEO_CODEC_ERROR;
        }
        pushed_to_codec = true;
        if (is_key) {
            need_key_ = false;
        }
        return WEBRTC_VIDEO_CODEC_OK;
    }

    int32_t RegisterDecodeCompleteCallback(webrtc::DecodedImageCallback* callback) override {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        callback_ = callback;
        return WEBRTC_VIDEO_CODEC_OK;
    }

    int32_t Release() override {
        CloseSession();
        need_key_ = true;
        return WEBRTC_VIDEO_CODEC_OK;
    }

    DecoderInfo GetDecoderInfo() const override {
        DecoderInfo info;
        info.implementation_name =
            (is_hardware_ ? "ohos_avcodec_hw (" : "ohos_avcodec_sw (") + codec_name_ + ")";
        info.is_hardware_accelerated = is_hardware_;
        return info;
    }

private:
    struct Stamp {
        uint32_t rtp = 0;
        int64_t ntp_ms = 0;
        int64_t render_ms = 0;
        std::optional<webrtc::ColorSpace> color_space;
    };

    struct FreeInputSlot {
        uint32_t index = 0;
        OH_AVBuffer* buffer = nullptr;
    };

    bool StartSession(int32_t w, int32_t h) {
        const char* mime = CodecMimeForDecoder(codec_type_);
        if (!mime) {
            return false;
        }
        OH_AVCodec* codec = !codec_name_.empty()
            ? OH_VideoDecoder_CreateByName(codec_name_.c_str())
            : OH_VideoDecoder_CreateByMime(mime);
        if (!codec) {
            COHAVORA_OHOS_LOGE("OHOS AVCodec decoder Create failed: name=%{public}s, mime=%{public}s",
                               codec_name_.c_str(), mime);
            return false;
        }

        codec_ = codec;
        {
            std::lock_guard<std::mutex> lock(format_mutex_);
            width_ = w;
            height_ = h;
            stride_ = w;
            slice_height_ = h;
            output_format_ = preferred_pixel_format_;
        }
        codec_error_.store(false, std::memory_order_release);
        logged_copy_error_.store(false, std::memory_order_release);

        OH_AVCodecCallback cb{};
        cb.onError = &OnCodecError;
        cb.onStreamChanged = &OnStreamChanged;
        cb.onNeedInputBuffer = &OnNeedInputBuffer;
        cb.onNewOutputBuffer = &OnNewOutputBuffer;
        const OH_AVErrCode reg_res = OH_VideoDecoder_RegisterCallback(codec_, cb, this);
        if (reg_res != AV_ERR_OK) {
            COHAVORA_OHOS_LOGE("OHOS AVCodec decoder RegisterCallback failed: %{public}d",
                               static_cast<int32_t>(reg_res));
            CloseSession();
            return false;
        }

        auto build_decode_format = [&](bool include_optional_hints) -> OH_AVFormat* {
            OH_AVFormat* fmt = OH_AVFormat_Create();
            if (!fmt) return nullptr;
            OH_AVFormat_SetIntValue(fmt, OH_MD_KEY_WIDTH, w);
            OH_AVFormat_SetIntValue(fmt, OH_MD_KEY_HEIGHT, h);
            OH_AVFormat_SetIntValue(fmt, OH_MD_KEY_PIXEL_FORMAT, preferred_pixel_format_);
            if (include_optional_hints) {
                OH_AVCapability* cap = codec_name_.empty()
                    ? OH_AVCodec_GetCapability(mime, false)
                    : OH_AVCodec_GetCapabilityByCategory(
                          mime, false, is_hardware_ ? HARDWARE : SOFTWARE);
                if (!cap) cap = OH_AVCodec_GetCapability(mime, false);
                if (cap && OH_AVCapability_IsFeatureSupported(cap, VIDEO_LOW_LATENCY)) {
                    OH_AVFormat_SetIntValue(fmt, OH_MD_KEY_VIDEO_ENABLE_LOW_LATENCY, 1);
                }
                if (APIAVAILABLE(26, 0, 0)) {
                    if (cap && OH_AVCapability_IsFeatureSupported(
                                   cap, VIDEO_DECODER_OUTPUT_IN_DECODING_ORDER)) {
                        OH_AVFormat_SetIntValue(fmt, OH_MD_KEY_VIDEO_DECODER_OUTPUT_IN_DECODING_ORDER, 1);
                    }
                    OH_AVFormat_SetIntValue(
                        fmt, OH_MD_KEY_VIDEO_DECODER_FRAME_RETENTION_MODE, OH_FRAME_RETENTION_MODE_FULL);
                }
            }
            return fmt;
        };

        OH_AVFormat* fmt = build_decode_format(/*include_optional_hints=*/true);
        if (!fmt) {
            CloseSession();
            return false;
        }
        OH_AVErrCode cfg_res = OH_VideoDecoder_Configure(codec_, fmt);
        OH_AVFormat_Destroy(fmt);
        if (cfg_res != AV_ERR_OK) {
            COHAVORA_OHOS_LOGW(
                "OHOS AVCodec decoder Configure(%{public}dx%{public}d, with_hints) failed: %{public}d, retrying baseline",
                w, h, static_cast<int32_t>(cfg_res));
            OH_AVFormat* base_fmt = build_decode_format(/*include_optional_hints=*/false);
            if (!base_fmt) {
                CloseSession();
                return false;
            }
            cfg_res = OH_VideoDecoder_Configure(codec_, base_fmt);
            OH_AVFormat_Destroy(base_fmt);
        }
        if (cfg_res != AV_ERR_OK) {
            COHAVORA_OHOS_LOGE("OHOS AVCodec decoder Configure(%{public}dx%{public}d, pf=%{public}d) failed: %{public}d",
                               w, h, preferred_pixel_format_, static_cast<int32_t>(cfg_res));
            CloseSession();
            return false;
        }

        surface_output_ = false;
        accepting_decoded_frames_.store(true, std::memory_order_release);
        if (is_hardware_) {
            reader_ = OhosNativeImageReader::Create(w, h, LK_NATIVE_PATH_REMOTE_DECODE, false);
            if (reader_ && reader_->window() &&
                OH_VideoDecoder_SetSurface(codec_, reader_->window()) == AV_ERR_OK) {
                surface_output_ = true;
                reader_->StartFrameDelivery([this](std::shared_ptr<OhosNativeImageReader::Frame> frame) {
                    OnSurfaceDecodedFrame(std::move(frame));
                });
            } else {
                reader_.reset();
            }
        }

        const OH_AVErrCode prep_res = OH_VideoDecoder_Prepare(codec_);
        if (prep_res != AV_ERR_OK) {
            COHAVORA_OHOS_LOGE("OHOS AVCodec decoder Prepare failed: %{public}d",
                               static_cast<int32_t>(prep_res));
            CloseSession();
            return false;
        }
        const OH_AVErrCode start_res = OH_VideoDecoder_Start(codec_);
        if (start_res != AV_ERR_OK) {
            COHAVORA_OHOS_LOGE("OHOS AVCodec decoder Start failed: %{public}d",
                               static_cast<int32_t>(start_res));
            CloseSession();
            return false;
        }

        started_ = true;
        int32_t log_w = w;
        int32_t log_h = h;
        int32_t log_pf = preferred_pixel_format_;
        {
            std::lock_guard<std::mutex> lock(format_mutex_);
            log_w = width_;
            log_h = height_;
            log_pf = output_format_;
        }
        COHAVORA_OHOS_LOGI(
            "OHOS AVCodec decoder session started: name=%{public}s, %{public}dx%{public}d, hw=%{public}d, surface=%{public}d, pf=%{public}d",
            codec_name_.c_str(), log_w, log_h, is_hardware_ ? 1 : 0, surface_output_ ? 1 : 0, log_pf);
        return true;
    }

    void CloseSession() {
        accepting_decoded_frames_.store(false, std::memory_order_release);
        {
            std::lock_guard<std::mutex> lock(input_mutex_);
            free_inputs_.clear();
        }
        input_cv_.notify_all();

        if (codec_ && started_) {
            OH_VideoDecoder_Stop(codec_);
            started_ = false;
        }
        if (reader_) {
            reader_->Retire();
        }
        if (codec_) {
            OH_VideoDecoder_Destroy(codec_);
            codec_ = nullptr;
        }
        reader_.reset();
        {
            std::lock_guard<std::mutex> lock(stamp_mutex_);
            pending_stamps_.clear();
            rendered_stamps_.clear();
        }
        surface_output_ = false;
        {
            std::lock_guard<std::mutex> lock(stamp_mutex_);
            pending_stamps_.clear();
        }
    }

    static void OnCodecError(OH_AVCodec*, int32_t errorCode, void* userData) {
        auto* self = static_cast<OhosAvCodecVideoDecoder*>(userData);
        if (!self) return;
        COHAVORA_OHOS_LOGE("OHOS AVCodec decoder error: %{public}d", errorCode);
        self->codec_error_.store(true, std::memory_order_release);
        self->input_cv_.notify_all();
    }

    static void OnStreamChanged(OH_AVCodec*, OH_AVFormat* format, void* userData) {
        auto* self = static_cast<OhosAvCodecVideoDecoder*>(userData);
        if (!self || !format) return;
        int32_t w = 0;
        int32_t h = 0;
        int32_t pic_w = 0;
        int32_t pic_h = 0;
        int32_t s = 0;
        int32_t sh = 0;
        int32_t pf = 0;
        int32_t crop_left = 0;
        int32_t crop_top = 0;
        int32_t crop_right = -1;
        int32_t crop_bottom = -1;
        const bool has_crop =
            OH_AVFormat_GetIntValue(format, OH_MD_KEY_VIDEO_CROP_LEFT, &crop_left) &&
            OH_AVFormat_GetIntValue(format, OH_MD_KEY_VIDEO_CROP_TOP, &crop_top) &&
            OH_AVFormat_GetIntValue(format, OH_MD_KEY_VIDEO_CROP_RIGHT, &crop_right) &&
            OH_AVFormat_GetIntValue(format, OH_MD_KEY_VIDEO_CROP_BOTTOM, &crop_bottom) &&
            crop_left >= 0 && crop_top >= 0 &&
            crop_right >= crop_left && crop_bottom >= crop_top;
        const int32_t crop_w = has_crop ? (crop_right - crop_left + 1) : 0;
        const int32_t crop_h = has_crop ? (crop_bottom - crop_top + 1) : 0;
        const bool has_stride = OH_AVFormat_GetIntValue(format, OH_MD_KEY_VIDEO_STRIDE, &s) && s > 0;
        const bool has_slice_h =
            OH_AVFormat_GetIntValue(format, OH_MD_KEY_VIDEO_SLICE_HEIGHT, &sh) && sh > 0;
        const bool has_pf = OH_AVFormat_GetIntValue(format, OH_MD_KEY_PIXEL_FORMAT, &pf);
        const bool has_pic_w =
            OH_AVFormat_GetIntValue(format, OH_MD_KEY_VIDEO_PIC_WIDTH, &pic_w) && pic_w > 0;
        const bool has_w = OH_AVFormat_GetIntValue(format, OH_MD_KEY_WIDTH, &w) && w > 0;
        const bool has_pic_h =
            OH_AVFormat_GetIntValue(format, OH_MD_KEY_VIDEO_PIC_HEIGHT, &pic_h) && pic_h > 0;
        const bool has_h = OH_AVFormat_GetIntValue(format, OH_MD_KEY_HEIGHT, &h) && h > 0;

        int32_t log_w = 0;
        int32_t log_h = 0;
        int32_t log_stride = 0;
        int32_t log_slice_h = 0;
        int32_t log_pf = 0;
        {
            std::lock_guard<std::mutex> lock(self->format_mutex_);
            int32_t next_w = self->width_;
            int32_t next_h = self->height_;
            if (crop_w > 0 && crop_h > 0) {
                next_w = crop_w;
                next_h = crop_h;
            } else {
                if (has_pic_w) {
                    next_w = pic_w;
                } else if (has_w) {
                    next_w = w;
                }
                if (has_pic_h) {
                    next_h = pic_h;
                } else if (has_h) {
                    next_h = h;
                }
            }
            self->width_ = next_w;
            self->height_ = next_h;
            self->stride_ = has_stride ? s : next_w;
            self->slice_height_ = has_slice_h ? sh : next_h;
            if (has_pf) {
                self->output_format_ = pf;
            }
            log_w = self->width_;
            log_h = self->height_;
            log_stride = self->stride_;
            log_slice_h = self->slice_height_;
            log_pf = self->output_format_;
        }
        COHAVORA_OHOS_LOGI(
            "OHOS AVCodec decoder OnStreamChanged: %{public}dx%{public}d, stride=%{public}d, sliceH=%{public}d, pf=%{public}d",
            log_w, log_h, log_stride, log_slice_h, log_pf);
    }

    static void OnNeedInputBuffer(OH_AVCodec*, uint32_t index, OH_AVBuffer* buffer, void* userData) {
        auto* self = static_cast<OhosAvCodecVideoDecoder*>(userData);
        if (!self) return;
        {
            std::lock_guard<std::mutex> lock(self->input_mutex_);
            self->free_inputs_.push_back(FreeInputSlot{index, buffer});
        }
        self->input_cv_.notify_one();
    }

    static void OnNewOutputBuffer(OH_AVCodec* codec, uint32_t index, OH_AVBuffer* buffer, void* userData) {
        auto* self = static_cast<OhosAvCodecVideoDecoder*>(userData);
        if (!self) return;
        self->HandleOutput(codec, index, buffer);
    }

    void HandleOutput(OH_AVCodec* codec, uint32_t index, OH_AVBuffer* buffer) {
        if (!buffer) {
            OH_VideoDecoder_FreeOutputBuffer(codec, index);
            return;
        }
        OH_AVCodecBufferAttr attr{};
        if (OH_AVBuffer_GetBufferAttr(buffer, &attr) != AV_ERR_OK) {
            OH_VideoDecoder_FreeOutputBuffer(codec, index);
            return;
        }
        if ((attr.flags & AVCODEC_BUFFER_FLAGS_EOS) != 0 ||
            (attr.flags & AVCODEC_BUFFER_FLAGS_DISCARD) != 0) {
            OH_VideoDecoder_FreeOutputBuffer(codec, index);
            return;
        }

        std::optional<Stamp> stamp;
        {
            std::lock_guard<std::mutex> lock(stamp_mutex_);
            if (auto it = pending_stamps_.find(attr.pts); it != pending_stamps_.end()) {
                stamp = it->second;
                pending_stamps_.erase(pending_stamps_.begin(), std::next(it));
            }
        }

        if (surface_output_ && reader_) {
            {
                std::lock_guard<std::mutex> lock(stamp_mutex_);
                rendered_stamps_.push_back(RenderedStamp{attr.pts, stamp});
                if (rendered_stamps_.size() > kMaxPendingTimestamps) {
                    rendered_stamps_.pop_front();
                }
            }
            if (OH_VideoDecoder_RenderOutputBuffer(codec, index) != AV_ERR_OK) {
                std::lock_guard<std::mutex> lock(stamp_mutex_);
                for (auto it = rendered_stamps_.rbegin(); it != rendered_stamps_.rend(); ++it) {
                    if (it->pts_us == attr.pts) {
                        rendered_stamps_.erase(std::next(it).base());
                        break;
                    }
                }
            }
            return;
        }

        webrtc::scoped_refptr<webrtc::VideoFrameBuffer> out_buffer =
            CopyCpuOutputToI420(buffer, attr);
        OH_VideoDecoder_FreeOutputBuffer(codec, index);

        if (!out_buffer) {
            return;
        }

        DeliverDecodedBuffer(std::move(out_buffer), attr.pts, stamp);
    }

    void OnSurfaceDecodedFrame(std::shared_ptr<OhosNativeImageReader::Frame> frame) {
        if (!frame || !accepting_decoded_frames_.load(std::memory_order_acquire)) {
            return;
        }
        int64_t out_pts_us = frame->descriptor().timestamp_us;
        std::optional<Stamp> matched_stamp;
        {
            std::lock_guard<std::mutex> lock(stamp_mutex_);
            auto found = rendered_stamps_.end();
            for (auto it = rendered_stamps_.begin(); it != rendered_stamps_.end(); ++it) {
                if (it->pts_us == out_pts_us) {
                    found = it;
                    break;
                }
            }
            if (found == rendered_stamps_.end()) {
                for (auto it = rendered_stamps_.begin(); it != rendered_stamps_.end(); ++it) {
                    if (std::abs(it->pts_us - out_pts_us) <= 2000) {
                        found = it;
                        break;
                    }
                }
            }
            if (found != rendered_stamps_.end()) {
                out_pts_us = found->pts_us;
                matched_stamp = found->stamp;
                rendered_stamps_.erase(rendered_stamps_.begin(), std::next(found));
            } else if (!rendered_stamps_.empty()) {
                out_pts_us = rendered_stamps_.front().pts_us;
                matched_stamp = rendered_stamps_.front().stamp;
                rendered_stamps_.pop_front();
            }
        }
        auto out_buffer = OhosNativeVideoBuffer::WrapReaderFrame(std::move(frame));
        if (!out_buffer) {
            return;
        }
        DeliverDecodedBuffer(std::move(out_buffer), out_pts_us, matched_stamp);
    }

    void DeliverDecodedBuffer(
        webrtc::scoped_refptr<webrtc::VideoFrameBuffer> out_buffer,
        int64_t pts_us,
        const std::optional<Stamp>& stamp) {
        auto builder = webrtc::VideoFrame::Builder()
            .set_video_frame_buffer(std::move(out_buffer))
            .set_timestamp_us(pts_us);
        if (stamp) {
            builder.set_rtp_timestamp(stamp->rtp)
                   .set_ntp_time_ms(stamp->ntp_ms)
                   .set_timestamp_ms(stamp->render_ms)
                   .set_color_space(stamp->color_space);
        }
        webrtc::VideoFrame decoded = builder.build();

        webrtc::DecodedImageCallback* cb = nullptr;
        {
            std::lock_guard<std::mutex> lock(callback_mutex_);
            cb = callback_;
        }
        if (cb) {
            cb->Decoded(decoded, std::nullopt, std::nullopt);
        }
    }

    webrtc::scoped_refptr<webrtc::I420BufferInterface> CopyCpuOutputToI420(
        OH_AVBuffer* buffer,
        const OH_AVCodecBufferAttr& attr) const {
        int32_t frame_w = 0;
        int32_t frame_h = 0;
        int32_t raw_stride = 0;
        int32_t raw_slice_h = 0;
        int32_t out_fmt = AV_PIXEL_FORMAT_NV12;
        {
            std::lock_guard<std::mutex> lock(format_mutex_);
            frame_w = width_;
            frame_h = height_;
            raw_stride = stride_;
            raw_slice_h = slice_height_;
            out_fmt = output_format_;
        }
        if (!buffer || attr.size <= 0 || attr.offset < 0 ||
            frame_w <= 0 || frame_h <= 0 || frame_w > 16384 || frame_h > 16384) {
            if (!logged_copy_error_.exchange(true, std::memory_order_relaxed)) {
                COHAVORA_OHOS_LOGW(
                    "OHOS AVCodec CopyCpuOutputToI420 invalid dims/attr: offset=%{public}d, size=%{public}d, %{public}dx%{public}d",
                    attr.offset, attr.size, frame_w, frame_h);
            }
            return nullptr;
        }
        const uint8_t* base = OH_AVBuffer_GetAddr(buffer);
        const int32_t capacity = OH_AVBuffer_GetCapacity(buffer);
        if (!base || capacity <= 0) {
            return nullptr;
        }
        const size_t offset = static_cast<size_t>(attr.offset);
        const size_t avail_size = static_cast<size_t>(attr.size);
        const size_t total_cap = static_cast<size_t>(capacity);
        if (offset > total_cap || avail_size > total_cap - offset) {
            if (!logged_copy_error_.exchange(true, std::memory_order_relaxed)) {
                COHAVORA_OHOS_LOGW(
                    "OHOS AVCodec CopyCpuOutputToI420 buffer out of bounds: offset=%{public}d, size=%{public}d, cap=%{public}d",
                    attr.offset, attr.size, capacity);
            }
            return nullptr;
        }
        const uint8_t* src = base + offset;
        const int stride = std::max(raw_stride, frame_w);
        const int slice_h = std::max(raw_slice_h, frame_h);
        if (stride <= 0 || slice_h <= 0 || stride > 65536 || slice_h > 65536) {
            return nullptr;
        }
        const size_t y_bytes = static_cast<size_t>(stride) * static_cast<size_t>(slice_h);
        if (out_fmt == AV_PIXEL_FORMAT_YUVI420) {
            const size_t c_stride = static_cast<size_t>((stride + 1) / 2);
            const size_t c_bytes = c_stride * static_cast<size_t>((slice_h + 1) / 2);
            if (avail_size < y_bytes + 2 * c_bytes) {
                if (!logged_copy_error_.exchange(true, std::memory_order_relaxed)) {
                    COHAVORA_OHOS_LOGW(
                        "OHOS AVCodec I420 output size mismatch: size=%{public}d < %{public}zu (%{public}dx%{public}d, stride=%{public}d, sliceH=%{public}d)",
                        attr.size, y_bytes + 2 * c_bytes, frame_w, frame_h, stride, slice_h);
                }
                return nullptr;
            }
            auto out = webrtc::I420Buffer::Create(frame_w, frame_h);
            if (libyuv::I420Copy(
                    src, stride,
                    src + y_bytes, static_cast<int>(c_stride),
                    src + y_bytes + c_bytes, static_cast<int>(c_stride),
                    out->MutableDataY(), out->StrideY(),
                    out->MutableDataU(), out->StrideU(),
                    out->MutableDataV(), out->StrideV(),
                    frame_w, frame_h) == 0) {
                return out;
            }
            return nullptr;
        }
        const size_t uv_bytes = static_cast<size_t>(stride) * static_cast<size_t>((frame_h + 1) / 2);
        if (avail_size < y_bytes + uv_bytes) {
            if (!logged_copy_error_.exchange(true, std::memory_order_relaxed)) {
                COHAVORA_OHOS_LOGW(
                    "OHOS AVCodec NV12/21 output size mismatch: size=%{public}d < %{public}zu (%{public}dx%{public}d, stride=%{public}d, sliceH=%{public}d, pf=%{public}d)",
                    attr.size, y_bytes + uv_bytes, frame_w, frame_h, stride, slice_h, out_fmt);
            }
            return nullptr;
        }
        auto out = webrtc::I420Buffer::Create(frame_w, frame_h);
        const int rc = out_fmt == AV_PIXEL_FORMAT_NV21
            ? libyuv::NV21ToI420(
                src, stride,
                src + y_bytes, stride,
                out->MutableDataY(), out->StrideY(),
                out->MutableDataU(), out->StrideU(),
                out->MutableDataV(), out->StrideV(),
                frame_w, frame_h)
            : libyuv::NV12ToI420(
                src, stride,
                src + y_bytes, stride,
                out->MutableDataY(), out->StrideY(),
                out->MutableDataU(), out->StrideU(),
                out->MutableDataV(), out->StrideV(),
                frame_w, frame_h);
        return rc == 0 ? out : nullptr;
    }

    webrtc::VideoCodecType codec_type_;
    std::string codec_name_;
    bool is_hardware_ = true;
    int32_t preferred_pixel_format_ = AV_PIXEL_FORMAT_NV12;
    OH_AVCodec* codec_ = nullptr;
    std::unique_ptr<OhosNativeImageReader> reader_;

    int32_t configured_width_ = 1280;
    int32_t configured_height_ = 720;
    mutable std::mutex format_mutex_;
    int32_t width_ = 0;
    int32_t height_ = 0;
    int32_t stride_ = 0;
    int32_t slice_height_ = 0;
    int32_t output_format_ = AV_PIXEL_FORMAT_NV12;
    bool started_ = false;
    bool surface_output_ = false;
    bool need_key_ = true;
    mutable std::atomic<bool> logged_copy_error_{false};
    int64_t pts_seq_ = 0;
    std::atomic<bool> codec_error_{false};

    std::mutex callback_mutex_;
    webrtc::DecodedImageCallback* callback_ = nullptr;

    std::mutex input_mutex_;
    std::condition_variable input_cv_;
    std::deque<FreeInputSlot> free_inputs_;

    struct RenderedStamp {
        int64_t pts_us = 0;
        std::optional<Stamp> stamp;
    };

    std::atomic<bool> accepting_decoded_frames_{false};
    std::mutex stamp_mutex_;
    std::map<int64_t, Stamp> pending_stamps_;
    std::deque<RenderedStamp> rendered_stamps_;
};

} // namespace

OhosDecoderCatalog ProbeOhosDecoderCatalog() {
    const auto& p = CachedDecoderProbe();
    OhosDecoderCatalog out{};
    out.h264_hw = p.h264_hw;
    out.h264_sw_system = p.h264_sw;
    out.h264_sw_builtin = p.h264_builtin_sw;
    out.h265_hw = p.h265_hw;
    out.h265_sw_system = p.h265_sw;
    out.vp8_hw = p.vp8_hw;
    out.vp9_hw = p.vp9_hw;
    out.av1_hw = p.av1_hw;
    out.h264_hw_name = p.h264_hw_name;
    out.h264_sw_system_name = p.h264_sw_name;
    out.h265_hw_name = p.h265_hw_name;
    out.h265_sw_system_name = p.h265_sw_name;
    out.vp8_hw_name = p.vp8_hw_name;
    out.vp9_hw_name = p.vp9_hw_name;
    out.av1_hw_name = p.av1_hw_name;
    return out;
}

std::vector<webrtc::SdpVideoFormat> OhosHardwareDecoderFormats() {
    std::vector<webrtc::SdpVideoFormat> formats;
    const auto& p = CachedDecoderProbe();
    if (p.h264_hw || p.h264_builtin_sw || p.h264_sw) {
        static constexpr const char* kProfiles[] = {
            "42e01f", "42001f", "4d001f", "640c1f", "64001f"
        };
        for (const char* profile : kProfiles) {
            formats.emplace_back("H264", webrtc::CodecParameterMap{
                {"profile-level-id", profile},
                {"packetization-mode", "1"},
                {"level-asymmetry-allowed", "1"},
            });
        }
    }
    if (p.h265_hw || p.h265_sw) {
        formats.push_back(webrtc::SdpVideoFormat::H265());
    }
    if (p.vp8_hw) {
        formats.emplace_back("VP8");
    }
    if (p.vp9_hw) {
        formats.emplace_back("VP9", webrtc::CodecParameterMap{{"profile-id", "0"}});
    }
    if (p.av1_hw) {
        formats.push_back(webrtc::SdpVideoFormat::AV1Profile0());
    }
    return formats;
}

std::unique_ptr<webrtc::VideoDecoder> CreateOhosHardwareVideoDecoder(
    const webrtc::Environment& env,
    const webrtc::SdpVideoFormat& format) {
    const auto& p = CachedDecoderProbe();
    if (format.name == "H264" || format.name == "h264") {
        std::unique_ptr<webrtc::VideoDecoder> hw = p.h264_hw
            ? std::make_unique<OhosAvCodecVideoDecoder>(
                  webrtc::kVideoCodecH264, p.h264_hw_name, true, p.h264_hw_pix_fmt)
            : nullptr;
        std::unique_ptr<webrtc::VideoDecoder> sw;
        if (p.h264_builtin_sw) {
            sw = webrtc::H264Decoder::Create();
        } else if (p.h264_sw) {
            sw = std::make_unique<OhosAvCodecVideoDecoder>(
                webrtc::kVideoCodecH264, p.h264_sw_name, false, p.h264_sw_pix_fmt);
        }
        if (hw && sw) {
            return webrtc::CreateVideoDecoderSoftwareFallbackWrapper(
                env, std::move(sw), std::move(hw));
        }
        if (hw) return hw;
        return sw;
    }
    if (format.name == "H265" || format.name == "h265") {
        std::unique_ptr<webrtc::VideoDecoder> hw = p.h265_hw
            ? std::make_unique<OhosAvCodecVideoDecoder>(
                  webrtc::kVideoCodecH265, p.h265_hw_name, true, p.h265_hw_pix_fmt)
            : nullptr;
        std::unique_ptr<webrtc::VideoDecoder> sw = p.h265_sw
            ? std::make_unique<OhosAvCodecVideoDecoder>(
                  webrtc::kVideoCodecH265, p.h265_sw_name, false, p.h265_sw_pix_fmt)
            : nullptr;
        if (hw && sw) {
            return webrtc::CreateVideoDecoderSoftwareFallbackWrapper(
                env, std::move(sw), std::move(hw));
        }
        if (hw) return hw;
        return sw;
    }
    if ((format.name == "VP8" || format.name == "vp8") && p.vp8_hw) {
        auto hw = std::make_unique<OhosAvCodecVideoDecoder>(
            webrtc::kVideoCodecVP8, p.vp8_hw_name, true, p.vp8_hw_pix_fmt);
        auto sw = livekit::render::CreateRetainedVp8Decoder(env);
        if (sw) {
            return webrtc::CreateVideoDecoderSoftwareFallbackWrapper(
                env, std::move(sw), std::move(hw));
        }
        return hw;
    }
    if ((format.name == "VP9" || format.name == "vp9") && p.vp9_hw) {
        const std::string profile_id = GetParam(format.parameters, "profile-id");
        if (profile_id.empty() || profile_id == "0") {
            auto hw = std::make_unique<OhosAvCodecVideoDecoder>(
                webrtc::kVideoCodecVP9, p.vp9_hw_name, true, p.vp9_hw_pix_fmt);
            auto sw = webrtc::VP9Decoder::Create();
            if (sw) {
                return webrtc::CreateVideoDecoderSoftwareFallbackWrapper(
                    env, std::move(sw), std::move(hw));
            }
            return hw;
        }
    }
    if ((format.name == "AV1" || format.name == "av1" ||
         format.name == "AV1X" || format.name == "av1x") && p.av1_hw) {
        const std::string profile = GetParam(format.parameters, "profile");
        if (profile.empty() || profile == "0") {
            auto hw = std::make_unique<OhosAvCodecVideoDecoder>(
                webrtc::kVideoCodecAV1, p.av1_hw_name, true, p.av1_hw_pix_fmt);
            auto sw = webrtc::CreateDav1dDecoder(env);
            if (sw) {
                return webrtc::CreateVideoDecoderSoftwareFallbackWrapper(
                    env, std::move(sw), std::move(hw));
            }
            return hw;
        }
    }
    return nullptr;
}

} // namespace livekit::ohos
