// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "telemetry/thread_role_metrics.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include <algorithm>
#include <set>
#include <vector>

namespace livekit::telemetry::detail {
namespace {

std::uint64_t FileTimeTo100ns(const FILETIME& ft) noexcept {
    ULARGE_INTEGER value{};
    value.LowPart = ft.dwLowDateTime;
    value.HighPart = ft.dwHighDateTime;
    return static_cast<std::uint64_t>(value.QuadPart);
}

using GetSystemCpuSetInfoFn = BOOL(WINAPI*)(
    PSYSTEM_CPU_SET_INFORMATION, ULONG, PULONG, HANDLE, ULONG);

} // namespace

PlatformThreadHandle PlatformOpenCurrentThreadHandle() noexcept {
    HANDLE handle = ::OpenThread(
        THREAD_QUERY_LIMITED_INFORMATION, FALSE, ::GetCurrentThreadId());
    return reinterpret_cast<PlatformThreadHandle>(handle);
}

void PlatformCloseThreadHandle(PlatformThreadHandle handle) noexcept {
    if (handle != 0) {
        ::CloseHandle(reinterpret_cast<HANDLE>(handle));
    }
}

ThreadCpuSampleRaw PlatformQueryThreadCpu(PlatformThreadHandle handle) noexcept {
    ThreadCpuSampleRaw out;
    if (handle == 0) return out;
    auto* thread = reinterpret_cast<HANDLE>(handle);

    FILETIME created{}, exited{}, kernel{}, user{};
    if (::GetThreadTimes(thread, &created, &exited, &kernel, &user) != FALSE) {
        const std::uint64_t total_100ns = FileTimeTo100ns(kernel) + FileTimeTo100ns(user);
        out.cpu_time_us = total_100ns / 10ULL;
        out.cpu_time_valid = true;
    }

    ULONG64 cycles = 0;
    if (::QueryThreadCycleTime(thread, &cycles) != FALSE) {
        out.cycles = static_cast<std::uint64_t>(cycles);
        out.cycles_valid = true;
    }
    return out;
}

CpuTopologySummary PlatformQueryCpuTopology() noexcept {
    CpuTopologySummary summary;
    SYSTEM_INFO sys_info{};
    ::GetSystemInfo(&sys_info);
    summary.logical_cores = static_cast<std::uint32_t>(
        (std::max)(DWORD{1}, sys_info.dwNumberOfProcessors));
    summary.tier = "GENERIC";

    HMODULE kernel32 = ::GetModuleHandleW(L"kernel32.dll");
    if (!kernel32) {
        return summary;
    }
    auto get_cpu_sets = reinterpret_cast<GetSystemCpuSetInfoFn>(
        ::GetProcAddress(kernel32, "GetSystemCpuSetInformation"));
    if (!get_cpu_sets) {
        return summary;
    }

    ULONG required = 0;
    get_cpu_sets(nullptr, 0, &required, ::GetCurrentProcess(), 0);
    if (required == 0 || required > 1024 * 1024) {
        return summary;
    }

    std::vector<std::uint8_t> buffer(required);
    if (get_cpu_sets(
            reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(buffer.data()),
            required, &required, ::GetCurrentProcess(), 0) == FALSE) {
        return summary;
    }

    std::uint8_t min_eff = 255;
    std::uint8_t max_eff = 0;
    std::size_t offset = 0;
    struct CoreEntry {
        std::uint16_t group;
        std::uint8_t core_index;
        std::uint8_t eff;
    };
    std::vector<CoreEntry> entries;
    while (offset + sizeof(SYSTEM_CPU_SET_INFORMATION) <= required) {
        const auto* info = reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION*>(
            buffer.data() + offset);
        if (info->Size == 0 || offset + info->Size > required) break;
        if (info->Type == CpuSetInformation) {
            const auto eff = info->CpuSet.EfficiencyClass;
            min_eff = (std::min)(min_eff, eff);
            max_eff = (std::max)(max_eff, eff);
            entries.push_back(CoreEntry{
                info->CpuSet.Group, info->CpuSet.CoreIndex, eff});
        }
        offset += info->Size;
    }
    if (entries.empty()) {
        return summary;
    }

    summary.logical_cores = static_cast<std::uint32_t>(entries.size());
    std::set<std::pair<std::uint16_t, std::uint8_t>> p_set;
    std::set<std::pair<std::uint16_t, std::uint8_t>> e_set;
    for (const auto& entry : entries) {
        if (max_eff > min_eff && entry.eff == min_eff) {
            e_set.emplace(entry.group, entry.core_index);
        } else {
            p_set.emplace(entry.group, entry.core_index);
        }
    }
    summary.p_cores = static_cast<std::uint32_t>(p_set.size());
    summary.e_cores = static_cast<std::uint32_t>(e_set.size());
    summary.hybrid_detected = max_eff > min_eff && summary.p_cores > 0 && summary.e_cores > 0;
    summary.tier = summary.hybrid_detected ? "WIN_CPU_SET_HYBRID" : "WIN_CPU_SET_UNIFORM";
    return summary;
}

} // namespace livekit::telemetry::detail

#endif
