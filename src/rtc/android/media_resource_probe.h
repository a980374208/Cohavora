// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <cstdint>

namespace livekit::android {
// Counts ownership in the native codec path, not driver allocations.
struct MediaResourceProbe {
#if defined(COHAVORA_LIVE_RESOURCE_DIAGNOSTICS)
    std::atomic<std::uint64_t> live{0}, acquired{0};
    void acquire() noexcept {
        live.fetch_add(1, std::memory_order_relaxed);
        acquired.fetch_add(1, std::memory_order_relaxed);
    }
    void release() noexcept { live.fetch_sub(1, std::memory_order_relaxed); }
#else
    void acquire() noexcept {}
    void release() noexcept {}
#endif
};
inline MediaResourceProbe media_codecs, input_windows, reader_windows, image_leases, buffer_refs;
} // namespace livekit::android
