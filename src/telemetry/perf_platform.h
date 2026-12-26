// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "telemetry/perf_calibration_probe.h"

#include <cstdint>
#include <string>

namespace livekit::telemetry::detail {

struct HostSystemIdentity {
    std::string cpu_model = "unknown";
    std::string ac_power_status = "UNKNOWN"; // AC | BATTERY | UNKNOWN
    double cpu_nominal_mhz = 0.0;
};

struct CpuFrequencySample {
    bool valid = false;
    double current_mhz = 0.0;
    double max_mhz = 0.0;
    double freq_ratio = 0.0; // current / max
};

struct ProcessVramSample {
    bool supported = false;
    bool valid = false;
    std::uint64_t current_bytes = 0;
    std::uint64_t budget_bytes = 0;
    std::string reason = "vram_sampler_not_initialized";
};

// RAII guard requesting preference for P-cores during single-core calibration.
// Restores thread scheduling defaults on destruction. Safe no-op where unsupported.
class ScopedPerfCorePreference final {
public:
    ScopedPerfCorePreference() noexcept;
    ~ScopedPerfCorePreference() noexcept;

    ScopedPerfCorePreference(const ScopedPerfCorePreference&) = delete;
    ScopedPerfCorePreference& operator=(const ScopedPerfCorePreference&) = delete;

private:
    bool active_ = false;
};

// Lazy, explicitly resettable per-process local VRAM sampler.
// Releases all platform GPU/DXGI handles immediately on Reset() or destruction.
class PlatformProcessVramSampler final {
public:
    PlatformProcessVramSampler() noexcept;
    ~PlatformProcessVramSampler() noexcept;

    PlatformProcessVramSampler(const PlatformProcessVramSampler&) = delete;
    PlatformProcessVramSampler& operator=(const PlatformProcessVramSampler&) = delete;

    ProcessVramSample Sample() noexcept;
    void Reset() noexcept;

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

HostSystemIdentity PlatformQueryHostIdentity() noexcept;
CpuFrequencySample PlatformQueryCpuFrequency() noexcept;
GpuBenchResult PlatformRunDefaultGpuBench() noexcept;

} // namespace livekit::telemetry::detail
