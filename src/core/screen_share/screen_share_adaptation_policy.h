// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <optional>

namespace cohavora::screen_share {

enum class ResolutionPreset : int32_t {
    Auto = 0,
    P720 = 1,
    P1080 = 2,
    P1440 = 3,
    Native = 4,
    P2160 = 5,
};

enum class PressureReason : int32_t {
    None = 0,
    Bandwidth = 1,
    Cpu = 2,
    EncoderDrops = 3,
    MemoryPressure = 4,
    CodecCap = 5,
};

struct ScreenShareProfile {
    ResolutionPreset preset = ResolutionPreset::Auto;
    int32_t fps = 20;
    int32_t source_width = 0;
    int32_t source_height = 0;
    int32_t target_width = 0;
    int32_t target_height = 0;
    int32_t target_bitrate_kbps = 0;
    int32_t tier_index = 2;
    bool degraded = false;
    PressureReason reason = PressureReason::None;

    bool operator==(const ScreenShareProfile&) const = default;
};

struct PressureSample {
    int64_t now_ms = 0;
    int32_t encode_drop_permille = 0;
    bool bandwidth_limited = false;
    bool cpu_limited = false;
    bool memory_pressure_low = false;
};

// Pure orientation-aware screen share resolution and bitrate computation.
std::optional<ScreenShareProfile> ResolveScreenShareProfile(
    int32_t source_width,
    int32_t source_height,
    ResolutionPreset preset,
    int32_t fps,
    int32_t cap_max_width = 0,
    int32_t cap_max_height = 0) noexcept;

// Platform-independent dynamic fps/resolution step-down and sustained recovery state machine.
class ScreenShareAdaptationPolicy {
public:
    void Reset() noexcept;

    bool Configure(
        int32_t source_width,
        int32_t source_height,
        ResolutionPreset requested_preset,
        int32_t requested_fps,
        int32_t cap_max_width = 0,
        int32_t cap_max_height = 0,
        int32_t cap_max_fps = 0) noexcept;

    // Returns true if CurrentProfile() changed.
    bool Observe(const PressureSample& sample) noexcept;

    [[nodiscard]] bool configured() const noexcept { return configured_; }
    [[nodiscard]] const ScreenShareProfile& CurrentProfile() const noexcept { return current_; }

private:
    void RebuildCurrentProfile(bool degraded, PressureReason reason) noexcept;
    [[nodiscard]] bool StepDown(PressureReason reason, int64_t now_ms) noexcept;
    [[nodiscard]] bool StepUp(int64_t now_ms) noexcept;

    bool configured_ = false;
    int32_t source_width_ = 0;
    int32_t source_height_ = 0;
    ResolutionPreset requested_preset_ = ResolutionPreset::Auto;
    int32_t requested_fps_ = 20;

    int32_t max_tier_index_ = 1;
    int32_t current_tier_index_ = 1;
    int32_t max_fps_index_ = 1;
    int32_t current_fps_index_ = 1;
    int32_t cap_max_width_ = 0;
    int32_t cap_max_height_ = 0;
    PressureReason cap_reason_ = PressureReason::None;

    int64_t pressure_since_ms_ = -1;
    int32_t pressure_samples_ = 0;
    int64_t last_step_down_ms_ = -1;
    int64_t healthy_since_ms_ = -1;
    int64_t last_step_up_ms_ = -1;

    ScreenShareProfile current_{};
};

} // namespace cohavora::screen_share
