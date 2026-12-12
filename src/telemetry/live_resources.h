// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#if defined(COHAVORA_LIVE_RESOURCE_DIAGNOSTICS)
#include <atomic>
#include <cstdint>

namespace livekit::telemetry {
enum class Resource { Room, Track, Decoder, Renderer, Frame, Storage };

// One counter per owner type in the linked application/kernel image. Never
// retain the owner, allocate a registry entry or wait on the render thread.
template<Resource Kind>
class LiveResource final {
public:
    LiveResource() noexcept { count_.fetch_add(1, std::memory_order_relaxed); }
    LiveResource(const LiveResource&) noexcept : LiveResource() {}
    LiveResource& operator=(const LiveResource&) noexcept { return *this; }
    ~LiveResource() { count_.fetch_sub(1, std::memory_order_relaxed); }
    static std::uint64_t Count() noexcept { return count_.load(std::memory_order_relaxed); }
private:
    inline static constinit std::atomic<std::uint64_t> count_{0};
};
} // namespace livekit::telemetry
#endif
