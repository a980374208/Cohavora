// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.network

import android.util.Log
import com.cohavora.core.model.CallAcceptedPayload
import com.cohavora.core.model.CallMediaType
import com.cohavora.core.model.CallSessionState
import com.cohavora.core.model.CallSessionUi
import com.cohavora.core.model.LiveKitAuthCredentials
import com.cohavora.kernel.CallInviteNative
import com.cohavora.kernel.MeetingCatalogNative
import com.cohavora.kernel.PresenceWatchNative
import com.cohavora.kernel.runCatchingLogged
import java.io.Closeable
import java.util.concurrent.locks.ReentrantReadWriteLock
import kotlin.concurrent.read
import kotlin.concurrent.write

private const val LOG_TAG = "SharedOrchestrationBridges"

data class CallTransitionPlan(
    val accepted: Boolean = false,
    val ignoredStale: Boolean = false,
    val buffered: Boolean = false,
    val stateChanged: Boolean = false,
    val phase: Int = CallInviteNative.PHASE_IDLE,
    val authGeneration: Long = 0L,
    val callGeneration: Long = 0L,
    val staleEventCount: Long = 0L,
    val startRingtone: Boolean = false,
    val stopRingtone: Boolean = false,
    val startRingback: Boolean = false,
    val stopRingback: Boolean = false,
    val armTimeout: Boolean = false,
    val disarmTimeout: Boolean = false,
    val timeoutMs: Long = 0L,
    val emitIncoming: Boolean = false,
    val emitSilentMissed: Boolean = false,
    val emitAcceptedHandoff: Boolean = false,
    val matchedOutgoing: Boolean = false,
    val matchedIncoming: Boolean = false,
    val emitEnded: Boolean = false,
    val acquireEntryReservation: Boolean = false,
    val releaseEntryReservation: Boolean = false,
    val terminalReason: Int = CallInviteNative.REASON_NONE,
    val sendCancelCallId: String = "",
    val sendRejectCallId: String = "",
    val sendRejectReason: String = "",
    val noticeCode: String = "",
    val sessionCallId: String = ""
)

/**
 * Shared CallInviteCoordinator fail-fast JNI bridge backed solely by C++ cohavora_business_core.
 */
class CallInviteCoordinatorBridge : Closeable {
    private val handleLock = ReentrantReadWriteLock()
    @Volatile
    private var nativeHandle: Long = CallInviteNative.nativeCreate().also { handle ->
        check(handle != 0L) { "Failed to allocate native CallInviteCoordinator" }
        Log.i("CohavoraE2E", "[Call] coordinator backend=native-cpp")
    }

    private inline fun callTransition(nativeCall: (Long) -> Array<Any>?): CallTransitionPlan {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read CallTransitionPlan(accepted = false)
            decodeCallTransition(nativeCall(h))
        }
    }

    fun setAuthGeneration(authGen: Long): CallTransitionPlan = callTransition { h ->
        CallInviteNative.nativeSetAuthGeneration(h, authGen)
    }

    fun beginOutgoing(
        authGen: Long,
        callerId: String,
        calleeId: String,
        localInMeeting: Boolean
    ): CallTransitionPlan = callTransition { h ->
        CallInviteNative.nativeBeginOutgoing(h, authGen, callerId, calleeId, localInMeeting)
    }

    fun onOutgoingStarted(
        authGen: Long,
        callGen: Long,
        ok: Boolean,
        session: CallSessionUi?,
        nowMs: Long,
        errorCode: String = ""
    ): CallTransitionPlan {
        val s = session
        return callTransition { h ->
            CallInviteNative.nativeOnOutgoingStarted(
                h,
                authGen,
                callGen,
                ok && s != null && s.callId.isNotEmpty(),
                s?.callId.orEmpty(),
                s?.meetingId.orEmpty(),
                s?.callerUserId.orEmpty(),
                s?.calleeUserId.orEmpty(),
                if (s?.mediaType == CallMediaType.Audio) "audio" else "video",
                s?.e2eeRequired == true,
                s?.expiresAtMs ?: 0L,
                45,
                nowMs,
                errorCode
            )
        }
    }

    fun beginCancelOutgoing(authGen: Long): CallTransitionPlan = callTransition { h ->
        CallInviteNative.nativeBeginCancelOutgoing(h, authGen)
    }

    fun onCancelOutgoingFinished(authGen: Long, callGen: Long, ok: Boolean, errorCode: String = ""): CallTransitionPlan =
        callTransition { h ->
            CallInviteNative.nativeOnCancelOutgoingFinished(h, authGen, callGen, ok, errorCode)
        }

    fun onOutgoingTimeout(authGen: Long, callGen: Long): CallTransitionPlan = callTransition { h ->
        CallInviteNative.nativeOnOutgoingTimeout(h, authGen, callGen)
    }

    fun beginAcceptIncoming(authGen: Long): CallTransitionPlan = callTransition { h ->
        CallInviteNative.nativeBeginAcceptIncoming(h, authGen)
    }

    fun onIncomingAccepted(
        authGen: Long,
        callGen: Long,
        ok: Boolean,
        payload: CallAcceptedPayload?,
        errorCode: String = ""
    ): CallTransitionPlan {
        val s = payload?.session
        val lk = payload?.liveKit
        return callTransition { h ->
            CallInviteNative.nativeOnIncomingAccepted(
                h, authGen, callGen, ok && s != null,
                s?.callId.orEmpty(), lk?.meetingId ?: s?.meetingId.orEmpty(),
                s?.callerUserId.orEmpty(), s?.calleeUserId.orEmpty(),
                lk?.url.orEmpty(), lk?.token.orEmpty(), errorCode
            )
        }
    }

    fun rejectIncoming(authGen: Long): CallTransitionPlan = callTransition { h ->
        CallInviteNative.nativeRejectIncoming(h, authGen)
    }

    fun onIncomingTimeout(authGen: Long, callGen: Long): CallTransitionPlan = callTransition { h ->
        CallInviteNative.nativeOnIncomingTimeout(h, authGen, callGen)
    }

    fun applyStreamEvent(
        authGen: Long,
        kind: Int,
        session: CallSessionUi,
        liveKit: LiveKitAuthCredentials? = null,
        nowMs: Long = System.currentTimeMillis(),
        localInMeeting: Boolean = false
    ): CallTransitionPlan = callTransition { h ->
        val stateWire = when (session.state) {
            CallSessionState.Ringing -> "ringing"
            CallSessionState.Accepted -> "accepted"
            CallSessionState.Rejected -> "rejected"
            CallSessionState.Cancelled -> "cancelled"
            CallSessionState.Timeout -> "timeout"
            CallSessionState.Busy -> "busy"
        }
        CallInviteNative.nativeApplyStreamEvent(
            h, authGen, kind, session.callId,
            liveKit?.meetingId ?: session.meetingId,
            session.callerUserId, session.calleeUserId, stateWire,
            session.expiresAtMs, 45,
            liveKit?.url.orEmpty(), liveKit?.token.orEmpty(),
            nowMs, localInMeeting
        )
    }

    fun completeMeetingHandoff(authGen: Long, callGen: Long): CallTransitionPlan = callTransition { h ->
        CallInviteNative.nativeCompleteMeetingHandoff(h, authGen, callGen)
    }

    override fun close() {
        handleLock.write {
            val h = nativeHandle
            nativeHandle = 0L
            if (h != 0L) {
                runCatchingLogged(LOG_TAG, "closeCallInviteCoordinator") { CallInviteNative.nativeDestroy(h) }
            }
        }
    }

    private fun decodeCallTransition(raw: Array<Any>?): CallTransitionPlan {
        if (raw == null || raw.isEmpty()) return CallTransitionPlan()
        val scalars = raw[0] as? LongArray ?: return CallTransitionPlan()
        if (scalars.size < 7) return CallTransitionPlan()
        val flags = scalars[0]
        return CallTransitionPlan(
            accepted = (flags and CallInviteNative.FLAG_ACCEPTED) != 0L,
            ignoredStale = (flags and CallInviteNative.FLAG_IGNORED_STALE) != 0L,
            buffered = (flags and CallInviteNative.FLAG_BUFFERED) != 0L,
            stateChanged = (flags and CallInviteNative.FLAG_STATE_CHANGED) != 0L,
            phase = scalars[1].toInt(),
            authGeneration = scalars[2],
            callGeneration = scalars[3],
            staleEventCount = scalars[4],
            startRingtone = (flags and CallInviteNative.FLAG_START_RINGTONE) != 0L,
            stopRingtone = (flags and CallInviteNative.FLAG_STOP_RINGTONE) != 0L,
            startRingback = (flags and CallInviteNative.FLAG_START_RINGBACK) != 0L,
            stopRingback = (flags and CallInviteNative.FLAG_STOP_RINGBACK) != 0L,
            armTimeout = (flags and CallInviteNative.FLAG_ARM_TIMEOUT) != 0L,
            disarmTimeout = (flags and CallInviteNative.FLAG_DISARM_TIMEOUT) != 0L,
            timeoutMs = scalars[5],
            emitIncoming = (flags and CallInviteNative.FLAG_EMIT_INCOMING) != 0L,
            emitSilentMissed = (flags and CallInviteNative.FLAG_EMIT_SILENT_MISSED) != 0L,
            emitAcceptedHandoff = (flags and CallInviteNative.FLAG_EMIT_ACCEPTED_HANDOFF) != 0L,
            matchedOutgoing = (flags and CallInviteNative.FLAG_MATCHED_OUTGOING) != 0L,
            matchedIncoming = (flags and CallInviteNative.FLAG_MATCHED_INCOMING) != 0L,
            emitEnded = (flags and CallInviteNative.FLAG_EMIT_ENDED) != 0L,
            acquireEntryReservation = (flags and CallInviteNative.FLAG_ACQUIRE_ENTRY_RESERVATION) != 0L,
            releaseEntryReservation = (flags and CallInviteNative.FLAG_RELEASE_ENTRY_RESERVATION) != 0L,
            terminalReason = scalars[6].toInt(),
            sendCancelCallId = (raw.getOrNull(1) as? String).orEmpty(),
            sendRejectCallId = (raw.getOrNull(2) as? String).orEmpty(),
            sendRejectReason = (raw.getOrNull(3) as? String).orEmpty(),
            noticeCode = (raw.getOrNull(4) as? String).orEmpty(),
            sessionCallId = (raw.getOrNull(5) as? String).orEmpty()
        )
    }
}

data class CatalogRefreshCompletion(
    val accepted: Boolean,
    val commitSnapshot: Boolean,
    val deferredDueToWrite: Boolean,
    val ignoredStale: Boolean,
    val clearLoading: Boolean,
    val pendingRefresh: Boolean
)

data class CatalogWriteCompletion(
    val accepted: Boolean,
    val ignoredStale: Boolean,
    val shouldRefreshUpcoming: Boolean,
    val shouldRefreshHistory: Boolean
)

/**
 * Shared MeetingCatalogCoordinator fail-fast JNI bridge backed solely by C++ cohavora_business_core.
 */
class MeetingCatalogCoordinatorBridge : Closeable {
    private val handleLock = ReentrantReadWriteLock()
    @Volatile
    private var nativeHandle: Long = MeetingCatalogNative.nativeCreate().also { handle ->
        check(handle != 0L) { "Failed to allocate native MeetingCatalogCoordinator" }
        Log.i("CohavoraE2E", "[Catalog] coordinator backend=native-cpp")
    }

    fun resetForAuthGeneration(authGen: Long) {
        handleLock.read {
            val h = nativeHandle
            if (h != 0L) {
                MeetingCatalogNative.nativeResetForAuthGeneration(h, authGen)
            }
        }
    }

    fun beginUpcomingRefresh(authGen: Long): Long? {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read null
            val res = MeetingCatalogNative.nativeBeginUpcomingRefresh(h, authGen)
            if (res.size >= 3 && res[0] == 1L) res[2] else null
        }
    }

    fun completeUpcomingRefresh(authGen: Long, listGen: Long, ok: Boolean): CatalogRefreshCompletion {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read CatalogRefreshCompletion(false, false, false, true, false, false)
            val res = MeetingCatalogNative.nativeCompleteUpcomingRefresh(h, authGen, listGen, ok)
            if (res.size < 6) return@read CatalogRefreshCompletion(false, false, false, true, false, false)
            CatalogRefreshCompletion(res[0] == 1L, res[1] == 1L, res[2] == 1L, res[3] == 1L, res[4] == 1L, res[5] == 1L)
        }
    }

    fun beginDetailRefresh(authGen: Long, meetingId: String): Long? {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read null
            val res = MeetingCatalogNative.nativeBeginDetailRefresh(h, authGen, meetingId)
            if (res.size >= 3 && res[0] == 1L) res[2] else null
        }
    }

    fun completeDetailRefresh(authGen: Long, meetingId: String, detailGen: Long, ok: Boolean): CatalogRefreshCompletion {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read CatalogRefreshCompletion(false, false, false, true, false, false)
            val res = MeetingCatalogNative.nativeCompleteDetailRefresh(h, authGen, meetingId, detailGen, ok)
            if (res.size < 6) return@read CatalogRefreshCompletion(false, false, false, true, false, false)
            CatalogRefreshCompletion(res[0] == 1L, res[1] == 1L, res[2] == 1L, res[3] == 1L, res[4] == 1L, res[5] == 1L)
        }
    }

    fun beginWriteOperation(authGen: Long): Long? {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read null
            val res = MeetingCatalogNative.nativeBeginWriteOperation(h, authGen)
            if (res.size >= 3 && res[0] == 1L) res[2] else null
        }
    }

    fun completeWriteOperation(
        authGen: Long,
        writeId: Long,
        ok: Boolean,
        alsoRefreshHistory: Boolean = false
    ): CatalogWriteCompletion {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read CatalogWriteCompletion(false, true, false, false)
            val res = MeetingCatalogNative.nativeCompleteWriteOperation(h, authGen, writeId, ok, alsoRefreshHistory)
            if (res.size < 4) return@read CatalogWriteCompletion(false, true, false, false)
            CatalogWriteCompletion(res[0] == 1L, res[1] == 1L, res[2] == 1L, res[3] == 1L)
        }
    }

    fun setActiveMeeting(authGen: Long, meetingId: String, meetingCode: String): Boolean {
        return handleLock.read {
            val h = nativeHandle
            h != 0L && MeetingCatalogNative.nativeSetActiveMeeting(h, authGen, meetingId, meetingCode)
        }
    }

    fun matchesActiveMeeting(
        sessionActiveId: String,
        sessionActiveCode: String,
        engineActiveId: String,
        engineActiveCode: String,
        candidateId: String,
        candidateCode: String
    ): Boolean = MeetingCatalogNative.nativeMatchesActiveMeeting(
        sessionActiveId, sessionActiveCode, engineActiveId, engineActiveCode, candidateId, candidateCode
    )

    override fun close() {
        handleLock.write {
            val h = nativeHandle
            nativeHandle = 0L
            if (h != 0L) {
                runCatchingLogged(LOG_TAG, "closeMeetingCatalogCoordinator") { MeetingCatalogNative.nativeDestroy(h) }
            }
        }
    }
}

data class WatchDispatchOutput(
    val fixedIds: List<String>,
    val viewportIds: List<String>
)

/**
 * Shared PresenceWatchCoordinator fail-fast JNI bridge backed solely by C++ cohavora_business_core.
 */
class PresenceWatchCoordinatorBridge : Closeable {
    private val handleLock = ReentrantReadWriteLock()
    @Volatile
    private var nativeHandle: Long = PresenceWatchNative.nativeCreate().also { handle ->
        check(handle != 0L) { "Failed to allocate native PresenceWatchCoordinator" }
        Log.i("CohavoraE2E", "[Presence] coordinator backend=native-cpp")
    }

    fun reset(authGen: Long) {
        handleLock.read {
            val h = nativeHandle
            if (h != 0L) {
                PresenceWatchNative.nativeReset(h, authGen)
            }
        }
    }

    fun setFixedIds(authGen: Long, ids: List<String>, streamConnected: Boolean): WatchDispatchOutput? {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read null
            decodePlan(PresenceWatchNative.nativeSetFixedIds(h, authGen, ids.toTypedArray(), streamConnected))
        }
    }

    fun setViewportIds(authGen: Long, source: Int, ids: List<String>, nowMs: Long): Long {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read -1L
            PresenceWatchNative.nativeSetViewportIds(h, authGen, source, ids.toTypedArray(), nowMs)
        }
    }

    fun clearViewportSource(authGen: Long, source: Int, nowMs: Long): Long {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read -1L
            PresenceWatchNative.nativeClearViewportSource(h, authGen, source, nowMs)
        }
    }

    fun flushIfDue(authGen: Long, nowMs: Long, streamConnected: Boolean, force: Boolean = false): WatchDispatchOutput? {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read null
            decodePlan(PresenceWatchNative.nativeFlushIfDue(h, authGen, nowMs, streamConnected, force))
        }
    }

    fun onStreamConnected(authGen: Long): WatchDispatchOutput? {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read null
            decodePlan(PresenceWatchNative.nativeOnStreamConnected(h, authGen))
        }
    }

    fun onStreamDisconnected(authGen: Long) {
        handleLock.read {
            val h = nativeHandle
            if (h != 0L) {
                PresenceWatchNative.nativeOnStreamDisconnected(h, authGen)
            }
        }
    }

    override fun close() {
        handleLock.write {
            val h = nativeHandle
            nativeHandle = 0L
            if (h != 0L) {
                runCatchingLogged(LOG_TAG, "closePresenceWatchCoordinator") { PresenceWatchNative.nativeDestroy(h) }
            }
        }
    }

    private fun decodePlan(raw: Array<Any>?): WatchDispatchOutput? {
        if (raw == null || raw.size < 2) return null
        val fixed = (raw[0] as? Array<*>)?.mapNotNull { it as? String } ?: emptyList()
        val viewport = (raw[1] as? Array<*>)?.mapNotNull { it as? String } ?: emptyList()
        return WatchDispatchOutput(fixed, viewport)
    }
}
