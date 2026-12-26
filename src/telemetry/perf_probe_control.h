// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>

namespace livekit::telemetry {

// Global default-off runtime gate for whitebox performance telemetry probes
// (GPU async timestamps, codec frame timing histograms, and thread-role CPU sampling).
// When disabled, product hot paths perform a single relaxed atomic load and skip
// OS/GPU/codec instrumentation work.
class PerfProbeControl final {
public:
    static PerfProbeControl& Global() noexcept {
        static PerfProbeControl instance;
        return instance;
    }

    bool enabled() const noexcept {
        return enabled_.load(std::memory_order_acquire);
    }

    bool SetEnabled(bool enable) noexcept {
        return enabled_.exchange(enable, std::memory_order_acq_rel);
    }

    struct ScopedEnable final {
        bool previous = false;
        explicit ScopedEnable(bool enable = true) noexcept
            : previous(PerfProbeControl::Global().SetEnabled(enable)) {}
        ~ScopedEnable() noexcept {
            PerfProbeControl::Global().SetEnabled(previous);
        }
        ScopedEnable(const ScopedEnable&) = delete;
        ScopedEnable& operator=(const ScopedEnable&) = delete;
    };

private:
    std::atomic<bool> enabled_{false};
};

} // namespace livekit::telemetry
