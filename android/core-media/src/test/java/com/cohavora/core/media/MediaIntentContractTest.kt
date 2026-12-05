// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.MediaIntentActions
import com.cohavora.core.model.MediaInterruptReasons
import com.cohavora.core.model.ReconnectMediaPolicy
import com.cohavora.core.model.ShareQualityStatus
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class MediaIntentContractTest {

    @Test
    fun userMuteDuringInterruptionSuppressesAutoResume() {
        NativeMediaIntentDriver.create().use { ctrl ->
            assertEquals("native-cpp", ctrl.backendName)
            var t = ctrl.beginSession(1L, ReconnectMediaPolicy.PreserveIntent, true, false)
            assertTrue(t.accepted && t.snapshot.micDesired && t.snapshot.micEffective)

            t = ctrl.onSystemInterrupt(1L, MediaInterruptReasons.AUDIO_FOCUS_TRANSIENT)
            assertTrue(t.accepted && (t.actions and MediaIntentActions.SUSPEND_MIC) != 0L)
            assertTrue(t.snapshot.micSuspendedBySystem && t.snapshot.micAutoResumePermitted)

            t = ctrl.setUserMicDesired(1L, false)
            assertTrue(t.accepted && !t.snapshot.micDesired && !t.snapshot.micAutoResumePermitted)

            t = ctrl.onSystemResume(1L, MediaInterruptReasons.AUDIO_FOCUS_TRANSIENT)
            assertTrue(t.accepted && (t.actions and MediaIntentActions.RESUME_MIC) == 0L)
            assertFalse(t.snapshot.micEffective || t.snapshot.micDesired)
        }
    }

    @Test
    fun unmutedMicAndSharePauseSourcesBehaveCleanlyAcrossInterruptions() {
        NativeMediaIntentDriver.create().use { ctrl ->
            assertEquals("native-cpp", ctrl.backendName)
            assertTrue(ctrl.beginSession(2L, ReconnectMediaPolicy.PreserveIntent, true, true, "cam0").accepted)
            assertTrue(ctrl.onShareStarted(2L, 0).accepted)

            // User-paused share stays paused after transient call ends.
            var t = ctrl.setUserSharePaused(2L, true)
            assertTrue(t.accepted && t.actions == MediaIntentActions.PAUSE_SHARE)
            t = ctrl.onSystemInterrupt(2L, MediaInterruptReasons.SYSTEM_CALL, pauseShareOnInterrupt = true)
            assertTrue(t.accepted && t.snapshot.shareSystemPaused && !t.snapshot.shareAutoResumePermitted)
            t = ctrl.onSystemResume(2L, MediaInterruptReasons.SYSTEM_CALL)
            assertTrue(t.accepted && (t.actions and MediaIntentActions.RESUME_SHARE) == 0L)
            assertTrue(t.snapshot.shareUserPaused && t.snapshot.shareEffectivePaused)

            // System-paused share resumes after call ends once user unpauses.
            t = ctrl.setUserSharePaused(2L, false)
            assertTrue(t.accepted && t.actions == MediaIntentActions.RESUME_SHARE)
            t = ctrl.onSystemInterrupt(2L, MediaInterruptReasons.SYSTEM_CALL, pauseShareOnInterrupt = true)
            assertTrue(t.accepted && t.actions == MediaIntentActions.PAUSE_SHARE)
            t = ctrl.onSystemResume(2L, MediaInterruptReasons.SYSTEM_CALL)
            assertTrue(t.accepted && t.actions == MediaIntentActions.RESUME_SHARE)
        }
    }

    @Test
    fun shareQualityRevisionMonotonicityAndRollback() {
        NativeMediaIntentDriver.create().use { ctrl ->
            assertEquals("native-cpp", ctrl.backendName)
            assertTrue(ctrl.beginSession(3L, ReconnectMediaPolicy.PreserveIntent, false, false).accepted)
            assertTrue(ctrl.onShareStarted(3L, 1).accepted)

            var t = ctrl.requestShareQuality(3L, 2)
            assertTrue(t.accepted && t.snapshot.shareQualityRevision == 1L)
            t = ctrl.requestShareQuality(3L, 3)
            assertTrue(t.accepted && t.snapshot.shareQualityRevision == 2L)

            // Stale rev 1 rejected
            t = ctrl.onShareQualityResult(3L, 1L, 2, ShareQualityStatus.Applied)
            assertFalse(t.accepted)
            assertEquals(1, t.snapshot.staleEventCount)

            // Fallback rev 2 accepted
            t = ctrl.onShareQualityResult(3L, 2L, 2, ShareQualityStatus.Fallback)
            assertTrue(t.accepted && t.snapshot.effectiveShareQuality == 2)
            assertEquals(ShareQualityStatus.Fallback, t.snapshot.shareQualityStatus)

            // Rejected rev 3 rolls back to effective 2
            t = ctrl.requestShareQuality(3L, 4)
            assertTrue(t.accepted && t.snapshot.shareQualityRevision == 3L)
            t = ctrl.onShareQualityResult(3L, 3L, 2, ShareQualityStatus.Rejected)
            assertTrue(t.accepted && (t.actions and MediaIntentActions.ROLLBACK_SHARE_QUALITY) != 0L)
            assertEquals(2, t.snapshot.requestedShareQuality)
            assertEquals(2, t.snapshot.effectiveShareQuality)
        }
    }

    @Test
    fun cameraHotplugFallbackAndManualOffSuppression() {
        NativeMediaIntentDriver.create().use { ctrl ->
            assertEquals("native-cpp", ctrl.backendName)
            assertTrue(ctrl.beginSession(4L, ReconnectMediaPolicy.PreserveIntent, false, true, "usb-cam").accepted)

            var t = ctrl.onCameraDevicesChanged(4L, listOf("built-cam"), "usb-cam")
            assertTrue(t.accepted)
            assertEquals(MediaIntentActions.SUSPEND_CAM or MediaIntentActions.RECOVER_CAMERA, t.actions)
            assertEquals("built-cam", t.snapshot.selectedCameraId)

            t = ctrl.onCameraDevicesChanged(4L, emptyList(), "built-cam")
            assertTrue(t.accepted && t.actions == MediaIntentActions.SUSPEND_CAM)
            assertFalse(t.snapshot.camEffective)

            t = ctrl.onCameraDevicesChanged(4L, listOf("built-cam", "usb-cam"), "")
            assertTrue(t.accepted && t.actions == MediaIntentActions.RECOVER_CAMERA)
            assertEquals("usb-cam", t.snapshot.selectedCameraId)

            assertTrue(ctrl.onCameraDevicesChanged(4L, emptyList(), "usb-cam").accepted)
            assertTrue(ctrl.setUserCamDesired(4L, false).accepted)
            t = ctrl.onCameraDevicesChanged(4L, listOf("usb-cam"), "")
            assertTrue(t.accepted && (t.actions and MediaIntentActions.RECOVER_CAMERA) == 0L)
            assertFalse(t.snapshot.camEffective)
        }
    }

    @Test
    fun reconnectPoliciesAndStackedInterruptions() {
        NativeMediaIntentDriver.create().use { android ->
            assertEquals("native-cpp", android.backendName)
            assertTrue(android.beginSession(5L, ReconnectMediaPolicy.MuteOnReconnect, true, true).accepted)
            var t = android.onReconnectStarted(5L)
            assertTrue(t.accepted && !t.snapshot.micDesired && !t.snapshot.camDesired)
            t = android.onReconnected(5L)
            assertTrue(t.accepted && t.actions == MediaIntentActions.NONE)
        }

        NativeMediaIntentDriver.create().use { desktop ->
            assertEquals("native-cpp", desktop.backendName)
            assertTrue(desktop.beginSession(6L, ReconnectMediaPolicy.PreserveIntent, true, true).accepted)
            assertTrue(desktop.onSystemInterrupt(6L, MediaInterruptReasons.SYSTEM_SUSPEND).accepted)
            assertTrue(desktop.onSystemInterrupt(6L, MediaInterruptReasons.APP_BACKGROUND).accepted)
            var t = desktop.onSystemResume(6L, MediaInterruptReasons.SYSTEM_SUSPEND)
            assertTrue(t.accepted && t.actions == MediaIntentActions.RESUME_MIC)
            assertFalse(t.snapshot.camEffective)
            t = desktop.onSystemResume(6L, MediaInterruptReasons.APP_BACKGROUND)
            assertTrue(t.accepted && t.actions == MediaIntentActions.RESUME_CAM)
            assertTrue(t.snapshot.camEffective)
        }
    }
}
