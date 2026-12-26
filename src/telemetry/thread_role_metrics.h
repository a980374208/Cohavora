// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>

namespace livekit::telemetry {

enum class ThreadRole : std::uint8_t {
    UiMain = 0,
    SessionStrand,
    RenderOwner,
    VideoEncode,
    VideoDecode,
    AudioPipeline,
    Capture,
    NetworkIo,
    Count
};

inline constexpr std::size_t kThreadRoleCount = static_cast<std::size_t>(ThreadRole::Count);

const char* ThreadRoleName(ThreadRole role) noexcept;

struct CpuTopologySummary {
    std::uint32_t logical_cores = 0;
    std::uint32_t p_cores = 0;
    std::uint32_t e_cores = 0;
    bool hybrid_detected = false;
    std::string tier = "GENERIC";
};

struct ThreadRoleSnapshot {
    std::array<double, kThreadRoleCount> role_cpu_ms_per_s{};
    double hot_thread_cpu_ms_per_s = -1.0;
    ThreadRole hot_thread_role = ThreadRole::UiMain;
    bool cycles_valid = false;
    double thread_cycles_ghz = -1.0;
    CpuTopologySummary topology{};
    bool valid = false;

    ThreadRoleSnapshot() noexcept {
        role_cpu_ms_per_s.fill(-1.0);
    }
};

struct ThreadCpuSampleRaw {
    std::uint64_t cpu_time_us = 0;
    std::uint64_t cycles = 0;
    bool cpu_time_valid = false;
    bool cycles_valid = false;
};

namespace detail {
using PlatformThreadHandle = std::uintptr_t;
PlatformThreadHandle PlatformOpenCurrentThreadHandle() noexcept;
void PlatformCloseThreadHandle(PlatformThreadHandle handle) noexcept;
ThreadCpuSampleRaw PlatformQueryThreadCpu(PlatformThreadHandle handle) noexcept;
CpuTopologySummary PlatformQueryCpuTopology() noexcept;
} // namespace detail

class ThreadRoleMetricsRegistry final {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::size_t kMaxTrackedThreads = 64;
    static constexpr std::size_t kInvalidSlot = kMaxTrackedThreads;

    static ThreadRoleMetricsRegistry& Instance() noexcept;

    ThreadRoleMetricsRegistry();
    ~ThreadRoleMetricsRegistry();

    ThreadRoleMetricsRegistry(const ThreadRoleMetricsRegistry&) = delete;
    ThreadRoleMetricsRegistry& operator=(const ThreadRoleMetricsRegistry&) = delete;

    // Registers the calling thread under |role| in a fixed-size slot table.
    // Returns kInvalidSlot when the table is full or platform handle cannot open.
    std::size_t RegisterCurrentThread(ThreadRole role) noexcept;
    void UnregisterSlot(std::size_t slot) noexcept;

    // Low-frequency (typically 1 Hz) delta sampler. First call establishes baseline
    // and returns valid=false; subsequent calls return per-role CPU ms per wall second.
    ThreadRoleSnapshot Sample(Clock::time_point now = Clock::now()) noexcept;

    // Resets sampling baselines (for deterministic unit tests).
    void ResetBaselines() noexcept;

    const CpuTopologySummary& Topology() const noexcept;

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

class ScopedThreadRoleRegistration final {
public:
    explicit ScopedThreadRoleRegistration(ThreadRole role) noexcept
        : slot_(ThreadRoleMetricsRegistry::Instance().RegisterCurrentThread(role)) {}

    ~ScopedThreadRoleRegistration() noexcept {
        if (slot_ != ThreadRoleMetricsRegistry::kInvalidSlot) {
            ThreadRoleMetricsRegistry::Instance().UnregisterSlot(slot_);
        }
    }

    ScopedThreadRoleRegistration(const ScopedThreadRoleRegistration&) = delete;
    ScopedThreadRoleRegistration& operator=(const ScopedThreadRoleRegistration&) = delete;

    ScopedThreadRoleRegistration(ScopedThreadRoleRegistration&& other) noexcept
        : slot_(other.slot_) {
        other.slot_ = ThreadRoleMetricsRegistry::kInvalidSlot;
    }

    ScopedThreadRoleRegistration& operator=(ScopedThreadRoleRegistration&& other) noexcept {
        if (this != &other) {
            if (slot_ != ThreadRoleMetricsRegistry::kInvalidSlot) {
                ThreadRoleMetricsRegistry::Instance().UnregisterSlot(slot_);
            }
            slot_ = other.slot_;
            other.slot_ = ThreadRoleMetricsRegistry::kInvalidSlot;
        }
        return *this;
    }

    bool registered() const noexcept {
        return slot_ != ThreadRoleMetricsRegistry::kInvalidSlot;
    }

private:
    std::size_t slot_ = ThreadRoleMetricsRegistry::kInvalidSlot;
};

inline void EnsureCurrentThreadRoleRegistered(ThreadRole role) noexcept {
    struct ThreadRoleSlots {
        std::array<std::size_t, kThreadRoleCount> role_slots{};
        ThreadRoleSlots() noexcept { role_slots.fill(ThreadRoleMetricsRegistry::kInvalidSlot); }
        ~ThreadRoleSlots() noexcept {
            for (auto& slot : role_slots) {
                if (slot != ThreadRoleMetricsRegistry::kInvalidSlot) {
                    ThreadRoleMetricsRegistry::Instance().UnregisterSlot(slot);
                    slot = ThreadRoleMetricsRegistry::kInvalidSlot;
                }
            }
        }
    };
    const auto idx = static_cast<std::size_t>(role);
    if (idx >= kThreadRoleCount) return;
    thread_local ThreadRoleSlots local_slots;
    if (local_slots.role_slots[idx] != ThreadRoleMetricsRegistry::kInvalidSlot) return;
    local_slots.role_slots[idx] = ThreadRoleMetricsRegistry::Instance().RegisterCurrentThread(role);
}

} // namespace livekit::telemetry
