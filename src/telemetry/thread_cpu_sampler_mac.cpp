// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "telemetry/thread_role_metrics.h"

#if defined(__APPLE__)
#include <mach/mach.h>
#include <mach/thread_info.h>
#include <pthread.h>
#include <sys/sysctl.h>
#include <unistd.h>

namespace livekit::telemetry::detail {

PlatformThreadHandle PlatformOpenCurrentThreadHandle() noexcept {
    mach_port_t thread = ::pthread_mach_thread_np(::pthread_self());
    if (thread == MACH_PORT_NULL) {
        return 0;
    }
    if (::mach_port_mod_refs(::mach_task_self(), thread, MACH_PORT_RIGHT_SEND, 1) != KERN_SUCCESS) {
        return 0;
    }
    return static_cast<PlatformThreadHandle>(thread);
}

void PlatformCloseThreadHandle(PlatformThreadHandle handle) noexcept {
    if (handle != 0) {
        ::mach_port_deallocate(::mach_task_self(), static_cast<mach_port_t>(handle));
    }
}

ThreadCpuSampleRaw PlatformQueryThreadCpu(PlatformThreadHandle handle) noexcept {
    ThreadCpuSampleRaw out;
    if (handle == 0) return out;
    thread_basic_info_data_t info{};
    mach_msg_type_number_t count = THREAD_BASIC_INFO_COUNT;
    if (::thread_info(
            static_cast<mach_port_t>(handle),
            THREAD_BASIC_INFO,
            reinterpret_cast<thread_info_t>(&info),
            &count) == KERN_SUCCESS) {
        const std::uint64_t user_us =
            static_cast<std::uint64_t>(info.user_time.seconds) * 1'000'000ULL +
            static_cast<std::uint64_t>(info.user_time.microseconds);
        const std::uint64_t sys_us =
            static_cast<std::uint64_t>(info.system_time.seconds) * 1'000'000ULL +
            static_cast<std::uint64_t>(info.system_time.microseconds);
        out.cpu_time_us = user_us + sys_us;
        out.cpu_time_valid = true;
    }
    return out;
}

CpuTopologySummary PlatformQueryCpuTopology() noexcept {
    CpuTopologySummary summary;
    const long online = ::sysconf(_SC_NPROCESSORS_ONLN);
    summary.logical_cores = online > 0 ? static_cast<std::uint32_t>(online) : 1u;
    summary.tier = "GENERIC";

    int p_cores = 0;
    std::size_t size = sizeof(p_cores);
    if (::sysctlbyname("hw.perflevel0.physicalcpu", &p_cores, &size, nullptr, 0) == 0 && p_cores > 0) {
        int e_cores = 0;
        size = sizeof(e_cores);
        const bool has_e =
            ::sysctlbyname("hw.perflevel1.physicalcpu", &e_cores, &size, nullptr, 0) == 0 && e_cores > 0;
        summary.p_cores = static_cast<std::uint32_t>(p_cores);
        summary.e_cores = has_e ? static_cast<std::uint32_t>(e_cores) : 0u;
        summary.hybrid_detected = has_e;
        summary.tier = has_e ? "MAC_PERFLEVEL_HYBRID" : "MAC_PERFLEVEL_UNIFORM";
    }
    return summary;
}

} // namespace livekit::telemetry::detail

#endif
