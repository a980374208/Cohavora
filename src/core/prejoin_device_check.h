// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>

namespace cohavora::media {

enum class DeviceCheckStatus : int {
    Unchecked = 0,
    Verified = 1,
    Failed = 2,
    Stale = 3,
    Unavailable = 4,
};

enum class PrejoinDevice : int { Microphone, Camera, Speaker, Count };

constexpr const char* DeviceCheckStatusName(DeviceCheckStatus status) noexcept {
    switch (status) {
    case DeviceCheckStatus::Verified: return "Verified";
    case DeviceCheckStatus::Failed: return "Failed";
    case DeviceCheckStatus::Stale: return "Stale";
    case DeviceCheckStatus::Unavailable: return "Unavailable";
    default: return "Unchecked";
    }
}

inline constexpr std::int64_t kDeviceCheckValidityMs = 5 * 60 * 1000;

constexpr DeviceCheckStatus EvaluateDeviceCheck(
    DeviceCheckStatus observed, std::int64_t age_ms, bool same_device, bool available) noexcept {
    if (!available) return DeviceCheckStatus::Unavailable;
    if (observed != DeviceCheckStatus::Verified && observed != DeviceCheckStatus::Failed) {
        return DeviceCheckStatus::Unchecked;
    }
    if (!same_device || age_ms < 0 || age_ms >= kDeviceCheckValidityMs) {
        return DeviceCheckStatus::Stale;
    }
    return observed;
}

}  // namespace cohavora::media
