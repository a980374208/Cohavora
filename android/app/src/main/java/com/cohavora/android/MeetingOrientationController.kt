// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.content.pm.ActivityInfo
import android.os.Handler
import android.os.Looper
import android.provider.Settings
import android.view.OrientationEventListener
import androidx.activity.ComponentActivity
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import com.cohavora.core.model.MeetingOrientationPolicy
import com.cohavora.core.model.OrientationPolicyMode
import com.cohavora.core.model.PhysicalOrientationBucket

/**
 * In-meeting screen orientation and immersive system-bar controller:
 * - Combines OrientationEventListener (+/-30 deg hysteresis + 300ms debounce) with the system auto-rotate setting;
 * - Drives the MeetingOrientationPolicy three-state machine to support hard manual-button locking and automatic lock release once physical posture aligns;
 * - Immersively hides system StatusBar / NavigationBar in landscape (transient reveal via edge swipe) and restores them in portrait, on meeting leave, or on PiP entry.
 */
internal class MeetingOrientationController(
    private val activity: ComponentActivity
) {
    private val mainHandler = Handler(Looper.getMainLooper())
    private var activeInMeeting = false
    private var policyMode = OrientationPolicyMode.AutoFollowSensor
    private var lastBucket = PhysicalOrientationBucket.FlatOrUnknown
    private var pendingBucket: PhysicalOrientationBucket? = null

    private val stabilizeRunnable = Runnable {
        val bucket = pendingBucket ?: return@Runnable
        if (!activeInMeeting) return@Runnable
        val autoRotateOn = runCatching {
            Settings.System.getInt(
                activity.contentResolver,
                Settings.System.ACCELEROMETER_ROTATION,
                0
            ) == 1
        }.getOrDefault(false)
        val next = MeetingOrientationPolicy.onSensorBucketStabilized(
            currentMode = policyMode,
            bucket = bucket,
            systemAutoRotateEnabled = autoRotateOn
        )
        if (next != policyMode) {
            policyMode = next
            applyRequestedOrientation()
        }
    }

    private val orientationListener = object : OrientationEventListener(activity.applicationContext) {
        override fun onOrientationChanged(orientation: Int) {
            if (!activeInMeeting) return
            val nextBucket = MeetingOrientationPolicy.bucketFromSensorDegrees(orientation, lastBucket)
            if (nextBucket != lastBucket && nextBucket != PhysicalOrientationBucket.FlatOrUnknown) {
                lastBucket = nextBucket
                pendingBucket = nextBucket
                mainHandler.removeCallbacks(stabilizeRunnable)
                mainHandler.postDelayed(stabilizeRunnable, 300L)
            }
        }
    }

    fun setActive(active: Boolean, currentlyLandscape: Boolean, inPipMode: Boolean) {
        if (activeInMeeting == active) {
            syncSystemBars(currentlyLandscape, inPipMode)
            return
        }
        activeInMeeting = active
        if (active) {
            if (orientationListener.canDetectOrientation()) {
                runCatching { orientationListener.enable() }
            }
            applyRequestedOrientation()
            syncSystemBars(currentlyLandscape, inPipMode)
        } else {
            mainHandler.removeCallbacks(stabilizeRunnable)
            pendingBucket = null
            runCatching { orientationListener.disable() }
            policyMode = MeetingOrientationPolicy.onResetToAuto()
            applyRequestedOrientation()
            syncSystemBars(isLandscape = false, inPipMode = false)
        }
    }

    fun toggleManualOrientation(currentlyLandscape: Boolean) {
        if (!activeInMeeting) return
        policyMode = MeetingOrientationPolicy.onManualToggleClicked(currentlyLandscape)
        applyRequestedOrientation()
    }

    fun handleBackPressed(currentlyLandscape: Boolean): Boolean {
        if (!activeInMeeting) return false
        val res = MeetingOrientationPolicy.onBackPressed(currentlyLandscape, policyMode)
        if (res.consumed) {
            policyMode = res.nextMode
            applyRequestedOrientation()
        }
        return res.consumed
    }

    fun resetToAuto() {
        val next = MeetingOrientationPolicy.onResetToAuto()
        if (policyMode != next) {
            policyMode = next
            applyRequestedOrientation()
        }
    }

    fun onConfigurationChanged(isLandscape: Boolean, inPipMode: Boolean) {
        syncSystemBars(isLandscape, inPipMode)
    }

    fun release() {
        activeInMeeting = false
        mainHandler.removeCallbacks(stabilizeRunnable)
        runCatching { orientationListener.disable() }
    }

    private fun applyRequestedOrientation() {
        val target = if (!activeInMeeting) {
            ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
        } else {
            when (policyMode) {
                OrientationPolicyMode.AutoFollowSensor -> ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
                OrientationPolicyMode.ManualLandscapeHold -> ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
                OrientationPolicyMode.ManualPortraitHold -> ActivityInfo.SCREEN_ORIENTATION_PORTRAIT
            }
        }
        if (activity.requestedOrientation != target) {
            activity.requestedOrientation = target
        }
    }

    private fun syncSystemBars(isLandscape: Boolean, inPipMode: Boolean) {
        val controller = runCatching {
            WindowCompat.getInsetsController(activity.window, activity.window.decorView)
        }.getOrNull() ?: return
        if (activeInMeeting && isLandscape && !inPipMode) {
            controller.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            controller.hide(WindowInsetsCompat.Type.systemBars())
        } else {
            controller.show(WindowInsetsCompat.Type.systemBars())
        }
    }
}
