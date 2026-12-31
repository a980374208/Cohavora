// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/guild/participant_audio_gain.h"

#include <cmath>
#include <cstring>

namespace cohavora::guild {

int32_t LinearGainToParticipantVolumePercent(float linear_gain) noexcept {
    if (!std::isfinite(linear_gain) || linear_gain <= 0.0f) {
        return kMinParticipantVolumePercent;
    }
    if (linear_gain >= 2.0f) {
        return kMaxParticipantVolumePercent;
    }
    const int32_t rounded = static_cast<int32_t>(std::lround(linear_gain * 100.0f));
    return ClampParticipantVolumePercent(rounded);
}

void ApplyParticipantGainPcm16(
    int16_t* samples,
    size_t count,
    int32_t volume_percent,
    bool locally_muted) noexcept {
    if (!samples || count == 0) {
        return;
    }
    const int32_t pct = ClampParticipantVolumePercent(volume_percent);
    if (locally_muted || pct == 0) {
        std::memset(samples, 0, count * sizeof(int16_t));
        return;
    }
    if (pct == kDefaultParticipantVolumePercent) {
        return;
    }
    if (pct < kDefaultParticipantVolumePercent) {
        // Exact rounded fixed-point attenuation without float conversion overhead.
        for (size_t i = 0; i < count; ++i) {
            const int32_t s = static_cast<int32_t>(samples[i]);
            const int32_t scaled = (s >= 0)
                ? (s * pct + 50) / 100
                : (s * pct - 50) / 100;
            samples[i] = static_cast<int16_t>(std::clamp(scaled, -32768, 32767));
        }
        return;
    }

    // Boost (> 100% up to 200%): linear below soft-knee (75% full-scale = 24576),
    // C1-continuous rational soft-limiter above knee asymptotically bounded by 32767.
    const float gain = static_cast<float>(pct) / 100.0f;
    constexpr float kKnee = 24576.0f;
    constexpr float kPeakLimit = 32767.0f;
    constexpr float kHeadroom = kPeakLimit - kKnee; // 8191.0f

    for (size_t i = 0; i < count; ++i) {
        const float raw = static_cast<float>(samples[i]) * gain;
        const float abs_val = std::fabs(raw);
        float shaped = abs_val;
        if (abs_val > kKnee) {
            const float excess = abs_val - kKnee;
            shaped = kKnee + (kHeadroom * excess) / (excess + kHeadroom);
        }
        const float signed_out = (raw < 0.0f) ? -shaped : shaped;
        const int32_t quantized = static_cast<int32_t>(
            signed_out >= 0.0f ? (signed_out + 0.5f) : (signed_out - 0.5f));
        samples[i] = static_cast<int16_t>(std::clamp(quantized, -32768, 32767));
    }
}

} // namespace cohavora::guild
