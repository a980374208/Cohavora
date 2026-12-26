// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace livekit::telemetry {

struct GpuBenchResult {
    bool supported = false;
    double render_mpix_per_sec = 0.0;
    std::string backend = "none";
    std::string gpu_model = "unknown";
    std::uint32_t vendor_id = 0;
    std::uint32_t device_id = 0;
    std::uint64_t dedicated_vram_mib = 0;
    bool shader_bench_supported = false;
    double shader_gflops = 0.0;
    double tex_gpix_per_sec = 0.0;
};

struct PerfCalibrationOptions {
    bool run_cpu = true;
    bool run_gpu = true;
    bool run_media = true;
    std::uint32_t timeout_ms = 8000;
    std::uint32_t cpu_sc_measure_ms = 300;
    std::uint32_t cpu_mc_measure_ms = 350;
    std::uint32_t media_frame_count = 60;
    std::function<bool()> is_busy_predicate{};
    std::function<GpuBenchResult()> gpu_bench_hook{};
};

struct PerfCalibrationReceipt {
    std::string schema_version = "cohavora_perf_calibration_v1";
    std::string probe_algo_version = "v2";
    std::string status = "UNRUN";       // OK | PARTIAL | BUSY_IN_MEETING | ALREADY_RUNNING | FAILED
    std::string confidence = "UNKNOWN"; // HIGH | MEDIUM | DEGRADED_BATTERY | UNKNOWN

    std::string cpu_model = "unknown";
    std::uint32_t logical_cores = 0;
    std::uint32_t p_cores = 0;
    std::uint32_t e_cores = 0;
    bool hybrid_topology = false;
    std::string topology_tier = "GENERIC";
    double cpu_nominal_mhz = 0.0;
    double cpu_freq_mhz_at_cal = 0.0;
    double cpu_max_mhz_at_cal = 0.0;
    double cpu_freq_ratio_at_cal = 0.0;

    std::string gpu_model = "unknown";
    std::uint32_t gpu_vendor_id = 0;
    std::uint32_t gpu_device_id = 0;
    std::uint64_t gpu_dedicated_vram_mib = 0;
    std::string render_backend = "none";
    std::string ac_power_status = "UNKNOWN"; // AC | BATTERY | UNKNOWN

    double cpu_sc_ops_per_sec = 0.0;
    double cpu_mc_ops_per_sec = 0.0;
    double cpu_mc_sc_ratio = 0.0;
    double cpu_int_sc_ops_per_sec = 0.0;
    double cpu_int_mc_ops_per_sec = 0.0;
    double cpu_fp_sc_gflops = 0.0;
    double cpu_fp_mc_gflops = 0.0;

    bool gpu_probe_supported = false;
    double gpu_render_mpix_per_sec = 0.0;
    bool gpu_shader_bench_supported = false;
    double gpu_shader_gflops = 0.0;
    double gpu_tex_gpix_per_sec = 0.0;

    std::string media_codec = "none";
    double hw_encode_max_fps_1080p = 0.0;
    bool hw_encode_used = false;
    std::string encode_impl = "unknown";
    double hw_decode_max_fps_1080p = 0.0;
    bool hw_decode_used = false;
    std::string decode_impl = "unknown";

    std::int64_t total_elapsed_ms = 0;
    std::string receipt_sha256;
};

// Runs the isolated homologous micro-benchmark probe on the calling thread.
// Never call automatically on startup; must be explicitly invoked when idle.
PerfCalibrationReceipt RunPerfCalibrationProbe(const PerfCalibrationOptions& options = {});

// Process-wide read-only cache of the latest completed calibration receipt.
std::optional<PerfCalibrationReceipt> CachedPerfCalibrationReceipt();
void SetCachedPerfCalibrationReceipt(const PerfCalibrationReceipt& receipt);
void ClearCachedPerfCalibrationReceipt();

// Serializes the receipt to canonical JSON (with receipt_sha256 populated).
std::string PerfCalibrationReceiptToJson(const PerfCalibrationReceipt& receipt);

} // namespace livekit::telemetry
