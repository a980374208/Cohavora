// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>

namespace cohavora::session {

enum class StartupMode : std::int32_t {
    BatchAllOrNothing = 0,
    PerTrackIndependent = 1,
};

enum class ReconnectMediaPolicy : std::int32_t {
    PreserveIntent = 0,
    MuteOnReconnect = 1,
};

enum class TrackStartupRequirement : std::int32_t {
    NotRequested = 0,
    Optional = 1,
    Required = 2,
};

enum class TrackStartupState : std::int32_t {
    Skipped = 0,
    Pending = 1,
    Ready = 2,
    PermissionDenied = 3,
    Failed = 4,
    Cancelled = 5,
};

enum class SessionPhase : std::int32_t {
    Idle = 0,
    ConnectingRoom = 1,
    RoomConnected = 2,
    StartingLocalMedia = 3,
    InMeeting = 4,
    Reconnecting = 5,
    RollingBack = 6,
    Leaving = 7,
    Failed = 8,
};

enum class StartupOutcome : std::int32_t {
    Pending = 0,
    Committed = 1,
    DegradedPartialMedia = 2,
    DegradedListenOnly = 3,
    Failed = 4,
    Cancelled = 5,
};

enum class MediaTrackKind : std::int32_t {
    Audio = 0,
    Video = 1,
};

namespace ActionFlags {
inline constexpr std::uint32_t kActionNone = 0u;
inline constexpr std::uint32_t kActionPresentRoom = 1u << 0;
inline constexpr std::uint32_t kActionStartLocalMedia = 1u << 1;
inline constexpr std::uint32_t kActionNotifyOperationalReady = 1u << 2;
inline constexpr std::uint32_t kActionNotifyDegraded = 1u << 3;
inline constexpr std::uint32_t kActionRollbackRoom = 1u << 4;
inline constexpr std::uint32_t kActionTeardownSession = 1u << 5;
inline constexpr std::uint32_t kActionStopAndMuteLocalMedia = 1u << 6;
inline constexpr std::uint32_t kActionCleanupLateTrack = 1u << 7;
inline constexpr std::uint32_t kActionNotifySessionEnded = 1u << 8;
} // namespace ActionFlags

using ActionFlags::kActionCleanupLateTrack;
using ActionFlags::kActionNone;
using ActionFlags::kActionNotifyDegraded;
using ActionFlags::kActionNotifyOperationalReady;
using ActionFlags::kActionNotifySessionEnded;
using ActionFlags::kActionPresentRoom;
using ActionFlags::kActionRollbackRoom;
using ActionFlags::kActionStartLocalMedia;
using ActionFlags::kActionStopAndMuteLocalMedia;
using ActionFlags::kActionTeardownSession;

struct SessionStartConfig {
    std::uint64_t session_generation = 0;
    StartupMode startup_mode = StartupMode::BatchAllOrNothing;
    ReconnectMediaPolicy reconnect_policy = ReconnectMediaPolicy::PreserveIntent;
    bool encryption_required = false;
    TrackStartupRequirement audio_requirement = TrackStartupRequirement::NotRequested;
    TrackStartupRequirement video_requirement = TrackStartupRequirement::NotRequested;
};

struct SessionLifecycleSnapshot {
    std::uint64_t session_generation = 0;
    std::uint64_t native_room_generation = 0;
    SessionPhase phase = SessionPhase::Idle;
    StartupOutcome startup_outcome = StartupOutcome::Pending;
    TrackStartupState audio_state = TrackStartupState::Skipped;
    TrackStartupState video_state = TrackStartupState::Skipped;
    bool encryption_required = false;
    bool room_presentable = false;
    bool startup_committed = false;
    bool startup_terminal = false;
    bool listen_only = false;
    bool reconnect_pending = false;
    bool operational_ready = false;
    bool allow_auto_resume_media_after_reconnect = true;
    std::uint32_t stale_event_count = 0;
};

struct TransitionResult {
    bool accepted = false;
    std::uint32_t actions = kActionNone;
    SessionLifecycleSnapshot snapshot{};
};

/**
 * Pure C++ session startup & reconnect lifecycle state machine shared across
 * Windows and Android hosts. Contains zero Qt, JNI, WebRTC, or ASIO types.
 */
class MeetingSessionLifecycle final {
public:
    TransitionResult BeginSession(const SessionStartConfig& config);
    TransitionResult OnConnectFailed(std::uint64_t session_generation);
    TransitionResult OnRoomConnected(
        std::uint64_t session_generation,
        std::uint64_t native_room_generation = 0);
    TransitionResult OnBatchMediaPublished(std::uint64_t session_generation);
    TransitionResult OnBatchMediaFailed(std::uint64_t session_generation);
    TransitionResult OnTrackStartupResult(
        std::uint64_t session_generation,
        MediaTrackKind track,
        TrackStartupState result,
        bool fatal_encryption_error = false);
    TransitionResult OnReconnecting(std::uint64_t session_generation);
    TransitionResult OnReconnected(
        std::uint64_t session_generation,
        std::uint64_t native_room_generation = 0);
    TransitionResult OnCancelOrLeave(std::uint64_t session_generation);
    TransitionResult OnDisconnected(std::uint64_t session_generation);
    TransitionResult CompleteTeardown(std::uint64_t session_generation);

    void Reset();
    const SessionLifecycleSnapshot& snapshot() const { return _snapshot; }

    /**
     * Synchronizes lifecycle state for legacy host inspection test fixtures
     * that synthesize partial coordinator state directly. Production paths must
     * drive transitions exclusively via lifecycle events.
     */
    void ForceSyncForHostTest(
        const SessionStartConfig& config,
        SessionPhase phase,
        StartupOutcome outcome,
        bool reconnect_pending,
        bool listen_only);

private:
    TransitionResult RejectStale(std::uint32_t actions = kActionNone);
    TransitionResult RejectIdempotent();
    TransitionResult Accept(std::uint32_t actions);
    TransitionResult TransitionToLeaving(std::uint64_t session_generation);

    SessionStartConfig _config{};
    SessionLifecycleSnapshot _snapshot{};
};

} // namespace cohavora::session
