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

struct CallInviteJniSession {
    std::mutex mutex;
    cohavora_call_invite* handle = nullptr;

    CallInviteJniSession() : handle(cohavora_call_invite_create()) {}
    ~CallInviteJniSession() {
        if (handle) {
            cohavora_call_invite_destroy(handle);
        }
    }
};

struct MeetingCatalogJniSession {
    std::mutex mutex;
    cohavora_catalog* handle = nullptr;

    MeetingCatalogJniSession() : handle(cohavora_catalog_create()) {}
    ~MeetingCatalogJniSession() {
        if (handle) {
            cohavora_catalog_destroy(handle);
        }
    }
};

struct PresenceWatchJniSession {
    std::mutex mutex;
    cohavora_presence* handle = nullptr;

    PresenceWatchJniSession() : handle(cohavora_presence_create()) {}
    ~PresenceWatchJniSession() {
        if (handle) {
            cohavora_presence_destroy(handle);
        }
    }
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

struct CallTransitionCopy {
    bool visited = false;
    std::uint64_t flags = 0;
    int32_t phase = COHAVORA_CALL_PHASE_IDLE;
    std::uint64_t auth_generation = 0;
    std::uint64_t call_generation = 0;
    std::uint64_t stale_event_count = 0;
    int32_t timeout_ms = 0;
    int32_t terminal_reason = COHAVORA_CALL_TERM_NONE;
    std::string send_cancel_call_id;
    std::string send_reject_call_id;
    std::string send_reject_reason;
    std::string notice_code;
    std::string session_call_id;
};

void VisitCopyCallTransition(const cohavora_call_transition_view* r, void* user_data) {
    if (!r || !user_data) return;
    auto* out = static_cast<CallTransitionCopy*>(user_data);
    out->visited = true;
    std::uint64_t flags = 0;
    if (r->accepted) flags |= (1ull << 0);
    if (r->ignored_stale) flags |= (1ull << 1);
    if (r->buffered) flags |= (1ull << 2);
    if (r->state_changed) flags |= (1ull << 3);
    if (r->start_ringtone) flags |= (1ull << 4);
    if (r->stop_ringtone) flags |= (1ull << 5);
    if (r->start_ringback) flags |= (1ull << 6);
    if (r->stop_ringback) flags |= (1ull << 7);
    if (r->arm_timeout) flags |= (1ull << 8);
    if (r->disarm_timeout) flags |= (1ull << 9);
    if (r->emit_incoming) flags |= (1ull << 10);
    if (r->emit_silent_missed) flags |= (1ull << 11);
    if (r->emit_accepted_handoff) flags |= (1ull << 12);
    if (r->matched_outgoing) flags |= (1ull << 13);
    if (r->matched_incoming) flags |= (1ull << 14);
    if (r->emit_ended) flags |= (1ull << 15);
    if (r->acquire_entry_reservation) flags |= (1ull << 16);
    if (r->release_entry_reservation) flags |= (1ull << 17);
    out->flags = flags;
    out->phase = r->phase;
    out->auth_generation = r->auth_generation;
    out->call_generation = r->call_generation;
    out->stale_event_count = r->stale_event_count;
    out->timeout_ms = r->timeout_ms;
    out->terminal_reason = r->terminal_reason;
    out->send_cancel_call_id = r->send_cancel_call_id ? r->send_cancel_call_id : "";
    out->send_reject_call_id = r->send_reject_call_id ? r->send_reject_call_id : "";
    out->send_reject_reason = r->send_reject_reason ? r->send_reject_reason : "";
    out->notice_code = r->notice_code ? r->notice_code : "";
    out->session_call_id = (r->has_session && r->session.call_id) ? r->session.call_id : "";
}

jobjectArray PackCallTransition(JNIEnv* env, const CallTransitionCopy& r) {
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

    constexpr jsize kScalarLen = 7;
    const jlong scalars[kScalarLen] = {
        static_cast<jlong>(r.flags),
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
        !setStr(5, r.session_call_id)) {
        env->DeleteLocalRef(envelope);
        return nullptr;
    }
    return envelope;
}

struct WatchPlanCopy {
    bool should_send = false;
    std::vector<std::string> fixed_ids;
    std::vector<std::string> viewport_ids;
};

void VisitCopyWatchPlan(
    uint8_t should_send,
    const char* const* fixed_ids,
    size_t fixed_count,
    const char* const* viewport_ids,
    size_t viewport_count,
    void* user_data) {
    if (!user_data) return;
    auto* plan = static_cast<WatchPlanCopy*>(user_data);
    plan->should_send = (should_send != 0);
    plan->fixed_ids.clear();
    plan->viewport_ids.clear();
    if (!plan->should_send) return;
    plan->fixed_ids.reserve(fixed_count);
    for (size_t i = 0; i < fixed_count; ++i) {
        plan->fixed_ids.emplace_back(fixed_ids && fixed_ids[i] ? fixed_ids[i] : "");
    }
    plan->viewport_ids.reserve(viewport_count);
    for (size_t i = 0; i < viewport_count; ++i) {
        plan->viewport_ids.emplace_back(viewport_ids && viewport_ids[i] ? viewport_ids[i] : "");
    }
}

jobjectArray PackWatchPlan(JNIEnv* env, const WatchPlanCopy& plan) {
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

jlongArray PackRefreshBegin(JNIEnv* env, const cohavora_catalog_refresh_begin_result& res) {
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

jlongArray PackRefreshComplete(JNIEnv* env, const cohavora_catalog_refresh_complete_result& res) {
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

std::vector<const char*> ToCStringPointers(const std::vector<std::string>& items) {
    std::vector<const char*> ptrs;
    ptrs.reserve(items.size());
    for (const auto& s : items) {
        ptrs.push_back(s.c_str());
    }
    return ptrs;
}

} // namespace

extern "C" {

// === CallInviteNative ===

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeCreate(JNIEnv* env, jclass) {
    return JniBoundary<jlong>(env, 0, [&]() -> jlong {
        auto* sess = new CallInviteJniSession();
        if (!sess->handle) {
            delete sess;
            return 0;
        }
        return reinterpret_cast<jlong>(sess);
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
        CallTransitionCopy res;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            st = cohavora_call_invite_set_auth_generation(
                c->handle, static_cast<std::uint64_t>(authGen), &VisitCopyCallTransition, &res);
        }
        if (st != COHAVORA_BIZ_STATUS_OK || !res.visited) return nullptr;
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
        CallTransitionCopy res;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            st = cohavora_call_invite_begin_outgoing(
                c->handle,
                static_cast<std::uint64_t>(authGen),
                caller.c_str(),
                callee.c_str(),
                localInMeeting == JNI_TRUE ? 1 : 0,
                &VisitCopyCallTransition,
                &res);
        }
        if (st != COHAVORA_BIZ_STATUS_OK || !res.visited) return nullptr;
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
        const std::string call_id = JStringToUtf8(env, callId);
        const std::string meeting_id = JStringToUtf8(env, meetingId);
        const std::string caller_id = JStringToUtf8(env, callerId);
        const std::string callee_id = JStringToUtf8(env, calleeId);
        const std::string media_type = JStringToUtf8(env, mediaType);
        const std::string err = JStringToUtf8(env, errorCode);

        cohavora_call_session_meta meta{};
        meta.struct_size = sizeof(meta);
        meta.call_id = call_id.c_str();
        meta.meeting_id = meeting_id.c_str();
        meta.caller_user_id = caller_id.c_str();
        meta.callee_user_id = callee_id.c_str();
        meta.media_type = media_type.c_str();
        meta.e2ee_required = (e2eeRequired == JNI_TRUE) ? 1 : 0;
        meta.expires_at_ms = static_cast<std::int64_t>(expiresAtMs);
        meta.timeout_sec = static_cast<std::int32_t>(timeoutSec);

        CallTransitionCopy res;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            st = cohavora_call_invite_on_outgoing_started(
                c->handle,
                static_cast<std::uint64_t>(authGen),
                static_cast<std::uint64_t>(callGen),
                ok == JNI_TRUE ? 1 : 0,
                &meta,
                static_cast<std::int64_t>(nowMs),
                err.c_str(),
                &VisitCopyCallTransition,
                &res);
        }
        if (st != COHAVORA_BIZ_STATUS_OK || !res.visited) return nullptr;
        return PackCallTransition(env, res);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeBeginCancelOutgoing(
    JNIEnv* env, jclass, jlong handle, jlong authGen) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = CallFromHandle(handle);
        if (!c) return nullptr;
        CallTransitionCopy res;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            st = cohavora_call_invite_begin_cancel_outgoing(
                c->handle, static_cast<std::uint64_t>(authGen), &VisitCopyCallTransition, &res);
        }
        if (st != COHAVORA_BIZ_STATUS_OK || !res.visited) return nullptr;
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
        CallTransitionCopy res;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            st = cohavora_call_invite_on_cancel_outgoing_finished(
                c->handle,
                static_cast<std::uint64_t>(authGen),
                static_cast<std::uint64_t>(callGen),
                ok == JNI_TRUE ? 1 : 0,
                err.c_str(),
                &VisitCopyCallTransition,
                &res);
        }
        if (st != COHAVORA_BIZ_STATUS_OK || !res.visited) return nullptr;
        return PackCallTransition(env, res);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeOnOutgoingTimeout(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jlong callGen) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = CallFromHandle(handle);
        if (!c) return nullptr;
        CallTransitionCopy res;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            st = cohavora_call_invite_on_outgoing_timeout(
                c->handle,
                static_cast<std::uint64_t>(authGen),
                static_cast<std::uint64_t>(callGen),
                &VisitCopyCallTransition,
                &res);
        }
        if (st != COHAVORA_BIZ_STATUS_OK || !res.visited) return nullptr;
        return PackCallTransition(env, res);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeBeginAcceptIncoming(
    JNIEnv* env, jclass, jlong handle, jlong authGen) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = CallFromHandle(handle);
        if (!c) return nullptr;
        CallTransitionCopy res;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            st = cohavora_call_invite_begin_accept_incoming(
                c->handle, static_cast<std::uint64_t>(authGen), &VisitCopyCallTransition, &res);
        }
        if (st != COHAVORA_BIZ_STATUS_OK || !res.visited) return nullptr;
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
        const std::string call_id = JStringToUtf8(env, callId);
        const std::string meeting_id = JStringToUtf8(env, meetingId);
        const std::string caller_id = JStringToUtf8(env, callerId);
        const std::string callee_id = JStringToUtf8(env, calleeId);
        const std::string lk_url = JStringToUtf8(env, lkUrl);
        const std::string lk_token = JStringToUtf8(env, lkToken);
        const std::string err = JStringToUtf8(env, errorCode);

        cohavora_call_session_meta meta{};
        meta.struct_size = sizeof(meta);
        meta.call_id = call_id.c_str();
        meta.meeting_id = meeting_id.c_str();
        meta.caller_user_id = caller_id.c_str();
        meta.callee_user_id = callee_id.c_str();

        cohavora_call_livekit_meta lk{};
        lk.struct_size = sizeof(lk);
        lk.url = lk_url.c_str();
        lk.token = lk_token.c_str();
        lk.meeting_id = meeting_id.c_str();

        CallTransitionCopy res;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            st = cohavora_call_invite_on_incoming_accepted(
                c->handle,
                static_cast<std::uint64_t>(authGen),
                static_cast<std::uint64_t>(callGen),
                ok == JNI_TRUE ? 1 : 0,
                &meta,
                &lk,
                err.c_str(),
                &VisitCopyCallTransition,
                &res);
        }
        if (st != COHAVORA_BIZ_STATUS_OK || !res.visited) return nullptr;
        return PackCallTransition(env, res);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeRejectIncoming(
    JNIEnv* env, jclass, jlong handle, jlong authGen) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = CallFromHandle(handle);
        if (!c) return nullptr;
        CallTransitionCopy res;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            st = cohavora_call_invite_reject_incoming(
                c->handle, static_cast<std::uint64_t>(authGen), &VisitCopyCallTransition, &res);
        }
        if (st != COHAVORA_BIZ_STATUS_OK || !res.visited) return nullptr;
        return PackCallTransition(env, res);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeOnIncomingTimeout(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jlong callGen) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = CallFromHandle(handle);
        if (!c) return nullptr;
        CallTransitionCopy res;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            st = cohavora_call_invite_on_incoming_timeout(
                c->handle,
                static_cast<std::uint64_t>(authGen),
                static_cast<std::uint64_t>(callGen),
                &VisitCopyCallTransition,
                &res);
        }
        if (st != COHAVORA_BIZ_STATUS_OK || !res.visited) return nullptr;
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
        const std::string call_id = JStringToUtf8(env, callId);
        const std::string meeting_id = JStringToUtf8(env, meetingId);
        const std::string caller_id = JStringToUtf8(env, callerId);
        const std::string callee_id = JStringToUtf8(env, calleeId);
        const std::string state_str = JStringToUtf8(env, stateStr);
        const std::string lk_url = JStringToUtf8(env, lkUrl);
        const std::string lk_token = JStringToUtf8(env, lkToken);

        cohavora_call_session_meta meta{};
        meta.struct_size = sizeof(meta);
        meta.call_id = call_id.c_str();
        meta.meeting_id = meeting_id.c_str();
        meta.caller_user_id = caller_id.c_str();
        meta.callee_user_id = callee_id.c_str();
        meta.state = state_str.c_str();
        meta.expires_at_ms = static_cast<std::int64_t>(expiresAtMs);
        meta.timeout_sec = static_cast<std::int32_t>(timeoutSec);

        cohavora_call_livekit_meta lk{};
        lk.struct_size = sizeof(lk);
        lk.url = lk_url.c_str();
        lk.token = lk_token.c_str();
        lk.meeting_id = meeting_id.c_str();

        CallTransitionCopy res;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            st = cohavora_call_invite_apply_stream_event(
                c->handle,
                static_cast<std::uint64_t>(authGen),
                static_cast<int32_t>(kind),
                &meta,
                &lk,
                static_cast<std::int64_t>(nowMs),
                localInMeeting == JNI_TRUE ? 1 : 0,
                &VisitCopyCallTransition,
                &res);
        }
        if (st != COHAVORA_BIZ_STATUS_OK || !res.visited) return nullptr;
        return PackCallTransition(env, res);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_CallInviteNative_nativeCompleteMeetingHandoff(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jlong callGen) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = CallFromHandle(handle);
        if (!c) return nullptr;
        CallTransitionCopy res;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            st = cohavora_call_invite_complete_meeting_handoff(
                c->handle,
                static_cast<std::uint64_t>(authGen),
                static_cast<std::uint64_t>(callGen),
                &VisitCopyCallTransition,
                &res);
        }
        if (st != COHAVORA_BIZ_STATUS_OK || !res.visited) return nullptr;
        return PackCallTransition(env, res);
    });
}

// === MeetingCatalogNative ===

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_MeetingCatalogNative_nativeCreate(JNIEnv* env, jclass) {
    return JniBoundary<jlong>(env, 0, [&]() -> jlong {
        auto* sess = new MeetingCatalogJniSession();
        if (!sess->handle) {
            delete sess;
            return 0;
        }
        return reinterpret_cast<jlong>(sess);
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
            cohavora_catalog_reset_for_auth_generation(c->handle, static_cast<std::uint64_t>(authGen));
        }
    });
}

JNIEXPORT jlongArray JNICALL
Java_com_cohavora_kernel_MeetingCatalogNative_nativeBeginUpcomingRefresh(
    JNIEnv* env, jclass, jlong handle, jlong authGen) {
    return JniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        auto* c = CatalogFromHandle(handle);
        if (!c) return nullptr;
        cohavora_catalog_refresh_begin_result res{};
        res.struct_size = sizeof(res);
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            if (cohavora_catalog_begin_upcoming_refresh(
                    c->handle, static_cast<std::uint64_t>(authGen), &res) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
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
        cohavora_catalog_refresh_complete_result res{};
        res.struct_size = sizeof(res);
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            if (cohavora_catalog_complete_upcoming_refresh(
                    c->handle,
                    static_cast<std::uint64_t>(authGen),
                    static_cast<std::uint64_t>(listGen),
                    ok == JNI_TRUE ? 1 : 0,
                    &res) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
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
        cohavora_catalog_refresh_begin_result res{};
        res.struct_size = sizeof(res);
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            if (cohavora_catalog_begin_history_refresh(
                    c->handle, static_cast<std::uint64_t>(authGen), &res) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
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
        cohavora_catalog_refresh_complete_result res{};
        res.struct_size = sizeof(res);
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            if (cohavora_catalog_complete_history_refresh(
                    c->handle,
                    static_cast<std::uint64_t>(authGen),
                    static_cast<std::uint64_t>(listGen),
                    ok == JNI_TRUE ? 1 : 0,
                    &res) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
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
        cohavora_catalog_refresh_begin_result res{};
        res.struct_size = sizeof(res);
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            if (cohavora_catalog_begin_detail_refresh(
                    c->handle, static_cast<std::uint64_t>(authGen), id.c_str(), &res) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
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
        cohavora_catalog_refresh_complete_result res{};
        res.struct_size = sizeof(res);
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            if (cohavora_catalog_complete_detail_refresh(
                    c->handle,
                    static_cast<std::uint64_t>(authGen),
                    id.c_str(),
                    static_cast<std::uint64_t>(detailGen),
                    ok == JNI_TRUE ? 1 : 0,
                    &res) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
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
        cohavora_catalog_write_begin_result res{};
        res.struct_size = sizeof(res);
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            if (cohavora_catalog_begin_write(
                    c->handle, static_cast<std::uint64_t>(authGen), &res) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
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
        cohavora_catalog_write_complete_result res{};
        res.struct_size = sizeof(res);
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            if (cohavora_catalog_complete_write(
                    c->handle,
                    static_cast<std::uint64_t>(authGen),
                    static_cast<std::uint64_t>(writeId),
                    ok == JNI_TRUE ? 1 : 0,
                    alsoRefreshHistory == JNI_TRUE ? 1 : 0,
                    &res) != COHAVORA_BIZ_STATUS_OK) {
                return nullptr;
            }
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
        return cohavora_catalog_set_active_meeting(
            c->handle, static_cast<std::uint64_t>(authGen), id.c_str(), code.c_str()) != 0
            ? JNI_TRUE : JNI_FALSE;
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_MeetingCatalogNative_nativeMatchesActiveMeeting(
    JNIEnv* env, jclass,
    jstring sessionActiveId, jstring sessionActiveCode,
    jstring engineActiveId, jstring engineActiveCode,
    jstring candidateId, jstring candidateCode) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        const auto sId = JStringToUtf8(env, sessionActiveId);
        const auto sCode = JStringToUtf8(env, sessionActiveCode);
        const auto eId = JStringToUtf8(env, engineActiveId);
        const auto eCode = JStringToUtf8(env, engineActiveCode);
        const auto cId = JStringToUtf8(env, candidateId);
        const auto cCode = JStringToUtf8(env, candidateCode);
        return cohavora_catalog_matches_active_meeting(
            sId.c_str(), sCode.c_str(), eId.c_str(), eCode.c_str(), cId.c_str(), cCode.c_str()) != 0
            ? JNI_TRUE : JNI_FALSE;
    });
}

// === PresenceWatchNative ===

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_PresenceWatchNative_nativeCreate(JNIEnv* env, jclass) {
    return JniBoundary<jlong>(env, 0, [&]() -> jlong {
        auto* sess = new PresenceWatchJniSession();
        if (!sess->handle) {
            delete sess;
            return 0;
        }
        return reinterpret_cast<jlong>(sess);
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
            cohavora_presence_reset(c->handle, static_cast<std::uint64_t>(authGen));
        }
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_PresenceWatchNative_nativeSetFixedIds(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jobjectArray ids, jboolean streamConnected) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = WatchFromHandle(handle);
        if (!c) return nullptr;
        const auto fixedIds = JStringArrayToVector(env, ids);
        const auto ptrs = ToCStringPointers(fixedIds);
        WatchPlanCopy plan;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            st = cohavora_presence_set_fixed_ids(
                c->handle,
                static_cast<std::uint64_t>(authGen),
                ptrs.empty() ? nullptr : ptrs.data(),
                ptrs.size(),
                streamConnected == JNI_TRUE ? 1 : 0,
                &VisitCopyWatchPlan,
                &plan);
        }
        if (st != COHAVORA_BIZ_STATUS_OK) return nullptr;
        return PackWatchPlan(env, plan);
    });
}

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_PresenceWatchNative_nativeSetViewportIds(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jint source, jobjectArray ids, jlong nowMs) {
    return JniBoundary<jlong>(env, -1, [&]() -> jlong {
        auto* c = WatchFromHandle(handle);
        if (!c) return -1;
        const auto viewportIds = JStringArrayToVector(env, ids);
        const auto ptrs = ToCStringPointers(viewportIds);
        std::lock_guard<std::mutex> lock(c->mutex);
        return static_cast<jlong>(cohavora_presence_set_viewport_ids(
            c->handle,
            static_cast<std::uint64_t>(authGen),
            static_cast<int32_t>(source),
            ptrs.empty() ? nullptr : ptrs.data(),
            ptrs.size(),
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
        return static_cast<jlong>(cohavora_presence_clear_viewport_source(
            c->handle,
            static_cast<std::uint64_t>(authGen),
            static_cast<int32_t>(source),
            static_cast<std::int64_t>(nowMs)));
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_PresenceWatchNative_nativeFlushIfDue(
    JNIEnv* env, jclass, jlong handle, jlong authGen, jlong nowMs, jboolean streamConnected, jboolean force) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = WatchFromHandle(handle);
        if (!c) return nullptr;
        WatchPlanCopy plan;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            st = cohavora_presence_flush_if_due(
                c->handle,
                static_cast<std::uint64_t>(authGen),
                static_cast<std::int64_t>(nowMs),
                streamConnected == JNI_TRUE ? 1 : 0,
                force == JNI_TRUE ? 1 : 0,
                &VisitCopyWatchPlan,
                &plan);
        }
        if (st != COHAVORA_BIZ_STATUS_OK) return nullptr;
        return PackWatchPlan(env, plan);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_PresenceWatchNative_nativeOnStreamConnected(
    JNIEnv* env, jclass, jlong handle, jlong authGen) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* c = WatchFromHandle(handle);
        if (!c) return nullptr;
        WatchPlanCopy plan;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(c->mutex);
            st = cohavora_presence_on_stream_connected(
                c->handle,
                static_cast<std::uint64_t>(authGen),
                &VisitCopyWatchPlan,
                &plan);
        }
        if (st != COHAVORA_BIZ_STATUS_OK) return nullptr;
        return PackWatchPlan(env, plan);
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_PresenceWatchNative_nativeOnStreamDisconnected(
    JNIEnv* env, jclass, jlong handle, jlong authGen) {
    JniBoundaryVoid(env, [&]() {
        if (auto* c = WatchFromHandle(handle)) {
            std::lock_guard<std::mutex> lock(c->mutex);
            cohavora_presence_on_stream_disconnected(c->handle, static_cast<std::uint64_t>(authGen));
        }
    });
}

} // extern "C"
