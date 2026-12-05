// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class MeetingPipPolicyTest {

    @Test
    fun shouldAutoEnterPipOnlyWhenOnMeetingRouteWithActiveSession() {
        assertTrue(
            MeetingPipPolicy.shouldAutoEnterPip(
                isOnMeetingRoute = true,
                hasActiveMeeting = true,
                isAlreadyInPip = false,
                systemDialogPending = false
            )
        )
        assertFalse(
            MeetingPipPolicy.shouldAutoEnterPip(
                isOnMeetingRoute = false,
                hasActiveMeeting = true,
                isAlreadyInPip = false
            )
        )
        assertFalse(
            MeetingPipPolicy.shouldAutoEnterPip(
                isOnMeetingRoute = true,
                hasActiveMeeting = false,
                isAlreadyInPip = false
            )
        )
        assertFalse(
            MeetingPipPolicy.shouldAutoEnterPip(
                isOnMeetingRoute = true,
                hasActiveMeeting = true,
                isAlreadyInPip = true
            )
        )
        assertFalse(
            MeetingPipPolicy.shouldAutoEnterPip(
                isOnMeetingRoute = true,
                hasActiveMeeting = true,
                isAlreadyInPip = false,
                systemDialogPending = true
            )
        )
        assertFalse(
            MeetingPipPolicy.shouldAutoEnterPip(
                isOnMeetingRoute = true,
                hasActiveMeeting = true,
                isAlreadyInPip = false,
                systemDialogPending = false,
                isLocalScreenSharing = true
            )
        )
    }

    @Test
    fun aspectRatioAndBackgroundCameraPolicyAreValid() {
        val ratio = MeetingPipPolicy.aspectRatioForPip(isLandscape = true)
        assertEquals(16 to 9, ratio)
        val numericRatio = ratio.first.toDouble() / ratio.second.toDouble()
        assertTrue(numericRatio in (1.0 / 2.39)..2.39)

        assertTrue(MeetingPipPolicy.shouldPauseCameraInBackground(inForeground = false, inPipMode = false, camEnabled = true))
        assertFalse(MeetingPipPolicy.shouldPauseCameraInBackground(inForeground = false, inPipMode = true, camEnabled = true))
        assertFalse(MeetingPipPolicy.shouldPauseCameraInBackground(inForeground = true, inPipMode = false, camEnabled = true))
        assertFalse(MeetingPipPolicy.shouldPauseCameraInBackground(inForeground = false, inPipMode = false, camEnabled = false))
    }

    @Test
    fun dynamicSourceAspectRatioClampsExtremeScreenResolutionsSafely() {
        // Standard 16:9
        val hd = MeetingPipPolicy.aspectRatioForPip(1920, 1080)
        assertEquals(16 to 9, hd)

        // Ultrawide monitors 3440x1440 (2.3888...) and 5120x1440 (3.555) -> strictly clamped within valid range [1/2.39, 2.39]
        val superWide = MeetingPipPolicy.aspectRatioForPip(5120, 1440)
        val superWideVal = superWide.first.toDouble() / superWide.second.toDouble()
        assertTrue(superWideVal in (1.0 / 2.39)..2.39)

        // Ultra-tall portrait share 1080x3000 (0.36) -> clamped to >= 1/2.39
        val ultraTall = MeetingPipPolicy.aspectRatioForPip(1080, 3000)
        val ultraTallVal = ultraTall.first.toDouble() / ultraTall.second.toDouble()
        assertTrue(ultraTallVal in (1.0 / 2.39)..2.39)

        // Invalid width/height falls back to default 16:9
        assertEquals(16 to 9, MeetingPipPolicy.aspectRatioForPip(0, 1080))
    }
}
