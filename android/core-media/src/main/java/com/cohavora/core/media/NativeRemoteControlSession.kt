// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.RemoteControlPhase
import com.cohavora.core.model.RemoteControlUiState
import com.cohavora.core.model.ResolvedAppLanguage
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
    fun sendMove(nx: Float, ny: Float): Boolean = false
    fun sendButton(nx: Float, ny: Float, button: Int = 1, down: Boolean): Boolean = false
    fun sendClick(nx: Float, ny: Float, button: Int = 1): Boolean
    fun sendScroll(nx: Float, ny: Float, delta: Int): Boolean
    fun sendKey(
        code: Int,
        down: Boolean,
        extended: Boolean = false,
        keyEncoding: Int = RemoteControlNative.KEYS_POINTER_ONLY
    ): Boolean = false
    fun onRemoteShareTrackChanged(activePeerIdentity: String?, activeTrackSid: String?)
    fun onVisibilityChanged() {}
    fun tick()
    fun stop(notice: String? = AppStrings.get(S.media_rc_stopped))
    fun resetSilently()
}

/** The room executor owns this adapter. The C++ runtime & shaper own all protocol/shaping state. */
internal class NativeRemoteControlSession(
    private val sendPacket: (String, ByteArray) -> Boolean,
    private val peerStamp: (String) -> Pair<Long, Long>?,
    private val displayName: (String) -> String,
    private val isViewVisible: () -> Boolean,
    private val onStateChanged: (RemoteControlUiState) -> Unit,
    private val clockMs: () -> Long,
    private val idGenerator: () -> String,
    private val isSoftBackpressure: () -> Boolean = { false }
) : RemoteControlSession {
    private var handle = 0L
    private var shaperHandle = 0L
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
            val prevPhase = state.phase
            val prevEpoch = state.inputEpoch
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
                9 -> if (AppLocale.resolveEffectiveLanguage() == ResolvedAppLanguage.Chinese) {
                    "对方当前正忙于另一场远程控制"
                } else {
                    "The other participant is already in another remote control session"
                }
                else -> AppStrings.get(S.media_rc_cannot_start)
            }
            if (shaperHandle != 0L && (mapped != RemoteControlPhase.Controlling || paused || mapped != prevPhase || inputEpoch != prevEpoch)) {
                RemoteControlNative.shaperReset(shaperHandle)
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
        if (shaperHandle == 0L) {
            shaperHandle = RemoteControlNative.shaperCreate()
            check(shaperHandle != 0L) { "Failed to initialize native remote control input shaper" }
        }
        return handle
    }

    private fun dispatchShaperBatch(batch: IntArray?, nowMs: Long) {
        if (batch == null || batch.isEmpty() || handle == 0L) return
        val stride = RemoteControlNative.SHAPER_ITEM_STRIDE
        var idx = 0
        while (idx + stride <= batch.size && state.canSendInput) {
            RemoteControlNative.input(
                handle,
                host,
                grant,
                state.inputEpoch,
                batch[idx],
                batch[idx + 1],
                batch[idx + 2],
                batch[idx + 3],
                batch[idx + 4] != 0,
                batch[idx + 5] != 0,
                batch[idx + 6],
                nowMs
            )
            idx += stride
        }
    }

    private fun offerShapedInput(
        kind: Int,
        x: Int,
        y: Int,
        code: Int,
        down: Boolean,
        extended: Boolean,
        keyEncoding: Int,
        nowMs: Long
    ) {
        if (!state.canSendInput || handle == 0L || shaperHandle == 0L) return
        val batch = RemoteControlNative.shaperOffer(
            shaperHandle,
            kind,
            x,
            y,
            code,
            down,
            extended,
            keyEncoding,
            nowMs,
            isSoftBackpressure()
        )
        dispatchShaperBatch(batch, nowMs)
    }

    private fun flushShaper(nowMs: Long, resetAfter: Boolean = false) {
        if (handle != 0L && shaperHandle != 0L && state.canSendInput) {
            val batch = RemoteControlNative.shaperFlush(shaperHandle, nowMs, isSoftBackpressure())
            dispatchShaperBatch(batch, nowMs)
        }
        if (resetAfter && shaperHandle != 0L) {
            RemoteControlNative.shaperReset(shaperHandle)
        }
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
        val nowMs = clockMs()
        if (visible && state.phase == RemoteControlPhase.AwaitingActivation) {
            RemoteControlNative.activate(handle, host, grant, nowMs)
        } else if (state.phase == RemoteControlPhase.Controlling) {
            if (!visible && !state.inputPaused) {
                flushShaper(nowMs, resetAfter = true)
            }
            RemoteControlNative.pause(handle, host, grant, !visible, nowMs)
        }
    }

    override fun sendMove(nx: Float, ny: Float): Boolean {
        if (!state.canSendInput || !isViewVisible() || !nx.isFinite() || !ny.isFinite()) return false
        ensureHandle()
        offerShapedInput(
            kind = RemoteControlNative.INPUT_MOVE,
            x = RemoteControlProtocol.normalizeCoord(nx),
            y = RemoteControlProtocol.normalizeCoord(ny),
            code = 0,
            down = false,
            extended = false,
            keyEncoding = RemoteControlNative.KEYS_UNAVAILABLE,
            nowMs = clockMs()
        )
        return state.canSendInput
    }

    override fun sendButton(nx: Float, ny: Float, button: Int, down: Boolean): Boolean {
        if (!state.canSendInput || !isViewVisible() || !nx.isFinite() || !ny.isFinite() || button !in 1..3) return false
        ensureHandle()
        val nowMs = clockMs()
        val px = RemoteControlProtocol.normalizeCoord(nx)
        val py = RemoteControlProtocol.normalizeCoord(ny)
        offerShapedInput(
            kind = RemoteControlNative.INPUT_MOVE,
            x = px,
            y = py,
            code = 0,
            down = false,
            extended = false,
            keyEncoding = RemoteControlNative.KEYS_UNAVAILABLE,
            nowMs = nowMs
        )
        offerShapedInput(
            kind = RemoteControlNative.INPUT_BUTTON,
            x = px,
            y = py,
            code = button,
            down = down,
            extended = false,
            keyEncoding = RemoteControlNative.KEYS_UNAVAILABLE,
            nowMs = nowMs
        )
        return state.canSendInput
    }

    override fun sendClick(nx: Float, ny: Float, button: Int): Boolean {
        if (!state.canSendInput || !isViewVisible() || !nx.isFinite() || !ny.isFinite() || button !in 1..3) return false
        ensureHandle()
        val nowMs = clockMs()
        val px = RemoteControlProtocol.normalizeCoord(nx)
        val py = RemoteControlProtocol.normalizeCoord(ny)
        offerShapedInput(
            kind = RemoteControlNative.INPUT_MOVE,
            x = px,
            y = py,
            code = 0,
            down = false,
            extended = false,
            keyEncoding = RemoteControlNative.KEYS_UNAVAILABLE,
            nowMs = nowMs
        )
        offerShapedInput(
            kind = RemoteControlNative.INPUT_BUTTON,
            x = px,
            y = py,
            code = button,
            down = true,
            extended = false,
            keyEncoding = RemoteControlNative.KEYS_UNAVAILABLE,
            nowMs = nowMs
        )
        offerShapedInput(
            kind = RemoteControlNative.INPUT_BUTTON,
            x = px,
            y = py,
            code = button,
            down = false,
            extended = false,
            keyEncoding = RemoteControlNative.KEYS_UNAVAILABLE,
            nowMs = nowMs
        )
        return state.canSendInput
    }

    override fun sendScroll(nx: Float, ny: Float, delta: Int): Boolean {
        if (!state.canSendInput || !isViewVisible() || !nx.isFinite() || !ny.isFinite() || delta == 0) return false
        ensureHandle()
        val nowMs = clockMs()
        val px = RemoteControlProtocol.normalizeCoord(nx)
        val py = RemoteControlProtocol.normalizeCoord(ny)
        offerShapedInput(
            kind = RemoteControlNative.INPUT_WHEEL,
            x = px,
            y = py,
            code = delta,
            down = false,
            extended = false,
            keyEncoding = RemoteControlNative.KEYS_UNAVAILABLE,
            nowMs = nowMs
        )
        return state.canSendInput
    }

    override fun sendKey(code: Int, down: Boolean, extended: Boolean, keyEncoding: Int): Boolean {
        if (!state.canSendInput || !isViewVisible() || code == 0) return false
        ensureHandle()
        offerShapedInput(
            kind = RemoteControlNative.INPUT_KEY,
            x = 0,
            y = 0,
            code = code,
            down = down,
            extended = extended,
            keyEncoding = keyEncoding,
            nowMs = clockMs()
        )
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
        if (state.isActive) {
            val nowMs = clockMs()
            flushShaper(nowMs)
            if (state.isActive) RemoteControlNative.tick(handle, host, nowMs)
        }
    }

    override fun stop(notice: String?) {
        if (handle == 0L || !state.isActive) return
        flushShaper(clockMs(), resetAfter = true)
        if (state.isActive) {
            RemoteControlNative.stop(handle, host)
        }
        if (notice != null) onStateChanged(state.copy(statusNotice = notice))
    }

    override fun resetSilently() {
        if (shaperHandle != 0L) RemoteControlNative.shaperDestroy(shaperHandle)
        shaperHandle = 0L
        if (handle != 0L) RemoteControlNative.destroy(handle)
        handle = 0L
        selectedPeer = null
        selectedTrack = null
        grant = ""
        state = RemoteControlUiState()
    }
}
