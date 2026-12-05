// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.network

import com.cohavora.core.model.CallAcceptedPayload
import com.cohavora.core.model.CallMediaType
import com.cohavora.core.model.CallMode
import com.cohavora.core.model.CallSessionState
import com.cohavora.core.model.CallSessionUi
import com.cohavora.core.model.LiveKitAuthCredentials
import com.cohavora.kernel.CallInviteNative
import com.cohavora.kernel.PresenceWatchNative
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class SharedOrchestrationBridgesTest {

    @Test
    fun callInviteCoordinatorHandlesCancelWhileStartingAcceptRaceAndAuthReset() {
        val bridge = CallInviteCoordinatorBridge()
        try {
            val init = bridge.setAuthGeneration(1L)
            assertTrue(init.accepted)
            assertEquals(CallInviteNative.PHASE_IDLE, init.phase)

            // Cancel while OutgoingStarting defers sendCancelCallId until startCall HTTP resolves.
            val b1 = bridge.beginOutgoing(1L, "u-alice", "u-bob", localInMeeting = false)
            assertTrue(b1.accepted)
            assertTrue(b1.acquireEntryReservation)
            assertEquals(CallInviteNative.PHASE_OUTGOING_STARTING, b1.phase)
            val earlyCancel = bridge.beginCancelOutgoing(1L)
            assertTrue(earlyCancel.accepted)
            assertEquals("", earlyCancel.sendCancelCallId)

            val session = CallSessionUi(
                callId = "call-1",
                meetingId = "m-1",
                meetingTitle = "",
                mode = CallMode.Direct,
                mediaType = CallMediaType.Video,
                callerUserId = "u-alice",
                callerNickname = "Alice",
                calleeUserId = "u-bob",
                calleeNickname = "Bob",
                state = CallSessionState.Ringing,
                e2eeRequired = false,
                expiresAtMs = 50000L
            )
            val started = bridge.onOutgoingStarted(1L, b1.callGeneration, true, session, 1000L)
            assertTrue(started.accepted)
            assertEquals("call-1", started.sendCancelCallId)
            assertEquals(CallInviteNative.PHASE_CANCELLING, started.phase)
            val finishedCancel = bridge.onCancelOutgoingFinished(1L, started.callGeneration, true)
            assertTrue(finishedCancel.accepted)
            assertTrue(finishedCancel.releaseEntryReservation)
            assertEquals(CallInviteNative.PHASE_IDLE, finishedCancel.phase)

            // Incoming -> Accepting -> Cancelled via WS -> late acceptCall HTTP is rejected as stale.
            val inc = CallSessionUi(
                callId = "call-in-9",
                meetingId = "m-9",
                meetingTitle = "1v1",
                mode = CallMode.Direct,
                mediaType = CallMediaType.Audio,
                callerUserId = "u-bob",
                callerNickname = "Bob",
                calleeUserId = "u-alice",
                calleeNickname = "Alice",
                state = CallSessionState.Ringing,
                e2eeRequired = false,
                expiresAtMs = 50000L
            )
            val evIn = bridge.applyStreamEvent(1L, CallInviteNative.EVENT_INCOMING, inc, nowMs = 2000L)
            assertTrue(evIn.emitIncoming)
            val accStart = bridge.beginAcceptIncoming(1L)
            assertTrue(accStart.accepted)
            assertTrue(accStart.acquireEntryReservation)
            assertEquals(CallInviteNative.PHASE_ACCEPTING, accStart.phase)

            val wsCancel = bridge.applyStreamEvent(1L, CallInviteNative.EVENT_CANCELLED, inc, nowMs = 2010L)
            assertTrue(wsCancel.accepted)
            assertTrue(wsCancel.releaseEntryReservation)
            assertTrue(wsCancel.emitEnded)
            assertEquals(CallInviteNative.PHASE_IDLE, wsCancel.phase)

            val staleAccept = bridge.onIncomingAccepted(
                1L,
                accStart.callGeneration,
                true,
                CallAcceptedPayload(inc, LiveKitAuthCredentials("wss://lk", "tok", "m-9"))
            )
            assertFalse(staleAccept.accepted)
            assertTrue(staleAccept.ignoredStale)

            // Account switch clears any active invite & rejects stale generation operations.
            val evIn2 = bridge.applyStreamEvent(1L, CallInviteNative.EVENT_INCOMING, inc, nowMs = 3000L)
            assertTrue(evIn2.emitIncoming)
            val reset2 = bridge.setAuthGeneration(2L)
            assertTrue(reset2.stopRingtone)
            assertTrue(reset2.releaseEntryReservation)
            assertTrue(bridge.beginAcceptIncoming(1L).ignoredStale)
        } finally {
            bridge.close()
        }
    }

    @Test
    fun meetingCatalogCoordinatorDefersPreWriteSnapshotAndIsolatesAuthGenerations() {
        val cat = MeetingCatalogCoordinatorBridge()
        try {
            cat.resetForAuthGeneration(5L)
            val g1 = cat.beginUpcomingRefresh(5L)!!
            val w1 = cat.beginWriteOperation(5L)!!

            val preWriteComplete = cat.completeUpcomingRefresh(5L, g1, true)
            assertTrue(preWriteComplete.accepted)
            assertFalse(preWriteComplete.commitSnapshot)
            assertTrue(preWriteComplete.deferredDueToWrite)

            val writeDone = cat.completeWriteOperation(5L, w1, ok = true)
            assertTrue(writeDone.accepted)
            assertTrue(writeDone.shouldRefreshUpcoming)

            val g2 = cat.beginUpcomingRefresh(5L)!!
            val freshDone = cat.completeUpcomingRefresh(5L, g2, true)
            assertTrue(freshDone.commitSnapshot)
            assertFalse(cat.completeUpcomingRefresh(5L, g2, true).accepted)

            assertTrue(cat.matchesActiveMeeting("", "", "842-910-365", "", "842910365", ""))

            cat.resetForAuthGeneration(6L)
            assertNull(cat.beginUpcomingRefresh(5L))
        } finally {
            cat.close()
        }
    }

    @Test
    fun presenceWatchCoordinatorCoalesces150MsAndPrioritizesPickerOverPage() {
        val pw = PresenceWatchCoordinatorBridge()
        try {
            pw.reset(1L)
            val rawIds = (0 until 240).map { "u-${999 - it}" }
            assertEquals(150L, pw.setViewportIds(1L, PresenceWatchNative.SOURCE_PAGE, rawIds, 1000L))
            assertNull(pw.flushIfDue(1L, 1100L, streamConnected = true))

            val plan = pw.flushIfDue(1L, 1150L, streamConnected = true)
            assertNotNull(plan)
            assertEquals(200, plan!!.viewportIds.size)
            assertEquals("u-800", plan.viewportIds.first())
            assertEquals("u-999", plan.viewportIds.last())

            pw.setViewportIds(1L, PresenceWatchNative.SOURCE_PICKER, listOf("picker-1"), 2000L)
            val pickerPlan = pw.flushIfDue(1L, 2150L, streamConnected = true)
            assertEquals(listOf("picker-1"), pickerPlan?.viewportIds)

            pw.clearViewportSource(1L, PresenceWatchNative.SOURCE_PICKER, 2200L)
            val restoredPlan = pw.flushIfDue(1L, 2350L, streamConnected = true)
            assertEquals(200, restoredPlan?.viewportIds?.size)
        } finally {
            pw.close()
        }
    }
}
