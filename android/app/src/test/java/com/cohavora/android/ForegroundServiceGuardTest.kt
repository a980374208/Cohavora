// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.content.pm.ServiceInfo
import android.os.Build
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class ForegroundServiceGuardTest {

    @Test
    fun meetingForegroundServiceCombinesGrantedTypesAndEnforcesAndroid14Gate() {
        assertEquals(0, MeetingForegroundService.combineServiceTypeMask(Build.VERSION_CODES.Q, micGranted = true, cameraGranted = true))
        assertEquals(
            ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE,
            MeetingForegroundService.combineServiceTypeMask(Build.VERSION_CODES.UPSIDE_DOWN_CAKE, micGranted = true, cameraGranted = false)
        )
        assertEquals(
            ServiceInfo.FOREGROUND_SERVICE_TYPE_CAMERA,
            MeetingForegroundService.combineServiceTypeMask(Build.VERSION_CODES.UPSIDE_DOWN_CAKE, micGranted = false, cameraGranted = true)
        )
        assertEquals(
            ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE or ServiceInfo.FOREGROUND_SERVICE_TYPE_CAMERA,
            MeetingForegroundService.combineServiceTypeMask(Build.VERSION_CODES.UPSIDE_DOWN_CAKE, micGranted = true, cameraGranted = true)
        )

        assertFalse(
            MeetingForegroundService.shouldStartMeetingForegroundService(
                sdkInt = Build.VERSION_CODES.UPSIDE_DOWN_CAKE,
                active = false,
                typeMask = ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE,
                isRunning = false,
                inForeground = true
            )
        )
        // Android 14+ refuses FGS launch when neither mic nor camera permission/appOp is granted.
        assertFalse(
            MeetingForegroundService.shouldStartMeetingForegroundService(
                sdkInt = Build.VERSION_CODES.UPSIDE_DOWN_CAKE,
                active = true,
                typeMask = 0,
                isRunning = false,
                inForeground = true
            )
        )
        // Android 12+ refuses fresh cold FGS start from background, while allowing refresh if already running.
        assertFalse(
            MeetingForegroundService.shouldStartMeetingForegroundService(
                sdkInt = Build.VERSION_CODES.S,
                active = true,
                typeMask = ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE,
                isRunning = false,
                inForeground = false
            )
        )
        assertTrue(
            MeetingForegroundService.shouldStartMeetingForegroundService(
                sdkInt = Build.VERSION_CODES.UPSIDE_DOWN_CAKE,
                active = true,
                typeMask = ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE,
                isRunning = true,
                inForeground = false
            )
        )
        assertTrue(
            MeetingForegroundService.shouldStartMeetingForegroundService(
                sdkInt = Build.VERSION_CODES.UPSIDE_DOWN_CAKE,
                active = true,
                typeMask = ServiceInfo.FOREGROUND_SERVICE_TYPE_CAMERA,
                isRunning = false,
                inForeground = true
            )
        )
    }

    @Test
    fun screenShareForegroundServiceEnforcesBackgroundStartAndOverlayConditions() {
        assertTrue(ScreenShareForegroundService.canStartFromBackgroundGuard(Build.VERSION_CODES.R, inForeground = false))
        assertFalse(ScreenShareForegroundService.canStartFromBackgroundGuard(Build.VERSION_CODES.S, inForeground = false))
        assertTrue(ScreenShareForegroundService.canStartFromBackgroundGuard(Build.VERSION_CODES.UPSIDE_DOWN_CAKE, inForeground = true))

        assertTrue(
            ScreenShareForegroundService.shouldShowFloatingOverlay(
                shareActive = true,
                inForeground = false,
                floatingBarEnabled = true,
                canDrawOverlays = true
            )
        )
        assertFalse(
            ScreenShareForegroundService.shouldShowFloatingOverlay(
                shareActive = false,
                inForeground = false,
                floatingBarEnabled = true,
                canDrawOverlays = true
            )
        )
        assertFalse(
            ScreenShareForegroundService.shouldShowFloatingOverlay(
                shareActive = true,
                inForeground = true,
                floatingBarEnabled = true,
                canDrawOverlays = true
            )
        )
        assertFalse(
            ScreenShareForegroundService.shouldShowFloatingOverlay(
                shareActive = true,
                inForeground = false,
                floatingBarEnabled = false,
                canDrawOverlays = true
            )
        )
        assertFalse(
            ScreenShareForegroundService.shouldShowFloatingOverlay(
                shareActive = true,
                inForeground = false,
                floatingBarEnabled = true,
                canDrawOverlays = false
            )
        )
    }
}
