// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <jni.h>

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "src/core/meeting_media_intent.h"
#include "src/kernel_jni/jni_room.h"

namespace {

using namespace cohavora::jni;
using namespace cohavora::media;
using cohavora::session::ReconnectMediaPolicy;

constexpr jsize kResultArrayLength = 11;

struct MediaIntentJniSession {
    std::mutex mutex;
    MeetingMediaIntentController controller;
};

MediaIntentJniSession* FromHandle(jlong handle) {
    return handle != 0 ? reinterpret_cast<MediaIntentJniSession*>(handle) : nullptr;
}

bool ValidReconnectPolicy(jint value) {
    return value == static_cast<jint>(ReconnectMediaPolicy::PreserveIntent) ||
        value == static_cast<jint>(ReconnectMediaPolicy::MuteOnReconnect);
}

bool ValidShareQualityStatus(jint value) {
    return value >= static_cast<jint>(ShareQualityStatus::Idle) &&
        value <= static_cast<jint>(ShareQualityStatus::Rejected);
}

jlong PackFlags(const MediaIntentSnapshot& s) {
    std::uint64_t flags = 0;
    if (s.mic_desired) flags |= (1ull << 0);
    if (s.mic_effective) flags |= (1ull << 1);
    if (s.mic_suspended_by_system) flags |= (1ull << 2);
    if (s.mic_auto_resume_permitted) flags |= (1ull << 3);
    if (s.cam_desired) flags |= (1ull << 4);
    if (s.cam_effective) flags |= (1ull << 5);
    if (s.cam_suspended_by_system) flags |= (1ull << 6);
    if (s.cam_auto_resume_permitted) flags |= (1ull << 7);
    if (s.share_active) flags |= (1ull << 8);
    if (s.share_user_paused) flags |= (1ull << 9);
    if (s.share_system_paused) flags |= (1ull << 10);
    if (s.share_effective_paused) flags |= (1ull << 11);
    if (s.share_auto_resume_permitted) flags |= (1ull << 12);
    return static_cast<jlong>(flags);
}

jlongArray PackResult(
    JNIEnv* env,
    bool accepted,
    std::uint32_t actions,
    const MediaIntentSnapshot& snap) {
    if (!env || env->ExceptionCheck()) {
        return nullptr;
    }
    jlongArray out = env->NewLongArray(kResultArrayLength);
    if (!out || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        if (out) env->DeleteLocalRef(out);
        return nullptr;
    }
    const jlong buf[kResultArrayLength] = {
        accepted ? 1LL : 0LL,
        static_cast<jlong>(actions),
        static_cast<jlong>(snap.session_generation),
        static_cast<jlong>(snap.active_interrupts),
        PackFlags(snap),
        static_cast<jlong>(snap.share_quality_revision),
        static_cast<jlong>(snap.requested_share_quality),
        static_cast<jlong>(snap.effective_share_quality),
        static_cast<jlong>(snap.share_quality_status),
        static_cast<jlong>(snap.reconnect_policy),
        static_cast<jlong>(snap.stale_event_count),
    };
    env->SetLongArrayRegion(out, 0, kResultArrayLength, buf);
    if (env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        env->DeleteLocalRef(out);
        return nullptr;
    }
    return out;
}

jlongArray PackTransition(JNIEnv* env, const MediaIntentTransition& res) {
    return PackResult(env, res.accepted, res.actions, res.snapshot);
}

std::uint64_t ToGen(jlong gen) {
    return gen > 0 ? static_cast<std::uint64_t>(gen) : 0ull;
}

} // namespace

extern "C" {

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeCreate(JNIEnv* env, jclass /*cls*/) {
    return JniBoundary<jlong>(env, 0, []() -> jlong {
        return reinterpret_cast<jlong>(new MediaIntentJniSession());
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeDestroy(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle) {
    JniBoundaryVoid(env, [&] {
        delete FromHandle(handle);
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeReset(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle) {
    JniBoundaryVoid(env, [&] {
        if (auto* sess = FromHandle(handle)) {
            std::lock_guard<std::mutex> lock(sess->mutex);
            sess->controller.Reset();
        }
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeSnapshot(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackResult(env, true, kMediaActionNone, sess->controller.snapshot());
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeSelectedCameraId(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        auto* sess = FromHandle(handle);
        if (!sess) {
            return SafeNewStringUtf(env, std::string_view{});
        }
        std::string selected;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            selected = sess->controller.snapshot().selected_camera_id;
        }
        return SafeNewStringUtf(env, selected);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativePreferredCameraId(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        auto* sess = FromHandle(handle);
        if (!sess) {
            return SafeNewStringUtf(env, std::string_view{});
        }
        std::string preferred;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            preferred = sess->controller.snapshot().preferred_camera_id;
        }
        return SafeNewStringUtf(env, preferred);
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeBeginSession(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation,
    jint reconnect_policy,
    jboolean initial_mic_desired,
    jboolean initial_cam_desired,
    jstring preferred_camera_id) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        const std::string pref = JStringToUtf8(env, preferred_camera_id);
        std::lock_guard<std::mutex> lock(sess->mutex);
        if (session_generation <= 0 || !ValidReconnectPolicy(reconnect_policy)) {
            return PackResult(env, false, kMediaActionNone, sess->controller.snapshot());
        }
        return PackTransition(
            env,
            sess->controller.BeginSession(
                ToGen(session_generation),
                static_cast<ReconnectMediaPolicy>(reconnect_policy),
                initial_mic_desired == JNI_TRUE,
                initial_cam_desired == JNI_TRUE,
                pref));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeSetUserMicDesired(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation,
    jboolean desired) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(
            env,
            sess->controller.SetUserMicDesired(ToGen(session_generation), desired == JNI_TRUE));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeSetUserCamDesired(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation,
    jboolean desired,
    jboolean has_preferred_camera,
    jstring preferred_camera_id) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        std::optional<std::string> pref;
        if (has_preferred_camera == JNI_TRUE) {
            pref = JStringToUtf8(env, preferred_camera_id);
        }
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(
            env,
            sess->controller.SetUserCamDesired(ToGen(session_generation), desired == JNI_TRUE, std::move(pref)));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeOnPermissionDenied(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation,
    jboolean is_video) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(
            env,
            sess->controller.OnPermissionDenied(ToGen(session_generation), is_video == JNI_TRUE));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeOnSystemInterrupt(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation,
    jint reasons,
    jboolean pause_share_on_interrupt) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(
            env,
            sess->controller.OnSystemInterrupt(
                ToGen(session_generation),
                static_cast<std::uint32_t>(reasons),
                pause_share_on_interrupt == JNI_TRUE));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeOnSystemResume(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation,
    jint reasons) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(
            env,
            sess->controller.OnSystemResume(ToGen(session_generation), static_cast<std::uint32_t>(reasons)));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeOnCameraDevicesChanged(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation,
    jobjectArray available_camera_ids,
    jstring active_camera_id) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        std::vector<std::string> ids;
        if (available_camera_ids) {
            const jsize count = env->GetArrayLength(available_camera_ids);
            if (env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                return nullptr;
            }
            ids.reserve(static_cast<std::size_t>(count > 0 ? count : 0));
            for (jsize i = 0; i < count; ++i) {
                auto* elem = static_cast<jstring>(env->GetObjectArrayElement(available_camera_ids, i));
                if (env->ExceptionCheck()) {
                    ClearPendingJavaException(env);
                    if (elem) env->DeleteLocalRef(elem);
                    break;
                }
                if (elem) {
                    ids.push_back(JStringToUtf8(env, elem));
                    env->DeleteLocalRef(elem);
                }
            }
        }
        const std::string active = JStringToUtf8(env, active_camera_id);
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(
            env,
            sess->controller.OnCameraDevicesChanged(
                ToGen(session_generation),
                ids,
                active));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeOnShareStarted(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation,
    jint initial_quality_code) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(
            env,
            sess->controller.OnShareStarted(ToGen(session_generation), static_cast<std::int32_t>(initial_quality_code)));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeOnShareStopped(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(env, sess->controller.OnShareStopped(ToGen(session_generation)));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeSetUserSharePaused(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation,
    jboolean paused) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(
            env,
            sess->controller.SetUserSharePaused(ToGen(session_generation), paused == JNI_TRUE));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeRequestShareQuality(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation,
    jint quality_code) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(
            env,
            sess->controller.RequestShareQuality(ToGen(session_generation), static_cast<std::int32_t>(quality_code)));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeOnShareQualityResult(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation,
    jlong revision,
    jint applied_quality_code,
    jint status) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        std::lock_guard<std::mutex> lock(sess->mutex);
        if (!ValidShareQualityStatus(status)) {
            return PackResult(env, false, kMediaActionNone, sess->controller.snapshot());
        }
        return PackTransition(
            env,
            sess->controller.OnShareQualityResult(
                ToGen(session_generation),
                revision > 0 ? static_cast<std::uint64_t>(revision) : 0ull,
                static_cast<std::int32_t>(applied_quality_code),
                static_cast<ShareQualityStatus>(status)));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeOnReconnectStarted(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(env, sess->controller.OnReconnectStarted(ToGen(session_generation)));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeOnReconnected(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(env, sess->controller.OnReconnected(ToGen(session_generation)));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeEndSession(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(env, sess->controller.EndSession(ToGen(session_generation)));
    });
}

} // extern "C"
