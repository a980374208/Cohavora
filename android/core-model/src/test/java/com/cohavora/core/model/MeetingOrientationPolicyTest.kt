// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class MeetingOrientationPolicyTest {

    @Test
    fun sensorDegreesRespectHysteresisAndFlatUnknown() {
        assertEquals(
            PhysicalOrientationBucket.Portrait,
            MeetingOrientationPolicy.bucketFromSensorDegrees(10, PhysicalOrientationBucket.FlatOrUnknown)
        )
        // Slightly tilted to 38 degrees in Portrait mode (hysteresis zone <= 42) stays Portrait
        assertEquals(
            PhysicalOrientationBucket.Portrait,
            MeetingOrientationPolicy.bucketFromSensorDegrees(38, PhysicalOrientationBucket.Portrait)
        )
        // Rotated to 270 degrees left landscape
        assertEquals(
            PhysicalOrientationBucket.Landscape,
            MeetingOrientationPolicy.bucketFromSensorDegrees(270, PhysicalOrientationBucket.Portrait)
        )
        // Rotated to 90 degrees right landscape
        assertEquals(
            PhysicalOrientationBucket.ReverseLandscape,
            MeetingOrientationPolicy.bucketFromSensorDegrees(90, PhysicalOrientationBucket.Portrait)
        )
        // Device flat (-1) keeps previous posture
        assertEquals(
            PhysicalOrientationBucket.Landscape,
            MeetingOrientationPolicy.bucketFromSensorDegrees(-1, PhysicalOrientationBucket.Landscape)
        )
    }

    @Test
    fun manualToggleAndAlignmentUnlockWorkWithSystemAutoRotate() {
        // Clicking landscape button in portrait -> ManualLandscapeHold
        var mode = MeetingOrientationPolicy.onManualToggleClicked(currentlyLandscape = false)
        assertEquals(OrientationPolicyMode.ManualLandscapeHold, mode)

        // When system auto-rotate is off, stays ManualLandscapeHold even if device physically rotates to landscape (allowing normal/reverse landscape)
        assertEquals(
            OrientationPolicyMode.ManualLandscapeHold,
            MeetingOrientationPolicy.onSensorBucketStabilized(
                currentMode = mode,
                bucket = PhysicalOrientationBucket.Landscape,
                systemAutoRotateEnabled = false
            )
        )

        // System auto-rotate is on, and device is not yet landscape -> stay locked, resisting transient portrait bounce-back
        mode = MeetingOrientationPolicy.onSensorBucketStabilized(
            currentMode = mode,
            bucket = PhysicalOrientationBucket.Portrait,
            systemAutoRotateEnabled = true
        )
        assertEquals(OrientationPolicyMode.ManualLandscapeHold, mode)

        // Physical orientation rotates to landscape and catches up to manually chosen orientation -> silently align and release back to AutoFollowSensor
        mode = MeetingOrientationPolicy.onSensorBucketStabilized(
            currentMode = mode,
            bucket = PhysicalOrientationBucket.ReverseLandscape,
            systemAutoRotateEnabled = true
        )
        assertEquals(OrientationPolicyMode.AutoFollowSensor, mode)
    }

    @Test
    fun backPressedExitsLandscapeBeforeLeavingMeeting() {
        val backInLand = MeetingOrientationPolicy.onBackPressed(
            currentlyLandscape = true,
            currentMode = OrientationPolicyMode.AutoFollowSensor
        )
        assertTrue(backInLand.consumed)
        assertEquals(OrientationPolicyMode.ManualPortraitHold, backInLand.nextMode)

        val backInPortrait = MeetingOrientationPolicy.onBackPressed(
            currentlyLandscape = false,
            currentMode = OrientationPolicyMode.ManualPortraitHold
        )
        assertFalse(backInPortrait.consumed)
        assertEquals(OrientationPolicyMode.ManualPortraitHold, backInPortrait.nextMode)

        assertEquals(OrientationPolicyMode.AutoFollowSensor, MeetingOrientationPolicy.onResetToAuto())
    }
}
