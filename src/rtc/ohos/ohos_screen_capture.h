// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "render/api/render_native_frame_contract.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace livekit::ohos {

struct OhosScreenCaptureConfig {
    int32_t width = 1280;
    int32_t height = 720;
    int32_t fps = 30;
    bool capture_system_audio = false;
    int32_t audio_sample_rate = 48000;
    int32_t audio_channels = 2;
    uint64_t display_id = 0; // 0 = home/default display
    std::string preview_xcomponent_id;
    std::vector<int32_t> exclude_window_ids;
};

using OhosScreenVideoFrameCallback = std::function<void(const lk_native_frame_descriptor& frame)>;
using OhosScreenAudioPcmCallback = std::function<void(
    const int16_t* samples,
    size_t samples_per_channel,
    int32_t sample_rate,
    int32_t channels,
    int64_t timestamp_us)>;
using OhosScreenStateCallback = std::function<void(int32_t state_code, int32_t error_code)>;

class OhosScreenCapture {
public:
    static std::unique_ptr<OhosScreenCapture> Create(
        const OhosScreenCaptureConfig& config,
        OhosScreenVideoFrameCallback on_video,
        OhosScreenAudioPcmCallback on_audio = nullptr,
        OhosScreenStateCallback on_state = nullptr);

    ~OhosScreenCapture();
    OhosScreenCapture(const OhosScreenCapture&) = delete;
    OhosScreenCapture& operator=(const OhosScreenCapture&) = delete;

    bool Start();
    void Stop();
    bool IsRunning() const noexcept;
    void SetPaused(bool paused) noexcept;
    bool IsPaused() const noexcept;
    bool PresentPicker() noexcept;
    bool UpdateVideoSpec(int32_t width, int32_t height, int32_t fps) noexcept;

private:
    struct Impl;
    explicit OhosScreenCapture(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace livekit::ohos
