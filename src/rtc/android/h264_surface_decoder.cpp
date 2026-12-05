// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "h264_surface_decoder.h"
#include "surface_video_codec.h"

#include "api/make_ref_counted.h"
#include "common_video/h264/h264_common.h"
#include "common_video/h264/sps_parser.h"
#include "modules/video_coding/include/video_error_codes.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <iterator>
#include <map>
#include <optional>
#include <thread>
#include <utility>

namespace livekit::android {
namespace {

using namespace std::chrono_literals;
constexpr std::size_t kMaxQueuedInputs = 12;
constexpr std::size_t kMaxFrameBytes = 4 * 1024 * 1024;
constexpr std::size_t kMaxQueuedBytes = 8 * 1024 * 1024;
constexpr std::size_t kMaxPendingTimestamps = 48;
constexpr auto kStorage = "cohavora-ahb";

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

std::optional<std::pair<int, int>> KeyFrameSize(const webrtc::EncodedImage& input) {
    const webrtc::ArrayView<const uint8_t> bytes(input.data(), input.size());
    for (const auto& nalu : webrtc::H264::FindNaluIndices(bytes)) {
        if (nalu.payload_size < 2 ||
            webrtc::H264::ParseNaluType(bytes[nalu.payload_start_offset]) != webrtc::H264::kSps) continue;
        const auto sps = webrtc::SpsParser::ParseSps(bytes.subview(nalu.payload_start_offset + 1,
                                                                  nalu.payload_size - 1));
        if (sps && sps->width > 0 && sps->width <= 4096 && sps->height > 0 && sps->height <= 4096) {
            return std::pair{static_cast<int>(sps->width), static_cast<int>(sps->height)};
        }
    }
    if (input._encodedWidth > 0 && input._encodedWidth <= 4096 &&
        input._encodedHeight > 0 && input._encodedHeight <= 4096) {
        return std::pair{static_cast<int>(input._encodedWidth), static_cast<int>(input._encodedHeight)};
    }
    return {};
}

class CodecSession {
public:
    ~CodecSession() { Reset(); }

    bool Submit(const webrtc::EncodedImage& input, int64_t render_ms) {
        if (input.FrameType() == webrtc::VideoFrameType::kVideoFrameKey) {
            if (auto size = KeyFrameSize(input); size && (!codec_ || *size != size_)) {
                if (!Start(*size)) return false;
            }
        }
        if (!codec_) return false;
        auto* codec = codec_->codec();
        const auto index = AMediaCodec_dequeueInputBuffer(codec, 10000);
        if (index < 0) return false;
        size_t capacity = 0;
        auto* data = AMediaCodec_getInputBuffer(codec, index, &capacity);
        if (!data || input.size() > capacity) return false;
        std::memcpy(data, input.data(), input.size());

        // MediaCodec's Surface timestamp is in microseconds. Use a unique
        // monotonic key and retain WebRTC's wrapped RTP timestamp separately.
        const auto now = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        const auto pts = sequence_ = std::max<int64_t>(sequence_ + 1, now);
        if (AMediaCodec_queueInputBuffer(codec, index, 0, input.size(), pts, 0) != AMEDIA_OK) return false;
        pending_.emplace(pts, Stamp{input.RtpTimestamp(), input.NtpTimeMs(), render_ms,
                                   input.ColorSpace() ? std::optional(*input.ColorSpace()) : std::nullopt});
        if (pending_.size() > kMaxPendingTimestamps) pending_.erase(pending_.begin());
        return true;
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
    }

private:
    struct Stamp {
        uint32_t rtp;
        int64_t ntp_ms;
        int64_t render_ms;
        std::optional<webrtc::ColorSpace> color;
    };

    bool Start(std::pair<int, int> size) {
        Reset();
        const auto [width, height] = size;
        reader_ = NativeImageReader::Create(width, height, LK_NATIVE_PATH_REMOTE_DECODE, true);
        if (!reader_) return false;
        std::unique_ptr<AMediaFormat, decltype(&AMediaFormat_delete)> format(AMediaFormat_new(), AMediaFormat_delete);
        if (!format) return false;
        AMediaFormat_setString(format.get(), AMEDIAFORMAT_KEY_MIME, "video/avc");
        AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_WIDTH, width);
        AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_HEIGHT, height);
        codec_ = SurfaceVideoCodec::CreateDecoder(*format, reader_->window());
        size_ = size;
        return static_cast<bool>(codec_);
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
        auto buffer = webrtc::make_ref_counted<AndroidImageBuffer>(std::move(image));
        auto frame = webrtc::VideoFrame::Builder().set_video_frame_buffer(buffer)
            .set_rtp_timestamp(stamp.rtp).set_ntp_time_ms(stamp.ntp_ms)
            .set_timestamp_ms(stamp.render_ms).set_color_space(stamp.color).build();
        sink->Decoded(frame);
    }

    std::unique_ptr<NativeImageReader> reader_;
    std::unique_ptr<SurfaceVideoCodec> codec_;
    std::map<int64_t, Stamp> pending_;
    std::pair<int, int> size_{};
    int64_t sequence_ = 0;
};

class H264SurfaceDecoder final : public webrtc::VideoDecoder {
public:
    ~H264SurfaceDecoder() override { Release(); }

    bool Configure(const Settings& settings) override {
        StopWorker();
        if (settings.codec_type() != webrtc::kVideoCodecH264 || !NativeImageReader::Available()) return false;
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
        if (!input.data() || input.size() == 0 || input.size() > kMaxFrameBytes) return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
        try {
            std::lock_guard lock(mutex_);
            if (stopping_.load(std::memory_order_acquire)) return WEBRTC_VIDEO_CODEC_UNINITIALIZED;
            if (queue_.size() >= kMaxQueuedInputs || input.size() > kMaxQueuedBytes - queued_bytes_) {
                queue_.clear();
                queued_bytes_ = 0;
                restart_ = true;
                need_key_ = true;
            }
            if (need_key_ && input.FrameType() != webrtc::VideoFrameType::kVideoFrameKey) {
                ready_.notify_one();
                return WEBRTC_VIDEO_CODEC_ERROR;
            }
            queue_.push_back({input, render_ms});
            queued_bytes_ += input.size();
            need_key_ = false;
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

    DecoderInfo GetDecoderInfo() const override { return {"Android MediaCodec Surface", true}; }

private:
    void StopWorker() {
        {
            std::lock_guard lock(mutex_);
            stopping_.store(true, std::memory_order_release);
            queue_.clear();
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
        CodecSession session;
        auto poll_until = std::chrono::steady_clock::time_point{};
        for (;;) {
            std::optional<Input> input;
            bool restart;
            {
                std::unique_lock lock(mutex_);
                const auto work = [this] { return stopping_.load(std::memory_order_acquire) || restart_ || !queue_.empty(); };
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
            try {
                if (restart) session.Reset();
                bool ok = session.Drain(stopping_, callback_);
                if (ok && input && !stopping_.load(std::memory_order_acquire)) {
                    poll_until = std::chrono::steady_clock::now() + 500ms;
                    ok = session.Submit(input->frame, input->render_ms);
                }
                if (ok && session.Drain(stopping_, callback_)) continue;
            } catch (...) {
            }
            session.Reset();
            std::lock_guard lock(mutex_);
            queue_.clear();
            queued_bytes_ = 0;
            need_key_ = true;
        }
    }

    std::mutex mutex_;
    std::condition_variable ready_;
    std::deque<Input> queue_;
    std::size_t queued_bytes_ = 0;
    bool restart_ = false;
    bool need_key_ = true;
    std::atomic<bool> stopping_{true};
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

std::unique_ptr<webrtc::VideoDecoder> CreateH264SurfaceDecoder() {
    return std::make_unique<H264SurfaceDecoder>();
}

std::shared_ptr<NativeImageReader::Frame> GetAndroidImageLease(const webrtc::VideoFrame& frame) {
    const auto buffer = frame.video_frame_buffer();
    if (!buffer || buffer->type() != webrtc::VideoFrameBuffer::Type::kNative ||
        buffer->storage_representation() != kStorage) return {};
    return static_cast<AndroidImageBuffer*>(buffer.get())->lease();
}

} // namespace livekit::android
