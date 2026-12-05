// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.hardware.camera2.CameraCharacteristics
import android.hardware.camera2.CameraManager
import android.media.AudioManager
import android.os.SystemClock
import com.cohavora.core.model.AudioRoute
import com.cohavora.kernel.DeviceCheckNative

/** App-owned observations. Call from the main thread. Hardware is rechecked on entry. */
class PrejoinDeviceChecks(context: Context) {
    private val app = context.applicationContext
    private val audio = app.getSystemService(AudioManager::class.java)
    private val cameras = app.getSystemService(CameraManager::class.java)
    private var microphone: MicrophoneObservation? = null
    private var camera: CameraObservation? = null
    private var speaker: SpeakerObservation? = null

    enum class Status { Unchecked, Verified, Failed, Stale, Unavailable }

    data class Snapshot(val microphone: Status, val camera: Status, val speaker: Status)

    private data class MicrophoneObservation(
        val endpoint: Int?, val inputs: Set<Int>, val route: AudioRoute, val atMs: Long
    )

    private data class CameraObservation(val id: String?, val front: Boolean, val atMs: Long)

    internal data class SpeakerObservation(
        val endpoint: Int?, val outputs: Set<Int>, val route: AudioRoute, val atMs: Long
    )

    internal data class SpeakerEvalInput(
        val observed: Status, val ageMs: Long, val same: Boolean, val available: Boolean
    )

    fun recordMicrophone(endpoint: Int?, route: AudioRoute) {
        microphone = MicrophoneObservation(endpoint, inputs(), route, SystemClock.elapsedRealtime())
    }

    fun recordCamera(id: String?, front: Boolean) {
        camera = CameraObservation(id, front, SystemClock.elapsedRealtime())
    }

    fun recordSpeaker(endpoint: Int?, route: AudioRoute) {
        val outputIds = outputs().mapTo(mutableSetOf()) { it.id }
        speaker = SpeakerObservation(endpoint, outputIds, route, SystemClock.elapsedRealtime())
    }

    fun clear() {
        microphone = null
        camera = null
        speaker = null
    }

    fun snapshot(front: Boolean, route: AudioRoute): Snapshot {
        val liveInputs = inputs()
        val liveOutputs = outputs()
        val liveCamera = selectedCamera(front)
        val mic = microphone
        val cam = camera
        val spk = speaker
        val now = SystemClock.elapsedRealtime()
        val spkInput = buildSpeakerEvalInput(spk, now, liveOutputs, route)
        return Snapshot(
            microphone = evaluate(
                mic?.atMs, now, mic?.endpoint != null,
                mic != null && mic.inputs == liveInputs && mic.route == route &&
                    (mic.endpoint == null || mic.endpoint in liveInputs),
                permitted(Manifest.permission.RECORD_AUDIO) && liveInputs.isNotEmpty()
            ),
            camera = evaluate(
                cam?.atMs, now, cam?.id != null,
                cam != null && cam.front == front && (cam.id == null || cam.id == liveCamera),
                permitted(Manifest.permission.CAMERA) && liveCamera != null
            ),
            speaker = evaluate(
                spk?.atMs, now, spk?.endpoint != null,
                spkInput.same, spkInput.available
            )
        )
    }

    private fun permitted(permission: String) =
        app.checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED

    private fun inputs(): Set<Int> = runCatching {
        audio?.getDevices(AudioManager.GET_DEVICES_INPUTS).orEmpty().mapTo(mutableSetOf()) { it.id }
    }.getOrDefault(emptySet())

    private fun outputs(): List<AudioOutputEndpoint> = runCatching {
        audio?.getDevices(AudioManager.GET_DEVICES_OUTPUTS).orEmpty().map {
            AudioOutputEndpoint(id = it.id, type = it.type, label = it.productName?.toString().orEmpty())
        }
    }.getOrDefault(emptyList())

    private fun selectedCamera(front: Boolean): String? {
        val manager = cameras ?: return null
        val facing = if (front) CameraCharacteristics.LENS_FACING_FRONT else CameraCharacteristics.LENS_FACING_BACK
        return runCatching {
            manager.cameraIdList.firstOrNull { id ->
                runCatching { manager.getCameraCharacteristics(id).get(CameraCharacteristics.LENS_FACING) }
                    .getOrNull() == facing
            }
        }.getOrNull()
    }

    private fun evaluate(atMs: Long?, now: Long, verified: Boolean, same: Boolean, available: Boolean): Status {
        val observed = when {
            atMs == null -> Status.Unchecked
            verified -> Status.Verified
            else -> Status.Failed
        }
        return Status.entries[DeviceCheckNative.evaluate(observed.ordinal, now - (atMs ?: now), same, available)]
    }

    internal companion object {
        const val VALIDITY_WINDOW_MS = 5L * 60L * 1000L

        fun buildSpeakerEvalInput(
            observation: SpeakerObservation?,
            nowMs: Long,
            liveOutputs: List<AudioOutputEndpoint>,
            route: AudioRoute
        ): SpeakerEvalInput {
            val liveIds = liveOutputs.mapTo(mutableSetOf()) { it.id }
            val available = SpeakerRouteMatcher.matchingEndpoints(route, liveOutputs).isNotEmpty()
            val observed = when {
                observation == null -> Status.Unchecked
                observation.endpoint != null -> Status.Verified
                else -> Status.Failed
            }
            val same = observation != null &&
                observation.outputs == liveIds &&
                observation.route == route &&
                (observation.endpoint == null || observation.endpoint in liveIds)
            val ageMs = if (observation == null) 0L else nowMs - observation.atMs
            return SpeakerEvalInput(observed, ageMs, same, available)
        }

        fun evaluateWindow(observed: Status, ageMs: Long, same: Boolean, available: Boolean): Status {
            if (!available) return Status.Unavailable
            if (observed != Status.Verified && observed != Status.Failed) return Status.Unchecked
            if (!same || ageMs < 0L || ageMs >= VALIDITY_WINDOW_MS) return Status.Stale
            return observed
        }

        fun evaluateSpeakerForTest(
            observation: SpeakerObservation?,
            nowMs: Long,
            liveOutputs: List<AudioOutputEndpoint>,
            route: AudioRoute
        ): Status {
            val input = buildSpeakerEvalInput(observation, nowMs, liveOutputs, route)
            return evaluateWindow(input.observed, input.ageMs, input.same, input.available)
        }
    }
}
