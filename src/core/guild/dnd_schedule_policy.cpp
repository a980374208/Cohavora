// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/guild/dnd_schedule_policy.h"

#include <algorithm>

namespace cohavora::guild {

namespace {
inline constexpr int64_t kMillisPerMinute = 60'000LL;
inline constexpr int64_t kMaxSafeJsonEpochMs = 9007199254740991LL; // 2^53 - 1
} // namespace

int64_t ComputeDndMuteUntilMs(int32_t duration_minutes, int64_t now_ms) noexcept {
    if (duration_minutes == kDndDurationOffMinutes) {
        return kDndMuteUntilOff;
    }
    if (duration_minutes == kDndDurationUntilTurnedOff) {
        return kDndMuteUntilIndefinite;
    }
    if (duration_minutes < 0) {
        return kDndMuteUntilOff;
    }
    const int64_t base_now = std::max<int64_t>(0, now_ms);
    const int64_t delta_ms = static_cast<int64_t>(duration_minutes) * kMillisPerMinute;
    if (base_now > kMaxSafeJsonEpochMs - delta_ms) {
        return kMaxSafeJsonEpochMs;
    }
    return base_now + delta_ms;
}

} // namespace cohavora::guild
