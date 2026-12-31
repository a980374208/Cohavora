// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/meeting_media_intent.h"

#include <algorithm>
#include <utility>

namespace cohavora::media {
namespace {

constexpr std::uint32_t kMicHardBlockMask =
    kInterruptSystemSuspend | kInterruptMicUnavailable | kInterruptNetworkReconnect;

constexpr std::uint32_t kMicBlockMask =
    kMicHardBlockMask | kInterruptAudioFocusTransient | kInterruptAudioFocusPermanent;

constexpr std::uint32_t kCamOtherHardBlockMask =
    kInterruptSystemSuspend | kInterruptAppBackground | kInterruptNetworkReconnect;

constexpr std::uint32_t kCamBlockMask =
    kCamOtherHardBlockMask | kInterruptCameraUnavailable;

constexpr std::uint32_t kShareBlockMask =
    kInterruptSystemSuspend | kInterruptSystemCall |
    kInterruptAudioFocusTransient | kInterruptAudioFocusPermanent;

bool ContainsCamera(
    const std::vector<std::string>& available_camera_ids,
    const std::string& id) {
    if (id.empty()) {
        return false;
    }
    return std::find(available_camera_ids.begin(), available_camera_ids.end(), id) !=
        available_camera_ids.end();
}

std::string SelectCameraId(
    const std::vector<std::string>& available_camera_ids,
    const std::string& preferred_camera_id) {
    if (available_camera_ids.empty()) {
        return {};
    }
    if (ContainsCamera(available_camera_ids, preferred_camera_id)) {
        return preferred_camera_id;
    }
    return available_camera_ids.front();
}

} // namespace

void MeetingMediaIntentController::Reset() {
    const auto stale = _snapshot.stale_event_count;
    _snapshot = MediaIntentSnapshot{};
    _snapshot.stale_event_count = stale;
}

bool MeetingMediaIntentController::IsCurrentGeneration(std::uint64_t session_generation) const {
    return session_generation != 0 &&
        _snapshot.session_generation != 0 &&
        _snapshot.session_generation == session_generation;
}

MediaIntentTransition MeetingMediaIntentController::RejectStale() {
    ++_snapshot.stale_event_count;
    return MediaIntentTransition{
        false,
        kMediaActionNone,
        _snapshot,
    };
}

MediaIntentTransition MeetingMediaIntentController::Accept(std::uint32_t actions) {
    return MediaIntentTransition{
        true,
        actions,
        _snapshot,
    };
}

void MeetingMediaIntentController::ResetShareFields() {
    _snapshot.share_active = false;
    _snapshot.share_user_paused = false;
    _snapshot.share_system_paused = false;
    _snapshot.share_effective_paused = false;
    _snapshot.share_auto_resume_permitted = false;
    // The revision belongs to the meeting. A stopped share can still deliver
    // callbacks after the next share has requested its first quality change.
    _snapshot.requested_share_quality = 0;
    _snapshot.effective_share_quality = 0;
    _snapshot.share_quality_status = ShareQualityStatus::Idle;
}

MediaIntentTransition MeetingMediaIntentController::BeginSession(
    std::uint64_t session_generation,
    cohavora::session::ReconnectMediaPolicy reconnect_policy,
    bool initial_mic_desired,
    bool initial_cam_desired,
    std::string preferred_camera_id) {
    if (session_generation == 0) {
        return RejectStale();
    }
    const auto stale = _snapshot.stale_event_count;
    _snapshot = MediaIntentSnapshot{};
    _snapshot.stale_event_count = stale;
    _snapshot.session_generation = session_generation;
    _snapshot.reconnect_policy = reconnect_policy;
    _snapshot.mic_desired = initial_mic_desired;
    _snapshot.mic_effective = initial_mic_desired;
    _snapshot.mic_prep_state = PrepAttemptState::NotStarted;
    _snapshot.mic_mute_revision = 1;
    _snapshot.applied_mic_mute_revision = 0;
    _snapshot.cam_desired = initial_cam_desired;
    _snapshot.cam_effective = initial_cam_desired;
    _snapshot.cam_prep_state = PrepAttemptState::NotStarted;
    _snapshot.cam_mute_revision = 1;
    _snapshot.applied_cam_mute_revision = 0;
    _snapshot.preferred_camera_id = preferred_camera_id;
    _snapshot.selected_camera_id = std::move(preferred_camera_id);
    return Accept(kMediaActionNone);
}

MediaIntentTransition MeetingMediaIntentController::SetUserMicDesired(
    std::uint64_t session_generation,
    bool desired) {
    if (!IsCurrentGeneration(session_generation)) {
        return RejectStale();
    }
    ++_snapshot.mic_mute_revision;
    if (!desired) {
        // Explicit user mute cancels any pending interruption auto-resume.
        _snapshot.mic_desired = false;
        _snapshot.mic_effective = false;
        _snapshot.mic_suspended_by_system = false;
        _snapshot.mic_auto_resume_permitted = false;
        return Accept(kMediaActionNone);
    }
    _snapshot.mic_desired = true;
    const bool hasFocusInterruption =
        (_snapshot.active_interrupts &
            (kInterruptAudioFocusTransient | kInterruptAudioFocusPermanent)) != 0;
    const bool hasHardBlocker =
        (_snapshot.active_interrupts & kMicHardBlockMask) != 0;
    if (hasFocusInterruption && !hasHardBlocker) {
        _snapshot.active_interrupts &=
            ~(kInterruptAudioFocusTransient | kInterruptAudioFocusPermanent);
        _snapshot.mic_effective = true;
        _snapshot.mic_suspended_by_system = false;
        _snapshot.mic_auto_resume_permitted = false;
    } else if (!hasHardBlocker) {
        _snapshot.mic_effective = true;
        _snapshot.mic_suspended_by_system = false;
        _snapshot.mic_auto_resume_permitted = false;
    } else {
        _snapshot.mic_effective = false;
        _snapshot.mic_suspended_by_system = true;
        _snapshot.mic_auto_resume_permitted = true;
    }
    return Accept(kMediaActionNone);
}

MediaIntentTransition MeetingMediaIntentController::SetUserCamDesired(
    std::uint64_t session_generation,
    bool desired,
    std::optional<std::string> preferred_camera_id) {
    if (!IsCurrentGeneration(session_generation)) {
        return RejectStale();
    }
    ++_snapshot.cam_mute_revision;
    if (preferred_camera_id.has_value()) {
        _snapshot.preferred_camera_id = *preferred_camera_id;
        if (!preferred_camera_id->empty()) {
            _snapshot.selected_camera_id = *preferred_camera_id;
        }
    }
    if (!desired) {
        // Explicit camera off cancels pending background/sleep/hotplug recovery.
        _snapshot.cam_desired = false;
        _snapshot.cam_effective = false;
        _snapshot.cam_suspended_by_system = false;
        _snapshot.cam_auto_resume_permitted = false;
        return Accept(kMediaActionNone);
    }
    _snapshot.cam_desired = true;
    if ((_snapshot.active_interrupts & kCamBlockMask) == 0) {
        _snapshot.cam_effective = true;
        _snapshot.cam_suspended_by_system = false;
        _snapshot.cam_auto_resume_permitted = false;
    } else {
        _snapshot.cam_effective = false;
        _snapshot.cam_suspended_by_system = true;
        _snapshot.cam_auto_resume_permitted = true;
    }
    return Accept(kMediaActionNone);
}

MediaIntentTransition MeetingMediaIntentController::OnPermissionDenied(
    std::uint64_t session_generation,
    bool is_video) {
    if (!IsCurrentGeneration(session_generation)) {
        return RejectStale();
    }
    if (is_video) {
        _snapshot.cam_desired = false;
        _snapshot.cam_effective = false;
        _snapshot.cam_suspended_by_system = false;
        _snapshot.cam_auto_resume_permitted = false;
        ++_snapshot.cam_mute_revision;
    } else {
        _snapshot.mic_desired = false;
        _snapshot.mic_effective = false;
        _snapshot.mic_suspended_by_system = false;
        _snapshot.mic_auto_resume_permitted = false;
        ++_snapshot.mic_mute_revision;
    }
    return Accept(kMediaActionNone);
}

MediaIntentTransition MeetingMediaIntentController::OnSystemInterrupt(
    std::uint64_t session_generation,
    std::uint32_t reasons,
    bool pause_share_on_interrupt) {
    if (!IsCurrentGeneration(session_generation)) {
        return RejectStale();
    }
    if (reasons == kInterruptNone) {
        return Accept(kMediaActionNone);
    }

    std::uint32_t actions = kMediaActionNone;
    _snapshot.active_interrupts |= reasons;

    if ((reasons & kInterruptAudioFocusPermanent) != 0) {
        if (_snapshot.mic_effective) {
            actions |= kMediaActionSuspendMic;
        }
        // Permanent audio focus loss revokes desired mic so focus regain won't unmute.
        if (_snapshot.mic_desired || _snapshot.mic_effective ||
            _snapshot.mic_suspended_by_system || _snapshot.mic_auto_resume_permitted) {
            ++_snapshot.mic_mute_revision;
        }
        _snapshot.mic_desired = false;
        _snapshot.mic_effective = false;
        _snapshot.mic_suspended_by_system = false;
        _snapshot.mic_auto_resume_permitted = false;
    } else if ((reasons & (kInterruptSystemSuspend | kInterruptAudioFocusTransient | kInterruptMicUnavailable)) != 0) {
        if (_snapshot.mic_effective || (_snapshot.mic_desired && !_snapshot.mic_suspended_by_system)) {
            if (_snapshot.mic_effective) {
                actions |= kMediaActionSuspendMic;
                ++_snapshot.mic_mute_revision;
            }
            _snapshot.mic_effective = false;
            _snapshot.mic_suspended_by_system = true;
            if ((_snapshot.active_interrupts & kInterruptAudioFocusPermanent) == 0) {
                _snapshot.mic_auto_resume_permitted = true;
            }
        }
    }

    if ((reasons & (kInterruptSystemSuspend | kInterruptAppBackground | kInterruptCameraUnavailable)) != 0) {
        if (_snapshot.cam_effective || (_snapshot.cam_desired && !_snapshot.cam_suspended_by_system)) {
            if (_snapshot.cam_effective) {
                actions |= kMediaActionSuspendCam;
                ++_snapshot.cam_mute_revision;
            }
            _snapshot.cam_effective = false;
            _snapshot.cam_suspended_by_system = true;
            _snapshot.cam_auto_resume_permitted = true;
        }
    }

    const bool affectsShare =
        (reasons & kInterruptSystemSuspend) != 0 ||
        (pause_share_on_interrupt &&
            (reasons & (kInterruptSystemCall | kInterruptAudioFocusTransient | kInterruptAudioFocusPermanent)) != 0);
    if (affectsShare && _snapshot.share_active) {
        _snapshot.share_system_paused = true;
        if ((reasons & kInterruptAudioFocusPermanent) != 0) {
            _snapshot.share_auto_resume_permitted = false;
        } else if (!_snapshot.share_user_paused &&
                   (_snapshot.active_interrupts & kInterruptAudioFocusPermanent) == 0) {
            _snapshot.share_auto_resume_permitted = true;
        } else {
            _snapshot.share_auto_resume_permitted = false;
        }
        if (!_snapshot.share_effective_paused) {
            _snapshot.share_effective_paused = true;
            actions |= kMediaActionPauseShare;
        }
    }

    return Accept(actions);
}

MediaIntentTransition MeetingMediaIntentController::OnSystemResume(
    std::uint64_t session_generation,
    std::uint32_t reasons) {
    if (!IsCurrentGeneration(session_generation)) {
        return RejectStale();
    }
    if (reasons == kInterruptNone) {
        return Accept(kMediaActionNone);
    }

    std::uint32_t actions = kMediaActionNone;
    _snapshot.active_interrupts &= ~reasons;

    if (_snapshot.mic_suspended_by_system &&
        (_snapshot.active_interrupts & kMicBlockMask) == 0) {
        const bool canResumeMic = _snapshot.mic_desired && _snapshot.mic_auto_resume_permitted;
        _snapshot.mic_suspended_by_system = false;
        _snapshot.mic_auto_resume_permitted = false;
        if (canResumeMic) {
            _snapshot.mic_effective = true;
            ++_snapshot.mic_mute_revision;
            actions |= kMediaActionResumeMic;
        }
    }

    if (_snapshot.cam_suspended_by_system &&
        (_snapshot.active_interrupts & kCamBlockMask) == 0) {
        const bool canResumeCam = _snapshot.cam_desired && _snapshot.cam_auto_resume_permitted;
        _snapshot.cam_suspended_by_system = false;
        _snapshot.cam_auto_resume_permitted = false;
        if (canResumeCam) {
            _snapshot.cam_effective = true;
            ++_snapshot.cam_mute_revision;
            actions |= ((reasons & kInterruptCameraUnavailable) != 0)
                ? kMediaActionRecoverCamera
                : kMediaActionResumeCam;
        }
    }

    if (_snapshot.share_active &&
        _snapshot.share_system_paused &&
        (_snapshot.active_interrupts & kShareBlockMask) == 0) {
        _snapshot.share_system_paused = false;
        if (!_snapshot.share_user_paused && _snapshot.share_auto_resume_permitted) {
            _snapshot.share_auto_resume_permitted = false;
            if (_snapshot.share_effective_paused) {
                _snapshot.share_effective_paused = false;
                actions |= kMediaActionResumeShare;
            }
        } else {
            _snapshot.share_auto_resume_permitted = false;
        }
    }

    return Accept(actions);
}

MediaIntentTransition MeetingMediaIntentController::OnCameraDevicesChanged(
    std::uint64_t session_generation,
    const std::vector<std::string>& available_camera_ids,
    const std::string& active_camera_id) {
    if (!IsCurrentGeneration(session_generation)) {
        return RejectStale();
    }

    std::uint32_t actions = kMediaActionNone;
    const bool activeUnplugged =
        !active_camera_id.empty() && !ContainsCamera(available_camera_ids, active_camera_id);

    if (activeUnplugged) {
        if (!_snapshot.cam_desired) {
            if (_snapshot.cam_effective) {
                actions |= kMediaActionSuspendCam;
                ++_snapshot.cam_mute_revision;
            }
            _snapshot.cam_effective = false;
            _snapshot.cam_suspended_by_system = false;
            _snapshot.cam_auto_resume_permitted = false;
            _snapshot.selected_camera_id.clear();
            return Accept(actions);
        }

        actions |= kMediaActionSuspendCam;
        _snapshot.cam_effective = false;
        ++_snapshot.cam_mute_revision;
        const std::string replacement =
            SelectCameraId(available_camera_ids, _snapshot.preferred_camera_id);
        const bool hardOtherBlocker =
            (_snapshot.active_interrupts & kCamOtherHardBlockMask) != 0;
        if (!replacement.empty() && !hardOtherBlocker) {
            _snapshot.active_interrupts &= ~kInterruptCameraUnavailable;
            _snapshot.selected_camera_id = replacement;
            _snapshot.cam_effective = true;
            _snapshot.cam_suspended_by_system = false;
            _snapshot.cam_auto_resume_permitted = false;
            actions |= kMediaActionRecoverCamera;
        } else {
            if (replacement.empty()) {
                _snapshot.active_interrupts |= kInterruptCameraUnavailable;
            }
            _snapshot.cam_suspended_by_system = true;
            _snapshot.cam_auto_resume_permitted = true;
            _snapshot.selected_camera_id.clear();
        }
        return Accept(actions);
    }

    if (_snapshot.cam_desired &&
        ((_snapshot.active_interrupts & kInterruptCameraUnavailable) != 0 ||
            (active_camera_id.empty() && _snapshot.cam_suspended_by_system &&
                _snapshot.cam_auto_resume_permitted))) {
        if (!available_camera_ids.empty()) {
            _snapshot.active_interrupts &= ~kInterruptCameraUnavailable;
            if ((_snapshot.active_interrupts & kCamOtherHardBlockMask) == 0 &&
                _snapshot.cam_auto_resume_permitted) {
                _snapshot.selected_camera_id =
                    SelectCameraId(available_camera_ids, _snapshot.preferred_camera_id);
                _snapshot.cam_effective = true;
                _snapshot.cam_suspended_by_system = false;
                _snapshot.cam_auto_resume_permitted = false;
                ++_snapshot.cam_mute_revision;
                actions |= kMediaActionRecoverCamera;
            }
        }
        return Accept(actions);
    }

    if (available_camera_ids.empty() && _snapshot.cam_desired && !_snapshot.cam_effective) {
        _snapshot.active_interrupts |= kInterruptCameraUnavailable;
    }

    return Accept(actions);
}

MediaIntentTransition MeetingMediaIntentController::OnShareStarted(
    std::uint64_t session_generation,
    std::int32_t initial_quality_code) {
    if (!IsCurrentGeneration(session_generation)) {
        return RejectStale();
    }
    _snapshot.share_active = true;
    _snapshot.share_user_paused = false;
    _snapshot.share_system_paused = false;
    _snapshot.share_effective_paused = false;
    _snapshot.share_auto_resume_permitted = false;
    _snapshot.requested_share_quality = initial_quality_code;
    _snapshot.effective_share_quality = initial_quality_code;
    _snapshot.share_quality_status = ShareQualityStatus::Applied;
    return Accept(kMediaActionNone);
}

MediaIntentTransition MeetingMediaIntentController::OnShareStopped(
    std::uint64_t session_generation) {
    if (!IsCurrentGeneration(session_generation)) {
        return RejectStale();
    }
    ResetShareFields();
    return Accept(kMediaActionNone);
}

MediaIntentTransition MeetingMediaIntentController::SetUserSharePaused(
    std::uint64_t session_generation,
    bool paused) {
    if (!IsCurrentGeneration(session_generation) || !_snapshot.share_active) {
        return RejectStale();
    }
    std::uint32_t actions = kMediaActionNone;
    if (paused) {
        _snapshot.share_user_paused = true;
        _snapshot.share_auto_resume_permitted = false;
        if (!_snapshot.share_effective_paused) {
            _snapshot.share_effective_paused = true;
            actions |= kMediaActionPauseShare;
        }
    } else {
        _snapshot.share_user_paused = false;
        _snapshot.share_system_paused = false;
        _snapshot.share_auto_resume_permitted = false;
        if (_snapshot.share_effective_paused) {
            _snapshot.share_effective_paused = false;
            actions |= kMediaActionResumeShare;
        }
    }
    return Accept(actions);
}

MediaIntentTransition MeetingMediaIntentController::RequestShareQuality(
    std::uint64_t session_generation,
    std::int32_t quality_code) {
    if (!IsCurrentGeneration(session_generation) || !_snapshot.share_active ||
        _snapshot.share_quality_revision == UINT64_MAX) {
        return RejectStale();
    }
    ++_snapshot.share_quality_revision;
    _snapshot.requested_share_quality = quality_code;
    _snapshot.share_quality_status = ShareQualityStatus::Pending;
    return Accept(kMediaActionApplyShareQuality);
}

MediaIntentTransition MeetingMediaIntentController::OnShareQualityResult(
    std::uint64_t session_generation,
    std::uint64_t revision,
    std::int32_t applied_quality_code,
    ShareQualityStatus status) {
    if (!IsCurrentGeneration(session_generation) ||
        !_snapshot.share_active ||
        _snapshot.share_quality_status != ShareQualityStatus::Pending ||
        revision == 0 || revision != _snapshot.share_quality_revision) {
        return RejectStale();
    }

    std::uint32_t actions = kMediaActionNone;
    if (status == ShareQualityStatus::Applied || status == ShareQualityStatus::Fallback) {
        _snapshot.effective_share_quality = applied_quality_code;
    } else if (status == ShareQualityStatus::Rejected) {
        _snapshot.requested_share_quality = _snapshot.effective_share_quality;
        actions |= kMediaActionRollbackShareQuality;
    } else {
        return RejectStale();
    }
    _snapshot.share_quality_status = status;
    return Accept(actions);
}

MediaIntentTransition MeetingMediaIntentController::OnReconnectStarted(
    std::uint64_t session_generation) {
    if (!IsCurrentGeneration(session_generation)) {
        return RejectStale();
    }
    std::uint32_t actions = kMediaActionNone;
    _snapshot.active_interrupts |= kInterruptNetworkReconnect;

    if (_snapshot.reconnect_policy == cohavora::session::ReconnectMediaPolicy::MuteOnReconnect) {
        if (_snapshot.mic_effective) {
            actions |= kMediaActionSuspendMic;
        }
        if (_snapshot.mic_desired || _snapshot.mic_effective ||
            _snapshot.mic_suspended_by_system || _snapshot.mic_auto_resume_permitted) {
            ++_snapshot.mic_mute_revision;
        }
        if (_snapshot.cam_effective) {
            actions |= kMediaActionSuspendCam;
        }
        if (_snapshot.cam_desired || _snapshot.cam_effective ||
            _snapshot.cam_suspended_by_system || _snapshot.cam_auto_resume_permitted) {
            ++_snapshot.cam_mute_revision;
        }
        _snapshot.mic_desired = false;
        _snapshot.mic_effective = false;
        _snapshot.mic_suspended_by_system = false;
        _snapshot.mic_auto_resume_permitted = false;
        _snapshot.cam_desired = false;
        _snapshot.cam_effective = false;
        _snapshot.cam_suspended_by_system = false;
        _snapshot.cam_auto_resume_permitted = false;
    } else {
        if (_snapshot.mic_effective || (_snapshot.mic_desired && !_snapshot.mic_suspended_by_system)) {
            if (_snapshot.mic_effective) {
                actions |= kMediaActionSuspendMic;
                ++_snapshot.mic_mute_revision;
            }
            _snapshot.mic_effective = false;
            _snapshot.mic_suspended_by_system = true;
            if ((_snapshot.active_interrupts & kInterruptAudioFocusPermanent) == 0) {
                _snapshot.mic_auto_resume_permitted = true;
            }
        }
        if (_snapshot.cam_effective || (_snapshot.cam_desired && !_snapshot.cam_suspended_by_system)) {
            if (_snapshot.cam_effective) {
                actions |= kMediaActionSuspendCam;
                ++_snapshot.cam_mute_revision;
            }
            _snapshot.cam_effective = false;
            _snapshot.cam_suspended_by_system = true;
            _snapshot.cam_auto_resume_permitted = true;
        }
    }

    return Accept(actions);
}

MediaIntentTransition MeetingMediaIntentController::OnReconnected(
    std::uint64_t session_generation) {
    return OnSystemResume(session_generation, kInterruptNetworkReconnect);
}

MediaIntentTransition MeetingMediaIntentController::EndSession(
    std::uint64_t session_generation) {
    if (!IsCurrentGeneration(session_generation)) {
        return RejectStale();
    }
    Reset();
    return Accept(kMediaActionNone);
}

MediaIntentTransition MeetingMediaIntentController::MarkMicPrepState(
    std::uint64_t session_generation,
    PrepAttemptState state) {
    if (!IsCurrentGeneration(session_generation)) {
        return RejectStale();
    }
    _snapshot.mic_prep_state = state;
    return Accept(kMediaActionNone);
}

MediaIntentTransition MeetingMediaIntentController::MarkCamPrepState(
    std::uint64_t session_generation,
    PrepAttemptState state) {
    if (!IsCurrentGeneration(session_generation)) {
        return RejectStale();
    }
    _snapshot.cam_prep_state = state;
    return Accept(kMediaActionNone);
}

MediaIntentTransition MeetingMediaIntentController::OnMicMuteApplied(
    std::uint64_t session_generation,
    std::uint64_t revision) {
    if (!IsCurrentGeneration(session_generation) ||
        revision == 0 ||
        revision != _snapshot.mic_mute_revision) {
        return RejectStale();
    }
    _snapshot.applied_mic_mute_revision = revision;
    return Accept(kMediaActionNone);
}

MediaIntentTransition MeetingMediaIntentController::OnCamMuteApplied(
    std::uint64_t session_generation,
    std::uint64_t revision) {
    if (!IsCurrentGeneration(session_generation) ||
        revision == 0 ||
        revision != _snapshot.cam_mute_revision) {
        return RejectStale();
    }
    _snapshot.applied_cam_mute_revision = revision;
    return Accept(kMediaActionNone);
}

} // namespace cohavora::media
