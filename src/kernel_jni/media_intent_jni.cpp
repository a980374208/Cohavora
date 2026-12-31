// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <jni.h>

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "jni_room.h"

namespace {

using namespace cohavora::jni;

constexpr jsize kResultArrayLength = 11;
constexpr jsize kV2ResultArrayLength = kResultArrayLength + 7;

struct MediaIntentJniSession {
    std::mutex mutex;
    cohavora_media_intent* handle = nullptr;

    MediaIntentJniSession() : handle(cohavora_media_intent_create()) {}
    ~MediaIntentJniSession() {
        if (handle) {
            cohavora_media_intent_destroy(handle);
        }
    }
};

MediaIntentJniSession* FromHandle(jlong handle) {
    return handle != 0 ? reinterpret_cast<MediaIntentJniSession*>(handle) : nullptr;
}

bool ValidReconnectPolicy(jint value) {
    return value == COHAVORA_RECONNECT_PRESERVE_INTENT ||
        value == COHAVORA_RECONNECT_MUTE_ON_RECONNECT;
}

bool ValidShareQualityStatus(jint value) {
    return value >= COHAVORA_SHARE_QUALITY_IDLE &&
        value <= COHAVORA_SHARE_QUALITY_REJECTED;
}

jlong PackFlags(const cohavora_media_intent_snapshot& s) {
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
    const cohavora_media_intent_snapshot& snap,
    const cohavora_media_intent_snapshot_v2* v2 = nullptr) {
    if (!env || env->ExceptionCheck()) {
        return nullptr;
    }
    const jsize length = v2 ? kV2ResultArrayLength : kResultArrayLength;
    jlongArray out = env->NewLongArray(length);
    if (!out || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        if (out) env->DeleteLocalRef(out);
        return nullptr;
    }
    jlong buf[kV2ResultArrayLength] = {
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
    if (v2) {
        buf[11] = static_cast<jlong>(v2->version);
        buf[12] = static_cast<jlong>(v2->mic_prep_state);
        buf[13] = static_cast<jlong>(v2->cam_prep_state);
        buf[14] = static_cast<jlong>(v2->mic_mute_revision);
        buf[15] = static_cast<jlong>(v2->applied_mic_mute_revision);
        buf[16] = static_cast<jlong>(v2->cam_mute_revision);
        buf[17] = static_cast<jlong>(v2->applied_cam_mute_revision);
    }
    env->SetLongArrayRegion(out, 0, length, buf);
    if (env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        env->DeleteLocalRef(out);
        return nullptr;
    }
    return out;
}

jlongArray PackTransition(JNIEnv* env, const cohavora_media_intent_transition& res) {
    return PackResult(env, res.accepted != 0, res.actions, res.snapshot);
}

std::uint64_t ToGen(jlong gen) {
    return gen > 0 ? static_cast<std::uint64_t>(gen) : 0ull;
}

template <typename Operation>
jlongArray WithSnapshotV2(JNIEnv* env, jlong handle, Operation operation) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* sess = FromHandle(handle);
        if (!sess) return nullptr;
        cohavora_media_intent_transition tr{};
        tr.struct_size = sizeof(tr);
        cohavora_media_intent_snapshot_v2 snap{};
        snap.struct_size = sizeof(snap);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (operation(sess->handle, &tr) != COHAVORA_BIZ_STATUS_OK ||
                cohavora_media_intent_snapshot_get_v2(sess->handle, &snap) != COHAVORA_BIZ_STATUS_OK ||
                snap.version != COHAVORA_MEDIA_INTENT_SNAPSHOT_VERSION_V2) {
                return nullptr;
            }
        }
        return PackResult(env, tr.accepted != 0, tr.actions, snap.base, &snap);
    });
}

} // namespace

extern "C" {

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeCreate(JNIEnv* env, jclass /*cls*/) {
    return JniBoundary<jlong>(env, 0, []() -> jlong {
        auto* sess = new MediaIntentJniSession();
        if (!sess->handle) {
            delete sess;
            return 0;
        }
        return reinterpret_cast<jlong>(sess);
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
            cohavora_media_intent_reset(sess->handle);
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
        cohavora_media_intent_snapshot snap{};
        snap.struct_size = sizeof(snap);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_media_intent_snapshot_get(sess->handle, &snap) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackResult(env, true, COHAVORA_MEDIA_ACTION_NONE, snap);
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeSnapshotV2(
    JNIEnv* env, jclass, jlong handle) {
    return WithSnapshotV2(env, handle, [](auto*, auto* tr) {
        tr->accepted = 1;
        return COHAVORA_BIZ_STATUS_OK;
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeMarkPrepState(
    JNIEnv* env, jclass, jlong handle, jlong session_generation, jboolean is_video, jint state) {
    return WithSnapshotV2(env, handle, [=](auto* controller, auto* tr) {
        return cohavora_media_intent_mark_prep_state(
            controller, ToGen(session_generation), is_video == JNI_TRUE ? 1 : 0, state, tr);
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MediaIntentNative_nativeOnMuteApplied(
    JNIEnv* env, jclass, jlong handle, jlong session_generation, jboolean is_video, jlong revision) {
    return WithSnapshotV2(env, handle, [=](auto* controller, auto* tr) {
        return cohavora_media_intent_on_mute_applied(
            controller, ToGen(session_generation), is_video == JNI_TRUE ? 1 : 0,
            static_cast<std::uint64_t>(revision), tr);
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
        cohavora_media_intent_snapshot snap{};
        snap.struct_size = sizeof(snap);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_media_intent_snapshot_get(sess->handle, &snap) != COHAVORA_BIZ_STATUS_OK) {
                return SafeNewStringUtf(env, std::string_view{});
            }
        }
        return SafeNewStringUtf(env, snap.selected_camera_id);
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
        cohavora_media_intent_snapshot snap{};
        snap.struct_size = sizeof(snap);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_media_intent_snapshot_get(sess->handle, &snap) != COHAVORA_BIZ_STATUS_OK) {
                return SafeNewStringUtf(env, std::string_view{});
            }
        }
        return SafeNewStringUtf(env, snap.preferred_camera_id);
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
        cohavora_media_intent_transition tr{};
        tr.struct_size = sizeof(tr);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (session_generation <= 0 || !ValidReconnectPolicy(reconnect_policy)) {
                tr.snapshot.struct_size = sizeof(tr.snapshot);
                if (cohavora_media_intent_snapshot_get(sess->handle, &tr.snapshot) != COHAVORA_BIZ_STATUS_OK) {
                    return nullptr;
                }
                return PackResult(env, false, COHAVORA_MEDIA_ACTION_NONE, tr.snapshot);
            }
            if (cohavora_media_intent_begin_session(
                    sess->handle,
                    ToGen(session_generation),
                    reconnect_policy,
                    initial_mic_desired == JNI_TRUE ? 1 : 0,
                    initial_cam_desired == JNI_TRUE ? 1 : 0,
                    pref.c_str(),
                    &tr) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, tr);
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
        cohavora_media_intent_transition tr{};
        tr.struct_size = sizeof(tr);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_media_intent_set_user_mic_desired(
                    sess->handle, ToGen(session_generation), desired == JNI_TRUE ? 1 : 0, &tr) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, tr);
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
        std::string pref;
        const bool has_pref = (has_preferred_camera == JNI_TRUE);
        if (has_pref) {
            pref = JStringToUtf8(env, preferred_camera_id);
        }
        cohavora_media_intent_transition tr{};
        tr.struct_size = sizeof(tr);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_media_intent_set_user_cam_desired(
                    sess->handle,
                    ToGen(session_generation),
                    desired == JNI_TRUE ? 1 : 0,
                    has_pref ? 1 : 0,
                    has_pref ? pref.c_str() : nullptr,
                    &tr) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, tr);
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
        cohavora_media_intent_transition tr{};
        tr.struct_size = sizeof(tr);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_media_intent_on_permission_denied(
                    sess->handle, ToGen(session_generation), is_video == JNI_TRUE ? 1 : 0, &tr) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, tr);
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
        cohavora_media_intent_transition tr{};
        tr.struct_size = sizeof(tr);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_media_intent_on_system_interrupt(
                    sess->handle,
                    ToGen(session_generation),
                    static_cast<std::uint32_t>(reasons),
                    pause_share_on_interrupt == JNI_TRUE ? 1 : 0,
                    &tr) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, tr);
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
        cohavora_media_intent_transition tr{};
        tr.struct_size = sizeof(tr);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_media_intent_on_system_resume(
                    sess->handle,
                    ToGen(session_generation),
                    static_cast<std::uint32_t>(reasons),
                    &tr) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, tr);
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
        std::vector<const char*> ptrs;
        ptrs.reserve(ids.size());
        for (const auto& id : ids) {
            ptrs.push_back(id.c_str());
        }
        const std::string active = JStringToUtf8(env, active_camera_id);
        cohavora_media_intent_transition tr{};
        tr.struct_size = sizeof(tr);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_media_intent_on_camera_devices_changed(
                    sess->handle,
                    ToGen(session_generation),
                    ptrs.empty() ? nullptr : ptrs.data(),
                    ptrs.size(),
                    active.c_str(),
                    &tr) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, tr);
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
        cohavora_media_intent_transition tr{};
        tr.struct_size = sizeof(tr);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_media_intent_on_share_started(
                    sess->handle, ToGen(session_generation), static_cast<std::int32_t>(initial_quality_code), &tr) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, tr);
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
        cohavora_media_intent_transition tr{};
        tr.struct_size = sizeof(tr);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_media_intent_on_share_stopped(
                    sess->handle, ToGen(session_generation), &tr) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, tr);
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
        cohavora_media_intent_transition tr{};
        tr.struct_size = sizeof(tr);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_media_intent_set_user_share_paused(
                    sess->handle, ToGen(session_generation), paused == JNI_TRUE ? 1 : 0, &tr) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, tr);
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
        cohavora_media_intent_transition tr{};
        tr.struct_size = sizeof(tr);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_media_intent_request_share_quality(
                    sess->handle, ToGen(session_generation), static_cast<std::int32_t>(quality_code), &tr) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, tr);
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
        cohavora_media_intent_transition tr{};
        tr.struct_size = sizeof(tr);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (!ValidShareQualityStatus(status)) {
                tr.snapshot.struct_size = sizeof(tr.snapshot);
                if (cohavora_media_intent_snapshot_get(sess->handle, &tr.snapshot) != COHAVORA_BIZ_STATUS_OK) {
                    return nullptr;
                }
                return PackResult(env, false, COHAVORA_MEDIA_ACTION_NONE, tr.snapshot);
            }
            if (cohavora_media_intent_on_share_quality_result(
                    sess->handle,
                    ToGen(session_generation),
                    revision > 0 ? static_cast<std::uint64_t>(revision) : 0ull,
                    static_cast<std::int32_t>(applied_quality_code),
                    status,
                    &tr) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, tr);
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
        cohavora_media_intent_transition tr{};
        tr.struct_size = sizeof(tr);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_media_intent_on_reconnect_started(
                    sess->handle, ToGen(session_generation), &tr) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, tr);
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
        cohavora_media_intent_transition tr{};
        tr.struct_size = sizeof(tr);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_media_intent_on_reconnected(
                    sess->handle, ToGen(session_generation), &tr) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, tr);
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
        cohavora_media_intent_transition tr{};
        tr.struct_size = sizeof(tr);
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (cohavora_media_intent_end_session(
                    sess->handle, ToGen(session_generation), &tr) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
        }
        return PackTransition(env, tr);
    });
}

} // extern "C"
