// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/plugin_host.h"

#include "src/core/security/safe_log_redactor.h"
#include "src/plugin/builtin/builtin_audio_denoise_plugin.h"
#include "src/plugin/pack/model_pack_manager.h"
#include "src/plugin/plugin_safe_mode.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

namespace cohavora::plugin {
namespace {

std::string SanitizeIdentifier(const char* raw, const char* fallback) {
    if (!raw || raw[0] == '\0') {
        return fallback ? std::string(fallback) : std::string{};
    }
    return cohavora::security::TruncateUtf8Bytes(
        cohavora::security::RedactLogText(raw), 128);
}

struct ThreadRegistrationContext {
    const PluginHost* host = nullptr;
    bool is_builtin = false;
    bool is_signed_verified = false;
};

thread_local ThreadRegistrationContext g_reg_ctx{};

class ScopedRegistrationContext final {
public:
    ScopedRegistrationContext(
        const PluginHost* host,
        bool is_builtin,
        bool is_signed_verified) noexcept
        : prev_(g_reg_ctx) {
        g_reg_ctx.host = host;
        g_reg_ctx.is_builtin = is_builtin;
        g_reg_ctx.is_signed_verified = is_signed_verified;
    }
    ~ScopedRegistrationContext() {
        g_reg_ctx = prev_;
    }
    ScopedRegistrationContext(const ScopedRegistrationContext&) = delete;
    ScopedRegistrationContext& operator=(const ScopedRegistrationContext&) = delete;

private:
    ThreadRegistrationContext prev_;
};

} // namespace

PluginHost& PluginHost::Instance() {
    static auto* const inst = new PluginHost();
    return *inst;
}

std::array<PluginHost::CrashModuleSlot, PluginHost::kMaxExternalModules>
    PluginHost::crash_slots_{};

PluginHost::PluginHost() {
    external_modules_.reserve(kMaxExternalModules);
    audio_processors_.reserve(kMaxAudioProcessors);
    video_processors_.reserve(kMaxVideoProcessors);
    inference_providers_.reserve(kMaxInferenceProviders);

    host_api_.abi_version = COHAVORA_PLUGIN_ABI_V1;
    host_api_.struct_size = sizeof(cohavora_plugin_host_api_v1);
    host_api_.log = &PluginHost::HostLogCallback;
    host_api_.open_pack_asset = &PluginHost::HostOpenPackAssetCallback;
    host_api_.close_pack_asset = &PluginHost::HostClosePackAssetCallback;
    host_api_.decrypt_pack_asset = &PluginHost::HostDecryptPackAssetCallback;
    host_api_.register_audio_processor = &PluginHost::HostRegisterAudioCallback;
    host_api_.register_video_processor = &PluginHost::HostRegisterVideoCallback;
    host_api_.register_inference_provider = &PluginHost::HostRegisterInferenceCallback;
    host_api_.report_stage_timing_us = &PluginHost::HostReportStageTimingCallback;
    host_api_.host_ctx = this;
}

PluginHost::~PluginHost() {
    ShutdownAndUnloadAll();
}

void PluginHost::SetLogSink(PluginLogSinkFn sink) {
    std::lock_guard<std::mutex> lock(mutex_);
    log_sink_ = std::move(sink);
}

void PluginHost::RegisterBuiltinPlugins() {
    std::lock_guard<std::mutex> reg_lock(registration_mutex_);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (builtin_registered_) {
            return;
        }
    }
    ScopedRegistrationContext reg_ctx(this, true, true);
    const cohavora_plugin_result rc = RegisterBuiltinAudioDenoisePlugin(&host_api_);
    if (rc == COHAVORA_PLUGIN_OK) {
        std::lock_guard<std::mutex> lock(mutex_);
        builtin_registered_ = true;
    }
}

cohavora_plugin_result PluginHost::LoadExternalPlugin(
    const std::string& library_path,
    bool e2ee_required,
    bool is_signed_verified,
    std::string* out_plugin_id,
    std::string* out_error_code) {
    if (out_plugin_id) out_plugin_id->clear();
    if (out_error_code) out_error_code->clear();

    const cohavora_plugin_result gate = PluginSafeMode::Instance().CheckAdmission(
        library_path, false, is_signed_verified, e2ee_required);
    if (gate != COHAVORA_PLUGIN_OK) {
        if (out_error_code) {
            *out_error_code = (gate == COHAVORA_PLUGIN_E2EE_BLOCKED)
                ? "e2ee_unsigned_plugin_blocked"
                : "plugin_safe_mode_blocked";
        }
        return gate;
    }

    detail::LoadedNativeLibrary native_lib;
    std::string load_err;
    const cohavora_plugin_result load_rc = detail::LoadPluginSharedLibrary(
        library_path, e2ee_required || is_signed_verified, native_lib, load_err);
    if (load_rc != COHAVORA_PLUGIN_OK) {
        if (out_error_code) {
            *out_error_code = load_err;
        }
        return load_rc;
    }

    auto entry = reinterpret_cast<cohavora_plugin_entry_v1_fn>(
        detail::LookupPluginSymbol(native_lib.handle, COHAVORA_PLUGIN_ENTRY_SYMBOL));
    if (!entry) {
        detail::UnloadPluginSharedLibrary(native_lib.handle);
        if (out_error_code) *out_error_code = "plugin_entry_missing";
        return COHAVORA_PLUGIN_ABI_MISMATCH;
    }

    cohavora_plugin_module_v1 module{};
    module.abi_version = COHAVORA_PLUGIN_ABI_V1;
    module.struct_size = sizeof(cohavora_plugin_module_v1);

    const std::string sentinel_id = native_lib.safe_label;
    PluginSafeMode::Instance().BeginPluginOperation(sentinel_id);

    const int32_t entry_rc = entry(COHAVORA_PLUGIN_ABI_V1, &host_api_, &module);
    if (entry_rc != COHAVORA_PLUGIN_OK) {
        PluginSafeMode::Instance().EndPluginOperation(sentinel_id);
        detail::UnloadPluginSharedLibrary(native_lib.handle);
        if (out_error_code) *out_error_code = "plugin_entry_failed";
        return static_cast<cohavora_plugin_result>(entry_rc);
    }

    if (module.abi_version != COHAVORA_PLUGIN_ABI_V1 ||
        module.struct_size != sizeof(cohavora_plugin_module_v1) ||
        !module.plugin_id || module.plugin_id[0] == '\0' ||
        !module.initialize) {
        PluginSafeMode::Instance().EndPluginOperation(sentinel_id);
        detail::UnloadPluginSharedLibrary(native_lib.handle);
        if (out_error_code) *out_error_code = "plugin_abi_mismatch";
        return COHAVORA_PLUGIN_ABI_MISMATCH;
    }

    const std::string safe_plugin_id = SanitizeIdentifier(module.plugin_id, sentinel_id.c_str());
    const cohavora_plugin_result post_gate = PluginSafeMode::Instance().CheckAdmission(
        safe_plugin_id, false, is_signed_verified, e2ee_required);
    PluginSafeMode::Instance().EndPluginOperation(sentinel_id);
    if (post_gate != COHAVORA_PLUGIN_OK) {
        detail::UnloadPluginSharedLibrary(native_lib.handle);
        if (out_error_code) *out_error_code = "plugin_quarantined";
        return post_gate;
    }

    std::lock_guard<std::mutex> reg_lock(registration_mutex_);
    std::vector<AudioProcessorEntry> prev_audio;
    std::vector<VideoProcessorEntry> prev_video;
    std::vector<InferenceProviderEntry> prev_inference;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (external_modules_.size() >= kMaxExternalModules) {
            detail::UnloadPluginSharedLibrary(native_lib.handle);
            if (out_error_code) *out_error_code = "plugin_capacity_exceeded";
            return COHAVORA_PLUGIN_BUSY;
        }
        prev_audio = audio_processors_;
        prev_video = video_processors_;
        prev_inference = inference_providers_;
        RegisterCrashModuleSlotLocked(
            native_lib.module_base, native_lib.image_size, native_lib.safe_label);
    }

    PluginSafeMode::Instance().BeginPluginOperation(safe_plugin_id);
    int32_t init_rc = COHAVORA_PLUGIN_INTERNAL_ERROR;
    {
        ScopedRegistrationContext reg_ctx(this, false, is_signed_verified);
        init_rc = module.initialize(&host_api_, module.module_ctx);
    }
    PluginSafeMode::Instance().EndPluginOperation(safe_plugin_id);

    if (init_rc != COHAVORA_PLUGIN_OK) {
        if (module.shutdown) {
            module.shutdown(module.module_ctx);
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            audio_processors_ = std::move(prev_audio);
            video_processors_ = std::move(prev_video);
            inference_providers_ = std::move(prev_inference);
            UnregisterCrashModuleSlotLocked(native_lib.module_base);
        }
        detail::UnloadPluginSharedLibrary(native_lib.handle);
        if (out_error_code) *out_error_code = "plugin_initialize_failed";
        return static_cast<cohavora_plugin_result>(init_rc);
    }

    const std::string safe_version = SanitizeIdentifier(module.version, "0.0.0");
    {
        std::lock_guard<std::mutex> lock(mutex_);
        external_modules_.push_back(LoadedExternalModule{
            safe_plugin_id,
            safe_version,
            std::move(native_lib),
            module,
            is_signed_verified,
            false,
        });
    }

    if (out_plugin_id) {
        *out_plugin_id = safe_plugin_id;
    }
    return COHAVORA_PLUGIN_OK;
}

cohavora_plugin_result PluginHost::RegisterAudioProcessor(
    const cohavora_audio_effect_descriptor_v1* desc) {
    if (!desc || desc->abi_version != COHAVORA_PLUGIN_ABI_V1 ||
        desc->struct_size != sizeof(cohavora_audio_effect_descriptor_v1) ||
        !desc->plugin_id || desc->plugin_id[0] == '\0' ||
        !desc->create_instance || !desc->destroy_instance || !desc->process_int16_inplace) {
        return COHAVORA_PLUGIN_ABI_MISMATCH;
    }

    const std::string safe_id = SanitizeIdentifier(desc->plugin_id, "audio-plugin");
    const bool reg_builtin = (g_reg_ctx.host == this) && g_reg_ctx.is_builtin;
    const bool reg_signed = (g_reg_ctx.host == this) && (g_reg_ctx.is_builtin || g_reg_ctx.is_signed_verified);
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& e : audio_processors_) {
        if (e.plugin_id == safe_id) {
            e.desc = *desc;
            e.is_builtin = reg_builtin;
            e.is_signed_verified = reg_signed;
            return COHAVORA_PLUGIN_OK;
        }
    }
    if (audio_processors_.size() >= kMaxAudioProcessors) {
        return COHAVORA_PLUGIN_BUSY;
    }
    audio_processors_.push_back(AudioProcessorEntry{
        safe_id,
        *desc,
        reg_builtin,
        reg_signed,
        false,
    });
    return COHAVORA_PLUGIN_OK;
}

cohavora_plugin_result PluginHost::RegisterVideoProcessor(
    const cohavora_video_effect_descriptor_v1* desc) {
    if (!desc || desc->abi_version != COHAVORA_PLUGIN_ABI_V1 ||
        desc->struct_size != sizeof(cohavora_video_effect_descriptor_v1) ||
        !desc->plugin_id || desc->plugin_id[0] == '\0' ||
        !desc->create_instance || !desc->destroy_instance ||
        (!desc->process_native_frame && !desc->process_cpu_frame)) {
        return COHAVORA_PLUGIN_ABI_MISMATCH;
    }

    const std::string safe_id = SanitizeIdentifier(desc->plugin_id, "video-plugin");
    const bool reg_builtin = (g_reg_ctx.host == this) && g_reg_ctx.is_builtin;
    const bool reg_signed = (g_reg_ctx.host == this) && (g_reg_ctx.is_builtin || g_reg_ctx.is_signed_verified);
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& e : video_processors_) {
        if (e.plugin_id == safe_id) {
            e.desc = *desc;
            e.is_builtin = reg_builtin;
            e.is_signed_verified = reg_signed;
            return COHAVORA_PLUGIN_OK;
        }
    }
    if (video_processors_.size() >= kMaxVideoProcessors) {
        return COHAVORA_PLUGIN_BUSY;
    }
    video_processors_.push_back(VideoProcessorEntry{
        safe_id,
        *desc,
        reg_builtin,
        reg_signed,
        false,
    });
    return COHAVORA_PLUGIN_OK;
}

cohavora_plugin_result PluginHost::RegisterInferenceProvider(
    const cohavora_inference_provider_v1* desc) {
    if (!desc || desc->abi_version != COHAVORA_PLUGIN_ABI_V1 ||
        desc->struct_size != sizeof(cohavora_inference_provider_v1) ||
        !desc->provider_id || desc->provider_id[0] == '\0' ||
        !desc->create_session || !desc->destroy_session) {
        return COHAVORA_PLUGIN_ABI_MISMATCH;
    }

    const std::string safe_id = SanitizeIdentifier(desc->provider_id, "inference-provider");
    const bool reg_builtin = (g_reg_ctx.host == this) && g_reg_ctx.is_builtin;
    const bool reg_signed = (g_reg_ctx.host == this) && (g_reg_ctx.is_builtin || g_reg_ctx.is_signed_verified);
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& e : inference_providers_) {
        if (e.provider_id == safe_id) {
            e.desc = *desc;
            e.is_builtin = reg_builtin;
            e.is_signed_verified = reg_signed;
            return COHAVORA_PLUGIN_OK;
        }
    }
    if (inference_providers_.size() >= kMaxInferenceProviders) {
        return COHAVORA_PLUGIN_BUSY;
    }
    inference_providers_.push_back(InferenceProviderEntry{
        safe_id,
        *desc,
        reg_builtin,
        reg_signed,
    });
    return COHAVORA_PLUGIN_OK;
}

const cohavora_audio_effect_descriptor_v1* PluginHost::FindAudioProcessor(
    const std::string& plugin_id) const {
    if (plugin_id.empty()) return nullptr;
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& e : audio_processors_) {
        if (e.plugin_id == plugin_id) {
            return &e.desc;
        }
    }
    return nullptr;
}

const cohavora_video_effect_descriptor_v1* PluginHost::FindVideoProcessor(
    const std::string& plugin_id) const {
    if (plugin_id.empty()) return nullptr;
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& e : video_processors_) {
        if (e.plugin_id == plugin_id) {
            return &e.desc;
        }
    }
    return nullptr;
}

const cohavora_inference_provider_v1* PluginHost::FindInferenceProvider(
    const std::string& provider_id) const {
    if (provider_id.empty()) return nullptr;
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& e : inference_providers_) {
        if (e.provider_id == provider_id) {
            return &e.desc;
        }
    }
    return nullptr;
}

std::string PluginHost::ActiveAudioProcessorId() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return active_audio_plugin_id_;
}

std::string PluginHost::ActiveVideoProcessorId() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return active_video_plugin_id_;
}

cohavora_plugin_result PluginHost::SetPluginActive(
    const std::string& plugin_id,
    bool active,
    bool e2ee_required) {
    if (plugin_id.empty()) {
        return COHAVORA_PLUGIN_INVALID_ARG;
    }
    std::lock_guard<std::mutex> lock(mutex_);

    bool found = false;
    for (auto& e : audio_processors_) {
        if (e.plugin_id == plugin_id) {
            if (active) {
                const auto rc = PluginSafeMode::Instance().CheckAdmission(
                    plugin_id, e.is_builtin, e.is_signed_verified, e2ee_required);
                if (rc != COHAVORA_PLUGIN_OK) {
                    return rc;
                }
                for (auto& other : audio_processors_) {
                    other.active = false;
                }
                e.active = true;
                active_audio_plugin_id_ = plugin_id;
            } else {
                e.active = false;
                if (active_audio_plugin_id_ == plugin_id) {
                    active_audio_plugin_id_.clear();
                }
            }
            found = true;
            break;
        }
    }

    for (auto& e : video_processors_) {
        if (e.plugin_id == plugin_id) {
            if (active) {
                const auto rc = PluginSafeMode::Instance().CheckAdmission(
                    plugin_id, e.is_builtin, e.is_signed_verified, e2ee_required);
                if (rc != COHAVORA_PLUGIN_OK) {
                    return rc;
                }
                for (auto& other : video_processors_) {
                    other.active = false;
                }
                e.active = true;
                active_video_plugin_id_ = plugin_id;
            } else {
                e.active = false;
                if (active_video_plugin_id_ == plugin_id) {
                    active_video_plugin_id_.clear();
                }
            }
            found = true;
            break;
        }
    }

    for (auto& m : external_modules_) {
        if (m.plugin_id == plugin_id) {
            m.active = active;
        }
    }
    return found ? COHAVORA_PLUGIN_OK : COHAVORA_PLUGIN_INVALID_ARG;
}

std::vector<PluginCatalogEntry> PluginHost::ListCatalog() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<PluginCatalogEntry> out;
    out.reserve(audio_processors_.size() + video_processors_.size());
    for (const auto& a : audio_processors_) {
        PluginCatalogEntry entry;
        entry.plugin_id = a.plugin_id;
        entry.version = "1.0.0";
        entry.capabilities_mask = COHAVORA_PLUGIN_CAP_AUDIO_EFFECT;
        entry.is_builtin = a.is_builtin;
        entry.is_signed_verified = a.is_signed_verified;
        entry.active = a.active;
        for (const auto& m : external_modules_) {
            if (m.plugin_id == a.plugin_id) {
                entry.version = m.version;
                entry.safe_module_label = m.native_lib.safe_label;
                break;
            }
        }
        out.push_back(std::move(entry));
    }
    for (const auto& v : video_processors_) {
        PluginCatalogEntry entry;
        entry.plugin_id = v.plugin_id;
        entry.version = "1.0.0";
        entry.capabilities_mask = COHAVORA_PLUGIN_CAP_VIDEO_EFFECT;
        entry.is_builtin = v.is_builtin;
        entry.is_signed_verified = v.is_signed_verified;
        entry.active = v.active;
        for (const auto& m : external_modules_) {
            if (m.plugin_id == v.plugin_id) {
                entry.version = m.version;
                entry.safe_module_label = m.native_lib.safe_label;
                break;
            }
        }
        out.push_back(std::move(entry));
    }
    return out;
}

std::string PluginHost::ListCatalogJson() const {
    const auto entries = ListCatalog();
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& e : entries) {
        arr.push_back({
            {"plugin_id", e.plugin_id},
            {"version", e.version},
            {"module_label", e.safe_module_label},
            {"capabilities_mask", e.capabilities_mask},
            {"is_builtin", e.is_builtin},
            {"is_signed_verified", e.is_signed_verified},
            {"active", e.active},
        });
    }
    return arr.dump();
}

cohavora_plugin_result PluginHost::GetSchemaJson(
    const std::string& plugin_id,
    std::string& out_schema_json) const {
    out_schema_json.clear();
    if (plugin_id.empty()) {
        return COHAVORA_PLUGIN_INVALID_ARG;
    }

    const auto lease = AcquireLease();
    const cohavora_audio_effect_descriptor_v1* audio_desc = nullptr;
    const cohavora_video_effect_descriptor_v1* video_desc = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& a : audio_processors_) {
            if (a.plugin_id == plugin_id) {
                audio_desc = &a.desc;
                break;
            }
        }
        if (!audio_desc) {
            for (const auto& v : video_processors_) {
                if (v.plugin_id == plugin_id) {
                    video_desc = &v.desc;
                    break;
                }
            }
        }
    }

    std::array<char, 8192> buf{};
    std::size_t len = 0;
    if (audio_desc && audio_desc->get_parameters_schema_json) {
        void* temp_inst = nullptr;
        if (audio_desc->create_instance(48000, 1, "{}", &temp_inst, audio_desc->descriptor_ctx) ==
                COHAVORA_PLUGIN_OK && temp_inst) {
            const int32_t rc = audio_desc->get_parameters_schema_json(
                temp_inst, buf.data(), buf.size(), &len);
            audio_desc->destroy_instance(temp_inst);
            if (rc == COHAVORA_PLUGIN_OK && len < buf.size()) {
                out_schema_json.assign(buf.data(), len);
                return COHAVORA_PLUGIN_OK;
            }
        }
        return COHAVORA_PLUGIN_INTERNAL_ERROR;
    }

    if (video_desc && video_desc->get_parameters_schema_json) {
        void* temp_inst = nullptr;
        if (video_desc->create_instance("{}", &temp_inst, video_desc->descriptor_ctx) ==
                COHAVORA_PLUGIN_OK && temp_inst) {
            const int32_t rc = video_desc->get_parameters_schema_json(
                temp_inst, buf.data(), buf.size(), &len);
            video_desc->destroy_instance(temp_inst);
            if (rc == COHAVORA_PLUGIN_OK && len < buf.size()) {
                out_schema_json.assign(buf.data(), len);
                return COHAVORA_PLUGIN_OK;
            }
        }
        return COHAVORA_PLUGIN_INTERNAL_ERROR;
    }

    return COHAVORA_PLUGIN_UNSUPPORTED;
}

PluginHost::ScopedLease::ScopedLease(const PluginHost* host) noexcept : host_(host) {
    if (host_) {
        host_->active_leases_.fetch_add(1, std::memory_order_acq_rel);
    }
}

PluginHost::ScopedLease::~ScopedLease() {
    Release();
}

PluginHost::ScopedLease::ScopedLease(ScopedLease&& other) noexcept
    : host_(std::exchange(other.host_, nullptr)) {}

PluginHost::ScopedLease& PluginHost::ScopedLease::operator=(ScopedLease&& other) noexcept {
    if (this != &other) {
        Release();
        host_ = std::exchange(other.host_, nullptr);
    }
    return *this;
}

void PluginHost::ScopedLease::Release() noexcept {
    if (auto* h = std::exchange(host_, nullptr)) {
        if (h->active_leases_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            std::lock_guard<std::mutex> lock(h->mutex_);
            h->lease_cv_.notify_all();
        }
    }
}

PluginHost::ScopedLease PluginHost::AcquireLease() const noexcept {
    return ScopedLease(this);
}

std::size_t PluginHost::ActiveLeaseCount() const noexcept {
    return active_leases_.load(std::memory_order_acquire);
}

void PluginHost::ShutdownAndUnloadAll() {
    std::vector<LoadedExternalModule> modules_to_unload;
    {
        std::unique_lock<std::mutex> lock(mutex_);
        lease_cv_.wait(lock, [this]() {
            return active_leases_.load(std::memory_order_acquire) == 0;
        });
        active_audio_plugin_id_.clear();
        active_video_plugin_id_.clear();
        audio_processors_.clear();
        video_processors_.clear();
        inference_providers_.clear();
        stage_timings_.clear();
        builtin_registered_ = false;
        ClearCrashModuleSlotsLocked();
        modules_to_unload.swap(external_modules_);
        external_modules_.reserve(kMaxExternalModules);
    }

    ModelPackManager::Instance().WaitForAllLeasesAndClear();

    // Reverse-order module shutdown and library unload ONLY after all leases drain.
    for (auto it = modules_to_unload.rbegin(); it != modules_to_unload.rend(); ++it) {
        if (it->module.shutdown) {
            try {
                it->module.shutdown(it->module.module_ctx);
            } catch (...) {
            }
        }
        if (it->native_lib.handle) {
            detail::UnloadPluginSharedLibrary(it->native_lib.handle);
            it->native_lib.handle = nullptr;
        }
    }
}

void PluginHost::RegisterCrashModuleSlotLocked(
    std::uintptr_t base,
    std::size_t size,
    const std::string& safe_label) noexcept {
    if (base == 0 || size == 0 || safe_label.empty()) {
        return;
    }
    for (auto& slot : crash_slots_) {
        const auto cur_base = slot.base.load(std::memory_order_relaxed);
        if (cur_base == 0 || cur_base == base) {
            const auto seq = slot.seq.load(std::memory_order_relaxed);
            slot.seq.store(seq + 1, std::memory_order_release); // odd = writing
            std::atomic_thread_fence(std::memory_order_release);
            slot.base.store(base, std::memory_order_relaxed);
            slot.size.store(size, std::memory_order_relaxed);
            std::array<char, 64> tmp{};
            const std::size_t copy_len = (std::min)(safe_label.size(), tmp.size() - 1);
            std::memcpy(tmp.data(), safe_label.data(), copy_len);
            for (std::size_t w = 0; w < slot.label_words.size(); ++w) {
                std::uint64_t word = 0;
                std::memcpy(&word, tmp.data() + w * sizeof(std::uint64_t), sizeof(std::uint64_t));
                slot.label_words[w].store(word, std::memory_order_relaxed);
            }
            slot.seq.store(seq + 2, std::memory_order_release); // even = stable
            return;
        }
    }
}

void PluginHost::UnregisterCrashModuleSlotLocked(std::uintptr_t base) noexcept {
    if (base == 0) {
        return;
    }
    for (auto& slot : crash_slots_) {
        if (slot.base.load(std::memory_order_relaxed) == base) {
            const auto seq = slot.seq.load(std::memory_order_relaxed);
            slot.seq.store(seq + 1, std::memory_order_release); // odd = writing
            std::atomic_thread_fence(std::memory_order_release);
            slot.base.store(0, std::memory_order_relaxed);
            slot.size.store(0, std::memory_order_relaxed);
            for (auto& word : slot.label_words) {
                word.store(0, std::memory_order_relaxed);
            }
            slot.seq.store(seq + 2, std::memory_order_release); // even = stable
            return;
        }
    }
}

void PluginHost::ClearCrashModuleSlotsLocked() noexcept {
    for (auto& slot : crash_slots_) {
        const auto seq = slot.seq.load(std::memory_order_relaxed);
        slot.seq.store(seq + 1, std::memory_order_release);
        std::atomic_thread_fence(std::memory_order_release);
        slot.base.store(0, std::memory_order_relaxed);
        slot.size.store(0, std::memory_order_relaxed);
        for (auto& word : slot.label_words) {
            word.store(0, std::memory_order_relaxed);
        }
        slot.seq.store(seq + 2, std::memory_order_release);
    }
}

bool PluginHost::TryAttributeModuleAddressStatic(
    std::uintptr_t address,
    char* out_safe_label,
    std::size_t out_cap,
    std::uint64_t* out_rva) noexcept {
    if (address == 0 || !out_safe_label || out_cap == 0 || !out_rva) {
        return false;
    }
    out_safe_label[0] = '\0';
    *out_rva = 0;

    for (const auto& slot : crash_slots_) {
        const auto s1 = slot.seq.load(std::memory_order_acquire);
        if ((s1 & 1u) != 0) {
            continue;
        }
        const std::uintptr_t base = slot.base.load(std::memory_order_relaxed);
        const std::size_t size = slot.size.load(std::memory_order_relaxed);
        std::array<char, 64> label_copy{};
        for (std::size_t w = 0; w < slot.label_words.size(); ++w) {
            const std::uint64_t word = slot.label_words[w].load(std::memory_order_relaxed);
            std::memcpy(label_copy.data() + w * sizeof(std::uint64_t), &word, sizeof(std::uint64_t));
        }
        std::atomic_thread_fence(std::memory_order_acquire);
        const auto s2 = slot.seq.load(std::memory_order_acquire);
        if (s1 != s2 || base == 0 || size == 0) {
            continue;
        }
        if (address >= base && (address - base) < size) {
            label_copy.back() = '\0';
            const std::size_t len = std::strlen(label_copy.data());
            const std::size_t copy_len = (std::min)(len, out_cap - 1);
            std::memcpy(out_safe_label, label_copy.data(), copy_len);
            out_safe_label[copy_len] = '\0';
            *out_rva = static_cast<std::uint64_t>(address - base);
            return true;
        }
    }
    return false;
}

void COHAVORA_PLUGIN_CALL PluginHost::HostLogCallback(
    int32_t level,
    const char* plugin_id,
    const char* safe_message,
    void* host_ctx) {
    auto* host = static_cast<PluginHost*>(host_ctx);
    const std::string clean_id = SanitizeIdentifier(plugin_id, "plugin");
    const std::string clean_msg = cohavora::security::TruncateUtf8Bytes(
        cohavora::security::RedactLogText(safe_message ? safe_message : ""), 512);

    PluginLogSinkFn sink_copy;
    if (host) {
        std::lock_guard<std::mutex> lock(host->mutex_);
        sink_copy = host->log_sink_;
    }
    if (sink_copy) {
        sink_copy(level, clean_id.c_str(), clean_msg.c_str());
    }
}

int32_t COHAVORA_PLUGIN_CALL PluginHost::HostOpenPackAssetCallback(
    const char* pack_id,
    const char* asset_rel_path,
    const uint8_t** out_bytes,
    size_t* out_len,
    void** out_lease,
    void* host_ctx) {
    (void)host_ctx;
    if (!pack_id || !asset_rel_path || !out_bytes || !out_len || !out_lease) {
        return COHAVORA_PLUGIN_INVALID_ARG;
    }
    PackAssetLeaseHandle* handle = nullptr;
    const cohavora_plugin_result rc = ModelPackManager::Instance().OpenAsset(
        pack_id, asset_rel_path, out_bytes, out_len, &handle);
    *out_lease = handle;
    return rc;
}

void COHAVORA_PLUGIN_CALL PluginHost::HostClosePackAssetCallback(
    void* lease,
    void* host_ctx) {
    (void)host_ctx;
    ModelPackManager::Instance().CloseAsset(static_cast<PackAssetLeaseHandle*>(lease));
}

int32_t COHAVORA_PLUGIN_CALL PluginHost::HostDecryptPackAssetCallback(
    const char* pack_id,
    const char* asset_rel_path,
    const uint8_t* cipher,
    size_t cipher_len,
    uint8_t* out_plain,
    size_t out_cap,
    size_t* out_len,
    void* host_ctx) {
    (void)host_ctx;
    return ModelPackManager::Instance().DecryptAsset(
        pack_id, asset_rel_path, cipher, cipher_len, out_plain, out_cap, out_len);
}

int32_t COHAVORA_PLUGIN_CALL PluginHost::HostRegisterAudioCallback(
    const struct cohavora_audio_effect_descriptor_v1* desc,
    void* host_ctx) {
    auto* host = static_cast<PluginHost*>(host_ctx);
    return host ? host->RegisterAudioProcessor(desc) : COHAVORA_PLUGIN_INVALID_ARG;
}

int32_t COHAVORA_PLUGIN_CALL PluginHost::HostRegisterVideoCallback(
    const struct cohavora_video_effect_descriptor_v1* desc,
    void* host_ctx) {
    auto* host = static_cast<PluginHost*>(host_ctx);
    return host ? host->RegisterVideoProcessor(desc) : COHAVORA_PLUGIN_INVALID_ARG;
}

int32_t COHAVORA_PLUGIN_CALL PluginHost::HostRegisterInferenceCallback(
    const struct cohavora_inference_provider_v1* desc,
    void* host_ctx) {
    auto* host = static_cast<PluginHost*>(host_ctx);
    return host ? host->RegisterInferenceProvider(desc) : COHAVORA_PLUGIN_INVALID_ARG;
}

void COHAVORA_PLUGIN_CALL PluginHost::HostReportStageTimingCallback(
    const char* plugin_id,
    const char* stage_name,
    uint64_t elapsed_us,
    void* host_ctx) {
    auto* host = static_cast<PluginHost*>(host_ctx);
    if (!host || !plugin_id || !stage_name) {
        return;
    }
    const std::string clean_id = SanitizeIdentifier(plugin_id, "plugin");
    const std::string clean_stage = SanitizeIdentifier(stage_name, "stage");
    std::lock_guard<std::mutex> lock(host->mutex_);
    for (auto& b : host->stage_timings_) {
        if (b.plugin_id == clean_id && b.stage_name == clean_stage) {
            ++b.count;
            b.total_us += elapsed_us;
            if (elapsed_us > b.max_us) b.max_us = elapsed_us;
            return;
        }
    }
    if (host->stage_timings_.size() < kMaxStageTimings) {
        host->stage_timings_.push_back(StageTimingBucket{
            clean_id, clean_stage, 1, elapsed_us, elapsed_us});
    }
}

} // namespace cohavora::plugin
