// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class MeetingStartupStateMachineTest {

    @Test
    fun happyPathReachesInMeeting() {
        val sm = MeetingStartupStateMachine()
        assertEquals(StartupPhase.Idle, sm.current().phase)

        val gen = sm.beginConnecting()
        assertTrue(gen > 0L)
        assertEquals(StartupPhase.ConnectingRoom, sm.current().phase)

        assertTrue(sm.onRoomConnected(gen))
        assertEquals(StartupPhase.RoomConnected, sm.current().phase)

        assertTrue(sm.onStartingLocalMedia(gen))
        assertEquals(StartupPhase.StartingLocalMedia, sm.current().phase)

        assertTrue(sm.onInMeeting(gen))
        assertEquals(StartupPhase.InMeeting, sm.current().phase)
    }

    @Test
    fun staleGenerationCallbacksAreRejectedAfterRollback() {
        val sm = MeetingStartupStateMachine()
        val staleGen = sm.beginConnecting()
        assertTrue(sm.rollback(staleGen, "connect timeout"))
        assertEquals(StartupPhase.Idle, sm.current().phase)
        assertEquals("connect timeout", sm.current().failureReason)

        assertFalse(sm.onRoomConnected(staleGen))
        assertFalse(sm.onStartingLocalMedia(staleGen))
        assertFalse(sm.onInMeeting(staleGen))

        val freshGen = sm.beginConnecting()
        assertTrue(freshGen > staleGen)
        assertFalse(sm.onRoomConnected(staleGen))
        assertTrue(sm.onRoomConnected(freshGen))
    }

    @Test
    fun illegalStateSkipIsRejected() {
        val sm = MeetingStartupStateMachine()
        val gen = sm.beginConnecting()
        assertFalse(sm.onStartingLocalMedia(gen))
        assertFalse(sm.onInMeeting(gen))
        assertEquals(StartupPhase.ConnectingRoom, sm.current().phase)
    }
}
