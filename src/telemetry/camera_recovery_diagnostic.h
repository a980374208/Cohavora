// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "media_diagnostic_config.h"

#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <utility>

namespace livekit::telemetry {

// Only the isolated receiver fixture opens a window. Camera and request
// ordinals are local to this diagnostic, never Room/participant identifiers.
class CameraRecoveryDiagnostic {
public:
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;
    enum class Action {
        StartupHigh, ProbeHigh, LowCongestion, LowStall, WaitSample, WaitKey,
        Sample, Report, Paused, Resumed, Retired, SentLow, SentHigh,
        TimerDue, Signaling, Claim, Generate, Returned, CadenceLow
    };
    struct Event {
        Action action;
        std::uint64_t camera;
        Time at;
        std::uint64_t resize = 0;
        std::int64_t delay_ms = -1;
        Time phase{}, start{}, sample{};
        std::int64_t low_ns = 0, high_ns = 0;
        int attempts = -1;
        double loss = -1, repair = -1, nacks = -1, payload = -1;
        bool sustained = false, key_increase = false;
        bool loss_reported = false, loss_baseline = false, loss_decreased = false;
    };
    struct Batch {
        std::array<Event, 96> events{};
        std::size_t size = 0;
        std::uint64_t omitted = 0;
    };

    std::uint64_t NewCamera() noexcept { return next_.fetch_add(1, std::memory_order_relaxed); }
    bool Active() const noexcept { return active_.load(std::memory_order_acquire); }
    void Enable(bool active) {
        std::lock_guard lock(mutex_);
        batch_.size = 0;
        missed_.store(0, std::memory_order_relaxed);
        active_.store(active, std::memory_order_release);
    }
    void Record(const Event& event, std::int64_t cadence_ms = 0) noexcept {
        if (!Active()) return;
        const bool pair = event.action == Action::LowStall && cadence_ms > 0;
        const std::size_t required = pair ? 2 : 1;
        std::unique_lock lock(mutex_, std::try_to_lock);
        if (!lock || batch_.events.size() - batch_.size < required) {
            missed_.fetch_add(required, std::memory_order_relaxed);
            return;
        }
        if (!Active()) return;
        if (pair) {
            auto& reason = batch_.events[batch_.size++];
            reason = event;
            reason.action = Action::CadenceLow;
            reason.delay_ms = cadence_ms;
        }
        batch_.events[batch_.size++] = event;
    }
    Batch Read() {
        std::lock_guard lock(mutex_);
        auto result = batch_;
        batch_.size = 0;
        result.omitted = missed_.exchange(0, std::memory_order_relaxed);
        return result;
    }

private:
    std::atomic<std::uint64_t> next_{1}, missed_{0};
    std::atomic<bool> active_{false};
    std::mutex mutex_;
    Batch batch_;
};
inline CameraRecoveryDiagnostic camera_recovery;

} // namespace livekit::telemetry
#endif
