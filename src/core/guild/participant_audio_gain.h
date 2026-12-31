// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace cohavora::guild {

inline constexpr int32_t kMinParticipantVolumePercent = 0;
inline constexpr int32_t kDefaultParticipantVolumePercent = 100;
inline constexpr int32_t kMaxParticipantVolumePercent = 200;

constexpr int32_t ClampParticipantVolumePercent(int32_t volume_percent) noexcept {
    return std::clamp(
        volume_percent,
        kMinParticipantVolumePercent,
        kMaxParticipantVolumePercent);
}

constexpr float ParticipantVolumePercentToLinearGain(int32_t volume_percent) noexcept {
    return static_cast<float>(ClampParticipantVolumePercent(volume_percent)) / 100.0f;
}

int32_t LinearGainToParticipantVolumePercent(float linear_gain) noexcept;

// Scales PCM16 audio in-place by per-participant local playback gain (0%..200%):
// - locally_muted or 0%: zeroes buffer immediately
// - 100%: zero-cost no-op passthrough
// - >100%: linear gain below soft-knee with C1-smooth saturation limiter to prevent clipping
void ApplyParticipantGainPcm16(
    int16_t* samples,
    size_t count,
    int32_t volume_percent,
    bool locally_muted) noexcept;

} // namespace cohavora::guild
