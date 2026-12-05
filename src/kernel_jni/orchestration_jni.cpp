// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <jni.h>

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "src/core/call_invite_policy.h"
#include "src/core/meeting_catalog_policy.h"
#include "src/core/presence_watch_policy.h"
#include "src/kernel_jni/jni_room.h"

namespace {

using namespace cohavora::jni;
using cohavora::call::CallInviteCoordinator;
using cohavora::call::CallLiveKitMeta;
using cohavora::call::CallSessionMeta;
using cohavora::call::CallStreamEventKind;
using cohavora::call::CallTransitionResult;
using cohavora::catalog::MeetingCatalogCoordinator;
using cohavora::catalog::RefreshBeginResult;
using cohavora::catalog::RefreshCompleteResult;
using cohavora::catalog::WriteBeginResult;
using cohavora::catalog::WriteCompleteResult;
using cohavora::presence::PresenceWatchCoordinator;
using cohavora::presence::ViewportSource;
using cohavora::presence::WatchDispatchPlan;

struct CallInviteJniSession {
    std::mutex mutex;
    CallInviteCoordinator coordinator;
};

struct MeetingCatalogJniSession {
    std::mutex mutex;
    MeetingCatalogCoordinator coordinator;
};

struct PresenceWatchJniSession {
    std::mutex mutex;
    PresenceWatchCoordinator coordinator;
};

CallInviteJniSession* CallFromHandle(jlong handle) {
    return handle != 0 ? reinterpret_cast<CallInviteJniSession*>(handle) : nullptr;
}

MeetingCatalogJniSession* CatalogFromHandle(jlong handle) {
    return handle != 0 ? reinterpret_cast<MeetingCatalogJniSession*>(handle) : nullptr;
}

PresenceWatchJniSession* WatchFromHandle(jlong handle) {
    return handle != 0 ? reinterpret_cast<PresenceWatchJniSession*>(handle) : nullptr;
}

jobjectArray PackCallTransition(JNIEnv* env, const CallTransitionResult& r) {
    if (!env) return nullptr;
    jclass objCls = env->FindClass("java/lang/Object");
    if (!objCls || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return nullptr;
    }
    jobjectArray envelope = env->NewObjectArray(6, objCls, nullptr);
    env->DeleteLocalRef(objCls);
    if (!envelope || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return nullptr;
    }

    std::uint64_t flags = 0;
    if (r.accepted) flags |= (1ull << 0);
    if (r.ignored_stale) flags |= (1ull << 1);
    if (r.buffered) flags |= (1ull << 2);
    if (r.state_changed) flags |= (1ull << 3);
    if (r.start_ringtone) flags |= (1ull << 4);
    if (r.stop_ringtone) flags |= (1ull << 5);
    if (r.start_ringback) flags |= (1ull << 6);
    if (r.stop_ringback) flags |= (1ull << 7);
    if (r.arm_timeout) flags |= (1ull << 8);
    if (r.disarm_timeout) flags |= (1ull << 9);
    if (r.emit_incoming) flags |= (1ull << 10);
    if (r.emit_silent_missed) flags |= (1ull << 11);
    if (r.emit_accepted_handoff) flags |= (1ull << 12);
    if (r.matched_outgoing) flags |= (1ull << 13);
    if (r.matched_incoming) flags |= (1ull << 14);
    if (r.emit_ended) flags |= (1ull << 15);
    if (r.acquire_entry_reservation) flags |= (1ull << 16);
    if (r.release_entry_reservation) flags |= (1ull << 17);

    constexpr jsize kScalarLen = 7;
    const jlong scalars[kScalarLen] = {
        static_cast<jlong>(flags),
        static_cast<jlong>(r.phase),
        static_cast<jlong>(r.auth_generation),
        static_cast<jlong>(r.call_generation),
        static_cast<jlong>(r.stale_event_count),
        static_cast<jlong>(r.timeout_ms),
        static_cast<jlong>(r.terminal_reason),
    };
    jlongArray scalarArr = env->NewLongArray(kScalarLen);
    if (!scalarArr || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        env->DeleteLocalRef(envelope);
        return nullptr;
    }
    env->SetLongArrayRegion(scalarArr, 0, kScalarLen, scalars);
    if (!env->ExceptionCheck()) {
        env->SetObjectArrayElement(envelope, 0, scalarArr);
    }
    env->DeleteLocalRef(scalarArr);
    if (env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        env->DeleteLocalRef(envelope);
        return nullptr;
    }

    auto setStr = [&](jsize idx, const std::string& val) -> bool {
        if (val.empty()) return true;
        jstring s = SafeNewStringUtf(env, val);
        if (!s || env->ExceptionCheck()) {
            if (s) env->DeleteLocalRef(s);
            ClearPendingJavaException(env);
            return false;
        }
        env->SetObjectArrayElement(envelope, idx, s);
        env->DeleteLocalRef(s);
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return false;
        }
        return true;
    };
    if (!setStr(1, r.send_cancel_call_id) ||
        !setStr(2, r.send_reject_call_id) ||
        !setStr(3, r.send_reject_reason) ||
        !setStr(4, r.notice_code) ||
        !setStr(5, r.session ? r.session->call_id : std::string{})) {
        env->DeleteLocalRef(envelope);
        return nullptr;
    }
    return envelope;
}

jobjectArray PackWatchPlan(JNIEnv* env, const WatchDispatchPlan& plan) {
    if (!env || !plan.should_send) return nullptr;
    jclass objCls = env->FindClass("java/lang/Object");
    if (!objCls || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return nullptr;
    }
    jobjectArray out = env->NewObjectArray(2, objCls, nullptr);
    env->DeleteLocalRef(objCls);
    if (!out || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return nullptr;
    }
    jobjectArray fixedArr = StdVectorToJStringArray(env, plan.fixed_ids);
    jobjectArray viewArr = fixedArr ? StdVectorToJStringArray(env, plan.viewport_ids) : nullptr;
    if (!fixedArr || !viewArr) {
        if (fixedArr) env->DeleteLocalRef(fixedArr);
        if (viewArr) env->DeleteLocalRef(viewArr);
        env->DeleteLocalRef(out);
        return nullptr;
    }
    env->SetObjectArrayElement(out, 0, fixedArr);
    env->DeleteLocalRef(fixedArr);
    bool ok = !env->ExceptionCheck();
    if (ok) {
        env->SetObjectArrayElement(out, 1, viewArr);
        ok = !env->ExceptionCheck();
    }
    env->DeleteLocalRef(viewArr);
    if (!ok) {
        ClearPendingJavaException(env);
        env->DeleteLocalRef(out);
        return nullptr;
    }
    return out;
}

jlongArray PackRefreshBegin(JNIEnv* env, const RefreshBeginResult& res) {
    if (!env) return nullptr;
    jlongArray out = env->NewLongArray(3);
    if (!out || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return nullptr;
    }
    const jlong buf[3] = {
        res.accepted ? 1LL : 0LL,
        res.ignored_stale ? 1LL : 0LL,
        static_cast<jlong>(res.generation),
    };
    env->SetLongArrayRegion(out, 0, 3, buf);
    if (env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        env->DeleteLocalRef(out);
        return nullptr;
    }
    return out;
}

jlongArray PackRefreshComplete(JNIEnv* env, const RefreshCompleteResult& res) {
    if (!env) return nullptr;
    jlongArray out = env->NewLongArray(6);
    if (!out || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return nullptr;
    }
    const jlong buf[6] = {
        res.accepted ? 1LL : 0LL,
        res.commit_snapshot ? 1LL : 0LL,
        res.deferred_due_to_write ? 1LL : 0LL,
        res.ignored_stale ? 1LL : 0LL,
        res.clear_loading ? 1LL : 0LL,
        res.pending_refresh ? 1LL : 0LL,
    };
    env->SetLongArrayRegion(out, 0, 6, buf);
    if (env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        env->DeleteLocalRef(out);
        return nullptr;
    }
    return out;
}

} // namespace

extern "C" {

// === CallInviteNative ===

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeCreate(JNIEnv* env, jclass) {
    return JniBoundary<jlong>(env, 0, [&]() -> jlong {
        return reinterpret_cast<jlong>(new CallInviteJniSession());
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeDestroy(JNIEnv* env, jclass, jlong handle) {
    JniBoundaryVoid(env, [&]() {
        delete CallFromHandle(handle);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeSetAuthGeneration(
    JNIEnv* env, jclass, jlong handle, jlong authGen) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = CallFromHandle(handle);
        if (!c) return nullptr;
        CallTransitionResult res;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            res = c->coordinator.SetAuthGeneration(static_cast<std::uint64_t>(authGen));
        }
        return PackCallTransition(env, res);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeBeginOutgoing(
    JNIEnv* env, jclass, jlong handle, jlong authGen,
    jstring callerId, jstring calleeId, jboolean localInMeeting) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = CallFromHandle(handle);
        if (!c) return nullptr;
        const auto caller = JStringToUtf8(env, callerId);
        const auto callee = JStringToUtf8(env, calleeId);
        CallTransitionResult res;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            res = c->coordinator.BeginOutgoing(
                static_cast<std::uint64_t>(authGen),
                caller,
                callee,
                localInMeeting == JNI_TRUE);
        }
        return PackCallTransition(env, res);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeOnOutgoingStarted(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jlong callGen,
    jboolean ok, jstring callId, jstring meetingId, jstring callerId,
    jstring calleeId, jstring mediaType, jboolean e2eeRequired,
    jlong expiresAtMs, jint timeoutSec, jlong nowMs, jstring errorCode) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = CallFromHandle(handle);
        if (!c) return nullptr;
        CallSessionMeta meta;
        meta.call_id = JStringToUtf8(env, callId);
        meta.meeting_id = JStringToUtf8(env, meetingId);
        meta.caller_user_id = JStringToUtf8(env, callerId);
        meta.callee_user_id = JStringToUtf8(env, calleeId);
        meta.media_type = JStringToUtf8(env, mediaType);
        meta.e2ee_required = (e2eeRequired == JNI_TRUE);
        meta.expires_at_ms = static_cast<std::int64_t>(expiresAtMs);
        meta.timeout_sec = static_cast<std::int32_t>(timeoutSec);
        const auto err = JStringToUtf8(env, errorCode);
        CallTransitionResult res;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            res = c->coordinator.OnOutgoingStarted(
                static_cast<std::uint64_t>(authGen),
                static_cast<std::uint64_t>(callGen),
                ok == JNI_TRUE,
                std::move(meta),
                static_cast<std::int64_t>(nowMs),
                err);
        }
        return PackCallTransition(env, res);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeBeginCancelOutgoing(
    JNIEnv* env, jclass, jlong handle, jlong authGen) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = CallFromHandle(handle);
        if (!c) return nullptr;
        CallTransitionResult res;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            res = c->coordinator.BeginCancelOutgoing(static_cast<std::uint64_t>(authGen));
        }
        return PackCallTransition(env, res);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeOnCancelOutgoingFinished(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jlong callGen,
    jboolean ok, jstring errorCode) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = CallFromHandle(handle);
        if (!c) return nullptr;
        const auto err = JStringToUtf8(env, errorCode);
        CallTransitionResult res;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            res = c->coordinator.OnCancelOutgoingFinished(
                static_cast<std::uint64_t>(authGen),
                static_cast<std::uint64_t>(callGen),
                ok == JNI_TRUE,
                err);
        }
        return PackCallTransition(env, res);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeOnOutgoingTimeout(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jlong callGen) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = CallFromHandle(handle);
        if (!c) return nullptr;
        CallTransitionResult res;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            res = c->coordinator.OnOutgoingTimeout(
                static_cast<std::uint64_t>(authGen),
                static_cast<std::uint64_t>(callGen));
        }
        return PackCallTransition(env, res);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeBeginAcceptIncoming(
    JNIEnv* env, jclass, jlong handle, jlong authGen) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = CallFromHandle(handle);
        if (!c) return nullptr;
        CallTransitionResult res;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            res = c->coordinator.BeginAcceptIncoming(static_cast<std::uint64_t>(authGen));
        }
        return PackCallTransition(env, res);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeOnIncomingAccepted(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jlong callGen,
    jboolean ok, jstring callId, jstring meetingId, jstring callerId,
    jstring calleeId, jstring lkUrl, jstring lkToken, jstring errorCode) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = CallFromHandle(handle);
        if (!c) return nullptr;
        CallSessionMeta meta;
        meta.call_id = JStringToUtf8(env, callId);
        meta.meeting_id = JStringToUtf8(env, meetingId);
        meta.caller_user_id = JStringToUtf8(env, callerId);
        meta.callee_user_id = JStringToUtf8(env, calleeId);
        CallLiveKitMeta lk;
        lk.url = JStringToUtf8(env, lkUrl);
        lk.token = JStringToUtf8(env, lkToken);
        lk.meeting_id = meta.meeting_id;
        const auto err = JStringToUtf8(env, errorCode);
        CallTransitionResult res;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            res = c->coordinator.OnIncomingAccepted(
                static_cast<std::uint64_t>(authGen),
                static_cast<std::uint64_t>(callGen),
                ok == JNI_TRUE,
                std::move(meta),
                std::move(lk),
                err);
        }
        return PackCallTransition(env, res);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeRejectIncoming(
    JNIEnv* env, jclass, jlong handle, jlong authGen) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = CallFromHandle(handle);
        if (!c) return nullptr;
        CallTransitionResult res;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            res = c->coordinator.RejectIncoming(static_cast<std::uint64_t>(authGen));
        }
        return PackCallTransition(env, res);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeOnIncomingTimeout(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jlong callGen) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = CallFromHandle(handle);
        if (!c) return nullptr;
        CallTransitionResult res;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            res = c->coordinator.OnIncomingTimeout(
                static_cast<std::uint64_t>(authGen),
                static_cast<std::uint64_t>(callGen));
        }
        return PackCallTransition(env, res);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeApplyStreamEvent(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jint kind,
    jstring callId, jstring meetingId, jstring callerId, jstring calleeId,
    jstring stateStr, jlong expiresAtMs, jint timeoutSec,
    jstring lkUrl, jstring lkToken, jlong nowMs, jboolean localInMeeting) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = CallFromHandle(handle);
        if (!c) return nullptr;
        CallSessionMeta meta;
        meta.call_id = JStringToUtf8(env, callId);
        meta.meeting_id = JStringToUtf8(env, meetingId);
        meta.caller_user_id = JStringToUtf8(env, callerId);
        meta.callee_user_id = JStringToUtf8(env, calleeId);
        meta.state = JStringToUtf8(env, stateStr);
        meta.expires_at_ms = static_cast<std::int64_t>(expiresAtMs);
        meta.timeout_sec = static_cast<std::int32_t>(timeoutSec);
        CallLiveKitMeta lk;
        lk.url = JStringToUtf8(env, lkUrl);
        lk.token = JStringToUtf8(env, lkToken);
        lk.meeting_id = meta.meeting_id;
        CallTransitionResult res;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            res = c->coordinator.ApplyStreamEvent(
                static_cast<std::uint64_t>(authGen),
                static_cast<CallStreamEventKind>(kind),
                std::move(meta),
                std::move(lk),
                static_cast<std::int64_t>(nowMs),
                localInMeeting == JNI_TRUE);
        }
        return PackCallTransition(env, res);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeCompleteMeetingHandoff(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jlong callGen) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = CallFromHandle(handle);
        if (!c) return nullptr;
        CallTransitionResult res;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            res = c->coordinator.CompleteMeetingHandoff(
                static_cast<std::uint64_t>(authGen),
                static_cast<std::uint64_t>(callGen));
        }
        return PackCallTransition(env, res);
    });
}

// === MeetingCatalogNative ===

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_MeetingCatalogNative_nativeCreate(JNIEnv* env, jclass) {
    return JniBoundary<jlong>(env, 0, [&]() -> jlong {
        return reinterpret_cast<jlong>(new MeetingCatalogJniSession());
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_MeetingCatalogNative_nativeDestroy(JNIEnv* env, jclass, jlong handle) {
    JniBoundaryVoid(env, [&]() {
        delete CatalogFromHandle(handle);
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_MeetingCatalogNative_nativeResetForAuthGeneration(
    JNIEnv* env, jclass, jlong handle, jlong authGen) {
    JniBoundaryVoid(env, [&]() {
        if (auto* c = CatalogFromHandle(handle)) {
            std::lock_guard<std::mutex> lock(c->mutex);
            c->coordinator.ResetForAuthGeneration(static_cast<std::uint64_t>(authGen));
        }
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MeetingCatalogNative_nativeBeginUpcomingRefresh(
    JNIEnv* env, jclass, jlong handle, jlong authGen) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* c = CatalogFromHandle(handle);
        if (!c) return nullptr;
        RefreshBeginResult res;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            res = c->coordinator.BeginUpcomingRefresh(static_cast<std::uint64_t>(authGen));
        }
        return PackRefreshBegin(env, res);
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MeetingCatalogNative_nativeCompleteUpcomingRefresh(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jlong listGen, jboolean ok) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* c = CatalogFromHandle(handle);
        if (!c) return nullptr;
        RefreshCompleteResult res;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            res = c->coordinator.CompleteUpcomingRefresh(
                static_cast<std::uint64_t>(authGen),
                static_cast<std::uint64_t>(listGen),
                ok == JNI_TRUE);
        }
        return PackRefreshComplete(env, res);
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MeetingCatalogNative_nativeBeginHistoryRefresh(
    JNIEnv* env, jclass, jlong handle, jlong authGen) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* c = CatalogFromHandle(handle);
        if (!c) return nullptr;
        RefreshBeginResult res;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            res = c->coordinator.BeginHistoryRefresh(static_cast<std::uint64_t>(authGen));
        }
        return PackRefreshBegin(env, res);
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MeetingCatalogNative_nativeCompleteHistoryRefresh(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jlong listGen, jboolean ok) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* c = CatalogFromHandle(handle);
        if (!c) return nullptr;
        RefreshCompleteResult res;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            res = c->coordinator.CompleteHistoryRefresh(
                static_cast<std::uint64_t>(authGen),
                static_cast<std::uint64_t>(listGen),
                ok == JNI_TRUE);
        }
        return PackRefreshComplete(env, res);
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MeetingCatalogNative_nativeBeginDetailRefresh(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jstring meetingId) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* c = CatalogFromHandle(handle);
        if (!c) return nullptr;
        const auto id = JStringToUtf8(env, meetingId);
        RefreshBeginResult res;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            res = c->coordinator.BeginDetailRefresh(
                static_cast<std::uint64_t>(authGen),
                id);
        }
        return PackRefreshBegin(env, res);
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MeetingCatalogNative_nativeCompleteDetailRefresh(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jstring meetingId, jlong detailGen, jboolean ok) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* c = CatalogFromHandle(handle);
        if (!c) return nullptr;
        const auto id = JStringToUtf8(env, meetingId);
        RefreshCompleteResult res;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            res = c->coordinator.CompleteDetailRefresh(
                static_cast<std::uint64_t>(authGen),
                id,
                static_cast<std::uint64_t>(detailGen),
                ok == JNI_TRUE);
        }
        return PackRefreshComplete(env, res);
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MeetingCatalogNative_nativeBeginWriteOperation(
    JNIEnv* env, jclass, jlong handle, jlong authGen) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* c = CatalogFromHandle(handle);
        if (!c) return nullptr;
        WriteBeginResult res;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            res = c->coordinator.BeginWriteOperation(static_cast<std::uint64_t>(authGen));
        }
        jlongArray out = env->NewLongArray(3);
        if (!out || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return nullptr;
        }
        const jlong buf[3] = {
            res.accepted ? 1LL : 0LL,
            res.ignored_stale ? 1LL : 0LL,
            static_cast<jlong>(res.write_id),
        };
        env->SetLongArrayRegion(out, 0, 3, buf);
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            env->DeleteLocalRef(out);
            return nullptr;
        }
        return out;
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MeetingCatalogNative_nativeCompleteWriteOperation(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jlong writeId,
    jboolean ok, jboolean alsoRefreshHistory) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* c = CatalogFromHandle(handle);
        if (!c) return nullptr;
        WriteCompleteResult res;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            res = c->coordinator.CompleteWriteOperation(
                static_cast<std::uint64_t>(authGen),
                static_cast<std::uint64_t>(writeId),
                ok == JNI_TRUE,
                alsoRefreshHistory == JNI_TRUE);
        }
        jlongArray out = env->NewLongArray(4);
        if (!out || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return nullptr;
        }
        const jlong buf[4] = {
            res.accepted ? 1LL : 0LL,
            res.ignored_stale ? 1LL : 0LL,
            res.should_refresh_upcoming ? 1LL : 0LL,
            res.should_refresh_history ? 1LL : 0LL,
        };
        env->SetLongArrayRegion(out, 0, 4, buf);
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            env->DeleteLocalRef(out);
            return nullptr;
        }
        return out;
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_MeetingCatalogNative_nativeSetActiveMeeting(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jstring meetingId, jstring meetingCode) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        auto* c = CatalogFromHandle(handle);
        if (!c) return JNI_FALSE;
        const auto id = JStringToUtf8(env, meetingId);
        const auto code = JStringToUtf8(env, meetingCode);
        std::lock_guard<std::mutex> lock(c->mutex);
        return c->coordinator.SetActiveMeeting(
            static_cast<std::uint64_t>(authGen),
            id,
            code) ? JNI_TRUE : JNI_FALSE;
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_MeetingCatalogNative_nativeMatchesActiveMeeting(
    JNIEnv* env, jclass,
    jstring sessionActiveId, jstring sessionActiveCode,
    jstring engineActiveId, jstring engineActiveCode,
    jstring candidateId, jstring candidateCode) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        return cohavora::catalog::MatchesActiveMeeting(
            JStringToUtf8(env, sessionActiveId),
            JStringToUtf8(env, sessionActiveCode),
            JStringToUtf8(env, engineActiveId),
            JStringToUtf8(env, engineActiveCode),
            JStringToUtf8(env, candidateId),
            JStringToUtf8(env, candidateCode)) ? JNI_TRUE : JNI_FALSE;
    });
}

// === PresenceWatchNative ===

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_PresenceWatchNative_nativeCreate(JNIEnv* env, jclass) {
    return JniBoundary<jlong>(env, 0, [&]() -> jlong {
        return reinterpret_cast<jlong>(new PresenceWatchJniSession());
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_PresenceWatchNative_nativeDestroy(JNIEnv* env, jclass, jlong handle) {
    JniBoundaryVoid(env, [&]() {
        delete WatchFromHandle(handle);
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_PresenceWatchNative_nativeReset(JNIEnv* env, jclass, jlong handle, jlong authGen) {
    JniBoundaryVoid(env, [&]() {
        if (auto* c = WatchFromHandle(handle)) {
            std::lock_guard<std::mutex> lock(c->mutex);
            c->coordinator.Reset(static_cast<std::uint64_t>(authGen));
        }
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_PresenceWatchNative_nativeSetFixedIds(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jobjectArray ids, jboolean streamConnected) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = WatchFromHandle(handle);
        if (!c) return nullptr;
        auto fixedIds = JStringArrayToVector(env, ids);
        WatchDispatchPlan plan;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            plan = c->coordinator.SetFixedIds(
                static_cast<std::uint64_t>(authGen),
                std::move(fixedIds),
                streamConnected == JNI_TRUE);
        }
        return PackWatchPlan(env, plan);
    });
}

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_PresenceWatchNative_nativeSetViewportIds(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jint source, jobjectArray ids, jlong nowMs) {
    return JniBoundary<jlong>(env, -1, [&]() -> jlong {
        auto* c = WatchFromHandle(handle);
        if (!c) return -1;
        auto viewportIds = JStringArrayToVector(env, ids);
        std::lock_guard<std::mutex> lock(c->mutex);
        return static_cast<jlong>(c->coordinator.SetViewportIds(
            static_cast<std::uint64_t>(authGen),
            static_cast<ViewportSource>(source),
            std::move(viewportIds),
            static_cast<std::int64_t>(nowMs)));
    });
}

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_PresenceWatchNative_nativeClearViewportSource(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jint source, jlong nowMs) {
    return JniBoundary<jlong>(env, -1, [&]() -> jlong {
        auto* c = WatchFromHandle(handle);
        if (!c) return -1;
        std::lock_guard<std::mutex> lock(c->mutex);
        return static_cast<jlong>(c->coordinator.ClearViewportSource(
            static_cast<std::uint64_t>(authGen),
            static_cast<ViewportSource>(source),
            static_cast<std::int64_t>(nowMs)));
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_PresenceWatchNative_nativeFlushIfDue(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jlong nowMs, jboolean streamConnected, jboolean force) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = WatchFromHandle(handle);
        if (!c) return nullptr;
        WatchDispatchPlan plan;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            plan = c->coordinator.FlushIfDue(
                static_cast<std::uint64_t>(authGen),
                static_cast<std::int64_t>(nowMs),
                streamConnected == JNI_TRUE,
                force == JNI_TRUE);
        }
        return PackWatchPlan(env, plan);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_PresenceWatchNative_nativeOnStreamConnected(
    JNIEnv* env, jclass, jlong handle, jlong authGen) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = WatchFromHandle(handle);
        if (!c) return nullptr;
        WatchDispatchPlan plan;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            plan = c->coordinator.OnStreamConnected(static_cast<std::uint64_t>(authGen));
        }
        return PackWatchPlan(env, plan);
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_PresenceWatchNative_nativeOnStreamDisconnected(
    JNIEnv* env, jclass, jlong handle, jlong authGen) {
    JniBoundaryVoid(env, [&]() {
        if (auto* c = WatchFromHandle(handle)) {
            std::lock_guard<std::mutex> lock(c->mutex);
            c->coordinator.OnStreamDisconnected(static_cast<std::uint64_t>(authGen));
        }
    });
}

} // extern "C"
