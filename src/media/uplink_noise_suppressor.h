// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "../plugin/api/cohavora_audio_effect_api.h"
#include "../plugin/plugin_host.h"
#include "../rtc/audio_filter_plugin.h"
#include "api/audio/audio_processing.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace livekit {

enum class NoiseSuppressionMode {
    Off = 0,
    Standard = 1,
    AiEnhanced = 2,
};

enum class ActiveNoiseSuppressionBackend {
    Disabled = 0,
    WebRtcApmHigh = 1,
    WebRtcApmVeryHighFallback = 2,
    AiFilterPlugin = 3,
};

const char* ToString(NoiseSuppressionMode mode) noexcept;
NoiseSuppressionMode ParseNoiseSuppressionMode(const std::string& value) noexcept;
const char* ToString(ActiveNoiseSuppressionBackend backend) noexcept;

struct UplinkNoiseSuppressionConfig {
    NoiseSuppressionMode mode = NoiseSuppressionMode::Standard;
    std::string plugin_module_id;
    std::string plugin_library_path;
    std::string plugin_options_json = "{}";
    AudioFilterStreamInfo stream_info;
    bool e2ee_required = false;
    bool allow_builtin_fallback = false;
    uint64_t frame_overrun_budget_us = 4000;
};

struct UplinkNoiseSuppressionStatus {
    NoiseSuppressionMode requested_mode = NoiseSuppressionMode::Standard;
    ActiveNoiseSuppressionBackend active_backend = ActiveNoiseSuppressionBackend::Disabled;
    std::string active_plugin_id;
    uint64_t plugin_frames_processed = 0;
    uint64_t fallback_frames_processed = 0;
    uint64_t plugin_errors = 0;
    bool plugin_faulted = false;
    std::string last_error_code;
};

struct AudioFilterPluginDiscoveryPolicy {
    bool allow_filesystem_scan = false;
    bool allow_env_override = false;
};

void SetAudioFilterPluginDiscoveryPolicy(AudioFilterPluginDiscoveryPolicy policy) noexcept;
AudioFilterPluginDiscoveryPolicy GetAudioFilterPluginDiscoveryPolicy() noexcept;

std::string DiscoverDefaultAudioFilterPluginPath(const std::string& app_dir = {});

UplinkNoiseSuppressionStatus ProbeAiNoiseFilterAvailability(
    const std::string& explicit_module_id = {},
    const std::string& explicit_library_path = {});

class UplinkNoiseSuppressor final {
public:
    UplinkNoiseSuppressor() = default;
    ~UplinkNoiseSuppressor();

    UplinkNoiseSuppressor(const UplinkNoiseSuppressor&) = delete;
    UplinkNoiseSuppressor& operator=(const UplinkNoiseSuppressor&) = delete;

    // Configures backend & resolves/loads any AI filter plugin OFF the hot audio path.
    UplinkNoiseSuppressionStatus Configure(const UplinkNoiseSuppressionConfig& config);

    // Enforces or relaxes mandatory E2EE admission at runtime, immediately retiring
    // any active unsigned external audio processor when required becomes true.
    UplinkNoiseSuppressionStatus SetE2eeRequired(bool required);

    // Releases active per-channel filter sessions while retaining configuration.
    void Reset();

    UplinkNoiseSuppressionStatus status() const;
    cohavora_platform_3a_directive GetPlatform3aDirective() const;

    // Processes an interleaved 16-bit PCM frame in place when AiFilterPlugin is active.
    // Returns true if the AI plugin transformed the frame; returns false when disabled,
    // running in WebRTC fallback/standard mode, or if the circuit breaker tripped.
    bool ProcessInt16InPlace(
        int16_t* interleaved_pcm,
        int sample_rate_hz,
        int num_channels,
        size_t samples_per_channel,
        bool* tripped_fallback = nullptr);

    // Processes deinterleaved WebRTC AudioBuffer FloatS16 [-32768.0f, 32767.0f] buffers
    // in place when AiFilterPlugin is active (for Linux/macOS native CustomProcessing
    // and unit verification).
    bool ProcessFloatS16Deinterleaved(
        float* const* channel_ptrs,
        int sample_rate_hz,
        size_t num_channels,
        size_t samples_per_channel,
        bool* tripped_fallback = nullptr);

    void RecordNonPluginFrame();

private:
    static constexpr uint64_t kCircuitBreakerErrorThreshold = 3;
    static constexpr uint64_t kCircuitBreakerOverrunThreshold = 3;

    void releaseActiveC11InstanceLocked();
    void shrinkScratchBuffersLocked();

    bool ensureSessionsAndScratchLocked(
        int sample_rate_hz,
        size_t num_channels,
        size_t samples_per_channel,
        bool* tripped_fallback);

    void tripCircuitBreakerLocked(const char* error_code, bool* tripped_fallback);

    mutable std::mutex mutex_;
    std::atomic<uint64_t> configure_generation_{0};
    uint64_t e2ee_epoch_ = 0;
    UplinkNoiseSuppressionConfig config_;
    std::shared_ptr<AudioFilterPlugin> plugin_;
    std::vector<std::unique_ptr<AudioFilterSession>> sessions_;

    cohavora::plugin::PluginHost::ScopedLease c11_host_lease_;
    const cohavora_audio_effect_descriptor_v1* c11_desc_ = nullptr;
    void* c11_instance_ = nullptr;

    ActiveNoiseSuppressionBackend active_backend_ = ActiveNoiseSuppressionBackend::Disabled;
    std::string active_plugin_id_;
    uint64_t plugin_frames_processed_ = 0;
    uint64_t fallback_frames_processed_ = 0;
    uint64_t plugin_errors_ = 0;
    uint64_t consecutive_errors_ = 0;
    uint64_t consecutive_overruns_ = 0;
    bool plugin_faulted_ = false;
    std::string last_error_code_;

    int configured_sample_rate_ = 0;
    size_t configured_num_channels_ = 0;
    size_t configured_samples_per_channel_ = 0;

    std::vector<int16_t> mono_in_i16_;
    std::vector<int16_t> mono_out_i16_;
    std::vector<int16_t> interleaved_scratch_i16_;
    std::vector<float> mono_in_f32_;
    std::vector<float> mono_out_f32_;
    std::vector<float> deinterleaved_scratch_f32_;
};

// Adapts UplinkNoiseSuppressor to webrtc::AudioProcessing capture post-processing.
// IMPORTANT: on_fallback_tripped may be invoked from WebRTC's audio processing lock;
// callers MUST defer ApplyConfig() asynchronously rather than calling it re-entrantly.
std::unique_ptr<webrtc::CustomProcessing> CreateWebRtcUplinkPostProcessor(
    std::shared_ptr<UplinkNoiseSuppressor> suppressor,
    std::function<void()> on_fallback_tripped = {});

} // namespace livekit
