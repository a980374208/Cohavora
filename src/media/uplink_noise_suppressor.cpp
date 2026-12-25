// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "uplink_noise_suppressor.h"

#include "../plugin/builtin/builtin_audio_denoise_plugin.h"
#include "../plugin/plugin_host.h"
#include "modules/audio_processing/audio_buffer.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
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
#include <TargetConditionals.h>
#include <mach-o/dyld.h>
#include <limits.h>
#else
#include <unistd.h>
#endif

#include "../plugin/plugin_safe_mode.h"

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
        if (!p.is_absolute() || HasParentTraversal(p)) {
            return false;
        }
        std::error_code ec;
        if (!std::filesystem::exists(p, ec) || ec) {
            return false;
        }
        if (std::filesystem::is_symlink(p, ec) || ec) {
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

bool IsBuiltinAudioModuleAlias(const std::string& module_id) {
    return module_id == cohavora::plugin::kBuiltinAudioDenoisePluginId ||
           module_id == "builtin.rnnoise" ||
           module_id == "builtin.gtcrn";
}

struct ResolvedPlugin {
    std::shared_ptr<AudioFilterPlugin> legacy_plugin;
    const cohavora_audio_effect_descriptor_v1* c11_desc = nullptr;
    cohavora::plugin::PluginHost::ScopedLease c11_lease;
    std::string plugin_id;
    std::string error_code;
};

bool IsAudioPluginAdmitted(
    const std::string& plugin_id,
    bool is_legacy_unverified,
    bool e2ee_required) {
    if (is_legacy_unverified) {
        return cohavora::plugin::PluginSafeMode::Instance().CheckAdmission(
                   plugin_id, false, false, e2ee_required) == COHAVORA_PLUGIN_OK;
    }
    auto& host = cohavora::plugin::PluginHost::Instance();
    bool is_builtin = (plugin_id == cohavora::plugin::kBuiltinAudioDenoisePluginId);
    bool is_signed = false;
    for (const auto& entry : host.ListCatalog()) {
        if (entry.plugin_id == plugin_id) {
            is_builtin = is_builtin || entry.is_builtin;
            is_signed = entry.is_signed_verified;
            break;
        }
    }
    return cohavora::plugin::PluginSafeMode::Instance().CheckAdmission(
               plugin_id, is_builtin, is_signed, e2ee_required) == COHAVORA_PLUGIN_OK;
}

ResolvedPlugin ResolveOrLoadPlugin(
    const UplinkNoiseSuppressionConfig& cfg) {
    ResolvedPlugin resolved;
    auto& registry = AudioFilterPluginRegistry::Instance();
    auto& host = cohavora::plugin::PluginHost::Instance();

    if (!cfg.plugin_module_id.empty()) {
        if (auto p = registry.get(cfg.plugin_module_id)) {
            if (!IsAudioPluginAdmitted(cfg.plugin_module_id, /*is_legacy_unverified=*/true, cfg.e2ee_required)) {
                resolved.error_code = "e2ee_unsigned_plugin_blocked";
                return resolved;
            }
            resolved.legacy_plugin = std::move(p);
            resolved.plugin_id = cfg.plugin_module_id;
            return resolved;
        }
        if (IsBuiltinAudioModuleAlias(cfg.plugin_module_id)) {
            host.RegisterBuiltinPlugins();
            auto lease = host.AcquireLease();
            if (const auto* desc = host.FindAudioProcessor(
                    cohavora::plugin::kBuiltinAudioDenoisePluginId)) {
                resolved.c11_desc = desc;
                resolved.c11_lease = std::move(lease);
                resolved.plugin_id = cohavora::plugin::kBuiltinAudioDenoisePluginId;
                return resolved;
            }
        }
        auto lease = host.AcquireLease();
        if (const auto* desc = host.FindAudioProcessor(cfg.plugin_module_id)) {
            if (!IsAudioPluginAdmitted(cfg.plugin_module_id, /*is_legacy_unverified=*/false, cfg.e2ee_required)) {
                resolved.error_code = "e2ee_unsigned_plugin_blocked";
                return resolved;
            }
            resolved.c11_desc = desc;
            resolved.c11_lease = std::move(lease);
            resolved.plugin_id = cfg.plugin_module_id;
            return resolved;
        }
        resolved.error_code = "plugin_not_found";
        return resolved;
    }

    auto try_load_path = [&](const std::string& candidate_path, bool report_invalid_as_error) -> bool {
        if (candidate_path.empty()) {
            return false;
        }
#if defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
        (void)report_invalid_as_error;
        resolved.error_code = "ios_external_dlopen_disabled";
        return false;
#else
        std::filesystem::path safe_path;
        if (!IsSafeRegularPluginFile(candidate_path, safe_path)) {
            if (report_invalid_as_error && resolved.error_code.empty()) {
                resolved.error_code = "plugin_path_invalid";
            }
            return false;
        }

        const std::string utf8_safe = PathToUtf8(safe_path);
        // Prefer pure C11 PluginHost loader first (with anti-hijack & E2EE checks).
        {
            std::string loaded_id;
            std::string load_err;
            const auto rc = host.LoadExternalPlugin(
                utf8_safe, cfg.e2ee_required, false, &loaded_id, &load_err);
            if (rc == COHAVORA_PLUGIN_OK && !loaded_id.empty()) {
                auto lease = host.AcquireLease();
                if (const auto* desc = host.FindAudioProcessor(loaded_id)) {
                    resolved.c11_desc = desc;
                    resolved.c11_lease = std::move(lease);
                    resolved.plugin_id = loaded_id;
                    return true;
                }
            }
            if (rc == COHAVORA_PLUGIN_E2EE_BLOCKED) {
                resolved.error_code = "e2ee_unsigned_plugin_blocked";
                return false;
            }
            if (rc != COHAVORA_PLUGIN_ABI_MISMATCH || load_err != "plugin_entry_missing") {
                if (report_invalid_as_error && resolved.error_code.empty()) {
                    resolved.error_code = !load_err.empty() ? load_err : "plugin_verify_failed";
                }
                return false;
            }
        }

        if (cfg.e2ee_required) {
            if (resolved.error_code.empty()) {
                resolved.error_code = "e2ee_unsigned_plugin_blocked";
            }
            return false;
        }

        const std::string legacy_label = SafePluginLabelFromPath(safe_path);
        if (!IsAudioPluginAdmitted(legacy_label, /*is_legacy_unverified=*/true, cfg.e2ee_required)) {
            if (resolved.error_code.empty()) {
                resolved.error_code = "plugin_safe_mode_blocked";
            }
            return false;
        }

        const std::string key = "path:" + utf8_safe;
        if (auto cached = registry.get(key)) {
            resolved.legacy_plugin = std::move(cached);
            resolved.plugin_id = SafePluginLabelFromPath(safe_path);
            return true;
        }
        try {
            auto loaded = AudioFilterPlugin::load(
                utf8_safe,
                {},
                cfg.plugin_options_json.empty() ? std::string("{}") : cfg.plugin_options_json);
            if (loaded) {
                registry.registerPlugin(key, loaded);
                resolved.legacy_plugin = std::move(loaded);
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
#endif
    };

    if (!cfg.plugin_library_path.empty()) {
        try_load_path(cfg.plugin_library_path, true);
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
            if (IsAudioPluginAdmitted(first_registered, /*is_legacy_unverified=*/true, cfg.e2ee_required)) {
                resolved.legacy_plugin = std::move(p);
                resolved.plugin_id = first_registered;
                return resolved;
            }
            if (resolved.error_code.empty()) {
                resolved.error_code = "e2ee_unsigned_plugin_blocked";
            }
        }
    }

    const std::string active_c11_id = host.ActiveAudioProcessorId();
    if (!active_c11_id.empty()) {
        auto lease = host.AcquireLease();
        if (const auto* desc = host.FindAudioProcessor(active_c11_id)) {
            if (IsAudioPluginAdmitted(active_c11_id, /*is_legacy_unverified=*/false, cfg.e2ee_required)) {
                resolved.c11_desc = desc;
                resolved.c11_lease = std::move(lease);
                resolved.plugin_id = active_c11_id;
                return resolved;
            }
            if (resolved.error_code.empty()) {
                resolved.error_code = "e2ee_unsigned_plugin_blocked";
            }
        }
    }

    if (discovery_policy.allow_filesystem_scan) {
        const std::string default_path = DiscoverDefaultAudioFilterPluginPath();
        if (!default_path.empty() && try_load_path(default_path, false)) {
            return resolved;
        }
    }

    if (cfg.allow_builtin_fallback) {
        host.RegisterBuiltinPlugins();
        auto lease = host.AcquireLease();
        if (const auto* desc = host.FindAudioProcessor(
                cohavora::plugin::kBuiltinAudioDenoisePluginId)) {
            resolved.c11_desc = desc;
            resolved.c11_lease = std::move(lease);
            resolved.plugin_id = cohavora::plugin::kBuiltinAudioDenoisePluginId;
            return resolved;
        }
    }

    if (!resolved.legacy_plugin && !resolved.c11_desc && resolved.error_code.empty()) {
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
    auto& host = cohavora::plugin::PluginHost::Instance();

    if (!explicit_module_id.empty()) {
        if (registry.has(explicit_module_id)) {
            st.active_backend = ActiveNoiseSuppressionBackend::AiFilterPlugin;
            st.active_plugin_id = explicit_module_id;
            return st;
        }
        if (IsBuiltinAudioModuleAlias(explicit_module_id)) {
            host.RegisterBuiltinPlugins();
        }
        if (host.FindAudioProcessor(explicit_module_id) ||
            (IsBuiltinAudioModuleAlias(explicit_module_id) &&
             host.FindAudioProcessor(cohavora::plugin::kBuiltinAudioDenoisePluginId))) {
            st.active_backend = ActiveNoiseSuppressionBackend::AiFilterPlugin;
            st.active_plugin_id = IsBuiltinAudioModuleAlias(explicit_module_id)
                ? cohavora::plugin::kBuiltinAudioDenoisePluginId
                : explicit_module_id;
            return st;
        }
        st.active_backend = ActiveNoiseSuppressionBackend::WebRtcApmVeryHighFallback;
        st.last_error_code = "plugin_not_found";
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

    const std::string active_c11_id = host.ActiveAudioProcessorId();
    if (!active_c11_id.empty()) {
        st.active_backend = ActiveNoiseSuppressionBackend::AiFilterPlugin;
        st.active_plugin_id = active_c11_id;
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

UplinkNoiseSuppressor::~UplinkNoiseSuppressor() {
    std::lock_guard<std::mutex> lock(mutex_);
    releaseActiveC11InstanceLocked();
    sessions_.clear();
    plugin_.reset();
    shrinkScratchBuffersLocked();
}

void UplinkNoiseSuppressor::releaseActiveC11InstanceLocked() {
    if (c11_instance_ && c11_desc_) {
        if (c11_desc_->deactivate) {
            c11_desc_->deactivate(c11_instance_);
        }
        if (c11_desc_->destroy_instance) {
            c11_desc_->destroy_instance(c11_instance_);
        }
    }
    c11_instance_ = nullptr;
    c11_desc_ = nullptr;
    c11_host_lease_.Release();
}

void UplinkNoiseSuppressor::shrinkScratchBuffersLocked() {
    std::vector<int16_t>{}.swap(mono_in_i16_);
    std::vector<int16_t>{}.swap(mono_out_i16_);
    std::vector<int16_t>{}.swap(interleaved_scratch_i16_);
    std::vector<float>{}.swap(mono_in_f32_);
    std::vector<float>{}.swap(mono_out_f32_);
    std::vector<float>{}.swap(deinterleaved_scratch_f32_);
}

UplinkNoiseSuppressionStatus UplinkNoiseSuppressor::Configure(const UplinkNoiseSuppressionConfig& config) {
    const uint64_t my_gen = configure_generation_.fetch_add(1, std::memory_order_acq_rel) + 1;

    cohavora::plugin::PluginHost::ScopedLease old_c11_lease;
    const cohavora_audio_effect_descriptor_v1* old_c11_desc = nullptr;
    void* old_c11_instance = nullptr;
    std::vector<std::unique_ptr<AudioFilterSession>> old_sessions;
    std::shared_ptr<AudioFilterPlugin> old_plugin;

    auto release_retired = [&]() {
        if (old_c11_instance && old_c11_desc) {
            if (old_c11_desc->deactivate) {
                old_c11_desc->deactivate(old_c11_instance);
            }
            if (old_c11_desc->destroy_instance) {
                old_c11_desc->destroy_instance(old_c11_instance);
            }
        }
        old_c11_instance = nullptr;
        old_c11_desc = nullptr;
        old_sessions.clear();
        old_plugin.reset();
        old_c11_lease.Release();
    };

    auto make_status_locked = [&]() {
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
    };

    auto detach_active_locked = [&]() {
        old_c11_instance = c11_instance_;
        old_c11_desc = c11_desc_;
        old_c11_lease = std::move(c11_host_lease_);
        c11_instance_ = nullptr;
        c11_desc_ = nullptr;
        old_sessions = std::move(sessions_);
        sessions_.clear();
        old_plugin = std::move(plugin_);
    };

    // Load/resolve external AI filter plugins outside mutex_ so realtime audio
    // capture threads are never stalled on LoadLibrary/dlopen or filesystem I/O.
    ResolvedPlugin resolved;
    uint64_t start_e2ee_epoch = 0;
    if (config.mode == NoiseSuppressionMode::AiEnhanced) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            start_e2ee_epoch = e2ee_epoch_;
            if (config.e2ee_required &&
                active_backend_ == ActiveNoiseSuppressionBackend::AiFilterPlugin &&
                active_plugin_id_ != cohavora::plugin::kBuiltinAudioDenoisePluginId) {
                detach_active_locked();
                configured_sample_rate_ = 0;
                configured_num_channels_ = 0;
                configured_samples_per_channel_ = 0;
                active_plugin_id_.clear();
                active_backend_ = ActiveNoiseSuppressionBackend::WebRtcApmVeryHighFallback;
            }
        }
        release_retired();
        resolved = ResolveOrLoadPlugin(config);
    }

    UplinkNoiseSuppressionStatus out;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (configure_generation_.load(std::memory_order_acquire) != my_gen) {
            out = make_status_locked();
        } else {
            const bool e2ee_turned_on_during_load =
                config.mode == NoiseSuppressionMode::AiEnhanced &&
                e2ee_epoch_ != start_e2ee_epoch &&
                config_.e2ee_required;
            detach_active_locked();
            configured_sample_rate_ = 0;
            configured_num_channels_ = 0;
            configured_samples_per_channel_ = 0;
            consecutive_errors_ = 0;
            consecutive_overruns_ = 0;
            plugin_faulted_ = false;
            last_error_code_.clear();
            active_plugin_id_.clear();
            config_ = config;
            if (e2ee_turned_on_during_load) {
                config_.e2ee_required = true;
                if ((resolved.legacy_plugin || resolved.c11_desc) &&
                    !IsAudioPluginAdmitted(
                        resolved.plugin_id,
                        static_cast<bool>(resolved.legacy_plugin),
                        /*e2ee_required=*/true)) {
                    resolved.legacy_plugin.reset();
                    resolved.c11_desc = nullptr;
                    resolved.error_code = "e2ee_unsigned_plugin_blocked";
                }
            }

            if (config_.mode == NoiseSuppressionMode::Off) {
                active_backend_ = ActiveNoiseSuppressionBackend::Disabled;
                shrinkScratchBuffersLocked();
            } else if (config_.mode == NoiseSuppressionMode::Standard) {
                active_backend_ = ActiveNoiseSuppressionBackend::WebRtcApmHigh;
                shrinkScratchBuffersLocked();
            } else if (resolved.legacy_plugin) {
                plugin_ = std::move(resolved.legacy_plugin);
                active_plugin_id_ = std::move(resolved.plugin_id);
                active_backend_ = ActiveNoiseSuppressionBackend::AiFilterPlugin;
            } else if (resolved.c11_desc) {
                c11_desc_ = resolved.c11_desc;
                c11_host_lease_ = std::move(resolved.c11_lease);
                active_plugin_id_ = std::move(resolved.plugin_id);
                active_backend_ = ActiveNoiseSuppressionBackend::AiFilterPlugin;
            } else {
                active_backend_ = ActiveNoiseSuppressionBackend::WebRtcApmVeryHighFallback;
                last_error_code_ = resolved.error_code.empty()
                    ? std::string("plugin_not_found")
                    : resolved.error_code;
            }
            out = make_status_locked();
        }
    }
    release_retired();
    return out;
}

UplinkNoiseSuppressionStatus UplinkNoiseSuppressor::SetE2eeRequired(bool required) {
    std::lock_guard<std::mutex> lock(mutex_);
    ++e2ee_epoch_;
    config_.e2ee_required = required;
    if (required && active_backend_ == ActiveNoiseSuppressionBackend::AiFilterPlugin) {
        const bool is_legacy = static_cast<bool>(plugin_);
        if (!IsAudioPluginAdmitted(active_plugin_id_, is_legacy, /*e2ee_required=*/true)) {
            releaseActiveC11InstanceLocked();
            sessions_.clear();
            plugin_.reset();
            configured_sample_rate_ = 0;
            configured_num_channels_ = 0;
            configured_samples_per_channel_ = 0;
            active_plugin_id_.clear();

            bool switched_to_builtin = false;
            if (config_.allow_builtin_fallback) {
                auto& host = cohavora::plugin::PluginHost::Instance();
                host.RegisterBuiltinPlugins();
                auto lease = host.AcquireLease();
                if (const auto* desc = host.FindAudioProcessor(
                        cohavora::plugin::kBuiltinAudioDenoisePluginId)) {
                    c11_desc_ = desc;
                    c11_host_lease_ = std::move(lease);
                    active_plugin_id_ = cohavora::plugin::kBuiltinAudioDenoisePluginId;
                    active_backend_ = ActiveNoiseSuppressionBackend::AiFilterPlugin;
                    switched_to_builtin = true;
                }
            }
            if (!switched_to_builtin) {
                active_backend_ = ActiveNoiseSuppressionBackend::WebRtcApmVeryHighFallback;
                shrinkScratchBuffersLocked();
            }
            last_error_code_ = "e2ee_unsigned_plugin_blocked";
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
    if (c11_instance_ && c11_desc_ && c11_desc_->reset) {
        c11_desc_->reset(c11_instance_);
    } else {
        if (c11_instance_ && c11_desc_) {
            if (c11_desc_->deactivate) c11_desc_->deactivate(c11_instance_);
            if (c11_desc_->destroy_instance) c11_desc_->destroy_instance(c11_instance_);
            c11_instance_ = nullptr;
        }
    }
    sessions_.clear();
    configured_sample_rate_ = 0;
    configured_num_channels_ = 0;
    configured_samples_per_channel_ = 0;
    consecutive_errors_ = 0;
    consecutive_overruns_ = 0;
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

cohavora_platform_3a_directive UplinkNoiseSuppressor::GetPlatform3aDirective() const {
    cohavora_platform_3a_directive directive{};
    directive.struct_size = sizeof(directive);
    std::lock_guard<std::mutex> lock(mutex_);
    if (active_backend_ == ActiveNoiseSuppressionBackend::AiFilterPlugin && !plugin_faulted_) {
        directive.keep_platform_aec = (c11_desc_ && c11_desc_->has_builtin_aec) ? 0 : 1;
        directive.disable_platform_ns = 1;
        directive.keep_platform_agc = (c11_desc_ && c11_desc_->has_builtin_agc) ? 0 : 1;
    }
    return directive;
}

void UplinkNoiseSuppressor::RecordNonPluginFrame() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (active_backend_ != ActiveNoiseSuppressionBackend::Disabled &&
        active_backend_ != ActiveNoiseSuppressionBackend::AiFilterPlugin) {
        ++fallback_frames_processed_;
    }
}

void UplinkNoiseSuppressor::tripCircuitBreakerLocked(const char* error_code, bool* tripped_fallback) {
    releaseActiveC11InstanceLocked();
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
    if (!plugin_ && !c11_desc_) {
        tripCircuitBreakerLocked("plugin_missing", tripped_fallback);
        return false;
    }

    if (c11_desc_) {
        if (configured_sample_rate_ == sample_rate_hz &&
            configured_num_channels_ == num_channels &&
            configured_samples_per_channel_ == samples_per_channel &&
            c11_instance_ != nullptr) {
            return true;
        }
        if (c11_instance_) {
            if (c11_desc_->deactivate) c11_desc_->deactivate(c11_instance_);
            if (c11_desc_->destroy_instance) c11_desc_->destroy_instance(c11_instance_);
            c11_instance_ = nullptr;
        }
        configured_sample_rate_ = sample_rate_hz;
        configured_num_channels_ = num_channels;
        configured_samples_per_channel_ = samples_per_channel;
        interleaved_scratch_i16_.resize(samples_per_channel * num_channels);

        const std::string& opts = config_.plugin_options_json.empty()
            ? std::string("{}")
            : config_.plugin_options_json;
        void* new_inst = nullptr;
        const int32_t create_rc = c11_desc_->create_instance(
            static_cast<uint32_t>(sample_rate_hz),
            static_cast<uint32_t>(num_channels),
            opts.c_str(),
            &new_inst,
            c11_desc_->descriptor_ctx);
        if (create_rc != COHAVORA_PLUGIN_OK || !new_inst) {
            ++plugin_errors_;
            tripCircuitBreakerLocked("session_create_failed", tripped_fallback);
            return false;
        }
        if (c11_desc_->activate) {
            const int32_t act_rc = c11_desc_->activate(new_inst);
            if (act_rc != COHAVORA_PLUGIN_OK) {
                if (c11_desc_->destroy_instance) c11_desc_->destroy_instance(new_inst);
                ++plugin_errors_;
                tripCircuitBreakerLocked("session_activate_failed", tripped_fallback);
                return false;
            }
        }
        c11_instance_ = new_inst;
        return true;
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

    const auto proc_start = std::chrono::steady_clock::now();
    bool ok = true;
    try {
        if (c11_desc_ && c11_instance_) {
            const int32_t rc = c11_desc_->process_int16_inplace(
                c11_instance_,
                interleaved_pcm,
                static_cast<uint32_t>(sample_rate_hz),
                static_cast<uint32_t>(ch_count),
                samples_per_channel);
            ok = (rc == COHAVORA_PLUGIN_OK);
        } else if (ch_count == 1) {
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

    const uint64_t elapsed_us = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - proc_start).count());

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
    if (config_.frame_overrun_budget_us > 0 && elapsed_us > config_.frame_overrun_budget_us) {
        ++consecutive_overruns_;
        if (consecutive_overruns_ >= kCircuitBreakerOverrunThreshold) {
            tripCircuitBreakerLocked("frame_overrun", tripped_fallback);
            return false;
        }
    } else {
        consecutive_overruns_ = 0;
    }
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

    const auto proc_start = std::chrono::steady_clock::now();
    bool ok = true;
    try {
        if (c11_desc_ && c11_instance_) {
            for (size_t ch = 0; ch < num_channels; ++ch) {
                const float* src = channel_ptrs[ch];
                if (!src) {
                    ok = false;
                    break;
                }
                for (size_t i = 0; i < samples_per_channel; ++i) {
                    interleaved_scratch_i16_[i * num_channels + ch] = FloatS16ToInt16(src[i]);
                }
            }
            if (ok) {
                ok = (c11_desc_->process_int16_inplace(
                          c11_instance_,
                          interleaved_scratch_i16_.data(),
                          static_cast<uint32_t>(sample_rate_hz),
                          static_cast<uint32_t>(num_channels),
                          samples_per_channel) == COHAVORA_PLUGIN_OK);
            }
            if (ok) {
                for (size_t ch = 0; ch < num_channels; ++ch) {
                    float* dst = channel_ptrs[ch];
                    for (size_t i = 0; i < samples_per_channel; ++i) {
                        dst[i] = static_cast<float>(interleaved_scratch_i16_[i * num_channels + ch]);
                    }
                }
            }
        } else {
            const bool use_float_api = plugin_->hasFloatProcessing();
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
        }
    } catch (...) {
        ok = false;
    }

    const uint64_t elapsed_us = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - proc_start).count());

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
    if (config_.frame_overrun_budget_us > 0 && elapsed_us > config_.frame_overrun_budget_us) {
        ++consecutive_overruns_;
        if (consecutive_overruns_ >= kCircuitBreakerOverrunThreshold) {
            tripCircuitBreakerLocked("frame_overrun", tripped_fallback);
            return false;
        }
    } else {
        consecutive_overruns_ = 0;
    }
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
