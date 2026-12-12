// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "rtc/android/android_decoder_catalog.h"

#include <android/log.h>
#include <media/NdkMediaCodec.h>
#include <strings.h>

#include <atomic>
#include <mutex>
#include <vector>

#include "media_resource_probe.h"

namespace livekit::android {
namespace {

constexpr const char* kTag = "AndroidDecoderCatalog";

std::atomic<JavaVM*> g_jvm{nullptr};

struct CachedCodecEntry {
    std::vector<std::string> mime_types;
    AndroidCodecCandidate candidate;
};

std::mutex g_catalog_mutex;
bool g_catalog_loaded = false;
std::vector<CachedCodecEntry> g_catalog_entries;

class JniEnvScope {
public:
    explicit JniEnvScope(JavaVM* jvm) : jvm_(jvm) {
        if (!jvm_) return;
        const jint status = jvm_->GetEnv(reinterpret_cast<void**>(&env_), JNI_VERSION_1_6);
        if (status == JNI_OK) {
            return;
        }
        if (status == JNI_EDETACHED) {
            if (jvm_->AttachCurrentThread(&env_, nullptr) == JNI_OK && env_) {
                attached_ = true;
            } else {
                env_ = nullptr;
            }
        } else {
            env_ = nullptr;
        }
    }

    ~JniEnvScope() {
        if (attached_ && jvm_) {
            jvm_->DetachCurrentThread();
        }
    }

    JniEnvScope(const JniEnvScope&) = delete;
    JniEnvScope& operator=(const JniEnvScope&) = delete;

    JNIEnv* env() const { return env_; }

private:
    JavaVM* jvm_ = nullptr;
    JNIEnv* env_ = nullptr;
    bool attached_ = false;
};

bool ClearException(JNIEnv* env) {
    if (!env || !env->ExceptionCheck()) return false;
    env->ExceptionClear();
    return true;
}

std::string JStringToStdString(JNIEnv* env, jstring value) {
    if (!env || !value) return {};
    const char* chars = env->GetStringUTFChars(value, nullptr);
    if (!chars) {
        ClearException(env);
        return {};
    }
    std::string result(chars);
    env->ReleaseStringUTFChars(value, chars);
    return result;
}

int QuerySdkInt(JNIEnv* env) {
    jclass version_cls = env->FindClass("android/os/Build$VERSION");
    if (ClearException(env) || !version_cls) {
        if (version_cls) env->DeleteLocalRef(version_cls);
        return 0;
    }
    jfieldID sdk_int_field = env->GetStaticFieldID(version_cls, "SDK_INT", "I");
    int sdk_int = 0;
    if (!ClearException(env) && sdk_int_field) {
        sdk_int = env->GetStaticIntField(version_cls, sdk_int_field);
        ClearException(env);
    }
    env->DeleteLocalRef(version_cls);
    return sdk_int;
}

std::vector<CachedCodecEntry> QueryCatalogViaJni(JavaVM* jvm) {
    std::vector<CachedCodecEntry> entries;
    JniEnvScope scope(jvm);
    JNIEnv* env = scope.env();
    if (!env) return entries;

    if (env->PushLocalFrame(64) < 0) {
        ClearException(env);
        return entries;
    }

    const int sdk_int = QuerySdkInt(env);
    jclass codec_list_cls = env->FindClass("android/media/MediaCodecList");
    jclass codec_info_cls = env->FindClass("android/media/MediaCodecInfo");
    if (ClearException(env) || !codec_list_cls || !codec_info_cls) {
        env->PopLocalFrame(nullptr);
        return entries;
    }

    jmethodID list_ctor = env->GetMethodID(codec_list_cls, "<init>", "(I)V");
    jmethodID get_infos = env->GetMethodID(
        codec_list_cls, "getCodecInfos", "()[Landroid/media/MediaCodecInfo;");
    jmethodID get_name = env->GetMethodID(codec_info_cls, "getName", "()Ljava/lang/String;");
    jmethodID is_encoder = env->GetMethodID(codec_info_cls, "isEncoder", "()Z");
    jmethodID get_types = env->GetMethodID(
        codec_info_cls, "getSupportedTypes", "()[Ljava/lang/String;");
    if (ClearException(env) || !list_ctor || !get_infos || !get_name || !is_encoder || !get_types) {
        env->PopLocalFrame(nullptr);
        return entries;
    }

    jmethodID is_hw_accel = nullptr;
    jmethodID is_sw_only = nullptr;
    jmethodID is_alias = nullptr;
    const bool has_api29_methods = (sdk_int >= 29);
    if (has_api29_methods) {
        is_hw_accel = env->GetMethodID(codec_info_cls, "isHardwareAccelerated", "()Z");
        is_sw_only = env->GetMethodID(codec_info_cls, "isSoftwareOnly", "()Z");
        is_alias = env->GetMethodID(codec_info_cls, "isAlias", "()Z");
        if (ClearException(env)) {
            is_hw_accel = nullptr;
            is_sw_only = nullptr;
            is_alias = nullptr;
        }
    }

    jobject codec_list = env->NewObject(codec_list_cls, list_ctor, 0 /* REGULAR_CODECS */);
    if (ClearException(env) || !codec_list) {
        env->PopLocalFrame(nullptr);
        return entries;
    }

    auto infos = static_cast<jobjectArray>(env->CallObjectMethod(codec_list, get_infos));
    if (ClearException(env) || !infos) {
        env->PopLocalFrame(nullptr);
        return entries;
    }

    const jsize count = env->GetArrayLength(infos);
    entries.reserve(static_cast<size_t>(count));
    for (jsize i = 0; i < count; ++i) {
        jobject info = env->GetObjectArrayElement(infos, i);
        if (ClearException(env) || !info) {
            if (info) env->DeleteLocalRef(info);
            continue;
        }

        const jboolean encoder = env->CallBooleanMethod(info, is_encoder);
        if (ClearException(env) || encoder == JNI_TRUE) {
            env->DeleteLocalRef(info);
            continue;
        }

        auto jname = static_cast<jstring>(env->CallObjectMethod(info, get_name));
        if (ClearException(env) || !jname) {
            if (jname) env->DeleteLocalRef(jname);
            env->DeleteLocalRef(info);
            continue;
        }
        std::string name = JStringToStdString(env, jname);
        env->DeleteLocalRef(jname);

        auto jtypes = static_cast<jobjectArray>(env->CallObjectMethod(info, get_types));
        if (ClearException(env) || !jtypes) {
            if (jtypes) env->DeleteLocalRef(jtypes);
            env->DeleteLocalRef(info);
            continue;
        }

        CachedCodecEntry entry;
        entry.candidate.name = std::move(name);
        if (has_api29_methods && is_hw_accel && is_sw_only && is_alias) {
            entry.candidate.has_codec_flags = true;
            entry.candidate.hardware_accelerated =
                (env->CallBooleanMethod(info, is_hw_accel) == JNI_TRUE);
            entry.candidate.software_only =
                (env->CallBooleanMethod(info, is_sw_only) == JNI_TRUE);
            entry.candidate.is_alias =
                (env->CallBooleanMethod(info, is_alias) == JNI_TRUE);
            if (ClearException(env)) {
                entry.candidate.has_codec_flags = false;
                entry.candidate.hardware_accelerated = false;
                entry.candidate.software_only = false;
                entry.candidate.is_alias = false;
            }
        }

        const jsize type_count = env->GetArrayLength(jtypes);
        for (jsize t = 0; t < type_count; ++t) {
            auto jtype = static_cast<jstring>(env->GetObjectArrayElement(jtypes, t));
            if (!ClearException(env) && jtype) {
                std::string mime = JStringToStdString(env, jtype);
                if (!mime.empty()) {
                    entry.mime_types.push_back(std::move(mime));
                }
            }
            if (jtype) env->DeleteLocalRef(jtype);
        }
        env->DeleteLocalRef(jtypes);
        env->DeleteLocalRef(info);

        if (!entry.candidate.name.empty() && !entry.mime_types.empty()) {
            entries.push_back(std::move(entry));
        }
    }

    env->PopLocalFrame(nullptr);
    return entries;
}

std::vector<AndroidCodecCandidate> FallbackProbeByMime(const char* mime_type) {
    std::vector<AndroidCodecCandidate> out;
    if (!mime_type || !*mime_type) return out;
    AMediaCodec* codec = AMediaCodec_createDecoderByType(mime_type);
    if (!codec) return out;
    media_codecs.acquire();

    AndroidCodecCandidate candidate;
    if (__builtin_available(android 28, *)) {
        char* name = nullptr;
        if (AMediaCodec_getName(codec, &name) == AMEDIA_OK && name) {
            candidate.name = name;
            AMediaCodec_releaseName(codec, name);
        }
    }
    AMediaCodec_delete(codec);
    media_codecs.release();

    if (!candidate.name.empty()) {
        out.push_back(std::move(candidate));
    }
    return out;
}

}  // namespace

void SetAndroidJavaVm(JavaVM* jvm) {
    g_jvm.store(jvm, std::memory_order_release);
}

std::vector<AndroidCodecCandidate> EnumerateAndroidDecoders(const char* mime_type) {
    std::vector<AndroidCodecCandidate> matches;
    if (!mime_type || !*mime_type) return matches;

    std::vector<CachedCodecEntry> snapshot;
    {
        std::lock_guard<std::mutex> lock(g_catalog_mutex);
        if (!g_catalog_loaded) {
            if (JavaVM* jvm = g_jvm.load(std::memory_order_acquire)) {
                auto queried = QueryCatalogViaJni(jvm);
                if (!queried.empty()) {
                    g_catalog_entries = std::move(queried);
                    g_catalog_loaded = true;
                    __android_log_print(
                        ANDROID_LOG_INFO,
                        kTag,
                        "Loaded %zu MediaCodec decoder entries via JNI",
                        g_catalog_entries.size());
                }
            }
        }
        if (g_catalog_loaded) {
            snapshot = g_catalog_entries;
        }
    }

    if (snapshot.empty()) {
        return FallbackProbeByMime(mime_type);
    }

    for (const auto& entry : snapshot) {
        for (const auto& entry_mime : entry.mime_types) {
            if (strcasecmp(entry_mime.c_str(), mime_type) == 0) {
                matches.push_back(entry.candidate);
                break;
            }
        }
    }
    return matches;
}

std::optional<std::string> FindPreferredHardwareDecoder(const char* mime_type) {
    return SelectPreferredHardwareDecoder(EnumerateAndroidDecoders(mime_type));
}

std::optional<std::string> FindPreferredSystemSoftwareDecoder(const char* mime_type) {
    return SelectPreferredSoftwareDecoder(EnumerateAndroidDecoders(mime_type));
}

bool HasHardwareDecoderForMime(const char* mime_type) {
    return FindPreferredHardwareDecoder(mime_type).has_value();
}

bool HasSystemSoftwareDecoderForMime(const char* mime_type) {
    return FindPreferredSystemSoftwareDecoder(mime_type).has_value();
}

}  // namespace livekit::android
