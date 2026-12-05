// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

enum class SessionStartupMode(val code: Int) {
    BatchAllOrNothing(0),
    PerTrackIndependent(1);

    companion object {
        fun fromCode(code: Int): SessionStartupMode =
            entries.firstOrNull { it.code == code } ?: BatchAllOrNothing
    }
}

enum class ReconnectMediaPolicy(val code: Int) {
    PreserveIntent(0),
    MuteOnReconnect(1);

    companion object {
        fun fromCode(code: Int): ReconnectMediaPolicy =
            entries.firstOrNull { it.code == code } ?: PreserveIntent
    }
}

enum class TrackStartupRequirement(val code: Int) {
    NotRequested(0),
    Optional(1),
    Required(2);

    companion object {
        fun fromCode(code: Int): TrackStartupRequirement =
            entries.firstOrNull { it.code == code } ?: NotRequested
    }
}

enum class TrackStartupState(val code: Int) {
    Skipped(0),
    Pending(1),
    Ready(2),
    PermissionDenied(3),
    Failed(4),
    Cancelled(5);

    companion object {
        fun fromCode(code: Int): TrackStartupState =
            entries.firstOrNull { it.code == code } ?: Skipped
    }
}

enum class SessionLifecyclePhase(val code: Int) {
    Idle(0),
    ConnectingRoom(1),
    RoomConnected(2),
    StartingLocalMedia(3),
    InMeeting(4),
    Reconnecting(5),
    RollingBack(6),
    Leaving(7),
    Failed(8);

    companion object {
        fun fromCode(code: Int): SessionLifecyclePhase =
            entries.firstOrNull { it.code == code } ?: Idle
    }
}

enum class StartupOutcome(val code: Int) {
    Pending(0),
    Committed(1),
    DegradedPartialMedia(2),
    DegradedListenOnly(3),
    Failed(4),
    Cancelled(5);

    companion object {
        fun fromCode(code: Int): StartupOutcome =
            entries.firstOrNull { it.code == code } ?: Pending
    }
}

enum class LifecycleTrackKind(val code: Int) {
    Audio(0),
    Video(1)
}

object SessionLifecycleActions {
    const val NONE: Long = 0L
    const val PRESENT_ROOM: Long = 1L shl 0
    const val START_LOCAL_MEDIA: Long = 1L shl 1
    const val NOTIFY_OPERATIONAL_READY: Long = 1L shl 2
    const val NOTIFY_DEGRADED: Long = 1L shl 3
    const val ROLLBACK_ROOM: Long = 1L shl 4
    const val TEARDOWN_SESSION: Long = 1L shl 5
    const val STOP_AND_MUTE_LOCAL_MEDIA: Long = 1L shl 6
    const val CLEANUP_LATE_TRACK: Long = 1L shl 7
    const val NOTIFY_SESSION_ENDED: Long = 1L shl 8
}

data class SessionStartConfig(
    val sessionGeneration: Long,
    val startupMode: SessionStartupMode = SessionStartupMode.PerTrackIndependent,
    val reconnectPolicy: ReconnectMediaPolicy = ReconnectMediaPolicy.MuteOnReconnect,
    val encryptionRequired: Boolean = false,
    val audioRequirement: TrackStartupRequirement = TrackStartupRequirement.NotRequested,
    val videoRequirement: TrackStartupRequirement = TrackStartupRequirement.NotRequested
)

data class SessionLifecycleSnapshot(
    val sessionGeneration: Long = 0L,
    val nativeRoomGeneration: Long = 0L,
    val phase: SessionLifecyclePhase = SessionLifecyclePhase.Idle,
    val startupOutcome: StartupOutcome = StartupOutcome.Pending,
    val audioState: TrackStartupState = TrackStartupState.Skipped,
    val videoState: TrackStartupState = TrackStartupState.Skipped,
    val encryptionRequired: Boolean = false,
    val roomPresentable: Boolean = false,
    val startupCommitted: Boolean = false,
    val startupTerminal: Boolean = false,
    val listenOnly: Boolean = false,
    val reconnectPending: Boolean = false,
    val operationalReady: Boolean = false,
    val allowAutoResumeMediaAfterReconnect: Boolean = true,
    val staleEventCount: Int = 0
)

data class SessionTransitionResult(
    val accepted: Boolean,
    val actions: Long,
    val snapshot: SessionLifecycleSnapshot
)

interface SessionLifecycleDriver : AutoCloseable {
    val backendName: String

    fun reset()
    fun snapshot(): SessionLifecycleSnapshot
    fun beginSession(config: SessionStartConfig): SessionTransitionResult
    fun onConnectFailed(sessionGeneration: Long): SessionTransitionResult
    fun onRoomConnected(sessionGeneration: Long, nativeRoomGeneration: Long = 0L): SessionTransitionResult
    fun onBatchMediaPublished(sessionGeneration: Long): SessionTransitionResult
    fun onBatchMediaFailed(sessionGeneration: Long): SessionTransitionResult
    fun onTrackStartupResult(
        sessionGeneration: Long,
        track: LifecycleTrackKind,
        result: TrackStartupState,
        fatalEncryptionError: Boolean = false
    ): SessionTransitionResult
    fun onReconnecting(sessionGeneration: Long): SessionTransitionResult
    fun onReconnected(sessionGeneration: Long, nativeRoomGeneration: Long = 0L): SessionTransitionResult
    fun onCancelOrLeave(sessionGeneration: Long): SessionTransitionResult
    fun onDisconnected(sessionGeneration: Long): SessionTransitionResult
    fun completeTeardown(sessionGeneration: Long): SessionTransitionResult
}
