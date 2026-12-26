// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "cohavora_media_effect_c.h"
#include "kernel_c_internal.h"

#include "src/media/uplink_noise_suppressor.h"
#include "src/media/video_effect_frame_interceptor.h"
#include "src/plugin/builtin/builtin_video_effect_assets.h"
#include "src/plugin/pack/model_pack_manager.h"
#include "src/plugin/plugin_host.h"
#include "src/plugin/plugin_safe_mode.h"
#include "src/plugin/video/video_effect_controller.h"
#include "src/plugin/video/video_effect_pipeline.h"

#include <nlohmann/json.hpp>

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
        return frame_kind == LK_NATIVE_FRAME_OHOS_NATIVEBUFFER;
#else
        (void)frame_kind;
        return false;
#endif
    }

    bool SupportsCpuToNative() const noexcept override {
        return true;
    }

    bool AppliesInputRotation() const noexcept override {
        return true;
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
        const cohavora::plugin::Gles3RenderParams params = BuildParams(input);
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
        if (!ok && out_error && out_error->empty()) {
            *out_error = "gles3_native_frame_failed";
        }
        return ok;
    }

    bool ProcessCpuToNative(const cohavora_video_cpu_frame_v1& in_frame,
                            const VideoEffectRenderInput& input,
                            lk_native_frame_descriptor* out_frame,
                            std::string* out_error = nullptr) override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!EnsureInitializedLocked(out_error)) {
            return false;
        }
        const cohavora::plugin::Gles3RenderParams params = BuildParams(input);
        cohavora::plugin::Gles3RenderDiagnostics diag{};
        const bool ok = renderer_->ProcessCpuToNative(in_frame, params, out_frame, &diag);
        if (!ok && out_error && out_error->empty()) {
            *out_error = "gles3_cpu_to_native_failed";
        }
        return ok;
    }

    bool ProcessCpuFrame(const cohavora_video_cpu_frame_v1& in_frame,
                         const VideoEffectRenderInput& input,
                         cohavora_video_cpu_frame_v1* out_frame,
                         std::string* out_error = nullptr) override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!EnsureInitializedLocked(out_error)) {
            return false;
        }
        const cohavora::plugin::Gles3RenderParams params = BuildParams(input);
        cohavora::plugin::Gles3RenderDiagnostics diag{};
        const bool ok = renderer_->ProcessCpuFrame(in_frame, params, out_frame, &diag);
        if (!ok && out_error && out_error->empty()) {
            *out_error = "gles3_cpu_frame_failed";
        }
        return ok;
    }

    bool PollAsyncInferenceCpuFrame(cohavora_video_cpu_frame_v1* out_lowres_frame,
                                    std::vector<uint8_t>& out_storage) override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!renderer_ || !renderer_->IsValid()) {
            return false;
        }
        return renderer_->PollAsyncInferenceCpuFrame(out_lowres_frame, out_storage);
    }

    void ResetTemporalState() noexcept override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (renderer_) {
            renderer_->ResetTemporalState();
        }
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
    static cohavora::plugin::Gles3RenderParams BuildParams(const VideoEffectRenderInput& input) noexcept {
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
        params.semantic_face_mask = {
            input.semantic_face_mask.rgba_data,
            input.semantic_face_mask.width,
            input.semantic_face_mask.height,
            input.semantic_face_mask.stride_bytes,
            input.semantic_face_mask.revision,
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
        params.tracking_confidence_fade = input.tracking_confidence_fade;
        params.backlight_lift = input.backlight_lift;
        params.estimated_noise = input.estimated_noise;
        params.virtual_bg_privacy_shield = input.virtual_bg_privacy_shield;
        params.request_async_inference_sample = input.request_async_inference_sample;
        params.apply_input_rotation = true;
        return params;
    }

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

    bool SupportsCpuToNative() const noexcept override {
        return metal_.SupportsCpuToNative();
    }

    bool AppliesInputRotation() const noexcept override {
        return metal_.AppliesInputRotation();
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

    bool ProcessCpuToNative(const cohavora_video_cpu_frame_v1& in_frame,
                            const VideoEffectRenderInput& input,
                            lk_native_frame_descriptor* out_frame,
                            std::string* out_error = nullptr) override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!EnsureInitializedLocked(out_error)) {
            return false;
        }
        return metal_.ProcessCpuToNative(in_frame, input, out_frame, out_error);
    }

    bool ProcessCpuFrame(const cohavora_video_cpu_frame_v1& in_frame,
                         const VideoEffectRenderInput& input,
                         cohavora_video_cpu_frame_v1* out_frame,
                         std::string* out_error = nullptr) override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!EnsureInitializedLocked(out_error)) {
            return false;
        }
        return metal_.ProcessCpuFrame(in_frame, input, out_frame, out_error);
    }

    bool AcquireAsyncInferenceNativeFrame(lk_native_frame_descriptor* out_lowres_native) override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!metal_.IsInitialized()) {
            return false;
        }
        return metal_.AcquireAsyncInferenceNativeFrame(out_lowres_native);
    }

    void ResetTemporalState() noexcept override {
        std::lock_guard<std::mutex> lock(mutex_);
        metal_.ResetTemporalState();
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

struct CachedRgbaAsset {
    std::shared_ptr<const std::vector<uint8_t>> rgba;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t stride_bytes = 0;
    std::string source_key;

    [[nodiscard]] bool IsValid() const noexcept {
        return rgba && !rgba->empty() && width > 0 && height > 0 && stride_bytes >= width * 4u;
    }

    void Clear() noexcept {
        rgba.reset();
        width = 0;
        height = 0;
        stride_bytes = 0;
        source_key.clear();
    }
};

struct RuntimeMediaEffectState {
    std::weak_ptr<livekit::KernelRuntime> lease_weak;
    std::shared_ptr<VideoEffectController> controller = std::make_shared<VideoEffectController>();
    std::atomic<bool> e2ee_required{false};
    std::mutex attach_mutex;
    std::unordered_map<const livekit::VideoSource*, AttachedVideoSourceEntry> attached_sources;
    std::vector<std::weak_ptr<livekit::AudioSource>> known_audio_sources;
    CachedRgbaAsset cached_background_rgba;
    CachedRgbaAsset cached_lut_rgba;
    std::string inference_runtime_dirs;
};

const char* InferenceBackendKindToString(cohavora::plugin::InferenceBackendKind kind) noexcept {
    switch (kind) {
        case cohavora::plugin::InferenceBackendKind::Ort:
            return "ort";
        case cohavora::plugin::InferenceBackendKind::LiteRt:
            return "litert";
        case cohavora::plugin::InferenceBackendKind::MindSporeLite:
            return "mslite";
        case cohavora::plugin::InferenceBackendKind::CoreMl:
            return "coreml";
        case cohavora::plugin::InferenceBackendKind::Fallback:
            return "fallback";
        case cohavora::plugin::InferenceBackendKind::Unknown:
        default:
            return "unknown";
    }
}

std::vector<std::shared_ptr<VideoEffectPipeline>> CollectLivePipelinesLocked(
    RuntimeMediaEffectState& state) {
    std::vector<std::shared_ptr<VideoEffectPipeline>> out;
    for (auto it = state.attached_sources.begin(); it != state.attached_sources.end();) {
        if (it->second.source.expired()) {
            it = state.attached_sources.erase(it);
        } else {
            if (it->second.interceptor) {
                if (auto pipe = it->second.interceptor->pipeline()) {
                    out.push_back(std::move(pipe));
                }
            }
            ++it;
        }
    }
    return out;
}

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

cohavora_status cohavora_video_effect_set_inference_runtime_dirs(
    cohavora_kernel_runtime* runtime,
    const char* search_dirs) {
    try {
        if (!runtime || !runtime->lease) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = GetOrCreateRuntimeState(runtime);
        if (!state) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        const std::string dirs = search_dirs ? std::string(search_dirs) : std::string{};
        std::vector<std::shared_ptr<VideoEffectPipeline>> live;
        {
            std::lock_guard<std::mutex> lock(state->attach_mutex);
            state->inference_runtime_dirs = dirs;
            live = CollectLivePipelinesLocked(*state);
        }
        for (const auto& pipe : live) {
            pipe->SetRuntimeSearchDir(dirs);
        }
        return COHAVORA_STATUS_OK;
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
        {
            std::lock_guard<std::mutex> lock(state->attach_mutex);
            pipe_opts.runtime_search_dir = state->inference_runtime_dirs;
        }
        auto pipeline = std::make_shared<VideoEffectPipeline>(state->controller, pipe_opts);
        auto renderer = CreatePlatformVideoEffectRenderer();
        if (renderer) {
            pipeline->SetRenderer(renderer);
        }
        auto interceptor = std::make_shared<SharedVideoEffectFrameInterceptor>(
            pipeline, std::move(renderer));

        {
            std::lock_guard<std::mutex> lock(state->attach_mutex);
            for (auto it = state->attached_sources.begin(); it != state->attached_sources.end();) {
                if (it->second.source.expired()) {
                    it = state->attached_sources.erase(it);
                } else {
                    ++it;
                }
            }
            if (state->cached_background_rgba.IsValid()) {
                pipeline->SetBackgroundImageRgba(
                    state->cached_background_rgba.rgba->data(),
                    state->cached_background_rgba.width,
                    state->cached_background_rgba.height,
                    state->cached_background_rgba.stride_bytes,
                    state->cached_background_rgba.source_key);
            }
            if (state->cached_lut_rgba.IsValid()) {
                pipeline->SetLutImageRgba(
                    state->cached_lut_rgba.rgba->data(),
                    state->cached_lut_rgba.width,
                    state->cached_lut_rgba.height,
                    state->cached_lut_rgba.stride_bytes);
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

cohavora_status cohavora_media_plugin_configure_pack_download(
    cohavora_kernel_runtime* runtime,
    const char* pack_id,
    const char* download_url,
    const char* dest_chvpack_path) {
    try {
        if (!runtime || !runtime->lease || KernelIsNullOrEmpty(dest_chvpack_path)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const std::string dest_str(dest_chvpack_path);
        if (dest_str.find("..") != std::string::npos) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const std::string pid = KernelIsNullOrEmpty(pack_id)
            ? std::string(cohavora::plugin::kBuiltinVisionEffectPackId)
            : std::string(pack_id);
        const std::string url = KernelIsNullOrEmpty(download_url)
            ? cohavora::plugin::DefaultVisionPackDownloadUrlForCurrentPlatform()
            : std::string(download_url);
        if (url.rfind("https://", 0) != 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        cohavora::plugin::ConfigureVisionPackDownload(pid, url, dest_str);
        cohavora::plugin::EnsureDefaultPackDownloadCallbackRegistered();
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_media_plugin_trigger_pack_download(
    cohavora_kernel_runtime* runtime,
    const char* pack_id) {
    try {
        if (!runtime || !runtime->lease) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = GetOrCreateRuntimeState(runtime);
        if (!state) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        const std::string pid = KernelIsNullOrEmpty(pack_id)
            ? std::string(cohavora::plugin::kBuiltinVisionEffectPackId)
            : std::string(pack_id);
        if (pid != cohavora::plugin::kBuiltinVisionEffectPackId) {
            const auto spec = cohavora::plugin::GetVisionPackDownloadSpec(pid);
            if (!spec.configured) {
                return COHAVORA_STATUS_NOT_FOUND;
            }
        }
        cohavora::plugin::EnsureDefaultPackDownloadCallbackRegistered();
        std::vector<std::shared_ptr<VideoEffectPipeline>> pipelines;
        {
            std::lock_guard<std::mutex> lock(state->attach_mutex);
            pipelines = CollectLivePipelinesLocked(*state);
        }
        for (const auto& pipe : pipelines) {
            pipe->TriggerVisionPackDownloadAsync();
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_media_plugin_set_pack_download_handler(
    cohavora_pack_download_handler_fn handler,
    void* user_data) {
    try {
        if (!handler) {
            ModelPackManager::Instance().SetPackDownloadCancelableCallback({});
            return COHAVORA_STATUS_OK;
        }
        ModelPackManager::Instance().SetPackDownloadCancelableCallback(
            [handler, user_data](const std::string& url,
                                 const std::string& dest,
                                 const std::atomic<bool>* cancel_flag,
                                 std::string* out_error) -> bool {
                auto check_fn = [](void* ctx) -> int32_t {
                    const auto* flag = static_cast<const std::atomic<bool>*>(ctx);
                    return (flag && flag->load(std::memory_order_acquire)) ? 1 : 0;
                };
                char err_buf[256]{};
                const int32_t rc = handler(
                    url.c_str(),
                    dest.c_str(),
                    check_fn,
                    const_cast<void*>(static_cast<const void*>(cancel_flag)),
                    err_buf,
                    sizeof(err_buf),
                    user_data);
                err_buf[sizeof(err_buf) - 1] = '\0';
                if (rc != 0) {
                    if (out_error) {
                        *out_error = (err_buf[0] != '\0')
                            ? std::string(err_buf)
                            : std::string("custom_pack_download_failed");
                    }
                    return false;
                }
                return true;
            });
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_video_effect_set_background_rgba(
    cohavora_kernel_runtime* runtime,
    const uint8_t* rgba,
    uint32_t width,
    uint32_t height,
    uint32_t stride_bytes,
    const char* source_key) {
    try {
        if (!runtime || !runtime->lease) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = GetOrCreateRuntimeState(runtime);
        if (!state) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        if (!rgba || width == 0 || height == 0) {
            std::vector<std::shared_ptr<VideoEffectPipeline>> pipelines;
            {
                std::lock_guard<std::mutex> lock(state->attach_mutex);
                state->cached_background_rgba.Clear();
                pipelines = CollectLivePipelinesLocked(*state);
            }
            for (const auto& pipe : pipelines) {
                pipe->ClearBackgroundImage();
            }
            return COHAVORA_STATUS_OK;
        }
        if (width > 8192u || height > 8192u) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const uint32_t row_bytes = width * 4u;
        const uint32_t eff_stride = (stride_bytes == 0u) ? row_bytes : stride_bytes;
        if (eff_stride < row_bytes) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto packed = std::make_shared<std::vector<uint8_t>>(size_t{row_bytes} * height);
        for (uint32_t y = 0; y < height; ++y) {
            std::memcpy(
                packed->data() + size_t{y} * row_bytes,
                rgba + size_t{y} * eff_stride,
                row_bytes);
        }
        const std::string key = source_key ? std::string(source_key) : std::string{};
        std::vector<std::shared_ptr<VideoEffectPipeline>> pipelines;
        {
            std::lock_guard<std::mutex> lock(state->attach_mutex);
            state->cached_background_rgba.rgba = packed;
            state->cached_background_rgba.width = width;
            state->cached_background_rgba.height = height;
            state->cached_background_rgba.stride_bytes = row_bytes;
            state->cached_background_rgba.source_key = key;
            pipelines = CollectLivePipelinesLocked(*state);
        }
        for (const auto& pipe : pipelines) {
            pipe->SetBackgroundImageRgba(packed->data(), width, height, row_bytes, key);
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_video_effect_set_lut_rgba(
    cohavora_kernel_runtime* runtime,
    const uint8_t* rgba,
    uint32_t width,
    uint32_t height,
    uint32_t stride_bytes) {
    try {
        if (!runtime || !runtime->lease) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = GetOrCreateRuntimeState(runtime);
        if (!state) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        if (!rgba || width == 0 || height == 0) {
            std::vector<std::shared_ptr<VideoEffectPipeline>> pipelines;
            {
                std::lock_guard<std::mutex> lock(state->attach_mutex);
                state->cached_lut_rgba.Clear();
                pipelines = CollectLivePipelinesLocked(*state);
            }
            for (const auto& pipe : pipelines) {
                pipe->ClearLutImage();
            }
            return COHAVORA_STATUS_OK;
        }
        if (width > 4096u || height > 4096u) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const uint32_t row_bytes = width * 4u;
        const uint32_t eff_stride = (stride_bytes == 0u) ? row_bytes : stride_bytes;
        if (eff_stride < row_bytes) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto packed = std::make_shared<std::vector<uint8_t>>(size_t{row_bytes} * height);
        for (uint32_t y = 0; y < height; ++y) {
            std::memcpy(
                packed->data() + size_t{y} * row_bytes,
                rgba + size_t{y} * eff_stride,
                row_bytes);
        }
        std::vector<std::shared_ptr<VideoEffectPipeline>> pipelines;
        {
            std::lock_guard<std::mutex> lock(state->attach_mutex);
            state->cached_lut_rgba.rgba = packed;
            state->cached_lut_rgba.width = width;
            state->cached_lut_rgba.height = height;
            state->cached_lut_rgba.stride_bytes = row_bytes;
            state->cached_lut_rgba.source_key.clear();
            pipelines = CollectLivePipelinesLocked(*state);
        }
        for (const auto& pipe : pipelines) {
            pipe->SetLutImageRgba(packed->data(), width, height, row_bytes);
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_video_effect_get_diagnostics_json(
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
        std::shared_ptr<VideoEffectPipeline> active_pipeline;
        {
            std::lock_guard<std::mutex> lock(state->attach_mutex);
            auto pipelines = CollectLivePipelinesLocked(*state);
            if (!pipelines.empty()) {
                active_pipeline = std::move(pipelines.front());
            }
        }
        cohavora::plugin::VideoEffectPipelineDiagnostics diag{};
        if (active_pipeline) {
            diag = active_pipeline->GetDiagnostics();
        }
        const char* seg_model_variant = "none";
        if (diag.seg_model_v2_pphumanseg) {
            seg_model_variant = "pphumanseg_192";
        } else if (diag.segmentation_model_ready) {
            seg_model_variant = "selfie_segmenter_256x144";
        }
        const nlohmann::json j = {
            {"activation_mode", cohavora::plugin::InferenceActivationModeToString(diag.activation_mode)},
            {"backend_kind", InferenceBackendKindToString(diag.backend_kind)},
            {"hardware_accelerated", diag.hardware_accelerated},
            {"pack_downloading", diag.pack_downloading},
            {"real_model_active", diag.real_model_active},
            {"segmentation_model_ready", diag.segmentation_model_ready},
            {"face_detector_model_ready", diag.face_detector_model_ready},
            {"face_landmark_model_ready", diag.face_landmark_model_ready},
            {"seg_model_variant", seg_model_variant},
            {"seg_mask_width", diag.seg_mask_width},
            {"seg_mask_height", diag.seg_mask_height},
            {"seg_fallback_heuristic", diag.seg_fallback_heuristic},
            {"frames_processed", diag.frames_processed},
            {"frames_effect_rendered", diag.frames_effect_rendered},
            {"inference_completed", diag.inference_completed},
            {"inference_failures", diag.inference_failures},
            {"privacy_shield_frames", diag.privacy_shield_frames},
            {"last_inference_us", diag.last_inference_us},
            {"last_render_us", diag.last_render_us},
            {"throttled_to_15fps", diag.throttled_to_15fps},
            {"circuit_broken", diag.circuit_broken},
            {"backlight_lift", diag.backlight_lift},
            {"estimated_noise", diag.estimated_noise},
        };
        return WriteStringBuffer(j.dump(), out_buf, out_cap, out_len);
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
