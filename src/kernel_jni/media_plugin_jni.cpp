// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "cohavora_media_effect_c.h"
#include "cohavora_kernel_c.h"
#include "jni_room.h"

#include <cstdint>
#include <string>

namespace {

using cohavora::jni::ClearPendingJavaException;
using cohavora::jni::JniBoundary;
using cohavora::jni::JniRuntimeWrapper;
using cohavora::jni::JStringToUtf8;
using cohavora::jni::SafeNewStringUtf;

cohavora_kernel_runtime* UnwrapRuntime(jlong handle) noexcept {
    auto* wrapper = cohavora::jni::UnwrapCheckedRuntime(handle);
    return wrapper ? wrapper->runtime : nullptr;
}

cohavora_video_source* UnwrapVideoSource(jlong handle) noexcept {
    return reinterpret_cast<cohavora_video_source*>(static_cast<uintptr_t>(handle));
}

cohavora_audio_source* UnwrapAudioSource(jlong handle) noexcept {
    return reinterpret_cast<cohavora_audio_source*>(static_cast<uintptr_t>(handle));
}

template <typename Fn>
bool FetchKernelString(Fn&& fn, std::string& out) {
    out.clear();
    char stack_buf[1024];
    size_t len = 0;
    const cohavora_status st = fn(stack_buf, sizeof(stack_buf), &len);
    if (st == COHAVORA_STATUS_OK) {
        out.assign(stack_buf, len);
        return true;
    }
    if (st == COHAVORA_STATUS_BUFFER_TOO_SMALL && len > 0) {
        std::string buf(len + 1u, '\0');
        size_t len2 = 0;
        if (fn(buf.data(), buf.size(), &len2) == COHAVORA_STATUS_OK) {
            buf.resize(len2);
            out = std::move(buf);
            return true;
        }
    }
    return false;
}

jintArray MakeIntArray(JNIEnv* env, const jint* values, jsize count) {
    if (!env || !values || count <= 0) return nullptr;
    jintArray arr = env->NewIntArray(count);
    if (!arr || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        if (arr) env->DeleteLocalRef(arr);
        return nullptr;
    }
    env->SetIntArrayRegion(arr, 0, count, values);
    if (env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        env->DeleteLocalRef(arr);
        return nullptr;
    }
    return arr;
}

jlongArray MakeLongArray(JNIEnv* env, const jlong* values, jsize count) {
    if (!env || !values || count <= 0) return nullptr;
    jlongArray arr = env->NewLongArray(count);
    if (!arr || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        if (arr) env->DeleteLocalRef(arr);
        return nullptr;
    }
    env->SetLongArrayRegion(arr, 0, count, values);
    if (env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        env->DeleteLocalRef(arr);
        return nullptr;
    }
    return arr;
}

} // namespace

extern "C" {

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_MediaEffectPluginNative_registerPackDir(
        JNIEnv* env, jclass, jlong runtime_handle, jstring dir_path) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto* rt = UnwrapRuntime(runtime_handle);
        if (!rt || !dir_path) return COHAVORA_STATUS_INVALID_ARGUMENT;
        const std::string path = JStringToUtf8(env, dir_path);
        return static_cast<jint>(cohavora_media_plugin_register_pack_dir(rt, path.c_str()));
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_MediaEffectPluginNative_importChvpack(
        JNIEnv* env, jclass, jlong runtime_handle, jstring chvpack_path,
        jboolean require_e2ee_signature) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        auto* rt = UnwrapRuntime(runtime_handle);
        if (!rt || !chvpack_path) return nullptr;
        const std::string path = JStringToUtf8(env, chvpack_path);
        char pack_id[256] = {};
        const cohavora_status st = cohavora_media_plugin_import_chvpack(
            rt,
            path.c_str(),
            require_e2ee_signature == JNI_TRUE ? 1u : 0u,
            pack_id,
            sizeof(pack_id));
        if (st != COHAVORA_STATUS_OK) {
            return nullptr;
        }
        return SafeNewStringUtf(env, pack_id);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_MediaEffectPluginNative_listCatalogJson(
        JNIEnv* env, jclass, jlong runtime_handle) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        auto* rt = UnwrapRuntime(runtime_handle);
        if (!rt) return nullptr;
        std::string out;
        if (!FetchKernelString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_media_plugin_list_catalog_json(rt, buf, cap, out_len);
            }, out)) {
            return nullptr;
        }
        return SafeNewStringUtf(env, out);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_MediaEffectPluginNative_getSchemaJson(
        JNIEnv* env, jclass, jlong runtime_handle, jstring plugin_id) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        auto* rt = UnwrapRuntime(runtime_handle);
        if (!rt || !plugin_id) return nullptr;
        const std::string pid = JStringToUtf8(env, plugin_id);
        std::string out;
        if (!FetchKernelString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_media_plugin_get_schema_json(rt, pid.c_str(), buf, cap, out_len);
            }, out)) {
            return nullptr;
        }
        return SafeNewStringUtf(env, out);
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_MediaEffectPluginNative_setPluginActive(
        JNIEnv* env, jclass, jlong runtime_handle, jstring plugin_id,
        jboolean active, jboolean e2ee_required) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto* rt = UnwrapRuntime(runtime_handle);
        if (!rt || !plugin_id) return COHAVORA_STATUS_INVALID_ARGUMENT;
        const std::string pid = JStringToUtf8(env, plugin_id);
        return static_cast<jint>(cohavora_media_plugin_set_active(
            rt,
            pid.c_str(),
            active == JNI_TRUE ? 1u : 0u,
            e2ee_required == JNI_TRUE ? 1u : 0u));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_MediaEffectPluginNative_setE2eeRequired(
        JNIEnv* env, jclass, jlong runtime_handle, jboolean e2ee_required) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto* rt = UnwrapRuntime(runtime_handle);
        if (!rt) return COHAVORA_STATUS_INVALID_ARGUMENT;
        return static_cast<jint>(cohavora_media_plugin_set_e2ee_required(
            rt, e2ee_required == JNI_TRUE ? 1u : 0u));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_MediaEffectPluginNative_setVideoEffectConfigJson(
        JNIEnv* env, jclass, jlong runtime_handle, jstring config_json) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto* rt = UnwrapRuntime(runtime_handle);
        if (!rt || !config_json) return COHAVORA_STATUS_INVALID_ARGUMENT;
        const std::string json = JStringToUtf8(env, config_json);
        return static_cast<jint>(cohavora_video_effect_set_config_json(rt, json.c_str()));
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_MediaEffectPluginNative_getVideoEffectConfigJson(
        JNIEnv* env, jclass, jlong runtime_handle) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        auto* rt = UnwrapRuntime(runtime_handle);
        if (!rt) return nullptr;
        std::string out;
        if (!FetchKernelString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_video_effect_get_config_json(rt, buf, cap, out_len);
            }, out)) {
            return nullptr;
        }
        return SafeNewStringUtf(env, out);
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_MediaEffectPluginNative_attachVideoEffectSource(
        JNIEnv* env, jclass, jlong runtime_handle, jlong video_source_handle) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto* rt = UnwrapRuntime(runtime_handle);
        auto* src = UnwrapVideoSource(video_source_handle);
        if (!rt || !src) return COHAVORA_STATUS_INVALID_ARGUMENT;
        return static_cast<jint>(cohavora_video_effect_attach_source(rt, src));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_MediaEffectPluginNative_detachVideoEffectSource(
        JNIEnv* env, jclass, jlong runtime_handle, jlong video_source_handle) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto* rt = UnwrapRuntime(runtime_handle);
        auto* src = UnwrapVideoSource(video_source_handle);
        if (!rt || !src) return COHAVORA_STATUS_INVALID_ARGUMENT;
        return static_cast<jint>(cohavora_video_effect_detach_source(rt, src));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_MediaEffectPluginNative_configurePackDownload(
        JNIEnv* env, jclass, jlong runtime_handle, jstring pack_id,
        jstring download_url, jstring dest_chvpack_path) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto* rt = UnwrapRuntime(runtime_handle);
        if (!rt || !dest_chvpack_path) return COHAVORA_STATUS_INVALID_ARGUMENT;
        const std::string pid = pack_id ? JStringToUtf8(env, pack_id) : std::string{};
        const std::string url = download_url ? JStringToUtf8(env, download_url) : std::string{};
        const std::string dest = JStringToUtf8(env, dest_chvpack_path);
        return static_cast<jint>(cohavora_media_plugin_configure_pack_download(
            rt,
            pid.empty() ? nullptr : pid.c_str(),
            url.empty() ? nullptr : url.c_str(),
            dest.c_str()));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_MediaEffectPluginNative_triggerPackDownload(
        JNIEnv* env, jclass, jlong runtime_handle, jstring pack_id) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto* rt = UnwrapRuntime(runtime_handle);
        if (!rt) return COHAVORA_STATUS_INVALID_ARGUMENT;
        const std::string pid = pack_id ? JStringToUtf8(env, pack_id) : std::string{};
        return static_cast<jint>(cohavora_media_plugin_trigger_pack_download(
            rt, pid.empty() ? nullptr : pid.c_str()));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_MediaEffectPluginNative_setVideoEffectBackgroundRgba(
        JNIEnv* env, jclass, jlong runtime_handle, jbyteArray rgba,
        jint width, jint height, jint stride_bytes, jstring source_key) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto* rt = UnwrapRuntime(runtime_handle);
        if (!rt) return COHAVORA_STATUS_INVALID_ARGUMENT;
        if (!rgba || width == 0 || height == 0) {
            return static_cast<jint>(cohavora_video_effect_set_background_rgba(
                rt, nullptr, 0, 0, 0, nullptr));
        }
        if (width < 0 || height < 0 || stride_bytes < 0 || width > 8192 || height > 8192) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const uint32_t w = static_cast<uint32_t>(width);
        const uint32_t h = static_cast<uint32_t>(height);
        const uint32_t row_bytes = w * 4u;
        const uint32_t eff_stride = stride_bytes == 0 ? row_bytes : static_cast<uint32_t>(stride_bytes);
        if (eff_stride < row_bytes || eff_stride > 8192u * 16u) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const jsize arr_len = env->GetArrayLength(rgba);
        const size_t required_bytes =
            static_cast<size_t>(eff_stride) * static_cast<size_t>(h - 1u) + static_cast<size_t>(row_bytes);
        if (arr_len < 0 || static_cast<size_t>(arr_len) < required_bytes) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const std::string key = source_key ? JStringToUtf8(env, source_key) : std::string{};
        jbyte* raw = env->GetByteArrayElements(rgba, nullptr);
        if (!raw) {
            ClearPendingJavaException(env);
            return COHAVORA_STATUS_INTERNAL_ERROR;
        }
        const cohavora_status st = cohavora_video_effect_set_background_rgba(
            rt,
            reinterpret_cast<const uint8_t*>(raw),
            w,
            h,
            eff_stride,
            key.empty() ? nullptr : key.c_str());
        env->ReleaseByteArrayElements(rgba, raw, JNI_ABORT);
        return static_cast<jint>(st);
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_MediaEffectPluginNative_setVideoEffectLutRgba(
        JNIEnv* env, jclass, jlong runtime_handle, jbyteArray rgba,
        jint width, jint height, jint stride_bytes) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto* rt = UnwrapRuntime(runtime_handle);
        if (!rt) return COHAVORA_STATUS_INVALID_ARGUMENT;
        if (!rgba || width == 0 || height == 0) {
            return static_cast<jint>(cohavora_video_effect_set_lut_rgba(
                rt, nullptr, 0, 0, 0));
        }
        if (width < 0 || height < 0 || stride_bytes < 0 || width > 4096 || height > 4096) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const uint32_t w = static_cast<uint32_t>(width);
        const uint32_t h = static_cast<uint32_t>(height);
        const uint32_t row_bytes = w * 4u;
        const uint32_t eff_stride = stride_bytes == 0 ? row_bytes : static_cast<uint32_t>(stride_bytes);
        if (eff_stride < row_bytes || eff_stride > 4096u * 16u) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const jsize arr_len = env->GetArrayLength(rgba);
        const size_t required_bytes =
            static_cast<size_t>(eff_stride) * static_cast<size_t>(h - 1u) + static_cast<size_t>(row_bytes);
        if (arr_len < 0 || static_cast<size_t>(arr_len) < required_bytes) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        jbyte* raw = env->GetByteArrayElements(rgba, nullptr);
        if (!raw) {
            ClearPendingJavaException(env);
            return COHAVORA_STATUS_INTERNAL_ERROR;
        }
        const cohavora_status st = cohavora_video_effect_set_lut_rgba(
            rt,
            reinterpret_cast<const uint8_t*>(raw),
            w,
            h,
            eff_stride);
        env->ReleaseByteArrayElements(rgba, raw, JNI_ABORT);
        return static_cast<jint>(st);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_MediaEffectPluginNative_getVideoEffectDiagnosticsJson(
        JNIEnv* env, jclass, jlong runtime_handle) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        auto* rt = UnwrapRuntime(runtime_handle);
        if (!rt) return nullptr;
        std::string out;
        if (!FetchKernelString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_video_effect_get_diagnostics_json(rt, buf, cap, out_len);
            }, out)) {
            return nullptr;
        }
        return SafeNewStringUtf(env, out);
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_MediaEffectPluginNative_setAudioDenoiseMode(
        JNIEnv* env, jclass, jlong audio_source_handle, jint mode,
        jstring plugin_id, jstring options_json) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto* src = UnwrapAudioSource(audio_source_handle);
        if (!src) return COHAVORA_STATUS_INVALID_ARGUMENT;
        const std::string pid = plugin_id ? JStringToUtf8(env, plugin_id) : std::string{};
        const std::string opts = options_json ? JStringToUtf8(env, options_json) : std::string{};
        return static_cast<jint>(cohavora_audio_denoise_set_mode(
            src,
            static_cast<int32_t>(mode),
            pid.empty() ? nullptr : pid.c_str(),
            opts.empty() ? nullptr : opts.c_str()));
    });
}

JNIEXPORT jintArray JNICALL
Java_com_cohavora_kernel_MediaEffectPluginNative_getAudio3aDirectiveRaw(
        JNIEnv* env, jclass, jlong audio_source_handle) {
    return JniBoundary<jintArray>(env, nullptr, [&]() -> jintArray {
        auto* src = UnwrapAudioSource(audio_source_handle);
        if (!src) return nullptr;
        cohavora_platform_3a_directive dir{};
        dir.struct_size = sizeof(dir);
        if (cohavora_audio_denoise_get_3a_directive(src, &dir) != COHAVORA_STATUS_OK) {
            return nullptr;
        }
        const jint out[3] = {
            static_cast<jint>(dir.keep_platform_aec != 0 ? 1 : 0),
            static_cast<jint>(dir.disable_platform_ns != 0 ? 1 : 0),
            static_cast<jint>(dir.keep_platform_agc != 0 ? 1 : 0),
        };
        return MakeIntArray(env, out, 3);
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MediaEffectPluginNative_getAudioDiagnosticsRaw(
        JNIEnv* env, jclass, jlong audio_source_handle) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* src = UnwrapAudioSource(audio_source_handle);
        if (!src) return nullptr;
        cohavora_audio_uplink_diagnostics diag{};
        diag.struct_size = sizeof(diag);
        if (cohavora_audio_source_get_diagnostics(src, &diag) != COHAVORA_STATUS_OK) {
            return nullptr;
        }
        const jlong out[15] = {
            static_cast<jlong>(diag.active_ns_backend),
            static_cast<jlong>(diag.frames_processed),
            static_cast<jlong>(diag.frames_failed),
            static_cast<jlong>(diag.frames_bypassed),
            static_cast<jlong>(diag.lock_wait_p50_us),
            static_cast<jlong>(diag.lock_wait_p99_us),
            static_cast<jlong>(diag.lock_wait_max_us),
            static_cast<jlong>(diag.frame_time_p50_us),
            static_cast<jlong>(diag.frame_time_p99_us),
            static_cast<jlong>(diag.frame_time_max_us),
            static_cast<jlong>(diag.aux_sink_p50_us),
            static_cast<jlong>(diag.aux_sink_p99_us),
            static_cast<jlong>(diag.aux_sink_max_us),
            static_cast<jlong>(diag.plugin_errors),
            static_cast<jlong>(diag.plugin_faulted != 0 ? 1 : 0),
        };
        return MakeLongArray(env, out, 15);
    });
}

} // extern "C"
