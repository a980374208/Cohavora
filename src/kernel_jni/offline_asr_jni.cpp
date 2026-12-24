// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "jni_room.h"
#include "src/business_c/offline_asr_internal.h"

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace {

using namespace cohavora::jni;

struct OfflineAsrJniSession {
    std::mutex mutex;
    std::condition_variable cv;
    int in_flight = 0;
    bool closing = false;
    cohavora_offline_asr* handle = nullptr;
    jobject callback_ref = nullptr;
    jmethodID on_caption_mid = nullptr;
};

OfflineAsrJniSession* FromAsrHandle(jlong handle) noexcept {
    return handle != 0 ? reinterpret_cast<OfflineAsrJniSession*>(static_cast<uintptr_t>(handle)) : nullptr;
}

void OnOfflineAsrCaption(const cohavora_offline_asr_caption* caption, void* user_data) {
    auto* sess = static_cast<OfflineAsrJniSession*>(user_data);
    if (!sess || !caption || !sess->callback_ref || !sess->on_caption_mid) {
        return;
    }
    ScopedJniEnv attached;
    JNIEnv* env = attached.get();
    if (!env) {
        return;
    }
    if (env->PushLocalFrame(8) != 0) {
        ClearPendingJavaException(env);
        return;
    }
    jstring jspeaker = SafeNewStringUtf(env, caption->speaker ? caption->speaker : "");
    jstring jtrack = SafeNewStringUtf(env, caption->track ? caption->track : "");
    jstring jseg = SafeNewStringUtf(env, caption->segment_id ? caption->segment_id : "");
    jstring jtext = SafeNewStringUtf(env, caption->text ? caption->text : "");
    jstring jlang = SafeNewStringUtf(env, caption->language ? caption->language : "");
    if (jspeaker && jtrack && jseg && jtext && jlang && !env->ExceptionCheck()) {
        env->CallVoidMethod(
            sess->callback_ref,
            sess->on_caption_mid,
            jspeaker,
            jtrack,
            jseg,
            jtext,
            jlang,
            caption->is_final != 0 ? JNI_TRUE : JNI_FALSE);
    }
    ClearPendingJavaException(env);
    env->PopLocalFrame(nullptr);
}

} // namespace

extern "C" {

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_OfflineAsrNative_nativeSetRuntimeSearchDir(
        JNIEnv* env, jclass, jstring dir) {
    JniBoundaryVoid(env, [&] {
        const std::string path = dir ? JStringToUtf8(env, dir) : std::string{};
        cohavora_offline_asr_set_runtime_search_dir(path.c_str());
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_OfflineAsrNative_nativeIsBackendAvailable(
        JNIEnv* env, jclass) {
    return JniBoundary<jboolean>(env, JNI_FALSE, []() -> jboolean {
        return cohavora_offline_asr_is_backend_available() != 0 ? JNI_TRUE : JNI_FALSE;
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_OfflineAsrNative_nativeIsSherpaAvailable(
        JNIEnv* env, jclass) {
    return JniBoundary<jboolean>(env, JNI_FALSE, []() -> jboolean {
        return cohavora_offline_asr_is_sherpa_available() != 0 ? JNI_TRUE : JNI_FALSE;
    });
}

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_OfflineAsrNative_nativeCreate(
        JNIEnv* env,
        jclass,
        jstring model_path,
        jstring language,
        jlong partial_throttle_ms,
        jobject callback) {
    return JniBoundary<jlong>(env, 0, [&]() -> jlong {
        if (!model_path || !callback) {
            return 0;
        }
        const std::string model = JStringToUtf8(env, model_path);
        const std::string lang = language ? JStringToUtf8(env, language) : std::string{};
        if (model.empty()) {
            return 0;
        }
        jclass cls = env->GetObjectClass(callback);
        if (!cls || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            if (cls) env->DeleteLocalRef(cls);
            return 0;
        }
        jmethodID mid = env->GetMethodID(
            cls,
            "onCaption",
            "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Z)V");
        env->DeleteLocalRef(cls);
        if (!mid || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return 0;
        }
        jobject global_ref = env->NewGlobalRef(callback);
        if (!global_ref || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            if (global_ref) env->DeleteGlobalRef(global_ref);
            return 0;
        }

        auto* sess = new OfflineAsrJniSession();
        sess->callback_ref = global_ref;
        sess->on_caption_mid = mid;

        cohavora_offline_asr_options opts{};
        opts.struct_size = sizeof(opts);
        opts.partial_throttle_ms = static_cast<int64_t>(partial_throttle_ms);
        opts.model_path = model.c_str();
        opts.language = lang.empty() ? nullptr : lang.c_str();
        sess->handle = cohavora_offline_asr_create(&opts, &OnOfflineAsrCaption, sess);
        if (!sess->handle) {
            env->DeleteGlobalRef(global_ref);
            delete sess;
            return 0;
        }
        // Return the handle immediately so incoming PCM enters the bounded native
        // queue while the model loads; OfflineMeetingSpeech calls nativeWaitUntilReady
        // before announcing onReady.
        return static_cast<jlong>(reinterpret_cast<uintptr_t>(sess));
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_OfflineAsrNative_nativeWaitUntilReady(
        JNIEnv* env, jclass, jlong handle) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        auto* sess = FromAsrHandle(handle);
        if (!sess) {
            return JNI_FALSE;
        }
        cohavora_offline_asr* raw = nullptr;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (sess->closing || !sess->handle) {
                return JNI_FALSE;
            }
            raw = sess->handle;
            ++sess->in_flight;
        }
        const bool ready = cohavora::business_c::WaitForOfflineAsrReady(raw);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (--sess->in_flight == 0) {
                sess->cv.notify_all();
            }
        }
        return ready ? JNI_TRUE : JNI_FALSE;
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_OfflineAsrNative_nativeOfferPcm(
        JNIEnv* env,
        jclass,
        jlong handle,
        jstring speaker,
        jstring track,
        jshortArray pcm,
        jint sample_rate,
        jint channels) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        auto* sess = FromAsrHandle(handle);
        if (!sess || !pcm) {
            return JNI_FALSE;
        }
        const jsize count = env->GetArrayLength(pcm);
        if (count <= 0 || count > 8192) {
            return JNI_FALSE;
        }
        std::vector<int16_t> samples(static_cast<size_t>(count));
        env->GetShortArrayRegion(pcm, 0, count, samples.data());
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return JNI_FALSE;
        }
        const std::string spk = speaker ? JStringToUtf8(env, speaker) : std::string{};
        const std::string trk = track ? JStringToUtf8(env, track) : std::string{};
        cohavora_offline_asr* raw = nullptr;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (sess->closing || !sess->handle) {
                return JNI_FALSE;
            }
            raw = sess->handle;
            ++sess->in_flight;
        }
        const uint8_t ok = cohavora_offline_asr_offer_pcm(
            raw,
            spk.c_str(),
            trk.c_str(),
            samples.data(),
            samples.size(),
            static_cast<int32_t>(sample_rate),
            static_cast<int32_t>(channels));
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (--sess->in_flight == 0) {
                sess->cv.notify_all();
            }
        }
        return ok != 0 ? JNI_TRUE : JNI_FALSE;
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_OfflineAsrNative_nativeStop(
        JNIEnv* env, jclass, jlong handle) {
    JniBoundaryVoid(env, [&] {
        if (auto* sess = FromAsrHandle(handle)) {
            cohavora_offline_asr* raw = nullptr;
            {
                std::lock_guard<std::mutex> lock(sess->mutex);
                sess->closing = true;
                raw = sess->handle;
                if (raw) {
                    ++sess->in_flight;
                }
            }
            if (raw) {
                cohavora_offline_asr_stop(raw);
                std::lock_guard<std::mutex> lock(sess->mutex);
                if (--sess->in_flight == 0) {
                    sess->cv.notify_all();
                }
            }
        }
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_OfflineAsrNative_nativeDestroy(
        JNIEnv* env, jclass, jlong handle) {
    JniBoundaryVoid(env, [&] {
        auto* sess = FromAsrHandle(handle);
        if (!sess) {
            return;
        }
        cohavora_offline_asr* raw = nullptr;
        {
            std::unique_lock<std::mutex> lock(sess->mutex);
            sess->closing = true;
            raw = sess->handle;
            if (raw) {
                // Wake any blocked nativeWaitUntilReady before waiting for in-flight calls.
                lock.unlock();
                cohavora_offline_asr_stop(raw);
                lock.lock();
            }
            sess->cv.wait(lock, [sess] { return sess->in_flight == 0; });
            raw = sess->handle;
            sess->handle = nullptr;
        }
        if (raw) {
            // Stops and joins the ASR worker thread before releasing callback_ref.
            cohavora_offline_asr_destroy(raw);
        }
        if (sess->callback_ref) {
            env->DeleteGlobalRef(sess->callback_ref);
            sess->callback_ref = nullptr;
        }
        delete sess;
    });
}

} // extern "C"
