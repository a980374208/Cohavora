// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "telemetry/thread_role_metrics.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>

namespace livekit::telemetry {

const char* ThreadRoleName(ThreadRole role) noexcept {
    switch (role) {
    case ThreadRole::UiMain: return "ui_main";
    case ThreadRole::SessionStrand: return "session_strand";
    case ThreadRole::RenderOwner: return "render_owner";
    case ThreadRole::VideoEncode: return "video_encode";
    case ThreadRole::VideoDecode: return "video_decode";
    case ThreadRole::AudioPipeline: return "audio_pipeline";
    case ThreadRole::Capture: return "capture";
    case ThreadRole::NetworkIo: return "network_io";
    case ThreadRole::Count: break;
    }
    return "unknown";
}

struct ThreadRoleMetricsRegistry::Impl {
    struct Slot {
        bool occupied = false;
        ThreadRole role = ThreadRole::UiMain;
        detail::PlatformThreadHandle handle = 0;
        std::uint64_t generation = 0;
        std::uint64_t last_cpu_time_us = 0;
        std::uint64_t last_cycles = 0;
        bool has_baseline = false;
        bool last_cycles_valid = false;
    };

    std::mutex mutex;
    std::array<Slot, kMaxTrackedThreads> slots{};
    std::uint64_t next_generation = 1;
    Clock::time_point last_sample_time{};
    bool has_wall_baseline = false;
    CpuTopologySummary topology = detail::PlatformQueryCpuTopology();
};

ThreadRoleMetricsRegistry& ThreadRoleMetricsRegistry::Instance() noexcept {
    static auto* const instance = new ThreadRoleMetricsRegistry();
    return *instance;
}

ThreadRoleMetricsRegistry::ThreadRoleMetricsRegistry()
    : impl_(new Impl()) {}

ThreadRoleMetricsRegistry::~ThreadRoleMetricsRegistry() {
    Impl* impl = impl_;
    impl_ = nullptr;
    if (!impl) return;
    {
        std::lock_guard<std::mutex> lock(impl->mutex);
        for (auto& slot : impl->slots) {
            if (slot.occupied && slot.handle != 0) {
                detail::PlatformCloseThreadHandle(slot.handle);
                slot.handle = 0;
                slot.occupied = false;
            }
        }
    }
    delete impl;
}

std::size_t ThreadRoleMetricsRegistry::RegisterCurrentThread(ThreadRole role) noexcept {
    if (!impl_ || static_cast<std::size_t>(role) >= kThreadRoleCount) {
        return kInvalidSlot;
    }
    const auto handle = detail::PlatformOpenCurrentThreadHandle();
    if (handle == 0) {
        return kInvalidSlot;
    }
    const auto initial = detail::PlatformQueryThreadCpu(handle);
    std::lock_guard<std::mutex> lock(impl_->mutex);
    for (std::size_t i = 0; i < impl_->slots.size(); ++i) {
        auto& slot = impl_->slots[i];
        if (!slot.occupied) {
            slot.occupied = true;
            slot.role = role;
            slot.handle = handle;
            slot.generation = impl_->next_generation++;
            slot.last_cpu_time_us = initial.cpu_time_us;
            slot.last_cycles = initial.cycles;
            slot.has_baseline = initial.cpu_time_valid;
            slot.last_cycles_valid = initial.cycles_valid;
            return i;
        }
    }
    detail::PlatformCloseThreadHandle(handle);
    return kInvalidSlot;
}

void ThreadRoleMetricsRegistry::UnregisterSlot(std::size_t slot_index) noexcept {
    if (!impl_ || slot_index >= kMaxTrackedThreads) {
        return;
    }
    detail::PlatformThreadHandle handle_to_close = 0;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        auto& slot = impl_->slots[slot_index];
        if (slot.occupied) {
            handle_to_close = slot.handle;
            slot = Impl::Slot{};
        }
    }
    if (handle_to_close != 0) {
        detail::PlatformCloseThreadHandle(handle_to_close);
    }
}

void ThreadRoleMetricsRegistry::ResetBaselines() noexcept {
    if (!impl_) return;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->has_wall_baseline = false;
    impl_->last_sample_time = Clock::time_point{};
    for (auto& slot : impl_->slots) {
        if (slot.occupied && slot.handle != 0) {
            const auto sample = detail::PlatformQueryThreadCpu(slot.handle);
            slot.last_cpu_time_us = sample.cpu_time_us;
            slot.last_cycles = sample.cycles;
            slot.has_baseline = sample.cpu_time_valid;
            slot.last_cycles_valid = sample.cycles_valid;
        }
    }
}

const CpuTopologySummary& ThreadRoleMetricsRegistry::Topology() const noexcept {
    return impl_->topology;
}

ThreadRoleSnapshot ThreadRoleMetricsRegistry::Sample(Clock::time_point now) noexcept {
    ThreadRoleSnapshot out;
    if (!impl_) return out;

    std::lock_guard<std::mutex> lock(impl_->mutex);
    out.topology = impl_->topology;

    const bool can_compute = impl_->has_wall_baseline && now > impl_->last_sample_time;
    const double wall_s = can_compute
        ? std::chrono::duration<double>(now - impl_->last_sample_time).count()
        : 0.0;

    std::array<bool, kThreadRoleCount> role_seen{};
    std::array<double, kThreadRoleCount> role_ms_accum{};
    bool any_delta = false;
    bool any_cycles = false;
    std::uint64_t total_delta_cycles = 0;
    std::uint64_t total_delta_cpu_time_us = 0;
    double hottest_ms_per_s = -1.0;
    ThreadRole hottest_role = ThreadRole::UiMain;

    for (auto& slot : impl_->slots) {
        if (!slot.occupied || slot.handle == 0) {
            continue;
        }
        const auto raw = detail::PlatformQueryThreadCpu(slot.handle);
        if (!raw.cpu_time_valid) {
            continue;
        }
        const auto ridx = static_cast<std::size_t>(slot.role);
        if (can_compute && wall_s > 1e-6 && slot.has_baseline &&
            raw.cpu_time_us >= slot.last_cpu_time_us) {
            const double delta_ms =
                static_cast<double>(raw.cpu_time_us - slot.last_cpu_time_us) / 1000.0;
            const double ms_per_s = delta_ms / wall_s;
            if (std::isfinite(ms_per_s) && ms_per_s >= 0.0) {
                role_seen[ridx] = true;
                role_ms_accum[ridx] += ms_per_s;
                any_delta = true;
                if (ms_per_s > hottest_ms_per_s) {
                    hottest_ms_per_s = ms_per_s;
                    hottest_role = slot.role;
                }
            }
        }
        if (can_compute && slot.last_cycles_valid && raw.cycles_valid &&
            raw.cycles >= slot.last_cycles) {
            any_cycles = true;
            if (slot.has_baseline && raw.cpu_time_us > slot.last_cpu_time_us) {
                total_delta_cycles += (raw.cycles - slot.last_cycles);
                total_delta_cpu_time_us += (raw.cpu_time_us - slot.last_cpu_time_us);
            }
        }
        slot.last_cpu_time_us = raw.cpu_time_us;
        slot.last_cycles = raw.cycles;
        slot.has_baseline = true;
        slot.last_cycles_valid = raw.cycles_valid;
    }

    impl_->last_sample_time = now;
    impl_->has_wall_baseline = true;

    if (any_delta) {
        out.valid = true;
        out.cycles_valid = any_cycles;
        if (any_cycles && total_delta_cpu_time_us >= 1000ULL) {
            const double ghz = static_cast<double>(total_delta_cycles) /
                               (static_cast<double>(total_delta_cpu_time_us) * 1000.0);
            if (std::isfinite(ghz) && ghz > 0.0 && ghz < 20.0) {
                out.thread_cycles_ghz = ghz;
            }
        }
        out.hot_thread_cpu_ms_per_s = hottest_ms_per_s;
        out.hot_thread_role = hottest_role;
        for (std::size_t i = 0; i < kThreadRoleCount; ++i) {
            if (role_seen[i]) {
                out.role_cpu_ms_per_s[i] = role_ms_accum[i];
            }
        }
    }
    return out;
}

} // namespace livekit::telemetry
