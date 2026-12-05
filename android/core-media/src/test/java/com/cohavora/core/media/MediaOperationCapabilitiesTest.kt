// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import org.junit.Assert.assertEquals
import org.junit.Test

class MediaOperationCapabilitiesTest {
    @Test
    fun capturePermissionAndServiceAreIndependent() {
        assertEquals(MediaOperationCapability.NeedsMicrophonePermission, MediaOperationCapabilities.microphone(false))
        assertEquals(MediaOperationCapability.Available, MediaOperationCapabilities.microphone(true))
        assertEquals(
            MediaOperationCapability.ProjectionServiceUnavailable,
            MediaOperationCapabilities.screenCapture(serviceAvailable = false, consentGranted = true)
        )
        assertEquals(
            MediaOperationCapability.NeedsProjectionConsent,
            MediaOperationCapabilities.screenCapture(serviceAvailable = true, consentGranted = false)
        )
        assertEquals(
            MediaOperationCapability.Available,
            MediaOperationCapabilities.screenCapture(serviceAvailable = true, consentGranted = true)
        )
    }

    @Test
    fun deviceAudioRequiresPlatformSupportBeforePermission() {
        assertEquals(
            MediaOperationCapability.SystemAudioCaptureUnavailable,
            MediaOperationCapabilities.systemAudioCapture(supported = false, permissionGranted = false)
        )
        assertEquals(
            MediaOperationCapability.SystemAudioCaptureUnavailable,
            MediaOperationCapabilities.systemAudioCapture(supported = false, permissionGranted = true)
        )
        assertEquals(
            MediaOperationCapability.NeedsMicrophonePermission,
            MediaOperationCapabilities.systemAudioCapture(supported = true, permissionGranted = false)
        )
        assertEquals(
            MediaOperationCapability.Available,
            MediaOperationCapabilities.systemAudioCapture(supported = true, permissionGranted = true)
        )
    }
}
