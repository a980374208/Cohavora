// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.LifecycleTrackKind
import com.cohavora.kernel.runCatchingLogged

/** Strand-owned native resources. Media intent and startup decisions belong to the core. */
internal class LocalMediaTrack(
    val kind: LifecycleTrackKind,
    private val api: KernelRoomApi,
    private val effects: MediaEffectsController?,
    private val operations: RoomOperationOwner,
    private val post: (() -> Unit) -> Unit,
    private val timeoutMillis: Long,
) {
    val video get() = kind == LifecycleTrackKind.Video
    var revision = 0L
        private set
    var source = 0L
        private set
    var sid = ""
        private set
    val published get() = sid.isNotEmpty()

    var sourceSize: Pair<Int, Int>? = null
        private set
    private var retirementPending = false
    fun needsNewCameraSource(size: Pair<Int, Int>): Boolean =
        video && published && (retirementPending || sourceSize != size)

    private val wire = operations.Slot()
    private val firstFrame = operations.Slot()
    private val quiet = operations.Slot()
    private val lateSids = mutableSetOf<String>()
    private var lease: CaptureLease? = null
    val capture get() = lease?.control

    fun switchCamera(front: Boolean) {
        lease?.switchCamera(front)
    }

    // A factory can reuse the same control object. Callbacks refer to the lease
    // for a single start, never to a source handle or a control by itself.
    inner class CaptureLease internal constructor(private val operation: Long) {
        var control: CaptureControl? = null
            private set

        fun attach(value: CaptureControl) {
            check(current && control == null)
            control = value
        }

        val current get() = lease === this && operation == revision
        var facingRequest = 0L
            private set

        fun switchCamera(front: Boolean) {
            control?.switchCamera(front, ++facingRequest)
        }

        fun awaitFirstFrame(onTimeout: () -> Unit) = firstFrame.start(timeoutMillis) {
            if (current) onTimeout()
        }
    }

    fun beginCapture(): CaptureLease {
        check(lease == null)
        return CaptureLease(revision).also { lease = it }
    }

    fun cancelFirstFrame() {
        firstFrame.cancel()
    }

    fun stopCapture() {
        cancelFirstFrame()
        val old = lease
        lease = null
        val control = old?.control ?: return
        if (video) runCatchingLogged(TAG, "detach_cam_preview") { control.setPreviewSurface(null) }
        runCatchingLogged(TAG, "close_capture") { control.close() }
    }

    fun advance(room: Long): Long {
        ++revision
        firstFrame.cancel()
        quiet.cancel()
        wire.cancel()
        // A published source can be muted and reused. A pending publish must
        // never lend its source to a replacement operation.
        if (!published) {
            releaseSource()
            drainLateSids(room)
        }
        return revision
    }

    fun resolve(room: Long): Boolean {
        if (!published) return false
        val resolved = runCatchingLogged(TAG, "resolve_local_track") {
            api.resolveLocalTrackSid(room, sid)?.trim()
        }.getOrNull()
        if (resolved.isNullOrEmpty()) return false
        sid = resolved
        return true
    }

    fun releaseSource(effectsRetired: Boolean = false) {
        check(lease == null)
        val handle = source
        source = 0L
        sid = ""
        sourceSize = null
        retirementPending = false
        if (handle == 0L) return
        if (!effectsRetired && effects != null) {
            runCatchingLogged(TAG, "detach_source_effects") {
                if (video) effects.detachVideoSource(handle) else effects.unbindAudioSource()
            }
        }
        runCatchingLogged(TAG, "destroy_source") {
            if (video) api.destroyVideoSource(handle) else api.destroyAudioSource(handle)
        }
    }

    fun createSource(size: Pair<Int, Int>? = null, create: () -> Long): Boolean {
        check(source == 0L)
        val bound = runCatchingLogged(TAG, "create_source") {
            source = create()
            if (source == 0L) return@runCatchingLogged false
            sourceSize = size
            if (video) {
                effects?.attachVideoSource(source)
                api.muteVideoOnReconnect(source)
            } else {
                effects?.bindAudioSource(source, applyCurrentMode = true)
                api.muteAudioOnReconnect(source)
            }
            true
        }.getOrDefault(false)
        if (!bound) releaseSource()
        return bound
    }

    // A timeout leaves the sender in an unknown state. Never reuse it for
    // a new lens, even when the next selection has the old dimensions.
    fun retireCamera(room: Long, onResult: (Int, String?) -> Unit) {
        check(video && published && lease == null)
        retirementPending = true
        val retiringSid = sid
        val retiringSource = source
        fun finish(status: Int, detail: String?) {
            if (status == 0 || sid != retiringSid || source != retiringSource) {
                onResult(status, detail)
                return
            }
            // A previous unpublish may have committed after cancellation. The
            // same SID then yields INVALID_STATE. Probe by native source, which
            // also finds a successor SID installed by reconnect.
            mute(room, muted = true) { probe, _ ->
                if (probe == MediaEffectsController.COHAVORA_STATUS_NOT_FOUND &&
                    sid == retiringSid && source == retiringSource) {
                    onResult(0, null)
                } else {
                    if (probe == 0 && sid == retiringSid && source == retiringSource) resolve(room)
                    onResult(status, detail)
                }
            }
        }
        val ticket = wire.start(timeoutMillis) { finish(-1, null) }
        val rc = runCatchingLogged(TAG, "retire_camera_profile") {
            api.unpublishTrack(room, retiringSid) { status, detail ->
                post { if (ticket.claim()) finish(status, detail) }
            }
        }.getOrDefault(-1)
        if (rc != 0 && ticket.claim()) finish(rc, null)
    }

    fun publish(
        epoch: Long,
        room: Long,
        submit: (Long, (Int, String?, String?) -> Unit) -> Int,
        onStaleStartup: () -> Unit,
        onResult: (Int, String?) -> Unit,
    ) {
        fun finish(status: Int, trackSid: String?, detail: String?) {
            if (status == 0 && !trackSid.isNullOrBlank()) sid = trackSid else releaseSource()
            drainLateSids(room)
            onResult(status, detail)
        }
        val ticket = wire.start(timeoutMillis) { finish(-1, null, null) }
        var receivedSuccess = false
        val rc = runCatchingLogged(TAG, "publish_local_track") {
            submit(source) { status, trackSid, detail ->
                post {
                    val success = status == 0 && !trackSid.isNullOrBlank()
                    if (ticket.claim()) {
                        receivedSuccess = success
                        finish(status, trackSid, detail)
                    } else if (success && !receivedSuccess) {
                        receivedSuccess = true
                        if (operations.isCurrent(epoch)) {
                            // While a replacement publish is pending its SID is unknown.
                            // Delay compensation until we can exclude that publication.
                            lateSids.add(checkNotNull(trackSid))
                            if (published || source == 0L) drainLateSids(room)
                        }
                        onStaleStartup()
                    }
                }
            }
        }.getOrDefault(-1)
        if (rc != 0 && ticket.claim()) finish(rc, null, null)
    }

    private fun drainLateSids(room: Long) {
        if (lateSids.isEmpty()) return
        val retired = lateSids.toList()
        lateSids.clear()
        if (room == 0L) return
        for (stale in retired) {
            if (stale != sid) runCatchingLogged(TAG, "unpublish_retired_track") {
                api.unpublishTrack(room, stale) { _, _ -> }
            }
        }
    }

    fun mute(room: Long, muted: Boolean, quietly: Boolean = false, onResult: (Int, String?) -> Unit) {
        val slot = if (quietly) quiet else wire
        val ticket = slot.start(timeoutMillis) { onResult(-1, null) }
        val receipt: (Int, String?) -> Unit = { status, detail ->
            post { if (ticket.claim()) onResult(status, detail) }
        }
        val rc = runCatchingLogged(TAG, "mute_local_track") {
            when {
                !video -> api.setLocalAudioMuted(room, source, muted, receipt)
                source != 0L -> api.setLocalVideoMuted(room, source, muted, receipt)
                else -> api.setLocalTrackMuted(room, sid, muted, receipt)
            }
        }.getOrElse {
            if (it.message?.contains("local_track_not_found", ignoreCase = true) == true) {
                MediaEffectsController.COHAVORA_STATUS_NOT_FOUND
            } else -1
        }
        if (rc != 0 && ticket.claim()) onResult(rc, null)
    }

    private companion object {
        const val TAG = "LocalMediaTrack"
    }
}
