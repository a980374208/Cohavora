// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <jni.h>

#include <cstdint>
#include <mutex>

#include "src/core/meeting_session_lifecycle.h"
#include "src/core/os_network_hint.h"
#include "src/kernel_jni/jni_room.h"

extern "C" JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_SessionLifecycleNative_observeOsNetworkPath(
        JNIEnv* env, jclass, jint previous, jint current, jboolean differentPath) {
    return cohavora::jni::JniBoundary<jint>(env, 0, [&]() -> jint {
        using namespace cohavora::network;
        if (previous < 0 || previous > 2 || current < 0 || current > 2) return 0;
        return static_cast<jint>(ObservePath(static_cast<PathPresence>(previous),
            static_cast<PathPresence>(current), differentPath));
    });
}

namespace {

using namespace cohavora::jni;
using namespace cohavora::session;

constexpr jsize kResultArrayLength = 10;

struct SessionLifecycleJniSession {
    std::mutex mutex;
    MeetingSessionLifecycle lifecycle;
};

SessionLifecycleJniSession* FromHandle(jlong handle) {
    return handle != 0 ? reinterpret_cast<SessionLifecycleJniSession*>(handle) : nullptr;
}

bool ValidStartupMode(jint value) {
    return value == static_cast<jint>(StartupMode::BatchAllOrNothing) ||
        value == static_cast<jint>(StartupMode::PerTrackIndependent);
}

bool ValidReconnectPolicy(jint value) {
    return value == static_cast<jint>(ReconnectMediaPolicy::PreserveIntent) ||
        value == static_cast<jint>(ReconnectMediaPolicy::MuteOnReconnect);
}

bool ValidTrackReq(jint value) {
    return value == static_cast<jint>(TrackStartupRequirement::NotRequested) ||
        value == static_cast<jint>(TrackStartupRequirement::Optional) ||
        value == static_cast<jint>(TrackStartupRequirement::Required);
}

bool ValidTrackKind(jint value) {
    return value == static_cast<jint>(MediaTrackKind::Audio) ||
        value == static_cast<jint>(MediaTrackKind::Video);
}

bool ValidTrackResult(jint value) {
    return value == static_cast<jint>(TrackStartupState::Ready) ||
        value == static_cast<jint>(TrackStartupState::PermissionDenied) ||
        value == static_cast<jint>(TrackStartupState::Failed);
}

jlong PackFlags(const SessionLifecycleSnapshot& s) {
    std::uint64_t flags = 0;
    if (s.encryption_required) flags |= (1ull << 0);
    if (s.room_presentable) flags |= (1ull << 1);
    if (s.startup_committed) flags |= (1ull << 2);
    if (s.startup_terminal) flags |= (1ull << 3);
    if (s.listen_only) flags |= (1ull << 4);
    if (s.reconnect_pending) flags |= (1ull << 5);
    if (s.operational_ready) flags |= (1ull << 6);
    if (s.allow_auto_resume_media_after_reconnect) flags |= (1ull << 7);
    return static_cast<jlong>(flags);
}

jlongArray PackResult(
    JNIEnv* env,
    bool accepted,
    std::uint32_t actions,
    const SessionLifecycleSnapshot& snap) {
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
        static_cast<jlong>(snap.native_room_generation),
        static_cast<jlong>(snap.phase),
        static_cast<jlong>(snap.startup_outcome),
        static_cast<jlong>(snap.audio_state),
        static_cast<jlong>(snap.video_state),
        PackFlags(snap),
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

jlongArray PackTransition(JNIEnv* env, const TransitionResult& res) {
    return PackResult(env, res.accepted, res.actions, res.snapshot);
}

} // namespace

extern "C" {

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_SessionLifecycleNative_nativeCreate(JNIEnv* env, jclass /*cls*/) {
    return JniBoundary<jlong>(env, 0, []() -> jlong {
        return reinterpret_cast<jlong>(new SessionLifecycleJniSession());
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_SessionLifecycleNative_nativeDestroy(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle) {
    JniBoundaryVoid(env, [&] {
        delete FromHandle(handle);
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_SessionLifecycleNative_nativeReset(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle) {
    JniBoundaryVoid(env, [&] {
        if (auto* sess = FromHandle(handle)) {
            std::lock_guard<std::mutex> lock(sess->mutex);
            sess->lifecycle.Reset();
        }
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_SessionLifecycleNative_nativeSnapshot(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackResult(env, true, kActionNone, sess->lifecycle.snapshot());
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_SessionLifecycleNative_nativeBeginSession(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation,
    jint startup_mode,
    jint reconnect_policy,
    jboolean encryption_required,
    jint audio_req,
    jint video_req) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        std::lock_guard<std::mutex> lock(sess->mutex);
        if (session_generation <= 0 ||
            !ValidStartupMode(startup_mode) ||
            !ValidReconnectPolicy(reconnect_policy) ||
            !ValidTrackReq(audio_req) ||
            !ValidTrackReq(video_req)) {
            return PackResult(env, false, kActionNone, sess->lifecycle.snapshot());
        }
        SessionStartConfig cfg;
        cfg.session_generation = static_cast<std::uint64_t>(session_generation);
        cfg.startup_mode = static_cast<StartupMode>(startup_mode);
        cfg.reconnect_policy = static_cast<ReconnectMediaPolicy>(reconnect_policy);
        cfg.encryption_required = (encryption_required == JNI_TRUE);
        cfg.audio_requirement = static_cast<TrackStartupRequirement>(audio_req);
        cfg.video_requirement = static_cast<TrackStartupRequirement>(video_req);
        return PackTransition(env, sess->lifecycle.BeginSession(cfg));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_SessionLifecycleNative_nativeOnConnectFailed(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        const std::uint64_t gen = session_generation > 0 ? static_cast<std::uint64_t>(session_generation) : 0ull;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(env, sess->lifecycle.OnConnectFailed(gen));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_SessionLifecycleNative_nativeOnRoomConnected(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation,
    jlong native_room_generation) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        const std::uint64_t gen = session_generation > 0 ? static_cast<std::uint64_t>(session_generation) : 0ull;
        const std::uint64_t native_gen = native_room_generation > 0 ? static_cast<std::uint64_t>(native_room_generation) : 0ull;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(env, sess->lifecycle.OnRoomConnected(gen, native_gen));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_SessionLifecycleNative_nativeOnBatchMediaPublished(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        const std::uint64_t gen = session_generation > 0 ? static_cast<std::uint64_t>(session_generation) : 0ull;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(env, sess->lifecycle.OnBatchMediaPublished(gen));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_SessionLifecycleNative_nativeOnBatchMediaFailed(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        const std::uint64_t gen = session_generation > 0 ? static_cast<std::uint64_t>(session_generation) : 0ull;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(env, sess->lifecycle.OnBatchMediaFailed(gen));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_SessionLifecycleNative_nativeOnTrackStartupResult(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation,
    jint track_kind,
    jint track_result,
    jboolean fatal_encryption_error) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        std::lock_guard<std::mutex> lock(sess->mutex);
        if (!ValidTrackKind(track_kind) || !ValidTrackResult(track_result)) {
            return PackResult(env, false, kActionNone, sess->lifecycle.snapshot());
        }
        const std::uint64_t gen = session_generation > 0 ? static_cast<std::uint64_t>(session_generation) : 0ull;
        return PackTransition(
            env,
            sess->lifecycle.OnTrackStartupResult(
                gen,
                static_cast<MediaTrackKind>(track_kind),
                static_cast<TrackStartupState>(track_result),
                fatal_encryption_error == JNI_TRUE));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_SessionLifecycleNative_nativeOnReconnecting(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        const std::uint64_t gen = session_generation > 0 ? static_cast<std::uint64_t>(session_generation) : 0ull;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(env, sess->lifecycle.OnReconnecting(gen));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_SessionLifecycleNative_nativeOnReconnected(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation,
    jlong native_room_generation) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        const std::uint64_t gen = session_generation > 0 ? static_cast<std::uint64_t>(session_generation) : 0ull;
        const std::uint64_t native_gen = native_room_generation > 0 ? static_cast<std::uint64_t>(native_room_generation) : 0ull;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(env, sess->lifecycle.OnReconnected(gen, native_gen));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_SessionLifecycleNative_nativeOnCancelOrLeave(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        const std::uint64_t gen = session_generation > 0 ? static_cast<std::uint64_t>(session_generation) : 0ull;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(env, sess->lifecycle.OnCancelOrLeave(gen));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_SessionLifecycleNative_nativeOnDisconnected(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        const std::uint64_t gen = session_generation > 0 ? static_cast<std::uint64_t>(session_generation) : 0ull;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(env, sess->lifecycle.OnDisconnected(gen));
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_SessionLifecycleNative_nativeCompleteTeardown(
    JNIEnv* env,
    jclass /*cls*/,
    jlong handle,
    jlong session_generation) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        const std::uint64_t gen = session_generation > 0 ? static_cast<std::uint64_t>(session_generation) : 0ull;
        std::lock_guard<std::mutex> lock(sess->mutex);
        return PackTransition(env, sess->lifecycle.CompleteTeardown(gen));
    });
}

} // extern "C"
