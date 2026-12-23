// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "media/camera_source_manager.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace livekit {

// Windows Media Foundation DXGI (IMFDXGIDeviceManager + IMFSourceReader)
// hardware-accelerated NV12 camera capturer. Produces zero-copy
// D3d11Nv12FrameBuffer GPU textures when the camera driver emits DXGI samples,
// with direct NV12 buffer delivery when CPU samples are returned.
class MfDxgiCameraCapturer final : public ICameraCapturer {
public:
    MfDxgiCameraCapturer();
    ~MfDxgiCameraCapturer() override;

    MfDxgiCameraCapturer(const MfDxgiCameraCapturer&) = delete;
    MfDxgiCameraCapturer& operator=(const MfDxgiCameraCapturer&) = delete;

    bool Init(const CameraCaptureConfig& config, std::shared_ptr<VideoSource> video_source) override;
    bool Start() override;
    void Stop() override;
    bool IsRunning() const noexcept override { return running_.load(std::memory_order_acquire); }
    CameraCaptureConfig GetConfig() const override;
    std::string GetDevicePath() const override;

private:
    friend class MfCameraInspectionAccess;
    void CaptureLoop(std::string resolved_path);
    void StopLocked();

    // Lock order: lifecycle_mutex_ -> state_mutex_.
    // CaptureLoop() must NEVER acquire lifecycle_mutex_.
    mutable std::mutex lifecycle_mutex_;
    mutable std::mutex state_mutex_;
    CameraCaptureConfig config_;
    std::shared_ptr<VideoSource> video_source_;
    std::string active_device_path_;
    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};
    // The worker owns the fallback until StopLocked joins it. Never hold
    // state_mutex_ across a DirectShow graph operation.
    CapturerFactory fallback_factory_;
    std::shared_ptr<ICameraCapturer> fallback_;
    std::thread worker_;
};

} // namespace livekit
