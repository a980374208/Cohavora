// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/plugin/api/cohavora_audio_effect_api.h"
#include "src/plugin/api/cohavora_plugin_api.h"
#include "src/plugin/api/cohavora_video_effect_api.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace cohavora::plugin {

namespace detail {

struct LoadedNativeLibrary {
    void* handle = nullptr;
    std::uintptr_t module_base = 0;
    std::size_t image_size = 0;
    std::uint64_t volume_or_dev = 0;
    std::uint64_t file_or_ino = 0;
    std::string canonical_path;
    std::string safe_label; // Sanitized basename only; never full local path.
    std::string team_id;
};

cohavora_plugin_result LoadPluginSharedLibrary(
    const std::string& raw_path,
    bool require_signed,
    LoadedNativeLibrary& out_lib,
    std::string& out_error_code);

void* LookupPluginSymbol(void* handle, const char* symbol_name) noexcept;
void UnloadPluginSharedLibrary(void* handle) noexcept;

} // namespace detail

using MacOsTeamIdVerifierFn = bool (*)(const char* canonical_path, char* out_team_id, std::size_t cap);
void SetMacOsTeamIdVerifierHook(MacOsTeamIdVerifierFn fn) noexcept;

using PluginLogSinkFn = std::function<void(
    int32_t level,
    const char* plugin_id,
    const char* redacted_message)>;

struct PluginCatalogEntry {
    std::string plugin_id;
    std::string version;
    std::string safe_module_label;
    std::uint32_t capabilities_mask = 0;
    bool is_builtin = false;
    bool is_signed_verified = false;
    bool active = false;
};

// Central C11 plugin host managing:
// - Host API table injection (redacted logging, pack leases, processor registration)
// - Anti-hijack external library loading & E2EE Required room admission gate
// - Active audio/video/inference descriptor catalog & JSON Schema queries
// - Reverse-order library unload ONLY on teardown after all leases drain
// - Lock-free sanitized plugin RVA lookup for CrashEvidenceProvider
class PluginHost final {
public:
    static constexpr std::size_t kMaxExternalModules = 32;
    static constexpr std::size_t kMaxAudioProcessors = 32;
    static constexpr std::size_t kMaxVideoProcessors = 32;
    static constexpr std::size_t kMaxInferenceProviders = 16;
    static constexpr std::size_t kMaxStageTimings = 64;

    static PluginHost& Instance();

    PluginHost();
    ~PluginHost();
    PluginHost(const PluginHost&) = delete;
    PluginHost& operator=(const PluginHost&) = delete;

    const cohavora_plugin_host_api_v1* HostApi() const noexcept { return &host_api_; }

    void SetLogSink(PluginLogSinkFn sink);

    // Idempotent registration of built-in static plugins (RNNoise/GTCRN, etc.).
    void RegisterBuiltinPlugins();

    // Loads and initializes an external dynamic plugin module (.dll/.so/.dylib).
    // On iOS (TARGET_OS_IPHONE), external dlopen is hard-disabled at compile time.
    // On E2EE Required rooms, unsigned external plugins are blocked (E2EE_BLOCKED).
    cohavora_plugin_result LoadExternalPlugin(
        const std::string& library_path,
        bool e2ee_required,
        bool is_signed_verified = false,
        std::string* out_plugin_id = nullptr,
        std::string* out_error_code = nullptr);

    // Direct descriptor registration helpers (used by host API callbacks).
    cohavora_plugin_result RegisterAudioProcessor(const cohavora_audio_effect_descriptor_v1* desc);
    cohavora_plugin_result RegisterVideoProcessor(const cohavora_video_effect_descriptor_v1* desc);
    cohavora_plugin_result RegisterInferenceProvider(const cohavora_inference_provider_v1* desc);

    const cohavora_audio_effect_descriptor_v1* FindAudioProcessor(const std::string& plugin_id) const;
    const cohavora_video_effect_descriptor_v1* FindVideoProcessor(const std::string& plugin_id) const;
    const cohavora_inference_provider_v1* FindInferenceProvider(const std::string& provider_id) const;

    std::string ActiveAudioProcessorId() const;
    std::string ActiveVideoProcessorId() const;

    // Activates or deactivates a registered plugin WITHOUT unloading dynamic libraries.
    cohavora_plugin_result SetPluginActive(
        const std::string& plugin_id,
        bool active,
        bool e2ee_required);

    std::vector<PluginCatalogEntry> ListCatalog() const;
    std::string ListCatalogJson() const;
    cohavora_plugin_result GetSchemaJson(const std::string& plugin_id, std::string& out_schema_json) const;

    // Runtime lease tracking: dynamic libraries are only unloaded in reverse load
    // order when ShutdownAndUnloadAll() runs after all active leases reach zero.
    class ScopedLease final {
    public:
        explicit ScopedLease(const PluginHost* host = nullptr) noexcept;
        ~ScopedLease();
        ScopedLease(const ScopedLease&) = delete;
        ScopedLease& operator=(const ScopedLease&) = delete;
        ScopedLease(ScopedLease&& other) noexcept;
        ScopedLease& operator=(ScopedLease&& other) noexcept;
        void Release() noexcept;
    private:
        const PluginHost* host_ = nullptr;
    };

    ScopedLease AcquireLease() const noexcept;
    std::size_t ActiveLeaseCount() const noexcept;
    void ShutdownAndUnloadAll();

    // Signal/SEH-safe lock-free RVA attribution for CrashEvidenceProvider.
    // Writes sanitized filename only (max 63 chars + NUL) and module RVA.
    static bool TryAttributeModuleAddressStatic(
        std::uintptr_t address,
        char* out_safe_label,
        std::size_t out_cap,
        std::uint64_t* out_rva) noexcept;

private:
    struct LoadedExternalModule {
        std::string plugin_id;
        std::string version;
        detail::LoadedNativeLibrary native_lib;
        cohavora_plugin_module_v1 module{};
        bool is_signed_verified = false;
        bool active = false;
    };

    struct AudioProcessorEntry {
        std::string plugin_id;
        cohavora_audio_effect_descriptor_v1 desc{};
        bool is_builtin = false;
        bool is_signed_verified = false;
        bool active = false;
    };

    struct VideoProcessorEntry {
        std::string plugin_id;
        cohavora_video_effect_descriptor_v1 desc{};
        bool is_builtin = false;
        bool is_signed_verified = false;
        bool active = false;
    };

    struct InferenceProviderEntry {
        std::string provider_id;
        cohavora_inference_provider_v1 desc{};
        bool is_builtin = false;
        bool is_signed_verified = false;
    };

    struct StageTimingBucket {
        std::string plugin_id;
        std::string stage_name;
        std::uint64_t count = 0;
        std::uint64_t max_us = 0;
        std::uint64_t total_us = 0;
    };

    struct CrashModuleSlot {
        std::atomic<std::uint64_t> seq{0};
        std::atomic<std::uintptr_t> base{0};
        std::atomic<std::size_t> size{0};
        std::array<std::atomic<std::uint64_t>, 8> label_words{};
    };

    static void COHAVORA_PLUGIN_CALL HostLogCallback(
        int32_t level, const char* plugin_id, const char* safe_message, void* host_ctx);
    static int32_t COHAVORA_PLUGIN_CALL HostOpenPackAssetCallback(
        const char* pack_id, const char* asset_rel_path,
        const uint8_t** out_bytes, size_t* out_len, void** out_lease, void* host_ctx);
    static void COHAVORA_PLUGIN_CALL HostClosePackAssetCallback(
        void* lease, void* host_ctx);
    static int32_t COHAVORA_PLUGIN_CALL HostDecryptPackAssetCallback(
        const char* pack_id, const char* asset_rel_path,
        const uint8_t* cipher, size_t cipher_len,
        uint8_t* out_plain, size_t out_cap, size_t* out_len, void* host_ctx);
    static int32_t COHAVORA_PLUGIN_CALL HostRegisterAudioCallback(
        const struct cohavora_audio_effect_descriptor_v1* desc, void* host_ctx);
    static int32_t COHAVORA_PLUGIN_CALL HostRegisterVideoCallback(
        const struct cohavora_video_effect_descriptor_v1* desc, void* host_ctx);
    static int32_t COHAVORA_PLUGIN_CALL HostRegisterInferenceCallback(
        const struct cohavora_inference_provider_v1* desc, void* host_ctx);
    static void COHAVORA_PLUGIN_CALL HostReportStageTimingCallback(
        const char* plugin_id, const char* stage_name, uint64_t elapsed_us, void* host_ctx);

    void RegisterCrashModuleSlotLocked(
        std::uintptr_t base, std::size_t size, const std::string& safe_label) noexcept;
    void UnregisterCrashModuleSlotLocked(std::uintptr_t base) noexcept;
    void ClearCrashModuleSlotsLocked() noexcept;

    cohavora_plugin_host_api_v1 host_api_{};
    mutable std::mutex mutex_;
    std::mutex registration_mutex_;
    mutable std::condition_variable lease_cv_;
    mutable std::atomic<std::size_t> active_leases_{0};

    PluginLogSinkFn log_sink_;
    bool builtin_registered_ = false;

    std::vector<LoadedExternalModule> external_modules_;
    std::vector<AudioProcessorEntry> audio_processors_;
    std::vector<VideoProcessorEntry> video_processors_;
    std::vector<InferenceProviderEntry> inference_providers_;
    std::vector<StageTimingBucket> stage_timings_;

    std::string active_audio_plugin_id_;
    std::string active_video_plugin_id_;

    static std::array<CrashModuleSlot, kMaxExternalModules> crash_slots_;
};

} // namespace cohavora::plugin
