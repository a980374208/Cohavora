// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.LifecycleTrackKind
import com.cohavora.core.model.ReconnectMediaPolicy
import com.cohavora.core.model.SessionLifecycleActions
import com.cohavora.core.model.SessionLifecyclePhase
import com.cohavora.core.model.SessionStartConfig
import com.cohavora.core.model.SessionStartupMode
import com.cohavora.core.model.StartupOutcome
import com.cohavora.core.model.TrackStartupRequirement
import com.cohavora.core.model.TrackStartupState
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class SessionLifecycleParityTest {

    private fun batchConfig(gen: Long, encryptionRequired: Boolean) = SessionStartConfig(
        sessionGeneration = gen,
        startupMode = SessionStartupMode.BatchAllOrNothing,
        reconnectPolicy = ReconnectMediaPolicy.PreserveIntent,
        encryptionRequired = encryptionRequired,
        audioRequirement = TrackStartupRequirement.Optional,
        videoRequirement = TrackStartupRequirement.Optional
    )

    private fun androidConfig(
        gen: Long,
        encryptionRequired: Boolean,
        audioReq: TrackStartupRequirement,
        videoReq: TrackStartupRequirement
    ) = SessionStartConfig(
        sessionGeneration = gen,
        startupMode = SessionStartupMode.PerTrackIndependent,
        reconnectPolicy = ReconnectMediaPolicy.MuteOnReconnect,
        encryptionRequired = encryptionRequired,
        audioRequirement = audioReq,
        videoRequirement = videoReq
    )

    @Test
    fun windowsBatchNormalAndFailureVectors() {
        NativeSessionLifecycleDriver.create().use { sm ->
            assertEquals("native-cpp", sm.backendName)
            var r = sm.beginSession(batchConfig(1L, false))
            assertTrue(r.accepted)
            assertEquals(SessionLifecyclePhase.ConnectingRoom, r.snapshot.phase)

            r = sm.onRoomConnected(1L, 11L)
            assertTrue(r.accepted)
            assertEquals(SessionLifecyclePhase.StartingLocalMedia, r.snapshot.phase)
            assertEquals(SessionLifecycleActions.PRESENT_ROOM or SessionLifecycleActions.START_LOCAL_MEDIA, r.actions)
            assertTrue(r.snapshot.roomPresentable)
            assertFalse(r.snapshot.operationalReady)

            r = sm.onBatchMediaPublished(1L)
            assertTrue(r.accepted)
            assertEquals(SessionLifecyclePhase.InMeeting, r.snapshot.phase)
            assertEquals(StartupOutcome.Committed, r.snapshot.startupOutcome)
            assertTrue(r.snapshot.operationalReady)
            assertEquals(SessionLifecycleActions.NOTIFY_OPERATIONAL_READY, r.actions)

            // Non-encrypted failure -> DegradedListenOnly
            assertTrue(sm.beginSession(batchConfig(2L, false)).accepted)
            assertTrue(sm.onRoomConnected(2L, 12L).accepted)
            r = sm.onBatchMediaFailed(2L)
            assertTrue(r.accepted)
            assertEquals(StartupOutcome.DegradedListenOnly, r.snapshot.startupOutcome)
            assertTrue(r.snapshot.listenOnly)
            assertTrue(r.snapshot.operationalReady)
            assertFalse(r.snapshot.allowAutoResumeMediaAfterReconnect)

            // Encrypted failure -> RollingBack -> Failed
            assertTrue(sm.beginSession(batchConfig(3L, true)).accepted)
            assertTrue(sm.onRoomConnected(3L, 13L).accepted)
            r = sm.onBatchMediaFailed(3L)
            assertTrue(r.accepted)
            assertEquals(SessionLifecyclePhase.RollingBack, r.snapshot.phase)
            assertEquals(StartupOutcome.Failed, r.snapshot.startupOutcome)
            assertEquals(SessionLifecycleActions.ROLLBACK_ROOM, r.actions)
            r = sm.completeTeardown(3L)
            assertTrue(r.accepted)
            assertEquals(SessionLifecyclePhase.Failed, r.snapshot.phase)
            assertEquals(SessionLifecycleActions.NOTIFY_SESSION_ENDED, r.actions)
        }
    }

    @Test
    fun windowsStartupReconnectRacesAndIdempotence() {
        NativeSessionLifecycleDriver.create().use { sm ->
            assertEquals("native-cpp", sm.backendName)
            assertTrue(sm.beginSession(batchConfig(4L, false)).accepted)
            assertTrue(sm.onRoomConnected(4L, 14L).accepted)
            var r = sm.onReconnecting(4L)
            assertTrue(r.accepted)
            assertTrue(r.snapshot.reconnectPending)
            assertFalse(r.snapshot.operationalReady)
            r = sm.onReconnected(4L, 15L)
            assertTrue(r.accepted)
            assertEquals(SessionLifecyclePhase.Reconnecting, r.snapshot.phase)
            assertFalse(r.snapshot.reconnectPending)
            assertFalse(r.snapshot.operationalReady)
            r = sm.onBatchMediaPublished(4L)
            assertTrue(r.accepted)
            assertEquals(SessionLifecyclePhase.InMeeting, r.snapshot.phase)
            assertTrue(r.snapshot.operationalReady)

            // Duplicate reconnect/reconnected idempotence
            assertTrue(sm.onReconnecting(4L).accepted)
            assertFalse(sm.onReconnecting(4L).accepted)
            assertTrue(sm.onReconnected(4L, 16L).accepted)
            assertFalse(sm.onReconnected(4L, 16L).accepted)
        }
    }

    @Test
    fun androidPerTrackAndDegradationVectors() {
        NativeSessionLifecycleDriver.create().use { sm ->
            assertEquals("native-cpp", sm.backendName)

            // 0-track listen-only commits immediately (even when encrypted)
            for (enc in booleanArrayOf(false, true)) {
                assertTrue(
                    sm.beginSession(
                        androidConfig(7L, enc, TrackStartupRequirement.NotRequested, TrackStartupRequirement.NotRequested)
                    ).accepted
                )
                val r = sm.onRoomConnected(7L, 20L)
                assertTrue(r.accepted)
                assertEquals(SessionLifecyclePhase.InMeeting, r.snapshot.phase)
                assertEquals(StartupOutcome.Committed, r.snapshot.startupOutcome)
                assertTrue(r.snapshot.operationalReady)
            }

            // PermissionDenied camera + Ready audio -> DegradedPartialMedia
            assertTrue(
                sm.beginSession(
                    androidConfig(9L, false, TrackStartupRequirement.Optional, TrackStartupRequirement.Optional)
                ).accepted
            )
            assertTrue(sm.onRoomConnected(9L, 22L).accepted)
            assertTrue(sm.onTrackStartupResult(9L, LifecycleTrackKind.Video, TrackStartupState.PermissionDenied).accepted)
            var r = sm.onTrackStartupResult(9L, LifecycleTrackKind.Audio, TrackStartupState.Ready)
            assertTrue(r.accepted)
            assertEquals(StartupOutcome.DegradedPartialMedia, r.snapshot.startupOutcome)
            assertEquals(TrackStartupState.Ready, r.snapshot.audioState)
            assertEquals(TrackStartupState.PermissionDenied, r.snapshot.videoState)
            assertTrue(r.snapshot.operationalReady)
            assertFalse(r.snapshot.listenOnly)

            // Both optional fail -> DegradedListenOnly
            assertTrue(
                sm.beginSession(
                    androidConfig(11L, false, TrackStartupRequirement.Optional, TrackStartupRequirement.Optional)
                ).accepted
            )
            assertTrue(sm.onRoomConnected(11L, 24L).accepted)
            assertTrue(sm.onTrackStartupResult(11L, LifecycleTrackKind.Audio, TrackStartupState.Failed).accepted)
            r = sm.onTrackStartupResult(11L, LifecycleTrackKind.Video, TrackStartupState.PermissionDenied)
            assertTrue(r.accepted)
            assertEquals(StartupOutcome.DegradedListenOnly, r.snapshot.startupOutcome)
            assertTrue(r.snapshot.listenOnly)
            assertTrue(r.snapshot.operationalReady)

            // Required track failure or fatal E2EE error -> RollingBack -> Failed
            assertTrue(
                sm.beginSession(
                    androidConfig(12L, true, TrackStartupRequirement.Required, TrackStartupRequirement.Optional)
                ).accepted
            )
            assertTrue(sm.onRoomConnected(12L, 25L).accepted)
            r = sm.onTrackStartupResult(12L, LifecycleTrackKind.Audio, TrackStartupState.Failed)
            assertTrue(r.accepted)
            assertEquals(SessionLifecyclePhase.RollingBack, r.snapshot.phase)
            assertEquals(TrackStartupState.Cancelled, r.snapshot.videoState)
            assertEquals(SessionLifecycleActions.ROLLBACK_ROOM, r.actions)
        }
    }

    @Test
    fun androidCancelLateTrackStaleIsolationAndMuteOnReconnectVectors() {
        NativeSessionLifecycleDriver.create().use { sm ->
            assertEquals("native-cpp", sm.backendName)

            // Cancel during StartingLocalMedia + late Ready -> CLEANUP_LATE_TRACK + stale count
            assertTrue(
                sm.beginSession(
                    androidConfig(15L, false, TrackStartupRequirement.Optional, TrackStartupRequirement.Optional)
                ).accepted
            )
            assertTrue(sm.onRoomConnected(15L, 28L).accepted)
            assertTrue(sm.onCancelOrLeave(15L).accepted)
            var r = sm.onTrackStartupResult(15L, LifecycleTrackKind.Audio, TrackStartupState.Ready)
            assertFalse(r.accepted)
            assertTrue((r.actions and SessionLifecycleActions.CLEANUP_LATE_TRACK) != 0L)
            assertEquals(1, r.snapshot.staleEventCount)

            // MuteOnReconnect interrupts optional startup cleanly without deadlock
            assertTrue(
                sm.beginSession(
                    androidConfig(201L, false, TrackStartupRequirement.Optional, TrackStartupRequirement.Optional)
                ).accepted
            )
            assertTrue(sm.onRoomConnected(201L, 42L).accepted)
            assertTrue(sm.onTrackStartupResult(201L, LifecycleTrackKind.Audio, TrackStartupState.Ready).accepted)
            r = sm.onReconnecting(201L)
            assertTrue(r.accepted)
            assertTrue(r.snapshot.startupCommitted)
            assertEquals(StartupOutcome.DegradedPartialMedia, r.snapshot.startupOutcome)
            assertEquals(TrackStartupState.Cancelled, r.snapshot.videoState)
            assertFalse(r.snapshot.listenOnly)
            assertTrue((r.actions and SessionLifecycleActions.STOP_AND_MUTE_LOCAL_MEDIA) != 0L)
            r = sm.onReconnected(201L, 43L)
            assertTrue(r.accepted)
            assertEquals(SessionLifecyclePhase.InMeeting, r.snapshot.phase)
            assertTrue(r.snapshot.operationalReady)
            assertTrue((r.actions and SessionLifecycleActions.STOP_AND_MUTE_LOCAL_MEDIA) != 0L)
        }
    }
}
