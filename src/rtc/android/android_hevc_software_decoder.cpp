// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "rtc/android/android_hevc_software_decoder.h"

#include <android/log.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#include "api/array_view.h"
#include "api/video/i420_buffer.h"
#include "api/video/video_frame.h"
#include "common_video/h265/h265_common.h"
#include "common_video/h265/h265_sps_parser.h"
#include "modules/video_coding/include/video_error_codes.h"
#include "rtc/android/android_decoder_policy.h"

#include "media_resource_probe.h"

namespace livekit::android {
namespace {

constexpr const char* kTag = "AndroidSwHevcDecoder";
constexpr const char* kHevcMime = "video/hevc";
constexpr size_t kMaxPendingQueueFrames = 48;
constexpr size_t kMaxPendingMetaFrames = 64;

int64_t NowSteadyMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

struct HevcKeyFrameParse {
    bool is_keyframe = false;
    int width = 0;
    int height = 0;
};

HevcKeyFrameParse InspectHevcFrame(const webrtc::EncodedImage& image) {
    HevcKeyFrameParse result;
    result.is_keyframe = (image.FrameType() == webrtc::VideoFrameType::kVideoFrameKey);
    const uint8_t* data = image.data();
    const size_t size = image.size();
    if (!data || size == 0) return result;

    const auto indices =
        webrtc::H265::FindNaluIndices(webrtc::ArrayView<const uint8_t>(data, size));
    for (const auto& idx : indices) {
        if (idx.payload_size < webrtc::H265::kNaluHeaderSize) continue;
        const uint8_t nalu_type =
            webrtc::H265::ParseNaluType(data[idx.payload_start_offset]);
        if (nalu_type == webrtc::H265::kIdrWRadl ||
            nalu_type == webrtc::H265::kIdrNLp ||
            nalu_type == webrtc::H265::kCra ||
            nalu_type == webrtc::H265::kBlaWLp ||
            nalu_type == webrtc::H265::kBlaWRadl ||
            nalu_type == webrtc::H265::kBlaNLp) {
            result.is_keyframe = true;
        } else if (nalu_type == webrtc::H265::kSps) {
            const uint8_t* sps_body =
                data + idx.payload_start_offset + webrtc::H265::kNaluHeaderSize;
            const size_t sps_size = idx.payload_size - webrtc::H265::kNaluHeaderSize;
            const auto sps = webrtc::H265SpsParser::ParseSps(sps_body, sps_size);
            if (sps.has_value() && sps->width > 0 && sps->height > 0) {
                result.width = static_cast<int>(sps->width);
                result.height = static_cast<int>(sps->height);
            }
        }
    }
    return result;
}

AndroidYuvLayout ReadOutputFormatLayout(AMediaFormat* fmt, int fallback_width, int fallback_height) {
    AndroidYuvLayout layout;
    layout.coded_width = fallback_width;
    layout.coded_height = fallback_height;
    if (!fmt) return layout;

    int32_t value = 0;
    if (AMediaFormat_getInt32(fmt, AMEDIAFORMAT_KEY_WIDTH, &value) && value > 0) {
        layout.coded_width = value;
    }
    if (AMediaFormat_getInt32(fmt, AMEDIAFORMAT_KEY_HEIGHT, &value) && value > 0) {
        layout.coded_height = value;
    }
    if (AMediaFormat_getInt32(fmt, AMEDIAFORMAT_KEY_COLOR_FORMAT, &value)) {
        layout.color_format = value;
    }
    if (AMediaFormat_getInt32(fmt, "stride", &value) && value > 0) {
        layout.stride = value;
    }
    if (AMediaFormat_getInt32(fmt, "slice-height", &value) && value > 0) {
        layout.slice_height = value;
    }

    int32_t crop_left = 0;
    int32_t crop_top = 0;
    int32_t crop_right = 0;
    int32_t crop_bottom = 0;
    if (AMediaFormat_getInt32(fmt, "crop-left", &crop_left) &&
        AMediaFormat_getInt32(fmt, "crop-top", &crop_top) &&
        AMediaFormat_getInt32(fmt, "crop-right", &crop_right) &&
        AMediaFormat_getInt32(fmt, "crop-bottom", &crop_bottom)) {
        layout.has_crop = true;
        layout.crop_left = crop_left;
        layout.crop_top = crop_top;
        layout.crop_right = crop_right;
        layout.crop_bottom = crop_bottom;
    }
    return layout;
}

AMediaCodec* OpenConfiguredByteBufferDecoder(
        const std::string& codec_name, int width, int height) {
    static constexpr int32_t kPreferredFormats[] = {
        kAndroidColorFormatYuv420Planar,
        kAndroidColorFormatYuv420SemiPlanar,
        kAndroidColorFormatYuv420Flexible,
        0,
    };

    for (const int32_t color_format : kPreferredFormats) {
        AMediaCodec* codec = AMediaCodec_createCodecByName(codec_name.c_str());
        if (!codec) return nullptr;
        media_codecs.acquire();

        AMediaFormat* fmt = AMediaFormat_new();
        if (!fmt) {
            AMediaCodec_delete(codec);
            media_codecs.release();
            return nullptr;
        }
        AMediaFormat_setString(fmt, AMEDIAFORMAT_KEY_MIME, kHevcMime);
        AMediaFormat_setInt32(fmt, AMEDIAFORMAT_KEY_WIDTH, width);
        AMediaFormat_setInt32(fmt, AMEDIAFORMAT_KEY_HEIGHT, height);
        if (color_format != 0) {
            AMediaFormat_setInt32(fmt, AMEDIAFORMAT_KEY_COLOR_FORMAT, color_format);
        }

        const media_status_t cfg = AMediaCodec_configure(codec, fmt, nullptr, nullptr, 0);
        AMediaFormat_delete(fmt);
        if (cfg == AMEDIA_OK && AMediaCodec_start(codec) == AMEDIA_OK) {
            return codec;
        }
        AMediaCodec_delete(codec);
        media_codecs.release();
    }
    return nullptr;
}

class AndroidSystemSoftwareH265Decoder final : public webrtc::VideoDecoder {
public:
    explicit AndroidSystemSoftwareH265Decoder(std::string codec_name)
        : codec_name_(std::move(codec_name)) {}

    ~AndroidSystemSoftwareH265Decoder() override {
        Release();
    }

    bool Configure(const Settings& settings) override {
        if (settings.codec_type() != webrtc::kVideoCodecH265) return false;
        if (!IsSoftwareAndroidCodecName(codec_name_)) return false;

        StopSession();
        const auto max_res = settings.max_render_resolution();
        configured_width_ = max_res.Valid() ? max_res.Width() : 0;
        configured_height_ = max_res.Valid() ? max_res.Height() : 0;
        return true;
    }

    int32_t RegisterDecodeCompleteCallback(webrtc::DecodedImageCallback* callback) override {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        callback_ = callback;
        return WEBRTC_VIDEO_CODEC_OK;
    }

    int32_t Decode(const webrtc::EncodedImage& input_image, int64_t render_time_ms) override {
        if (!input_image.data() || input_image.size() == 0) {
            return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
        }

        const HevcKeyFrameParse parsed = InspectHevcFrame(input_image);
        const auto resolve_dims = [&]() {
            const int fallback_w = input_image._encodedWidth > 0 ? static_cast<int>(input_image._encodedWidth)
                                                               : (configured_width_ > 0 ? configured_width_ : 1280);
            const int fallback_h = input_image._encodedHeight > 0 ? static_cast<int>(input_image._encodedHeight)
                                                                : (configured_height_ > 0 ? configured_height_ : 720);
            return std::pair<int, int>{
                parsed.width > 0 ? parsed.width : fallback_w,
                parsed.height > 0 ? parsed.height : fallback_h};
        };

        if (worker_failed_.load(std::memory_order_acquire)) {
            if (!parsed.is_keyframe) {
                return WEBRTC_VIDEO_CODEC_ERROR;
            }
            StopSession();
        }

        if (!session_started_) {
            if (!parsed.is_keyframe) {
                return WEBRTC_VIDEO_CODEC_ERROR;
            }
            const auto [width, height] = resolve_dims();
            if (!StartSession(width, height)) {
                return WEBRTC_VIDEO_CODEC_ERROR;
            }
        } else if (parsed.is_keyframe &&
                   parsed.width > 0 &&
                   parsed.height > 0 &&
                   (parsed.width != session_width_ || parsed.height != session_height_)) {
            StopSession();
            if (!StartSession(parsed.width, parsed.height)) {
                return WEBRTC_VIDEO_CODEC_ERROR;
            }
        }

        InputPacket packet;
        packet.bytes.assign(input_image.data(), input_image.data() + input_image.size());
        packet.rtp_timestamp = input_image.RtpTimestamp();
        packet.ntp_time_ms = input_image.NtpTimeMs();
        packet.render_ms = render_time_ms;
        packet.enqueue_ms = NowSteadyMs();
        if (input_image.ColorSpace()) {
            packet.color_space = *input_image.ColorSpace();
        }
        packet.pts_us = next_pts_us_++;

        {
            std::lock_guard<std::mutex> lock(queue_mutex_);
            if (queue_.size() >= kMaxPendingQueueFrames) {
                queue_.pop_front();
            }
            queue_.push_back(std::move(packet));
        }
        queue_cv_.notify_one();
        return WEBRTC_VIDEO_CODEC_OK;
    }

    int32_t Release() override {
        StopSession();
        return WEBRTC_VIDEO_CODEC_OK;
    }

    DecoderInfo GetDecoderInfo() const override {
        DecoderInfo info;
        info.implementation_name = "AndroidSystemSoftwareMediaCodec(" + codec_name_ + ")";
        info.is_hardware_accelerated = false;
        return info;
    }

private:
    struct InputPacket {
        std::vector<uint8_t> bytes;
        uint32_t rtp_timestamp = 0;
        int64_t ntp_time_ms = 0;
        int64_t render_ms = 0;
        int64_t enqueue_ms = 0;
        int64_t pts_us = 0;
        std::optional<webrtc::ColorSpace> color_space;
    };

    struct PendingMeta {
        int64_t pts_us = 0;
        uint32_t rtp_timestamp = 0;
        int64_t ntp_time_ms = 0;
        int64_t render_ms = 0;
        int64_t enqueue_ms = 0;
        std::optional<webrtc::ColorSpace> color_space;
    };

    bool StartSession(int width, int height) {
        AMediaCodec* codec = OpenConfiguredByteBufferDecoder(codec_name_, width, height);
        if (!codec) {
            __android_log_print(
                ANDROID_LOG_ERROR,
                kTag,
                "Failed to open system SW HEVC decoder %s for %dx%d",
                codec_name_.c_str(),
                width,
                height);
            return false;
        }

        codec_ = codec;
        session_width_ = width;
        session_height_ = height;
        output_layout_ = AndroidYuvLayout{};
        output_layout_.coded_width = width;
        output_layout_.coded_height = height;
        worker_failed_.store(false, std::memory_order_release);
        stop_worker_.store(false, std::memory_order_release);
        logged_first_frame_ = false;
        session_started_ = true;
        __android_log_print(
            ANDROID_LOG_INFO,
            kTag,
            "Started system SW HEVC decoder=%s size=%dx%d",
            codec_name_.c_str(),
            width,
            height);
        worker_ = std::thread(&AndroidSystemSoftwareH265Decoder::WorkerLoop, this);
        return true;
    }

    void StopSession() {
        stop_worker_.store(true, std::memory_order_release);
        queue_cv_.notify_all();
        if (worker_.joinable()) {
            worker_.join();
        }
        if (codec_) {
            AMediaCodec_stop(codec_);
            AMediaCodec_delete(codec_);
            media_codecs.release();
            codec_ = nullptr;
        }
        {
            std::lock_guard<std::mutex> lock(queue_mutex_);
            std::deque<InputPacket>{}.swap(queue_);
        }
        {
            std::lock_guard<std::mutex> lock(meta_mutex_);
            std::deque<PendingMeta>{}.swap(pending_meta_);
        }
        session_started_ = false;
        session_width_ = 0;
        session_height_ = 0;
    }

    std::optional<PendingMeta> TakeMetaForPts(int64_t pts_us) {
        std::lock_guard<std::mutex> lock(meta_mutex_);
        for (auto it = pending_meta_.begin(); it != pending_meta_.end(); ++it) {
            if (it->pts_us == pts_us) {
                PendingMeta found = std::move(*it);
                pending_meta_.erase(it);
                return found;
            }
        }
        if (!pending_meta_.empty()) {
            PendingMeta fallback = std::move(pending_meta_.front());
            pending_meta_.pop_front();
            return fallback;
        }
        return std::nullopt;
    }

    void WorkerLoop() {
        while (!stop_worker_.load(std::memory_order_acquire)) {
            InputPacket next;
            bool has_input = false;
            {
                std::unique_lock<std::mutex> lock(queue_mutex_);
                if (queue_.empty()) {
                    queue_cv_.wait_for(lock, std::chrono::milliseconds(6), [this] {
                        return stop_worker_.load(std::memory_order_acquire) || !queue_.empty();
                    });
                }
                if (stop_worker_.load(std::memory_order_acquire)) break;
                if (!queue_.empty()) {
                    next = std::move(queue_.front());
                    queue_.pop_front();
                    has_input = true;
                }
            }

            if (has_input) {
                if (!SubmitInputPacket(next)) {
                    worker_failed_.store(true, std::memory_order_release);
                    break;
                }
            }

            DrainOutputs(has_input ? 0 : 4000);
        }
    }

    bool SubmitInputPacket(const InputPacket& packet) {
        for (int attempt = 0; attempt < 20; ++attempt) {
            if (stop_worker_.load(std::memory_order_acquire)) return true;
            const ssize_t in_idx = AMediaCodec_dequeueInputBuffer(codec_, 2000);
            if (in_idx >= 0) {
                size_t buf_size = 0;
                uint8_t* dst = AMediaCodec_getInputBuffer(codec_, static_cast<size_t>(in_idx), &buf_size);
                if (!dst || buf_size < packet.bytes.size()) {
                    AMediaCodec_queueInputBuffer(
                        codec_, static_cast<size_t>(in_idx), 0, 0, packet.pts_us, 0);
                    return false;
                }
                std::memcpy(dst, packet.bytes.data(), packet.bytes.size());
                {
                    std::lock_guard<std::mutex> lock(meta_mutex_);
                    if (pending_meta_.size() >= kMaxPendingMetaFrames) {
                        pending_meta_.pop_front();
                    }
                    PendingMeta meta;
                    meta.pts_us = packet.pts_us;
                    meta.rtp_timestamp = packet.rtp_timestamp;
                    meta.ntp_time_ms = packet.ntp_time_ms;
                    meta.render_ms = packet.render_ms;
                    meta.enqueue_ms = packet.enqueue_ms;
                    meta.color_space = packet.color_space;
                    pending_meta_.push_back(std::move(meta));
                }
                const media_status_t st = AMediaCodec_queueInputBuffer(
                    codec_,
                    static_cast<size_t>(in_idx),
                    0,
                    packet.bytes.size(),
                    packet.pts_us,
                    0);
                return st == AMEDIA_OK;
            }
            if (in_idx == AMEDIACODEC_INFO_TRY_AGAIN_LATER) {
                DrainOutputs(0);
                continue;
            }
            return false;
        }
        return true;
    }

    void DrainOutputs(int64_t timeout_us) {
        int64_t wait_us = timeout_us;
        while (!stop_worker_.load(std::memory_order_acquire)) {
            AMediaCodecBufferInfo info{};
            const ssize_t out_idx = AMediaCodec_dequeueOutputBuffer(codec_, &info, wait_us);
            wait_us = 0;

            if (out_idx == AMEDIACODEC_INFO_TRY_AGAIN_LATER) {
                break;
            }
            if (out_idx == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
                AMediaFormat* fmt = AMediaCodec_getOutputFormat(codec_);
                output_layout_ = ReadOutputFormatLayout(fmt, session_width_, session_height_);
                if (fmt) AMediaFormat_delete(fmt);
                continue;
            }
            if (out_idx == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) {
                continue;
            }
            if (out_idx < 0) {
                break;
            }

            if (info.size > 0) {
                EmitOutputBuffer(static_cast<size_t>(out_idx), info);
            }
            AMediaCodec_releaseOutputBuffer(codec_, static_cast<size_t>(out_idx), false);
        }
    }

    void EmitOutputBuffer(size_t out_idx, const AMediaCodecBufferInfo& info) {
        size_t buf_size = 0;
        const uint8_t* raw = AMediaCodec_getOutputBuffer(codec_, out_idx, &buf_size);
        if (!raw || info.offset < 0 || info.size <= 0) return;
        const size_t offset = static_cast<size_t>(info.offset);
        const size_t size = static_cast<size_t>(info.size);
        if (offset > buf_size || size > buf_size - offset) return;

        if (output_layout_.color_format == 0 || output_layout_.coded_width <= 0) {
            AMediaFormat* fmt = AMediaCodec_getOutputFormat(codec_);
            output_layout_ = ReadOutputFormatLayout(fmt, session_width_, session_height_);
            if (fmt) AMediaFormat_delete(fmt);
        }

        int vis_width = 0;
        int vis_height = 0;
        if (!ComputeVisibleRect(output_layout_, nullptr, nullptr, &vis_width, &vis_height)) {
            return;
        }

        auto i420 = webrtc::I420Buffer::Create(vis_width, vis_height);
        if (!i420) return;

        if (!CopyAndroidYuvToI420Planes(
                raw + offset,
                size,
                output_layout_,
                i420->MutableDataY(),
                i420->StrideY(),
                i420->MutableDataU(),
                i420->StrideU(),
                i420->MutableDataV(),
                i420->StrideV())) {
            if (!logged_unsupported_color_) {
                logged_unsupported_color_ = true;
                __android_log_print(
                    ANDROID_LOG_WARN,
                    kTag,
                    "Unsupported output YUV layout color=%d coded=%dx%d stride=%d slice=%d",
                    output_layout_.color_format,
                    output_layout_.coded_width,
                    output_layout_.coded_height,
                    output_layout_.stride,
                    output_layout_.slice_height);
            }
            return;
        }

        if (!logged_first_frame_) {
            logged_first_frame_ = true;
            __android_log_print(
                ANDROID_LOG_INFO,
                kTag,
                "First decoded SW HEVC frame codec=%s visible=%dx%d coded=%dx%d color=%d stride=%d slice=%d",
                codec_name_.c_str(),
                vis_width,
                vis_height,
                output_layout_.coded_width,
                output_layout_.coded_height,
                output_layout_.color_format,
                output_layout_.stride,
                output_layout_.slice_height);
        }

        const auto meta = TakeMetaForPts(info.presentationTimeUs);
        const uint32_t rtp_ts = meta ? meta->rtp_timestamp : 0;
        const int64_t ntp_ms = meta ? meta->ntp_time_ms : 0;
        const int64_t render_ms = meta ? meta->render_ms : 0;
        const std::optional<int32_t> decode_ms = meta
            ? std::optional<int32_t>(
                  static_cast<int32_t>(std::max<int64_t>(0, NowSteadyMs() - meta->enqueue_ms)))
            : std::nullopt;

        webrtc::VideoFrame::Builder builder;
        builder.set_video_frame_buffer(i420)
            .set_rtp_timestamp(rtp_ts)
            .set_ntp_time_ms(ntp_ms)
            .set_timestamp_ms(render_ms)
            .set_color_space(meta ? meta->color_space : std::nullopt)
            .set_rotation(webrtc::kVideoRotation_0);
        webrtc::VideoFrame frame = builder.build();

        std::lock_guard<std::mutex> lock(callback_mutex_);
        if (callback_) {
            callback_->Decoded(frame, decode_ms, std::nullopt);
        }
    }

    const std::string codec_name_;
    int configured_width_ = 0;
    int configured_height_ = 0;

    AMediaCodec* codec_ = nullptr;
    bool session_started_ = false;
    int session_width_ = 0;
    int session_height_ = 0;
    AndroidYuvLayout output_layout_;
    bool logged_first_frame_ = false;
    bool logged_unsupported_color_ = false;
    int64_t next_pts_us_ = 1;

    std::mutex callback_mutex_;
    webrtc::DecodedImageCallback* callback_ = nullptr;

    std::mutex queue_mutex_;
    std::condition_variable queue_cv_;
    std::deque<InputPacket> queue_;

    std::mutex meta_mutex_;
    std::deque<PendingMeta> pending_meta_;

    std::atomic<bool> stop_worker_{false};
    std::atomic<bool> worker_failed_{false};
    std::thread worker_;
};

}  // namespace

std::unique_ptr<webrtc::VideoDecoder> CreateAndroidSystemSoftwareH265Decoder(
        std::string codec_name) {
    if (!IsSoftwareAndroidCodecName(codec_name)) {
        return nullptr;
    }
    return std::make_unique<AndroidSystemSoftwareH265Decoder>(std::move(codec_name));
}

}  // namespace livekit::android
