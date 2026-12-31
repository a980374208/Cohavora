// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include "media/base/adapted_video_track_source.h"
#include "api/video/video_frame.h"
#include "api/video/i420_buffer.h"
#include "rtc_base/ref_counted_object.h"
#include "rtc_base/timestamp_aligner.h"
#include "video_source.h"
#include "telemetry/pipeline_latency.h"

namespace livekit {

namespace telemetry { struct LocalVideoActivityProbe; }

class RtcVideoSource : public webrtc::AdaptedVideoTrackSource {
public:
    static webrtc::scoped_refptr<RtcVideoSource> Create(std::shared_ptr<VideoSource> source, bool screencast = false);

    explicit RtcVideoSource(std::shared_ptr<VideoSource> source, bool screencast = false);
    ~RtcVideoSource() override;
    static std::uint64_t LiveInstanceCount() noexcept;

    // webrtc::MediaSourceInterface impl
    SourceState state() const override { return kLive; }
    bool remote() const override { return false; }
    bool is_screencast() const override { return screencast_; }
    std::optional<bool> needs_denoising() const override { return false; }

    auto TakeCapturePreprocess() noexcept { return capture_preprocess_.Take(); }
    std::uint64_t CaptureOverwrittenFrames() const noexcept {
        return overwritten_frames_.load(std::memory_order_relaxed);
    }
    VideoFrameDiagnostics frame_diagnostics() const noexcept;
    void SetTelemetryProbe(
        std::shared_ptr<telemetry::LocalVideoActivityProbe> probe) noexcept;
    using FrameMetadataObserver = std::function<void(int64_t, const VideoFrameMetadata&)>;
    void SetFrameMetadataObserver(FrameMetadataObserver observer);
    // Configures low-rate automatic frame_id injection for ordinary-meeting sampled
    // tracing. Passing interval_us <= 0 disables injection (single atomic load).
    void SetAutoSampleTraceIntervalUs(std::int64_t interval_us, std::uint8_t token_salt = 0) noexcept;

private:
    using PreprocessClock = std::chrono::steady_clock;
    struct PendingFrame {
        VideoFrame frame;
        VideoCaptureOptions options;
        std::int64_t arrival_system_us = 0;
        PreprocessClock::time_point arrival_steady;
        std::size_t encoded_bytes = 0;
        // Automatic samples carry their configuration through conversion.
        // Caller IDs are independent of that configuration but still scoped
        // to the recorder that was active when capture began.
        std::uint64_t sample_revision = 0;
        std::uint64_t recorder_epoch = 0;
    };

    void EnqueueFrame(const VideoFrame& frame, const VideoCaptureOptions& options);
    void WorkerLoop();
    void ProcessFrame(PendingFrame& pending, std::int64_t timestamp_us);
    std::uint32_t ClaimAutoSampleLocked(std::int64_t arrival_us, std::uint64_t revision,
                                        std::uint64_t epoch) noexcept;

    std::shared_ptr<VideoSource> lk_source_;
    const bool screencast_;
#if defined(__ANDROID__)
    const bool refresh_static_screen_;
    // Owned by the capture worker and released when its RTC source is retired.
    std::optional<webrtc::VideoFrame> static_screen_frame_;
#endif
    telemetry::PipelineFrameWindow capture_preprocess_;
    // Accessed exclusively on worker_thread_ after WorkerLoop starts.
    webrtc::TimestampAligner timestamp_aligner_;
    std::atomic<std::uint64_t> input_frames_{0};
    std::atomic<std::uint64_t> output_frames_{0};
    std::atomic<std::uint64_t> dropped_frames_{0};
    std::atomic<std::uint64_t> overwritten_frames_{0};
    std::atomic<std::int64_t> auto_sample_interval_us_{0};
    std::atomic<std::uint64_t> auto_sample_revision_{0};
    std::atomic<std::uint64_t> last_auto_sample_epoch_{0};
    std::atomic<std::int64_t> last_auto_sample_us_{0};
    std::atomic<std::uint32_t> auto_sample_salt_{0};
    std::atomic<std::uint32_t> auto_sample_seq_{0};
    std::shared_ptr<telemetry::LocalVideoActivityProbe> telemetry_probe_;
    mutable std::mutex metadata_observer_mutex_;
    FrameMetadataObserver metadata_observer_;
    std::mutex mailbox_mutex_;
    std::condition_variable mailbox_cv_;
    std::optional<PendingFrame> pending_frame_;
    struct EncodedMailbox;
    std::unique_ptr<EncodedMailbox> encoded_;
    bool stopping_ = false;
    std::thread worker_thread_;
    std::shared_ptr<VideoSource::Subscription> subscription_;
};

} // namespace livekit
