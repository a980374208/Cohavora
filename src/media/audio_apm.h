// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <memory>
#include <vector>
#include <mutex>
#include <cstdint>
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
    NoiseSuppressionLevel ns_level = NoiseSuppressionLevel::High;
    NoiseSuppressionMode ns_mode = NoiseSuppressionMode::Standard;
    std::string ai_filter_module_id;
    std::string ai_filter_library_path;
    std::string ai_filter_options_json = "{}";
    GainControlMode agc_mode = GainControlMode::AdaptiveDigital;
    int target_gain_dbfs = 3;   // AGC target gain (dBFS)
    int compression_gain_db = 9; // AGC compression gain (dB)
};

class AudioApmProcessor {
public:
    static std::shared_ptr<AudioApmProcessor> Create(const ApmConfig& config = {});

    explicit AudioApmProcessor(const ApmConfig& config = {});
    ~AudioApmProcessor();

    void ApplyConfig(const ApmConfig& config);
    ApmConfig GetConfig() const;
    UplinkNoiseSuppressionStatus GetNoiseSuppressionStatus() const;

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

    // Statistics counters
    uint64_t GetRenderFramesProcessed() const noexcept { return render_frames_processed_.load(); }
    uint64_t GetCaptureFramesProcessed() const noexcept { return capture_frames_processed_.load(); }

private:
    void applyEffectiveWebRtcConfigLocked();

    webrtc::scoped_refptr<webrtc::AudioProcessing> apm_;
    std::unique_ptr<UplinkNoiseSuppressor> uplink_ai_suppressor_;
    ApmConfig config_;
    int stream_delay_ms_{0};
    mutable std::mutex mutex_;

    // Internal 10ms frame slicing and channel de-interleaving buffers
    std::vector<int16_t> render_buffer_;
    std::vector<int16_t> capture_buffer_;

    std::atomic<uint64_t> render_frames_processed_{0};
    std::atomic<uint64_t> capture_frames_processed_{0};
    mutable std::mutex stats_mutex_;
    std::chrono::steady_clock::time_point last_render_frame_time_{};
};

} // namespace livekit
