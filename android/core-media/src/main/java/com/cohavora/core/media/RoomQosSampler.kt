// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.MeetingLiveTickerUi
import com.cohavora.core.model.MeetingQosMetrics
import com.cohavora.core.model.MeetingRoomUiState
import com.cohavora.kernel.runCatchingLogged
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.update

/** Room owner controls cadence, sample history and publication. Only the native reads run off-owner. */
internal class RoomQosSampler(
    private val api: KernelRoomApi,
    private val lifetimeLock: Any,
    private val connectedRoom: () -> InboundRoom?,
    private val post: (() -> Unit) -> Unit,
    private val ticker: MutableStateFlow<MeetingLiveTickerUi>,
    private val ui: StateFlow<MeetingRoomUiState>,
    private val roster: RoomParticipants,
    private val refreshSpeaking: () -> Unit,
) : AutoCloseable {
    private val executor = Executors.newSingleThreadExecutor { r ->
        Thread(r, "cohavora-qos-stats").apply { isDaemon = true }
    }
    private val tracker = QosStatsTracker()
    private val telemetry = ByteBuffer.allocateDirect(QosStatsTracker.DIRECT_TELEMETRY_V4_BYTES)
        .order(ByteOrder.LITTLE_ENDIAN)
    private val audioLevels = ByteBuffer.allocateDirect(QosStatsTracker.DIRECT_AUDIO_LEVEL_SLOT_BYTES * MAX_LEVELS)
        .order(ByteOrder.LITTLE_ENDIAN)
    private var ticks = 0L
    private var inFlight = false
    private var directReads = 0
    private var sampledAt: Long? = null

    fun tick() {
        if (sampledAt?.let { !fresh(it) } == true) clearSample()
        if (++ticks % 2L == 0L) poll()
    }

    fun reset() {
        ticks = 0L
        clearSample()
    }

    private fun clearSample() {
        // Keep the slot reserved until the outstanding read has handed back both buffers.
        sampledAt = null
        directReads = 0
        tracker.reset()
        ticker.update { it.copy(qosMetrics = MeetingQosMetrics()) }
    }

    fun poll() {
        if (inFlight) return
        val room = connectedRoom() ?: return
        val requestedAt = System.nanoTime()
        val useDirect = sampledAt != null && directReads < 2
        inFlight = true
        runCatchingLogged(LOG_TAG, "submit_stats_sample") {
            executor.execute {
                var sample: Sample? = null
                try {
                    sample = read(room, useDirect)
                } finally {
                    post {
                        try {
                            sample?.let { accept(room, requestedAt, it) }
                        } finally {
                            inFlight = false
                        }
                    }
                }
            }
        }.onFailure { inFlight = false }
    }

    // A successful native direct read has no JSON. A failed read returns no sample.
    private data class Sample(val audioCount: Int, val json: String?)

    private fun read(room: InboundRoom, useDirect: Boolean): Sample? = synchronized(lifetimeLock) {
        if (connectedRoom() !== room) return@synchronized null
        val count = runCatching { api.fillDirectAudioLevelsV4(room.room, audioLevels) }
            .onFailure { if (it is Error) throw it }.getOrDefault(-1)
        val direct = useDirect && runCatching { api.fillDirectTelemetryV4(room.room, telemetry) }
            .onFailure { if (it is Error) throw it }.getOrDefault(-1) == 0
        if (direct) return@synchronized Sample(count, null)
        val json = runCatchingLogged(LOG_TAG, "read_room_stats_json") { api.roomStatsJson(room.room) }
            .getOrNull() ?: return@synchronized null
        Sample(count, json)
    }

    private fun accept(room: InboundRoom, requestedAt: Long, sample: Sample) {
        // Both ingestion paths append to history. Reject retired connections before either can mutate it.
        if (connectedRoom() !== room || !fresh(requestedAt)) return
        val metrics = if (sample.json != null) {
            directReads = 0
            tracker.ingestRawJson(sample.json)
        } else {
            directReads++
            tracker.ingestDirectTelemetryV4(telemetry, ticker.value.qosMetrics)
        } ?: return
        if (sample.audioCount > 0) applyAudioLevels(room.epoch, minOf(sample.audioCount, MAX_LEVELS))
        sampledAt = requestedAt
        ticker.update { it.copy(qosMetrics = metrics) }
    }

    private fun fnv1a64(text: String): Long {
        var hash = -3750763034362895579L // 0xcbf29ce484222325
        val bytes = text.toByteArray(Charsets.UTF_8)
        for (b in bytes) {
            hash = hash xor (b.toLong() and 0xFFL)
            hash *= 1099511628211L // 0x100000001b3
        }
        return hash
    }

    private fun applyAudioLevels(epoch: Long, count: Int) {
        if (!roster.acceptsSpeaking(epoch)) return
        val now = TimeUnit.NANOSECONDS.toMillis(System.nanoTime())
        val participants = ui.value.participants
        if (participants.isEmpty()) return
        val byHash = HashMap<Long, String>(participants.size * 2)
        for (p in participants) {
            if (!p.isLocal && p.identity.isNotEmpty()) {
                byHash[fnv1a64(p.identity)] = p.identity
            }
        }
        var anyChanged = false
        for (i in 0 until count) {
            val base = i * QosStatsTracker.DIRECT_AUDIO_LEVEL_SLOT_BYTES
            if ((audioLevels.get(base + 12).toInt() and 1) != 0) continue
            val speaking = (audioLevels.get(base + 10).toInt() and 1) != 0
            val level = (audioLevels.getShort(base + 8).toInt() and 0xFFFF) / 32767.0f
            val identity = byHash[audioLevels.getLong(base)] ?: continue
            if (speaking || level >= 0.015f) {
                roster.directSpeaking(epoch, identity, now + 2_200L)
                anyChanged = true
            }
        }
        if (anyChanged) refreshSpeaking()
    }

    fun drainForTesting(): Boolean = runCatchingLogged(LOG_TAG, "drain_stats_executor") {
        executor.submit {}.get(2_000L, TimeUnit.MILLISECONDS)
        true
    }.getOrDefault(false)

    override fun close() {
        executor.shutdownNow()
    }

    private companion object {
        const val LOG_TAG = "CohavoraE2E"
        const val MAX_LEVELS = 64
        val SAMPLE_LIFETIME = TimeUnit.SECONDS.toNanos(6L)
        fun fresh(at: Long) = System.nanoTime() - at in 0L..SAMPLE_LIFETIME
    }
}
