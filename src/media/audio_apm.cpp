// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "audio_apm.h"
#include "api/audio/builtin_audio_processing_builder.h"
#include "api/environment/environment_factory.h"
#include <algorithm>

namespace livekit {
namespace {

webrtc::AudioProcessing::Config BuildWebRtcApmConfig(const ApmConfig& config, bool use_ai_plugin) {
    webrtc::AudioProcessing::Config apm_cfg;

    // 1. AEC (Acoustic Echo Cancellation)
    apm_cfg.echo_canceller.enabled = config.enable_aec;
    apm_cfg.echo_canceller.mobile_mode = false;

    // 2. ANS (Audio Noise Suppression)
    // When an AI filter plugin is active for uplink capture, disable built-in
    // WebRTC ANS to prevent double-suppression artifacts while keeping AEC3/HPF/AGC active;
    // when AI is requested without a working plugin (or after circuit breaker), fall back to kVeryHigh.
    if (!config.enable_ans || config.ns_mode == NoiseSuppressionMode::Off) {
        apm_cfg.noise_suppression.enabled = false;
    } else if (config.ns_mode == NoiseSuppressionMode::AiEnhanced) {
        if (use_ai_plugin) {
            apm_cfg.noise_suppression.enabled = false;
        } else {
            apm_cfg.noise_suppression.enabled = true;
            apm_cfg.noise_suppression.level = webrtc::AudioProcessing::Config::NoiseSuppression::kVeryHigh;
        }
    } else {
        apm_cfg.noise_suppression.enabled = true;
        switch (config.ns_level) {
            case NoiseSuppressionLevel::Low:
                apm_cfg.noise_suppression.level = webrtc::AudioProcessing::Config::NoiseSuppression::kLow;
                break;
            case NoiseSuppressionLevel::Moderate:
                apm_cfg.noise_suppression.level = webrtc::AudioProcessing::Config::NoiseSuppression::kModerate;
                break;
            case NoiseSuppressionLevel::High:
                apm_cfg.noise_suppression.level = webrtc::AudioProcessing::Config::NoiseSuppression::kHigh;
                break;
            case NoiseSuppressionLevel::VeryHigh:
                apm_cfg.noise_suppression.level = webrtc::AudioProcessing::Config::NoiseSuppression::kVeryHigh;
                break;
        }
    }

    // 3. AGC (Automatic Gain Control)
    apm_cfg.gain_controller1.enabled = config.enable_agc;
    switch (config.agc_mode) {
        case GainControlMode::AdaptiveAnalog:
            apm_cfg.gain_controller1.mode = webrtc::AudioProcessing::Config::GainController1::kAdaptiveAnalog;
            break;
        case GainControlMode::AdaptiveDigital:
            apm_cfg.gain_controller1.mode = webrtc::AudioProcessing::Config::GainController1::kAdaptiveDigital;
            break;
        case GainControlMode::FixedDigital:
            apm_cfg.gain_controller1.mode = webrtc::AudioProcessing::Config::GainController1::kFixedDigital;
            break;
    }
    apm_cfg.gain_controller1.target_level_dbfs = config.target_gain_dbfs;
    apm_cfg.gain_controller1.compression_gain_db = config.compression_gain_db;

    // 4. HPF (High Pass Filter; attenuates noise below 80Hz)
    apm_cfg.high_pass_filter.enabled = config.enable_hpf;

    return apm_cfg;
}

} // namespace

std::shared_ptr<AudioApmProcessor> AudioApmProcessor::Create(const ApmConfig& config) {
    return std::make_shared<AudioApmProcessor>(config);
}

AudioApmProcessor::AudioApmProcessor(const ApmConfig& config)
    : uplink_ai_suppressor_(std::make_unique<UplinkNoiseSuppressor>()) {
    apm_ = webrtc::BuiltinAudioProcessingBuilder().Build(webrtc::CreateEnvironment());
    ApplyConfig(config);
}

AudioApmProcessor::~AudioApmProcessor() = default;

void AudioApmProcessor::applyEffectiveWebRtcConfigLocked() {
    if (!apm_) {
        return;
    }
    const bool use_ai_plugin = config_.enable_ans &&
        config_.ns_mode == NoiseSuppressionMode::AiEnhanced &&
        uplink_ai_suppressor_ &&
        uplink_ai_suppressor_->status().active_backend == ActiveNoiseSuppressionBackend::AiFilterPlugin;
    apm_->ApplyConfig(BuildWebRtcApmConfig(config_, use_ai_plugin));
}

void AudioApmProcessor::ApplyConfig(const ApmConfig& config) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (config_.enable_aec != config.enable_aec) {
        render_buffer_.clear();
        std::lock_guard<std::mutex> stats_lock(stats_mutex_);
        last_render_frame_time_ = {};
    }
    config_ = config;
    if (uplink_ai_suppressor_) {
        UplinkNoiseSuppressionConfig ns_cfg;
        ns_cfg.mode = config_.enable_ans ? config_.ns_mode : NoiseSuppressionMode::Off;
        ns_cfg.plugin_module_id = config_.ai_filter_module_id;
        ns_cfg.plugin_library_path = config_.ai_filter_library_path;
        ns_cfg.plugin_options_json = config_.ai_filter_options_json.empty()
            ? std::string("{}")
            : config_.ai_filter_options_json;
        uplink_ai_suppressor_->Configure(ns_cfg);
    }
    applyEffectiveWebRtcConfigLocked();
}

ApmConfig AudioApmProcessor::GetConfig() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return config_;
}

UplinkNoiseSuppressionStatus AudioApmProcessor::GetNoiseSuppressionStatus() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!uplink_ai_suppressor_) {
        return {};
    }
    return uplink_ai_suppressor_->status();
}

void AudioApmProcessor::ProcessRenderFrame(const AudioFrame& render_frame) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!apm_ || !config_.enable_aec || render_frame.data().empty()) return;

    int rate = render_frame.sampleRate();
    int channels = render_frame.numChannels();
    int samples_per_channel = render_frame.samplesPerChannel();

    if (rate <= 0 || channels <= 0) {
        return;
    }

    const int samples_per_10ms_per_channel = rate / 100;
    const size_t total_samples_per_10ms = static_cast<size_t>(samples_per_10ms_per_channel * channels);
    if (total_samples_per_10ms == 0) return;

    webrtc::StreamConfig stream_cfg(rate, channels);

    // Fast-path: exact single 10ms block with an empty FIFO
    if (samples_per_channel == samples_per_10ms_per_channel &&
        render_frame.data().size() >= total_samples_per_10ms &&
        render_buffer_.empty()) {
        const int16_t* src_pcm = render_frame.data().data();
        apm_->ProcessReverseStream(src_pcm, stream_cfg, stream_cfg, const_cast<int16_t*>(src_pcm));
        render_frames_processed_.fetch_add(1, std::memory_order_relaxed);
        {
            std::lock_guard<std::mutex> slock(stats_mutex_);
            last_render_frame_time_ = std::chrono::steady_clock::now();
        }
        return;
    }

    // Frame buffering: push samples into FIFO and feed contiguous 10ms slices
    render_buffer_.insert(render_buffer_.end(), render_frame.data().begin(), render_frame.data().end());
    while (render_buffer_.size() >= total_samples_per_10ms) {
        int16_t* src_pcm = render_buffer_.data();
        apm_->ProcessReverseStream(src_pcm, stream_cfg, stream_cfg, src_pcm);
        render_buffer_.erase(render_buffer_.begin(), render_buffer_.begin() + total_samples_per_10ms);
        render_frames_processed_.fetch_add(1, std::memory_order_relaxed);
        {
            std::lock_guard<std::mutex> slock(stats_mutex_);
            last_render_frame_time_ = std::chrono::steady_clock::now();
        }
    }
}

AudioFrame AudioApmProcessor::ProcessCaptureFrame(const AudioFrame& capture_frame) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!apm_ || capture_frame.data().empty()) {
        return capture_frame;
    }

    int rate = capture_frame.sampleRate();
    int channels = capture_frame.numChannels();
    int samples_per_channel = capture_frame.samplesPerChannel();

    // APM strictly requires 10ms frames (e.g., 480 samples at 48kHz); bypass APM otherwise to avoid out-of-bounds writes
    if (rate <= 0 || channels <= 0 || samples_per_channel != (rate / 100)) {
        return capture_frame;
    }
    if (capture_frame.data().size() < static_cast<size_t>(samples_per_channel * channels)) {
        return capture_frame;
    }

    webrtc::StreamConfig stream_cfg(rate, channels);

    if (stream_delay_ms_ > 0) {
        apm_->set_stream_delay_ms(stream_delay_ms_);
    }

    std::vector<int16_t> processed_pcm = capture_frame.data();
    int ret = apm_->ProcessStream(processed_pcm.data(), stream_cfg, stream_cfg, processed_pcm.data());
    if (ret != webrtc::AudioProcessing::kNoError) {
        return capture_frame;
    }

    if (uplink_ai_suppressor_ && config_.enable_ans && config_.ns_mode != NoiseSuppressionMode::Off) {
        if (config_.ns_mode == NoiseSuppressionMode::AiEnhanced &&
            uplink_ai_suppressor_->status().active_backend == ActiveNoiseSuppressionBackend::AiFilterPlugin) {
            bool tripped_fallback = false;
            uplink_ai_suppressor_->ProcessInt16InPlace(
                processed_pcm.data(),
                rate,
                channels,
                static_cast<size_t>(samples_per_channel),
                &tripped_fallback);
            if (tripped_fallback) {
                applyEffectiveWebRtcConfigLocked();
            }
        } else {
            uplink_ai_suppressor_->RecordNonPluginFrame();
        }
    }

    capture_frames_processed_.fetch_add(1, std::memory_order_relaxed);
    return AudioFrame(std::move(processed_pcm), rate, channels, samples_per_channel);
}

void AudioApmProcessor::Reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (uplink_ai_suppressor_) {
        uplink_ai_suppressor_->Reset();
    }
    apm_ = webrtc::BuiltinAudioProcessingBuilder().Build(webrtc::CreateEnvironment());
    if (apm_) {
        applyEffectiveWebRtcConfigLocked();
        if (stream_delay_ms_ > 0) {
            apm_->set_stream_delay_ms(stream_delay_ms_);
        }
    }
    render_buffer_.clear();
    capture_buffer_.clear();
    {
        std::lock_guard<std::mutex> slock(stats_mutex_);
        last_render_frame_time_ = {};
    }
}

void AudioApmProcessor::SetStreamDelayMs(int delay_ms) {
    const int clamped = (std::max)(0, delay_ms);
    std::lock_guard<std::mutex> lock(mutex_);
    stream_delay_ms_ = clamped;
    if (apm_) {
        apm_->set_stream_delay_ms(stream_delay_ms_);
    }
}

int AudioApmProcessor::StreamDelayMs() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (apm_ && stream_delay_ms_ > 0) {
        const int reported = apm_->stream_delay_ms();
        return reported > 0 ? reported : stream_delay_ms_;
    }
    return apm_ ? apm_->stream_delay_ms() : stream_delay_ms_;
}

bool AudioApmProcessor::HasActiveRenderReference(int64_t max_age_ms) const {
    std::lock_guard<std::mutex> config_lock(mutex_);
    if (!config_.enable_aec) return false;
    std::lock_guard<std::mutex> lock(stats_mutex_);
    if (last_render_frame_time_ == std::chrono::steady_clock::time_point{}) {
        return false;
    }
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - last_render_frame_time_).count();
    return elapsed >= 0 && elapsed <= max_age_ms;
}

} // namespace livekit
