// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <jni.h>

#include <cstdint>
#include <mutex>

#include "jni_room.h"

extern "C" JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_SessionLifecycleNative_observeOsNetworkPath(
        JNIEnv* env, jclass, jint previous, jint current, jboolean differentPath) {
    return cohavora::jni::JniBoundary<jint>(env, 0, [&]() -> jint {
        if (previous < 0 || previous > 2 || current < 0 || current > 2) return 0;
        return static_cast<jint>(cohavora_network_observe_path(
            previous, current, differentPath == JNI_TRUE ? 1 : 0));
    });
}

namespace {

using namespace cohavora::jni;

constexpr jsize kResultArrayLength = 10;

struct SessionLifecycleJniSession {
    std::mutex mutex;
    cohavora_session_lifecycle* handle = nullptr;

    SessionLifecycleJniSession() : handle(cohavora_session_lifecycle_create()) {}
    ~SessionLifecycleJniSession() {
        if (handle) {
            cohavora_session_lifecycle_destroy(handle);
        }
    }
};

SessionLifecycleJniSession* FromHandle(jlong handle) {
    return handle != 0 ? reinterpret_cast<SessionLifecycleJniSession*>(handle) : nullptr;
}

bool ValidStartupMode(jint value) {
    return value == COHAVORA_STARTUP_BATCH_ALL_OR_NOTHING ||
        value == COHAVORA_STARTUP_PER_TRACK_INDEPENDENT;
}

bool ValidReconnectPolicy(jint value) {
    return value == COHAVORA_RECONNECT_PRESERVE_INTENT ||
        value == COHAVORA_RECONNECT_MUTE_ON_RECONNECT;
}

bool ValidTrackReq(jint value) {
    return value == COHAVORA_TRACK_REQ_NOT_REQUESTED ||
        value == COHAVORA_TRACK_REQ_OPTIONAL ||
        value == COHAVORA_TRACK_REQ_REQUIRED;
}

bool ValidTrackKind(jint value) {
    return value == COHAVORA_LIFECYCLE_TRACK_AUDIO ||
        value == COHAVORA_LIFECYCLE_TRACK_VIDEO;
}

bool ValidTrackResult(jint value) {
    return value == COHAVORA_TRACK_STATE_READY ||
        value == COHAVORA_TRACK_STATE_PERMISSION_DENIED ||
        value == COHAVORA_TRACK_STATE_FAILED;
}

jlong PackFlags(const cohavora_session_lifecycle_snapshot& s) {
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
    const cohavora_session_lifecycle_snapshot& snap) {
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

jlongArray PackTransition(JNIEnv* env, const cohavora_session_transition_result& res) {
    return PackResult(env, res.accepted != 0, res.actions, res.snapshot);
}

} // namespace

extern "C" {

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_SessionLifecycleNative_nativeCreate(JNIEnv* env, jclass /*cls*/) {
    return JniBoundary<jlong>(env, 0, []() -> jlong {
        auto* sess = new SessionLifecycleJniSession();
        if (!sess->handle) {
            delete sess;
            return 0;
        }
        return reinterpret_cast<jlong>(sess);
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
            cohavora_session_lifecycle_reset(sess->handle);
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
        cohavora_session_lifecycle_snapshot snap{};
        snap.struct_size = sizeof(snap);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_session_lifecycle_snapshot_get(sess->handle, &snap) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackResult(env, true, COHAVORA_SESSION_ACTION_NONE, snap);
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
        cohavora_session_transition_result res{};
        res.struct_size = sizeof(res);
        bool valid_args = session_generation > 0 &&
            ValidStartupMode(startup_mode) &&
            ValidReconnectPolicy(reconnect_policy) &&
            ValidTrackReq(audio_req) &&
            ValidTrackReq(video_req);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (!valid_args) {
                res.snapshot.struct_size = sizeof(res.snapshot);
                if (cohavora_session_lifecycle_snapshot_get(sess->handle, &res.snapshot) != COHAVORA_BIZ_STATUS_OK) {
                    return nullptr;
                }
                return PackResult(env, false, COHAVORA_SESSION_ACTION_NONE, res.snapshot);
            }
            cohavora_session_start_config cfg{};
            cfg.struct_size = sizeof(cfg);
            cfg.session_generation = static_cast<std::uint64_t>(session_generation);
            cfg.startup_mode = startup_mode;
            cfg.reconnect_policy = reconnect_policy;
            cfg.encryption_required = (encryption_required == JNI_TRUE) ? 1 : 0;
            cfg.audio_requirement = audio_req;
            cfg.video_requirement = video_req;
            if (cohavora_session_lifecycle_begin(sess->handle, &cfg, &res) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, res);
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
        cohavora_session_transition_result res{};
        res.struct_size = sizeof(res);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_session_lifecycle_on_connect_failed(sess->handle, gen, &res) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, res);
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
        cohavora_session_transition_result res{};
        res.struct_size = sizeof(res);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_session_lifecycle_on_room_connected(sess->handle, gen, native_gen, &res) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, res);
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
        cohavora_session_transition_result res{};
        res.struct_size = sizeof(res);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_session_lifecycle_on_batch_media_published(sess->handle, gen, &res) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, res);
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
        cohavora_session_transition_result res{};
        res.struct_size = sizeof(res);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_session_lifecycle_on_batch_media_failed(sess->handle, gen, &res) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, res);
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
        cohavora_session_transition_result res{};
        res.struct_size = sizeof(res);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (!ValidTrackKind(track_kind) || !ValidTrackResult(track_result)) {
                res.snapshot.struct_size = sizeof(res.snapshot);
                if (cohavora_session_lifecycle_snapshot_get(sess->handle, &res.snapshot) != COHAVORA_BIZ_STATUS_OK) {
                    return nullptr;
                }
                return PackResult(env, false, COHAVORA_SESSION_ACTION_NONE, res.snapshot);
            }
            const std::uint64_t gen = session_generation > 0 ? static_cast<std::uint64_t>(session_generation) : 0ull;
            if (cohavora_session_lifecycle_on_track_startup_result(
                    sess->handle,
                    gen,
                    track_kind,
                    track_result,
                    fatal_encryption_error == JNI_TRUE ? 1 : 0,
                    &res) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, res);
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
        cohavora_session_transition_result res{};
        res.struct_size = sizeof(res);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_session_lifecycle_on_reconnecting(sess->handle, gen, &res) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, res);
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
        cohavora_session_transition_result res{};
        res.struct_size = sizeof(res);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_session_lifecycle_on_reconnected(sess->handle, gen, native_gen, &res) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, res);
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
        cohavora_session_transition_result res{};
        res.struct_size = sizeof(res);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_session_lifecycle_on_cancel_or_leave(sess->handle, gen, &res) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, res);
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
        cohavora_session_transition_result res{};
        res.struct_size = sizeof(res);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_session_lifecycle_on_disconnected(sess->handle, gen, &res) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, res);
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
        cohavora_session_transition_result res{};
        res.struct_size = sizeof(res);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_session_lifecycle_complete_teardown(sess->handle, gen, &res) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, res);
    });
}

} // extern "C"
