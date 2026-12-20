// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "h264_surface_decoder.h"
#include "rtc/android/android_decoder_catalog.h"
#include "rtc/android/android_decoder_policy.h"
#include "rtc/android/android_hevc_software_decoder.h"
#include "rtc/svc_decoder_fallback.h"
#include "surface_video_codec.h"

#include "api/make_ref_counted.h"
#include "api/video/i420_buffer.h"
#include "api/video_codecs/video_decoder_software_fallback_wrapper.h"
#include "common_video/h264/h264_common.h"
#include "common_video/h264/sps_parser.h"
#include "common_video/h265/h265_common.h"
#include "common_video/h265/h265_sps_parser.h"
#include "modules/video_coding/include/video_error_codes.h"
#include "modules/video_coding/utility/vp9_uncompressed_header_parser.h"

#include <android/log.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>

namespace livekit::android {
namespace {

using namespace std::chrono_literals;
constexpr const char* kTag = "AndroidSurfaceDecoder";
constexpr std::size_t kMaxQueuedInputs = 12;
constexpr std::size_t kMaxFrameBytes = 4 * 1024 * 1024;
constexpr std::size_t kMaxQueuedBytes = 8 * 1024 * 1024;
constexpr std::size_t kMaxPendingTimestamps = 48;
constexpr int kMaxCodecDimension = 4096;
constexpr auto kStorage = "cohavora-ahb";

// LiveKit DownTrack.getH264BlankFrame sends a black IDR when a stream
// stops. WebRTC may rewrite the SPS, so match the parsed dimensions and
// the PPS and IDR payloads. Other resolution changes stay on the codec path.
bool IsSfuBlankFrame(const webrtc::EncodedImage& input, const KeyFrameInfo& key) {
    if (!key.is_keyframe || key.width != 2 || key.height != 2) return false;
    constexpr uint8_t pps[] = {0x68, 0x87, 0xcb, 0x83, 0xcb, 0x20};
    constexpr uint8_t idr[] = {0x65, 0x88, 0x84, 0x0a, 0xf2, 0x62, 0x80, 0x00, 0xa7, 0xbe};
    const webrtc::ArrayView<const uint8_t> bytes(input.data(), input.size());
    const auto nalus = webrtc::H264::FindNaluIndices(bytes);
    return nalus.size() == 3 && nalus[0].payload_size > 1 &&
        webrtc::H264::ParseNaluType(bytes[nalus[0].payload_start_offset]) == webrtc::H264::kSps &&
        nalus[1].payload_size == sizeof(pps) && nalus[2].payload_size == sizeof(idr) &&
        std::memcmp(input.data() + nalus[1].payload_start_offset, pps, sizeof(pps)) == 0 &&
        std::memcmp(input.data() + nalus[2].payload_start_offset, idr, sizeof(idr)) == 0;
}

constexpr const char* MimeTypeForCodec(webrtc::VideoCodecType codec_type) {
    switch (codec_type) {
        case webrtc::kVideoCodecH264:
            return "video/avc";
        case webrtc::kVideoCodecH265:
            return "video/hevc";
        case webrtc::kVideoCodecVP8:
            return "video/x-vnd.on2.vp8";
        case webrtc::kVideoCodecVP9:
            return "video/x-vnd.on2.vp9";
        case webrtc::kVideoCodecAV1:
            return "video/av01";
        default:
            return nullptr;
    }
}

std::string CodecDisplayName(webrtc::VideoCodecType codec_type) {
    switch (codec_type) {
        case webrtc::kVideoCodecH264:
            return "H264";
        case webrtc::kVideoCodecH265:
            return "H265";
        case webrtc::kVideoCodecVP8:
            return "VP8";
        case webrtc::kVideoCodecVP9:
            return "VP9";
        case webrtc::kVideoCodecAV1:
            return "AV1";
        default:
            return "Unknown";
    }
}

std::string GetParam(const webrtc::CodecParameterMap& params, const char* key) {
    const auto it = params.find(key);
    return it == params.end() ? std::string{} : it->second;
}

class AndroidImageBuffer : public webrtc::VideoFrameBuffer {
public:
    explicit AndroidImageBuffer(std::shared_ptr<NativeImageReader::Frame> lease)
        : lease_(std::move(lease)) {}

    Type type() const override { return Type::kNative; }
    int width() const override { return static_cast<int>(lease_->descriptor().width); }
    int height() const override { return static_cast<int>(lease_->descriptor().height); }
    std::string storage_representation() const override { return kStorage; }

    webrtc::scoped_refptr<webrtc::I420BufferInterface> ToI420() override {
        std::lock_guard lock(mutex_);
        if (!i420_) i420_ = lease_->CopyToI420();
        return i420_;
    }

    const std::shared_ptr<NativeImageReader::Frame>& lease() const { return lease_; }

private:
    std::shared_ptr<NativeImageReader::Frame> lease_;
    std::mutex mutex_;
    webrtc::scoped_refptr<webrtc::I420BufferInterface> i420_;
};

KeyFrameInfo ParseCodecKeyFrame(
        webrtc::VideoCodecType codec_type, const webrtc::EncodedImage& input) {
    KeyFrameInfo info;
    const uint8_t* data = input.data();
    const size_t size = input.size();
    const bool is_key = (input.FrameType() == webrtc::VideoFrameType::kVideoFrameKey);
    const auto fallback_size = [&]() {
        if (input._encodedWidth > 0 && input._encodedWidth <= kMaxCodecDimension &&
            input._encodedHeight > 0 && input._encodedHeight <= kMaxCodecDimension) {
            info.width = static_cast<int>(input._encodedWidth);
            info.height = static_cast<int>(input._encodedHeight);
        }
    };

    switch (codec_type) {
        case webrtc::kVideoCodecH264: {
            info.is_keyframe = is_key;
            info.bit_depth = 8;
            info.supported_by_surface = true;
            const webrtc::ArrayView<const uint8_t> bytes(data, size);
            for (const auto& nalu : webrtc::H264::FindNaluIndices(bytes)) {
                if (nalu.payload_size < 2 ||
                    webrtc::H264::ParseNaluType(bytes[nalu.payload_start_offset]) != webrtc::H264::kSps) {
                    continue;
                }
                const auto sps = webrtc::SpsParser::ParseSps(
                    bytes.subview(nalu.payload_start_offset + 1, nalu.payload_size - 1));
                if (sps && sps->width > 0 && sps->width <= kMaxCodecDimension &&
                    sps->height > 0 && sps->height <= kMaxCodecDimension) {
                    info.width = static_cast<int>(sps->width);
                    info.height = static_cast<int>(sps->height);
                    return info;
                }
            }
            fallback_size();
            return info;
        }
        case webrtc::kVideoCodecH265: {
            info.is_keyframe = is_key;
            info.bit_depth = 8;
            info.supported_by_surface = true;
            const webrtc::ArrayView<const uint8_t> bytes(data, size);
            for (const auto& nalu : webrtc::H265::FindNaluIndices(bytes)) {
                if (nalu.payload_size < webrtc::H265::kNaluHeaderSize) continue;
                const uint8_t nalu_type =
                    webrtc::H265::ParseNaluType(bytes[nalu.payload_start_offset]);
                if (nalu_type == webrtc::H265::kIdrWRadl ||
                    nalu_type == webrtc::H265::kIdrNLp ||
                    nalu_type == webrtc::H265::kCra ||
                    nalu_type == webrtc::H265::kBlaWLp ||
                    nalu_type == webrtc::H265::kBlaWRadl ||
                    nalu_type == webrtc::H265::kBlaNLp) {
                    info.is_keyframe = true;
                } else if (nalu_type == webrtc::H265::kSps) {
                    const auto sps = webrtc::H265SpsParser::ParseSps(
                        data + nalu.payload_start_offset + webrtc::H265::kNaluHeaderSize,
                        nalu.payload_size - webrtc::H265::kNaluHeaderSize);
                    if (sps && sps->width > 0 && sps->width <= kMaxCodecDimension &&
                        sps->height > 0 && sps->height <= kMaxCodecDimension) {
                        info.width = static_cast<int>(sps->width);
                        info.height = static_cast<int>(sps->height);
                        info.bit_depth = 8 + static_cast<int>(sps->bit_depth_luma_minus8);
                        return info;
                    }
                }
            }
            fallback_size();
            return info;
        }
        case webrtc::kVideoCodecVP8: {
            KeyFrameInfo vp8 = ParseVp8KeyFrameInfo(data, size);
            if (!vp8.is_keyframe && is_key) {
                vp8.is_keyframe = true;
                vp8.bit_depth = 8;
                vp8.supported_by_surface = true;
            }
            if (vp8.width <= 0 || vp8.height <= 0) {
                if (input._encodedWidth > 0 && input._encodedWidth <= kMaxCodecDimension &&
                    input._encodedHeight > 0 && input._encodedHeight <= kMaxCodecDimension) {
                    vp8.width = static_cast<int>(input._encodedWidth);
                    vp8.height = static_cast<int>(input._encodedHeight);
                }
            }
            return vp8;
        }
        case webrtc::kVideoCodecVP9: {
            info.is_keyframe = is_key;
            info.bit_depth = 8;
            info.supported_by_surface = false;
            const auto hdr = webrtc::ParseUncompressedVp9Header(
                webrtc::ArrayView<const uint8_t>(data, size));
            if (hdr.has_value()) {
                info.is_keyframe = is_key;
                info.bit_depth = (hdr->bit_detph == webrtc::Vp9BitDept::k8Bit) ? 8 : 10;
                info.supported_by_surface =
                    (hdr->profile == 0 && hdr->bit_detph == webrtc::Vp9BitDept::k8Bit);
                if (hdr->frame_width > 0 && hdr->frame_width <= kMaxCodecDimension &&
                    hdr->frame_height > 0 && hdr->frame_height <= kMaxCodecDimension) {
                    info.width = hdr->frame_width;
                    info.height = hdr->frame_height;
                    return info;
                }
            } else if (is_key) {
                info.supported_by_surface = true;
            }
            fallback_size();
            return info;
        }
        case webrtc::kVideoCodecAV1: {
            KeyFrameInfo av1 = ParseAv1KeyFrameInfo(data, size);
            if (!av1.is_keyframe && is_key) {
                av1.is_keyframe = true;
                av1.bit_depth = 8;
                av1.supported_by_surface = true;
            }
            if (av1.width <= 0 || av1.height <= 0) {
                if (input._encodedWidth > 0 && input._encodedWidth <= kMaxCodecDimension &&
                    input._encodedHeight > 0 && input._encodedHeight <= kMaxCodecDimension) {
                    av1.width = static_cast<int>(input._encodedWidth);
                    av1.height = static_cast<int>(input._encodedHeight);
                }
            }
            return av1;
        }
        default:
            return info;
    }
}

class CodecSession {
public:
    CodecSession(
            webrtc::VideoCodecType codec_type,
            std::string mime_type,
            std::string codec_name)
        : codec_type_(codec_type),
          mime_type_(std::move(mime_type)),
          codec_name_(std::move(codec_name)) {}

    ~CodecSession() { Reset(); }

    enum class SubmitStatus {
        kOk,
        kNeedKeyframe,
        kBlankFrame,
        kRetryableError,
        kFatalSurfaceError,
    };

    SubmitStatus Submit(
            const webrtc::EncodedImage& input,
            int64_t render_ms,
            std::pair<int, int> fallback_resolution) {
        const KeyFrameInfo kf = ParseCodecKeyFrame(codec_type_, input);
        if (codec_type_ == webrtc::kVideoCodecH264 && IsSfuBlankFrame(input, kf)) {
            Reset();  // Retire old surfaces before delivering black on the same worker.
            return SubmitStatus::kBlankFrame;
        }
        if (input.FrameType() == webrtc::VideoFrameType::kVideoFrameKey || kf.is_keyframe) {
            if (!kf.supported_by_surface) {
                return SubmitStatus::kFatalSurfaceError;
            }
            std::pair<int, int> size{kf.width, kf.height};
            if (size.first <= 0 || size.second <= 0) {
                size = fallback_resolution;
            }
            if (size.first <= 0 || size.second <= 0) {
                size = {1280, 720};
            }
            if (size.first > kMaxCodecDimension || size.second > kMaxCodecDimension) {
                return SubmitStatus::kFatalSurfaceError;
            }
            if (!codec_ || size != size_) {
                if (!Start(size)) {
                    return SubmitStatus::kFatalSurfaceError;
                }
            }
        }
        if (!codec_) return SubmitStatus::kNeedKeyframe;

        auto* codec = codec_->codec();
        const auto index = AMediaCodec_dequeueInputBuffer(codec, 10000);
        if (index < 0) return SubmitStatus::kRetryableError;
        size_t capacity = 0;
        auto* data = AMediaCodec_getInputBuffer(codec, index, &capacity);
        if (!data || input.size() > capacity) return SubmitStatus::kRetryableError;
        std::memcpy(data, input.data(), input.size());

        // MediaCodec's Surface timestamp is in microseconds. Use a unique
        // monotonic key and retain WebRTC's wrapped RTP timestamp separately.
        const auto now = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        const auto pts = sequence_ = std::max<int64_t>(sequence_ + 1, now);
        if (AMediaCodec_queueInputBuffer(codec, index, 0, input.size(), pts, 0) != AMEDIA_OK) {
            return SubmitStatus::kRetryableError;
        }
        pending_.emplace(pts, Stamp{input.RtpTimestamp(), input.NtpTimeMs(), render_ms,
                                   input.ColorSpace() ? std::optional(*input.ColorSpace()) : std::nullopt});
        if (pending_.size() > kMaxPendingTimestamps) pending_.erase(pending_.begin());
        return SubmitStatus::kOk;
    }

    bool Drain(const std::atomic<bool>& stopping, const std::atomic<webrtc::DecodedImageCallback*>& callback) {
        if (!codec_) return true;
        Deliver(stopping, callback);
        auto* codec = codec_->codec();
        for (unsigned i = 0; i < 8 && !stopping.load(std::memory_order_acquire); ++i) {
            AMediaCodecBufferInfo buffer{};
            const auto index = AMediaCodec_dequeueOutputBuffer(codec, &buffer, 0);
            if (index == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED ||
                index == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) continue;
            if (index == AMEDIACODEC_INFO_TRY_AGAIN_LATER) break;
            if (index < 0) return false;
            // With all leases retained, keep draining MediaCodec without
            // queueing more buffers to the full output Surface.
            const bool render = !(buffer.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG) &&
                reader_->stats().held < 3;
            const auto released = render
                ? AMediaCodec_releaseOutputBufferAtTime(codec, index, buffer.presentationTimeUs * 1000)
                : AMediaCodec_releaseOutputBuffer(codec, index, false);
            if (released != AMEDIA_OK) return false;
            if (!render) pending_.erase(buffer.presentationTimeUs);
            Deliver(stopping, callback);
        }
        return true;
    }

    bool has_pending_frames() const { return !pending_.empty(); }

    void Reset() {
        if (reader_) reader_->Retire();
        codec_.reset();
        reader_.reset();
        pending_.clear();
        size_ = {};
        logged_first_frame_ = false;
    }

private:
    struct Stamp {
        uint32_t rtp;
        int64_t ntp_ms;
        int64_t render_ms;
        std::optional<webrtc::ColorSpace> color;
    };

    bool TryStartWithReaderMode(std::pair<int, int> size, bool cpu_readable) {
        const auto [width, height] = size;
        reader_ = NativeImageReader::Create(width, height, LK_NATIVE_PATH_REMOTE_DECODE, cpu_readable);
        if (!reader_) return false;
        std::unique_ptr<AMediaFormat, decltype(&AMediaFormat_delete)> format(
            AMediaFormat_new(), AMediaFormat_delete);
        if (!format) return false;
        AMediaFormat_setString(format.get(), AMEDIAFORMAT_KEY_MIME, mime_type_.c_str());
        AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_WIDTH, width);
        AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_HEIGHT, height);
        const char* name_arg = codec_name_.empty() ? nullptr : codec_name_.c_str();
        codec_ = SurfaceVideoCodec::CreateDecoder(*format, reader_->window(), name_arg);
        if (!codec_) {
            reader_->Retire();
            reader_.reset();
            return false;
        }
        size_ = size;
        return true;
    }

    bool Start(std::pair<int, int> size) {
        Reset();
        if (TryStartWithReaderMode(size, true)) {
            __android_log_print(
                ANDROID_LOG_INFO,
                kTag,
                "Opened surface decoder mime=%s codec=%s size=%dx%d cpu_readable=1",
                mime_type_.c_str(),
                codec_name_.empty() ? "<default>" : codec_name_.c_str(),
                size.first,
                size.second);
            return true;
        }
        __android_log_print(
            ANDROID_LOG_INFO,
            kTag,
            "Retrying %s decoder %s with opaque AIMAGE_FORMAT_PRIVATE surface",
            mime_type_.c_str(),
            codec_name_.empty() ? "<default>" : codec_name_.c_str());
        if (TryStartWithReaderMode(size, false)) {
            __android_log_print(
                ANDROID_LOG_INFO,
                kTag,
                "Opened surface decoder mime=%s codec=%s size=%dx%d cpu_readable=0",
                mime_type_.c_str(),
                codec_name_.empty() ? "<default>" : codec_name_.c_str(),
                size.first,
                size.second);
            return true;
        }
        return false;
    }

    void Deliver(const std::atomic<bool>& stopping, const std::atomic<webrtc::DecodedImageCallback*>& callback) {
        auto image = reader_->AcquireLatest();
        if (!image) return;
        const auto matched = pending_.find(image->descriptor().timestamp_us);
        if (matched == pending_.end()) return;
        auto stamp = std::move(matched->second);
        pending_.erase(pending_.begin(), std::next(matched));
        auto* sink = callback.load(std::memory_order_acquire);
        if (!sink || stopping.load(std::memory_order_acquire)) return;
        if (!logged_first_frame_) {
            logged_first_frame_ = true;
            __android_log_print(
                ANDROID_LOG_INFO,
                kTag,
                "First decoded surface frame mime=%s codec=%s size=%ux%u",
                mime_type_.c_str(),
                codec_name_.empty() ? "<default>" : codec_name_.c_str(),
                image->descriptor().width,
                image->descriptor().height);
        }
        auto buffer = webrtc::make_ref_counted<AndroidImageBuffer>(std::move(image));
        auto frame = webrtc::VideoFrame::Builder().set_video_frame_buffer(buffer)
            .set_rtp_timestamp(stamp.rtp).set_ntp_time_ms(stamp.ntp_ms)
            .set_timestamp_ms(stamp.render_ms).set_color_space(stamp.color).build();
        sink->Decoded(frame);
    }

    const webrtc::VideoCodecType codec_type_;
    const std::string mime_type_;
    const std::string codec_name_;
    std::unique_ptr<NativeImageReader> reader_;
    std::unique_ptr<SurfaceVideoCodec> codec_;
    std::map<int64_t, Stamp> pending_;
    std::pair<int, int> size_{};
    int64_t sequence_ = 0;
    bool logged_first_frame_ = false;
};

class AndroidSurfaceVideoDecoder final : public webrtc::VideoDecoder {
public:
    AndroidSurfaceVideoDecoder(
            webrtc::VideoCodecType codec_type,
            std::string mime_type,
            std::string codec_name)
        : codec_type_(codec_type),
          mime_type_(std::move(mime_type)),
          codec_name_(std::move(codec_name)) {}

    ~AndroidSurfaceVideoDecoder() override { Release(); }

    bool Configure(const Settings& settings) override {
        StopWorker();
        if (settings.codec_type() != codec_type_ || !NativeImageReader::Available()) return false;
        fatal_hw_error_.store(false, std::memory_order_release);
        const auto max_res = settings.max_render_resolution();
        fallback_resolution_ = max_res.Valid()
            ? std::pair<int, int>{max_res.Width(), max_res.Height()}
            : std::pair<int, int>{0, 0};
        try {
            stopping_.store(false, std::memory_order_release);
            worker_ = std::thread([this] { Run(); });
            return true;
        } catch (...) {
            stopping_.store(true, std::memory_order_release);
            return false;
        }
    }

    int32_t RegisterDecodeCompleteCallback(webrtc::DecodedImageCallback* callback) override {
        callback_.store(callback, std::memory_order_release);
        return WEBRTC_VIDEO_CODEC_OK;
    }

    int32_t Decode(const webrtc::EncodedImage& input, int64_t render_ms) override {
        if (!input.data() || input.size() == 0 || input.size() > kMaxFrameBytes) {
            return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
        }
        if (fatal_hw_error_.load(std::memory_order_acquire)) {
            return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
        }
        if (livekit::rtc::IsMultiSpatialLayerSvcFrame(codec_type_, input)) {
            if (!fatal_hw_error_.exchange(true, std::memory_order_acq_rel)) {
                __android_log_print(
                    ANDROID_LOG_INFO,
                    kTag,
                    "Multi-spatial-layer SVC stream on surface decoder codec=%s spatial_idx=%d; triggering WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE",
                    CodecDisplayName(codec_type_).c_str(),
                    input.SpatialIndex().value_or(-1));
            }
            return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
        }
        const KeyFrameInfo kf = ParseCodecKeyFrame(codec_type_, input);
        if (kf.is_keyframe && !kf.supported_by_surface) {
            if (!fatal_hw_error_.exchange(true, std::memory_order_acq_rel)) {
                __android_log_print(
                    ANDROID_LOG_WARN,
                    kTag,
                    "Unsupported bitstream for surface decoder codec=%s bit_depth=%d size=%dx%d; triggering WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE",
                    CodecDisplayName(codec_type_).c_str(),
                    kf.bit_depth,
                    kf.width,
                    kf.height);
            }
            return WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE;
        }
        try {
            std::lock_guard lock(mutex_);
            if (stopping_.load(std::memory_order_acquire)) return WEBRTC_VIDEO_CODEC_UNINITIALIZED;
            if (queue_.size() >= kMaxQueuedInputs || input.size() > kMaxQueuedBytes - queued_bytes_) {
                std::deque<Input>{}.swap(queue_);
                queued_bytes_ = 0;
                restart_ = true;
                need_key_ = true;
            }
            if (need_key_ && input.FrameType() != webrtc::VideoFrameType::kVideoFrameKey && !kf.is_keyframe) {
                ready_.notify_one();
                return WEBRTC_VIDEO_CODEC_ERROR;
            }
            queue_.push_back({input, render_ms});
            queued_bytes_ += input.size();
            need_key_ = codec_type_ == webrtc::kVideoCodecH264 && IsSfuBlankFrame(input, kf);
            ready_.notify_one();
            return WEBRTC_VIDEO_CODEC_OK;
        } catch (...) {
            return WEBRTC_VIDEO_CODEC_ERROR;
        }
    }

    int32_t Release() override {
        StopWorker();
        callback_.store(nullptr, std::memory_order_release);
        return WEBRTC_VIDEO_CODEC_OK;
    }

    DecoderInfo GetDecoderInfo() const override {
        std::string impl = "Android MediaCodec Surface (" + CodecDisplayName(codec_type_);
        if (!codec_name_.empty()) {
            impl += ":" + codec_name_;
        }
        impl += ")";
        return {std::move(impl), true};
    }

private:
    void StopWorker() {
        {
            std::lock_guard lock(mutex_);
            stopping_.store(true, std::memory_order_release);
            std::deque<Input>{}.swap(queue_);
            queued_bytes_ = 0;
            restart_ = false;
            need_key_ = true;
        }
        ready_.notify_one();
        if (worker_.joinable()) worker_.join();
    }
    struct Input {
        webrtc::EncodedImage frame;
        int64_t render_ms;
    };

    void Run() noexcept {
        CodecSession session(codec_type_, mime_type_, codec_name_);
        auto poll_until = std::chrono::steady_clock::time_point{};
        int consecutive_failures = 0;
        for (;;) {
            std::optional<Input> input;
            bool restart;
            {
                std::unique_lock lock(mutex_);
                const auto work = [this] {
                    return stopping_.load(std::memory_order_acquire) || restart_ || !queue_.empty();
                };
                if (session.has_pending_frames() && std::chrono::steady_clock::now() < poll_until) {
                    ready_.wait_for(lock, 3ms, work);
                } else {
                    ready_.wait(lock, work);
                }
                if (stopping_.load(std::memory_order_acquire)) break;
                restart = std::exchange(restart_, false);
                if (!queue_.empty()) {
                    input = std::move(queue_.front());
                    queue_.pop_front();
                    queued_bytes_ -= input->frame.size();
                }
            }
            bool ok = false;
            bool fatal_surface = false;
            try {
                if (restart) session.Reset();
                ok = session.Drain(stopping_, callback_);
                if (ok && input && !stopping_.load(std::memory_order_acquire)) {
                    poll_until = std::chrono::steady_clock::now() + 500ms;
                    const auto status = session.Submit(
                        input->frame, input->render_ms, fallback_resolution_);
                    if (status == CodecSession::SubmitStatus::kOk) {
                        ok = true;
                    } else if (status == CodecSession::SubmitStatus::kBlankFrame) {
                        auto* sink = callback_.load(std::memory_order_acquire);
                        if (sink && !stopping_.load(std::memory_order_acquire)) {
                            auto black = webrtc::I420Buffer::Create(2, 2);
                            webrtc::I420Buffer::SetBlack(black.get());
                            auto frame = webrtc::VideoFrame::Builder().set_video_frame_buffer(black)
                                .set_rtp_timestamp(input->frame.RtpTimestamp())
                                .set_ntp_time_ms(input->frame.NtpTimeMs())
                                .set_timestamp_ms(input->render_ms).build();
                            sink->Decoded(frame);
                            __android_log_print(ANDROID_LOG_DEBUG, kTag, "Delivered SFU H264 blank frame");
                        }
                    } else if (status == CodecSession::SubmitStatus::kFatalSurfaceError) {
                        fatal_surface = true;
                        ok = false;
                    } else {
                        ok = false;
                    }
                }
                if (ok) {
                    ok = session.Drain(stopping_, callback_);
                }
            } catch (...) {
                ok = false;
            }
            if (ok) {
                consecutive_failures = 0;
                continue;
            }
            ++consecutive_failures;
            if (fatal_surface || consecutive_failures >= 2) {
                if (!fatal_hw_error_.exchange(true, std::memory_order_acq_rel)) {
                    __android_log_print(
                        ANDROID_LOG_WARN,
                        kTag,
                        "Hardware surface failure codec=%s hw=%s fatal_surface=%d failures=%d; triggering WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE",
                        CodecDisplayName(codec_type_).c_str(),
                        codec_name_.empty() ? "<default>" : codec_name_.c_str(),
                        fatal_surface ? 1 : 0,
                        consecutive_failures);
                }
            }
            session.Reset();
            std::lock_guard lock(mutex_);
            std::deque<Input>{}.swap(queue_);
            queued_bytes_ = 0;
            need_key_ = true;
        }
    }

    const webrtc::VideoCodecType codec_type_;
    const std::string mime_type_;
    const std::string codec_name_;
    std::pair<int, int> fallback_resolution_{0, 0};

    std::mutex mutex_;
    std::condition_variable ready_;
    std::deque<Input> queue_;
    std::size_t queued_bytes_ = 0;
    bool restart_ = false;
    bool need_key_ = true;
    std::atomic<bool> stopping_{true};
    std::atomic<bool> fatal_hw_error_{false};
    std::atomic<webrtc::DecodedImageCallback*> callback_{nullptr};
    std::thread worker_;
};

} // namespace

std::vector<webrtc::SdpVideoFormat> H264SurfaceFormats() {
    if (!NativeImageReader::Available()) return {};
    static constexpr const char* kProfiles[] = {
        "42e01f", // Constrained Baseline
        "42001f", // Baseline
        "4d001f", // Main
        "640c1f", // Constrained High
        "64001f"  // High
    };
    std::vector<webrtc::SdpVideoFormat> formats;
    formats.reserve(5);
    for (const char* profile : kProfiles) {
        formats.emplace_back("H264", webrtc::CodecParameterMap{
            {"profile-level-id", profile},
            {"packetization-mode", "1"},
            {"level-asymmetry-allowed", "1"}
        });
    }
    return formats;
}

std::vector<webrtc::SdpVideoFormat> H265DecoderFormats() {
    const bool has_hw = NativeImageReader::Available() && HasHardwareDecoderForMime("video/hevc");
    const bool has_sw = HasSystemSoftwareDecoderForMime("video/hevc");
    static std::atomic<bool> logged{false};
    if (!logged.exchange(true, std::memory_order_relaxed)) {
        __android_log_print(
            ANDROID_LOG_INFO,
            kTag,
            "H265DecoderFormats hw=%d sw=%d",
            has_hw ? 1 : 0,
            has_sw ? 1 : 0);
    }
    if (!has_hw && !has_sw) {
        return {};
    }
    return { webrtc::SdpVideoFormat::H265() };
}

std::unique_ptr<webrtc::VideoDecoder> CreateH264SurfaceDecoder() {
    return CreateAndroidHardwareDecoder(webrtc::kVideoCodecH264, webrtc::SdpVideoFormat("H264"));
}

std::unique_ptr<webrtc::VideoDecoder> CreateAndroidHardwareDecoder(
        webrtc::VideoCodecType codec_type, const webrtc::SdpVideoFormat& format) {
    if (!NativeImageReader::Available()) return nullptr;
    const char* mime = MimeTypeForCodec(codec_type);
    if (!mime) return nullptr;
    const std::string codec_label = CodecDisplayName(codec_type);

    if (codec_type == webrtc::kVideoCodecVP9 &&
        !IsVp9ProfileSupportedByHardwareSurface(GetParam(format.parameters, "profile-id"))) {
        __android_log_print(
            ANDROID_LOG_INFO,
            kTag,
            "CreateAndroidHardwareDecoder codec=%s skip=profile_unsupported profile-id=%s",
            codec_label.c_str(),
            GetParam(format.parameters, "profile-id").c_str());
        return nullptr;
    }
    if (codec_type == webrtc::kVideoCodecAV1 &&
        !IsAv1ProfileSupportedByHardwareSurface(GetParam(format.parameters, "profile"))) {
        __android_log_print(
            ANDROID_LOG_INFO,
            kTag,
            "CreateAndroidHardwareDecoder codec=%s skip=profile_unsupported profile=%s",
            codec_label.c_str(),
            GetParam(format.parameters, "profile").c_str());
        return nullptr;
    }
    if (codec_type == webrtc::kVideoCodecH265) {
        const std::string profile_id = GetParam(format.parameters, "profile-id");
        if (!profile_id.empty() && profile_id != "1" && profile_id != "2") {
            __android_log_print(
                ANDROID_LOG_INFO,
                kTag,
                "CreateAndroidHardwareDecoder codec=%s skip=profile_unsupported profile-id=%s",
                codec_label.c_str(),
                profile_id.c_str());
            return nullptr;
        }
    }

    auto hw_name = FindPreferredHardwareDecoder(mime);
    if (!hw_name.has_value()) {
        if (codec_type == webrtc::kVideoCodecH264) {
            __android_log_print(
                ANDROID_LOG_INFO,
                kTag,
                "CreateAndroidHardwareDecoder codec=%s selected=<default-h264>",
                codec_label.c_str());
            return std::make_unique<AndroidSurfaceVideoDecoder>(codec_type, mime, std::string{});
        }
        __android_log_print(
            ANDROID_LOG_INFO,
            kTag,
            "CreateAndroidHardwareDecoder codec=%s skip=no_hw_codec",
            codec_label.c_str());
        return nullptr;
    }
    __android_log_print(
        ANDROID_LOG_INFO,
        kTag,
        "CreateAndroidHardwareDecoder codec=%s selected=%s",
        codec_label.c_str(),
        hw_name->c_str());
    return std::make_unique<AndroidSurfaceVideoDecoder>(codec_type, mime, std::move(*hw_name));
}

std::unique_ptr<webrtc::VideoDecoder> CreateAndroidH265Decoder(
        const webrtc::Environment& env, const webrtc::SdpVideoFormat& format) {
    auto hw = CreateAndroidHardwareDecoder(webrtc::kVideoCodecH265, format);
    std::unique_ptr<webrtc::VideoDecoder> sw;
    std::optional<std::string> sw_name;
    if ((sw_name = FindPreferredSystemSoftwareDecoder("video/hevc"))) {
        sw = CreateAndroidSystemSoftwareH265Decoder(*sw_name);
    }
    if (hw && sw) {
        __android_log_print(
            ANDROID_LOG_INFO,
            kTag,
            "CreateAndroidH265Decoder mode=hw+sw_fallback sw=%s",
            sw_name->c_str());
        return webrtc::CreateVideoDecoderSoftwareFallbackWrapper(
            env, std::move(sw), std::move(hw));
    }
    if (hw) {
        __android_log_print(ANDROID_LOG_INFO, kTag, "CreateAndroidH265Decoder mode=hw_only");
        return hw;
    }
    if (sw) {
        __android_log_print(
            ANDROID_LOG_INFO,
            kTag,
            "CreateAndroidH265Decoder mode=sw_only sw=%s",
            sw_name->c_str());
        return sw;
    }
    __android_log_print(ANDROID_LOG_INFO, kTag, "CreateAndroidH265Decoder mode=none");
    return nullptr;
}

std::shared_ptr<NativeImageReader::Frame> GetAndroidImageLease(const webrtc::VideoFrame& frame) {
    const auto buffer = frame.video_frame_buffer();
    if (!buffer || buffer->type() != webrtc::VideoFrameBuffer::Type::kNative ||
        buffer->storage_representation() != kStorage) return {};
    return static_cast<AndroidImageBuffer*>(buffer.get())->lease();
}

} // namespace livekit::android
