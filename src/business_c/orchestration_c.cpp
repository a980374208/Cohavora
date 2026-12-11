// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "business_c_common.h"

#include "src/core/call_invite_policy.h"
#include "src/core/meeting_catalog_policy.h"
#include "src/core/presence_watch_policy.h"

#include <cstring>
#include <string>
#include <vector>

namespace {

using namespace cohavora::business_c;

using CallCoordinator = cohavora::call::CallInviteCoordinator;
using CallSessionMeta = cohavora::call::CallSessionMeta;
using CallLiveKitMeta = cohavora::call::CallLiveKitMeta;
using CallTransitionResult = cohavora::call::CallTransitionResult;
using CallStreamEventKind = cohavora::call::CallStreamEventKind;

using CatalogCoordinator = cohavora::catalog::MeetingCatalogCoordinator;
using PresenceCoordinator = cohavora::presence::PresenceWatchCoordinator;
using ViewportSource = cohavora::presence::ViewportSource;
using WatchDispatchPlan = cohavora::presence::WatchDispatchPlan;

bool FromCMeta(const cohavora_call_session_meta* src, CallSessionMeta& out) {
    if (!src) {
        out = CallSessionMeta{};
        return true;
    }
    if (!HasValidStructSize(src)) return false;
    out.call_id = SafeString(src->call_id);
    out.meeting_id = SafeString(src->meeting_id);
    out.meeting_title = SafeString(src->meeting_title);
    out.mode = SafeString(src->mode);
    out.media_type = SafeString(src->media_type);
    out.caller_user_id = SafeString(src->caller_user_id);
    out.caller_nickname = SafeString(src->caller_nickname);
    out.callee_user_id = SafeString(src->callee_user_id);
    out.callee_nickname = SafeString(src->callee_nickname);
    out.state = SafeString(src->state);
    out.e2ee_required = src->e2ee_required != 0;
    out.encryption_policy_known = src->encryption_policy_known != 0;
    out.timeout_sec = src->timeout_sec;
    out.expires_at_ms = src->expires_at_ms;
    return true;
}

bool FromCLiveKit(const cohavora_call_livekit_meta* src, CallLiveKitMeta& out) {
    if (!src) {
        out = CallLiveKitMeta{};
        return true;
    }
    if (!HasValidStructSize(src)) return false;
    out.url = SafeString(src->url);
    out.token = SafeString(src->token);
    out.meeting_id = SafeString(src->meeting_id);
    out.e2ee_required = src->e2ee_required != 0;
    return true;
}

void FillCSessionMeta(const CallSessionMeta& src, cohavora_call_session_meta* dst) noexcept {
    std::memset(dst, 0, sizeof(*dst));
    dst->struct_size = sizeof(*dst);
    dst->e2ee_required = src.e2ee_required ? 1 : 0;
    dst->encryption_policy_known = src.encryption_policy_known ? 1 : 0;
    dst->timeout_sec = src.timeout_sec;
    dst->expires_at_ms = src.expires_at_ms;
    dst->call_id = src.call_id.c_str();
    dst->meeting_id = src.meeting_id.c_str();
    dst->meeting_title = src.meeting_title.c_str();
    dst->mode = src.mode.c_str();
    dst->media_type = src.media_type.c_str();
    dst->caller_user_id = src.caller_user_id.c_str();
    dst->caller_nickname = src.caller_nickname.c_str();
    dst->callee_user_id = src.callee_user_id.c_str();
    dst->callee_nickname = src.callee_nickname.c_str();
    dst->state = src.state.c_str();
}

void FillCLiveKitMeta(const CallLiveKitMeta& src, cohavora_call_livekit_meta* dst) noexcept {
    std::memset(dst, 0, sizeof(*dst));
    dst->struct_size = sizeof(*dst);
    dst->e2ee_required = src.e2ee_required ? 1 : 0;
    dst->url = src.url.c_str();
    dst->token = src.token.c_str();
    dst->meeting_id = src.meeting_id.c_str();
}

void VisitCallTransition(
    const CallTransitionResult& res,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data) {
    if (!visitor) return;
    cohavora_call_transition_view view{};
    view.struct_size = sizeof(view);
    view.accepted = res.accepted ? 1 : 0;
    view.ignored_stale = res.ignored_stale ? 1 : 0;
    view.buffered = res.buffered ? 1 : 0;
    view.state_changed = res.state_changed ? 1 : 0;
    view.phase = static_cast<int32_t>(res.phase);
    view.auth_generation = res.auth_generation;
    view.call_generation = res.call_generation;
    view.stale_event_count = res.stale_event_count;
    view.start_ringtone = res.start_ringtone ? 1 : 0;
    view.stop_ringtone = res.stop_ringtone ? 1 : 0;
    view.start_ringback = res.start_ringback ? 1 : 0;
    view.stop_ringback = res.stop_ringback ? 1 : 0;
    view.arm_timeout = res.arm_timeout ? 1 : 0;
    view.disarm_timeout = res.disarm_timeout ? 1 : 0;
    view.acquire_entry_reservation = res.acquire_entry_reservation ? 1 : 0;
    view.release_entry_reservation = res.release_entry_reservation ? 1 : 0;
    view.timeout_ms = res.timeout_ms;
    view.emit_incoming = res.emit_incoming ? 1 : 0;
    view.emit_silent_missed = res.emit_silent_missed ? 1 : 0;
    view.emit_accepted_handoff = res.emit_accepted_handoff ? 1 : 0;
    view.matched_outgoing = res.matched_outgoing ? 1 : 0;
    view.matched_incoming = res.matched_incoming ? 1 : 0;
    view.emit_ended = res.emit_ended ? 1 : 0;
    view.terminal_reason = static_cast<int32_t>(res.terminal_reason);
    view.send_cancel_call_id = res.send_cancel_call_id.c_str();
    view.send_reject_call_id = res.send_reject_call_id.c_str();
    view.send_reject_reason = res.send_reject_reason.c_str();
    view.notice_code = res.notice_code.c_str();
    view.session.struct_size = sizeof(view.session);
    view.livekit.struct_size = sizeof(view.livekit);
    if (res.session.has_value()) {
        view.has_session = 1;
        FillCSessionMeta(*res.session, &view.session);
    }
    if (res.livekit.has_value()) {
        view.has_livekit = 1;
        FillCLiveKitMeta(*res.livekit, &view.livekit);
    }
    visitor(&view, user_data);
}

void FillBeginResult(
    const cohavora::catalog::RefreshBeginResult& src,
    cohavora_catalog_refresh_begin_result* dst) noexcept {
    std::memset(dst, 0, sizeof(*dst));
    dst->struct_size = sizeof(*dst);
    dst->accepted = src.accepted ? 1 : 0;
    dst->ignored_stale = src.ignored_stale ? 1 : 0;
    dst->generation = src.generation;
}

void FillCompleteResult(
    const cohavora::catalog::RefreshCompleteResult& src,
    cohavora_catalog_refresh_complete_result* dst) noexcept {
    std::memset(dst, 0, sizeof(*dst));
    dst->struct_size = sizeof(*dst);
    dst->accepted = src.accepted ? 1 : 0;
    dst->commit_snapshot = src.commit_snapshot ? 1 : 0;
    dst->deferred_due_to_write = src.deferred_due_to_write ? 1 : 0;
    dst->ignored_stale = src.ignored_stale ? 1 : 0;
    dst->clear_loading = src.clear_loading ? 1 : 0;
    dst->pending_refresh = src.pending_refresh ? 1 : 0;
}

void VisitPresencePlan(
    const WatchDispatchPlan& plan,
    cohavora_presence_plan_visitor_fn visitor,
    void* user_data) {
    if (!visitor) return;
    std::vector<const char*> fixed_ptrs;
    fixed_ptrs.reserve(plan.fixed_ids.size());
    for (const auto& id : plan.fixed_ids) {
        fixed_ptrs.push_back(id.c_str());
    }
    std::vector<const char*> vp_ptrs;
    vp_ptrs.reserve(plan.viewport_ids.size());
    for (const auto& id : plan.viewport_ids) {
        vp_ptrs.push_back(id.c_str());
    }
    visitor(
        plan.should_send ? 1 : 0,
        fixed_ptrs.empty() ? nullptr : fixed_ptrs.data(),
        fixed_ptrs.size(),
        vp_ptrs.empty() ? nullptr : vp_ptrs.data(),
        vp_ptrs.size(),
        user_data);
}

} // namespace

struct cohavora_call_invite {
    CallCoordinator impl;
};

struct cohavora_catalog {
    CatalogCoordinator impl;
};

struct cohavora_presence {
    PresenceCoordinator impl;
};

/* =========================================================================
 * Call Invite Coordinator
 * ========================================================================= */

cohavora_call_invite* cohavora_call_invite_create(void) {
    return GuardValue<cohavora_call_invite*>(nullptr, []() {
        return new cohavora_call_invite();
    });
}

void cohavora_call_invite_destroy(cohavora_call_invite* coord) {
    GuardVoid([&]() {
        delete coord;
    });
}

int32_t cohavora_call_invite_phase(const cohavora_call_invite* coord) {
    return GuardValue<int32_t>(COHAVORA_CALL_PHASE_IDLE, [&]() -> int32_t {
        return coord ? static_cast<int32_t>(coord->impl.phase()) : COHAVORA_CALL_PHASE_IDLE;
    });
}

uint64_t cohavora_call_invite_auth_generation(const cohavora_call_invite* coord) {
    return GuardValue<uint64_t>(0u, [&]() -> uint64_t {
        return coord ? coord->impl.authGeneration() : 0u;
    });
}

uint64_t cohavora_call_invite_call_generation(const cohavora_call_invite* coord) {
    return GuardValue<uint64_t>(0u, [&]() -> uint64_t {
        return coord ? coord->impl.callGeneration() : 0u;
    });
}

uint64_t cohavora_call_invite_stale_event_count(const cohavora_call_invite* coord) {
    return GuardValue<uint64_t>(0u, [&]() -> uint64_t {
        return coord ? coord->impl.staleEventCount() : 0u;
    });
}

uint8_t cohavora_call_invite_cancel_requested_while_starting(
    const cohavora_call_invite* coord) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        return (coord && coord->impl.cancelRequestedWhileStarting()) ? 1u : 0u;
    });
}

int32_t cohavora_call_invite_compute_ringing_timeout_ms(
    const cohavora_call_session_meta* session,
    int64_t now_ms) {
    return GuardValue<int32_t>(CallCoordinator::kDefaultRingingTimeoutMs, [&]() -> int32_t {
        if (!HasValidStructSize(session)) return 0;
        CallSessionMeta meta;
        if (!FromCMeta(session, meta)) return 0;
        return CallCoordinator::ComputeRingingTimeoutMs(meta, now_ms);
    });
}

cohavora_business_status cohavora_call_invite_set_auth_generation(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data) {
    try {
        if (!coord) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        VisitCallTransition(coord->impl.SetAuthGeneration(auth_gen), visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_call_invite_begin_outgoing(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    const char* caller_user_id,
    const char* callee_user_id,
    uint8_t local_in_meeting,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data) {
    try {
        if (!coord) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        VisitCallTransition(
            coord->impl.BeginOutgoing(
                auth_gen, SafeString(caller_user_id), SafeString(callee_user_id), local_in_meeting != 0),
            visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_call_invite_on_outgoing_started(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    uint64_t call_gen,
    uint8_t ok,
    const cohavora_call_session_meta* session,
    int64_t now_ms,
    const char* error_code,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data) {
    try {
        CallSessionMeta meta;
        if (!coord || !FromCMeta(session, meta)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        VisitCallTransition(
            coord->impl.OnOutgoingStarted(
                auth_gen, call_gen, ok != 0, std::move(meta), now_ms, SafeString(error_code)),
            visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_call_invite_begin_cancel_outgoing(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data) {
    try {
        if (!coord) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        VisitCallTransition(coord->impl.BeginCancelOutgoing(auth_gen), visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_call_invite_on_cancel_outgoing_finished(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    uint64_t call_gen,
    uint8_t ok,
    const char* error_code,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data) {
    try {
        if (!coord) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        VisitCallTransition(
            coord->impl.OnCancelOutgoingFinished(
                auth_gen, call_gen, ok != 0, SafeString(error_code)),
            visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_call_invite_on_outgoing_timeout(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    uint64_t call_gen,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data) {
    try {
        if (!coord) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        VisitCallTransition(
            coord->impl.OnOutgoingTimeout(auth_gen, call_gen), visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_call_invite_begin_accept_incoming(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data) {
    try {
        if (!coord) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        VisitCallTransition(coord->impl.BeginAcceptIncoming(auth_gen), visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_call_invite_on_incoming_accepted(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    uint64_t call_gen,
    uint8_t ok,
    const cohavora_call_session_meta* session,
    const cohavora_call_livekit_meta* livekit,
    const char* error_code,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data) {
    try {
        CallSessionMeta meta;
        CallLiveKitMeta lk_meta;
        if (!coord || !FromCMeta(session, meta) || !FromCLiveKit(livekit, lk_meta)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        VisitCallTransition(
            coord->impl.OnIncomingAccepted(
                auth_gen, call_gen, ok != 0, std::move(meta), std::move(lk_meta), SafeString(error_code)),
            visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_call_invite_reject_incoming(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data) {
    try {
        if (!coord) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        VisitCallTransition(coord->impl.RejectIncoming(auth_gen), visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_call_invite_on_incoming_timeout(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    uint64_t call_gen,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data) {
    try {
        if (!coord) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        VisitCallTransition(
            coord->impl.OnIncomingTimeout(auth_gen, call_gen), visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_call_invite_apply_stream_event(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    int32_t event_kind,
    const cohavora_call_session_meta* session,
    const cohavora_call_livekit_meta* livekit,
    int64_t now_ms,
    uint8_t local_in_meeting,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data) {
    try {
        CallSessionMeta meta;
        CallLiveKitMeta lk_meta;
        if (!coord ||
            event_kind < COHAVORA_CALL_EVENT_INCOMING ||
            event_kind > COHAVORA_CALL_EVENT_TIMEOUT ||
            !FromCMeta(session, meta) ||
            !FromCLiveKit(livekit, lk_meta)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        VisitCallTransition(
            coord->impl.ApplyStreamEvent(
                auth_gen,
                static_cast<CallStreamEventKind>(event_kind),
                std::move(meta),
                std::move(lk_meta),
                now_ms,
                local_in_meeting != 0),
            visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_call_invite_complete_meeting_handoff(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    uint64_t call_gen,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data) {
    try {
        if (!coord) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        VisitCallTransition(
            coord->impl.CompleteMeetingHandoff(auth_gen, call_gen), visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

/* =========================================================================
 * Meeting Catalog Coordinator
 * ========================================================================= */

cohavora_business_status cohavora_catalog_normalize_meeting_id(
    const char* raw,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    try {
        const auto norm = cohavora::catalog::NormalizeMeetingIdentifier(SafeStringView(raw));
        return WriteStringBuffer(norm, out_buf, out_cap, out_len);
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

uint8_t cohavora_catalog_matches_active_meeting(
    const char* session_active_id,
    const char* session_active_code,
    const char* engine_active_id,
    const char* engine_active_code,
    const char* candidate_id,
    const char* candidate_code) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        return cohavora::catalog::MatchesActiveMeeting(
                   SafeStringView(session_active_id),
                   SafeStringView(session_active_code),
                   SafeStringView(engine_active_id),
                   SafeStringView(engine_active_code),
                   SafeStringView(candidate_id),
                   SafeStringView(candidate_code))
            ? 1u
            : 0u;
    });
}

cohavora_catalog* cohavora_catalog_create(void) {
    return GuardValue<cohavora_catalog*>(nullptr, []() {
        return new cohavora_catalog();
    });
}

void cohavora_catalog_destroy(cohavora_catalog* coord) {
    GuardVoid([&]() {
        delete coord;
    });
}

void cohavora_catalog_reset_for_auth_generation(
    cohavora_catalog* coord,
    uint64_t auth_gen) {
    GuardVoid([&]() {
        if (!coord) return;
        coord->impl.ResetForAuthGeneration(auth_gen);
    });
}

uint64_t cohavora_catalog_auth_generation(const cohavora_catalog* coord) {
    return GuardValue<uint64_t>(0u, [&]() -> uint64_t {
        return coord ? coord->impl.authGeneration() : 0u;
    });
}

uint64_t cohavora_catalog_upcoming_generation(const cohavora_catalog* coord) {
    return GuardValue<uint64_t>(0u, [&]() -> uint64_t {
        return coord ? coord->impl.upcomingGeneration() : 0u;
    });
}

uint64_t cohavora_catalog_history_generation(const cohavora_catalog* coord) {
    return GuardValue<uint64_t>(0u, [&]() -> uint64_t {
        return coord ? coord->impl.historyGeneration() : 0u;
    });
}

size_t cohavora_catalog_in_flight_write_count(const cohavora_catalog* coord) {
    return GuardValue<size_t>(0u, [&]() -> size_t {
        return coord ? coord->impl.inFlightWriteCount() : 0u;
    });
}

uint8_t cohavora_catalog_upcoming_refresh_pending(const cohavora_catalog* coord) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        return (coord && coord->impl.upcomingRefreshPending()) ? 1u : 0u;
    });
}

uint64_t cohavora_catalog_stale_response_count(const cohavora_catalog* coord) {
    return GuardValue<uint64_t>(0u, [&]() -> uint64_t {
        return coord ? coord->impl.staleResponseCount() : 0u;
    });
}

cohavora_business_status cohavora_catalog_begin_upcoming_refresh(
    cohavora_catalog* coord,
    uint64_t auth_gen,
    cohavora_catalog_refresh_begin_result* out_result) {
    try {
        if (!coord || !HasValidStructSize(out_result)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        FillBeginResult(coord->impl.BeginUpcomingRefresh(auth_gen), out_result);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_catalog_complete_upcoming_refresh(
    cohavora_catalog* coord,
    uint64_t auth_gen,
    uint64_t list_gen,
    uint8_t ok,
    cohavora_catalog_refresh_complete_result* out_result) {
    try {
        if (!coord || !HasValidStructSize(out_result)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        FillCompleteResult(
            coord->impl.CompleteUpcomingRefresh(auth_gen, list_gen, ok != 0),
            out_result);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_catalog_begin_history_refresh(
    cohavora_catalog* coord,
    uint64_t auth_gen,
    cohavora_catalog_refresh_begin_result* out_result) {
    try {
        if (!coord || !HasValidStructSize(out_result)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        FillBeginResult(coord->impl.BeginHistoryRefresh(auth_gen), out_result);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_catalog_complete_history_refresh(
    cohavora_catalog* coord,
    uint64_t auth_gen,
    uint64_t list_gen,
    uint8_t ok,
    cohavora_catalog_refresh_complete_result* out_result) {
    try {
        if (!coord || !HasValidStructSize(out_result)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        FillCompleteResult(
            coord->impl.CompleteHistoryRefresh(auth_gen, list_gen, ok != 0),
            out_result);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_catalog_begin_detail_refresh(
    cohavora_catalog* coord,
    uint64_t auth_gen,
    const char* meeting_id,
    cohavora_catalog_refresh_begin_result* out_result) {
    try {
        if (!coord || !HasValidStructSize(out_result)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        FillBeginResult(
            coord->impl.BeginDetailRefresh(auth_gen, SafeString(meeting_id)),
            out_result);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_catalog_complete_detail_refresh(
    cohavora_catalog* coord,
    uint64_t auth_gen,
    const char* meeting_id,
    uint64_t detail_gen,
    uint8_t ok,
    cohavora_catalog_refresh_complete_result* out_result) {
    try {
        if (!coord || !HasValidStructSize(out_result)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        FillCompleteResult(
            coord->impl.CompleteDetailRefresh(auth_gen, SafeString(meeting_id), detail_gen, ok != 0),
            out_result);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_catalog_begin_write(
    cohavora_catalog* coord,
    uint64_t auth_gen,
    cohavora_catalog_write_begin_result* out_result) {
    try {
        if (!coord || !HasValidStructSize(out_result)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const auto res = coord->impl.BeginWriteOperation(auth_gen);
        std::memset(out_result, 0, sizeof(*out_result));
        out_result->struct_size = sizeof(*out_result);
        out_result->accepted = res.accepted ? 1 : 0;
        out_result->ignored_stale = res.ignored_stale ? 1 : 0;
        out_result->write_id = res.write_id;
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_catalog_complete_write(
    cohavora_catalog* coord,
    uint64_t auth_gen,
    uint64_t write_id,
    uint8_t ok,
    uint8_t also_refresh_history,
    cohavora_catalog_write_complete_result* out_result) {
    try {
        if (!coord || !HasValidStructSize(out_result)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const auto res = coord->impl.CompleteWriteOperation(
            auth_gen, write_id, ok != 0, also_refresh_history != 0);
        std::memset(out_result, 0, sizeof(*out_result));
        out_result->struct_size = sizeof(*out_result);
        out_result->accepted = res.accepted ? 1 : 0;
        out_result->ignored_stale = res.ignored_stale ? 1 : 0;
        out_result->should_refresh_upcoming = res.should_refresh_upcoming ? 1 : 0;
        out_result->should_refresh_history = res.should_refresh_history ? 1 : 0;
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

uint8_t cohavora_catalog_set_active_meeting(
    cohavora_catalog* coord,
    uint64_t auth_gen,
    const char* meeting_id,
    const char* meeting_code) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        if (!coord) return 0u;
        return coord->impl.SetActiveMeeting(
                   auth_gen, SafeString(meeting_id), SafeString(meeting_code))
            ? 1u
            : 0u;
    });
}

cohavora_business_status cohavora_catalog_get_active_meeting(
    const cohavora_catalog* coord,
    char* out_id_buf,
    size_t out_id_cap,
    char* out_code_buf,
    size_t out_code_cap) {
    try {
        if (!coord ||
            (out_id_cap == 0 && out_code_cap == 0) ||
            (out_id_cap > 0 && !out_id_buf) ||
            (out_code_cap > 0 && !out_code_buf)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const auto& active_id = coord->impl.activeMeetingId();
        const auto& active_code = coord->impl.activeMeetingCode();
        if ((out_id_cap > 0 && out_id_cap < active_id.size() + 1u) ||
            (out_code_cap > 0 && out_code_cap < active_code.size() + 1u)) {
            return COHAVORA_BIZ_STATUS_BUFFER_TOO_SMALL;
        }
        if (out_id_cap > 0) {
            if (!active_id.empty()) {
                std::memcpy(out_id_buf, active_id.data(), active_id.size());
            }
            out_id_buf[active_id.size()] = '\0';
        }
        if (out_code_cap > 0) {
            if (!active_code.empty()) {
                std::memcpy(out_code_buf, active_code.data(), active_code.size());
            }
            out_code_buf[active_code.size()] = '\0';
        }
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

/* =========================================================================
 * Presence Watch Coordinator
 * ========================================================================= */

cohavora_presence* cohavora_presence_create(void) {
    return GuardValue<cohavora_presence*>(nullptr, []() {
        return new cohavora_presence();
    });
}

void cohavora_presence_destroy(cohavora_presence* coord) {
    GuardVoid([&]() {
        delete coord;
    });
}

void cohavora_presence_reset(
    cohavora_presence* coord,
    uint64_t auth_gen) {
    GuardVoid([&]() {
        if (!coord) return;
        coord->impl.Reset(auth_gen);
    });
}

uint64_t cohavora_presence_auth_generation(const cohavora_presence* coord) {
    return GuardValue<uint64_t>(0u, [&]() -> uint64_t {
        return coord ? coord->impl.authGeneration() : 0u;
    });
}

cohavora_business_status cohavora_presence_set_fixed_ids(
    cohavora_presence* coord,
    uint64_t auth_gen,
    const char* const* ids,
    size_t id_count,
    uint8_t stream_connected,
    cohavora_presence_plan_visitor_fn visitor,
    void* user_data) {
    try {
        if (!coord || (id_count > 0 && !ids)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        std::vector<std::string> vec;
        vec.reserve(id_count);
        for (size_t i = 0; i < id_count; ++i) {
            vec.push_back(SafeString(ids[i]));
        }
        VisitPresencePlan(
            coord->impl.SetFixedIds(auth_gen, std::move(vec), stream_connected != 0),
            visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

int64_t cohavora_presence_set_viewport_ids(
    cohavora_presence* coord,
    uint64_t auth_gen,
    int32_t source,
    const char* const* ids,
    size_t id_count,
    int64_t now_ms) {
    return GuardValue<int64_t>(-1, [&]() -> int64_t {
        if (!coord ||
            source < COHAVORA_PRESENCE_SOURCE_PAGE ||
            source > COHAVORA_PRESENCE_SOURCE_PICKER ||
            (id_count > 0 && !ids)) {
            return -1;
        }
        std::vector<std::string> vec;
        vec.reserve(id_count);
        for (size_t i = 0; i < id_count; ++i) {
            vec.push_back(SafeString(ids[i]));
        }
        return coord->impl.SetViewportIds(
            auth_gen, static_cast<ViewportSource>(source), std::move(vec), now_ms);
    });
}

int64_t cohavora_presence_clear_viewport_source(
    cohavora_presence* coord,
    uint64_t auth_gen,
    int32_t source,
    int64_t now_ms) {
    return GuardValue<int64_t>(-1, [&]() -> int64_t {
        if (!coord ||
            source < COHAVORA_PRESENCE_SOURCE_PAGE ||
            source > COHAVORA_PRESENCE_SOURCE_PICKER) {
            return -1;
        }
        return coord->impl.ClearViewportSource(
            auth_gen, static_cast<ViewportSource>(source), now_ms);
    });
}

int64_t cohavora_presence_next_due_delay_ms(
    const cohavora_presence* coord,
    int64_t now_ms) {
    return GuardValue<int64_t>(-1, [&]() -> int64_t {
        if (!coord) return -1;
        return coord->impl.NextDueDelayMs(now_ms);
    });
}

cohavora_business_status cohavora_presence_flush_if_due(
    cohavora_presence* coord,
    uint64_t auth_gen,
    int64_t now_ms,
    uint8_t stream_connected,
    uint8_t force,
    cohavora_presence_plan_visitor_fn visitor,
    void* user_data) {
    try {
        if (!coord) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        VisitPresencePlan(
            coord->impl.FlushIfDue(auth_gen, now_ms, stream_connected != 0, force != 0),
            visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_presence_on_stream_connected(
    cohavora_presence* coord,
    uint64_t auth_gen,
    cohavora_presence_plan_visitor_fn visitor,
    void* user_data) {
    try {
        if (!coord) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        VisitPresencePlan(
            coord->impl.OnStreamConnected(auth_gen),
            visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

void cohavora_presence_on_stream_disconnected(
    cohavora_presence* coord,
    uint64_t auth_gen) {
    GuardVoid([&]() {
        if (!coord) return;
        coord->impl.OnStreamDisconnected(auth_gen);
    });
}
