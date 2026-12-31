// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.MediaIntentActions
import com.cohavora.core.model.MediaIntentDriver
import com.cohavora.core.model.MediaIntentSnapshot
import com.cohavora.core.model.MediaIntentTransition
import com.cohavora.core.model.MediaPrepState
import com.cohavora.core.model.ReconnectMediaPolicy
import com.cohavora.core.model.ShareQualityStatus
import com.cohavora.kernel.MediaIntentNative
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.locks.ReentrantReadWriteLock
import kotlin.concurrent.write

/**
 * Native C++ MediaIntentDriver backed by libcohavora_kernel_jni (cohavora_business_core).
 */
class NativeMediaIntentDriver private constructor(
    handle: Long
) : MediaIntentDriver {
    override val backendName: String = "native-cpp"

    private val handleLock = ReentrantReadWriteLock()
    @Volatile
    private var nativeHandle: Long = handle
    private val closed = AtomicBoolean(false)
    private var lastSnapshot: MediaIntentSnapshot = MediaIntentSnapshot()

    override fun reset() {
        handleLock.write {
            val h = nativeHandle
            if (h == 0L || closed.get()) return
            MediaIntentNative.nativeReset(h)
            lastSnapshot = decode(h, MediaIntentNative.nativeSnapshotV2(h)).snapshot
        }
    }

    override fun snapshot(): MediaIntentSnapshot {
        return handleLock.write {
            val h = nativeHandle
            if (h == 0L || closed.get()) return lastSnapshot
            decode(h, MediaIntentNative.nativeSnapshotV2(h)).snapshot
        }
    }

    override fun markPrepState(sessionGeneration: Long, isVideo: Boolean, state: MediaPrepState): MediaIntentTransition =
        call { h -> MediaIntentNative.nativeMarkPrepState(h, sessionGeneration, isVideo, state.code) }

    override fun onMuteApplied(sessionGeneration: Long, isVideo: Boolean, revision: Long): MediaIntentTransition =
        call { h -> MediaIntentNative.nativeOnMuteApplied(h, sessionGeneration, isVideo, revision) }

    override fun beginSession(
        sessionGeneration: Long,
        reconnectPolicy: ReconnectMediaPolicy,
        initialMicDesired: Boolean,
        initialCamDesired: Boolean,
        preferredCameraId: String
    ): MediaIntentTransition = call { h ->
        MediaIntentNative.nativeBeginSession(
            h,
            sessionGeneration,
            reconnectPolicy.code,
            initialMicDesired,
            initialCamDesired,
            preferredCameraId
        )
    }

    override fun setUserMicDesired(sessionGeneration: Long, desired: Boolean): MediaIntentTransition =
        call { h -> MediaIntentNative.nativeSetUserMicDesired(h, sessionGeneration, desired) }

    override fun setUserCamDesired(
        sessionGeneration: Long,
        desired: Boolean,
        preferredCameraId: String?
    ): MediaIntentTransition = call { h ->
        MediaIntentNative.nativeSetUserCamDesired(
            h,
            sessionGeneration,
            desired,
            preferredCameraId != null,
            preferredCameraId ?: ""
        )
    }

    override fun onPermissionDenied(sessionGeneration: Long, isVideo: Boolean): MediaIntentTransition =
        call { h -> MediaIntentNative.nativeOnPermissionDenied(h, sessionGeneration, isVideo) }

    override fun onSystemInterrupt(
        sessionGeneration: Long,
        reasons: Int,
        pauseShareOnInterrupt: Boolean
    ): MediaIntentTransition = call { h ->
        MediaIntentNative.nativeOnSystemInterrupt(
            h,
            sessionGeneration,
            reasons,
            pauseShareOnInterrupt
        )
    }

    override fun onSystemResume(sessionGeneration: Long, reasons: Int): MediaIntentTransition =
        call { h -> MediaIntentNative.nativeOnSystemResume(h, sessionGeneration, reasons) }

    override fun onCameraDevicesChanged(
        sessionGeneration: Long,
        availableCameraIds: List<String>,
        activeCameraId: String
    ): MediaIntentTransition = call { h ->
        MediaIntentNative.nativeOnCameraDevicesChanged(
            h,
            sessionGeneration,
            availableCameraIds.toTypedArray(),
            activeCameraId
        )
    }

    override fun onShareStarted(sessionGeneration: Long, initialQualityCode: Int): MediaIntentTransition =
        call { h -> MediaIntentNative.nativeOnShareStarted(h, sessionGeneration, initialQualityCode) }

    override fun onShareStopped(sessionGeneration: Long): MediaIntentTransition =
        call { h -> MediaIntentNative.nativeOnShareStopped(h, sessionGeneration) }

    override fun setUserSharePaused(sessionGeneration: Long, paused: Boolean): MediaIntentTransition =
        call { h -> MediaIntentNative.nativeSetUserSharePaused(h, sessionGeneration, paused) }

    override fun requestShareQuality(sessionGeneration: Long, qualityCode: Int): MediaIntentTransition =
        call { h -> MediaIntentNative.nativeRequestShareQuality(h, sessionGeneration, qualityCode) }

    override fun onShareQualityResult(
        sessionGeneration: Long,
        revision: Long,
        appliedQualityCode: Int,
        status: ShareQualityStatus
    ): MediaIntentTransition = call { h ->
        MediaIntentNative.nativeOnShareQualityResult(
            h,
            sessionGeneration,
            revision,
            appliedQualityCode,
            status.code
        )
    }

    override fun onReconnectStarted(sessionGeneration: Long): MediaIntentTransition =
        call { h -> MediaIntentNative.nativeOnReconnectStarted(h, sessionGeneration) }

    override fun onReconnected(sessionGeneration: Long): MediaIntentTransition =
        call { h -> MediaIntentNative.nativeOnReconnected(h, sessionGeneration) }

    override fun endSession(sessionGeneration: Long): MediaIntentTransition =
        call { h -> MediaIntentNative.nativeEndSession(h, sessionGeneration) }

    override fun close() {
        handleLock.write {
            val h = nativeHandle
            if (h == 0L || !closed.compareAndSet(false, true)) return
            nativeHandle = 0L
            MediaIntentNative.nativeDestroy(h)
        }
    }

    private inline fun call(block: (Long) -> LongArray?): MediaIntentTransition {
        // Keep the v1 transition, v2 snapshot and camera ID reads in one serialized operation.
        return handleLock.write {
            val h = nativeHandle
            if (h == 0L || closed.get()) {
                return MediaIntentTransition(
                    accepted = false,
                    actions = MediaIntentActions.NONE,
                    snapshot = lastSnapshot
                )
            }
            decode(h, block(h))
        }
    }

    private fun decode(h: Long, transition: LongArray?): MediaIntentTransition {
        if (transition == null || transition.size < 11) {
            return MediaIntentTransition(
                accepted = false,
                actions = MediaIntentActions.NONE,
                snapshot = lastSnapshot
            )
        }
        val raw = requireV2(if (transition.size == 11) MediaIntentNative.nativeSnapshotV2(h) else transition)
        val flags = raw[4]
        val preferred = if (h == 0L || closed.get()) lastSnapshot.preferredCameraId else {
            runCatching { MediaIntentNative.nativePreferredCameraId(h) }
                .onFailure { if (it is Error) throw it }
                .getOrDefault("")
        }
        val selected = if (h == 0L || closed.get()) lastSnapshot.selectedCameraId else {
            runCatching { MediaIntentNative.nativeSelectedCameraId(h) }
                .onFailure { if (it is Error) throw it }
                .getOrDefault("")
        }
        val snap = MediaIntentSnapshot(
            sessionGeneration = raw[2],
            reconnectPolicy = ReconnectMediaPolicy.fromCode(raw[9].toInt()),
            activeInterrupts = raw[3].toInt(),
            micDesired = (flags and (1L shl 0)) != 0L,
            micEffective = (flags and (1L shl 1)) != 0L,
            micSuspendedBySystem = (flags and (1L shl 2)) != 0L,
            micAutoResumePermitted = (flags and (1L shl 3)) != 0L,
            camDesired = (flags and (1L shl 4)) != 0L,
            camEffective = (flags and (1L shl 5)) != 0L,
            camSuspendedBySystem = (flags and (1L shl 6)) != 0L,
            camAutoResumePermitted = (flags and (1L shl 7)) != 0L,
            shareActive = (flags and (1L shl 8)) != 0L,
            shareUserPaused = (flags and (1L shl 9)) != 0L,
            shareSystemPaused = (flags and (1L shl 10)) != 0L,
            shareEffectivePaused = (flags and (1L shl 11)) != 0L,
            shareAutoResumePermitted = (flags and (1L shl 12)) != 0L,
            shareQualityRevision = raw[5],
            requestedShareQuality = raw[6].toInt(),
            effectiveShareQuality = raw[7].toInt(),
            shareQualityStatus = ShareQualityStatus.fromCode(raw[8].toInt()),
            preferredCameraId = preferred,
            selectedCameraId = selected,
            staleEventCount = raw[10].toInt(),
            micPrepState = MediaPrepState.fromCode(raw[12].toInt()),
            camPrepState = MediaPrepState.fromCode(raw[13].toInt()),
            micMuteRevision = raw[14],
            appliedMicMuteRevision = raw[15],
            camMuteRevision = raw[16],
            appliedCamMuteRevision = raw[17],
        )
        lastSnapshot = snap
        return MediaIntentTransition(
            accepted = transition[0] != 0L,
            actions = transition[1],
            snapshot = snap
        )
    }

    companion object {
        private fun requireV2(raw: LongArray?): LongArray {
            check(raw != null && raw.size == 18 && raw[11] == 2L) { "Native MediaIntent v2 snapshot unavailable" }
            return raw
        }

        fun create(): MediaIntentDriver {
            val h = MediaIntentNative.nativeCreate()
            check(h != 0L) { "Failed to allocate native MediaIntent driver" }
            try {
                requireV2(MediaIntentNative.nativeSnapshotV2(h))
                return NativeMediaIntentDriver(h)
            } catch (t: Throwable) {
                runCatching { MediaIntentNative.nativeDestroy(h) }
                    .onFailure { if (it is Error) throw it }
                throw t
            }
        }
    }
}
