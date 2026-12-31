// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.Manifest
import com.cohavora.core.model.LifecycleTrackKind
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow

data class StartupPermissionRequest(
    val sessionGeneration: Long,
    val requestMic: Boolean,
    val requestCamera: Boolean
)

/** Room-strand Android permission dispatch. Only the native lifecycle decides startup outcomes. */
internal class RoomStartupPermissions(
    private val deferPrompt: Boolean,
    private val permissionChecker: (String) -> Boolean,
    private val canContinue: (Long) -> Boolean,
    private val connected: () -> Boolean,
    private val unresolved: (LifecycleTrackKind) -> Boolean,
    private val onDecision: (epoch: Long, track: LifecycleTrackKind, granted: Boolean) -> Unit,
) {
    // The prompt displayed by the UI is also the only outstanding permission receipt.
    private val request = MutableStateFlow<StartupPermissionRequest?>(null)
    val pending = request.asStateFlow()

    fun clear() {
        request.value = null
    }

    fun begin(epoch: Long, microphone: Boolean, camera: Boolean) {
        val needMic = microphone && !permissionChecker(Manifest.permission.RECORD_AUDIO)
        val needCamera = camera && !permissionChecker(Manifest.permission.CAMERA)
        if (deferPrompt && (needMic || needCamera)) {
            if (microphone && !needMic) onDecision(epoch, LifecycleTrackKind.Audio, true)
            if (canContinue(epoch) && camera && !needCamera) onDecision(epoch, LifecycleTrackKind.Video, true)
            if (canContinue(epoch)) request.value = StartupPermissionRequest(epoch, needMic, needCamera)
            return
        }

        // Recheck immediately before each dispatch. Audio can synchronously roll back the room.
        if (microphone) checkMicrophone(epoch)
        if (canContinue(epoch) && camera) checkCamera(epoch)
    }

    fun resolve(epoch: Long, micGranted: Boolean, camGranted: Boolean) {
        val prompt = request.value ?: return
        if (prompt.sessionGeneration != epoch) return
        clear()
        if (!connected()) return
        if (prompt.requestMic && unresolved(LifecycleTrackKind.Audio)) checkMicrophone(epoch, micGranted)
        if (canContinue(epoch) && prompt.requestCamera && unresolved(LifecycleTrackKind.Video)) {
            checkCamera(epoch, camGranted)
        }
    }

    private fun checkMicrophone(epoch: Long, granted: Boolean = true) =
        onDecision(epoch, LifecycleTrackKind.Audio, granted && permissionChecker(Manifest.permission.RECORD_AUDIO))

    private fun checkCamera(epoch: Long, granted: Boolean = true) =
        onDecision(epoch, LifecycleTrackKind.Video, granted && permissionChecker(Manifest.permission.CAMERA))
}
