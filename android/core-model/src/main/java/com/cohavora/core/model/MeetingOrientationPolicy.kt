// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

enum class OrientationPolicyMode {
    AutoFollowSensor,
    ManualLandscapeHold,
    ManualPortraitHold
}

enum class PhysicalOrientationBucket {
    Portrait,
    Landscape,
    ReverseLandscape,
    FlatOrUnknown
}

data class OrientationBackResult(
    val consumed: Boolean,
    val nextMode: OrientationPolicyMode
)

/**
 * In-meeting three-state orientation policy state machine (with +/-30 deg sensor hysteresis debounce and alignment release):
 * - AutoFollowSensor: respects system auto-rotate;
 * - ManualLandscapeHold / ManualPortraitHold: manual lock triggered by button or back key, resisting transient gravity bounce-back;
 * - When system auto-rotate is enabled and physical posture catches up to the manually chosen orientation, silently aligns and releases back to AutoFollowSensor.
 */
object MeetingOrientationPolicy {

    fun bucketFromSensorDegrees(
        degrees: Int,
        previous: PhysicalOrientationBucket = PhysicalOrientationBucket.FlatOrUnknown
    ): PhysicalOrientationBucket {
        if (degrees < 0) return previous
        val d = ((degrees % 360) + 360) % 360

        val portraitTolerance = if (previous == PhysicalOrientationBucket.Portrait) 42 else 30
        if (d <= portraitTolerance || d >= 360 - portraitTolerance) {
            return PhysicalOrientationBucket.Portrait
        }

        val reverseLandMin = if (previous == PhysicalOrientationBucket.ReverseLandscape) 48 else 60
        val reverseLandMax = if (previous == PhysicalOrientationBucket.ReverseLandscape) 132 else 120
        if (d in reverseLandMin..reverseLandMax) {
            return PhysicalOrientationBucket.ReverseLandscape
        }

        val landMin = if (previous == PhysicalOrientationBucket.Landscape) 228 else 240
        val landMax = if (previous == PhysicalOrientationBucket.Landscape) 312 else 300
        if (d in landMin..landMax) {
            return PhysicalOrientationBucket.Landscape
        }

        return previous
    }

    fun onManualToggleClicked(currentlyLandscape: Boolean): OrientationPolicyMode =
        if (currentlyLandscape) OrientationPolicyMode.ManualPortraitHold
        else OrientationPolicyMode.ManualLandscapeHold

    fun onBackPressed(
        currentlyLandscape: Boolean,
        currentMode: OrientationPolicyMode
    ): OrientationBackResult =
        if (currentlyLandscape) {
            OrientationBackResult(consumed = true, nextMode = OrientationPolicyMode.ManualPortraitHold)
        } else {
            OrientationBackResult(consumed = false, nextMode = currentMode)
        }

    fun onSensorBucketStabilized(
        currentMode: OrientationPolicyMode,
        bucket: PhysicalOrientationBucket,
        systemAutoRotateEnabled: Boolean
    ): OrientationPolicyMode {
        if (!systemAutoRotateEnabled) return currentMode
        return when (currentMode) {
            OrientationPolicyMode.AutoFollowSensor -> OrientationPolicyMode.AutoFollowSensor
            OrientationPolicyMode.ManualLandscapeHold ->
                if (bucket == PhysicalOrientationBucket.Landscape ||
                    bucket == PhysicalOrientationBucket.ReverseLandscape
                ) {
                    OrientationPolicyMode.AutoFollowSensor
                } else {
                    currentMode
                }
            OrientationPolicyMode.ManualPortraitHold ->
                if (bucket == PhysicalOrientationBucket.Portrait) {
                    OrientationPolicyMode.AutoFollowSensor
                } else {
                    currentMode
                }
        }
    }

    fun onResetToAuto(): OrientationPolicyMode = OrientationPolicyMode.AutoFollowSensor
}
