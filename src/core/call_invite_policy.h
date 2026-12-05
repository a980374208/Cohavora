// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace cohavora::call {

enum class CallPhase : std::int32_t {
    Idle = 0,
    OutgoingStarting = 1,
    OutgoingRinging = 2,
    Cancelling = 3,
    IncomingRinging = 4,
    Accepting = 5,
    HandingOffToMeeting = 6,
};

enum class CallStreamEventKind : std::int32_t {
    Incoming = 0,
    Accepted = 1,
    Rejected = 2,
    Cancelled = 3,
    Timeout = 4,
};

enum class CallTerminalReason : std::int32_t {
    None = 0,
    Rejected = 1,
    Cancelled = 2,
    Timeout = 3,
    Failed = 4,
};

struct CallSessionMeta {
    std::string call_id;
    std::string meeting_id;
    std::string meeting_title;
    std::string mode;
    std::string media_type;
    std::string caller_user_id;
    std::string caller_nickname;
    std::string callee_user_id;
    std::string callee_nickname;
    std::string state;
    bool e2ee_required = false;
    bool encryption_policy_known = false;
    std::int32_t timeout_sec = 0;
    std::int64_t expires_at_ms = 0;
};

struct CallLiveKitMeta {
    std::string url;
    std::string token;
    std::string meeting_id;
    bool e2ee_required = false;
};

struct CallTransitionResult {
    bool accepted = false;
    bool ignored_stale = false;
    bool buffered = false;
    bool state_changed = false;
    CallPhase phase = CallPhase::Idle;
    std::uint64_t auth_generation = 0;
    std::uint64_t call_generation = 0;
    std::uint64_t stale_event_count = 0;

    bool start_ringtone = false;
    bool stop_ringtone = false;
    bool start_ringback = false;
    bool stop_ringback = false;
    bool arm_timeout = false;
    bool disarm_timeout = false;
    std::int32_t timeout_ms = 0;
    bool acquire_entry_reservation = false;
    bool release_entry_reservation = false;

    std::string send_cancel_call_id;
    std::string send_reject_call_id;
    std::string send_reject_reason;

    bool emit_incoming = false;
    bool emit_silent_missed = false;
    bool emit_accepted_handoff = false;
    bool matched_outgoing = false;
    bool matched_incoming = false;
    bool emit_ended = false;
    CallTerminalReason terminal_reason = CallTerminalReason::None;

    std::optional<CallSessionMeta> session;
    std::optional<CallLiveKitMeta> livekit;
    std::string notice_code;
};

/**
 * Pure C++ 1v1 & in-meeting call invite arbitration state machine.
 * Owned on one logical session strand / main UI thread with zero Qt/JNI/RTC deps.
 */
class CallInviteCoordinator final {
public:
    static constexpr std::size_t kMaxEarlyTerminalEvents = 32;
    static constexpr std::int32_t kDefaultRingingTimeoutMs = 45000;
    static constexpr std::int32_t kMinRingingTimeoutMs = 5000;
    static constexpr std::int32_t kMaxRingingTimeoutMs = 120000;

    [[nodiscard]] CallPhase phase() const noexcept { return phase_; }
    [[nodiscard]] std::uint64_t authGeneration() const noexcept { return auth_generation_; }
    [[nodiscard]] std::uint64_t callGeneration() const noexcept { return call_generation_; }
    [[nodiscard]] std::uint64_t staleEventCount() const noexcept { return stale_event_count_; }
    [[nodiscard]] const std::optional<CallSessionMeta> &activeCall() const noexcept { return active_call_; }
    [[nodiscard]] bool cancelRequestedWhileStarting() const noexcept { return cancel_requested_while_starting_; }

    CallTransitionResult SetAuthGeneration(std::uint64_t auth_gen);

    CallTransitionResult BeginOutgoing(
        std::uint64_t auth_gen,
        const std::string &caller_user_id,
        const std::string &callee_user_id,
        bool local_in_meeting = false);

    CallTransitionResult OnOutgoingStarted(
        std::uint64_t auth_gen,
        std::uint64_t call_gen,
        bool ok,
        CallSessionMeta session,
        std::int64_t now_ms,
        const std::string &error_code = {});

    CallTransitionResult BeginCancelOutgoing(std::uint64_t auth_gen);

    CallTransitionResult OnCancelOutgoingFinished(
        std::uint64_t auth_gen,
        std::uint64_t call_gen,
        bool ok,
        const std::string &error_code = {});

    CallTransitionResult OnOutgoingTimeout(std::uint64_t auth_gen, std::uint64_t call_gen);

    CallTransitionResult BeginAcceptIncoming(std::uint64_t auth_gen);

    CallTransitionResult OnIncomingAccepted(
        std::uint64_t auth_gen,
        std::uint64_t call_gen,
        bool ok,
        CallSessionMeta session,
        CallLiveKitMeta livekit,
        const std::string &error_code = {});

    CallTransitionResult RejectIncoming(std::uint64_t auth_gen);

    CallTransitionResult OnIncomingTimeout(std::uint64_t auth_gen, std::uint64_t call_gen);

    CallTransitionResult ApplyStreamEvent(
        std::uint64_t auth_gen,
        CallStreamEventKind kind,
        CallSessionMeta session,
        CallLiveKitMeta livekit,
        std::int64_t now_ms,
        bool local_in_meeting = false);

    CallTransitionResult CompleteMeetingHandoff(std::uint64_t auth_gen, std::uint64_t call_gen);

    static std::int32_t ComputeRingingTimeoutMs(const CallSessionMeta &session, std::int64_t now_ms) noexcept;

private:
    struct BufferedTerminal {
        CallStreamEventKind kind = CallStreamEventKind::Cancelled;
        CallSessionMeta session;
        CallLiveKitMeta livekit;
    };

    CallTransitionResult makeSnapshot(bool accepted = false) const;
    void resetToIdleLocked();
    static CallTerminalReason toTerminalReason(CallStreamEventKind kind) noexcept;

    std::uint64_t auth_generation_ = 0;
    std::uint64_t call_generation_ = 0;
    std::uint64_t stale_event_count_ = 0;
    CallPhase phase_ = CallPhase::Idle;
    bool cancel_requested_while_starting_ = false;
    std::string pending_caller_user_id_;
    std::string pending_callee_user_id_;
    std::optional<CallSessionMeta> active_call_;
    std::vector<BufferedTerminal> early_terminal_events_;
};

} // namespace cohavora::call
