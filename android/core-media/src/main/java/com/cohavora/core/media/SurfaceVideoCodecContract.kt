// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.media.projection.MediaProjection
import com.cohavora.core.model.ScreenShareSessionState
import com.cohavora.core.model.ShareQualityMode
import kotlinx.coroutines.flow.StateFlow

enum class ScreenShareSourceKind {
    FullScreen,
    PhotoOrPdf,
    Whiteboard
}

enum class ScreenShareCodecPipelineState {
    Idle,
    AwaitingProjectionPermission,
    StartingSurfaceCodec,
    ActiveSurfaceStreaming,
    Paused
}

/**
 * End-to-end hardware Surface encoding screen-sharing pipeline contract:
 * MediaProjection -> VirtualDisplay -> SurfaceVideoCodec.input_window() -> WebRTC VideoTrack.
 * Also pairs with Android 10+ AudioPlaybackCapture system audio sharing.
 */
interface ScreenShareCodecPipeline {
    fun currentState(): ScreenShareCodecPipelineState
    fun setPaused(paused: Boolean)
    fun stop()
}

/**
 * Extended screen-sharing media controller abstraction supporting test doubles as well as dynamic toggling of device audio and call-pause state during sharing.
 */
interface ScreenShareController : ScreenShareCodecPipeline, AutoCloseable {
    val state: StateFlow<ScreenShareSessionState>
    fun startWithMediaProjection(
        projection: MediaProjection?,
        screenWidth: Int,
        screenHeight: Int,
        densityDpi: Int,
        screenVideoSource: Long,
        screenAudioSource: Long,
        shareSystemAudio: Boolean,
        qualityMode: ShareQualityMode,
        onFirstFrame: () -> Unit,
        onProjectionStopped: () -> Unit
    )
    fun setPaused(paused: Boolean, bySystemCall: Boolean)
    override fun setPaused(paused: Boolean) = setPaused(paused, false)
    fun setSystemAudioEnabled(enabled: Boolean, screenAudioSource: Long): Boolean
    /** Retire a lost publication, as distinct from temporarily muting an attached source. */
    fun detachSystemAudioSource(source: Long) { setSystemAudioEnabled(false, 0L) }
    /** The handler must run the actual change inside applyIfCurrent, not before it. */
    fun submitQualityMode(mode: ShareQualityMode, applyIfCurrent: (() -> ShareQualityMode) -> Unit)
    /** Long preparation may check the permit early. Only the final synchronous state swap is guarded. */
    fun submitQualityMode(
        mode: ShareQualityMode,
        isCurrent: () -> Boolean,
        applyIfCurrent: (() -> ShareQualityMode) -> Unit,
    ) = submitQualityMode(mode, applyIfCurrent)
    fun updateQualityMode(mode: ShareQualityMode, onComplete: (ShareQualityMode) -> Unit) =
        submitQualityMode(mode) { apply -> onComplete(apply()) }
    fun updateStatusBarMask(enabled: Boolean, statusBarHeightPx: Int) {}
    fun setEncodedVideoSourceMode(enabled: Boolean) {}
}
