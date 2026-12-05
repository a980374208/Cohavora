// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/call_invite_policy.h"

#include <algorithm>
#include <cctype>
#include <utility>

namespace cohavora::call {
namespace {

bool equalsIgnoreCaseAscii(const std::string &lhs, const std::string &rhs) {
    if (lhs.size() != rhs.size()) return false;
    for (std::size_t i = 0; i < lhs.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(lhs[i])) !=
            std::tolower(static_cast<unsigned char>(rhs[i]))) {
            return false;
        }
    }
    return true;
}

bool isRingingState(const std::string &state) {
    return state.empty() || equalsIgnoreCaseAscii(state, "ringing");
}

} // namespace

std::int32_t CallInviteCoordinator::ComputeRingingTimeoutMs(
    const CallSessionMeta &session,
    std::int64_t now_ms) noexcept {
    if (session.expires_at_ms > now_ms && now_ms > 0) {
        const std::int64_t delta = session.expires_at_ms - now_ms;
        return static_cast<std::int32_t>(std::clamp<std::int64_t>(delta, kMinRingingTimeoutMs, kMaxRingingTimeoutMs));
    }
    if (session.timeout_sec > 0) {
        const std::int64_t ms = static_cast<std::int64_t>(session.timeout_sec) * 1000;
        return static_cast<std::int32_t>(std::clamp<std::int64_t>(ms, kMinRingingTimeoutMs, kMaxRingingTimeoutMs));
    }
    return kDefaultRingingTimeoutMs;
}

CallTransitionResult CallInviteCoordinator::makeSnapshot(bool accepted) const {
    CallTransitionResult result;
    result.accepted = accepted;
    result.phase = phase_;
    result.auth_generation = auth_generation_;
    result.call_generation = call_generation_;
    result.stale_event_count = stale_event_count_;
    result.session = active_call_;
    return result;
}

void CallInviteCoordinator::resetToIdleLocked() {
    phase_ = CallPhase::Idle;
    cancel_requested_while_starting_ = false;
    pending_caller_user_id_.clear();
    pending_callee_user_id_.clear();
    active_call_.reset();
    std::vector<BufferedTerminal>{}.swap(early_terminal_events_);
}

CallTerminalReason CallInviteCoordinator::toTerminalReason(CallStreamEventKind kind) noexcept {
    switch (kind) {
    case CallStreamEventKind::Rejected: return CallTerminalReason::Rejected;
    case CallStreamEventKind::Cancelled: return CallTerminalReason::Cancelled;
    case CallStreamEventKind::Timeout: return CallTerminalReason::Timeout;
    case CallStreamEventKind::Incoming:
    case CallStreamEventKind::Accepted:
    default: return CallTerminalReason::None;
    }
}

CallTransitionResult CallInviteCoordinator::SetAuthGeneration(std::uint64_t auth_gen) {
    const CallPhase prev = phase_;
    const std::optional<CallSessionMeta> previous_call = active_call_;
    auth_generation_ = auth_gen;
    ++call_generation_;
    resetToIdleLocked();

    CallTransitionResult result = makeSnapshot(/*accepted=*/true);
    result.state_changed = (prev != CallPhase::Idle || previous_call.has_value());
    result.stop_ringtone = (prev == CallPhase::IncomingRinging || prev == CallPhase::Accepting);
    result.stop_ringback = (prev == CallPhase::OutgoingStarting || prev == CallPhase::OutgoingRinging || prev == CallPhase::Cancelling);
    result.disarm_timeout = (prev == CallPhase::OutgoingRinging || prev == CallPhase::IncomingRinging);
    result.release_entry_reservation = (prev != CallPhase::Idle);
    result.session = previous_call;
    return result;
}

CallTransitionResult CallInviteCoordinator::BeginOutgoing(
    std::uint64_t auth_gen,
    const std::string &caller_user_id,
    const std::string &callee_user_id,
    bool local_in_meeting) {
    if (auth_gen != auth_generation_) {
        ++stale_event_count_;
        auto stale = makeSnapshot(false);
        stale.ignored_stale = true;
        return stale;
    }
    if (callee_user_id.empty() || phase_ != CallPhase::Idle || local_in_meeting) {
        auto rejected = makeSnapshot(false);
        rejected.notice_code = local_in_meeting ? "already_in_meeting" : (callee_user_id.empty() ? "invalid_callee" : "call_busy");
        return rejected;
    }

    ++call_generation_;
    phase_ = CallPhase::OutgoingStarting;
    cancel_requested_while_starting_ = false;
    pending_caller_user_id_ = caller_user_id;
    pending_callee_user_id_ = callee_user_id;
    active_call_.reset();
    std::vector<BufferedTerminal>{}.swap(early_terminal_events_);

    auto res = makeSnapshot(true);
    res.state_changed = true;
    res.start_ringback = true;
    res.acquire_entry_reservation = true;
    return res;
}

CallTransitionResult CallInviteCoordinator::OnOutgoingStarted(
    std::uint64_t auth_gen,
    std::uint64_t call_gen,
    bool ok,
    CallSessionMeta session,
    std::int64_t now_ms,
    const std::string &error_code) {
    if (auth_gen != auth_generation_ || call_gen != call_generation_ || phase_ != CallPhase::OutgoingStarting) {
        ++stale_event_count_;
        auto stale = makeSnapshot(false);
        stale.ignored_stale = true;
        return stale;
    }

    if (!ok || session.call_id.empty()) {
        resetToIdleLocked();
        auto res = makeSnapshot(true);
        res.state_changed = true;
        res.stop_ringback = true;
        res.release_entry_reservation = true;
        res.terminal_reason = CallTerminalReason::Failed;
        res.notice_code = error_code.empty() ? "start_failed" : error_code;
        return res;
    }

    // Check whether an early stream event for this callId arrived during startCall HTTP flight.
    auto earlyIt = std::find_if(early_terminal_events_.begin(), early_terminal_events_.end(),
        [&](const BufferedTerminal &entry) { return entry.session.call_id == session.call_id; });

    if (earlyIt != early_terminal_events_.end()) {
        BufferedTerminal early = std::move(*earlyIt);
        early_terminal_events_.erase(earlyIt);

        if (cancel_requested_while_starting_) {
            if (early.kind != CallStreamEventKind::Accepted) {
                resetToIdleLocked();
                auto res = makeSnapshot(true);
                res.state_changed = true;
                res.stop_ringback = true;
                res.release_entry_reservation = true;
                res.emit_ended = true;
                res.terminal_reason = toTerminalReason(early.kind);
                res.session = std::move(early.session);
                return res;
            }
            // User already requested cancellation before HTTP resolved, and peer accepted on server;
            // still drive explicit cancelCall unless already terminated so both ends reconcile cleanly.
            active_call_ = session;
            cancel_requested_while_starting_ = false;
            phase_ = CallPhase::Cancelling;
            auto res = makeSnapshot(true);
            res.state_changed = true;
            res.stop_ringback = true;
            res.send_cancel_call_id = session.call_id;
            return res;
        }

        if (early.kind == CallStreamEventKind::Accepted) {
            phase_ = CallPhase::HandingOffToMeeting;
            active_call_ = early.session;
            auto res = makeSnapshot(true);
            res.state_changed = true;
            res.stop_ringback = true;
            res.emit_accepted_handoff = true;
            res.matched_outgoing = true;
            res.livekit = std::move(early.livekit);
            return res;
        }

        resetToIdleLocked();
        auto res = makeSnapshot(true);
        res.state_changed = true;
        res.stop_ringback = true;
        res.release_entry_reservation = true;
        res.emit_ended = true;
        res.terminal_reason = toTerminalReason(early.kind);
        res.session = std::move(early.session);
        return res;
    }

    if (cancel_requested_while_starting_) {
        active_call_ = session;
        cancel_requested_while_starting_ = false;
        phase_ = CallPhase::Cancelling;
        auto res = makeSnapshot(true);
        res.state_changed = true;
        res.stop_ringback = true;
        res.send_cancel_call_id = session.call_id;
        return res;
    }

    active_call_ = std::move(session);
    phase_ = CallPhase::OutgoingRinging;
    std::vector<BufferedTerminal>{}.swap(early_terminal_events_);

    auto res = makeSnapshot(true);
    res.state_changed = true;
    res.arm_timeout = true;
    res.timeout_ms = ComputeRingingTimeoutMs(*active_call_, now_ms);
    return res;
}

CallTransitionResult CallInviteCoordinator::BeginCancelOutgoing(std::uint64_t auth_gen) {
    if (auth_gen != auth_generation_) {
        ++stale_event_count_;
        auto stale = makeSnapshot(false);
        stale.ignored_stale = true;
        return stale;
    }
    if (phase_ == CallPhase::OutgoingStarting) {
        cancel_requested_while_starting_ = true;
        auto res = makeSnapshot(true);
        res.stop_ringback = true;
        return res;
    }
    if (phase_ == CallPhase::OutgoingRinging && active_call_.has_value()) {
        const std::string call_id = active_call_->call_id;
        phase_ = CallPhase::Cancelling;
        auto res = makeSnapshot(true);
        res.state_changed = true;
        res.stop_ringback = true;
        res.disarm_timeout = true;
        res.send_cancel_call_id = call_id;
        return res;
    }
    return makeSnapshot(false);
}

CallTransitionResult CallInviteCoordinator::OnCancelOutgoingFinished(
    std::uint64_t auth_gen,
    std::uint64_t call_gen,
    bool ok,
    const std::string &error_code) {
    if (auth_gen != auth_generation_ || call_gen != call_generation_ || phase_ != CallPhase::Cancelling) {
        ++stale_event_count_;
        auto stale = makeSnapshot(false);
        stale.ignored_stale = true;
        return stale;
    }
    const std::optional<CallSessionMeta> cancelled_call = active_call_;
    resetToIdleLocked();
    auto res = makeSnapshot(true);
    res.state_changed = true;
    res.release_entry_reservation = true;
    res.session = cancelled_call;
    res.emit_ended = true;
    res.terminal_reason = ok ? CallTerminalReason::Cancelled : CallTerminalReason::Failed;
    res.notice_code = ok ? "cancelled" : (error_code.empty() ? "cancel_failed" : error_code);
    return res;
}

CallTransitionResult CallInviteCoordinator::OnOutgoingTimeout(std::uint64_t auth_gen, std::uint64_t call_gen) {
    if (auth_gen != auth_generation_ || call_gen != call_generation_ ||
        phase_ != CallPhase::OutgoingRinging || !active_call_.has_value()) {
        ++stale_event_count_;
        auto stale = makeSnapshot(false);
        stale.ignored_stale = true;
        return stale;
    }
    const std::string call_id = active_call_->call_id;
    phase_ = CallPhase::Cancelling;
    auto res = makeSnapshot(true);
    res.state_changed = true;
    res.stop_ringback = true;
    res.disarm_timeout = true;
    res.send_cancel_call_id = call_id;
    res.terminal_reason = CallTerminalReason::Timeout;
    res.notice_code = "outgoing_timeout";
    return res;
}

CallTransitionResult CallInviteCoordinator::BeginAcceptIncoming(std::uint64_t auth_gen) {
    if (auth_gen != auth_generation_) {
        ++stale_event_count_;
        auto stale = makeSnapshot(false);
        stale.ignored_stale = true;
        return stale;
    }
    if (phase_ != CallPhase::IncomingRinging || !active_call_.has_value()) {
        return makeSnapshot(false);
    }
    phase_ = CallPhase::Accepting;
    auto res = makeSnapshot(true);
    res.state_changed = true;
    res.stop_ringtone = true;
    res.disarm_timeout = true;
    res.acquire_entry_reservation = true;
    return res;
}

CallTransitionResult CallInviteCoordinator::OnIncomingAccepted(
    std::uint64_t auth_gen,
    std::uint64_t call_gen,
    bool ok,
    CallSessionMeta session,
    CallLiveKitMeta livekit,
    const std::string &error_code) {
    if (auth_gen != auth_generation_ || call_gen != call_generation_ || phase_ != CallPhase::Accepting) {
        ++stale_event_count_;
        auto stale = makeSnapshot(false);
        stale.ignored_stale = true;
        return stale;
    }
    if (!ok) {
        const std::optional<CallSessionMeta> previous = active_call_;
        resetToIdleLocked();
        auto res = makeSnapshot(true);
        res.state_changed = true;
        res.release_entry_reservation = true;
        res.session = previous;
        res.terminal_reason = CallTerminalReason::Failed;
        res.notice_code = error_code.empty() ? "accept_failed" : error_code;
        return res;
    }
    if (session.call_id.empty() && active_call_.has_value()) {
        session.call_id = active_call_->call_id;
    }
    if (session.caller_user_id.empty() && active_call_.has_value()) {
        session.caller_user_id = active_call_->caller_user_id;
        session.caller_nickname = active_call_->caller_nickname;
    }
    phase_ = CallPhase::HandingOffToMeeting;
    active_call_ = session;
    auto res = makeSnapshot(true);
    res.state_changed = true;
    res.emit_accepted_handoff = true;
    res.matched_incoming = true;
    res.livekit = std::move(livekit);
    return res;
}

CallTransitionResult CallInviteCoordinator::RejectIncoming(std::uint64_t auth_gen) {
    if (auth_gen != auth_generation_) {
        ++stale_event_count_;
        auto stale = makeSnapshot(false);
        stale.ignored_stale = true;
        return stale;
    }
    if (phase_ != CallPhase::IncomingRinging || !active_call_.has_value()) {
        return makeSnapshot(false);
    }
    const CallSessionMeta rejected = *active_call_;
    resetToIdleLocked();
    auto res = makeSnapshot(true);
    res.state_changed = true;
    res.stop_ringtone = true;
    res.disarm_timeout = true;
    res.send_reject_call_id = rejected.call_id;
    res.send_reject_reason = "declined";
    res.session = rejected;
    return res;
}

CallTransitionResult CallInviteCoordinator::OnIncomingTimeout(std::uint64_t auth_gen, std::uint64_t call_gen) {
    if (auth_gen != auth_generation_ || call_gen != call_generation_ ||
        phase_ != CallPhase::IncomingRinging || !active_call_.has_value()) {
        ++stale_event_count_;
        auto stale = makeSnapshot(false);
        stale.ignored_stale = true;
        return stale;
    }
    const CallSessionMeta timed_out = *active_call_;
    resetToIdleLocked();
    auto res = makeSnapshot(true);
    res.state_changed = true;
    res.stop_ringtone = true;
    res.disarm_timeout = true;
    res.emit_ended = true;
    res.terminal_reason = CallTerminalReason::Timeout;
    res.session = timed_out;
    return res;
}

CallTransitionResult CallInviteCoordinator::ApplyStreamEvent(
    std::uint64_t auth_gen,
    CallStreamEventKind kind,
    CallSessionMeta session,
    CallLiveKitMeta livekit,
    std::int64_t now_ms,
    bool local_in_meeting) {
    if (auth_gen != auth_generation_) {
        ++stale_event_count_;
        auto stale = makeSnapshot(false);
        stale.ignored_stale = true;
        return stale;
    }

    if (kind == CallStreamEventKind::Incoming) {
        if (session.call_id.empty() || !isRingingState(session.state)) {
            return makeSnapshot(false);
        }
        if (local_in_meeting || phase_ != CallPhase::Idle) {
            if (active_call_.has_value() && active_call_->call_id == session.call_id) {
                return makeSnapshot(false);
            }
            auto res = makeSnapshot(true);
            res.send_reject_call_id = session.call_id;
            res.send_reject_reason = "busy";
            res.emit_silent_missed = true;
            res.session = std::move(session);
            return res;
        }
        ++call_generation_;
        phase_ = CallPhase::IncomingRinging;
        active_call_ = std::move(session);
        auto res = makeSnapshot(true);
        res.state_changed = true;
        res.start_ringtone = true;
        res.arm_timeout = true;
        res.timeout_ms = ComputeRingingTimeoutMs(*active_call_, now_ms);
        res.emit_incoming = true;
        return res;
    }

    // Accepted / Rejected / Cancelled / Timeout
    if (session.call_id.empty()) {
        return makeSnapshot(false);
    }

    if (phase_ == CallPhase::OutgoingStarting) {
        const bool caller_matches = session.caller_user_id.empty() || pending_caller_user_id_.empty() ||
            session.caller_user_id == pending_caller_user_id_;
        const bool callee_matches = session.callee_user_id.empty() || pending_callee_user_id_.empty() ||
            session.callee_user_id == pending_callee_user_id_;
        if (!caller_matches || !callee_matches) {
            return makeSnapshot(false);
        }
        const bool already_buffered = std::any_of(early_terminal_events_.begin(), early_terminal_events_.end(),
            [&](const BufferedTerminal &entry) { return entry.session.call_id == session.call_id; });
        if (!already_buffered) {
            if (early_terminal_events_.size() >= kMaxEarlyTerminalEvents) {
                early_terminal_events_.erase(early_terminal_events_.begin());
            }
            early_terminal_events_.push_back({kind, std::move(session), std::move(livekit)});
        }
        auto res = makeSnapshot(true);
        res.buffered = true;
        return res;
    }

    if (!active_call_.has_value() || active_call_->call_id != session.call_id) {
        return makeSnapshot(false);
    }

    if (kind == CallStreamEventKind::Accepted) {
        if (phase_ != CallPhase::OutgoingRinging) {
            return makeSnapshot(false);
        }
        phase_ = CallPhase::HandingOffToMeeting;
        active_call_ = std::move(session);
        auto res = makeSnapshot(true);
        res.state_changed = true;
        res.stop_ringback = true;
        res.disarm_timeout = true;
        res.emit_accepted_handoff = true;
        res.matched_outgoing = true;
        res.livekit = std::move(livekit);
        return res;
    }

    // Rejected / Cancelled / Timeout for active call (including Accepting / Cancelling race!)
    const CallPhase prev = phase_;
    ++call_generation_; // Invalidate any still-in-flight acceptCall/cancelCall HTTP reply.
    resetToIdleLocked();
    auto res = makeSnapshot(true);
    res.state_changed = true;
    res.stop_ringtone = (prev == CallPhase::IncomingRinging || prev == CallPhase::Accepting);
    res.stop_ringback = (prev == CallPhase::OutgoingRinging || prev == CallPhase::Cancelling);
    res.disarm_timeout = (prev == CallPhase::OutgoingRinging || prev == CallPhase::IncomingRinging);
    res.release_entry_reservation = true;
    res.emit_ended = true;
    res.terminal_reason = toTerminalReason(kind);
    res.session = std::move(session);
    return res;
}

CallTransitionResult CallInviteCoordinator::CompleteMeetingHandoff(
    std::uint64_t auth_gen,
    std::uint64_t call_gen) {
    if (auth_gen != auth_generation_ || call_gen != call_generation_ ||
        phase_ != CallPhase::HandingOffToMeeting) {
        ++stale_event_count_;
        auto stale = makeSnapshot(false);
        stale.ignored_stale = true;
        return stale;
    }
    const std::optional<CallSessionMeta> completed = active_call_;
    resetToIdleLocked();
    auto res = makeSnapshot(true);
    res.state_changed = true;
    res.session = completed;
    return res;
}

} // namespace cohavora::call
