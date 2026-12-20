// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "audio_frame.h"
#include "uplink_noise_suppressor.h"
#include "api/scoped_refptr.h"
#include "api/audio/audio_processing.h"

namespace livekit {

enum class NoiseSuppressionLevel {
    Low,
    Moderate,
    High,
    VeryHigh
};

enum class GainControlMode {
    AdaptiveAnalog,
    AdaptiveDigital,
    FixedDigital
};

struct ApmConfig {
    bool enable_aec = true; // AEC: Acoustic Echo Cancellation
    bool enable_ans = true; // ANS: Audio Noise Suppression
    bool enable_agc = true; // AGC: Automatic Gain Control
    bool enable_hpf = true; // HPF: High Pass Filter
    bool platform_hw_aec_active = false; // Single-stage arbiter: suppress SW AEC when OS/HW DSP AEC is active
    bool platform_hw_ns_active = false;  // Single-stage arbiter: suppress SW ANS when OS/HW DSP NS is active
    NoiseSuppressionLevel ns_level = NoiseSuppressionLevel::High;
    NoiseSuppressionMode ns_mode = NoiseSuppressionMode::Standard;
    std::string ai_filter_module_id;
    std::string ai_filter_library_path;
    std::string ai_filter_options_json = "{}";
    GainControlMode agc_mode = GainControlMode::AdaptiveDigital;
    int target_gain_dbfs = 3;   // AGC target gain (dBFS)
    int compression_gain_db = 9; // AGC compression gain (dB)
};

struct ApmDiagnosticsSnapshot {
    uint64_t render_frames_processed = 0;
    uint64_t render_frames_failed = 0;
    uint64_t render_frames_bypassed = 0;
    uint64_t capture_frames_processed = 0;
    uint64_t capture_frames_failed = 0;
    uint64_t capture_frames_bypassed = 0;
    uint64_t render_lock_wait_p50_us = 0;
    uint64_t render_lock_wait_p99_us = 0;
    uint64_t render_lock_wait_max_us = 0;
    uint64_t capture_lock_wait_p50_us = 0;
    uint64_t capture_lock_wait_p99_us = 0;
    uint64_t capture_lock_wait_max_us = 0;
    uint64_t capture_process_p50_us = 0;
    uint64_t capture_process_p99_us = 0;
    uint64_t capture_process_max_us = 0;
    UplinkNoiseSuppressionStatus ns_status;
};

class AudioApmProcessor {
public:
    static std::shared_ptr<AudioApmProcessor> Create(const ApmConfig& config = {});

    explicit AudioApmProcessor(const ApmConfig& config = {});
    ~AudioApmProcessor();

    void ApplyConfig(const ApmConfig& config);
    ApmConfig GetConfig() const;
    UplinkNoiseSuppressionStatus GetNoiseSuppressionStatus() const;
    cohavora_platform_3a_directive GetPlatform3aDirective() const;

    // Process a 10ms microphone capture audio frame (AEC/ANS/AGC 3A filtering)
    AudioFrame ProcessCaptureFrame(const AudioFrame& capture_frame);

    // Feed a speaker playback audio frame (provides far-end reference for AEC)
    void ProcessRenderFrame(const AudioFrame& render_frame);

    // Reset APM engine state (clear filters and internal delay for device switching, reconnect, and disconnect)
    void Reset();

    // Set and query echo cancellation reference stream delay (ms)
    void SetStreamDelayMs(int delay_ms);
    void setStreamDelayMs(int delay_ms) { SetStreamDelayMs(delay_ms); }
    int StreamDelayMs() const;
    int streamDelayMs() const { return StreamDelayMs(); }

    // Diagnostic status: whether a valid far-end render reference stream was received within the recent window
    bool HasActiveRenderReference(int64_t max_age_ms = 1000) const;

    // Statistics counters (exact kNoError accounting)
    uint64_t GetRenderFramesProcessed() const noexcept { return render_frames_processed_.load(std::memory_order_relaxed); }
    uint64_t GetRenderFramesFailed() const noexcept { return render_frames_failed_.load(std::memory_order_relaxed); }
    uint64_t GetRenderFramesBypassed() const noexcept { return render_frames_bypassed_.load(std::memory_order_relaxed); }
    uint64_t GetCaptureFramesProcessed() const noexcept { return capture_frames_processed_.load(std::memory_order_relaxed); }
    uint64_t GetCaptureFramesFailed() const noexcept { return capture_frames_failed_.load(std::memory_order_relaxed); }
    uint64_t GetCaptureFramesBypassed() const noexcept { return capture_frames_bypassed_.load(std::memory_order_relaxed); }

    ApmDiagnosticsSnapshot GetDiagnosticsSnapshot() const;
    void ResetDiagnostics();

private:
    struct FixedTimingRing {
        static constexpr std::size_t kCapacity = 256;
        std::array<uint64_t, kCapacity> samples{};
        std::size_t cursor = 0;
        std::size_t count = 0;
        uint64_t max_us = 0;

        void Record(uint64_t us) noexcept {
            samples[cursor] = us;
            cursor = (cursor + 1) % kCapacity;
            if (count < kCapacity) {
                ++count;
            }
            if (us > max_us) {
                max_us = us;
            }
        }

        void Summarize(uint64_t& out_p50, uint64_t& out_p99, uint64_t& out_max) const noexcept;
        void Reset() noexcept {
            samples.fill(0);
            cursor = 0;
            count = 0;
            max_us = 0;
        }
    };

    void applyEffectiveWebRtcConfigLocked();

    webrtc::scoped_refptr<webrtc::AudioProcessing> apm_;
    std::unique_ptr<UplinkNoiseSuppressor> uplink_ai_suppressor_;
    ApmConfig config_;
    int stream_delay_ms_{0};
    mutable std::mutex config_mutex_;
    mutable std::mutex mutex_;

    // Internal 10ms frame slicing and channel de-interleaving buffers
    std::vector<int16_t> render_buffer_;
    std::vector<int16_t> capture_buffer_;

    std::atomic<uint64_t> render_frames_processed_{0};
    std::atomic<uint64_t> render_frames_failed_{0};
    std::atomic<uint64_t> render_frames_bypassed_{0};
    std::atomic<uint64_t> capture_frames_processed_{0};
    std::atomic<uint64_t> capture_frames_failed_{0};
    std::atomic<uint64_t> capture_frames_bypassed_{0};

    mutable std::mutex stats_mutex_;
    std::chrono::steady_clock::time_point last_render_frame_time_{};
    FixedTimingRing render_lock_wait_ring_;
    FixedTimingRing capture_lock_wait_ring_;
    FixedTimingRing capture_process_ring_;
};

} // namespace livekit
