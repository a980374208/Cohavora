// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/meeting_session_lifecycle.h"

#include <optional>

namespace cohavora::session {

enum class StartupCompletion {
    Accept,
    Duplicate,
    Reject,
    RetireLateTrack,
};

// Each generation starts one batch (no track) or one task per requested track.
// The lifecycle snapshot is the sole record of which results it still awaits.
// RetireLateTrack applies only to the resource returned by this completion.
[[nodiscard]] inline StartupCompletion ClassifyStartupCompletion(
    const SessionLifecycleSnapshot& snapshot,
    StartupMode mode,
    std::uint64_t generation,
    std::optional<MediaTrackKind> track,
    TrackStartupState result) {
    const bool ready = result == TrackStartupState::Ready;
    const bool failed = result == TrackStartupState::Failed ||
        (track && result == TrackStartupState::PermissionDenied);
    if (!ready && !failed) {
        return StartupCompletion::Reject;
    }
    if (track && *track != MediaTrackKind::Audio && *track != MediaTrackKind::Video) {
        return StartupCompletion::Reject;
    }

    const auto late = ready ? StartupCompletion::RetireLateTrack : StartupCompletion::Reject;
    if (generation == 0 || generation != snapshot.session_generation) {
        return late;
    }
    if (mode != (track ? StartupMode::PerTrackIndependent : StartupMode::BatchAllOrNothing)) {
        return StartupCompletion::Reject;
    }

    // Repeated Ready may refer to an adopted source, even while another track
    // or the transport is still pending. Cleanup would mute the live source.
    if (track) {
        const auto state = *track == MediaTrackKind::Audio ? snapshot.audio_state : snapshot.video_state;
        if (snapshot.room_presentable && state == result) {
            return StartupCompletion::Duplicate;
        }
        if (state != TrackStartupState::Pending) {
            return late;
        }
    } else if (ready && snapshot.startup_committed &&
               snapshot.startup_outcome == StartupOutcome::Committed) {
        return StartupCompletion::Duplicate;
    }

    if (snapshot.startup_terminal ||
        (snapshot.phase != SessionPhase::StartingLocalMedia &&
         snapshot.phase != SessionPhase::Reconnecting)) {
        return late;
    }
    return StartupCompletion::Accept;
}

} // namespace cohavora::session
