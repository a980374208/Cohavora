// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.Manifest
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.media.projection.MediaProjectionManager

enum class MediaOperationCapability {
    Available,
    NeedsMicrophonePermission,
    NeedsProjectionConsent,
    ProjectionServiceUnavailable,
    SystemAudioCaptureUnavailable
}

object MediaOperationCapabilities {
    fun microphone(context: Context): MediaOperationCapability =
        microphone(context.checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED)

    fun microphone(permissionGranted: Boolean): MediaOperationCapability =
        if (permissionGranted) MediaOperationCapability.Available
        else MediaOperationCapability.NeedsMicrophonePermission

    fun systemAudioCapture(context: Context): MediaOperationCapability =
        systemAudioCapture(
            AudioPlaybackCaptureCapturer.isSupported(),
            context.checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED
        )

    internal fun systemAudioCapture(supported: Boolean, permissionGranted: Boolean): MediaOperationCapability =
        if (supported) microphone(permissionGranted) else MediaOperationCapability.SystemAudioCaptureUnavailable

    fun screenCapture(serviceAvailable: Boolean, consentGranted: Boolean): MediaOperationCapability =
        when {
            !serviceAvailable -> MediaOperationCapability.ProjectionServiceUnavailable
            !consentGranted -> MediaOperationCapability.NeedsProjectionConsent
            else -> MediaOperationCapability.Available
        }

    fun projectionManager(context: Context): MediaProjectionManager? =
        context.getSystemService(Context.MEDIA_PROJECTION_SERVICE) as? MediaProjectionManager

    fun createProjectionConsentIntent(manager: MediaProjectionManager): Intent =
        manager.createScreenCaptureIntent()
}
