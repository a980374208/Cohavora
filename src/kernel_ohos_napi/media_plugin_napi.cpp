// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "napi_common.h"
#include "kernel_c/cohavora_media_effect_c.h"
#include "kernel_c/cohavora_kernel_c.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace cohavora::ohos_napi {
namespace {

struct KernelRuntimeBoxPrefix {
    cohavora_kernel_runtime* runtime = nullptr;
};

cohavora_kernel_runtime* ExtractKernelRuntime(napi_env env, napi_value val) {
    auto* box = UnwrapHandle<KernelRuntimeBoxPrefix>(env, val, HandleMagic::kKernelRuntime);
    return box ? box->runtime : nullptr;
}

template <typename Fn>
cohavora_status FetchKernelString(Fn&& fn, std::string& out) {
    out.clear();
    char stack_buf[1024];
    size_t len = 0;
    const cohavora_status st = fn(stack_buf, sizeof(stack_buf), &len);
    if (st == COHAVORA_STATUS_OK) {
        out.assign(stack_buf, len);
        return COHAVORA_STATUS_OK;
    }
    if (st == COHAVORA_STATUS_BUFFER_TOO_SMALL && len > 0) {
        std::string heap(len + 1u, '\0');
        size_t len2 = 0;
        const cohavora_status st2 = fn(heap.data(), heap.size(), &len2);
        if (st2 == COHAVORA_STATUS_OK) {
            heap.resize(len2);
            out = std::move(heap);
        }
        return st2;
    }
    return st;
}

napi_value MakeStringResult(napi_env env, cohavora_status status, const std::string& value) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, static_cast<int32_t>(status)));
    SetProp(env, obj, "value",
            status == COHAVORA_STATUS_OK ? MakeStringView(env, value) : MakeString(env, ""));
    return obj;
}

napi_value NapiMediaPluginRegisterPackDir(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    std::string dir_path;
    if (!rt || !GetUtf8(env, argv[1], &dir_path)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_media_plugin_register_pack_dir(rt, dir_path.c_str()));
}

napi_value NapiMediaPluginImportChvpack(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);

    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    if (argc < 3) {
        SetProp(env, obj, "status", MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT));
        SetProp(env, obj, "packId", MakeString(env, ""));
        return obj;
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    std::string pack_path;
    bool require_sig = false;
    if (!rt || !GetUtf8(env, argv[1], &pack_path) || !GetBool(env, argv[2], &require_sig)) {
        SetProp(env, obj, "status", MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT));
        SetProp(env, obj, "packId", MakeString(env, ""));
        return obj;
    }
    char pack_id[256] = {};
    const cohavora_status st = cohavora_media_plugin_import_chvpack(
        rt, pack_path.c_str(), require_sig ? 1u : 0u, pack_id, sizeof(pack_id));
    SetProp(env, obj, "status", MakeInt32(env, static_cast<int32_t>(st)));
    SetProp(env, obj, "packId", st == COHAVORA_STATUS_OK ? MakeString(env, pack_id) : MakeString(env, ""));
    return obj;
}

napi_value NapiMediaPluginListCatalogJson(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) {
        return MakeStringResult(env, COHAVORA_STATUS_INVALID_ARGUMENT, {});
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    if (!rt) {
        return MakeStringResult(env, COHAVORA_STATUS_INVALID_ARGUMENT, {});
    }
    std::string out;
    const cohavora_status st = FetchKernelString([&](char* buf, size_t cap, size_t* out_len) {
        return cohavora_media_plugin_list_catalog_json(rt, buf, cap, out_len);
    }, out);
    return MakeStringResult(env, st, out);
}

napi_value NapiMediaPluginGetSchemaJson(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) {
        return MakeStringResult(env, COHAVORA_STATUS_INVALID_ARGUMENT, {});
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    std::string plugin_id;
    if (!rt || !GetUtf8(env, argv[1], &plugin_id)) {
        return MakeStringResult(env, COHAVORA_STATUS_INVALID_ARGUMENT, {});
    }
    std::string out;
    const cohavora_status st = FetchKernelString([&](char* buf, size_t cap, size_t* out_len) {
        return cohavora_media_plugin_get_schema_json(rt, plugin_id.c_str(), buf, cap, out_len);
    }, out);
    return MakeStringResult(env, st, out);
}

napi_value NapiMediaPluginSetActive(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 4) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    std::string plugin_id;
    bool active = false;
    bool e2ee_required = false;
    if (!rt || !GetUtf8(env, argv[1], &plugin_id) ||
        !GetBool(env, argv[2], &active) || !GetBool(env, argv[3], &e2ee_required)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_media_plugin_set_active(
        rt, plugin_id.c_str(), active ? 1u : 0u, e2ee_required ? 1u : 0u));
}

napi_value NapiMediaPluginSetE2eeRequired(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    bool e2ee_required = false;
    if (!rt || !GetBool(env, argv[1], &e2ee_required)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_media_plugin_set_e2ee_required(rt, e2ee_required ? 1u : 0u));
}

napi_value NapiVideoEffectSetConfigJson(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    std::string config_json;
    if (!rt || !GetUtf8(env, argv[1], &config_json)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_video_effect_set_config_json(rt, config_json.c_str()));
}

napi_value NapiVideoEffectGetConfigJson(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) {
        return MakeStringResult(env, COHAVORA_STATUS_INVALID_ARGUMENT, {});
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    if (!rt) {
        return MakeStringResult(env, COHAVORA_STATUS_INVALID_ARGUMENT, {});
    }
    std::string out;
    const cohavora_status st = FetchKernelString([&](char* buf, size_t cap, size_t* out_len) {
        return cohavora_video_effect_get_config_json(rt, buf, cap, out_len);
    }, out);
    return MakeStringResult(env, st, out);
}

napi_value NapiVideoEffectAttachSource(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    auto v_box = ExtractVideoSourceBox(env, argv[1]);
    if (!rt || !v_box) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    std::lock_guard<std::mutex> lock(v_box->mutex);
    if (!v_box->source) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_video_effect_attach_source(rt, v_box->source));
}

napi_value NapiVideoEffectDetachSource(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    auto v_box = ExtractVideoSourceBox(env, argv[1]);
    if (!rt || !v_box) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    std::lock_guard<std::mutex> lock(v_box->mutex);
    if (!v_box->source) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_video_effect_detach_source(rt, v_box->source));
}

napi_value NapiMediaPluginConfigurePackDownload(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 4) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    std::string pack_id;
    std::string download_url;
    std::string dest_path;
    if (!rt || !GetOptionalUtf8(env, argv[1], &pack_id) ||
        !GetOptionalUtf8(env, argv[2], &download_url) ||
        !GetUtf8(env, argv[3], &dest_path)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_media_plugin_configure_pack_download(
        rt,
        pack_id.empty() ? nullptr : pack_id.c_str(),
        download_url.empty() ? nullptr : download_url.c_str(),
        dest_path.c_str()));
}

napi_value NapiMediaPluginTriggerPackDownload(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    if (!rt) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    std::string pack_id;
    if (argc >= 2 && !GetOptionalUtf8(env, argv[1], &pack_id)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_media_plugin_trigger_pack_download(
        rt, pack_id.empty() ? nullptr : pack_id.c_str()));
}

napi_value NapiVideoEffectSetBackgroundRgba(napi_env env, napi_callback_info info) {
    size_t argc = 6;
    napi_value argv[6]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 5) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    if (!rt) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t stride_bytes = 0;
    if (!GetUint32(env, argv[2], &width) ||
        !GetUint32(env, argv[3], &height) ||
        !GetUint32(env, argv[4], &stride_bytes)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    if (IsNullOrUndefined(env, argv[1]) || width == 0u || height == 0u) {
        return MakeInt32(env, cohavora_video_effect_set_background_rgba(
            rt, nullptr, 0, 0, 0, nullptr));
    }
    if (width > 8192u || height > 8192u) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    const uint8_t* ptr = nullptr;
    size_t byte_len = 0;
    if (!BorrowByteSpan(env, argv[1], &ptr, &byte_len) || !ptr) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    const uint32_t row_bytes = width * 4u;
    const uint32_t eff_stride = stride_bytes == 0u ? row_bytes : stride_bytes;
    if (eff_stride < row_bytes || eff_stride > 8192u * 16u) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    const size_t required_bytes =
        static_cast<size_t>(eff_stride) * static_cast<size_t>(height - 1u) + static_cast<size_t>(row_bytes);
    if (byte_len < required_bytes) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    std::string source_key;
    if (argc >= 6 && !GetOptionalUtf8(env, argv[5], &source_key)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_video_effect_set_background_rgba(
        rt,
        ptr,
        width,
        height,
        eff_stride,
        source_key.empty() ? nullptr : source_key.c_str()));
}

napi_value NapiVideoEffectSetLutRgba(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 5) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    if (!rt) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t stride_bytes = 0;
    if (!GetUint32(env, argv[2], &width) ||
        !GetUint32(env, argv[3], &height) ||
        !GetUint32(env, argv[4], &stride_bytes)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    if (IsNullOrUndefined(env, argv[1]) || width == 0u || height == 0u) {
        return MakeInt32(env, cohavora_video_effect_set_lut_rgba(
            rt, nullptr, 0, 0, 0));
    }
    if (width > 4096u || height > 4096u) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    const uint8_t* ptr = nullptr;
    size_t byte_len = 0;
    if (!BorrowByteSpan(env, argv[1], &ptr, &byte_len) || !ptr) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    const uint32_t row_bytes = width * 4u;
    const uint32_t eff_stride = stride_bytes == 0u ? row_bytes : stride_bytes;
    if (eff_stride < row_bytes || eff_stride > 4096u * 16u) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    const size_t required_bytes =
        static_cast<size_t>(eff_stride) * static_cast<size_t>(height - 1u) + static_cast<size_t>(row_bytes);
    if (byte_len < required_bytes) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_video_effect_set_lut_rgba(
        rt, ptr, width, height, eff_stride));
}

napi_value NapiVideoEffectGetDiagnosticsJson(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) {
        return MakeStringResult(env, COHAVORA_STATUS_INVALID_ARGUMENT, {});
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    if (!rt) {
        return MakeStringResult(env, COHAVORA_STATUS_INVALID_ARGUMENT, {});
    }
    std::string out;
    const cohavora_status st = FetchKernelString([&](char* buf, size_t cap, size_t* out_len) {
        return cohavora_video_effect_get_diagnostics_json(rt, buf, cap, out_len);
    }, out);
    return MakeStringResult(env, st, out);
}

napi_value NapiAudioDenoiseSetMode(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* src = ExtractAudioSourceFromNapiArg(env, argv[0]);
    int32_t mode = 0;
    if (!src || !GetInt32(env, argv[1], &mode)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    std::string plugin_id;
    std::string options_json;
    if (argc >= 3 && !GetOptionalUtf8(env, argv[2], &plugin_id)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    if (argc >= 4 && !GetOptionalUtf8(env, argv[3], &options_json)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_audio_denoise_set_mode(
        src,
        mode,
        plugin_id.empty() ? nullptr : plugin_id.c_str(),
        options_json.empty() ? nullptr : options_json.c_str()));
}

napi_value NapiAudioDenoiseGet3aDirective(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);

    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    auto* src = argc >= 1 ? ExtractAudioSourceFromNapiArg(env, argv[0]) : nullptr;
    if (!src) {
        SetProp(env, obj, "status", MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT));
        SetProp(env, obj, "keepPlatformAec", MakeBool(env, false));
        SetProp(env, obj, "disablePlatformNs", MakeBool(env, false));
        SetProp(env, obj, "keepPlatformAgc", MakeBool(env, false));
        return obj;
    }
    cohavora_platform_3a_directive dir{};
    dir.struct_size = sizeof(dir);
    const cohavora_status st = cohavora_audio_denoise_get_3a_directive(src, &dir);
    SetProp(env, obj, "status", MakeInt32(env, static_cast<int32_t>(st)));
    SetProp(env, obj, "keepPlatformAec", MakeBool(env, st == COHAVORA_STATUS_OK && dir.keep_platform_aec != 0));
    SetProp(env, obj, "disablePlatformNs", MakeBool(env, st == COHAVORA_STATUS_OK && dir.disable_platform_ns != 0));
    SetProp(env, obj, "keepPlatformAgc", MakeBool(env, st == COHAVORA_STATUS_OK && dir.keep_platform_agc != 0));
    return obj;
}

napi_value NapiAudioSourceGetDiagnostics(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);

    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    auto* src = argc >= 1 ? ExtractAudioSourceFromNapiArg(env, argv[0]) : nullptr;
    cohavora_audio_uplink_diagnostics diag{};
    diag.struct_size = sizeof(diag);
    const cohavora_status st = src
        ? cohavora_audio_source_get_diagnostics(src, &diag)
        : COHAVORA_STATUS_INVALID_ARGUMENT;
    SetProp(env, obj, "status", MakeInt32(env, static_cast<int32_t>(st)));
    SetProp(env, obj, "activeNsBackend", MakeInt32(env, st == COHAVORA_STATUS_OK ? diag.active_ns_backend : 0));
    SetProp(env, obj, "framesProcessed", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.frames_processed : 0));
    SetProp(env, obj, "framesFailed", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.frames_failed : 0));
    SetProp(env, obj, "framesBypassed", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.frames_bypassed : 0));
    SetProp(env, obj, "lockWaitP50Us", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.lock_wait_p50_us : 0));
    SetProp(env, obj, "lockWaitP99Us", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.lock_wait_p99_us : 0));
    SetProp(env, obj, "lockWaitMaxUs", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.lock_wait_max_us : 0));
    SetProp(env, obj, "frameTimeP50Us", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.frame_time_p50_us : 0));
    SetProp(env, obj, "frameTimeP99Us", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.frame_time_p99_us : 0));
    SetProp(env, obj, "frameTimeMaxUs", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.frame_time_max_us : 0));
    SetProp(env, obj, "auxSinkP50Us", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.aux_sink_p50_us : 0));
    SetProp(env, obj, "auxSinkP99Us", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.aux_sink_p99_us : 0));
    SetProp(env, obj, "auxSinkMaxUs", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.aux_sink_max_us : 0));
    SetProp(env, obj, "pluginErrors", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.plugin_errors : 0));
    SetProp(env, obj, "pluginFaulted", MakeBool(env, st == COHAVORA_STATUS_OK && diag.plugin_faulted != 0));
    return obj;
}

} // namespace

void RegisterMediaPluginNapiMethods(std::vector<napi_property_descriptor>& out) {
    out.push_back(MakeMethod("mediaPluginRegisterPackDir", &NapiMediaPluginRegisterPackDir));
    out.push_back(MakeMethod("mediaPluginImportChvpack", &NapiMediaPluginImportChvpack));
    out.push_back(MakeMethod("mediaPluginListCatalogJson", &NapiMediaPluginListCatalogJson));
    out.push_back(MakeMethod("mediaPluginGetSchemaJson", &NapiMediaPluginGetSchemaJson));
    out.push_back(MakeMethod("mediaPluginSetActive", &NapiMediaPluginSetActive));
    out.push_back(MakeMethod("mediaPluginSetE2eeRequired", &NapiMediaPluginSetE2eeRequired));
    out.push_back(MakeMethod("videoEffectSetConfigJson", &NapiVideoEffectSetConfigJson));
    out.push_back(MakeMethod("videoEffectGetConfigJson", &NapiVideoEffectGetConfigJson));
    out.push_back(MakeMethod("videoEffectAttachSource", &NapiVideoEffectAttachSource));
    out.push_back(MakeMethod("videoEffectDetachSource", &NapiVideoEffectDetachSource));
    out.push_back(MakeMethod("mediaPluginConfigurePackDownload", &NapiMediaPluginConfigurePackDownload));
    out.push_back(MakeMethod("mediaPluginTriggerPackDownload", &NapiMediaPluginTriggerPackDownload));
    out.push_back(MakeMethod("videoEffectSetBackgroundRgba", &NapiVideoEffectSetBackgroundRgba));
    out.push_back(MakeMethod("videoEffectSetLutRgba", &NapiVideoEffectSetLutRgba));
    out.push_back(MakeMethod("videoEffectGetDiagnosticsJson", &NapiVideoEffectGetDiagnosticsJson));
    out.push_back(MakeMethod("audioDenoiseSetMode", &NapiAudioDenoiseSetMode));
    out.push_back(MakeMethod("audioDenoiseGet3aDirective", &NapiAudioDenoiseGet3aDirective));
    out.push_back(MakeMethod("audioSourceGetDiagnostics", &NapiAudioSourceGetDiagnostics));
}

} // namespace cohavora::ohos_napi
