// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "src/core/meeting_session_lifecycle.h"

namespace cohavora::media {

namespace InterruptReasons {
inline constexpr std::uint32_t kInterruptNone = 0u;
inline constexpr std::uint32_t kInterruptSystemSuspend = 1u << 0;
inline constexpr std::uint32_t kInterruptScreenLock = 1u << 1;
inline constexpr std::uint32_t kInterruptAppBackground = 1u << 2;
inline constexpr std::uint32_t kInterruptAudioFocusTransient = 1u << 3;
inline constexpr std::uint32_t kInterruptAudioFocusPermanent = 1u << 4;
inline constexpr std::uint32_t kInterruptSystemCall = 1u << 5;
inline constexpr std::uint32_t kInterruptCameraUnavailable = 1u << 6;
inline constexpr std::uint32_t kInterruptMicUnavailable = 1u << 7;
inline constexpr std::uint32_t kInterruptNetworkReconnect = 1u << 8;
} // namespace InterruptReasons

using InterruptReasons::kInterruptAppBackground;
using InterruptReasons::kInterruptAudioFocusPermanent;
using InterruptReasons::kInterruptAudioFocusTransient;
using InterruptReasons::kInterruptCameraUnavailable;
using InterruptReasons::kInterruptMicUnavailable;
using InterruptReasons::kInterruptNetworkReconnect;
using InterruptReasons::kInterruptNone;
using InterruptReasons::kInterruptScreenLock;
using InterruptReasons::kInterruptSystemCall;
using InterruptReasons::kInterruptSystemSuspend;

namespace MediaActions {
inline constexpr std::uint32_t kMediaActionNone = 0u;
inline constexpr std::uint32_t kMediaActionSuspendMic = 1u << 0;
inline constexpr std::uint32_t kMediaActionResumeMic = 1u << 1;
inline constexpr std::uint32_t kMediaActionSuspendCam = 1u << 2;
inline constexpr std::uint32_t kMediaActionResumeCam = 1u << 3;
inline constexpr std::uint32_t kMediaActionRecoverCamera = 1u << 4;
inline constexpr std::uint32_t kMediaActionPauseShare = 1u << 5;
inline constexpr std::uint32_t kMediaActionResumeShare = 1u << 6;
inline constexpr std::uint32_t kMediaActionApplyShareQuality = 1u << 7;
inline constexpr std::uint32_t kMediaActionRollbackShareQuality = 1u << 8;
} // namespace MediaActions

using MediaActions::kMediaActionApplyShareQuality;
using MediaActions::kMediaActionNone;
using MediaActions::kMediaActionPauseShare;
using MediaActions::kMediaActionRecoverCamera;
using MediaActions::kMediaActionResumeCam;
using MediaActions::kMediaActionResumeMic;
using MediaActions::kMediaActionResumeShare;
using MediaActions::kMediaActionRollbackShareQuality;
using MediaActions::kMediaActionSuspendCam;
using MediaActions::kMediaActionSuspendMic;

enum class ShareQualityStatus : std::uint8_t {
    Idle = 0,
    Pending = 1,
    Applied = 2,
    Fallback = 3,
    Rejected = 4,
};

enum class PrepAttemptState : std::uint8_t {
    NotStarted = 0,
    SkippedByIntent = 1,
    Attempted = 2,
};

struct MediaIntentSnapshot {
    std::uint64_t session_generation = 0;
    cohavora::session::ReconnectMediaPolicy reconnect_policy =
        cohavora::session::ReconnectMediaPolicy::PreserveIntent;
    std::uint32_t active_interrupts = kInterruptNone;
    bool mic_desired = false;
    bool mic_effective = false;
    bool mic_suspended_by_system = false;
    bool mic_auto_resume_permitted = false;
    PrepAttemptState mic_prep_state = PrepAttemptState::NotStarted;
    std::uint64_t mic_mute_revision = 0;
    std::uint64_t applied_mic_mute_revision = 0;
    bool cam_desired = false;
    bool cam_effective = false;
    bool cam_suspended_by_system = false;
    bool cam_auto_resume_permitted = false;
    PrepAttemptState cam_prep_state = PrepAttemptState::NotStarted;
    std::uint64_t cam_mute_revision = 0;
    std::uint64_t applied_cam_mute_revision = 0;
    bool share_active = false;
    bool share_user_paused = false;
    bool share_system_paused = false;
    bool share_effective_paused = false;
    bool share_auto_resume_permitted = false;
    std::uint64_t share_quality_revision = 0;
    std::int32_t requested_share_quality = 0;
    std::int32_t effective_share_quality = 0;
    ShareQualityStatus share_quality_status = ShareQualityStatus::Idle;
    std::string preferred_camera_id;
    std::string selected_camera_id;
    std::uint32_t stale_event_count = 0;
};

struct MediaIntentTransition {
    bool accepted = false;
    std::uint32_t actions = kMediaActionNone;
    MediaIntentSnapshot snapshot{};
};

/**
 * Pure C++ arbitration state machine for user media intent vs. system
 * interruptions, hardware hotplug, screen-share pause sources, and quality
 * revisions. Shared across desktop and Android hosts.
 */
class MeetingMediaIntentController final {
public:
    void Reset();

    MediaIntentTransition BeginSession(
        std::uint64_t session_generation,
        cohavora::session::ReconnectMediaPolicy reconnect_policy,
        bool initial_mic_desired,
        bool initial_cam_desired,
        std::string preferred_camera_id = {});

    MediaIntentTransition SetUserMicDesired(
        std::uint64_t session_generation,
        bool desired);

    MediaIntentTransition SetUserCamDesired(
        std::uint64_t session_generation,
        bool desired,
        std::optional<std::string> preferred_camera_id = std::nullopt);

    MediaIntentTransition OnPermissionDenied(
        std::uint64_t session_generation,
        bool is_video);

    MediaIntentTransition OnSystemInterrupt(
        std::uint64_t session_generation,
        std::uint32_t reasons,
        bool pause_share_on_interrupt = false);

    MediaIntentTransition OnSystemResume(
        std::uint64_t session_generation,
        std::uint32_t reasons);

    MediaIntentTransition OnCameraDevicesChanged(
        std::uint64_t session_generation,
        const std::vector<std::string>& available_camera_ids,
        const std::string& active_camera_id);

    MediaIntentTransition OnShareStarted(
        std::uint64_t session_generation,
        std::int32_t initial_quality_code);

    MediaIntentTransition OnShareStopped(std::uint64_t session_generation);

    MediaIntentTransition SetUserSharePaused(
        std::uint64_t session_generation,
        bool paused);

    MediaIntentTransition RequestShareQuality(
        std::uint64_t session_generation,
        std::int32_t quality_code);

    MediaIntentTransition OnShareQualityResult(
        std::uint64_t session_generation,
        std::uint64_t revision,
        std::int32_t applied_quality_code,
        ShareQualityStatus status);

    MediaIntentTransition OnReconnectStarted(std::uint64_t session_generation);
    MediaIntentTransition OnReconnected(std::uint64_t session_generation);
    MediaIntentTransition EndSession(std::uint64_t session_generation);

    MediaIntentTransition MarkMicPrepState(
        std::uint64_t session_generation,
        PrepAttemptState state);
    MediaIntentTransition MarkCamPrepState(
        std::uint64_t session_generation,
        PrepAttemptState state);
    MediaIntentTransition OnMicMuteApplied(
        std::uint64_t session_generation,
        std::uint64_t revision);
    MediaIntentTransition OnCamMuteApplied(
        std::uint64_t session_generation,
        std::uint64_t revision);

    [[nodiscard]] bool isMicMuteRevisionCurrent(std::uint64_t revision) const noexcept {
        return _snapshot.session_generation != 0 && revision == _snapshot.mic_mute_revision;
    }
    [[nodiscard]] bool isCamMuteRevisionCurrent(std::uint64_t revision) const noexcept {
        return _snapshot.session_generation != 0 && revision == _snapshot.cam_mute_revision;
    }

    const MediaIntentSnapshot& snapshot() const { return _snapshot; }

private:
    bool IsCurrentGeneration(std::uint64_t session_generation) const;
    MediaIntentTransition RejectStale();
    MediaIntentTransition Accept(std::uint32_t actions);
    void ResetShareFields();

    MediaIntentSnapshot _snapshot{};
};

} // namespace cohavora::media
