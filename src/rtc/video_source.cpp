// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "video_source.h"
#include "core/detail/bounded_idle_worker_pool.h"
#include <algorithm>
#include <thread>

namespace livekit {

namespace {

struct InterceptorInFlightGuard final {
    std::atomic<std::uint32_t>& counter;
    explicit InterceptorInFlightGuard(std::atomic<std::uint32_t>& c) noexcept : counter(c) {
        counter.fetch_add(1u);
    }
    ~InterceptorInFlightGuard() {
        counter.fetch_sub(1u, std::memory_order_release);
    }
    InterceptorInFlightGuard(const InterceptorInFlightGuard&) = delete;
    InterceptorInFlightGuard& operator=(const InterceptorInFlightGuard&) = delete;
};

} // namespace

// One binding per attachment. A capture holds this lease through the last
// copy from the interceptor, even if the source is detached inside its callback.
struct VideoSource::InterceptorBinding final {
    explicit InterceptorBinding(std::shared_ptr<IVideoFrameInterceptor> value)
        : interceptor(std::move(value)) {}

    std::shared_ptr<IVideoFrameInterceptor> interceptor;
    bool deferred = false;

    ~InterceptorBinding() {
        if (deferred) {
            // The last lease can be released on a capture thread. Never join
            // an inference worker or wait for a GPU there.
            // If posting fails, destruction of the task still sends the
            // notification exactly once, outside the source lock.
            struct StopTask {
                std::shared_ptr<IVideoFrameInterceptor> owner;
                explicit StopTask(std::shared_ptr<IVideoFrameInterceptor> value) : owner(std::move(value)) {}
                StopTask(StopTask&&) = default;
                ~StopTask() { if (owner) owner->OnSourceStopped(); }
                void operator()() { owner->OnSourceStopped(); owner.reset(); }
            };
            StopTask task(std::move(interceptor));
            try {
                static detail::BoundedIdleWorkerPool cleanup(1);
                cleanup.Post(std::move(task));
            } catch (...) {}
        } else {
            interceptor->OnSourceStopped();
        }
    }
};

VideoSource::VideoSource(int width, int height)
    : dimensions_((uint64_t(uint32_t(std::max(0, width))) << 32) | uint32_t(std::max(0, height))) {}

VideoSource::~VideoSource() {
    ClearFrameInterceptor();
    std::vector<std::uint8_t>{}.swap(staging_buffer_);
}

VideoSource::Subscription::Subscription(FrameSink sink) : state_(std::make_shared<State>(std::move(sink))) {}

void VideoSource::Subscription::disconnect() {
    std::lock_guard lock(state_->mutex);
    state_->sink = {};
}

void VideoSource::Subscription::State::deliver(const VideoFrame& frame, const VideoCaptureOptions& options) {
    std::lock_guard lock(mutex);
    // Copy permits a consumer to disconnect itself synchronously.
    auto callback = sink;
    if (callback) callback(frame, options);
}

std::shared_ptr<VideoSource::Subscription> VideoSource::subscribe(FrameSink sink) {
    auto subscription = std::make_shared<Subscription>(std::move(sink));
    std::lock_guard lock(sink_mutex_);
    std::erase_if(subscriptions_, [](const auto& value) { return value.expired(); });
    subscriptions_.push_back(subscription->state_);
    return subscription;
}

void VideoSource::addSink(FrameSink sink) {
    std::lock_guard<std::mutex> lock(sink_mutex_);
    if (sink) {
        sinks_.push_back(sink);
    }
}

void VideoSource::SetFrameInterceptor(std::shared_ptr<IVideoFrameInterceptor> interceptor) {
    std::shared_ptr<InterceptorBinding> previous;
    {
        std::lock_guard lock(interceptor_write_mutex_);
        if (!interceptor_owner_ || interceptor_owner_->interceptor != interceptor) {
            auto next = interceptor ? std::make_shared<InterceptorBinding>(std::move(interceptor)) : nullptr;
            previous = std::exchange(interceptor_owner_, std::move(next));
            if (previous) previous->deferred = previous.use_count() > 1;
        }
        if (interceptor_owner_ && e2ee_required_.load(std::memory_order_acquire)) {
            interceptor_owner_->interceptor->OnE2eeRequiredChanged(true);
        }
        has_interceptor_.store(bool(interceptor_owner_), std::memory_order_release);
    }
    // Release outside the admission lock. Stop callbacks may re-enter the source.
}

void VideoSource::SetE2eeRequired(bool required) noexcept {
    e2ee_required_.store(required, std::memory_order_release);
    std::shared_ptr<InterceptorBinding> current;
    {
        std::lock_guard<std::mutex> lock(interceptor_write_mutex_);
        current = interceptor_owner_;
    }
    if (current) {
        current->interceptor->OnE2eeRequiredChanged(required);
    }
}

void VideoSource::ClearFrameInterceptor() {
    SetFrameInterceptor(nullptr);
}

void VideoSource::SwapOnStop() noexcept {
    ClearFrameInterceptor();
    std::lock_guard lock(interceptor_write_mutex_);
    std::vector<std::uint8_t>{}.swap(staging_buffer_);
}

void VideoSource::captureFrame(const VideoFrame& frame, const VideoCaptureOptions& options) {
    if (frame.width() > 0 && frame.height() > 0 && frame.dataSize() > 0) {
        captured_frame_count_.fetch_add(1, std::memory_order_relaxed);
    }

    VideoFrame intercepted_frame;
    VideoCaptureOptions intercepted_options = options;
    bool use_intercepted = false;

    if (has_interceptor_.load(std::memory_order_acquire)) {
        // Publish in-flight before the second admission check: Disable must
        // see either a rejected frame or an outstanding capture.
        InterceptorInFlightGuard guard(interceptor_in_flight_);
        std::shared_ptr<InterceptorBinding> binding;
        {
            std::lock_guard lock(interceptor_write_mutex_);
            if (has_interceptor_.load()) {
                binding = interceptor_owner_;
            }
        }
        if (binding) {
            use_intercepted = binding->interceptor->InterceptFrame(
                frame, options, intercepted_frame, intercepted_options);
        }
    }

    const VideoFrame& effective_frame = use_intercepted ? intercepted_frame : frame;
    const VideoCaptureOptions& effective_options = use_intercepted ? intercepted_options : options;

    if (effective_frame.width() > 0 && effective_frame.height() > 0) {
        dimensions_.store((uint64_t(uint32_t(effective_frame.width())) << 32) |
                              uint32_t(effective_frame.height()),
                          std::memory_order_release);
    }

    std::vector<FrameSink> sinks_copy;
    std::vector<std::shared_ptr<Subscription::State>> subscriptions;
    {
        std::lock_guard<std::mutex> lock(sink_mutex_);
        sinks_copy = sinks_;
        for (auto& weak : subscriptions_) {
            if (auto subscription = weak.lock()) subscriptions.push_back(std::move(subscription));
        }
    }

    for (const auto& sink : sinks_copy) {
        sink(effective_frame, effective_options);
    }
    for (const auto& subscription : subscriptions) {
        subscription->deliver(effective_frame, effective_options);
    }
}

void VideoSource::captureFrame(const VideoFrame& frame, std::int64_t timestamp_us, VideoRotation rotation) {
    VideoCaptureOptions options;
    options.timestamp_us = timestamp_us;
    options.rotation = rotation;
    captureFrame(frame, options);
}

} // namespace livekit
