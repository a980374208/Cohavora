// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "h264_mediacodec_encoder.h"

#include "api/video/encoded_image.h"
#include "api/video/i420_buffer.h"
#include "api/video/nv12_buffer.h"
#include "api/video_codecs/h264_profile_level_id.h"
#include "api/video_codecs/video_encoder.h"
#include "api/video_codecs/video_encoder_software_fallback_wrapper.h"
#include "common_video/h264/h264_bitstream_parser.h"
#include "common_video/h264/h264_common.h"
#include "libyuv/convert.h"
#include "libyuv/convert_from.h"
#include "libyuv/planar_functions.h"
#include "modules/video_coding/codecs/h264/include/h264.h"
#include "modules/video_coding/codecs/interface/common_constants.h"
#include "modules/video_coding/include/video_codec_interface.h"
#include "modules/video_coding/include/video_error_codes.h"

#include <android/log.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "media_resource_probe.h"

namespace livekit::android {
namespace {

constexpr const char* kMimeAvc = "video/avc";
constexpr int32_t kColorFormatYUV420Planar = 19;
constexpr int32_t kColorFormatYUV420SemiPlanar = 21;
constexpr int32_t kBitrateModeCbr = 2;
constexpr uint32_t kBufferFlagKeyFrame = 1;
constexpr size_t kMaxPendingMeta = 32;
constexpr unsigned kMaxConsecutiveInputDrops = 10;

bool IsSoftwareMediaCodecName(std::string_view name) {
    return name.rfind("OMX.google.", 0) == 0 || name.rfind("c2.android.", 0) == 0;
}

class AndroidH264MediaCodecEncoder final : public webrtc::VideoEncoder {
public:
    ~AndroidH264MediaCodecEncoder() override { Release(); }

    int InitEncode(const webrtc::VideoCodec* codec_settings,
                   const Settings& settings) override {
        (void)settings;
        if (!codec_settings || codec_settings->codecType != webrtc::kVideoCodecH264) {
            return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
        }
        if (codec_settings->width < 16 || codec_settings->height < 16 ||
            codec_settings->width > 4096 || codec_settings->height > 4096 ||
            (codec_settings->width % 2) != 0 || (codec_settings->height % 2) != 0) {
            return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
        }

        Release();

        width_ = codec_settings->width;
        height_ = codec_settings->height;
        const uint32_t start_kbps = codec_settings->startBitrate > 0
            ? codec_settings->startBitrate
            : std::max<uint32_t>(500, codec_settings->maxBitrate);
        const uint32_t effective_start_kbps =
            codec_settings->mode == webrtc::VideoCodecMode::kScreensharing && codec_settings->maxBitrate > 0
                ? std::max(start_kbps, std::min<uint32_t>(codec_settings->maxBitrate, 2500U))
                : start_kbps;
        current_bitrate_bps_ = std::max<uint32_t>(100'000U, effective_start_kbps * 1000U);
        current_fps_ = std::clamp<uint32_t>(
            codec_settings->maxFramerate > 0 ? codec_settings->maxFramerate : 30U, 1U, 60U);
        codec_mode_ = codec_settings->mode;

        if (!OpenAndConfigureHardwareCodec()) {
            __android_log_print(
                ANDROID_LOG_WARN,
                "AndroidH264Encoder",
                "OpenAndConfigureHardwareCodec failed (%dx%d @ %u bps, %u fps); fallback to software",
                width_,
                height_,
                current_bitrate_bps_,
                current_fps_);
            Release();
            return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
        }

        __android_log_print(
            ANDROID_LOG_INFO,
            "AndroidH264Encoder",
            "InitEncode ok codec=%s %dx%d color=%d stride=%d slice=%d bps=%u fps=%u",
            codec_name_.empty() ? "unknown" : codec_name_.c_str(),
            width_,
            height_,
            input_color_format_,
            stride_,
            slice_height_,
            current_bitrate_bps_,
            current_fps_);

        initialized_ = true;
        first_frame_ = true;
        output_frames_ = 0;
        consecutive_input_drops_ = 0;
        return WEBRTC_VIDEO_CODEC_OK;
    }

    int32_t RegisterEncodeCompleteCallback(webrtc::EncodedImageCallback* callback) override {
        callback_ = callback;
        return WEBRTC_VIDEO_CODEC_OK;
    }

    int32_t Release() override {
        if (codec_) {
            if (started_) {
                AMediaCodec_stop(codec_);
            }
            AMediaCodec_delete(codec_);
            media_codecs.release();
            codec_ = nullptr;
        }
        started_ = false;
        initialized_ = false;
        first_frame_ = true;
        consecutive_input_drops_ = 0;
        pts_seq_ = 0;
        first_input_ts_us_.reset();
        last_pts_us_ = -1;
        sps_pps_config_.clear();
        pending_meta_.clear();
        return WEBRTC_VIDEO_CODEC_OK;
    }

    int32_t Encode(const webrtc::VideoFrame& frame,
                   const std::vector<webrtc::VideoFrameType>* frame_types) override {
        if (!initialized_ || !codec_ || !callback_) {
            return WEBRTC_VIDEO_CODEC_UNINITIALIZED;
        }

        const bool key_requested = frame_types &&
            std::any_of(frame_types->begin(), frame_types->end(), [](webrtc::VideoFrameType t) {
                return t == webrtc::VideoFrameType::kVideoFrameKey;
            });
        if (key_requested && !first_frame_) {
            RequestSyncFrame();
        }

        auto buffer = frame.video_frame_buffer();
        if (!buffer) return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;

        const webrtc::NV12BufferInterface* nv12_ptr = nullptr;
        webrtc::scoped_refptr<webrtc::NV12Buffer> scaled_nv12;
        webrtc::scoped_refptr<webrtc::I420BufferInterface> i420_input;
        if (input_color_format_ == kColorFormatYUV420SemiPlanar &&
            buffer->type() == webrtc::VideoFrameBuffer::Type::kNV12) {
            if (const auto* nv12_raw = buffer->GetNV12()) {
                if (nv12_raw->width() != width_ || nv12_raw->height() != height_) {
                    scaled_nv12 = webrtc::NV12Buffer::Create(width_, height_);
                    if (!scaled_nv12) return WEBRTC_VIDEO_CODEC_MEMORY;
                    scaled_nv12->CropAndScaleFrom(*nv12_raw, 0, 0, nv12_raw->width(), nv12_raw->height());
                    nv12_ptr = scaled_nv12.get();
                } else {
                    nv12_ptr = nv12_raw;
                }
            }
        }

        if (!nv12_ptr) {
            i420_input = buffer->ToI420();
            if (!i420_input) return WEBRTC_VIDEO_CODEC_ERROR;
            if (i420_input->width() != width_ || i420_input->height() != height_) {
                auto scaled = webrtc::I420Buffer::Create(width_, height_);
                if (!scaled) return WEBRTC_VIDEO_CODEC_MEMORY;
                scaled->ScaleFrom(*i420_input);
                i420_input = scaled;
            }
        }

        ssize_t in_idx = AMediaCodec_dequeueInputBuffer(codec_, 10'000);
        if (in_idx < 0) {
            if (!DrainOutputs(0)) return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
            in_idx = AMediaCodec_dequeueInputBuffer(codec_, 5'000);
            if (in_idx < 0) {
                ++consecutive_input_drops_;
                if (consecutive_input_drops_ >= kMaxConsecutiveInputDrops) {
                    return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
                }
                return WEBRTC_VIDEO_CODEC_OK;
            }
        }
        consecutive_input_drops_ = 0;

        size_t in_cap = 0;
        uint8_t* in_buf = AMediaCodec_getInputBuffer(codec_, static_cast<size_t>(in_idx), &in_cap);
        if (!in_buf) {
            AMediaCodec_queueInputBuffer(codec_, static_cast<size_t>(in_idx), 0, 0, 0, 0);
            return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
        }

        const size_t frame_bytes = nv12_ptr
            ? WriteNV12ToCodecInput(*nv12_ptr, in_buf, in_cap)
            : WriteI420ToCodecInput(*i420_input, in_buf, in_cap);
        if (frame_bytes == 0) {
            AMediaCodec_queueInputBuffer(codec_, static_cast<size_t>(in_idx), 0, 0, 0, 0);
            return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
        }

        const int64_t raw_ts_us = frame.timestamp_us() > 0
            ? frame.timestamp_us()
            : (frame.render_time_ms() > 0
                ? frame.render_time_ms() * 1000LL
                : (++pts_seq_ * static_cast<int64_t>(1'000'000U / std::max<uint32_t>(1U, current_fps_))));
        if (!first_input_ts_us_.has_value()) {
            first_input_ts_us_ = raw_ts_us;
        }
        int64_t pts_us = raw_ts_us - *first_input_ts_us_;
        if (last_pts_us_ >= 0) {
            const int64_t frame_step_us = static_cast<int64_t>(
                1'000'000U / std::max<uint32_t>(1U, current_fps_));
            if (pts_us - last_pts_us_ > 2'000'000LL) {
                *first_input_ts_us_ = raw_ts_us - (last_pts_us_ + frame_step_us);
                pts_us = last_pts_us_ + frame_step_us;
            } else if (pts_us <= last_pts_us_) {
                pts_us = last_pts_us_ + 1000LL;
            }
        }
        last_pts_us_ = pts_us;
        PendingMeta meta{
            pts_us,
            frame.rtp_timestamp(),
            frame.ntp_time_ms(),
            frame.render_time_ms(),
            frame.rotation(),
            frame.color_space(),
        };
        pending_meta_.push_back(meta);
        if (pending_meta_.size() > kMaxPendingMeta) {
            pending_meta_.pop_front();
        }

        if (AMediaCodec_queueInputBuffer(
                codec_, static_cast<size_t>(in_idx), 0, frame_bytes, pts_us, 0) != AMEDIA_OK) {
            return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
        }
        first_frame_ = false;

        if (!DrainOutputs(10'000)) {
            return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
        }
        return WEBRTC_VIDEO_CODEC_OK;
    }

    void SetRates(const RateControlParameters& parameters) override {
        if (!initialized_ || !codec_) return;
        const uint32_t new_bps = parameters.bitrate.get_sum_bps();
        if (new_bps == 0) return;

        if (parameters.framerate_fps > 0.0) {
            current_fps_ = std::clamp<uint32_t>(static_cast<uint32_t>(parameters.framerate_fps + 0.5), 1U, 60U);
        }

        const uint32_t clamped_bps = std::max<uint32_t>(100'000U, new_bps);
        const uint32_t diff = clamped_bps > current_bitrate_bps_
            ? (clamped_bps - current_bitrate_bps_)
            : (current_bitrate_bps_ - clamped_bps);
        if (current_bitrate_bps_ > 0 && diff * 20U < current_bitrate_bps_) {
            return;
        }

        if (__builtin_available(android 26, *)) {
            std::unique_ptr<AMediaFormat, decltype(&AMediaFormat_delete)> params(
                AMediaFormat_new(), AMediaFormat_delete);
            if (params) {
                AMediaFormat_setInt32(params.get(), "video-bitrate", static_cast<int32_t>(clamped_bps));
                if (AMediaCodec_setParameters(codec_, params.get()) == AMEDIA_OK) {
                    current_bitrate_bps_ = clamped_bps;
                }
            }
        }
    }

    EncoderInfo GetEncoderInfo() const override {
        EncoderInfo info;
        info.implementation_name = codec_name_.empty()
            ? "Android MediaCodec H264"
            : ("Android MediaCodec H264 (" + codec_name_ + ")");
        info.is_hardware_accelerated = true;
        info.supports_simulcast = false;
        info.supports_native_handle = false;
        info.requested_resolution_alignment = 2;
        info.preferred_pixel_formats = {
            webrtc::VideoFrameBuffer::Type::kNV12,
            webrtc::VideoFrameBuffer::Type::kI420
        };
        info.scaling_settings = ScalingSettings(24, 37);
        return info;
    }

private:
    struct PendingMeta {
        int64_t pts_us = 0;
        uint32_t rtp_timestamp = 0;
        int64_t ntp_time_ms = 0;
        int64_t render_time_ms = 0;
        webrtc::VideoRotation rotation = webrtc::kVideoRotation_0;
        std::optional<webrtc::ColorSpace> color_space;
    };

    bool OpenAndConfigureHardwareCodec() {
        codec_ = AMediaCodec_createEncoderByType(kMimeAvc);
        if (!codec_) return false;
        media_codecs.acquire();

        codec_name_.clear();
        if (__builtin_available(android 28, *)) {
            char* raw_name = nullptr;
            if (AMediaCodec_getName(codec_, &raw_name) == AMEDIA_OK && raw_name) {
                codec_name_ = raw_name;
                AMediaCodec_releaseName(codec_, raw_name);
                if (IsSoftwareMediaCodecName(codec_name_)) {
                    return false;
                }
            }
        }

        const int32_t candidates[2] = {kColorFormatYUV420SemiPlanar, kColorFormatYUV420Planar};
        bool configured = false;
        int32_t configured_color = kColorFormatYUV420SemiPlanar;
        for (int32_t color : candidates) {
            if (TryConfigureFormat(color, /*include_bitrate_mode=*/true, /*include_baseline_profile=*/true) ||
                TryConfigureFormat(color, /*include_bitrate_mode=*/false, /*include_baseline_profile=*/true) ||
                TryConfigureFormat(color, /*include_bitrate_mode=*/true, /*include_baseline_profile=*/false) ||
                TryConfigureFormat(color, /*include_bitrate_mode=*/false, /*include_baseline_profile=*/false)) {
                configured = true;
                configured_color = color;
                break;
            }
        }
        if (!configured) return false;

        if (AMediaCodec_start(codec_) != AMEDIA_OK) {
            return false;
        }
        started_ = true;

        stride_ = width_;
        slice_height_ = height_;
        input_color_format_ = configured_color;
        if (__builtin_available(android 28, *)) {
            if (AMediaFormat* fmt = AMediaCodec_getInputFormat(codec_)) {
                int32_t val = 0;
                if (AMediaFormat_getInt32(fmt, AMEDIAFORMAT_KEY_STRIDE, &val) && val > 0) {
                    stride_ = std::max(val, width_);
                }
                if (AMediaFormat_getInt32(fmt, AMEDIAFORMAT_KEY_SLICE_HEIGHT, &val) && val > 0) {
                    slice_height_ = std::max(val, height_);
                }
                if (AMediaFormat_getInt32(fmt, AMEDIAFORMAT_KEY_COLOR_FORMAT, &val) &&
                    (val == kColorFormatYUV420SemiPlanar || val == kColorFormatYUV420Planar)) {
                    input_color_format_ = val;
                }
                AMediaFormat_delete(fmt);
            }
        }
        return true;
    }

    bool TryConfigureFormat(int32_t color_format, bool include_bitrate_mode, bool include_baseline_profile) {
        std::unique_ptr<AMediaFormat, decltype(&AMediaFormat_delete)> format(
            AMediaFormat_new(), AMediaFormat_delete);
        if (!format) return false;
        AMediaFormat_setString(format.get(), AMEDIAFORMAT_KEY_MIME, kMimeAvc);
        AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_WIDTH, width_);
        AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_HEIGHT, height_);
        AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_BIT_RATE,
                              static_cast<int32_t>(current_bitrate_bps_));
        AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_FRAME_RATE,
                              static_cast<int32_t>(current_fps_));
        AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_COLOR_FORMAT, color_format);
        AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_I_FRAME_INTERVAL, 10);
        if (include_bitrate_mode) {
            AMediaFormat_setInt32(format.get(), "bitrate-mode", kBitrateModeCbr);
        }
        if (include_baseline_profile) {
            AMediaFormat_setInt32(format.get(), "profile", 1);
            AMediaFormat_setInt32(format.get(), "level", 0x800);
            AMediaFormat_setInt32(format.get(), "max-bframes", 0);
        }
        return AMediaCodec_configure(
            codec_, format.get(), nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE) == AMEDIA_OK;
    }

    void RequestSyncFrame() {
        if (__builtin_available(android 26, *)) {
            std::unique_ptr<AMediaFormat, decltype(&AMediaFormat_delete)> params(
                AMediaFormat_new(), AMediaFormat_delete);
            if (params) {
                AMediaFormat_setInt32(params.get(), "request-sync", 0);
                AMediaCodec_setParameters(codec_, params.get());
            }
        }
    }

    size_t WriteNV12ToCodecInput(const webrtc::NV12BufferInterface& nv12,
                                 uint8_t* dst,
                                 size_t cap) const {
        if (input_color_format_ != kColorFormatYUV420SemiPlanar) {
            return 0;
        }
        const size_t uv_height = static_cast<size_t>((height_ + 1) / 2);
        const size_t uv_offset = static_cast<size_t>(stride_) * static_cast<size_t>(slice_height_);
        const size_t total = uv_offset + static_cast<size_t>(stride_) * uv_height;
        if (total > cap) return 0;
        uint8_t* dst_uv = dst + uv_offset;
        if (libyuv::NV12Copy(
                nv12.DataY(), nv12.StrideY(),
                nv12.DataUV(), nv12.StrideUV(),
                dst, stride_,
                dst_uv, stride_,
                width_, height_) != 0) {
            return 0;
        }
        return total;
    }

    size_t WriteI420ToCodecInput(const webrtc::I420BufferInterface& i420,
                                 uint8_t* dst,
                                 size_t cap) const {
        if (input_color_format_ == kColorFormatYUV420SemiPlanar) {
            const size_t uv_height = static_cast<size_t>((height_ + 1) / 2);
            const size_t uv_offset = static_cast<size_t>(stride_) * static_cast<size_t>(slice_height_);
            const size_t total = uv_offset + static_cast<size_t>(stride_) * uv_height;
            if (total > cap) return 0;
            uint8_t* dst_uv = dst + uv_offset;
            if (libyuv::I420ToNV12(
                    i420.DataY(), i420.StrideY(),
                    i420.DataU(), i420.StrideU(),
                    i420.DataV(), i420.StrideV(),
                    dst, stride_,
                    dst_uv, stride_,
                    width_, height_) != 0) {
                return 0;
            }
            return total;
        }

        const int32_t chroma_stride = (stride_ + 1) / 2;
        const int32_t chroma_height = (slice_height_ + 1) / 2;
        const size_t y_plane = static_cast<size_t>(stride_) * static_cast<size_t>(slice_height_);
        const size_t c_plane = static_cast<size_t>(chroma_stride) * static_cast<size_t>(chroma_height);
        const size_t total = y_plane + 2U * c_plane;
        if (total > cap) return 0;
        uint8_t* dst_u = dst + y_plane;
        uint8_t* dst_v = dst_u + c_plane;
        if (libyuv::I420Copy(
                i420.DataY(), i420.StrideY(),
                i420.DataU(), i420.StrideU(),
                i420.DataV(), i420.StrideV(),
                dst, stride_,
                dst_u, chroma_stride,
                dst_v, chroma_stride,
                width_, height_) != 0) {
            return 0;
        }
        return total;
    }

    PendingMeta TakePendingMeta(int64_t pts_us) {
        for (auto it = pending_meta_.begin(); it != pending_meta_.end(); ++it) {
            if (it->pts_us == pts_us) {
                PendingMeta matched = *it;
                pending_meta_.erase(pending_meta_.begin(), std::next(it));
                return matched;
            }
        }
        return pending_meta_.empty() ? PendingMeta{} : pending_meta_.back();
    }

    bool DrainOutputs(int64_t first_timeout_us) {
        int64_t timeout_us = first_timeout_us;
        for (int iter = 0; iter < 8; ++iter) {
            AMediaCodecBufferInfo info{};
            const ssize_t out_idx = AMediaCodec_dequeueOutputBuffer(codec_, &info, timeout_us);
            timeout_us = 0;
            if (out_idx == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED ||
                out_idx == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) {
                continue;
            }
            if (out_idx == AMEDIACODEC_INFO_TRY_AGAIN_LATER) {
                break;
            }
            if (out_idx < 0) {
                return false;
            }

            size_t out_cap = 0;
            const uint8_t* out_ptr = AMediaCodec_getOutputBuffer(codec_, static_cast<size_t>(out_idx), &out_cap);
            std::vector<uint8_t> payload;
            if (out_ptr && info.size > 0 &&
                static_cast<size_t>(info.offset) + static_cast<size_t>(info.size) <= out_cap) {
                const uint8_t* begin = out_ptr + info.offset;
                payload.assign(begin, begin + info.size);
            }
            AMediaCodec_releaseOutputBuffer(codec_, static_cast<size_t>(out_idx), false);

            if (payload.empty()) continue;

            if ((info.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG) != 0) {
                sps_pps_config_ = std::move(payload);
                continue;
            }

            bool has_idr = (info.flags & kBufferFlagKeyFrame) != 0;
            bool has_sps = false;
            const auto nalus = webrtc::H264::FindNaluIndices(payload);
            for (const auto& nalu : nalus) {
                if (nalu.payload_size == 0) continue;
                const auto type = webrtc::H264::ParseNaluType(payload[nalu.payload_start_offset]);
                if (type == webrtc::H264::kIdr) has_idr = true;
                if (type == webrtc::H264::kSps) has_sps = true;
            }

            std::vector<uint8_t> final_bytes;
            if (has_idr && !has_sps && !sps_pps_config_.empty()) {
                final_bytes.reserve(sps_pps_config_.size() + payload.size());
                final_bytes.insert(final_bytes.end(), sps_pps_config_.begin(), sps_pps_config_.end());
                final_bytes.insert(final_bytes.end(), payload.begin(), payload.end());
            } else {
                final_bytes = std::move(payload);
            }

            const PendingMeta meta = TakePendingMeta(info.presentationTimeUs);
            webrtc::EncodedImage encoded;
            encoded.SetEncodedData(
                webrtc::EncodedImageBuffer::Create(final_bytes.data(), final_bytes.size()));
            encoded._encodedWidth = static_cast<uint32_t>(width_);
            encoded._encodedHeight = static_cast<uint32_t>(height_);
            encoded.SetRtpTimestamp(meta.rtp_timestamp);
            encoded.ntp_time_ms_ = meta.ntp_time_ms;
            encoded.capture_time_ms_ = meta.render_time_ms;
            encoded.rotation_ = meta.rotation;
            encoded.SetColorSpace(meta.color_space);
            encoded._frameType = has_idr
                ? webrtc::VideoFrameType::kVideoFrameKey
                : webrtc::VideoFrameType::kVideoFrameDelta;
            encoded.content_type_ = codec_mode_ == webrtc::VideoCodecMode::kScreensharing
                ? webrtc::VideoContentType::SCREENSHARE
                : webrtc::VideoContentType::UNSPECIFIED;

            bitstream_parser_.ParseBitstream(
                webrtc::ArrayView<const uint8_t>(encoded.data(), encoded.size()));
            encoded.qp_ = bitstream_parser_.GetLastSliceQp().value_or(-1);

            webrtc::CodecSpecificInfo specific;
            specific.codecType = webrtc::kVideoCodecH264;
            specific.codecSpecific.H264.packetization_mode =
                webrtc::H264PacketizationMode::NonInterleaved;
            specific.codecSpecific.H264.temporal_idx = webrtc::kNoTemporalIdx;
            specific.codecSpecific.H264.idr_frame = has_idr;
            specific.codecSpecific.H264.base_layer_sync = false;

            if (callback_) {
                if (output_frames_ == 0) {
                    __android_log_print(
                        ANDROID_LOG_INFO,
                        "AndroidH264Encoder",
                        "First encoded H264 frame bytes=%zu idr=%d %dx%d",
                        final_bytes.size(),
                        has_idr ? 1 : 0,
                        width_,
                        height_);
                }
                ++output_frames_;
                callback_->OnEncodedImage(encoded, &specific);
            }
        }
        return true;
    }

    AMediaCodec* codec_ = nullptr;
    webrtc::EncodedImageCallback* callback_ = nullptr;
    webrtc::H264BitstreamParser bitstream_parser_;
    std::string codec_name_;

    int32_t width_ = 0;
    int32_t height_ = 0;
    int32_t stride_ = 0;
    int32_t slice_height_ = 0;
    int32_t input_color_format_ = kColorFormatYUV420SemiPlanar;
    uint32_t current_bitrate_bps_ = 800'000;
    uint32_t current_fps_ = 30;
    webrtc::VideoCodecMode codec_mode_ = webrtc::VideoCodecMode::kRealtimeVideo;

    bool initialized_ = false;
    bool started_ = false;
    bool first_frame_ = true;
    uint64_t output_frames_ = 0;
    unsigned consecutive_input_drops_ = 0;
    int64_t pts_seq_ = 0;
    std::optional<int64_t> first_input_ts_us_;
    int64_t last_pts_us_ = -1;

    std::vector<uint8_t> sps_pps_config_;
    std::deque<PendingMeta> pending_meta_;
};

} // namespace

std::vector<webrtc::SdpVideoFormat> H264EncoderFormats() {
    std::vector<webrtc::SdpVideoFormat> formats;
    formats.push_back(webrtc::CreateH264Format(
        webrtc::H264Profile::kProfileConstrainedBaseline,
        webrtc::H264Level::kLevel4,
        "1",
        true));
    formats.push_back(webrtc::CreateH264Format(
        webrtc::H264Profile::kProfileBaseline,
        webrtc::H264Level::kLevel4,
        "1",
        true));
    return formats;
}

std::unique_ptr<webrtc::VideoEncoder> CreateAndroidH264HardwareEncoder(
    const webrtc::Environment& env,
    const webrtc::SdpVideoFormat& format) {
    auto hw = std::make_unique<AndroidH264MediaCodecEncoder>();
    if (webrtc::H264Encoder::IsSupported()) {
        auto sw = webrtc::CreateH264Encoder(env, webrtc::H264EncoderSettings::Parse(format));
        return webrtc::CreateVideoEncoderSoftwareFallbackWrapper(
            env, std::move(sw), std::move(hw), /*prefer_temporal_support=*/false);
    }
    return hw;
}

} // namespace livekit::android
