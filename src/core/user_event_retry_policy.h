// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <cstdint>

namespace cohavora::events {

inline constexpr std::int64_t kInitialRetryMs = 500;
inline constexpr std::int64_t kMaximumRetryMs = 30'000;

constexpr std::int64_t RetryDelayMs(std::int64_t initial, std::int64_t maximum,
                                    int attempt, int jitterPermille) noexcept {
    if (initial <= 0) initial = kInitialRetryMs;
    if (maximum <= 0) maximum = kMaximumRetryMs;
    auto base = std::clamp(initial, std::min<std::int64_t>(100, maximum), maximum);
    for (; attempt > 0 && base < maximum; --attempt) {
        base += std::min(base, maximum - base);
    }
    const auto window = std::max<std::int64_t>(100, base / 4);
    const auto sample = std::clamp(jitterPermille, 0, 999);
    const auto jitter = (window / 1000) * sample + (window % 1000) * sample / 1000;
    return base + std::min(jitter, maximum - base);
}

}
