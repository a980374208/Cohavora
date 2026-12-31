// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.FrameTraceModeUi
import com.cohavora.core.model.FrameTraceSnapshotUi
import com.cohavora.core.model.MeetingRoomUiState
import com.cohavora.kernel.CohavoraLog
import com.cohavora.kernel.runCatchingLogged
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update

/** The room owner stages tracing before connect and owns all snapshot reads.
 * A renderer may still hold a reporter from an earlier connection or configuration. */
internal class RoomFrameTrace(
    private val api: KernelRoomApi,
    private val state: MutableStateFlow<MeetingRoomUiState>,
    private val connectedRoom: () -> InboundRoom?,
    private val lifetimeLock: Any,
    private val installReporter: (((FramePresentationEvent) -> Unit)?) -> Unit,
    private val trackSid: (String) -> String?,
    operations: RoomOperationOwner,
) {
    class Config(
        val mode: Int = 0,
        val packetTrailer: Boolean = false,
        val sampleIntervalMs: Int = 0,
        val diagnosticDurationMs: Int = 0,
        val maxBytesPerSec: Int = 0,
        val sfuTrailerStripVerified: Boolean = false,
        targetTrackSids: List<String> = emptyList(),
    ) {
        private val targets = targetTrackSids.asSequence()
            .map { it.trim() }.filter { it.isNotEmpty() }.take(2).toList()

        fun valid() = mode in 0..2 && sampleIntervalMs >= 0 && diagnosticDurationMs >= 0 && maxBytesPerSec >= 0

        fun applyTo(api: KernelRoomApi, room: Long): Int = api.setFrameTraceConfig(
            room, mode, sampleIntervalMs, diagnosticDurationMs, maxBytesPerSec, sfuTrailerStripVerified, targets
        )
    }

    private val warmup = operations.Slot()
    private var visible = false
    private val mutableSnapshot = MutableStateFlow<FrameTraceSnapshotUi?>(null)
    val snapshot = mutableSnapshot.asStateFlow()
    @Volatile private var config = Config()
    val packetTrailer: Boolean get() = config.packetTrailer

    fun configure(room: Long, next: Config, onResult: (Int, Boolean) -> Unit) {
        if (!next.valid()) {
            onResult(1, false)
            return
        }
        if (room != 0L) {
            val status = next.applyTo(api, room)
            if (status != 0) {
                onResult(status, false)
                return
            }
        }
        warmup.cancel()
        config = next
        mutableSnapshot.value = null
        val connection = connectedRoom()
        publish(connection)
        if (visible && connection != null) {
            refresh()
            if (config.mode != 0) {
                warmup.start(300L) {
                    if (visible && connectedRoom() === connection && config === next) refresh()
                }
            }
        }
        onResult(0, room != 0L)
    }

    fun connected(room: InboundRoom, recovered: Boolean) {
        if (!recovered && config.mode != 0) {
            val status = runCatchingLogged(TAG, "apply_frame_trace_connected") {
                config.applyTo(api, room.room)
            }.getOrDefault(-1)
            if (status != 0) {
                CohavoraLog.warn(TAG, "FrameTrace", "apply_frame_trace_connected failed rc=$status")
                config = Config()
            }
        }
        publish(room)
    }

    fun retire(keepPanel: Boolean) {
        if (!keepPanel) visible = false
        warmup.cancel()
        installReporter(null)
        mutableSnapshot.value = null
    }

    fun setPanelVisible(value: Boolean) {
        visible = value
        if (visible) refresh() else warmup.cancel()
    }

    fun tick() {
        if (visible && config.mode != 0) refresh()
    }

    fun rawSnapshot(): String? = connectedRoom()?.let { api.frameTraceSnapshotJson(it.room) }

    fun refresh() {
        val room = connectedRoom() ?: return
        val raw = runCatchingLogged(TAG, "read_frame_trace_snapshot") {
            api.frameTraceSnapshotJson(room.room)
        }.getOrNull() ?: return
        val parsed = FrameTraceSnapshotParser.parse(raw) ?: return
        if (connectedRoom() !== room) return
        mutableSnapshot.value = parsed
        if (parsed.mode == FrameTraceModeUi.Off && config.mode == 2) {
            warmup.cancel()
            config = Config()
            publish(null)
        }
    }

    private fun publish(room: InboundRoom?) {
        val accepted = config
        val active = accepted.mode != 0
        val mode = FrameTraceModeUi.fromWire(accepted.mode)
        state.update { it.copy(frameTraceActive = active, frameTraceMode = mode) }
        if (!active || room == null) {
            installReporter(null)
            return
        }
        installReporter { event ->
            val sid = trackSid(event.trackKey)
            synchronized(lifetimeLock) {
                if (config === accepted && connectedRoom() === room) {
                    api.reportFramePresentation(
                        room.room, event.frameId, event.status, event.source, event.presentId,
                        event.presentRefreshCount, event.syncRefreshCount, event.presentedAtSteadyUs, sid
                    )
                }
            }
        }
    }

    private companion object {
        const val TAG = "CohavoraE2E"
    }
}
