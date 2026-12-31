// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstdint>

namespace cohavora::guild {

inline constexpr int32_t kDndDurationOffMinutes = 0;
inline constexpr int32_t kDndDuration15Minutes = 15;
inline constexpr int32_t kDndDuration1HourMinutes = 60;
inline constexpr int32_t kDndDuration8HoursMinutes = 480;
inline constexpr int32_t kDndDuration24HoursMinutes = 1440;
inline constexpr int32_t kDndDurationUntilTurnedOff = -1;

inline constexpr int64_t kDndMuteUntilOff = 0;
inline constexpr int64_t kDndMuteUntilIndefinite = -1;

inline constexpr std::array<int32_t, 5> kDndPresetDurationsMinutes = {
    kDndDuration15Minutes,
    kDndDuration1HourMinutes,
    kDndDuration8HoursMinutes,
    kDndDuration24HoursMinutes,
    kDndDurationUntilTurnedOff,
};

constexpr bool IsSupportedDndDurationMinutes(int32_t duration_minutes) noexcept {
    return duration_minutes == kDndDurationOffMinutes ||
        duration_minutes == kDndDuration15Minutes ||
        duration_minutes == kDndDuration1HourMinutes ||
        duration_minutes == kDndDuration8HoursMinutes ||
        duration_minutes == kDndDuration24HoursMinutes ||
        duration_minutes == kDndDurationUntilTurnedOff;
}

// Computes mute_until_ms from duration_minutes (15, 60, 480, 1440, -1 permanent, 0 off) and now_ms.
int64_t ComputeDndMuteUntilMs(int32_t duration_minutes, int64_t now_ms) noexcept;

// Evaluates whether DND is active at now_ms (handles -1 indefinite, 0 off, and >0 expiry epoch ms).
constexpr bool IsDndMutedAt(int64_t mute_until_ms, int64_t now_ms) noexcept {
    if (mute_until_ms < 0) {
        return true;
    }
    if (mute_until_ms == 0) {
        return false;
    }
    return mute_until_ms > now_ms;
}

} // namespace cohavora::guild
