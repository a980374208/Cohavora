// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "cohavora_kernel_c.h"

#include <cstdint>
#include <limits>

namespace cohavora::kernel_c_detail {

// Private C++ bridge. The public C options structure has a frozen layout.
struct RawVideoPublishLimits {
    std::uint32_t fps = 0;
    std::uint32_t max_bitrate_bps = 0;

    constexpr bool valid() const noexcept {
        constexpr auto max_value = (std::numeric_limits<int>::max)();
        return fps <= max_value && max_bitrate_bps <= max_value;
    }
};

cohavora_status PublishVideoTrackAsync(
    cohavora_room* room, cohavora_video_source* source,
    const cohavora_video_publish_options* options, RawVideoPublishLimits limits,
    cohavora_track_publish_fn on_complete, void* user_data);

} // namespace cohavora::kernel_c_detail
