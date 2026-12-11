// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "cohavora_media_effect_c.h"
#include "kernel_c_internal.h"

#include "src/media/uplink_noise_suppressor.h"
#include "src/media/video_effect_frame_interceptor.h"
#include "src/plugin/pack/model_pack_manager.h"
#include "src/plugin/plugin_host.h"
#include "src/plugin/plugin_safe_mode.h"
#include "src/plugin/video/video_effect_controller.h"
#include "src/plugin/video/video_effect_pipeline.h"

#if defined(__ANDROID__) || defined(COHAVORA_IS_OHOS)
#include "src/plugin/gpu/gles3_effect_renderer.h"
#if defined(__ANDROID__)
#include <android/log.h>
#endif
#elif defined(__APPLE__)
#include "src/plugin/gpu/metal_effect_renderer.h"
#endif

#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

using namespace cohavora::kernel_c_detail;
using cohavora::media::SharedVideoEffectFrameInterceptor;
using cohavora::plugin::IVideoEffectRenderer;
using cohavora::plugin::ModelPackManager;
using cohavora::plugin::PluginHost;
using cohavora::plugin::PluginSafeMode;
using cohavora::plugin::VideoEffectController;
using cohavora::plugin::VideoEffectPipeline;
using cohavora::plugin::VideoEffectPipelineOptions;
using cohavora::plugin::VideoEffectRenderInput;

cohavora_status MapPluginResult(cohavora_plugin_result rc) noexcept {
    switch (rc) {
        case COHAVORA_PLUGIN_OK:
            return COHAVORA_STATUS_OK;
        case COHAVORA_PLUGIN_INVALID_ARG:
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        case COHAVORA_PLUGIN_ABI_MISMATCH:
        case COHAVORA_PLUGIN_UNSUPPORTED:
            return COHAVORA_STATUS_UNSUPPORTED;
        case COHAVORA_PLUGIN_INIT_FAILED:
            return COHAVORA_STATUS_INIT_FAILED;
        case COHAVORA_PLUGIN_BUSY:
            return COHAVORA_STATUS_QUEUE_FULL;
        case COHAVORA_PLUGIN_TIMEOUT:
            return COHAVORA_STATUS_TIMEOUT;
        case COHAVORA_PLUGIN_VERIFY_FAILED:
        case COHAVORA_PLUGIN_E2EE_BLOCKED:
            return COHAVORA_STATUS_E2EE_FAILED;
        case COHAVORA_PLUGIN_INTERNAL_ERROR:
        default:
            return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status WriteStringBuffer(const std::string& value,
                                  char* out_buf,
                                  size_t out_cap,
                                  size_t* out_len) noexcept {
    if (!out_buf && !out_len) {
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    }
    if (out_len) {
        *out_len = value.size();
    }
    if (!out_buf || out_cap < value.size() + 1u) {
        if (out_buf && out_cap > 0) {
            out_buf[0] = '\0';
        }
        return COHAVORA_STATUS_BUFFER_TOO_SMALL;
    }
    if (!value.empty()) {
        std::memcpy(out_buf, value.data(), value.size());
    }
    out_buf[value.size()] = '\0';
    return COHAVORA_STATUS_OK;
}

#if defined(__ANDROID__) || defined(COHAVORA_IS_OHOS)
class Gles3VideoEffectRendererAdapter final : public IVideoEffectRenderer {
public:
    bool SupportsNativeFrameKind(uint32_t frame_kind) const noexcept override {
#if defined(__ANDROID__)
        return frame_kind == LK_NATIVE_FRAME_ANDROID_AHARDWAREBUFFER;
#elif defined(COHAVORA_IS_OHOS)
        return frame_kind == LK_NATIVE_FRAME_OHOS_NATIVE_BUFFER;
#else
        (void)frame_kind;
        return false;
#endif
    }

    bool EnsureInitialized(std::string* out_error = nullptr) override {
        std::lock_guard<std::mutex> lock(mutex_);
        return EnsureInitializedLocked(out_error);
    }

    bool ProcessNativeFrame(const lk_native_frame_descriptor& in_frame,
                            const VideoEffectRenderInput& input,
                            lk_native_frame_descriptor* out_frame,
                            std::string* out_error = nullptr) override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!EnsureInitializedLocked(out_error)) {
            return false;
        }
        cohavora::plugin::Gles3RenderParams params;
        params.config = input.config;
        params.reshape_mesh = input.reshape_mesh;
        params.segmentation_mask = {
            input.segmentation_mask.data,
            input.segmentation_mask.width,
            input.segmentation_mask.height,
            input.segmentation_mask.stride_bytes,
            input.segmentation_mask.revision,
        };
        params.virtual_bg_image = {
            input.background_image.rgba_data,
            input.background_image.width,
            input.background_image.height,
            input.background_image.stride_bytes,
            input.background_image.revision,
        };
        params.hald_clut_image = {
            input.lut_image.rgba_data,
            input.lut_image.width,
            input.lut_image.height,
            input.lut_image.stride_bytes,
            input.lut_image.revision,
        };
        cohavora::plugin::Gles3RenderDiagnostics diag{};
        const bool ok = renderer_->ProcessNativeFrame(in_frame, params, out_frame, &diag);
#if defined(__ANDROID__)
        if (ok) {
            const auto stats = renderer_->GetStats();
            if (stats.frames_rendered == 1 || (stats.frames_rendered % 60u) == 0u) {
                __android_log_print(
                    ANDROID_LOG_INFO,
                    "CohavoraGles3Effect",
                    "zero_copy_hit frames=%llu zero_copy=%llu in_zc=%d out_zc=%d cpu_fence_fb=%llu pool_alloc=%u total_us=%llu",
                    static_cast<unsigned long long>(stats.frames_rendered),
                    static_cast<unsigned long long>(stats.zero_copy_frames),
                    diag.used_zero_copy_input ? 1 : 0,
                    diag.used_zero_copy_output ? 1 : 0,
                    static_cast<unsigned long long>(stats.cpu_fence_fallbacks),
                    static_cast<unsigned int>(stats.pool_slots_allocated),
                    static_cast<unsigned long long>(diag.total_us));
            }
        }
#endif
        return ok;
    }

    void ReleaseResources() noexcept override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (renderer_) {
            renderer_->ReleaseResources();
            renderer_.reset();
        }
        init_attempted_ = false;
    }

private:
    bool EnsureInitializedLocked(std::string* out_error) {
        if (renderer_ && renderer_->IsValid()) {
            return true;
        }
        if (init_attempted_) {
            if (out_error) {
                *out_error = "gles3_effect_renderer_unavailable";
            }
            return false;
        }
        init_attempted_ = true;
        cohavora::plugin::Gles3RendererOptions opts;
        opts.restore_previous_egl_context = true;
        renderer_ = cohavora::plugin::Gles3EffectRenderer::Create(opts);
        if (!renderer_ || !renderer_->IsValid()) {
            renderer_.reset();
            if (out_error) {
                *out_error = "gles3_effect_renderer_init_failed";
            }
            return false;
        }
        return true;
    }

    std::mutex mutex_;
    std::unique_ptr<cohavora::plugin::Gles3EffectRenderer> renderer_;
    bool init_attempted_ = false;
};
#elif defined(__APPLE__)
class LazyMetalVideoEffectRendererAdapter final : public IVideoEffectRenderer {
public:
    bool SupportsNativeFrameKind(uint32_t frame_kind) const noexcept override {
        return metal_.SupportsNativeFrameKind(frame_kind);
    }

    bool EnsureInitialized(std::string* out_error = nullptr) override {
        std::lock_guard<std::mutex> lock(mutex_);
        return EnsureInitializedLocked(out_error);
    }

    bool ProcessNativeFrame(const lk_native_frame_descriptor& in_frame,
                            const VideoEffectRenderInput& input,
                            lk_native_frame_descriptor* out_frame,
                            std::string* out_error = nullptr) override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!EnsureInitializedLocked(out_error)) {
            return false;
        }
        return metal_.ProcessNativeFrame(in_frame, input, out_frame, out_error);
    }

    void ReleaseResources() noexcept override {
        std::lock_guard<std::mutex> lock(mutex_);
        metal_.ReleaseResources();
        metal_.Shutdown();
        init_attempted_ = false;
    }

private:
    bool EnsureInitializedLocked(std::string* out_error) {
        if (metal_.IsInitialized()) {
            return true;
        }
        if (init_attempted_) {
            if (out_error) *out_error = "metal_effect_renderer_unavailable";
            return false;
        }
        init_attempted_ = true;
        return metal_.Initialize(out_error);
    }

    std::mutex mutex_;
    cohavora::plugin::MetalEffectRenderer metal_;
    bool init_attempted_ = false;
};
#endif

std::shared_ptr<IVideoEffectRenderer> CreatePlatformVideoEffectRenderer() {
#if defined(__ANDROID__) || defined(COHAVORA_IS_OHOS)
    return std::make_shared<Gles3VideoEffectRendererAdapter>();
#elif defined(__APPLE__)
    return std::make_shared<LazyMetalVideoEffectRendererAdapter>();
#else
    return nullptr;
#endif
}

struct AttachedVideoSourceEntry {
    std::weak_ptr<livekit::VideoSource> source;
    std::shared_ptr<SharedVideoEffectFrameInterceptor> interceptor;
};

struct RuntimeMediaEffectState {
    std::weak_ptr<livekit::KernelRuntime> lease_weak;
    std::shared_ptr<VideoEffectController> controller = std::make_shared<VideoEffectController>();
    std::atomic<bool> e2ee_required{false};
    std::mutex attach_mutex;
    std::unordered_map<const livekit::VideoSource*, AttachedVideoSourceEntry> attached_sources;
    std::vector<std::weak_ptr<livekit::AudioSource>> known_audio_sources;
};

std::mutex& RuntimeEffectRegistryMutex() {
    static auto* const m = new std::mutex();
    return *m;
}

std::unordered_map<const livekit::KernelRuntime*, std::shared_ptr<RuntimeMediaEffectState>>&
RuntimeEffectRegistry() {
    static auto* const map =
        new std::unordered_map<const livekit::KernelRuntime*, std::shared_ptr<RuntimeMediaEffectState>>();
    return *map;
}

std::shared_ptr<RuntimeMediaEffectState> FindRuntimeStateByLease(
    const livekit::KernelRuntime* lease_key) {
    if (!lease_key) {
        return nullptr;
    }
    std::lock_guard<std::mutex> lock(RuntimeEffectRegistryMutex());
    auto& reg = RuntimeEffectRegistry();
    const auto it = reg.find(lease_key);
    if (it == reg.end() || it->second->lease_weak.expired()) {
        return nullptr;
    }
    return it->second;
}

std::shared_ptr<RuntimeMediaEffectState> GetOrCreateRuntimeState(cohavora_kernel_runtime* runtime) {
    if (!runtime || !runtime->lease) {
        return nullptr;
    }
    PluginHost::Instance().RegisterBuiltinPlugins();

    std::lock_guard<std::mutex> lock(RuntimeEffectRegistryMutex());
    auto& reg = RuntimeEffectRegistry();
    for (auto it = reg.begin(); it != reg.end();) {
        if (it->second->lease_weak.expired()) {
            it = reg.erase(it);
        } else {
            ++it;
        }
    }
    const livekit::KernelRuntime* key = runtime->lease.get();
    auto it = reg.find(key);
    if (it != reg.end()) {
        return it->second;
    }
    auto state = std::make_shared<RuntimeMediaEffectState>();
    state->lease_weak = runtime->lease;
    reg.emplace(key, state);
    return state;
}

bool IsExternalVideoPluginAdmittedForE2ee(const std::string& plugin_id) {
    if (plugin_id.empty()) {
        return true;
    }
    bool is_builtin = false;
    bool is_signed = false;
    for (const auto& entry : PluginHost::Instance().ListCatalog()) {
        if (entry.plugin_id == plugin_id) {
            is_builtin = entry.is_builtin;
            is_signed = entry.is_signed_verified;
            break;
        }
    }
    return PluginSafeMode::Instance().CheckAdmission(
               plugin_id, is_builtin, is_signed, /*e2ee_required=*/true) == COHAVORA_PLUGIN_OK;
}

void EnforceE2eeOnRuntimeState(const std::shared_ptr<RuntimeMediaEffectState>& state, bool required) {
    if (!state) {
        return;
    }
    state->e2ee_required.store(required, std::memory_order_release);
    if (required) {
        const auto cfg = state->controller->GetConfig();
        if (!cfg.external_plugin.active_plugin_id.empty() &&
            !IsExternalVideoPluginAdmittedForE2ee(cfg.external_plugin.active_plugin_id)) {
            std::string err;
            state->controller->SetActiveExternalPlugin(
                cfg.external_plugin.active_plugin_id, false, true, false, &err);
        }
    }

    std::vector<std::shared_ptr<SharedVideoEffectFrameInterceptor>> interceptors;
    std::vector<std::shared_ptr<livekit::VideoSource>> video_sources;
    std::vector<std::shared_ptr<livekit::AudioSource>> audio_sources;
    {
        std::lock_guard<std::mutex> lock(state->attach_mutex);
        for (auto it = state->attached_sources.begin(); it != state->attached_sources.end();) {
            if (auto vsrc = it->second.source.lock()) {
                video_sources.push_back(std::move(vsrc));
                if (it->second.interceptor) {
                    interceptors.push_back(it->second.interceptor);
                }
                ++it;
            } else {
                it = state->attached_sources.erase(it);
            }
        }
        for (auto it = state->known_audio_sources.begin(); it != state->known_audio_sources.end();) {
            if (auto asrc = it->lock()) {
                audio_sources.push_back(std::move(asrc));
                ++it;
            } else {
                it = state->known_audio_sources.erase(it);
            }
        }
    }

    for (const auto& interceptor : interceptors) {
        interceptor->SetE2eeRequired(required);
    }
    for (const auto& vsrc : video_sources) {
        if (required) {
            vsrc->SetE2eeRequired(true);
        }
    }
    for (const auto& asrc : audio_sources) {
        asrc->SetE2eeRequired(required || asrc->IsE2eeRequired());
    }
}

} // namespace

extern "C" {

cohavora_status cohavora_media_plugin_register_pack_dir(
    cohavora_kernel_runtime* runtime,
    const char* dir_path) {
    try {
        if (!runtime || !runtime->lease || KernelIsNullOrEmpty(dir_path)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        PluginHost::Instance().RegisterBuiltinPlugins();
        auto state = GetOrCreateRuntimeState(runtime);
        const bool e2ee_req = state && state->e2ee_required.load(std::memory_order_acquire);
        return MapPluginResult(
            ModelPackManager::Instance().RegisterPackDirectory(dir_path, e2ee_req));
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_media_plugin_import_chvpack(
    cohavora_kernel_runtime* runtime,
    const char* chvpack_path,
    uint8_t require_e2ee_signature,
    char* out_pack_id,
    size_t out_cap) {
    try {
        if (!runtime || !runtime->lease || KernelIsNullOrEmpty(chvpack_path)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (out_pack_id && out_cap > 0) {
            out_pack_id[0] = '\0';
        }
        PluginHost::Instance().RegisterBuiltinPlugins();
        auto state = GetOrCreateRuntimeState(runtime);
        const bool effective_e2ee = (require_e2ee_signature != 0) ||
            (state && state->e2ee_required.load(std::memory_order_acquire));
        std::string pack_id;
        std::string err_code;
        const cohavora_plugin_result rc = ModelPackManager::Instance().ImportPack(
            chvpack_path, effective_e2ee, &pack_id, &err_code);
        if (rc != COHAVORA_PLUGIN_OK) {
            return MapPluginResult(rc);
        }
        if (out_pack_id) {
            if (out_cap < pack_id.size() + 1u) {
                return COHAVORA_STATUS_BUFFER_TOO_SMALL;
            }
            if (!pack_id.empty()) {
                std::memcpy(out_pack_id, pack_id.data(), pack_id.size());
            }
            out_pack_id[pack_id.size()] = '\0';
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_media_plugin_list_catalog_json(
    cohavora_kernel_runtime* runtime,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    try {
        if (!runtime || !runtime->lease) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        PluginHost::Instance().RegisterBuiltinPlugins();
        const std::string catalog_json = PluginHost::Instance().ListCatalogJson();
        return WriteStringBuffer(catalog_json, out_buf, out_cap, out_len);
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_media_plugin_get_schema_json(
    cohavora_kernel_runtime* runtime,
    const char* plugin_id,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    try {
        if (!runtime || !runtime->lease || KernelIsNullOrEmpty(plugin_id)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = GetOrCreateRuntimeState(runtime);
        if (!state) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        if (std::string_view(plugin_id) == "builtin.video_effect") {
            const std::string schema = state->controller->ExportPropertiesSchemaJson();
            return WriteStringBuffer(schema, out_buf, out_cap, out_len);
        }
        std::string schema;
        const cohavora_plugin_result rc =
            PluginHost::Instance().GetSchemaJson(plugin_id, schema);
        if (rc != COHAVORA_PLUGIN_OK) {
            return rc == COHAVORA_PLUGIN_UNSUPPORTED
                ? COHAVORA_STATUS_NOT_FOUND
                : MapPluginResult(rc);
        }
        return WriteStringBuffer(schema, out_buf, out_cap, out_len);
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_media_plugin_set_active(
    cohavora_kernel_runtime* runtime,
    const char* plugin_id,
    uint8_t active,
    uint8_t e2ee_required) {
    try {
        if (!runtime || !runtime->lease || KernelIsNullOrEmpty(plugin_id)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = GetOrCreateRuntimeState(runtime);
        if (!state) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        if (e2ee_required != 0 && !state->e2ee_required.load(std::memory_order_acquire)) {
            EnforceE2eeOnRuntimeState(state, true);
        }
        const bool effective_e2ee = (e2ee_required != 0) ||
            state->e2ee_required.load(std::memory_order_acquire);
        auto& host = PluginHost::Instance();
        const cohavora_plugin_result rc =
            host.SetPluginActive(plugin_id, active != 0, effective_e2ee);
        if (rc != COHAVORA_PLUGIN_OK) {
            return MapPluginResult(rc);
        }

        if (host.FindVideoProcessor(plugin_id) != nullptr) {
            bool is_signed = false;
            for (const auto& entry : host.ListCatalog()) {
                if (entry.plugin_id == plugin_id) {
                    is_signed = entry.is_builtin || entry.is_signed_verified;
                    break;
                }
            }
            std::string err;
            state->controller->SetActiveExternalPlugin(
                plugin_id, active != 0, effective_e2ee, is_signed, &err);
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_media_plugin_set_e2ee_required(
    cohavora_kernel_runtime* runtime,
    uint8_t e2ee_required) {
    try {
        if (!runtime || !runtime->lease) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = GetOrCreateRuntimeState(runtime);
        if (!state) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        EnforceE2eeOnRuntimeState(state, e2ee_required != 0);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_video_effect_set_config_json(
    cohavora_kernel_runtime* runtime,
    const char* config_json) {
    try {
        if (!runtime || !runtime->lease || KernelIsNullOrEmpty(config_json)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = GetOrCreateRuntimeState(runtime);
        if (!state) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        VideoEffectController probe;
        probe.SetConfig(state->controller->GetConfig());
        std::string err;
        if (!probe.SetConfigJson(config_json, &err)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (state->e2ee_required.load(std::memory_order_acquire)) {
            const auto candidate = probe.GetConfig();
            if ((candidate.IsExternalPluginActive() ||
                 (candidate.virtual_background.mode == cohavora::plugin::VirtualBackgroundMode::Plugin &&
                  !candidate.external_plugin.active_plugin_id.empty())) &&
                !IsExternalVideoPluginAdmittedForE2ee(candidate.external_plugin.active_plugin_id)) {
                return COHAVORA_STATUS_E2EE_FAILED;
            }
        }
        if (!state->controller->SetConfigJson(config_json, &err)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_video_effect_get_config_json(
    cohavora_kernel_runtime* runtime,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    try {
        if (!runtime || !runtime->lease) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = GetOrCreateRuntimeState(runtime);
        if (!state) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        const std::string cfg_json = state->controller->GetConfigJson();
        return WriteStringBuffer(cfg_json, out_buf, out_cap, out_len);
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_video_effect_attach_source(
    cohavora_kernel_runtime* runtime,
    cohavora_video_source* source) {
    try {
        if (!runtime || !runtime->lease || !source || !source->source) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = GetOrCreateRuntimeState(runtime);
        if (!state) {
            return COHAVORA_STATUS_INVALID_STATE;
        }

        const bool effective_e2ee =
            state->e2ee_required.load(std::memory_order_acquire) ||
            source->source->IsE2eeRequired();
        VideoEffectPipelineOptions pipe_opts;
        pipe_opts.e2ee_required = effective_e2ee;
        auto pipeline = std::make_shared<VideoEffectPipeline>(state->controller, pipe_opts);
        auto renderer = CreatePlatformVideoEffectRenderer();
        if (renderer) {
            pipeline->SetRenderer(renderer);
        }
        auto interceptor = std::make_shared<SharedVideoEffectFrameInterceptor>(
            std::move(pipeline), std::move(renderer));

        {
            std::lock_guard<std::mutex> lock(state->attach_mutex);
            for (auto it = state->attached_sources.begin(); it != state->attached_sources.end();) {
                if (it->second.source.expired()) {
                    it = state->attached_sources.erase(it);
                } else {
                    ++it;
                }
            }
            state->attached_sources[source->source.get()] =
                AttachedVideoSourceEntry{source->source, interceptor};
        }

        source->source->SetFrameInterceptor(std::move(interceptor));
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_video_effect_detach_source(
    cohavora_kernel_runtime* runtime,
    cohavora_video_source* source) {
    try {
        if (!runtime || !runtime->lease || !source || !source->source) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = GetOrCreateRuntimeState(runtime);
        if (!state) {
            return COHAVORA_STATUS_INVALID_STATE;
        }

        {
            std::lock_guard<std::mutex> lock(state->attach_mutex);
            state->attached_sources.erase(source->source.get());
        }
        source->source->ClearFrameInterceptor();
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_audio_denoise_set_mode(
    cohavora_audio_source* source,
    int32_t mode,
    const char* plugin_id,
    const char* options_json) {
    try {
        if (!source || !source->source) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        livekit::NoiseSuppressionMode ns_mode = livekit::NoiseSuppressionMode::Standard;
        switch (mode) {
            case COHAVORA_AUDIO_NS_OFF:
                ns_mode = livekit::NoiseSuppressionMode::Off;
                break;
            case COHAVORA_AUDIO_NS_STANDARD:
                ns_mode = livekit::NoiseSuppressionMode::Standard;
                break;
            case COHAVORA_AUDIO_NS_AI_ENHANCED:
                ns_mode = livekit::NoiseSuppressionMode::AiEnhanced;
                break;
            default:
                return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        PluginHost::Instance().RegisterBuiltinPlugins();
        bool runtime_e2ee = false;
        if (auto state = FindRuntimeStateByLease(source->runtime_lease.get())) {
            runtime_e2ee = state->e2ee_required.load(std::memory_order_acquire);
            std::lock_guard<std::mutex> lock(state->attach_mutex);
            bool already_tracked = false;
            for (auto it = state->known_audio_sources.begin(); it != state->known_audio_sources.end();) {
                auto locked = it->lock();
                if (!locked) {
                    it = state->known_audio_sources.erase(it);
                } else {
                    if (locked.get() == source->source.get()) {
                        already_tracked = true;
                    }
                    ++it;
                }
            }
            if (!already_tracked) {
                state->known_audio_sources.push_back(source->source);
            }
        }
        const bool effective_e2ee = runtime_e2ee || source->source->IsE2eeRequired();
        const std::string pid = plugin_id ? plugin_id : "";
        const std::string opts = (options_json && options_json[0] != '\0') ? options_json : "{}";
        const auto st = source->source->ConfigureNoiseSuppression(ns_mode, pid, opts, effective_e2ee);
        if (st.last_error_code == "e2ee_unsigned_plugin_blocked") {
            return COHAVORA_STATUS_E2EE_FAILED;
        }
        if (!pid.empty() && st.last_error_code == "plugin_not_found") {
            return COHAVORA_STATUS_NOT_FOUND;
        }
        if (!pid.empty() && st.plugin_faulted) {
            return COHAVORA_STATUS_INIT_FAILED;
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_audio_denoise_get_3a_directive(
    const cohavora_audio_source* source,
    cohavora_platform_3a_directive* out_directive) {
    try {
        if (!source || !source->source || !KernelHasValidStructSize(out_directive)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        *out_directive = source->source->GetPlatform3aDirective();
        out_directive->struct_size = sizeof(*out_directive);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_audio_source_get_diagnostics(
    const cohavora_audio_source* source,
    cohavora_audio_uplink_diagnostics* out_diag) {
    try {
        if (!source || !source->source || !KernelHasValidStructSize(out_diag)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        source->source->FillDiagnostics(out_diag);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

} // extern "C"
