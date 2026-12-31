// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/meeting_session_lifecycle.h"
#include "src/core/meeting_startup_transaction.h"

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

void CancelPendingTracks(SessionLifecycleSnapshot& snapshot) {
    if (snapshot.audio_state == TrackStartupState::Pending) {
        snapshot.audio_state = TrackStartupState::Cancelled;
    }
    if (snapshot.video_state == TrackStartupState::Pending) {
        snapshot.video_state = TrackStartupState::Cancelled;
    }
}

std::uint32_t FailStartup(SessionLifecycleSnapshot& snapshot) {
    CancelPendingTracks(snapshot);
    snapshot.startup_outcome = StartupOutcome::Failed;
    snapshot.startup_terminal = true;
    snapshot.room_presentable = false;
    snapshot.startup_committed = false;
    snapshot.reconnect_pending = false;
    snapshot.operational_ready = false;
    snapshot.phase = SessionPhase::RollingBack;
    return kActionRollbackRoom;
}

std::uint32_t CommitStartup(
    SessionLifecycleSnapshot& snapshot,
    StartupOutcome outcome,
    bool muted_for_reconnect = false) {
    snapshot.startup_outcome = outcome;
    snapshot.startup_committed = true;
    snapshot.startup_terminal = true;
    // A reconnect mute can be reversed explicitly after transport recovery.
    snapshot.listen_only = !muted_for_reconnect && outcome == StartupOutcome::DegradedListenOnly;
    if (snapshot.listen_only) {
        snapshot.allow_auto_resume_media_after_reconnect = false;
    }
    std::uint32_t actions = !muted_for_reconnect && outcome != StartupOutcome::Committed
        ? kActionNotifyDegraded : kActionNone;
    snapshot.operational_ready = !snapshot.reconnect_pending;
    if (snapshot.operational_ready) {
        snapshot.phase = SessionPhase::InMeeting;
        actions |= kActionNotifyOperationalReady;
    }
    return actions;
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
    if (config.session_generation == 0 || config.session_generation < _snapshot.session_generation) {
        return RejectStale();
    }
    if (config.session_generation == _snapshot.session_generation) {
        return RejectIdempotent();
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
    return Accept(FailStartup(_snapshot));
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
        return Accept(kActionPresentRoom | CommitStartup(_snapshot, StartupOutcome::Committed));
    }

    _snapshot.phase = SessionPhase::StartingLocalMedia;
    return Accept(kActionPresentRoom | kActionStartLocalMedia);
}

TransitionResult MeetingSessionLifecycle::OnBatchMediaPublished(std::uint64_t session_generation) {
    return OnStartupResult(session_generation, std::nullopt, TrackStartupState::Ready, false);
}

TransitionResult MeetingSessionLifecycle::OnBatchMediaFailed(std::uint64_t session_generation) {
    return OnStartupResult(session_generation, std::nullopt, TrackStartupState::Failed, false);
}

TransitionResult MeetingSessionLifecycle::OnTrackStartupResult(
    std::uint64_t session_generation,
    MediaTrackKind track,
    TrackStartupState result,
    bool fatal_encryption_error) {
    return OnStartupResult(session_generation, track, result, fatal_encryption_error);
}

TransitionResult MeetingSessionLifecycle::OnStartupResult(
    std::uint64_t session_generation,
    std::optional<MediaTrackKind> track,
    TrackStartupState result,
    bool fatal_encryption_error) {
    switch (ClassifyStartupCompletion(_snapshot, _config.startup_mode, session_generation, track, result)) {
    case StartupCompletion::Duplicate:
        return RejectIdempotent();
    case StartupCompletion::RetireLateTrack:
        return RejectStale(kActionCleanupLateTrack);
    case StartupCompletion::Reject:
        return RejectStale();
    case StartupCompletion::Accept:
        break;
    }

    if (!track) {
        if (_snapshot.audio_state == TrackStartupState::Pending) _snapshot.audio_state = result;
        if (_snapshot.video_state == TrackStartupState::Pending) _snapshot.video_state = result;
        if (result == TrackStartupState::Ready) {
            return Accept(CommitStartup(_snapshot, StartupOutcome::Committed));
        }
        if (_snapshot.encryption_required ||
            _config.audio_requirement == TrackStartupRequirement::Required ||
            _config.video_requirement == TrackStartupRequirement::Required) {
            return Accept(FailStartup(_snapshot));
        }
        return Accept(CommitStartup(_snapshot, StartupOutcome::DegradedListenOnly));
    }

    const bool audio = *track == MediaTrackKind::Audio;
    auto& targetState = audio ? _snapshot.audio_state : _snapshot.video_state;
    const auto targetReq = audio ? _config.audio_requirement : _config.video_requirement;
    targetState = result;

    if (IsFailureTrackState(result) &&
        (targetReq == TrackStartupRequirement::Required ||
         (fatal_encryption_error && _snapshot.encryption_required))) {
        return Accept(FailStartup(_snapshot));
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

    const auto outcome = failedOrDeniedCount == 0 ? StartupOutcome::Committed
        : readyCount > 0 ? StartupOutcome::DegradedPartialMedia : StartupOutcome::DegradedListenOnly;
    return Accept(CommitStartup(_snapshot, outcome));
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
                return Accept(actions | FailStartup(_snapshot));
            }

            CancelPendingTracks(_snapshot);
            const bool anyReady =
                _snapshot.audio_state == TrackStartupState::Ready ||
                _snapshot.video_state == TrackStartupState::Ready;
            const auto outcome =
                anyReady ? StartupOutcome::DegradedPartialMedia : StartupOutcome::DegradedListenOnly;
            actions |= CommitStartup(_snapshot, outcome, /*muted_for_reconnect=*/true);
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
        CancelPendingTracks(_snapshot);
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

} // namespace cohavora::session
