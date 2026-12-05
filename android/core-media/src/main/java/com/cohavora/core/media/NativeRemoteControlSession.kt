// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.RemoteControlPhase
import com.cohavora.core.model.RemoteControlUiState
import com.cohavora.kernel.RemoteControlNative
import kotlin.math.roundToInt

internal object RemoteControlProtocol {
    const val TOPIC = "cohavora.remote-control.v2"
    const val MAX_WIRE_BYTES = 2048

    fun normalizeCoord(norm: Float): Int =
        (norm.coerceIn(0f, 1f) * 65535f).roundToInt().coerceIn(0, 65535)
}

internal interface RemoteControlSession {
    fun requestControl(peerIdentity: String, peerDisplayName: String, trackSid: String): Boolean
    fun receive(sender: String, displayName: String, payload: ByteArray)
    fun sendClick(nx: Float, ny: Float, button: Int = 1): Boolean
    fun sendScroll(nx: Float, ny: Float, delta: Int): Boolean
    fun onRemoteShareTrackChanged(activePeerIdentity: String?, activeTrackSid: String?)
    fun onVisibilityChanged() {}
    fun tick()
    fun stop(notice: String? = AppStrings.get(S.media_rc_stopped))
    fun resetSilently()
}

/** The room executor owns this adapter. The C++ runtime owns all protocol state. */
internal class NativeRemoteControlSession(
    private val sendPacket: (String, ByteArray) -> Boolean,
    private val peerStamp: (String) -> Pair<Long, Long>?,
    private val displayName: (String) -> String,
    private val isViewVisible: () -> Boolean,
    private val onStateChanged: (RemoteControlUiState) -> Unit,
    private val clockMs: () -> Long,
    private val idGenerator: () -> String
) : RemoteControlSession {
    private var handle = 0L
    private var selectedPeer: String? = null
    private var selectedTrack: String? = null
    private var grant = ""
    private var state = RemoteControlUiState()

    private val host = object : RemoteControlNative.Host {
        override fun send(peer: String, wire: ByteArray) = sendPacket(peer, wire)
        override fun peerCurrent(peer: String, generation: Long, incarnation: Long) =
            peerStamp(peer) == (generation to incarnation)
        override fun newId() = idGenerator()

        override fun project(
            phase: Int, reason: Int, peer: String, grantId: String, track: String,
            width: Int, height: Int, inputEpoch: Long, paused: Boolean, hosting: Boolean
        ) {
            val mapped = when (phase) {
                1 -> RemoteControlPhase.Requesting
                6 -> RemoteControlPhase.AwaitingActivation
                4 -> RemoteControlPhase.Controlling
                else -> RemoteControlPhase.Idle
            }
            val notice = when (reason) {
                0 -> null
                1 -> AppStrings.get(S.media_rc_denied_by_peer)
                2 -> AppStrings.get(S.media_rc_ended)
                3 -> AppStrings.get(S.media_rc_timed_out)
                4 -> AppStrings.get(
                    if (hosting) S.media_rc_android_host_unsupported else S.media_rc_peer_unsupported
                )
                5 -> AppStrings.get(S.media_rc_source_or_peer_changed)
                6 -> AppStrings.get(S.media_rc_peer_stopped_input)
                7 -> AppStrings.get(S.media_rc_channel_interrupted)
                8 -> AppStrings.get(S.media_rc_protocol_error)
                else -> AppStrings.get(S.media_rc_cannot_start)
            }
            grant = grantId.takeIf { mapped != RemoteControlPhase.Idle }.orEmpty()
            state = if (mapped == RemoteControlPhase.Idle) RemoteControlUiState(statusNotice = notice) else
                RemoteControlUiState(mapped, peer, displayName(peer), track, width, height, inputEpoch, paused, notice)
            onStateChanged(state)
        }
    }

    private fun ensureHandle(): Long {
        if (handle == 0L) {
            handle = RemoteControlNative.create(host)
            check(handle != 0L) { "Failed to initialize native remote control runtime" }
        }
        return handle
    }

    override fun requestControl(peerIdentity: String, peerDisplayName: String, trackSid: String): Boolean {
        if (!isViewVisible() || selectedPeer != peerIdentity || selectedTrack != trackSid) return false
        val (generation, incarnation) = peerStamp(peerIdentity) ?: return false
        ensureHandle()
        RemoteControlNative.request(handle, host, peerIdentity, generation, incarnation, trackSid, clockMs())
        return state.isActive
    }

    override fun receive(sender: String, displayName: String, payload: ByteArray) {
        if (payload.isEmpty() || payload.size > RemoteControlProtocol.MAX_WIRE_BYTES) return
        val (generation, incarnation) = peerStamp(sender) ?: return
        ensureHandle()
        RemoteControlNative.receive(handle, host, sender, generation, incarnation, payload, clockMs())
        if (state.phase == RemoteControlPhase.AwaitingActivation) onVisibilityChanged()
    }

    override fun onVisibilityChanged() {
        if (handle == 0L || !state.isActive) return
        val visible = isViewVisible()
        if (visible && state.phase == RemoteControlPhase.AwaitingActivation)
            RemoteControlNative.activate(handle, host, grant, clockMs())
        else if (state.phase == RemoteControlPhase.Controlling)
            RemoteControlNative.pause(handle, host, grant, !visible, clockMs())
    }

    override fun sendClick(nx: Float, ny: Float, button: Int): Boolean {
        if (!state.canSendInput || !isViewVisible() || !nx.isFinite() || !ny.isFinite() || button !in 1..3) return false
        RemoteControlNative.click(handle, host, grant, state.inputEpoch,
            RemoteControlProtocol.normalizeCoord(nx), RemoteControlProtocol.normalizeCoord(ny), button, clockMs())
        return state.canSendInput
    }

    override fun sendScroll(nx: Float, ny: Float, delta: Int): Boolean {
        if (!state.canSendInput || !isViewVisible() || !nx.isFinite() || !ny.isFinite() || delta == 0) return false
        RemoteControlNative.scroll(handle, host, grant, state.inputEpoch,
            RemoteControlProtocol.normalizeCoord(nx), RemoteControlProtocol.normalizeCoord(ny),
            delta.coerceIn(-1200, 1200), clockMs())
        return state.canSendInput
    }

    override fun onRemoteShareTrackChanged(activePeerIdentity: String?, activeTrackSid: String?) {
        selectedPeer = activePeerIdentity
        selectedTrack = activeTrackSid
        if (state.isActive && (state.peerIdentity != selectedPeer || state.trackSid != selectedTrack))
            stop(AppStrings.get(S.media_rc_share_changed_stopped))
    }

    override fun tick() {
        if (handle == 0L || !state.isActive) return
        onVisibilityChanged()
        if (state.isActive) RemoteControlNative.tick(handle, host, clockMs())
    }

    override fun stop(notice: String?) {
        if (handle == 0L || !state.isActive) return
        RemoteControlNative.stop(handle, host)
        if (notice != null) onStateChanged(state.copy(statusNotice = notice))
    }

    override fun resetSilently() {
        if (handle != 0L) RemoteControlNative.destroy(handle)
        handle = 0L
        selectedPeer = null
        selectedTrack = null
        grant = ""
        state = RemoteControlUiState()
    }
}
