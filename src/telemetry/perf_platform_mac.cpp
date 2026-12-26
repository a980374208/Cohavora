// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "telemetry/perf_platform.h"

#if defined(__APPLE__)
#include <pthread.h>
#include <sys/sysctl.h>

#include <array>
#include <cstddef>
#include <string>

namespace livekit::telemetry::detail {
namespace {

std::string ReadSysctlString(const char* name) {
    std::array<char, 256> buf{};
    std::size_t size = buf.size() - 1;
    if (::sysctlbyname(name, buf.data(), &size, nullptr, 0) == 0 && size > 0) {
        buf[buf.size() - 1] = '\0';
        std::string out(buf.data());
        while (!out.empty() && out.back() == ' ') out.pop_back();
        return out;
    }
    return {};
}

} // namespace

ScopedPerfCorePreference::ScopedPerfCorePreference() noexcept {
    if (::pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0) == 0) {
        active_ = true;
    }
}

ScopedPerfCorePreference::~ScopedPerfCorePreference() noexcept {
    if (active_) {
        ::pthread_set_qos_class_self_np(QOS_CLASS_DEFAULT, 0);
        active_ = false;
    }
}

HostSystemIdentity PlatformQueryHostIdentity() noexcept {
    HostSystemIdentity out;
    std::string brand = ReadSysctlString("machdep.cpu.brand_string");
    if (brand.empty()) {
        brand = ReadSysctlString("hw.model");
    }
    if (!brand.empty()) {
        out.cpu_model = std::move(brand);
    }
    out.ac_power_status = "UNKNOWN";
    return out;
}

CpuFrequencySample PlatformQueryCpuFrequency() noexcept {
    return {};
}

GpuBenchResult PlatformRunDefaultGpuBench() noexcept {
    GpuBenchResult out;
    out.supported = false;
    out.backend = "none";
    out.gpu_model = "unknown";
    return out;
}

struct PlatformProcessVramSampler::Impl {};

PlatformProcessVramSampler::PlatformProcessVramSampler() noexcept = default;
PlatformProcessVramSampler::~PlatformProcessVramSampler() noexcept = default;

ProcessVramSample PlatformProcessVramSampler::Sample() noexcept {
    ProcessVramSample out;
    out.supported = false;
    out.valid = false;
    out.reason = "vram_sampler_platform_stub_mac";
    return out;
}

void PlatformProcessVramSampler::Reset() noexcept {}

} // namespace livekit::telemetry::detail

#endif
