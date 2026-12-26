// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "telemetry/perf_platform.h"

#if !defined(_WIN32) && !defined(__APPLE__)
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

namespace livekit::telemetry::detail {
namespace {

std::string Trim(std::string s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) {
        s.erase(s.begin());
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) {
        s.pop_back();
    }
    return s;
}

std::string ReadCpuModelFromProc() {
    std::ifstream file("/proc/cpuinfo");
    if (!file) return {};
    std::string line;
    std::string fallback;
    while (std::getline(file, line)) {
        const auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        const std::string key = Trim(line.substr(0, colon));
        const std::string val = Trim(line.substr(colon + 1));
        if (val.empty()) continue;
        if (key == "model name") return val;
        if (fallback.empty() && (key == "Hardware" || key == "Model")) fallback = val;
    }
    return fallback;
}

std::string ReadAcPowerFromSysfs() {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path base("/sys/class/power_supply");
    if (!fs::exists(base, ec) || ec) return "UNKNOWN";
    bool saw_supply = false;
    bool on_ac = false;
    for (const auto& entry : fs::directory_iterator(base, ec)) {
        if (ec) break;
        std::ifstream type_file(entry.path() / "type");
        std::string type;
        if (!(type_file >> type)) continue;
        if (type == "Mains" || type == "USB") {
            std::ifstream online_file(entry.path() / "online");
            int online = 0;
            if (online_file >> online) {
                saw_supply = true;
                if (online == 1) on_ac = true;
            }
        }
    }
    if (!saw_supply) return "UNKNOWN";
    return on_ac ? "AC" : "BATTERY";
}

} // namespace

ScopedPerfCorePreference::ScopedPerfCorePreference() noexcept = default;
ScopedPerfCorePreference::~ScopedPerfCorePreference() noexcept = default;

HostSystemIdentity PlatformQueryHostIdentity() noexcept {
    HostSystemIdentity out;
    std::string model = ReadCpuModelFromProc();
    if (!model.empty()) {
        out.cpu_model = std::move(model);
    }
    out.ac_power_status = ReadAcPowerFromSysfs();
    return out;
}

CpuFrequencySample PlatformQueryCpuFrequency() noexcept {
    CpuFrequencySample out;
    std::ifstream cur_file("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq");
    std::ifstream max_file("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq");
    double cur_khz = 0.0;
    double max_khz = 0.0;
    if ((cur_file >> cur_khz) && (max_file >> max_khz) && cur_khz > 0.0 && max_khz > 0.0) {
        out.current_mhz = cur_khz / 1000.0;
        out.max_mhz = max_khz / 1000.0;
        out.freq_ratio = std::clamp(out.current_mhz / out.max_mhz, 0.1, 2.5);
        out.valid = std::isfinite(out.freq_ratio);
    }
    return out;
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
    out.reason = "vram_sampler_platform_stub_linux";
    return out;
}

void PlatformProcessVramSampler::Reset() noexcept {}

} // namespace livekit::telemetry::detail

#endif
