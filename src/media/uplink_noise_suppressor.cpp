// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "uplink_noise_suppressor.h"

#include "modules/audio_processing/audio_buffer.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <limits.h>
#else
#include <unistd.h>
#endif

namespace livekit {
namespace {

std::string ToLowerAscii(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

std::string ReadEnvironmentVariable(const char* name) {
    if (!name || !*name) {
        return {};
    }
#if defined(_WIN32)
    DWORD needed = GetEnvironmentVariableA(name, nullptr, 0);
    if (needed <= 1) {
        return {};
    }
    std::string buf(needed, '\0');
    DWORD written = GetEnvironmentVariableA(name, buf.data(), needed);
    if (written == 0 || written >= needed) {
        return {};
    }
    buf.resize(written);
    return buf;
#else
    const char* raw = std::getenv(name);
    return raw ? std::string(raw) : std::string{};
#endif
}

std::string PathToUtf8(const std::filesystem::path& path) {
    const auto u8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::filesystem::path Utf8ToPath(const std::string& utf8) {
    return std::filesystem::path(
        reinterpret_cast<const char8_t*>(utf8.data()),
        reinterpret_cast<const char8_t*>(utf8.data() + utf8.size()));
}

std::string ResolveExecutableDirectory() {
    std::error_code ec;
#if defined(_WIN32)
    std::wstring buf(512, L'\0');
    for (;;) {
        const DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) {
            return {};
        }
        if (len < buf.size()) {
            buf.resize(len);
            return PathToUtf8(std::filesystem::path(buf).parent_path());
        }
        if (buf.size() >= 32768) {
            return {};
        }
        buf.resize(buf.size() * 2);
    }
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    if (size == 0) {
        return {};
    }
    std::string buf(size, '\0');
    if (_NSGetExecutablePath(buf.data(), &size) != 0) {
        return {};
    }
    return PathToUtf8(std::filesystem::path(buf.c_str()).parent_path());
#else
    std::string buf(4096, '\0');
    const ssize_t len = readlink("/proc/self/exe", buf.data(), buf.size() - 1);
    if (len <= 0) {
        return {};
    }
    buf.resize(static_cast<size_t>(len));
    return PathToUtf8(std::filesystem::path(buf).parent_path());
#endif
}

bool HasParentTraversal(const std::filesystem::path& path) {
    for (const auto& part : path) {
        if (part == "..") {
            return true;
        }
    }
    return false;
}

bool IsSafeRegularPluginFile(const std::string& raw_path, std::filesystem::path& out_path) {
    if (raw_path.empty()) {
        return false;
    }
    try {
        std::filesystem::path p = Utf8ToPath(raw_path);
        if (HasParentTraversal(p)) {
            return false;
        }
        std::error_code ec;
        if (!std::filesystem::exists(p, ec) || ec) {
            return false;
        }
        if (!std::filesystem::is_regular_file(p, ec) || ec) {
            return false;
        }
        out_path = std::filesystem::weakly_canonical(p, ec);
        if (ec || out_path.empty()) {
            out_path = p.lexically_normal();
        }
        return true;
    } catch (...) {
        return false;
    }
}

std::string SafePluginLabelFromPath(const std::filesystem::path& path) {
    const std::string fname = PathToUtf8(path.filename());
    return fname.empty() ? std::string("external-plugin") : fname;
}

int16_t FloatS16ToInt16(float value) noexcept {
    if (value >= 32767.0f) {
        return 32767;
    }
    if (value <= -32768.0f) {
        return -32768;
    }
    return static_cast<int16_t>(std::lround(value));
}

float ClampFloatS16(float value) noexcept {
    return std::clamp(value, -32768.0f, 32767.0f);
}

struct ResolvedPlugin {
    std::shared_ptr<AudioFilterPlugin> plugin;
    std::string plugin_id;
    std::string error_code;
};

ResolvedPlugin ResolveOrLoadPlugin(
    const std::string& explicit_module_id,
    const std::string& explicit_library_path,
    const std::string& on_load_options_json) {
    ResolvedPlugin resolved;
    auto& registry = AudioFilterPluginRegistry::Instance();

    if (!explicit_module_id.empty()) {
        if (auto p = registry.get(explicit_module_id)) {
            resolved.plugin = std::move(p);
            resolved.plugin_id = explicit_module_id;
            return resolved;
        }
    }

    auto try_load_path = [&](const std::string& candidate_path, bool report_invalid_as_error) -> bool {
        if (candidate_path.empty()) {
            return false;
        }
        std::filesystem::path safe_path;
        if (!IsSafeRegularPluginFile(candidate_path, safe_path)) {
            if (report_invalid_as_error && resolved.error_code.empty()) {
                resolved.error_code = "plugin_path_invalid";
            }
            return false;
        }
        const std::string key = "path:" + PathToUtf8(safe_path);
        if (auto cached = registry.get(key)) {
            resolved.plugin = std::move(cached);
            resolved.plugin_id = SafePluginLabelFromPath(safe_path);
            return true;
        }
        try {
            auto loaded = AudioFilterPlugin::load(
                PathToUtf8(safe_path),
                {},
                on_load_options_json.empty() ? std::string("{}") : on_load_options_json);
            if (loaded) {
                registry.registerPlugin(key, loaded);
                resolved.plugin = std::move(loaded);
                resolved.plugin_id = SafePluginLabelFromPath(safe_path);
                return true;
            }
        } catch (...) {
            if (resolved.error_code.empty()) {
                resolved.error_code = "plugin_load_failed";
            }
            return false;
        }
        if (resolved.error_code.empty()) {
            resolved.error_code = "plugin_load_failed";
        }
        return false;
    };

    if (!explicit_library_path.empty()) {
        if (try_load_path(explicit_library_path, true)) {
            return resolved;
        }
        return resolved;
    }

    const AudioFilterPluginDiscoveryPolicy discovery_policy =
        GetAudioFilterPluginDiscoveryPolicy();
    if (discovery_policy.allow_env_override) {
        const std::string env_path = ReadEnvironmentVariable("COHAVORA_AUDIO_FILTER_PLUGIN");
        if (!env_path.empty() && try_load_path(env_path, true)) {
            return resolved;
        }
    }

    const std::string first_registered = registry.firstModuleId();
    if (!first_registered.empty()) {
        if (auto p = registry.get(first_registered)) {
            resolved.plugin = std::move(p);
            resolved.plugin_id = first_registered;
            return resolved;
        }
    }

    if (discovery_policy.allow_filesystem_scan) {
        const std::string default_path = DiscoverDefaultAudioFilterPluginPath();
        if (!default_path.empty()) {
            try_load_path(default_path, false);
        }
    }

    if (!resolved.plugin && resolved.error_code.empty()) {
        resolved.error_code = "plugin_not_found";
    }
    return resolved;
}

class WebRtcUplinkPostProcessor final : public webrtc::CustomProcessing {
public:
    WebRtcUplinkPostProcessor(
        std::shared_ptr<UplinkNoiseSuppressor> suppressor,
        std::function<void()> on_fallback_tripped)
        : suppressor_(std::move(suppressor)),
          on_fallback_tripped_(std::move(on_fallback_tripped)) {}

    void Initialize(int sample_rate_hz, int num_channels) override {
        sample_rate_hz_ = sample_rate_hz;
        num_channels_ = num_channels;
    }

    void Process(webrtc::AudioBuffer* audio) override {
        if (!suppressor_ || !audio || sample_rate_hz_ <= 0 ||
            audio->num_channels() == 0 || audio->num_frames() == 0) {
            return;
        }
        bool tripped_fallback = false;
        suppressor_->ProcessFloatS16Deinterleaved(
            audio->channels(),
            sample_rate_hz_,
            audio->num_channels(),
            audio->num_frames(),
            &tripped_fallback);
        if (tripped_fallback && on_fallback_tripped_) {
            on_fallback_tripped_();
        }
    }

    std::string ToString() const override {
        return "CohavoraWebRtcUplinkPostProcessor";
    }

private:
    std::shared_ptr<UplinkNoiseSuppressor> suppressor_;
    std::function<void()> on_fallback_tripped_;
    int sample_rate_hz_ = 48000;
    int num_channels_ = 1;
};

} // namespace

const char* ToString(NoiseSuppressionMode mode) noexcept {
    switch (mode) {
    case NoiseSuppressionMode::Off:
        return "off";
    case NoiseSuppressionMode::Standard:
        return "standard";
    case NoiseSuppressionMode::AiEnhanced:
        return "ai";
    }
    return "standard";
}

NoiseSuppressionMode ParseNoiseSuppressionMode(const std::string& value) noexcept {
    const std::string lower = ToLowerAscii(value);
    if (lower == "off" || lower == "disabled" || lower == "false" || lower == "0") {
        return NoiseSuppressionMode::Off;
    }
    if (lower == "ai" || lower == "ai_enhanced" || lower == "ai-enhanced" || lower == "enhanced") {
        return NoiseSuppressionMode::AiEnhanced;
    }
    return NoiseSuppressionMode::Standard;
}

const char* ToString(ActiveNoiseSuppressionBackend backend) noexcept {
    switch (backend) {
    case ActiveNoiseSuppressionBackend::Disabled:
        return "disabled";
    case ActiveNoiseSuppressionBackend::WebRtcApmHigh:
        return "webrtc_apm_high";
    case ActiveNoiseSuppressionBackend::WebRtcApmVeryHighFallback:
        return "webrtc_apm_very_high_fallback";
    case ActiveNoiseSuppressionBackend::AiFilterPlugin:
        return "ai_filter_plugin";
    }
    return "disabled";
}

namespace {

std::atomic<bool> g_allow_plugin_filesystem_scan{false};
std::atomic<bool> g_allow_plugin_env_override{false};

} // namespace

void SetAudioFilterPluginDiscoveryPolicy(AudioFilterPluginDiscoveryPolicy policy) noexcept {
    g_allow_plugin_filesystem_scan.store(policy.allow_filesystem_scan, std::memory_order_release);
    g_allow_plugin_env_override.store(policy.allow_env_override, std::memory_order_release);
}

AudioFilterPluginDiscoveryPolicy GetAudioFilterPluginDiscoveryPolicy() noexcept {
    return AudioFilterPluginDiscoveryPolicy{
        g_allow_plugin_filesystem_scan.load(std::memory_order_acquire),
        g_allow_plugin_env_override.load(std::memory_order_acquire),
    };
}

std::string DiscoverDefaultAudioFilterPluginPath(const std::string& app_dir) {
    std::string base_dir = app_dir.empty() ? ResolveExecutableDirectory() : app_dir;
    if (base_dir.empty()) {
        return {};
    }
    std::filesystem::path dir = Utf8ToPath(base_dir) / "audio_filters";
#if defined(_WIN32)
    const char* candidates[] = {"cohavora-audio-filter.dll", "livekit-audio-filter.dll"};
#elif defined(__APPLE__)
    const char* candidates[] = {"libcohavora-audio-filter.dylib", "liblivekit-audio-filter.dylib"};
#else
    const char* candidates[] = {"libcohavora-audio-filter.so", "liblivekit-audio-filter.so"};
#endif
    for (const char* name : candidates) {
        std::filesystem::path candidate = dir / name;
        std::filesystem::path safe;
        if (IsSafeRegularPluginFile(PathToUtf8(candidate), safe)) {
            return PathToUtf8(safe);
        }
    }
    return {};
}

UplinkNoiseSuppressionStatus ProbeAiNoiseFilterAvailability(
    const std::string& explicit_module_id,
    const std::string& explicit_library_path) {
    UplinkNoiseSuppressionStatus st;
    st.requested_mode = NoiseSuppressionMode::AiEnhanced;

    auto& registry = AudioFilterPluginRegistry::Instance();
    if (!explicit_module_id.empty() && registry.has(explicit_module_id)) {
        st.active_backend = ActiveNoiseSuppressionBackend::AiFilterPlugin;
        st.active_plugin_id = explicit_module_id;
        return st;
    }

    if (!explicit_library_path.empty()) {
        std::filesystem::path safe;
        if (!IsSafeRegularPluginFile(explicit_library_path, safe)) {
            st.active_backend = ActiveNoiseSuppressionBackend::WebRtcApmVeryHighFallback;
            st.last_error_code = "plugin_path_invalid";
            return st;
        }
        st.active_backend = ActiveNoiseSuppressionBackend::AiFilterPlugin;
        st.active_plugin_id = SafePluginLabelFromPath(safe);
        return st;
    }

    const AudioFilterPluginDiscoveryPolicy discovery_policy =
        GetAudioFilterPluginDiscoveryPolicy();
    if (discovery_policy.allow_env_override) {
        const std::string env_path = ReadEnvironmentVariable("COHAVORA_AUDIO_FILTER_PLUGIN");
        if (!env_path.empty()) {
            std::filesystem::path safe;
            if (IsSafeRegularPluginFile(env_path, safe)) {
                st.active_backend = ActiveNoiseSuppressionBackend::AiFilterPlugin;
                st.active_plugin_id = SafePluginLabelFromPath(safe);
                return st;
            }
        }
    }

    const std::string registered_id = registry.firstModuleId();
    if (!registered_id.empty()) {
        st.active_backend = ActiveNoiseSuppressionBackend::AiFilterPlugin;
        st.active_plugin_id = registered_id;
        return st;
    }

    if (discovery_policy.allow_filesystem_scan) {
        const std::string default_path = DiscoverDefaultAudioFilterPluginPath();
        if (!default_path.empty()) {
            std::filesystem::path p = Utf8ToPath(default_path);
            st.active_backend = ActiveNoiseSuppressionBackend::AiFilterPlugin;
            st.active_plugin_id = SafePluginLabelFromPath(p);
            return st;
        }
    }

    st.active_backend = ActiveNoiseSuppressionBackend::WebRtcApmVeryHighFallback;
    st.last_error_code = "plugin_not_found";
    return st;
}

UplinkNoiseSuppressionStatus UplinkNoiseSuppressor::Configure(const UplinkNoiseSuppressionConfig& config) {
    std::lock_guard<std::mutex> lock(mutex_);
    sessions_.clear();
    plugin_.reset();
    configured_sample_rate_ = 0;
    configured_num_channels_ = 0;
    configured_samples_per_channel_ = 0;
    consecutive_errors_ = 0;
    plugin_faulted_ = false;
    last_error_code_.clear();
    active_plugin_id_.clear();
    config_ = config;

    if (config_.mode == NoiseSuppressionMode::Off) {
        active_backend_ = ActiveNoiseSuppressionBackend::Disabled;
    } else if (config_.mode == NoiseSuppressionMode::Standard) {
        active_backend_ = ActiveNoiseSuppressionBackend::WebRtcApmHigh;
    } else {
        ResolvedPlugin resolved = ResolveOrLoadPlugin(
            config_.plugin_module_id,
            config_.plugin_library_path,
            config_.plugin_options_json);
        if (resolved.plugin) {
            plugin_ = std::move(resolved.plugin);
            active_plugin_id_ = std::move(resolved.plugin_id);
            active_backend_ = ActiveNoiseSuppressionBackend::AiFilterPlugin;
        } else {
            active_backend_ = ActiveNoiseSuppressionBackend::WebRtcApmVeryHighFallback;
            last_error_code_ = resolved.error_code.empty()
                ? std::string("plugin_not_found")
                : resolved.error_code;
        }
    }

    UplinkNoiseSuppressionStatus out;
    out.requested_mode = config_.mode;
    out.active_backend = active_backend_;
    out.active_plugin_id = active_plugin_id_;
    out.plugin_frames_processed = plugin_frames_processed_;
    out.fallback_frames_processed = fallback_frames_processed_;
    out.plugin_errors = plugin_errors_;
    out.plugin_faulted = plugin_faulted_;
    out.last_error_code = last_error_code_;
    return out;
}

void UplinkNoiseSuppressor::Reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    sessions_.clear();
    configured_sample_rate_ = 0;
    configured_num_channels_ = 0;
    configured_samples_per_channel_ = 0;
}

UplinkNoiseSuppressionStatus UplinkNoiseSuppressor::status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    UplinkNoiseSuppressionStatus out;
    out.requested_mode = config_.mode;
    out.active_backend = active_backend_;
    out.active_plugin_id = active_plugin_id_;
    out.plugin_frames_processed = plugin_frames_processed_;
    out.fallback_frames_processed = fallback_frames_processed_;
    out.plugin_errors = plugin_errors_;
    out.plugin_faulted = plugin_faulted_;
    out.last_error_code = last_error_code_;
    return out;
}

void UplinkNoiseSuppressor::RecordNonPluginFrame() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (active_backend_ != ActiveNoiseSuppressionBackend::Disabled &&
        active_backend_ != ActiveNoiseSuppressionBackend::AiFilterPlugin) {
        ++fallback_frames_processed_;
    }
}

void UplinkNoiseSuppressor::tripCircuitBreakerLocked(const char* error_code, bool* tripped_fallback) {
    sessions_.clear();
    plugin_.reset();
    plugin_faulted_ = true;
    active_plugin_id_.clear();
    active_backend_ = ActiveNoiseSuppressionBackend::WebRtcApmVeryHighFallback;
    last_error_code_ = error_code ? std::string(error_code) : std::string("plugin_faulted");
    if (tripped_fallback) {
        *tripped_fallback = true;
    }
}

bool UplinkNoiseSuppressor::ensureSessionsAndScratchLocked(
    int sample_rate_hz,
    size_t num_channels,
    size_t samples_per_channel,
    bool* tripped_fallback) {
    if (!plugin_) {
        tripCircuitBreakerLocked("plugin_missing", tripped_fallback);
        return false;
    }

    if (configured_sample_rate_ == sample_rate_hz &&
        configured_num_channels_ == num_channels &&
        configured_samples_per_channel_ == samples_per_channel &&
        sessions_.size() == num_channels) {
        return true;
    }

    sessions_.clear();
    configured_sample_rate_ = sample_rate_hz;
    configured_num_channels_ = num_channels;
    configured_samples_per_channel_ = samples_per_channel;

    mono_in_i16_.resize(samples_per_channel);
    mono_out_i16_.resize(samples_per_channel);
    interleaved_scratch_i16_.resize(samples_per_channel * num_channels);
    mono_in_f32_.resize(samples_per_channel);
    mono_out_f32_.resize(samples_per_channel);
    deinterleaved_scratch_f32_.resize(samples_per_channel * num_channels);

    const std::string& opts = config_.plugin_options_json.empty()
        ? std::string("{}")
        : config_.plugin_options_json;

    try {
        for (size_t ch = 0; ch < num_channels; ++ch) {
            auto session = plugin_->createSession(
                static_cast<uint32_t>(sample_rate_hz),
                static_cast<uint32_t>(sample_rate_hz),
                opts,
                config_.stream_info);
            if (!session) {
                ++plugin_errors_;
                tripCircuitBreakerLocked("session_create_failed", tripped_fallback);
                return false;
            }
            sessions_.push_back(std::move(session));
        }
    } catch (...) {
        ++plugin_errors_;
        tripCircuitBreakerLocked("session_create_threw", tripped_fallback);
        return false;
    }
    return true;
}

bool UplinkNoiseSuppressor::ProcessInt16InPlace(
    int16_t* interleaved_pcm,
    int sample_rate_hz,
    int num_channels,
    size_t samples_per_channel,
    bool* tripped_fallback) {
    if (tripped_fallback) {
        *tripped_fallback = false;
    }
    if (!interleaved_pcm || sample_rate_hz <= 0 || num_channels <= 0 || samples_per_channel == 0) {
        return false;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (active_backend_ != ActiveNoiseSuppressionBackend::AiFilterPlugin) {
        if (active_backend_ != ActiveNoiseSuppressionBackend::Disabled) {
            ++fallback_frames_processed_;
        }
        return false;
    }

    const size_t ch_count = static_cast<size_t>(num_channels);
    if (!ensureSessionsAndScratchLocked(sample_rate_hz, ch_count, samples_per_channel, tripped_fallback)) {
        ++fallback_frames_processed_;
        return false;
    }

    bool ok = true;
    try {
        if (ch_count == 1) {
            std::memcpy(mono_in_i16_.data(), interleaved_pcm, samples_per_channel * sizeof(int16_t));
            ok = sessions_[0]->processInt16(
                mono_in_i16_.data(),
                samples_per_channel,
                mono_out_i16_.data(),
                samples_per_channel);
            if (ok) {
                std::memcpy(interleaved_pcm, mono_out_i16_.data(), samples_per_channel * sizeof(int16_t));
            }
        } else {
            for (size_t ch = 0; ch < ch_count; ++ch) {
                for (size_t i = 0; i < samples_per_channel; ++i) {
                    mono_in_i16_[i] = interleaved_pcm[i * ch_count + ch];
                }
                if (!sessions_[ch]->processInt16(
                        mono_in_i16_.data(),
                        samples_per_channel,
                        mono_out_i16_.data(),
                        samples_per_channel)) {
                    ok = false;
                    break;
                }
                for (size_t i = 0; i < samples_per_channel; ++i) {
                    interleaved_scratch_i16_[i * ch_count + ch] = mono_out_i16_[i];
                }
            }
            if (ok) {
                std::memcpy(
                    interleaved_pcm,
                    interleaved_scratch_i16_.data(),
                    samples_per_channel * ch_count * sizeof(int16_t));
            }
        }
    } catch (...) {
        ok = false;
    }

    if (!ok) {
        ++plugin_errors_;
        ++consecutive_errors_;
        ++fallback_frames_processed_;
        if (consecutive_errors_ >= kCircuitBreakerErrorThreshold) {
            tripCircuitBreakerLocked("process_failed", tripped_fallback);
        }
        return false;
    }

    consecutive_errors_ = 0;
    ++plugin_frames_processed_;
    return true;
}

bool UplinkNoiseSuppressor::ProcessFloatS16Deinterleaved(
    float* const* channel_ptrs,
    int sample_rate_hz,
    size_t num_channels,
    size_t samples_per_channel,
    bool* tripped_fallback) {
    if (tripped_fallback) {
        *tripped_fallback = false;
    }
    if (!channel_ptrs || sample_rate_hz <= 0 || num_channels == 0 || samples_per_channel == 0) {
        return false;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (active_backend_ != ActiveNoiseSuppressionBackend::AiFilterPlugin) {
        if (active_backend_ != ActiveNoiseSuppressionBackend::Disabled) {
            ++fallback_frames_processed_;
        }
        return false;
    }

    if (!ensureSessionsAndScratchLocked(sample_rate_hz, num_channels, samples_per_channel, tripped_fallback)) {
        ++fallback_frames_processed_;
        return false;
    }

    const bool use_float_api = plugin_->hasFloatProcessing();
    bool ok = true;
    try {
        for (size_t ch = 0; ch < num_channels; ++ch) {
            const float* src = channel_ptrs[ch];
            if (!src) {
                ok = false;
                break;
            }
            float* dst = deinterleaved_scratch_f32_.data() + ch * samples_per_channel;
            if (use_float_api) {
                constexpr float kInvS16 = 1.0f / 32768.0f;
                for (size_t i = 0; i < samples_per_channel; ++i) {
                    mono_in_f32_[i] = src[i] * kInvS16;
                }
                if (!sessions_[ch]->processFloat(
                        mono_in_f32_.data(),
                        samples_per_channel,
                        mono_out_f32_.data(),
                        samples_per_channel)) {
                    ok = false;
                    break;
                }
                for (size_t i = 0; i < samples_per_channel; ++i) {
                    dst[i] = ClampFloatS16(mono_out_f32_[i] * 32768.0f);
                }
            } else {
                for (size_t i = 0; i < samples_per_channel; ++i) {
                    mono_in_i16_[i] = FloatS16ToInt16(src[i]);
                }
                if (!sessions_[ch]->processInt16(
                        mono_in_i16_.data(),
                        samples_per_channel,
                        mono_out_i16_.data(),
                        samples_per_channel)) {
                    ok = false;
                    break;
                }
                for (size_t i = 0; i < samples_per_channel; ++i) {
                    dst[i] = static_cast<float>(mono_out_i16_[i]);
                }
            }
        }
        if (ok) {
            for (size_t ch = 0; ch < num_channels; ++ch) {
                if (channel_ptrs[ch]) {
                    std::memcpy(
                        channel_ptrs[ch],
                        deinterleaved_scratch_f32_.data() + ch * samples_per_channel,
                        samples_per_channel * sizeof(float));
                }
            }
        }
    } catch (...) {
        ok = false;
    }

    if (!ok) {
        ++plugin_errors_;
        ++consecutive_errors_;
        ++fallback_frames_processed_;
        if (consecutive_errors_ >= kCircuitBreakerErrorThreshold) {
            tripCircuitBreakerLocked("process_failed", tripped_fallback);
        }
        return false;
    }

    consecutive_errors_ = 0;
    ++plugin_frames_processed_;
    return true;
}

std::unique_ptr<webrtc::CustomProcessing> CreateWebRtcUplinkPostProcessor(
    std::shared_ptr<UplinkNoiseSuppressor> suppressor,
    std::function<void()> on_fallback_tripped) {
    return std::make_unique<WebRtcUplinkPostProcessor>(
        std::move(suppressor),
        std::move(on_fallback_tripped));
}

} // namespace livekit
