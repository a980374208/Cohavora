// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <jni.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "src/core/local_meeting_recorder.h"
#include "src/kernel_jni/jni_room.h"

namespace {

using namespace cohavora::jni;
using namespace cohavora::media;

static_assert(sizeof(jshort) == sizeof(std::int16_t), "jshort must match int16_t");

constexpr std::size_t kJniStackPcmSamples = 4096;

struct LocalMeetingRecorderJniSession {
    LocalMeetingRecorder recorder;
};

LocalMeetingRecorderJniSession* SessionFromHandle(jlong handle) {
    return handle != 0 ? reinterpret_cast<LocalMeetingRecorderJniSession*>(handle) : nullptr;
}

std::filesystem::path PathFromUtf8(const std::string& utf8) {
#if defined(_WIN32)
    std::u8string u8(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size());
    return std::filesystem::path(u8);
#else
    return std::filesystem::path(utf8);
#endif
}

jobjectArray PackSnapshot(JNIEnv* env, const LocalRecordingSnapshot& snap) {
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

    jstring errStr = SafeNewStringUtf(env, snap.last_error);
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
        return reinterpret_cast<jlong>(new LocalMeetingRecorderJniSession());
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

        LocalMeetingRecorder::Options opts;
        opts.enable_background_thread = (enableBackgroundThread == JNI_TRUE);
        if (frameMs > 0) {
            opts.frame_ms = static_cast<int>(frameMs);
        }

        if (sess->recorder.Start(PathFromUtf8(utf8Path), opts)) {
            return nullptr;
        }
        const auto snap = sess->recorder.Snapshot();
        const char* err = snap.last_error.empty()
            ? "Failed to start local meeting recorder"
            : snap.last_error.c_str();
        return SafeNewStringUtf(env, err);
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_LocalMeetingRecorderNative_nativePause(
    JNIEnv* env, jclass, jlong handle) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return JNI_FALSE;
        return sess->recorder.Pause() ? JNI_TRUE : JNI_FALSE;
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_LocalMeetingRecorderNative_nativeResume(
    JNIEnv* env, jclass, jlong handle) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return JNI_FALSE;
        return sess->recorder.Resume() ? JNI_TRUE : JNI_FALSE;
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
                sess->recorder.FeedLocalPcm(
                    data,
                    framesPerChannel,
                    static_cast<int>(sampleRate),
                    static_cast<int>(channels));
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
                sess->recorder.FeedRemotePcm(
                    key,
                    data,
                    framesPerChannel,
                    static_cast<int>(sampleRate),
                    static_cast<int>(channels));
            });
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_LocalMeetingRecorderNative_nativeFlushPendingFrames(
    JNIEnv* env, jclass, jlong handle, jint maxFrames) {
    return JniBoundary<jint>(env, 0, [&]() -> jint {
        auto* sess = SessionFromHandle(handle);
        if (!sess || maxFrames <= 0) return 0;
        return static_cast<jint>(sess->recorder.FlushPendingFrames(static_cast<std::size_t>(maxFrames)));
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_LocalMeetingRecorderNative_nativeSnapshot(
    JNIEnv* env, jclass, jlong handle) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return nullptr;
        return PackSnapshot(env, sess->recorder.Snapshot());
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_LocalMeetingRecorderNative_nativeStop(
    JNIEnv* env, jclass, jlong handle) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return nullptr;
        return PackSnapshot(env, sess->recorder.Stop());
    });
}

} // extern "C"
