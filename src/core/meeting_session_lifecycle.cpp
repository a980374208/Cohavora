// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/meeting_session_lifecycle.h"

namespace cohavora::session {
namespace {

bool IsFailureTrackState(TrackStartupState state) {
    return state == TrackStartupState::Failed || state == TrackStartupState::PermissionDenied;
}

TrackStartupState InitialTrackState(TrackStartupRequirement req) {
    return req == TrackStartupRequirement::NotRequested
        ? TrackStartupState::Skipped
        : TrackStartupState::Pending;
}

} // namespace

TransitionResult MeetingSessionLifecycle::RejectStale(std::uint32_t actions) {
    ++_snapshot.stale_event_count;
    return TransitionResult{false, actions, _snapshot};
}

TransitionResult MeetingSessionLifecycle::RejectIdempotent() {
    return TransitionResult{false, kActionNone, _snapshot};
}

TransitionResult MeetingSessionLifecycle::Accept(std::uint32_t actions) {
    return TransitionResult{true, actions, _snapshot};
}

void MeetingSessionLifecycle::Reset() {
    _config = {};
    _snapshot = {};
}

TransitionResult MeetingSessionLifecycle::BeginSession(const SessionStartConfig& config) {
    if (config.session_generation == 0) {
        return RejectStale();
    }
    _config = config;
    _snapshot = {};
    _snapshot.session_generation = config.session_generation;
    _snapshot.native_room_generation = 0;
    _snapshot.phase = SessionPhase::ConnectingRoom;
    _snapshot.startup_outcome = StartupOutcome::Pending;
    _snapshot.audio_state = InitialTrackState(config.audio_requirement);
    _snapshot.video_state = InitialTrackState(config.video_requirement);
    _snapshot.encryption_required = config.encryption_required;
    _snapshot.room_presentable = false;
    _snapshot.startup_committed = false;
    _snapshot.startup_terminal = false;
    _snapshot.listen_only = false;
    _snapshot.reconnect_pending = false;
    _snapshot.operational_ready = false;
    _snapshot.allow_auto_resume_media_after_reconnect =
        (config.reconnect_policy == ReconnectMediaPolicy::PreserveIntent);
    _snapshot.stale_event_count = 0;
    return Accept(kActionNone);
}

TransitionResult MeetingSessionLifecycle::OnConnectFailed(std::uint64_t session_generation) {
    if (session_generation != _snapshot.session_generation ||
        _snapshot.session_generation == 0 ||
        _snapshot.startup_terminal ||
        _snapshot.phase != SessionPhase::ConnectingRoom) {
        return RejectStale();
    }
    if (_snapshot.audio_state == TrackStartupState::Pending) {
        _snapshot.audio_state = TrackStartupState::Cancelled;
    }
    if (_snapshot.video_state == TrackStartupState::Pending) {
        _snapshot.video_state = TrackStartupState::Cancelled;
    }
    _snapshot.startup_outcome = StartupOutcome::Failed;
    _snapshot.startup_terminal = true;
    _snapshot.room_presentable = false;
    _snapshot.startup_committed = false;
    _snapshot.reconnect_pending = false;
    _snapshot.operational_ready = false;
    _snapshot.phase = SessionPhase::RollingBack;
    return Accept(kActionRollbackRoom);
}

TransitionResult MeetingSessionLifecycle::OnRoomConnected(
    std::uint64_t session_generation,
    std::uint64_t native_room_generation) {
    if (session_generation != _snapshot.session_generation ||
        _snapshot.session_generation == 0 ||
        _snapshot.startup_terminal ||
        _snapshot.phase != SessionPhase::ConnectingRoom) {
        return RejectStale();
    }

    _snapshot.native_room_generation = native_room_generation;
    _snapshot.room_presentable = true;

    if (_config.startup_mode == StartupMode::PerTrackIndependent &&
        _config.audio_requirement == TrackStartupRequirement::NotRequested &&
        _config.video_requirement == TrackStartupRequirement::NotRequested) {
        _snapshot.phase = SessionPhase::InMeeting;
        _snapshot.startup_outcome = StartupOutcome::Committed;
        _snapshot.startup_committed = true;
        _snapshot.startup_terminal = true;
        _snapshot.operational_ready = true;
        return Accept(kActionPresentRoom | kActionNotifyOperationalReady);
    }

    _snapshot.phase = SessionPhase::StartingLocalMedia;
    return Accept(kActionPresentRoom | kActionStartLocalMedia);
}

TransitionResult MeetingSessionLifecycle::OnBatchMediaPublished(std::uint64_t session_generation) {
    if (session_generation != _snapshot.session_generation ||
        _snapshot.session_generation == 0) {
        return RejectStale(kActionCleanupLateTrack);
    }
    if (_snapshot.startup_terminal) {
        const std::uint32_t actions =
            (_snapshot.startup_outcome == StartupOutcome::Committed)
                ? kActionNone
                : kActionCleanupLateTrack;
        return RejectStale(actions);
    }
    if (_snapshot.phase != SessionPhase::StartingLocalMedia &&
        _snapshot.phase != SessionPhase::Reconnecting) {
        return RejectStale(kActionCleanupLateTrack);
    }

    if (_snapshot.audio_state != TrackStartupState::Skipped) {
        _snapshot.audio_state = TrackStartupState::Ready;
    }
    if (_snapshot.video_state != TrackStartupState::Skipped) {
        _snapshot.video_state = TrackStartupState::Ready;
    }
    _snapshot.startup_outcome = StartupOutcome::Committed;
    _snapshot.startup_committed = true;
    _snapshot.startup_terminal = true;
    _snapshot.listen_only = false;

    if (!_snapshot.reconnect_pending) {
        _snapshot.phase = SessionPhase::InMeeting;
        _snapshot.operational_ready = true;
        return Accept(kActionNotifyOperationalReady);
    }

    _snapshot.operational_ready = false;
    return Accept(kActionNone);
}

TransitionResult MeetingSessionLifecycle::OnBatchMediaFailed(std::uint64_t session_generation) {
    if (session_generation != _snapshot.session_generation ||
        _snapshot.session_generation == 0 ||
        _snapshot.startup_terminal ||
        (_snapshot.phase != SessionPhase::StartingLocalMedia &&
         _snapshot.phase != SessionPhase::Reconnecting)) {
        return RejectStale();
    }

    if (_snapshot.audio_state != TrackStartupState::Skipped) {
        _snapshot.audio_state = TrackStartupState::Failed;
    }
    if (_snapshot.video_state != TrackStartupState::Skipped) {
        _snapshot.video_state = TrackStartupState::Failed;
    }

    if (!_snapshot.encryption_required) {
        _snapshot.startup_outcome = StartupOutcome::DegradedListenOnly;
        _snapshot.startup_committed = true;
        _snapshot.startup_terminal = true;
        _snapshot.listen_only = true;
        _snapshot.allow_auto_resume_media_after_reconnect = false;
        if (!_snapshot.reconnect_pending) {
            _snapshot.phase = SessionPhase::InMeeting;
            _snapshot.operational_ready = true;
            return Accept(kActionNotifyOperationalReady | kActionNotifyDegraded);
        }
        _snapshot.operational_ready = false;
        return Accept(kActionNotifyDegraded);
    }

    _snapshot.startup_outcome = StartupOutcome::Failed;
    _snapshot.startup_terminal = true;
    _snapshot.room_presentable = false;
    _snapshot.startup_committed = false;
    _snapshot.reconnect_pending = false;
    _snapshot.operational_ready = false;
    _snapshot.phase = SessionPhase::RollingBack;
    return Accept(kActionRollbackRoom);
}

TransitionResult MeetingSessionLifecycle::OnTrackStartupResult(
    std::uint64_t session_generation,
    MediaTrackKind track,
    TrackStartupState result,
    bool fatal_encryption_error) {
    if (result != TrackStartupState::Ready &&
        result != TrackStartupState::PermissionDenied &&
        result != TrackStartupState::Failed) {
        return RejectStale();
    }

    const std::uint32_t lateAction =
        (result == TrackStartupState::Ready) ? kActionCleanupLateTrack : kActionNone;

    if (session_generation != _snapshot.session_generation ||
        _snapshot.session_generation == 0 ||
        _snapshot.startup_terminal ||
        (_snapshot.phase != SessionPhase::StartingLocalMedia &&
         _snapshot.phase != SessionPhase::Reconnecting)) {
        return RejectStale(lateAction);
    }

    TrackStartupState& targetState =
        (track == MediaTrackKind::Audio) ? _snapshot.audio_state : _snapshot.video_state;
    TrackStartupState& otherState =
        (track == MediaTrackKind::Audio) ? _snapshot.video_state : _snapshot.audio_state;
    const TrackStartupRequirement targetReq =
        (track == MediaTrackKind::Audio) ? _config.audio_requirement : _config.video_requirement;

    if (targetState != TrackStartupState::Pending) {
        return RejectStale(lateAction);
    }

    targetState = result;

    if (IsFailureTrackState(result) &&
        (targetReq == TrackStartupRequirement::Required ||
         (fatal_encryption_error && _snapshot.encryption_required))) {
        if (otherState == TrackStartupState::Pending) {
            otherState = TrackStartupState::Cancelled;
        }
        _snapshot.startup_outcome = StartupOutcome::Failed;
        _snapshot.startup_terminal = true;
        _snapshot.room_presentable = false;
        _snapshot.startup_committed = false;
        _snapshot.reconnect_pending = false;
        _snapshot.operational_ready = false;
        _snapshot.phase = SessionPhase::RollingBack;
        return Accept(kActionRollbackRoom);
    }

    if (_snapshot.audio_state == TrackStartupState::Pending ||
        _snapshot.video_state == TrackStartupState::Pending) {
        return Accept(kActionNone);
    }

    int readyCount = 0;
    int failedOrDeniedCount = 0;
    const TrackStartupState trackStates[2] = {_snapshot.audio_state, _snapshot.video_state};
    for (const TrackStartupState state : trackStates) {
        if (state == TrackStartupState::Ready) {
            ++readyCount;
        } else if (IsFailureTrackState(state)) {
            ++failedOrDeniedCount;
        }
    }

    if (failedOrDeniedCount == 0) {
        _snapshot.startup_outcome = StartupOutcome::Committed;
    } else if (readyCount > 0) {
        _snapshot.startup_outcome = StartupOutcome::DegradedPartialMedia;
    } else {
        _snapshot.startup_outcome = StartupOutcome::DegradedListenOnly;
        _snapshot.listen_only = true;
        _snapshot.allow_auto_resume_media_after_reconnect = false;
    }
    _snapshot.startup_committed = true;
    _snapshot.startup_terminal = true;

    std::uint32_t actions =
        (_snapshot.startup_outcome != StartupOutcome::Committed) ? kActionNotifyDegraded : kActionNone;
    if (!_snapshot.reconnect_pending) {
        _snapshot.phase = SessionPhase::InMeeting;
        _snapshot.operational_ready = true;
        actions |= kActionNotifyOperationalReady;
    } else {
        _snapshot.operational_ready = false;
    }
    return Accept(actions);
}

TransitionResult MeetingSessionLifecycle::OnReconnecting(std::uint64_t session_generation) {
    if (session_generation != _snapshot.session_generation ||
        _snapshot.session_generation == 0) {
        return RejectStale();
    }
    if (_snapshot.phase == SessionPhase::Reconnecting && _snapshot.reconnect_pending) {
        return RejectIdempotent();
    }
    if (_snapshot.phase != SessionPhase::StartingLocalMedia &&
        _snapshot.phase != SessionPhase::InMeeting &&
        !(_snapshot.phase == SessionPhase::Reconnecting && !_snapshot.reconnect_pending)) {
        return RejectStale();
    }

    _snapshot.reconnect_pending = true;
    _snapshot.phase = SessionPhase::Reconnecting;
    _snapshot.operational_ready = false;
    _snapshot.native_room_generation = 0;

    std::uint32_t actions = kActionNone;
    if (_config.reconnect_policy == ReconnectMediaPolicy::MuteOnReconnect) {
        actions |= kActionStopAndMuteLocalMedia;
        _snapshot.allow_auto_resume_media_after_reconnect = false;

        if (!_snapshot.startup_terminal) {
            const bool pendingAudioRequired =
                _snapshot.audio_state == TrackStartupState::Pending &&
                _config.audio_requirement == TrackStartupRequirement::Required;
            const bool pendingVideoRequired =
                _snapshot.video_state == TrackStartupState::Pending &&
                _config.video_requirement == TrackStartupRequirement::Required;
            if (pendingAudioRequired || pendingVideoRequired) {
                if (_snapshot.audio_state == TrackStartupState::Pending) {
                    _snapshot.audio_state = TrackStartupState::Cancelled;
                }
                if (_snapshot.video_state == TrackStartupState::Pending) {
                    _snapshot.video_state = TrackStartupState::Cancelled;
                }
                _snapshot.startup_outcome = StartupOutcome::Failed;
                _snapshot.startup_terminal = true;
                _snapshot.room_presentable = false;
                _snapshot.startup_committed = false;
                _snapshot.reconnect_pending = false;
                _snapshot.operational_ready = false;
                _snapshot.phase = SessionPhase::RollingBack;
                return Accept(actions | kActionRollbackRoom);
            }

            if (_snapshot.audio_state == TrackStartupState::Pending) {
                _snapshot.audio_state = TrackStartupState::Cancelled;
            }
            if (_snapshot.video_state == TrackStartupState::Pending) {
                _snapshot.video_state = TrackStartupState::Cancelled;
            }
            const bool anyReady =
                _snapshot.audio_state == TrackStartupState::Ready ||
                _snapshot.video_state == TrackStartupState::Ready;
            _snapshot.startup_outcome =
                anyReady ? StartupOutcome::DegradedPartialMedia : StartupOutcome::DegradedListenOnly;
            _snapshot.startup_committed = true;
            _snapshot.startup_terminal = true;
            // Keep listen_only = false for MuteOnReconnect so user can explicitly
            // re-enable microphone or camera after the reconnect finishes.
        }
    }

    return Accept(actions);
}

TransitionResult MeetingSessionLifecycle::OnReconnected(
    std::uint64_t session_generation,
    std::uint64_t native_room_generation) {
    if (session_generation != _snapshot.session_generation ||
        _snapshot.session_generation == 0) {
        return RejectStale();
    }
    if (_snapshot.phase != SessionPhase::Reconnecting ||
        (!_snapshot.reconnect_pending && !_snapshot.startup_committed)) {
        return RejectIdempotent();
    }

    _snapshot.reconnect_pending = false;
    if (native_room_generation != 0) {
        _snapshot.native_room_generation = native_room_generation;
    }

    if (_snapshot.startup_committed) {
        _snapshot.phase = SessionPhase::InMeeting;
        _snapshot.operational_ready = true;
        std::uint32_t actions = kActionNotifyOperationalReady;
        if (_config.reconnect_policy == ReconnectMediaPolicy::MuteOnReconnect) {
            actions |= kActionStopAndMuteLocalMedia;
        }
        return Accept(actions);
    }

    _snapshot.operational_ready = false;
    return Accept(kActionNone);
}

TransitionResult MeetingSessionLifecycle::TransitionToLeaving(std::uint64_t session_generation) {
    if (session_generation != _snapshot.session_generation ||
        _snapshot.session_generation == 0) {
        return RejectStale();
    }
    if (_snapshot.phase == SessionPhase::Idle ||
        _snapshot.phase == SessionPhase::Leaving ||
        _snapshot.phase == SessionPhase::RollingBack ||
        _snapshot.phase == SessionPhase::Failed) {
        return RejectIdempotent();
    }

    if (!_snapshot.startup_terminal) {
        if (_snapshot.audio_state == TrackStartupState::Pending) {
            _snapshot.audio_state = TrackStartupState::Cancelled;
        }
        if (_snapshot.video_state == TrackStartupState::Pending) {
            _snapshot.video_state = TrackStartupState::Cancelled;
        }
        _snapshot.startup_outcome = StartupOutcome::Cancelled;
        _snapshot.startup_terminal = true;
    }

    _snapshot.room_presentable = false;
    _snapshot.startup_committed = false;
    _snapshot.reconnect_pending = false;
    _snapshot.operational_ready = false;
    _snapshot.phase = SessionPhase::Leaving;
    return Accept(kActionTeardownSession);
}

TransitionResult MeetingSessionLifecycle::OnCancelOrLeave(std::uint64_t session_generation) {
    return TransitionToLeaving(session_generation);
}

TransitionResult MeetingSessionLifecycle::OnDisconnected(std::uint64_t session_generation) {
    return TransitionToLeaving(session_generation);
}

TransitionResult MeetingSessionLifecycle::CompleteTeardown(std::uint64_t session_generation) {
    if (session_generation != _snapshot.session_generation ||
        _snapshot.session_generation == 0) {
        return RejectStale();
    }
    if (_snapshot.phase == SessionPhase::RollingBack) {
        _snapshot.phase = SessionPhase::Failed;
        _snapshot.operational_ready = false;
        _snapshot.reconnect_pending = false;
        _snapshot.room_presentable = false;
        return Accept(kActionNotifySessionEnded);
    }
    if (_snapshot.phase == SessionPhase::Leaving) {
        _snapshot.phase = SessionPhase::Idle;
        _snapshot.operational_ready = false;
        _snapshot.reconnect_pending = false;
        _snapshot.room_presentable = false;
        return Accept(kActionNotifySessionEnded);
    }
    return RejectIdempotent();
}

void MeetingSessionLifecycle::ForceSyncForHostTest(
    const SessionStartConfig& config,
    SessionPhase phase,
    StartupOutcome outcome,
    bool reconnect_pending,
    bool listen_only) {
    _config = config;
    _snapshot = {};
    _snapshot.session_generation = config.session_generation;
    _snapshot.phase = phase;
    _snapshot.startup_outcome = outcome;
    _snapshot.encryption_required = config.encryption_required;
    _snapshot.reconnect_pending = reconnect_pending;
    _snapshot.listen_only = listen_only;
    _snapshot.allow_auto_resume_media_after_reconnect =
        (config.reconnect_policy == ReconnectMediaPolicy::PreserveIntent) && !listen_only;

    const bool activePhase =
        phase == SessionPhase::RoomConnected ||
        phase == SessionPhase::StartingLocalMedia ||
        phase == SessionPhase::InMeeting ||
        phase == SessionPhase::Reconnecting;
    _snapshot.room_presentable = activePhase;

    const bool committed =
        outcome == StartupOutcome::Committed ||
        outcome == StartupOutcome::DegradedPartialMedia ||
        outcome == StartupOutcome::DegradedListenOnly;
    _snapshot.startup_committed = committed;
    _snapshot.startup_terminal = (outcome != StartupOutcome::Pending);
    _snapshot.operational_ready = committed && !reconnect_pending && phase == SessionPhase::InMeeting;

    if (outcome == StartupOutcome::Committed) {
        _snapshot.audio_state = config.audio_requirement == TrackStartupRequirement::NotRequested
            ? TrackStartupState::Skipped
            : TrackStartupState::Ready;
        _snapshot.video_state = config.video_requirement == TrackStartupRequirement::NotRequested
            ? TrackStartupState::Skipped
            : TrackStartupState::Ready;
    } else if (outcome == StartupOutcome::DegradedListenOnly) {
        _snapshot.audio_state = config.audio_requirement == TrackStartupRequirement::NotRequested
            ? TrackStartupState::Skipped
            : TrackStartupState::Failed;
        _snapshot.video_state = config.video_requirement == TrackStartupRequirement::NotRequested
            ? TrackStartupState::Skipped
            : TrackStartupState::Failed;
    } else {
        _snapshot.audio_state = InitialTrackState(config.audio_requirement);
        _snapshot.video_state = InitialTrackState(config.video_requirement);
    }
}

} // namespace cohavora::session
