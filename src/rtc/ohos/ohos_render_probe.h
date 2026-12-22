// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <cstdint>

namespace livekit::ohos::render_probe {

inline std::atomic<uint64_t> egl_inits{0};
inline std::atomic<uint64_t> egl_cleanups{0};
inline std::atomic<int64_t> egl_active{0};
inline std::atomic<int64_t> registered_slots{0};
inline std::atomic<int64_t> tracked_slots{0};
inline std::atomic<int64_t> pending_completions{0};

} // namespace livekit::ohos::render_probe
