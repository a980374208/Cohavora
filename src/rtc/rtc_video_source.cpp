// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "rtc_video_source.h"
#include "../telemetry/session_telemetry.h"
#include "api/scoped_refptr.h"
#include "api/video/i420_buffer.h"
#include "api/video/nv12_buffer.h"
#include "api/video/video_frame.h"
#include "api/video/video_rotation.h"
#include "libyuv/convert.h"
#include "libyuv/convert_argb.h"
#include "libyuv/convert_from_argb.h"
#include "libyuv/planar_functions.h"
#include "rtc_base/time_utils.h"
#if defined(__ANDROID__)
#include "encoded_video_source.h"
#endif
#include <cstring>
#include <iostream>
#include <atomic>
#include <algorithm>
#include <cstdint>
#include <vector>

#include "telemetry/sampled_frame_trace.h"

namespace livekit {

namespace { std::atomic<std::uint64_t> live_rtc_video_sources{0}; }

std::uint64_t RtcVideoSource::LiveInstanceCount() noexcept {
    return live_rtc_video_sources.load(std::memory_order_relaxed);
}

webrtc::scoped_refptr<RtcVideoSource> RtcVideoSource::Create(std::shared_ptr<VideoSource> source, bool screencast) {
    return webrtc::make_ref_counted<RtcVideoSource>(source, screencast);
}

RtcVideoSource::RtcVideoSource(std::shared_ptr<VideoSource> source, bool screencast)
    : lk_source_(source), screencast_(screencast)
#if defined(__ANDROID__)
    , refresh_static_screen_(screencast && source &&
                             !dynamic_cast<const EncodedVideoSource*>(source.get()))
#endif
{
    if (lk_source_) {
        worker_thread_ = std::thread([this] { WorkerLoop(); });
        subscription_ = lk_source_->subscribe([this](const VideoFrame& frame, const VideoCaptureOptions& options) {
            EnqueueFrame(frame, options);
        });
    }
    live_rtc_video_sources.fetch_add(1, std::memory_order_relaxed);
}

RtcVideoSource::~RtcVideoSource() {
    if (subscription_) subscription_->disconnect();
    {
        std::lock_guard<std::mutex> lock(mailbox_mutex_);
        stopping_ = true;
        pending_frame_.reset();
    }
    mailbox_cv_.notify_one();
    if (worker_thread_.joinable()) worker_thread_.join();
    SetTelemetryProbe({});
    live_rtc_video_sources.fetch_sub(1, std::memory_order_relaxed);
}

void RtcVideoSource::SetTelemetryProbe(
    std::shared_ptr<telemetry::LocalVideoActivityProbe> probe) noexcept {
    auto previous = std::atomic_exchange_explicit(
        &telemetry_probe_, std::move(probe), std::memory_order_acq_rel);
    if (previous) previous->active.store(false, std::memory_order_release);
}

void RtcVideoSource::SetFrameMetadataObserver(FrameMetadataObserver observer) {
    std::lock_guard<std::mutex> lock(metadata_observer_mutex_);
    metadata_observer_ = std::move(observer);
}

void RtcVideoSource::SetAutoSampleTraceIntervalUs(
    std::int64_t interval_us,
    std::uint8_t token_salt) noexcept {
    if (interval_us <= 0 || token_salt == 0) {
        auto_sample_interval_us_.store(0, std::memory_order_release);
        return;
    }
    const auto prev_interval = auto_sample_interval_us_.load(std::memory_order_acquire);
    const auto prev_salt = auto_sample_salt_.load(std::memory_order_acquire);
    if (prev_interval == interval_us &&
        prev_salt == static_cast<std::uint32_t>(token_salt)) {
        return;
    }
    auto_sample_salt_.store(token_salt, std::memory_order_release);
    last_auto_sample_us_.store(0, std::memory_order_release);
    auto_sample_interval_us_.store(interval_us, std::memory_order_release);
}

VideoFrameDiagnostics RtcVideoSource::frame_diagnostics() const noexcept {
    VideoFrameDiagnostics result;
    result.source_available = static_cast<bool>(lk_source_);
    result.rtc_available = true;
    if (lk_source_) result.source_frames = lk_source_->captured_frame_count();
    result.rtc_input_frames = input_frames_.load(std::memory_order_relaxed);
    result.rtc_output_frames = output_frames_.load(std::memory_order_relaxed);
    result.rtc_dropped_frames = dropped_frames_.load(std::memory_order_relaxed);
    return result;
}

void RtcVideoSource::EnqueueFrame(const VideoFrame& frame, const VideoCaptureOptions& options) {
    input_frames_.fetch_add(1, std::memory_order_relaxed);
    if (frame.width() <= 0 || frame.height() <= 0 ||
        (!frame.hasNativeBuffer() && frame.dataSize() == 0)) {
        dropped_frames_.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    // Sample the WebRTC system clock at capture-callback arrival so worker
    // scheduling/conversion latency never skews TimestampAligner.
    const std::int64_t arrival_system_us = webrtc::TimeMicros();
    // TimeMicros can tick in whole milliseconds. Keep elapsed time off the media clock.
    const auto arrival_steady = PreprocessClock::now();
    std::optional<VideoCaptureOptions> sampled_options;
    const auto sample_interval = auto_sample_interval_us_.load(std::memory_order_relaxed);
    if (sample_interval > 0 && telemetry::sampled::recorder.Active() &&
        !(options.metadata && options.metadata->frame_id)) {
        const auto now_us = std::chrono::duration_cast<std::chrono::microseconds>(
            arrival_steady.time_since_epoch()).count();
        std::int64_t last_us = last_auto_sample_us_.load(std::memory_order_relaxed);
        while (last_us == 0 || now_us - last_us >= sample_interval) {
            if (last_auto_sample_us_.compare_exchange_weak(
                    last_us, now_us, std::memory_order_acq_rel, std::memory_order_relaxed)) {
                const std::uint32_t salt =
                    auto_sample_salt_.load(std::memory_order_acquire) & 0xFFu;
                if (salt != 0) {
                    const std::uint32_t seq =
                        (auto_sample_seq_.fetch_add(1u, std::memory_order_relaxed) % 0x00FFFFFFu) + 1u;
                    sampled_options.emplace(options);
                    if (!sampled_options->metadata) {
                        sampled_options->metadata.emplace();
                    }
                    sampled_options->metadata->frame_id = (salt << 24) | seq;
                }
                break;
            }
        }
    }
    const VideoCaptureOptions& effective_options = sampled_options ? *sampled_options : options;
    if (effective_options.metadata && effective_options.metadata->frame_id)
        telemetry::sampled::recorder.Write(telemetry::sampled::Point::Capture, *effective_options.metadata->frame_id);
    std::optional<PendingFrame> overwritten;
    {
        std::lock_guard<std::mutex> lock(mailbox_mutex_);
        if (stopping_) return;
        if (pending_frame_.has_value()) {
            if (pending_frame_->options.metadata && pending_frame_->options.metadata->frame_id &&
                telemetry::sampled::recorder.Active()) {
                telemetry::sampled::recorder.Write(
                    telemetry::sampled::Point::Drop,
                    *pending_frame_->options.metadata->frame_id,
                    static_cast<std::uint32_t>(telemetry::sampled::DropReason::CaptureOverwritten));
            }
            overwritten = std::move(pending_frame_);
            dropped_frames_.fetch_add(1, std::memory_order_relaxed);
            overwritten_frames_.fetch_add(1, std::memory_order_relaxed);
        }
        pending_frame_.emplace(PendingFrame{frame, effective_options, arrival_system_us, arrival_steady});
    }
    overwritten.reset();
    mailbox_cv_.notify_one();
}

void RtcVideoSource::WorkerLoop() {
    for (;;) {
        std::optional<PendingFrame> next;
        {
            std::unique_lock<std::mutex> lock(mailbox_mutex_);
            const auto ready = [this] {
                return stopping_ || pending_frame_.has_value();
            };
#if defined(__ANDROID__)
            if (static_screen_frame_) {
                // MediaProjection may stop delivering frames when the shared app is static.
                if (!mailbox_cv_.wait_for(lock, std::chrono::milliseconds(500), ready)) {
                    lock.unlock();
                    static_screen_frame_->set_timestamp_us(webrtc::TimeMicros());
                    static_screen_frame_->set_is_repeat_frame(true);
                    output_frames_.fetch_add(1, std::memory_order_relaxed);
                    OnFrame(*static_screen_frame_);
                    continue;
                }
            } else
#endif
            {
                mailbox_cv_.wait(lock, ready);
            }
            if (stopping_) break;
            next = std::move(pending_frame_);
            pending_frame_.reset();
        }
        if (next) {
            ProcessFrame(next->frame, next->options, next->arrival_system_us, next->arrival_steady);
        }
    }
}

void RtcVideoSource::ProcessFrame(const VideoFrame& frame, const VideoCaptureOptions& options,
                                  std::int64_t arrival_system_us, PreprocessClock::time_point arrival_steady) {
    const int width = frame.width();
    const int height = frame.height();
    if (width <= 0 || height <= 0 ||
        (!frame.hasNativeBuffer() && frame.dataSize() == 0)) {
        dropped_frames_.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    // Match the native SDK's capture-clock -> WebRTC-clock alignment. Camera
    // timestamps can be relative to a capture session and reset on restart.
    // Mixing them with a system-clock fallback makes the encoder discard every
    // subsequent frame as old after a reset or a missing capture timestamp.
    const int64_t system_timestamp_us = arrival_system_us > 0
        ? arrival_system_us : webrtc::TimeMicros();
    const int64_t capture_timestamp_us = options.timestamp_us > 0
        ? options.timestamp_us : system_timestamp_us;
    int64_t timestamp_us = timestamp_aligner_.TranslateTimestamp(
        capture_timestamp_us, system_timestamp_us);
#if defined(__ANDROID__)
    if (static_screen_frame_) {
        timestamp_us = std::max(timestamp_us, static_screen_frame_->timestamp_us() + 1'000);
    }
#endif

    int target_w = width;
    int target_h = height;
    if (!screencast_) {
        const bool landscape = width >= height;
        // Preserve ordinary-video sources through the supported 4K ceiling.
        // Smaller published layers are selected by simulcast/subscription.
        const int max_width = landscape ? 3840 : 2160;
        const int max_height = landscape ? 2160 : 3840;

        if (width > max_width || height > max_height) {
            if (static_cast<int64_t>(max_width) * height <=
                static_cast<int64_t>(max_height) * width) {
                target_w = max_width;
                target_h = static_cast<int>(
                    static_cast<int64_t>(height) * max_width / width);
            } else {
                target_h = max_height;
                target_w = static_cast<int>(
                    static_cast<int64_t>(width) * max_height / height);
            }

            // Chroma planes are most interoperable with even output dimensions.
            target_w = (std::max)(2, target_w & ~1);
            target_h = (std::max)(2, target_h & ~1);
        }
    }

    webrtc::scoped_refptr<webrtc::VideoFrameBuffer> frame_buffer;

    if (frame.hasNativeBuffer()) {
        auto native_buf = frame.videoFrameBuffer();
        if (native_buf) {
            const bool is_pre_encoded =
                native_buf->storage_representation() == "cohavora-pre-encoded";
            if (!is_pre_encoded && (target_w != width || target_h != height)) {
                frame_buffer = native_buf->Scale(target_w, target_h);
            } else {
                frame_buffer = std::move(native_buf);
            }
        }
    }

    if (!frame_buffer && frame.type() == VideoBufferType::NV12) {
        webrtc::scoped_refptr<webrtc::NV12BufferInterface> nv12_src = frame.nv12Buffer();
        if (!nv12_src) {
            auto copied = webrtc::NV12Buffer::Create(width, height);
            const auto planes = frame.planeInfos();
            if (planes.size() >= 2) {
                libyuv::NV12Copy(
                    reinterpret_cast<const uint8_t*>(planes[0].data_ptr),
                    static_cast<int>(planes[0].stride),
                    reinterpret_cast<const uint8_t*>(planes[1].data_ptr),
                    static_cast<int>(planes[1].stride),
                    copied->MutableDataY(), copied->StrideY(),
                    copied->MutableDataUV(), copied->StrideUV(),
                    width, height);
            } else {
                const uint8_t* y_src = frame.data();
                const uint8_t* uv_src = y_src + static_cast<std::size_t>(width) * height;
                const int uv_stride = ((width + 1) / 2) * 2;
                libyuv::NV12Copy(
                    y_src, width, uv_src, uv_stride,
                    copied->MutableDataY(), copied->StrideY(),
                    copied->MutableDataUV(), copied->StrideUV(),
                    width, height);
            }
            nv12_src = std::move(copied);
        }

        if (target_w != width || target_h != height) {
            auto scaled = webrtc::NV12Buffer::Create(target_w, target_h);
            scaled->CropAndScaleFrom(*nv12_src, 0, 0, width, height);
            frame_buffer = std::move(scaled);
        } else {
            frame_buffer = std::move(nv12_src);
        }
    } else if (!frame_buffer &&
               (frame.type() == VideoBufferType::I420 ||
                frame.type() == VideoBufferType::I420A ||
                frame.type() == VideoBufferType::I422 ||
                frame.type() == VideoBufferType::I444 ||
                frame.type() == VideoBufferType::I010)) {
        const auto planes = frame.planeInfos();
        if (planes.size() < 3) {
            return;
        }
        webrtc::scoped_refptr<webrtc::I420Buffer> i420_buffer =
            webrtc::I420Buffer::Create(width, height);
        int conv_rc = 0;
        if (frame.type() == VideoBufferType::I420 || frame.type() == VideoBufferType::I420A) {
            conv_rc = libyuv::I420Copy(
                reinterpret_cast<const uint8_t*>(planes[0].data_ptr),
                static_cast<int>(planes[0].stride),
                reinterpret_cast<const uint8_t*>(planes[1].data_ptr),
                static_cast<int>(planes[1].stride),
                reinterpret_cast<const uint8_t*>(planes[2].data_ptr),
                static_cast<int>(planes[2].stride),
                i420_buffer->MutableDataY(), i420_buffer->StrideY(),
                i420_buffer->MutableDataU(), i420_buffer->StrideU(),
                i420_buffer->MutableDataV(), i420_buffer->StrideV(),
                width, height);
        } else if (frame.type() == VideoBufferType::I422) {
            conv_rc = libyuv::I422ToI420(
                reinterpret_cast<const uint8_t*>(planes[0].data_ptr),
                static_cast<int>(planes[0].stride),
                reinterpret_cast<const uint8_t*>(planes[1].data_ptr),
                static_cast<int>(planes[1].stride),
                reinterpret_cast<const uint8_t*>(planes[2].data_ptr),
                static_cast<int>(planes[2].stride),
                i420_buffer->MutableDataY(), i420_buffer->StrideY(),
                i420_buffer->MutableDataU(), i420_buffer->StrideU(),
                i420_buffer->MutableDataV(), i420_buffer->StrideV(),
                width, height);
        } else if (frame.type() == VideoBufferType::I444) {
            conv_rc = libyuv::I444ToI420(
                reinterpret_cast<const uint8_t*>(planes[0].data_ptr),
                static_cast<int>(planes[0].stride),
                reinterpret_cast<const uint8_t*>(planes[1].data_ptr),
                static_cast<int>(planes[1].stride),
                reinterpret_cast<const uint8_t*>(planes[2].data_ptr),
                static_cast<int>(planes[2].stride),
                i420_buffer->MutableDataY(), i420_buffer->StrideY(),
                i420_buffer->MutableDataU(), i420_buffer->StrideU(),
                i420_buffer->MutableDataV(), i420_buffer->StrideV(),
                width, height);
        } else {
            conv_rc = libyuv::I010ToI420(
                reinterpret_cast<const uint16_t*>(planes[0].data_ptr),
                static_cast<int>(planes[0].stride / 2),
                reinterpret_cast<const uint16_t*>(planes[1].data_ptr),
                static_cast<int>(planes[1].stride / 2),
                reinterpret_cast<const uint16_t*>(planes[2].data_ptr),
                static_cast<int>(planes[2].stride / 2),
                i420_buffer->MutableDataY(), i420_buffer->StrideY(),
                i420_buffer->MutableDataU(), i420_buffer->StrideU(),
                i420_buffer->MutableDataV(), i420_buffer->StrideV(),
                width, height);
        }
        if (conv_rc != 0) {
            return;
        }

        if (target_w != width || target_h != height) {
            webrtc::scoped_refptr<webrtc::I420Buffer> scaled_buffer =
                webrtc::I420Buffer::Create(target_w, target_h);
            scaled_buffer->ScaleFrom(*i420_buffer);
            i420_buffer = std::move(scaled_buffer);
        }
        frame_buffer = std::move(i420_buffer);
    } else if (!frame_buffer) {
        const uint8_t* src = frame.data();
        if (!src) {
            return;
        }
        auto nv12_buffer = webrtc::NV12Buffer::Create(width, height);
        if (frame.type() == VideoBufferType::BGRA) {
            libyuv::ARGBToNV12(
                src, width * 4,
                nv12_buffer->MutableDataY(), nv12_buffer->StrideY(),
                nv12_buffer->MutableDataUV(), nv12_buffer->StrideUV(),
                width, height);
        } else if (frame.type() == VideoBufferType::RGBA) {
            libyuv::ABGRToNV12(
                src, width * 4,
                nv12_buffer->MutableDataY(), nv12_buffer->StrideY(),
                nv12_buffer->MutableDataUV(), nv12_buffer->StrideUV(),
                width, height);
        } else if (frame.type() == VideoBufferType::ARGB ||
                   frame.type() == VideoBufferType::ABGR ||
                   frame.type() == VideoBufferType::RGB24) {
            std::vector<uint8_t> temp_argb(static_cast<std::size_t>(width) * height * 4);
            if (frame.type() == VideoBufferType::ARGB) {
                libyuv::BGRAToARGB(src, width * 4, temp_argb.data(), width * 4, width, height);
            } else if (frame.type() == VideoBufferType::ABGR) {
                libyuv::RGBAToARGB(src, width * 4, temp_argb.data(), width * 4, width, height);
            } else {
                libyuv::RAWToARGB(src, width * 3, temp_argb.data(), width * 4, width, height);
            }
            libyuv::ARGBToNV12(
                temp_argb.data(), width * 4,
                nv12_buffer->MutableDataY(), nv12_buffer->StrideY(),
                nv12_buffer->MutableDataUV(), nv12_buffer->StrideUV(),
                width, height);
        } else {
            return;
        }

        if (target_w != width || target_h != height) {
            auto scaled = webrtc::NV12Buffer::Create(target_w, target_h);
            scaled->CropAndScaleFrom(*nv12_buffer, 0, 0, width, height);
            frame_buffer = std::move(scaled);
        } else {
            frame_buffer = std::move(nv12_buffer);
        }
    }

    webrtc::VideoRotation rtc_rotation = webrtc::kVideoRotation_0;
    if (options.rotation == VideoRotation::VIDEO_ROTATION_90) rtc_rotation = webrtc::kVideoRotation_90;
    else if (options.rotation == VideoRotation::VIDEO_ROTATION_180) rtc_rotation = webrtc::kVideoRotation_180;
    else if (options.rotation == VideoRotation::VIDEO_ROTATION_270) rtc_rotation = webrtc::kVideoRotation_270;

#if defined(__OHOS__)
    if (apply_rotation() && rtc_rotation != webrtc::kVideoRotation_0 &&
        frame_buffer && frame_buffer->type() != webrtc::VideoFrameBuffer::Type::kI420) {
        auto i420 = frame_buffer->ToI420();
        if (!i420) {
            dropped_frames_.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        frame_buffer = webrtc::I420Buffer::Rotate(*i420, rtc_rotation);
        rtc_rotation = webrtc::kVideoRotation_0;
    }
#endif

    const bool is_repeat_frame = options.is_repeat_frame || frame.isRepeatFrame();
    webrtc::VideoFrame rtc_frame = webrtc::VideoFrame::Builder()
                                       .set_video_frame_buffer(frame_buffer)
                                       .set_rotation(rtc_rotation)
                                       .set_timestamp_us(timestamp_us)
                                       .set_is_repeat_frame(is_repeat_frame)
                                       .build();

    // This counts API submissions, even when the bridge has no encoder sink.
    output_frames_.fetch_add(1, std::memory_order_relaxed);
    if (const auto probe = std::atomic_load_explicit(
            &telemetry_probe_, std::memory_order_acquire);
        probe && probe->active.load(std::memory_order_acquire)) {
        const auto injected_at = telemetry::SessionTelemetry::Clock::now();
        const auto injected_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
            injected_at.time_since_epoch()).count();
        const auto submitted_width = static_cast<std::uint32_t>(rtc_frame.width());
        const auto submitted_height = static_cast<std::uint32_t>(rtc_frame.height());
        const auto previous_width = probe->width.exchange(
            submitted_width, std::memory_order_acq_rel);
        const auto previous_height = probe->height.exchange(
            submitted_height, std::memory_order_acq_rel);
        if (previous_width != 0 && previous_height != 0 &&
            (previous_width != submitted_width ||
             previous_height != submitted_height)) {
            probe->format_changes.fetch_add(1, std::memory_order_relaxed);
        }
        if (options.timestamp_us > 0) {
            const auto previous_timestamp = probe->capture_timestamp_us.exchange(
                options.timestamp_us, std::memory_order_acq_rel);
            if (previous_timestamp > 0 && options.timestamp_us < previous_timestamp) {
                probe->clock_resets.fetch_add(1, std::memory_order_relaxed);
            }
        }
        probe->last_frame_ns.store(injected_ns, std::memory_order_release);
        probe->frame_count.fetch_add(1, std::memory_order_relaxed);
        auto unset = std::int64_t{0};
        if (probe->first_injected_ns.compare_exchange_strong(
                unset, injected_ns, std::memory_order_acq_rel)) {
            bool not_submitted = false;
            if (probe->first_event_submitted.compare_exchange_strong(
                    not_submitted, true, std::memory_order_acq_rel)) {
                if (const auto owner = probe->telemetry.lock()) {
                    owner->RecordLocalVideoFrameInjected(
                        probe->series_key,
                        probe->room_generation,
                        probe->publication_epoch,
                        injected_at);
                }
            }
        }
    }
    if (options.metadata.has_value() && !options.metadata->empty()) {
        FrameMetadataObserver observer;
        {
            std::lock_guard<std::mutex> lock(metadata_observer_mutex_);
            observer = metadata_observer_;
        }
        if (observer) {
            observer(timestamp_us, *options.metadata);
        }
    }
    capture_preprocess_.Add(std::chrono::duration_cast<std::chrono::microseconds>(
        PreprocessClock::now() - arrival_steady));
#if defined(__ANDROID__)
    if (refresh_static_screen_) static_screen_frame_ = rtc_frame;
#endif
    if (options.metadata && options.metadata->frame_id && telemetry::sampled::recorder.Active()) {
        telemetry::sampled::recorder.MarkSendSampled(timestamp_us);
        telemetry::sampled::recorder.Write(telemetry::sampled::Point::Ready, *options.metadata->frame_id);
    }
    OnFrame(rtc_frame);
}

} // namespace livekit
