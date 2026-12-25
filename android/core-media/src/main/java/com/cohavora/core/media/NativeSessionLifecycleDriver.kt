// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.LifecycleTrackKind
import com.cohavora.core.model.SessionLifecycleDriver
import com.cohavora.core.model.SessionLifecyclePhase
import com.cohavora.core.model.SessionLifecycleSnapshot
import com.cohavora.core.model.SessionStartConfig
import com.cohavora.core.model.SessionTransitionResult
import com.cohavora.core.model.StartupOutcome
import com.cohavora.core.model.TrackStartupState
import com.cohavora.kernel.SessionLifecycleNative
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.locks.ReentrantReadWriteLock
import kotlin.concurrent.read
import kotlin.concurrent.write

/**
 * Native C++ SessionLifecycleDriver backed by libcohavora_kernel_jni (cohavora_business_core).
 */
class NativeSessionLifecycleDriver private constructor(
    handle: Long
) : SessionLifecycleDriver {
    override val backendName: String = "native-cpp"

    private val handleLock = ReentrantReadWriteLock()
    @Volatile
    private var nativeHandle: Long = handle
    private val closed = AtomicBoolean(false)
    private var lastSnapshot: SessionLifecycleSnapshot = SessionLifecycleSnapshot()

    override fun reset() {
        handleLock.read {
            val h = nativeHandle
            if (h == 0L || closed.get()) return
            SessionLifecycleNative.nativeReset(h)
            lastSnapshot = decode(SessionLifecycleNative.nativeSnapshot(h)).snapshot
        }
    }

    override fun snapshot(): SessionLifecycleSnapshot {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L || closed.get()) return lastSnapshot
            decode(SessionLifecycleNative.nativeSnapshot(h)).snapshot
        }
    }

    override fun beginSession(config: SessionStartConfig): SessionTransitionResult =
        call { h ->
            SessionLifecycleNative.nativeBeginSession(
                h,
                config.sessionGeneration,
                config.startupMode.code,
                config.reconnectPolicy.code,
                config.encryptionRequired,
                config.audioRequirement.code,
                config.videoRequirement.code
            )
        }

    override fun onConnectFailed(sessionGeneration: Long): SessionTransitionResult =
        call { h -> SessionLifecycleNative.nativeOnConnectFailed(h, sessionGeneration) }

    override fun onRoomConnected(sessionGeneration: Long, nativeRoomGeneration: Long): SessionTransitionResult =
        call { h -> SessionLifecycleNative.nativeOnRoomConnected(h, sessionGeneration, nativeRoomGeneration) }

    override fun onBatchMediaPublished(sessionGeneration: Long): SessionTransitionResult =
        call { h -> SessionLifecycleNative.nativeOnBatchMediaPublished(h, sessionGeneration) }

    override fun onBatchMediaFailed(sessionGeneration: Long): SessionTransitionResult =
        call { h -> SessionLifecycleNative.nativeOnBatchMediaFailed(h, sessionGeneration) }

    override fun onTrackStartupResult(
        sessionGeneration: Long,
        track: LifecycleTrackKind,
        result: TrackStartupState,
        fatalEncryptionError: Boolean
    ): SessionTransitionResult =
        call { h ->
            SessionLifecycleNative.nativeOnTrackStartupResult(
                h,
                sessionGeneration,
                track.code,
                result.code,
                fatalEncryptionError
            )
        }

    override fun onReconnecting(sessionGeneration: Long): SessionTransitionResult =
        call { h -> SessionLifecycleNative.nativeOnReconnecting(h, sessionGeneration) }

    override fun onReconnected(sessionGeneration: Long, nativeRoomGeneration: Long): SessionTransitionResult =
        call { h -> SessionLifecycleNative.nativeOnReconnected(h, sessionGeneration, nativeRoomGeneration) }

    override fun onCancelOrLeave(sessionGeneration: Long): SessionTransitionResult =
        call { h -> SessionLifecycleNative.nativeOnCancelOrLeave(h, sessionGeneration) }

    override fun onDisconnected(sessionGeneration: Long): SessionTransitionResult =
        call { h -> SessionLifecycleNative.nativeOnDisconnected(h, sessionGeneration) }

    override fun completeTeardown(sessionGeneration: Long): SessionTransitionResult =
        call { h -> SessionLifecycleNative.nativeCompleteTeardown(h, sessionGeneration) }

    override fun close() {
        handleLock.write {
            val h = nativeHandle
            if (h == 0L || !closed.compareAndSet(false, true)) return
            nativeHandle = 0L
            SessionLifecycleNative.nativeDestroy(h)
        }
    }

    private inline fun call(block: (Long) -> LongArray?): SessionTransitionResult {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L || closed.get()) {
                return SessionTransitionResult(accepted = false, actions = 0L, snapshot = lastSnapshot)
            }
            decode(block(h))
        }
    }

    private fun decode(raw: LongArray?): SessionTransitionResult {
        if (raw == null || raw.size < 10) {
            return SessionTransitionResult(accepted = false, actions = 0L, snapshot = lastSnapshot)
        }
        val flags = raw[8]
        val snap = SessionLifecycleSnapshot(
            sessionGeneration = raw[2],
            nativeRoomGeneration = raw[3],
            phase = SessionLifecyclePhase.fromCode(raw[4].toInt()),
            startupOutcome = StartupOutcome.fromCode(raw[5].toInt()),
            audioState = TrackStartupState.fromCode(raw[6].toInt()),
            videoState = TrackStartupState.fromCode(raw[7].toInt()),
            encryptionRequired = (flags and (1L shl 0)) != 0L,
            roomPresentable = (flags and (1L shl 1)) != 0L,
            startupCommitted = (flags and (1L shl 2)) != 0L,
            startupTerminal = (flags and (1L shl 3)) != 0L,
            listenOnly = (flags and (1L shl 4)) != 0L,
            reconnectPending = (flags and (1L shl 5)) != 0L,
            operationalReady = (flags and (1L shl 6)) != 0L,
            allowAutoResumeMediaAfterReconnect = (flags and (1L shl 7)) != 0L,
            staleEventCount = raw[9].toInt()
        )
        lastSnapshot = snap
        return SessionTransitionResult(
            accepted = raw[0] != 0L,
            actions = raw[1],
            snapshot = snap
        )
    }

    companion object {
        fun create(): SessionLifecycleDriver {
            val h = SessionLifecycleNative.nativeCreate()
            check(h != 0L) { "Failed to allocate native SessionLifecycle driver" }
            try {
                checkNotNull(SessionLifecycleNative.nativeSnapshot(h)) {
                    "Native SessionLifecycle snapshot unavailable"
                }
                return NativeSessionLifecycleDriver(h)
            } catch (t: Throwable) {
                runCatching { SessionLifecycleNative.nativeDestroy(h) }
                    .onFailure { if (it is Error) throw it }
                throw t
            }
        }
    }
}
