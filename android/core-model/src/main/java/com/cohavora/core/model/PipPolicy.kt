// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

/**
 * Pure Kotlin Picture-in-Picture (PiP) and background capture policy shared between UI and the media state machine, with JVM unit test support.
 */
object MeetingPipPolicy {

    // Android PictureInPictureParams valid range is strictly [1/2.39, 2.39]; keep a safety margin against floating-point rounding overflow
    private const val MIN_PIP_RATIO = 100.0 / 238.0
    private const val MAX_PIP_RATIO = 238.0 / 100.0

    fun shouldAutoEnterPip(
        isOnMeetingRoute: Boolean,
        hasActiveMeeting: Boolean,
        isAlreadyInPip: Boolean,
        systemDialogPending: Boolean = false,
        isLocalScreenSharing: Boolean = false
    ): Boolean = isOnMeetingRoute &&
        hasActiveMeeting &&
        !isAlreadyInPip &&
        !systemDialogPending &&
        !isLocalScreenSharing

    fun aspectRatioForPip(isLandscape: Boolean = true): Pair<Int, Int> =
        if (isLandscape) 16 to 9 else 16 to 9

    fun aspectRatioForPip(
        sourceWidth: Int,
        sourceHeight: Int,
        fallbackLandscape: Boolean = true
    ): Pair<Int, Int> {
        if (sourceWidth <= 0 || sourceHeight <= 0) {
            return aspectRatioForPip(isLandscape = fallbackLandscape)
        }
        val rawRatio = sourceWidth.toDouble() / sourceHeight.toDouble()
        if (rawRatio < MIN_PIP_RATIO) {
            return 50 to 119
        }
        if (rawRatio > MAX_PIP_RATIO) {
            return 119 to 50
        }
        val g = gcd(sourceWidth, sourceHeight)
        return (sourceWidth / g) to (sourceHeight / g)
    }

    fun shouldPauseCameraInBackground(
        inForeground: Boolean,
        inPipMode: Boolean,
        camEnabled: Boolean
    ): Boolean = !inForeground && !inPipMode && camEnabled

    private fun gcd(a: Int, b: Int): Int {
        var x = a
        var y = b
        while (y != 0) {
            val t = x % y
            x = y
            y = t
        }
        return x.coerceAtLeast(1)
    }
}
