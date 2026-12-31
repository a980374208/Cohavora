// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <optional>
#include <vector>
#include <functional>
#include <mutex>
#include <atomic>
#include <memory>
#include <utility>
#include "video_frame.h"

namespace livekit {

enum class VideoRotation {
    VIDEO_ROTATION_0 = 0,
    VIDEO_ROTATION_90 = 90,
    VIDEO_ROTATION_180 = 180,
    VIDEO_ROTATION_270 = 270,
};

struct VideoFrameMetadata {
    static constexpr std::size_t kMaxUserDataBytes = 232;
    std::optional<std::uint64_t> user_timestamp_us;
    std::optional<std::uint32_t> frame_id;
    std::optional<std::vector<std::uint8_t>> user_data;

    bool empty() const noexcept {
        return !user_timestamp_us.has_value() &&
               !frame_id.has_value() &&
               (!user_data.has_value() || user_data->empty());
    }
    bool operator==(const VideoFrameMetadata&) const = default;
};

struct FrameMetadataFeatures {
    bool user_timestamp = false;
    bool frame_id = false;
    bool user_data = false;

    bool any() const noexcept { return user_timestamp || frame_id || user_data; }
    bool operator==(const FrameMetadataFeatures&) const = default;
};

struct VideoCaptureOptions {
    std::int64_t timestamp_us = 0;
    VideoRotation rotation = VideoRotation::VIDEO_ROTATION_0;
    std::optional<VideoFrameMetadata> metadata;
    bool is_repeat_frame = false;
};

// Counters describe frame delivery at the capture/RTC API boundary, not encoder
// consumption. source_frames belongs to the shared VideoSource; RTC counters
// belong to one bridge and can therefore start later than the source counter.
// A concurrent snapshot may include a frame still being processed.
struct VideoFrameDiagnostics {
    bool source_available = false;
    bool rtc_available = false;
    std::uint64_t source_frames = 0;
    std::uint64_t rtc_input_frames = 0;
    std::uint64_t rtc_output_frames = 0;
    std::uint64_t rtc_dropped_frames = 0;
};

class IVideoFrameInterceptor {
public:
    virtual ~IVideoFrameInterceptor() = default;

    // Called on VideoSource::captureFrame before sink/subscription fanout.
    // Return true and populate out_frame/out_options when transforming the frame;
    // return false to pass through the original unedited frame.
    virtual bool InterceptFrame(const VideoFrame& in_frame,
                                const VideoCaptureOptions& in_options,
                                VideoFrame& out_frame,
                                VideoCaptureOptions& out_options) = 0;

    // Invoked on stop/detach so interceptors release all staging pixel buffers via swap().
    virtual void OnSourceStopped() noexcept {}

    // Invoked when the owning session or Room requires pre-encryption plugin admission.
    virtual void OnE2eeRequiredChanged(bool required) noexcept { (void)required; }
};

class VideoSource {
public:
    using FrameSink = std::function<void(const VideoFrame&, const VideoCaptureOptions&)>;
    class Subscription {
    public:
        explicit Subscription(FrameSink sink);
        Subscription(const Subscription&) = delete;
        Subscription& operator=(const Subscription&) = delete;
        ~Subscription() { disconnect(); }
        void disconnect();
    private:
        friend class VideoSource;
        struct State {
            explicit State(FrameSink sink) : sink(std::move(sink)) {}
            void deliver(const VideoFrame& frame, const VideoCaptureOptions& options);
            std::recursive_mutex mutex;
            FrameSink sink;
        };
        std::shared_ptr<State> state_;
    };
    VideoSource(int width, int height);
    virtual ~VideoSource();

    VideoSource(const VideoSource&) = delete;
    VideoSource& operator=(const VideoSource&) = delete;

    std::pair<int, int> dimensions() const noexcept {
        const auto value = dimensions_.load(std::memory_order_acquire);
        return {int(value >> 32), int(value & 0xffffffff)};
    }
    int width() const noexcept { return dimensions().first; }
    int height() const noexcept { return dimensions().second; }
    std::uint64_t captured_frame_count() const noexcept {
        return captured_frame_count_.load(std::memory_order_relaxed);
    }

    void captureFrame(const VideoFrame& frame, const VideoCaptureOptions& options);
    void captureFrame(const VideoFrame& frame, std::int64_t timestamp_us = 0,
                      VideoRotation rotation = VideoRotation::VIDEO_ROTATION_0);

    void SetFrameInterceptor(std::shared_ptr<IVideoFrameInterceptor> interceptor);
    // Immediately blocks new frames from entering the interceptor without waiting on UI thread.
    void DisableFrameInterceptor() noexcept {
        has_interceptor_.store(false);
    }
    bool HasInFlightInterceptor() const noexcept {
        return interceptor_in_flight_.load() != 0u;
    }
    void ClearFrameInterceptor();
    void SwapOnStop() noexcept;
    bool HasFrameInterceptor() const noexcept {
        return has_interceptor_.load(std::memory_order_acquire);
    }

    void SetE2eeRequired(bool required) noexcept;
    bool IsE2eeRequired() const noexcept {
        return e2ee_required_.load(std::memory_order_acquire);
    }

    void addSink(FrameSink sink);
    // Destruction/disconnect waits for in-flight delivery. The source holds
    // only a weak subscription, so it cannot keep a retired consumer alive.
    std::shared_ptr<Subscription> subscribe(FrameSink sink);

private:
    friend class CameraCaptureProfile;
    friend class EncodedVideoSource;
    bool CaptureAndDeliver(const VideoFrame& frame, const VideoCaptureOptions& options,
                           bool preserve_access_unit);

    std::atomic<std::uint64_t> dimensions_{0};
    std::atomic<std::uint64_t> captured_frame_count_{0};
    std::atomic<bool> has_interceptor_{false};
    std::atomic<std::uint32_t> interceptor_in_flight_{0};
    std::atomic<bool> e2ee_required_{false};
    mutable std::mutex interceptor_write_mutex_;
    struct InterceptorBinding;
    std::shared_ptr<InterceptorBinding> interceptor_owner_;
    mutable std::mutex sink_mutex_;
    std::vector<FrameSink> sinks_;
    std::vector<std::weak_ptr<Subscription::State>> subscriptions_;
    std::vector<std::uint8_t> staging_buffer_;
};

} // namespace livekit
