// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

object MediaInterruptReasons {
    const val NONE: Int = 0
    const val SYSTEM_SUSPEND: Int = 1 shl 0
    const val SCREEN_LOCK: Int = 1 shl 1
    const val APP_BACKGROUND: Int = 1 shl 2
    const val AUDIO_FOCUS_TRANSIENT: Int = 1 shl 3
    const val AUDIO_FOCUS_PERMANENT: Int = 1 shl 4
    const val SYSTEM_CALL: Int = 1 shl 5
    const val CAMERA_UNAVAILABLE: Int = 1 shl 6
    const val MIC_UNAVAILABLE: Int = 1 shl 7
    const val NETWORK_RECONNECT: Int = 1 shl 8
}

object MediaIntentActions {
    const val NONE: Long = 0L
    const val SUSPEND_MIC: Long = 1L shl 0
    const val RESUME_MIC: Long = 1L shl 1
    const val SUSPEND_CAM: Long = 1L shl 2
    const val RESUME_CAM: Long = 1L shl 3
    const val RECOVER_CAMERA: Long = 1L shl 4
    const val PAUSE_SHARE: Long = 1L shl 5
    const val RESUME_SHARE: Long = 1L shl 6
    const val APPLY_SHARE_QUALITY: Long = 1L shl 7
    const val ROLLBACK_SHARE_QUALITY: Long = 1L shl 8
}

enum class ShareQualityStatus(val code: Int) {
    Idle(0),
    Pending(1),
    Applied(2),
    Fallback(3),
    Rejected(4);

    companion object {
        fun fromCode(code: Int): ShareQualityStatus =
            entries.firstOrNull { it.code == code } ?: Idle
    }
}

/** An attempt records that preparation ran, not whether capture is ready. */
enum class MediaPrepState(val code: Int) {
    NotStarted(0),
    SkippedByIntent(1),
    Attempted(2);

    companion object {
        fun fromCode(code: Int): MediaPrepState = entries.first { it.code == code }
    }
}

data class MediaIntentSnapshot(
    val sessionGeneration: Long = 0L,
    val reconnectPolicy: ReconnectMediaPolicy = ReconnectMediaPolicy.PreserveIntent,
    val activeInterrupts: Int = MediaInterruptReasons.NONE,
    val micDesired: Boolean = false,
    val micEffective: Boolean = false,
    val micSuspendedBySystem: Boolean = false,
    val micAutoResumePermitted: Boolean = false,
    val camDesired: Boolean = false,
    val camEffective: Boolean = false,
    val camSuspendedBySystem: Boolean = false,
    val camAutoResumePermitted: Boolean = false,
    val shareActive: Boolean = false,
    val shareUserPaused: Boolean = false,
    val shareSystemPaused: Boolean = false,
    val shareEffectivePaused: Boolean = false,
    val shareAutoResumePermitted: Boolean = false,
    val shareQualityRevision: Long = 0L,
    val requestedShareQuality: Int = 0,
    val effectiveShareQuality: Int = 0,
    val shareQualityStatus: ShareQualityStatus = ShareQualityStatus.Idle,
    val preferredCameraId: String = "",
    val selectedCameraId: String = "",
    val staleEventCount: Int = 0,
    val micPrepState: MediaPrepState = MediaPrepState.NotStarted,
    val camPrepState: MediaPrepState = MediaPrepState.NotStarted,
    val micMuteRevision: Long = 0L,
    val appliedMicMuteRevision: Long = 0L,
    val camMuteRevision: Long = 0L,
    val appliedCamMuteRevision: Long = 0L,
)

data class MediaIntentTransition(
    val accepted: Boolean,
    val actions: Long,
    val snapshot: MediaIntentSnapshot
)

interface MediaIntentDriver : AutoCloseable {
    val backendName: String

    fun reset()
    fun snapshot(): MediaIntentSnapshot

    fun markPrepState(sessionGeneration: Long, isVideo: Boolean, state: MediaPrepState): MediaIntentTransition =
        error("Media intent preparation reporting is unavailable")

    fun onMuteApplied(sessionGeneration: Long, isVideo: Boolean, revision: Long): MediaIntentTransition =
        error("Media intent acknowledgement is unavailable")

    fun beginSession(
        sessionGeneration: Long,
        reconnectPolicy: ReconnectMediaPolicy,
        initialMicDesired: Boolean,
        initialCamDesired: Boolean,
        preferredCameraId: String = ""
    ): MediaIntentTransition

    fun setUserMicDesired(sessionGeneration: Long, desired: Boolean): MediaIntentTransition

    fun setUserCamDesired(
        sessionGeneration: Long,
        desired: Boolean,
        preferredCameraId: String? = null
    ): MediaIntentTransition

    fun onPermissionDenied(sessionGeneration: Long, isVideo: Boolean): MediaIntentTransition

    fun onSystemInterrupt(
        sessionGeneration: Long,
        reasons: Int,
        pauseShareOnInterrupt: Boolean = false
    ): MediaIntentTransition

    fun onSystemResume(sessionGeneration: Long, reasons: Int): MediaIntentTransition

    fun onCameraDevicesChanged(
        sessionGeneration: Long,
        availableCameraIds: List<String>,
        activeCameraId: String
    ): MediaIntentTransition

    fun onShareStarted(sessionGeneration: Long, initialQualityCode: Int): MediaIntentTransition
    fun onShareStopped(sessionGeneration: Long): MediaIntentTransition
    fun setUserSharePaused(sessionGeneration: Long, paused: Boolean): MediaIntentTransition
    fun requestShareQuality(sessionGeneration: Long, qualityCode: Int): MediaIntentTransition
    fun onShareQualityResult(
        sessionGeneration: Long,
        revision: Long,
        appliedQualityCode: Int,
        status: ShareQualityStatus
    ): MediaIntentTransition

    fun onReconnectStarted(sessionGeneration: Long): MediaIntentTransition
    fun onReconnected(sessionGeneration: Long): MediaIntentTransition
    fun endSession(sessionGeneration: Long): MediaIntentTransition
}
