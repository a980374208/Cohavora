// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <jni.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "jni_room.h"

namespace {

using namespace cohavora::jni;

static_assert(sizeof(jshort) == sizeof(std::int16_t), "jshort must match int16_t");

constexpr std::size_t kJniStackPcmSamples = 4096;

struct LocalMeetingRecorderJniSession {
    cohavora_recorder* handle = nullptr;

    LocalMeetingRecorderJniSession() : handle(cohavora_recorder_create()) {}
    ~LocalMeetingRecorderJniSession() {
        if (handle) {
            cohavora_recorder_destroy(handle);
        }
    }
};

LocalMeetingRecorderJniSession* SessionFromHandle(jlong handle) {
    return handle != 0 ? reinterpret_cast<LocalMeetingRecorderJniSession*>(handle) : nullptr;
}

jobjectArray PackSnapshot(JNIEnv* env, const cohavora_recorder_snapshot& snap, const char* lastError) {
    if (!env || env->ExceptionCheck()) return nullptr;
    jclass objCls = env->FindClass("java/lang/Object");
    if (!objCls || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        if (objCls) env->DeleteLocalRef(objCls);
        return nullptr;
    }
    jobjectArray out = env->NewObjectArray(2, objCls, nullptr);
    env->DeleteLocalRef(objCls);
    if (!out || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        if (out) env->DeleteLocalRef(out);
        return nullptr;
    }

    const jlong scalars[4] = {
        static_cast<jlong>(snap.state),
        static_cast<jlong>(snap.duration_ms),
        static_cast<jlong>(snap.data_bytes_written),
        static_cast<jlong>(snap.dropped_samples),
    };
    jlongArray scalarArr = env->NewLongArray(4);
    if (!scalarArr || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        if (scalarArr) env->DeleteLocalRef(scalarArr);
        env->DeleteLocalRef(out);
        return nullptr;
    }
    env->SetLongArrayRegion(scalarArr, 0, 4, scalars);
    if (env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        env->DeleteLocalRef(scalarArr);
        env->DeleteLocalRef(out);
        return nullptr;
    }
    env->SetObjectArrayElement(out, 0, scalarArr);
    env->DeleteLocalRef(scalarArr);
    if (env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        env->DeleteLocalRef(out);
        return nullptr;
    }

    jstring errStr = SafeNewStringUtf(env, lastError ? lastError : "");
    if (!errStr || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        if (errStr) env->DeleteLocalRef(errStr);
        env->DeleteLocalRef(out);
        return nullptr;
    }
    env->SetObjectArrayElement(out, 1, errStr);
    env->DeleteLocalRef(errStr);
    if (env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        env->DeleteLocalRef(out);
        return nullptr;
    }
    return out;
}

template <typename Fn>
void WithJniPcmSamples(
    JNIEnv* env,
    jshortArray pcm,
    jint length,
    jint channels,
    Fn&& fn) {
    if (!env || !pcm || length <= 0 || channels <= 0) {
        return;
    }
    const jsize arrayLen = env->GetArrayLength(pcm);
    const jsize clampedLen = (std::min)(static_cast<jsize>(length), arrayLen);
    if (clampedLen <= 0) {
        return;
    }
    const std::size_t sampleCount = static_cast<std::size_t>(clampedLen);
    const std::size_t framesPerChannel = sampleCount / static_cast<std::size_t>(channels);
    if (framesPerChannel == 0) {
        return;
    }
    const jsize usableSamples = static_cast<jsize>(framesPerChannel * static_cast<std::size_t>(channels));

    if (static_cast<std::size_t>(usableSamples) <= kJniStackPcmSamples) {
        std::array<jshort, kJniStackPcmSamples> stackBuf{};
        env->GetShortArrayRegion(pcm, 0, usableSamples, stackBuf.data());
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return;
        }
        fn(reinterpret_cast<const std::int16_t*>(stackBuf.data()), framesPerChannel);
    } else {
        std::vector<jshort> heapBuf(static_cast<std::size_t>(usableSamples));
        env->GetShortArrayRegion(pcm, 0, usableSamples, heapBuf.data());
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return;
        }
        fn(reinterpret_cast<const std::int16_t*>(heapBuf.data()), framesPerChannel);
    }
}

} // namespace

extern "C" {

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_LocalMeetingRecorderNative_nativeCreate(JNIEnv* env, jclass) {
    return JniBoundary<jlong>(env, 0, []() -> jlong {
        auto* sess = new LocalMeetingRecorderJniSession();
        if (!sess->handle) {
            delete sess;
            return 0;
        }
        return reinterpret_cast<jlong>(sess);
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_LocalMeetingRecorderNative_nativeDestroy(JNIEnv* env, jclass, jlong handle) {
    JniBoundaryVoid(env, [&] {
        delete SessionFromHandle(handle);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_LocalMeetingRecorderNative_nativeStart(
    JNIEnv* env,
    jclass,
    jlong handle,
    jstring filePath,
    jboolean enableBackgroundThread,
    jint frameMs) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        auto* sess = SessionFromHandle(handle);
        if (!sess) {
            return SafeNewStringUtf(env, "Invalid local recorder handle");
        }
        const std::string utf8Path = JStringToUtf8(env, filePath);
        if (utf8Path.empty()) {
            return SafeNewStringUtf(env, "Recording output path is empty");
        }

        cohavora_recorder_options opts{};
        opts.struct_size = sizeof(opts);
        opts.enable_background_thread = (enableBackgroundThread == JNI_TRUE) ? 1 : 0;
        opts.frame_ms = frameMs > 0 ? static_cast<int32_t>(frameMs) : 0;

        if (cohavora_recorder_start(sess->handle, utf8Path.c_str(), &opts) == COHAVORA_BIZ_STATUS_OK) {
            return nullptr;
        }
        cohavora_recorder_snapshot snap{};
        snap.struct_size = sizeof(snap);
        char errBuf[512]{};
        cohavora_recorder_get_snapshot(sess->handle, &snap, nullptr, 0, errBuf, sizeof(errBuf));
        const char* err = errBuf[0] != '\0'
            ? errBuf
            : "Failed to start local meeting recorder";
        return SafeNewStringUtf(env, err);
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_LocalMeetingRecorderNative_nativePause(
    JNIEnv* env, jclass, jlong handle) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return JNI_FALSE;
        return cohavora_recorder_pause(sess->handle) == COHAVORA_BIZ_STATUS_OK ? JNI_TRUE : JNI_FALSE;
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_LocalMeetingRecorderNative_nativeResume(
    JNIEnv* env, jclass, jlong handle) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return JNI_FALSE;
        return cohavora_recorder_resume(sess->handle) == COHAVORA_BIZ_STATUS_OK ? JNI_TRUE : JNI_FALSE;
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_LocalMeetingRecorderNative_nativeFeedLocalPcm(
    JNIEnv* env,
    jclass,
    jlong handle,
    jshortArray pcm,
    jint length,
    jint sampleRate,
    jint channels) {
    JniBoundaryVoid(env, [&] {
        auto* sess = SessionFromHandle(handle);
        if (!sess || sampleRate <= 0 || channels <= 0) return;
        WithJniPcmSamples(env, pcm, length, channels,
            [sess, sampleRate, channels](const std::int16_t* data, std::size_t framesPerChannel) {
                cohavora_recorder_feed_local_pcm(
                    sess->handle,
                    data,
                    framesPerChannel,
                    static_cast<int32_t>(sampleRate),
                    static_cast<int32_t>(channels));
            });
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_LocalMeetingRecorderNative_nativeFeedRemotePcm(
    JNIEnv* env,
    jclass,
    jlong handle,
    jstring sourceKey,
    jshortArray pcm,
    jint length,
    jint sampleRate,
    jint channels) {
    JniBoundaryVoid(env, [&] {
        auto* sess = SessionFromHandle(handle);
        if (!sess || !sourceKey || sampleRate <= 0 || channels <= 0) return;
        const std::string key = JStringToUtf8(env, sourceKey);
        if (key.empty()) return;
        WithJniPcmSamples(env, pcm, length, channels,
            [sess, &key, sampleRate, channels](const std::int16_t* data, std::size_t framesPerChannel) {
                cohavora_recorder_feed_remote_pcm(
                    sess->handle,
                    key.c_str(),
                    data,
                    framesPerChannel,
                    static_cast<int32_t>(sampleRate),
                    static_cast<int32_t>(channels));
            });
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_LocalMeetingRecorderNative_nativeFlushPendingFrames(
    JNIEnv* env, jclass, jlong handle, jint maxFrames) {
    return JniBoundary<jint>(env, 0, [&]() -> jint {
        auto* sess = SessionFromHandle(handle);
        if (!sess || maxFrames <= 0) return 0;
        size_t flushed = 0;
        if (cohavora_recorder_flush_pending_frames(
                sess->handle, static_cast<size_t>(maxFrames), &flushed) != COHAVORA_BIZ_STATUS_OK) {
            return 0;
        }
        return static_cast<jint>(flushed);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_LocalMeetingRecorderNative_nativeSnapshot(
    JNIEnv* env, jclass, jlong handle) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return nullptr;
        cohavora_recorder_snapshot snap{};
        snap.struct_size = sizeof(snap);
        char errBuf[512]{};
        if (cohavora_recorder_get_snapshot(sess->handle, &snap, nullptr, 0, errBuf, sizeof(errBuf)) !=
            COHAVORA_BIZ_STATUS_OK) {
            return nullptr;
        }
        return PackSnapshot(env, snap, errBuf);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_LocalMeetingRecorderNative_nativeStop(
    JNIEnv* env, jclass, jlong handle) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return nullptr;
        cohavora_recorder_snapshot snap{};
        snap.struct_size = sizeof(snap);
        char errBuf[512]{};
        if (cohavora_recorder_stop(sess->handle, &snap, errBuf, sizeof(errBuf)) != COHAVORA_BIZ_STATUS_OK) {
            return nullptr;
        }
        return PackSnapshot(env, snap, errBuf);
    });
}

} // extern "C"
