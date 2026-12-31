// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "render/api/render_native_frame_contract.h"

#include <cstdint>
#include <functional>
#include <memory>

namespace livekit { class VideoSource; }

namespace livekit::ohos {

struct OhosCameraCaptureConfig {
    int32_t width = 1280;
    int32_t height = 720;
    int32_t fps = 30;
    bool front_camera = true;
};

using OhosCameraVideoFrameCallback = std::function<void(const lk_native_frame_descriptor& frame)>;
using OhosCameraStateCallback = std::function<void(int32_t state_code, int32_t error_code)>;

class OhosCameraCapture {
public:
    static std::unique_ptr<OhosCameraCapture> Create(
        const OhosCameraCaptureConfig& config,
        OhosCameraVideoFrameCallback on_video,
        OhosCameraStateCallback on_state = nullptr);

    ~OhosCameraCapture();
    OhosCameraCapture(const OhosCameraCapture&) = delete;
    OhosCameraCapture& operator=(const OhosCameraCapture&) = delete;

    // Called only by the native handle owner between Create and Start.
    bool BindSourceBeforeStart(const std::shared_ptr<VideoSource>& source);
    bool Start();
    void Stop();
    bool IsRunning() const noexcept;
    void SetDisplayRotation(int32_t display_rotation_degrees);
    bool SwitchFacing(bool front_camera);

private:
    struct Impl;
    explicit OhosCameraCapture(std::shared_ptr<Impl> impl);
    std::shared_ptr<Impl> impl_;
};

} // namespace livekit::ohos
