// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <memory>
#include <string>
#include <functional>
#include <optional>
#include <vector>
#include <mutex>
#include <atomic>
#include <chrono>
#include <thread>
#include "camera_types.h"
#ifdef _WIN32
#include "dshow_capture.h"
#endif
#include "video_source.h"

class CameraOwnerInspectionAccess;

namespace livekit {

enum class CameraSwitchState {
    Idle = 0,
    Probing,
    Committed,
    Aborted
};

enum class CameraStartResult {
    Ready = 0,
    FactoryFailed,
    InitFailed,
    StartFailed,
    FirstFrameTimeout,
    Cancelled
};

struct CameraResolution {
    int width = 0;
    int height = 0;
    int max_fps = 0;

    bool operator==(const CameraResolution&) const = default;
};

struct CameraStartStageTimingsUs {
    uint64_t retire_previous_us = 0;
    uint64_t factory_us = 0;
    uint64_t init_us = 0;
    uint64_t start_us = 0;
    uint64_t first_frame_wait_us = 0;
    uint64_t commit_us = 0;
    uint64_t total_us = 0;
    CameraStartResult result = CameraStartResult::InitFailed;
};

// Abstract capturer interface for testing and multi-backend extensibility
class ICameraCapturer {
public:
    virtual ~ICameraCapturer() = default;
    virtual bool Init(const CameraCaptureConfig& config, std::shared_ptr<VideoSource> video_source) = 0;
    virtual bool Start() = 0;
    virtual void Stop() = 0;
    virtual bool IsRunning() const noexcept = 0;
    virtual CameraCaptureConfig GetConfig() const = 0;
    virtual std::string GetDevicePath() const = 0;
};

#ifdef _WIN32
// Windows capture adapter; no Windows types enter the shared camera API.
class DShowCameraCapturer : public ICameraCapturer {
public:
    explicit DShowCameraCapturer(std::shared_ptr<DShowVideoCapture> capture = nullptr);
    ~DShowCameraCapturer() override;

    bool Init(const CameraCaptureConfig& config, std::shared_ptr<VideoSource> video_source) override;
    bool Start() override;
    void Stop() override;
    bool IsRunning() const noexcept override;
    CameraCaptureConfig GetConfig() const override;
    std::string GetDevicePath() const override;

private:
    std::shared_ptr<DShowVideoCapture> capture_;
};

#endif

std::shared_ptr<ICameraCapturer> CreatePlatformCameraCapturer();

using CapturerFactory = std::function<std::shared_ptr<ICameraCapturer>()>;

class CameraSourceManager : public std::enable_shared_from_this<CameraSourceManager> {
public:
    using SwitchCallback = std::function<void(bool success, const std::string& error_message)>;

    static std::shared_ptr<CameraSourceManager> Create(
        std::shared_ptr<VideoSource> output_source = nullptr,
        CapturerFactory factory = nullptr);

    CameraSourceManager(std::shared_ptr<VideoSource> output_source, CapturerFactory factory);
    ~CameraSourceManager();

    CameraSourceManager(const CameraSourceManager&) = delete;
    CameraSourceManager& operator=(const CameraSourceManager&) = delete;

    void SetOutputSource(std::shared_ptr<VideoSource> output_source);
    std::shared_ptr<VideoSource> GetOutputSource() const;

    // Start initial capture device
    bool Start(const CameraCaptureConfig& config);

    // Only call from a media/preparation worker: graph startup alone does not
    // establish camera readiness. A valid frame must arrive before the deadline.
    CameraStartResult StartAndWaitForFirstFrame(const CameraCaptureConfig& config,
                                              int timeout_ms = 3000);

    // Stop all current capturers
    void Stop();

    // Active status queries
    bool IsRunning() const;
    std::string GetActiveDevicePath() const;
    CameraCaptureConfig GetActiveConfig() const;
    CameraSwitchState GetSwitchState() const;
    CameraStartStageTimingsUs GetLastStartTimingsUs() const;

    // Return user-selectable resolutions for the device; matching dimensions are merged keeping the highest FPS.
    static std::vector<CameraResolution> GetSupportedResolutions(
        const std::string& device_path);
    // Reuse a device snapshot without enumerating hardware again.
    static std::vector<CameraResolution> GetSupportedResolutions(
        const CameraDeviceInfo& device);

    // Select the highest profile if max capability is below 1080p, otherwise select the profile closest to 1080p.
    static std::optional<CameraResolution> SelectDefaultResolution(
        const std::vector<CameraResolution>& resolutions);

    // Transactionally apply full capture configuration for switching resolution or FPS on the same device.
    void ReconfigureAsync(const CameraCaptureConfig& target_config,
                          int timeout_ms,
                          SwitchCallback callback);

    // Smooth hot-switch of the active camera (with first-frame verification and timeout rollback)
    void SwitchDeviceAsync(const std::string& target_device_path,
                           int timeout_ms,
                           SwitchCallback callback);

private:
    friend class ::CameraOwnerInspectionAccess;
    struct DeviceSwitchSpan;
    struct InitialCaptureAttempt;

    CameraStartResult StartInitialCapture(const CameraCaptureConfig& config,
                                          std::optional<int> first_frame_timeout_ms);
    static void RetireInitialCapture(
        const std::shared_ptr<InitialCaptureAttempt>& attempt);

    using ScheduledTask = std::function<void()>;
    using TimeoutScheduler = std::function<void(int timeout_ms, ScheduledTask task)>;
    using CleanupScheduler = std::function<void(ScheduledTask task)>;

    template <typename ActivePredicate>
    void PublishFrameSerialized(ActivePredicate&& is_active_locked,
                                const VideoFrame& frame,
                                const VideoCaptureOptions& options);

    void HandleProbeFrameReceived(uint64_t generation,
                                  std::shared_ptr<ICameraCapturer> probe_capturer,
                                  const CameraCaptureConfig& target_config,
                                  const VideoFrame& frame,
                                  const VideoCaptureOptions& options,
                                  SwitchCallback callback,
                                  std::shared_ptr<DeviceSwitchSpan> diagnostic);

    void HandleProbeTimeout(uint64_t generation,
                            SwitchCallback callback,
                            std::shared_ptr<DeviceSwitchSpan> diagnostic);
    void DeliverSwitchResult(SwitchCallback callback,
                             bool success,
                             const std::string& error_message);
    void ScheduleTimeout(int timeout_ms, ScheduledTask task);
    void ScheduleCleanup(ScheduledTask task);

    mutable std::mutex state_mutex_;
    // Lock order: publish_mutex_ -> state_mutex_. Never acquire publish_mutex_
    // while holding state_mutex_ so downstream sinks/interceptors cannot deadlock
    // on manager state queries.
    std::mutex publish_mutex_;
    std::shared_ptr<VideoSource> output_source_;
    CapturerFactory factory_;

    std::shared_ptr<ICameraCapturer> active_capturer_;
    std::shared_ptr<ICameraCapturer> probing_capturer_;
    std::shared_ptr<InitialCaptureAttempt> initial_capture_;
    std::shared_ptr<InitialCaptureAttempt> active_initial_capture_;
    std::string active_device_path_;
    CameraCaptureConfig current_config_;

    CameraSwitchState switch_state_{CameraSwitchState::Idle};
    std::atomic<uint64_t> switch_generation_{0};
    uint64_t active_source_generation_{0}; // guarded by state_mutex_
    CameraStartStageTimingsUs last_start_timings_us_;

    // Default-empty seams are installed only by the dedicated deterministic
    // regression. Production keeps the existing detached scheduling behavior.
    TimeoutScheduler timeout_scheduler_override_;
    CleanupScheduler cleanup_scheduler_override_;
    ScheduledTask before_terminal_delivery_hook_;
};

} // namespace livekit
