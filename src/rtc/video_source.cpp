// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "video_source.h"
#include "core/detail/bounded_idle_worker_pool.h"
#include "telemetry/perf_probe_control.h"
#include "telemetry/thread_role_metrics.h"
#include <algorithm>
#include <thread>
#if defined(COHAVORA_LIVE_RESOURCE_DIAGNOSTICS)
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#endif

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

#if defined(COHAVORA_LIVE_RESOURCE_DIAGNOSTICS)
struct AutomationTestCameraEnvConfig {
    bool enabled = false;
    std::string path_str;
    std::filesystem::path file_path;
};

bool HasNonEmptyEnv(const char* name) noexcept {
    const char* val = std::getenv(name);
    return val != nullptr && val[0] != '\0';
}

bool IsTruthyEnv(const char* name) noexcept {
    const char* val = std::getenv(name);
    if (!val || val[0] == '\0') {
        return false;
    }
    return std::strcmp(val, "1") == 0 ||
           std::strcmp(val, "true") == 0 ||
           std::strcmp(val, "TRUE") == 0 ||
           std::strcmp(val, "yes") == 0;
}

const AutomationTestCameraEnvConfig& GetAutomationTestCameraEnvConfig() {
    static const AutomationTestCameraEnvConfig config = [] {
        AutomationTestCameraEnvConfig cfg;
        const bool automation_or_test_active =
            HasNonEmptyEnv("COHAVORA_AUTOMATION_WS_PORT") ||
            HasNonEmptyEnv("COHAVORA_AUTOMATION_WS_READY_FILE") ||
            HasNonEmptyEnv("LIVEKIT_UIA_RUN_ID") ||
            IsTruthyEnv("COHAVORA_TEST_CAMERA_OVERRIDE") ||
            IsTruthyEnv("COHAVORA_ENABLE_TEST_CAMERA_OVERRIDE");
        if (!automation_or_test_active) {
            return cfg;
        }
        const char* env_path = std::getenv("COHAVORA_TEST_CAMERA_I420_PATH");
        if (!env_path || env_path[0] == '\0') {
            return cfg;
        }
        cfg.enabled = true;
        cfg.path_str = env_path;
        cfg.file_path = std::filesystem::path(cfg.path_str);
        return cfg;
    }();
    return config;
}

struct AutomationTestCameraCache {
    std::mutex mutex;
    std::string cached_path;
    std::uintmax_t cached_size = 0;
    std::filesystem::file_time_type cached_mtime{};
    VideoFrame cached_frame;
    bool cached_valid = false;
    bool has_stat_check = false;
    std::chrono::steady_clock::time_point last_stat_check{};
};

std::atomic<bool> g_test_camera_cache_active{false};

AutomationTestCameraCache& GetAutomationTestCameraCache() noexcept {
    static AutomationTestCameraCache cache;
    return cache;
}

void ReleaseAutomationTestCameraCache() noexcept {
    if (!g_test_camera_cache_active.load(std::memory_order_acquire)) {
        return;
    }
    VideoFrame released_frame;
    {
        auto& cache = GetAutomationTestCameraCache();
        std::lock_guard<std::mutex> lock(cache.mutex);
        std::string{}.swap(cache.cached_path);
        cache.cached_size = 0;
        cache.cached_mtime = {};
        std::swap(cache.cached_frame, released_frame);
        cache.cached_valid = false;
        cache.has_stat_check = false;
        cache.last_stat_check = {};
        g_test_camera_cache_active.store(false, std::memory_order_release);
    }
}

bool TryGetAutomationTestCameraFrame(VideoFrame& out_frame) {
    const auto& env = GetAutomationTestCameraEnvConfig();
    if (!env.enabled) {
        return false;
    }

    constexpr auto kStatThrottleInterval = std::chrono::milliseconds(500);
    auto& cache = GetAutomationTestCameraCache();
    VideoFrame retired_frame;
    {
        std::lock_guard<std::mutex> lock(cache.mutex);
        g_test_camera_cache_active.store(true, std::memory_order_release);
        const auto now = std::chrono::steady_clock::now();
        if (cache.has_stat_check && (now - cache.last_stat_check) < kStatThrottleInterval) {
            if (cache.cached_valid) {
                out_frame = cache.cached_frame;
                return true;
            }
            return false;
        }
        cache.last_stat_check = now;
        cache.has_stat_check = true;

        std::error_code ec;
        if (!std::filesystem::is_regular_file(env.file_path, ec) || ec) {
            std::swap(cache.cached_frame, retired_frame);
            cache.cached_valid = false;
            return false;
        }
        const std::uintmax_t fsize = std::filesystem::file_size(env.file_path, ec);
        if (ec || fsize <= 12u || fsize > 64u * 1024u * 1024u) {
            std::swap(cache.cached_frame, retired_frame);
            cache.cached_valid = false;
            return false;
        }
        const auto mtime = std::filesystem::last_write_time(env.file_path, ec);
        if (ec) {
            std::swap(cache.cached_frame, retired_frame);
            cache.cached_valid = false;
            return false;
        }

        if (cache.cached_valid && cache.cached_path == env.path_str &&
            cache.cached_size == fsize && cache.cached_mtime == mtime) {
            out_frame = cache.cached_frame;
            return true;
        }

        std::ifstream ifs(env.file_path, std::ios::binary);
        if (!ifs.is_open()) {
            return false;
        }
        char header[12]{};
        if (!ifs.read(header, sizeof(header))) {
            return false;
        }
        if (std::memcmp(header, "CHVF", 4) != 0) {
            return false;
        }
        std::uint32_t w = 0;
        std::uint32_t h = 0;
        std::memcpy(&w, header + 4, sizeof(w));
        std::memcpy(&h, header + 8, sizeof(h));
        if (w < 16u || h < 16u || w > 4096u || h > 4096u || (w % 2u) != 0u || (h % 2u) != 0u) {
            return false;
        }
        const std::uintmax_t payload_size =
            static_cast<std::uintmax_t>(w) * static_cast<std::uintmax_t>(h) * 3u / 2u;
        if (fsize != 12u + payload_size) {
            return false;
        }
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(payload_size));
        if (!ifs.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(payload_size))) {
            std::vector<std::uint8_t>{}.swap(bytes);
            return false;
        }

        VideoFrame next_frame(
            static_cast<int>(w), static_cast<int>(h), VideoBufferType::I420, std::move(bytes));
        cache.cached_path = env.path_str;
        cache.cached_size = fsize;
        cache.cached_mtime = mtime;
        std::swap(cache.cached_frame, retired_frame);
        cache.cached_frame = std::move(next_frame);
        cache.cached_valid = true;
        out_frame = cache.cached_frame;
        return true;
    }
}
#endif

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
#if defined(COHAVORA_LIVE_RESOURCE_DIAGNOSTICS)
    ReleaseAutomationTestCameraCache();
#endif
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
    {
        std::lock_guard lock(interceptor_write_mutex_);
        std::vector<std::uint8_t>{}.swap(staging_buffer_);
    }
#if defined(COHAVORA_LIVE_RESOURCE_DIAGNOSTICS)
    ReleaseAutomationTestCameraCache();
#endif
}

void VideoSource::captureFrame(const VideoFrame& frame, const VideoCaptureOptions& options) {
    CaptureAndDeliver(frame, options, false);
}

bool VideoSource::CaptureAndDeliver(const VideoFrame& frame, const VideoCaptureOptions& options,
                                    bool preserve_access_unit) {
    if (telemetry::PerfProbeControl::Global().enabled()) {
        telemetry::EnsureCurrentThreadRoleRegistered(telemetry::ThreadRole::Capture);
    }
    if (frame.width() > 0 && frame.height() > 0 && frame.dataSize() > 0) {
        captured_frame_count_.fetch_add(1, std::memory_order_relaxed);
    }

    const VideoFrame* input_frame = &frame;
    const VideoCaptureOptions* input_options = &options;
#if defined(COHAVORA_LIVE_RESOURCE_DIAGNOSTICS)
    VideoFrame override_frame;
    VideoCaptureOptions override_options;
    if (frame.width() > 0 && frame.height() > 0 && TryGetAutomationTestCameraFrame(override_frame)) {
        override_options = options;
        override_options.rotation = VideoRotation::VIDEO_ROTATION_0;
        input_frame = &override_frame;
        input_options = &override_options;
    }
#endif

    VideoFrame intercepted_frame;
    VideoCaptureOptions intercepted_options = *input_options;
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
                *input_frame, *input_options, intercepted_frame, intercepted_options);
        }
    }

    const VideoFrame& effective_frame = use_intercepted ? intercepted_frame : *input_frame;
    const VideoCaptureOptions& effective_options = use_intercepted ? intercepted_options : *input_options;

    // A pixel interceptor cannot replace a compressed access unit. Do not
    // silently publish either the original or a different reference chain.
    if (preserve_access_unit &&
        (effective_frame.videoFrameBuffer().get() != frame.videoFrameBuffer().get() ||
         (effective_options.metadata && effective_options.metadata->user_data &&
          effective_options.metadata->user_data->size() > VideoFrameMetadata::kMaxUserDataBytes)))
        return false;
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
    return true;
}

void VideoSource::captureFrame(const VideoFrame& frame, std::int64_t timestamp_us, VideoRotation rotation) {
    VideoCaptureOptions options;
    options.timestamp_us = timestamp_us;
    options.rotation = rotation;
    captureFrame(frame, options);
}

} // namespace livekit
