// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "telemetry/thread_role_metrics.h"

#if !defined(_WIN32) && !defined(__APPLE__)
#include <pthread.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

namespace livekit::telemetry::detail {

PlatformThreadHandle PlatformOpenCurrentThreadHandle() noexcept {
    clockid_t clk = 0;
    if (::pthread_getcpuclockid(::pthread_self(), &clk) != 0) {
        return 0;
    }
    // Encode clockid_t as nonzero handle using +1 bias.
    return static_cast<PlatformThreadHandle>(static_cast<std::uintptr_t>(clk)) + 1u;
}

void PlatformCloseThreadHandle(PlatformThreadHandle) noexcept {}

ThreadCpuSampleRaw PlatformQueryThreadCpu(PlatformThreadHandle handle) noexcept {
    ThreadCpuSampleRaw out;
    if (handle == 0) return out;
    const auto clk = static_cast<clockid_t>(handle - 1u);
    struct timespec ts{};
    if (::clock_gettime(clk, &ts) == 0 && ts.tv_sec >= 0 && ts.tv_nsec >= 0) {
        out.cpu_time_us =
            static_cast<std::uint64_t>(ts.tv_sec) * 1'000'000ULL +
            static_cast<std::uint64_t>(ts.tv_nsec) / 1'000ULL;
        out.cpu_time_valid = true;
    }
    return out;
}

CpuTopologySummary PlatformQueryCpuTopology() noexcept {
    CpuTopologySummary summary;
    const long online = ::sysconf(_SC_NPROCESSORS_ONLN);
    summary.logical_cores = online > 0 ? static_cast<std::uint32_t>(online) : 1u;
    summary.tier = "GENERIC";

    std::vector<std::uint32_t> capacities;
    capacities.reserve(summary.logical_cores);
    for (std::uint32_t i = 0; i < summary.logical_cores && i < 256; ++i) {
        std::ifstream file(
            "/sys/devices/system/cpu/cpu" + std::to_string(i) + "/cpu_capacity");
        std::uint32_t cap = 0;
        if (file >> cap && cap > 0) {
            capacities.push_back(cap);
        }
    }
    if (!capacities.empty()) {
        const auto [min_it, max_it] =
            std::minmax_element(capacities.begin(), capacities.end());
        if (*max_it > *min_it) {
            const std::uint32_t threshold = (*min_it + *max_it) / 2u;
            std::uint32_t p = 0;
            std::uint32_t e = 0;
            for (const auto cap : capacities) {
                if (cap > threshold) ++p;
                else ++e;
            }
            summary.p_cores = p;
            summary.e_cores = e;
            summary.hybrid_detected = p > 0 && e > 0;
            summary.tier = summary.hybrid_detected
                ? "LINUX_SYSFS_HYBRID" : "LINUX_SYSFS_UNIFORM";
        } else {
            summary.p_cores = static_cast<std::uint32_t>(capacities.size());
            summary.tier = "LINUX_SYSFS_UNIFORM";
        }
    }
    return summary;
}

} // namespace livekit::telemetry::detail

#endif
