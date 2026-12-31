// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.content.Context
import android.media.projection.MediaProjection
import android.os.Build
import android.view.WindowManager
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.MediaIntentDriver
import com.cohavora.core.model.ShareQualityMode
import com.cohavora.core.model.ShareQualityStatus
import com.cohavora.kernel.CohavoraLog
import com.cohavora.kernel.runCatchingLogged

/** Owns the projection, publication handles and callbacks on the room strand. */
internal class ScreenSharePublication(
    private val api: KernelRoomApi,
    private val manager: ScreenShareController?,
    private val context: Context?,
    private val mediaIntent: MediaIntentDriver,
    operations: RoomOperationOwner,
    private val timeoutMillis: Long,
    private val post: (() -> Unit) -> Unit,
    private val connected: () -> Boolean,
    private val audioSupported: () -> Boolean,
    private val audioPermitted: () -> Boolean,
    private val banner: (String) -> Unit,
    private val trackChanged: () -> Unit,
    private val participantsChanged: () -> Unit,
    private val diagnostic: (Long, MeetingDiagnosticEvent, MeetingDiagnosticStage,
        MeetingDiagnosticOutcome?, MeetingDiagnosticError?, Long) -> Unit,
) {
    private class Track(val video: Boolean) {
        var source = 0L
        var sid = ""
        var receivedSid = false
        // Late results can precede the replacement's SID. Resolve ownership first.
        val deferredUnpublish = mutableSetOf<String>()
    }

    private class Share(
        val epoch: Long,
        val revision: Long,
        val room: Long,
        val runtime: Long,
        var projection: MediaProjection?,
        var startup: ((Boolean) -> Unit)?,
    ) {
        val video = Track(video = true)
        var audio: Track? = null
        var quality: QualityChange? = null
        var captureStarted = false
    }

    // Only the final capture-side swap and its observed result are inseparable.
    // Preparation, teardown and posting to the owner never hold this monitor.
    private class QualityChange(val revision: Long, val mode: ShareQualityMode, val previous: Int) {
        @Volatile private var pending = true
        private var applied: ShareQualityMode? = null

        fun isPending(): Boolean = pending

        @Synchronized fun commit(swap: () -> ShareQualityMode): Boolean {
            if (!pending) return false
            pending = false
            applied = swap()
            return true
        }

        @Synchronized fun retire(): ShareQualityMode? {
            pending = false
            return applied
        }
    }

    private val owner = operations
    private val startupStage = operations.Slot()
    private val audioPublish = operations.Slot()
    private val qualityChange = operations.Slot()
    private var active: Share? = null
    private var revision = 0L
    private var maskEnabled = false
    private var statusBarHeight = 0
    val videoSid: String get() = active?.video?.sid.orEmpty()

    fun start(
        epoch: Long,
        room: Long,
        runtime: Long,
        ready: Boolean,
        codec: String,
        projection: MediaProjection?,
        shareSystemAudio: Boolean,
        quality: ShareQualityMode,
        result: (Boolean) -> Unit,
    ) {
        val mgr = manager ?: return reject(projection, result)
        stop()
        val share = Share(epoch, ++revision, room, runtime, projection, result)
        active = share
        diagnostic(epoch, MeetingDiagnosticEvent.ShareStarted, MeetingDiagnosticStage.StartingMedia,
            null, null, share.revision)
        if (!connected() || !ready || runtime == 0L) {
            val reason = if (connected() && !ready) S.media_share_wait_local_media else S.media_share_video_publish_failed
            stop(MeetingDiagnosticStage.StartingMedia, MeetingDiagnosticOutcome.Failure, MeetingDiagnosticError.InvalidState)
            banner(AppStrings.get(reason))
            return
        }

        val metrics = context?.resources?.displayMetrics
        val bounds = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            runCatchingLogged(TAG, "read_window_metrics") {
                context?.getSystemService(WindowManager::class.java)?.maximumWindowMetrics?.bounds
            }.getOrNull()
        } else null
        val width = bounds?.width()?.takeIf { it > 0 } ?: metrics?.widthPixels ?: 1080
        val height = bounds?.height()?.takeIf { it > 0 } ?: metrics?.heightPixels ?: 1920
        val dpi = metrics?.densityDpi ?: 320
        val (encW, encH) = ScreenShareManager.computeAlignedCaptureSize(width, height, quality)
        val wantAudio = shareSystemAudio && audioSupported()
        val withAudio = wantAudio && audioPermitted()
        if (wantAudio && !withAudio) banner(AppStrings.get(S.media_share_mic_perm_video_only))

        val track = share.video
        val ticket = startupStage.start(timeoutMillis) {
            stop(MeetingDiagnosticStage.StartingMedia, MeetingDiagnosticOutcome.Timeout, MeetingDiagnosticError.OperationTimeout)
            banner(AppStrings.get(S.media_share_publish_timeout))
        }
        val submitted = runCatchingLogged(TAG, "publish_screen_video") {
            if (codec.equals("h264", ignoreCase = true) && !maskEnabled && SurfaceVideoCodecEncoder.hasHardwareAvcEncoder()) {
                track.source = api.createEncodedVideoSource(runtime, encW, encH, "h264")
            }
            val encoded = track.source != 0L
            if (!encoded) track.source = api.createVideoSource(runtime, encW, encH)
            if (track.source == 0L) return@runCatchingLogged false
            mgr.setEncodedVideoSourceMode(encoded)
            // The system picker does not report whether the annotation layer was included.
            AnnotationSyncBus.setVectorOnlyShare(Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE)
            api.publishVideo(room, track.source, SCREEN_VIDEO, "screen_share", codec, false) { status, sid, _ ->
                post {
                    if (!ticket.claim()) {
                        compensateLatePublish(share, track, status, sid)
                    } else if (status != 0 || sid.isNullOrEmpty()) {
                        failVideo()
                    } else {
                        bindTrack(share, track, sid)
                        trackChanged()
                        startCapture(share, mgr, width, height, dpi, quality, withAudio)
                    }
                }
            } == 0
        }.getOrDefault(false)
        if (!submitted && ticket.claim()) failVideo()
    }

    private fun failVideo() {
        stop(MeetingDiagnosticStage.StartingMedia, MeetingDiagnosticOutcome.Failure, MeetingDiagnosticError.MediaPublishFailed)
        banner(AppStrings.get(S.media_share_video_publish_failed))
    }

    private fun startCapture(
        share: Share,
        mgr: ScreenShareController,
        width: Int,
        height: Int,
        dpi: Int,
        quality: ShareQualityMode,
        withAudio: Boolean,
    ) {
        val ticket = startupStage.start(timeoutMillis) {
            stop(MeetingDiagnosticStage.StartingShareCapture, MeetingDiagnosticOutcome.Timeout, MeetingDiagnosticError.FirstFrameTimeout)
            banner(AppStrings.get(S.media_share_first_frame_timeout))
        }
        val started = runCatchingLogged(TAG, "start_screen_capture") {
            mgr.updateStatusBarMask(maskEnabled, statusBarHeight)
            // From here the capture manager owns the projection, including startup failures.
            share.captureStarted = true
            val projection = share.projection
            share.projection = null
            mgr.startWithMediaProjection(
                projection, width, height, dpi, share.video.source, 0L, false, quality,
                onFirstFrame = {
                    post {
                        if (active !== share || !mgr.state.value.active || !ticket.claim()) return@post
                        val startup = takeStartup(share, MeetingDiagnosticStage.StartingShareCapture,
                            MeetingDiagnosticOutcome.Success, null)
                        mediaIntent.onShareStarted(share.epoch, quality.ordinal)
                        if (withAudio && connected()) publishAudio(share, mgr)
                        participantsChanged()
                        CohavoraLog.i(TAG, "ScreenShare", "first-frame ready")
                        runCatchingLogged(TAG, "complete_share_start") { startup?.invoke(true) }
                    }
                },
                onProjectionStopped = {
                    post {
                        if (active !== share || !owner.isCurrent(share.epoch)) return@post
                        stop()
                        participantsChanged()
                        banner(AppStrings.get(S.media_share_stopped_by_system))
                    }
                }
            )
            mgr.state.value.let { it.starting || it.active }
        }.getOrDefault(false)
        if (!started && ticket.claim()) {
            val reason = mgr.state.value.statusMessage ?: AppStrings.get(S.media_share_capture_start_failed)
            stop(MeetingDiagnosticStage.StartingShareCapture, MeetingDiagnosticOutcome.Failure, MeetingDiagnosticError.CaptureStartFailed)
            banner(reason)
        }
    }

    private fun publishAudio(share: Share, mgr: ScreenShareController) {
        if (share.audio != null) return
        val track = Track(video = false)
        share.audio = track
        fun fail() {
            if (share.audio !== track) return
            retireAudio(share, track)
            banner(AppStrings.get(S.media_share_audio_failed_video_only))
        }

        val ticket = audioPublish.start(timeoutMillis, ::fail)
        val submitted = runCatchingLogged(TAG, "publish_screen_audio") {
            track.source = api.createAudioSource(share.runtime, AudioPlaybackCaptureCapturer.SAMPLE_RATE,
                AudioPlaybackCaptureCapturer.CHANNELS, 80)
            if (track.source == 0L) return@runCatchingLogged false
            api.publishAudio(share.room, track.source, SCREEN_AUDIO, "screen_share_audio", "opus", 0, false, false) { status, sid, _ ->
                post {
                    if (!ticket.claim()) {
                        compensateLatePublish(share, track, status, sid)
                    } else if (status != 0 || sid.isNullOrEmpty()) {
                        fail()
                    } else {
                        bindTrack(share, track, sid)
                        if (!enableAudioCapture(mgr, share, track)) fail()
                    }
                }
            } == 0
        }.getOrDefault(false)
        if (!submitted && ticket.claim()) fail()
    }

    private fun enableAudioCapture(mgr: ScreenShareController, share: Share, track: Track): Boolean {
        val enabled = runCatchingLogged(TAG, "enable_share_audio_capture") {
            mgr.setSystemAudioEnabled(true, track.source)
        }.getOrDefault(false)
        if (enabled) {
            runCatchingLogged(TAG, "unmute_screen_audio") { api.setLocalAudioMuted(share.room, track.source, false) { _, _ -> } }
        }
        return enabled
    }

    fun setAudioEnabled(enabled: Boolean) {
        val mgr = manager ?: return
        val share = active ?: return
        if (!mgr.state.value.active || share.startup != null) return
        val track = share.audio
        if (!enabled) {
            if (track != null && track.sid.isEmpty()) retireAudio(share, track)
            mgr.setSystemAudioEnabled(false, 0L)
            if (connected() && track != null && track.source != 0L) {
                runCatchingLogged(TAG, "mute_screen_audio") { api.setLocalAudioMuted(share.room, track.source, true) { _, _ -> } }
            }
            DiagnosticEventRingBuffer.record("Share", "INFO", "screenShareAudio=false")
            return
        }
        if (!audioSupported()) {
            banner(AppStrings.get(S.media_share_sys_audio_requires_android_10))
            return
        }
        if (!connected()) {
            if (!mgr.setSystemAudioEnabled(true, 0L)) {
                banner(mgr.state.value.statusMessage ?: AppStrings.get(S.media_share_sys_audio_unavailable))
            }
            return
        }
        if (!audioPermitted()) {
            banner(AppStrings.get(S.media_share_sys_audio_perm_required))
            return
        }
        if (track == null) return publishAudio(share, mgr)
        if (track.sid.isEmpty()) return
        if (!enableAudioCapture(mgr, share, track)) {
            banner(mgr.state.value.statusMessage ?: AppStrings.get(S.media_share_sys_audio_enable_failed))
            return
        }
        DiagnosticEventRingBuffer.record("Share", "INFO", "screenShareAudio=true")
    }

    fun setQuality(mode: ShareQualityMode) {
        val mgr = manager ?: return
        val share = active ?: return
        if (share.startup != null) return
        finishQuality(share)
        val request = mediaIntent.requestShareQuality(share.epoch, mode.ordinal)
        if (!request.accepted) return
        val change = QualityChange(request.snapshot.shareQualityRevision, mode, request.snapshot.effectiveShareQuality)
        share.quality = change
        val ticket = qualityChange.start(timeoutMillis) { finishQuality(share) }
        val submission = runCatchingLogged(TAG, "update_share_quality") {
            mgr.submitQualityMode(mode, change::isPending) { swap ->
                if (change.commit(swap)) post { if (ticket.claim()) finishQuality(share) }
            }
        }
        if (submission.isFailure && ticket.claim()) finishQuality(share)
    }

    private fun finishQuality(share: Share) {
        val change = share.quality ?: return
        share.quality = null
        qualityChange.cancel()
        // The device may have committed while its owner callback was queued.
        val actual = change.retire()
        val status = when (actual) {
            null -> ShareQualityStatus.Rejected
            change.mode -> ShareQualityStatus.Applied
            else -> ShareQualityStatus.Fallback
        }
        mediaIntent.onShareQualityResult(share.epoch, change.revision, actual?.ordinal ?: change.previous, status)
    }

    fun setPaused(paused: Boolean) {
        val share = active ?: return
        if (share.startup == null) mediaIntent.setUserSharePaused(share.epoch, paused)
        manager?.setPaused(paused, bySystemCall = false)
    }

    fun updateStatusBarMask(enabled: Boolean, height: Int) {
        maskEnabled = enabled
        statusBarHeight = height.coerceAtLeast(0)
        manager?.updateStatusBarMask(maskEnabled, statusBarHeight)
    }

    fun syncTrackSids(room: Long) {
        val share = active ?: return
        if (share.room != room) return
        fun resolve(track: Track) {
            if (track.sid.isEmpty()) return
            track.sid = runCatchingLogged(TAG, "resolve_screen_track_sid") {
                api.resolveLocalTrackSid(room, track.sid)?.trim().orEmpty()
            }.getOrDefault("")
        }
        resolve(share.video)
        val audio = share.audio ?: return
        if (!audio.receivedSid) return
        resolve(audio)
        if (audio.sid.isEmpty()) retireAudio(share, audio)
    }

    private fun retireAudio(share: Share, track: Track) {
        share.audio = null
        audioPublish.cancel()
        if (track.receivedSid && track.source != 0L) {
            runCatchingLogged(TAG, "detach_screen_audio_source") { manager?.detachSystemAudioSource(track.source) }
        }
        releaseTrack(share, track)
    }

    private fun bindTrack(share: Share, track: Track, sid: String) {
        track.receivedSid = true
        track.sid = sid
        drainDeferred(share, track)
    }

    private fun compensateLatePublish(share: Share, track: Track, status: Int, sid: String?) {
        if (status != 0 || sid.isNullOrEmpty() || track.receivedSid || !owner.isCurrent(share.epoch)) return
        track.receivedSid = true
        val replacement = if (track.video) active?.video else active?.audio
        if (replacement != null && !replacement.receivedSid) {
            replacement.deferredUnpublish.add(sid)
        } else {
            unpublishIfUnowned(share.room, sid)
        }
    }

    private fun drainDeferred(share: Share, track: Track) {
        track.deferredUnpublish.forEach { sid ->
            if (sid != track.sid) unpublishIfUnowned(share.room, sid)
        }
        track.deferredUnpublish.clear()
    }

    private fun unpublishIfUnowned(room: Long, sid: String) {
        if (sid.isEmpty() || sid == videoSid || sid == active?.audio?.sid) return
        runCatchingLogged(TAG, "unpublish_screen_track") { api.unpublishTrack(room, sid) { _, _ -> } }
    }

    private fun releaseTrack(share: Share, track: Track) {
        val source = track.source
        track.source = 0L
        drainDeferred(share, track)
        val sid = track.sid
        track.sid = ""
        unpublishIfUnowned(share.room, sid)
        if (source == 0L) return
        if (track.video) {
            runCatchingLogged(TAG, "destroy_screen_video_source") { api.destroyVideoSource(source) }
        } else {
            runCatchingLogged(TAG, "destroy_screen_audio_source") { api.destroyAudioSource(source) }
        }
    }

    private fun takeStartup(
        share: Share,
        stage: MeetingDiagnosticStage,
        outcome: MeetingDiagnosticOutcome,
        error: MeetingDiagnosticError?,
    ): ((Boolean) -> Unit)? {
        val result = share.startup ?: return null
        share.startup = null
        diagnostic(share.epoch, MeetingDiagnosticEvent.ShareTerminal, stage, outcome, error, share.revision)
        return result
    }

    fun stop() = stop(MeetingDiagnosticStage.InMeeting, MeetingDiagnosticOutcome.Cancelled, null)

    private fun stop(stage: MeetingDiagnosticStage, outcome: MeetingDiagnosticOutcome, error: MeetingDiagnosticError?) {
        val share = active ?: return
        active = null
        startupStage.cancel()
        audioPublish.cancel()
        finishQuality(share)
        val audio = share.audio
        share.audio = null
        val projection = share.projection
        share.projection = null
        val startup = takeStartup(share, stage, outcome, error)
        if (startup == null) mediaIntent.onShareStopped(share.epoch)
        if (share.captureStarted) runCatchingLogged(TAG, "stop_screen_share_manager") { manager?.stop() }
        runCatchingLogged(TAG, "stop_pending_share_projection") { projection?.stop() }
        releaseTrack(share, share.video)
        if (audio != null) releaseTrack(share, audio)
        trackChanged()
        AnnotationSyncBus.setVectorOnlyShare(false)
        runCatchingLogged(TAG, "cancel_share_start") { startup?.invoke(false) }
    }

    companion object {
        private const val TAG = "CohavoraE2E"
        const val SCREEN_VIDEO = 3
        private const val SCREEN_AUDIO = 4

        fun reject(projection: MediaProjection?, result: (Boolean) -> Unit) {
            runCatchingLogged(TAG, "stop_unused_share_projection") { projection?.stop() }
            runCatchingLogged(TAG, "reject_share_start") { result(false) }
        }
    }
}
