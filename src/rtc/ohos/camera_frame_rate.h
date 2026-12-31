// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <span>

namespace livekit::ohos {

// The camera accepts an advertised pair, not an arbitrary subrange.
template<class Range>
const Range* SelectCameraFrameRate(std::span<const Range> ranges,
                                   std::int32_t desired_fps) noexcept {
    if (desired_fps <= 0) return nullptr;
    const auto target = static_cast<std::uint32_t>(std::min(desired_fps, 60));
    const Range* best = nullptr;
    std::uint32_t best_distance = 0;
    for (const auto& range : ranges) {
        if (range.min == 0 || range.min > range.max ||
            range.max > (std::numeric_limits<std::int32_t>::max)()) continue;
        if (range.min == target && range.max == target) return &range;
        const auto distance = target < range.min ? range.min - target :
                              target > range.max ? target - range.max : 0u;
        if (!best || distance < best_distance ||
            (distance == best_distance && range.max < best->max)) {
            best = &range;
            best_distance = distance;
        }
    }
    return best;
}

} // namespace livekit::ohos
