// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.FrameTraceCountersUi
import com.cohavora.core.model.FrameTraceLatestFrameUi
import com.cohavora.core.model.FrameTraceModeUi
import com.cohavora.core.model.FrameTracePeerUi
import com.cohavora.core.model.FrameTracePresentationCountsUi
import com.cohavora.core.model.FrameTraceSnapshotUi
import com.cohavora.core.model.FrameTraceStageUi
import com.cohavora.core.model.FrameTraceTrackUi
import java.util.Locale
import kotlin.math.abs
import org.json.JSONArray
import org.json.JSONObject

object FrameTraceSnapshotParser {
    const val MAX_SNAPSHOT_JSON_BYTES = 128 * 1024
    const val MAX_PEERS = 64
    const val MAX_TRACKS = 32
    const val MAX_LATENCY_ABS_US = 3_600_000_000L

    val STAGE_ORDER: List<String> = listOf(
        "rtcPreprocessUs",
        "encoderWaitUs",
        "encodeUs",
        "encodeToTrailerUs",
        "trailerToFirstRtpUs",
        "networkOneWayUs",
        "rxSpanUs",
        "lastRtpToTrailerUs",
        "trailerToDecodeUs",
        "decodeUs",
        "decodeDeliveryUs",
        "renderQueueUs",
        "rxTrailerToSubmitUs",
        "submitToDisplayUs",
        "e2eCaptureToSubmitUs",
        "e2eCaptureToDisplayUs",
    )

    private val ALLOWED_GATES = setOf(
        "disabled",
        "open",
        "open_sfu_verified",
        "blocked_no_local_trailer",
        "blocked_no_track_frame_id",
        "blocked_no_capable_peer",
        "blocked_mixed_client",
    )

    private val ALLOWED_CLOCK_STATES = setOf(
        "warming_up",
        "valid",
        "uncertain",
        "stale",
        "invalid",
    )

    private val ALLOWED_PRES_STATUSES = setOf(
        "pending",
        "confirmed",
        "superseded",
        "disjoint",
        "occluded",
        "timeout",
        "unsupported",
        "reset",
    )

    private val ALLOWED_PRES_SOURCES = setOf(
        "none",
        "dxgi_frame_statistics",
        "wayland_presentation_time",
        "metal_presented_time",
        "external_native",
    )

    private val CANONICAL_UNAVAILABLE_STAGES = listOf(
        "camera_sensor",
        "nic_egress_pacer",
        "sfu_split",
        "jitter_buffer_exclusive",
        "gpu_execution",
        "display_photons",
    )

    private val OPAQUE_SID_REGEX = Regex("^[A-Za-z0-9_-]{1,64}$")

    fun isSafeOpaqueSid(value: String): Boolean = OPAQUE_SID_REGEX.matches(value)

    fun formatUs(us: Long?): String {
        if (us == null) return "--"
        if (abs(us) < 1000L) return "$us µs"
        return String.format(Locale.US, "%.2f ms", us / 1000.0)
    }

    fun formatUncertaintyUs(us: Long): String {
        val clamped = us.coerceIn(0L, MAX_LATENCY_ABS_US)
        return "±${formatUs(clamped)}"
    }

    private fun defaultStageKind(stageKey: String): String = when (stageKey) {
        "submitToDisplayUs" -> "estimated_native_presentation"
        "networkOneWayUs", "e2eCaptureToSubmitUs", "e2eCaptureToDisplayUs" -> "estimated"
        else -> "measured"
    }

    private fun allowStageKind(kind: String, stageKey: String): String = when (kind) {
        "measured", "estimated", "estimated_native_presentation" -> kind
        else -> defaultStageKind(stageKey)
    }

    private fun readString(obj: JSONObject, key: String): String {
        val v = obj.opt(key)
        return if (v is String) v else ""
    }

    private fun readBool(obj: JSONObject, key: String, default: Boolean = false): Boolean {
        val v = obj.opt(key)
        return if (v is Boolean) v else default
    }

    private fun readExactLong(v: Any?): Long? = when (v) {
        is Int -> v.toLong()
        is Long -> v
        else -> null
    }

    private fun readUnsigned(
        obj: JSONObject,
        key: String,
        default: Long = 0L,
        maxVal: Long = Long.MAX_VALUE,
    ): Long {
        val parsed = readExactLong(obj.opt(key)) ?: return default
        if (parsed < 0L) return default
        return minOf(parsed, maxVal)
    }

    private fun readSignedOpt(obj: JSONObject, key: String): Long? {
        val parsed = readExactLong(obj.opt(key)) ?: return null
        if (parsed < -MAX_LATENCY_ABS_US || parsed > MAX_LATENCY_ABS_US) return null
        return parsed
    }

    fun parse(raw: String?): FrameTraceSnapshotUi? {
        if (raw.isNullOrEmpty()) return null
        if (raw.toByteArray(Charsets.UTF_8).size > MAX_SNAPSHOT_JSON_BYTES) return null

        val root = try {
            JSONObject(raw)
        } catch (_: Exception) {
            return null
        }

        if (root.has("version")) {
            val ver = readExactLong(root.opt("version")) ?: return null
            if (ver != 1L) return null
        }

        val mode = FrameTraceModeUi.fromName(readString(root, "mode")) ?: return null
        val diagnosticRemainingMs = readUnsigned(root, "diagnosticRemainingMs", 0L, 86_400_000L)
        val rawGate = readString(root, "trailerGate")
        val trailerGate = if (rawGate in ALLOWED_GATES) rawGate else "disabled"

        val cObj = root.optJSONObject("counters")
        val counters = if (cObj != null) {
            FrameTraceCountersUi(
                txSentBatches = readUnsigned(cObj, "txSentBatches"),
                txSentFrames = readUnsigned(cObj, "txSentFrames"),
                txDroppedCaptureOverwrite = readUnsigned(cObj, "txDroppedCaptureOverwrite"),
                txDroppedCapacity = readUnsigned(cObj, "txDroppedCapacity"),
                txBudgetDropped = readUnsigned(cObj, "txBudgetDropped"),
                rxTrailersSeen = readUnsigned(cObj, "rxTrailersSeen"),
                rxMatched = readUnsigned(cObj, "rxMatched"),
                rxMissingTrailer = readUnsigned(cObj, "rxMissingTrailer"),
                rxMissingTx = readUnsigned(cObj, "rxMissingTx"),
                rxExpired = readUnsigned(cObj, "rxExpired"),
                recorderDropped = readUnsigned(cObj, "recorderDropped"),
            )
        } else {
            FrameTraceCountersUi()
        }

        val peers = linkedMapOf<String, FrameTracePeerUi>()
        val peersObj = root.optJSONObject("peers")
        if (peersObj != null) {
            val validKeys = peersObj.keys().asSequence()
                .filter { isSafeOpaqueSid(it) && peersObj.optJSONObject(it) != null }
                .sorted()
                .take(MAX_PEERS)
                .toList()
            for (sid in validKeys) {
                val p = peersObj.optJSONObject(sid) ?: continue
                val cs = readString(p, "clockState")
                peers[sid] = FrameTracePeerUi(
                    participantSid = sid,
                    capKnown = readBool(p, "capKnown"),
                    ft = readBool(p, "ft"),
                    rx = readBool(p, "rx"),
                    clk = readBool(p, "clk"),
                    pres = readBool(p, "pres"),
                    clockState = if (cs in ALLOWED_CLOCK_STATES) cs else "invalid",
                    clockUncertaintyUs = readUnsigned(p, "clockUncertaintyUs", 0L, MAX_LATENCY_ABS_US),
                    acceptedClockSamples = readUnsigned(p, "acceptedClockSamples"),
                )
            }
        }

        val tracks = linkedMapOf<String, FrameTraceTrackUi>()
        val tracksObj = root.optJSONObject("tracks")
        if (tracksObj != null) {
            val validKeys = tracksObj.keys().asSequence()
                .filter { isSafeOpaqueSid(it) && tracksObj.optJSONObject(it) != null }
                .sorted()
                .take(MAX_TRACKS)
                .toList()
            for (sid in validKeys) {
                val t = tracksObj.optJSONObject(sid) ?: continue
                val rawPsid = readString(t, "participantSid")
                val psid = if (isSafeOpaqueSid(rawPsid)) rawPsid else ""

                val pcObj = t.optJSONObject("presentationCounts")
                val presCounts = if (pcObj != null) {
                    FrameTracePresentationCountsUi(
                        pending = readUnsigned(pcObj, "pending"),
                        confirmed = readUnsigned(pcObj, "confirmed"),
                        superseded = readUnsigned(pcObj, "superseded"),
                        disjoint = readUnsigned(pcObj, "disjoint"),
                        occluded = readUnsigned(pcObj, "occluded"),
                        timeout = readUnsigned(pcObj, "timeout"),
                        unsupported = readUnsigned(pcObj, "unsupported"),
                        reset = readUnsigned(pcObj, "reset"),
                    )
                } else {
                    FrameTracePresentationCountsUi()
                }

                val stObj = t.optJSONObject("stages")
                val stages = linkedMapOf<String, FrameTraceStageUi>()
                for (stageKey in STAGE_ORDER) {
                    val item = stObj?.optJSONObject(stageKey)
                    if (item != null) {
                        val kind = allowStageKind(readString(item, "kind"), stageKey)
                        val n = readUnsigned(item, "n")
                        val p50 = readSignedOpt(item, "p50Us")
                        val p95 = readSignedOpt(item, "p95Us")
                        val p99 = readSignedOpt(item, "p99Us")
                        if (n > 0L && (p50 != null || p95 != null || p99 != null)) {
                            stages[stageKey] = FrameTraceStageUi(
                                key = stageKey,
                                kind = kind,
                                n = n,
                                p50Us = p50,
                                p95Us = p95,
                                p99Us = p99,
                            )
                        } else {
                            stages[stageKey] = FrameTraceStageUi(
                                key = stageKey,
                                kind = kind,
                                n = 0L,
                            )
                        }
                    } else {
                        stages[stageKey] = FrameTraceStageUi(
                            key = stageKey,
                            kind = defaultStageKind(stageKey),
                            n = 0L,
                        )
                    }
                }

                val lfObj = t.optJSONObject("latestFrame")
                val latestFrame = if (lfObj != null) {
                    val lfClock = readString(lfObj, "clockState")
                    val lfPresStatus = readString(lfObj, "presentationStatus")
                    val lfPresSource = readString(lfObj, "presentationSource")
                    FrameTraceLatestFrameUi(
                        frameId = readUnsigned(lfObj, "frameId"),
                        clockState = if (lfClock in ALLOWED_CLOCK_STATES) lfClock else "invalid",
                        clockUncertaintyUs = readUnsigned(lfObj, "clockUncertaintyUs", 0L, MAX_LATENCY_ABS_US),
                        e2eUncertaintyUs = readUnsigned(lfObj, "e2eUncertaintyUs", 0L, MAX_LATENCY_ABS_US),
                        networkUncertaintyUs = readUnsigned(lfObj, "networkUncertaintyUs", 0L, MAX_LATENCY_ABS_US),
                        presentationStatus = if (lfPresStatus in ALLOWED_PRES_STATUSES) lfPresStatus else "unsupported",
                        presentationSource = if (lfPresSource in ALLOWED_PRES_SOURCES) lfPresSource else "none",
                        presentId = readUnsigned(lfObj, "presentId"),
                        rxPkts = readUnsigned(lfObj, "rxPkts"),
                        txPkts = readUnsigned(lfObj, "txPkts"),
                        e2eCaptureToSubmitUs = readSignedOpt(lfObj, "e2eCaptureToSubmitUs"),
                        e2eCaptureToDisplayUs = readSignedOpt(lfObj, "e2eCaptureToDisplayUs"),
                        submitToDisplayUs = readSignedOpt(lfObj, "submitToDisplayUs"),
                        networkOneWayUs = readSignedOpt(lfObj, "networkOneWayUs"),
                    )
                } else {
                    null
                }

                tracks[sid] = FrameTraceTrackUi(
                    trackSid = sid,
                    participantSid = psid,
                    tracked = readBool(t, "tracked"),
                    trailerStripped = readBool(t, "trailerStripped"),
                    rxTrailersMatched = readUnsigned(t, "rxTrailersMatched"),
                    completedCount = readUnsigned(t, "completedCount"),
                    presentationCounts = presCounts,
                    stages = stages,
                    latestFrame = latestFrame,
                )
            }
        }

        val uaArray = root.optJSONArray("unavailableStages")
        val unavailableStages = if (uaArray != null) {
            val present = hashSetOf<String>()
            for (i in 0 until uaArray.length()) {
                val item = uaArray.opt(i)
                if (item is String) present.add(item)
            }
            CANONICAL_UNAVAILABLE_STAGES.filter { it in present }
        } else {
            CANONICAL_UNAVAILABLE_STAGES
        }

        val hasCounterActivity =
            counters.txSentBatches > 0L ||
                counters.txSentFrames > 0L ||
                counters.txDroppedCaptureOverwrite > 0L ||
                counters.txDroppedCapacity > 0L ||
                counters.txBudgetDropped > 0L ||
                counters.rxTrailersSeen > 0L ||
                counters.rxMatched > 0L ||
                counters.rxMissingTrailer > 0L ||
                counters.rxMissingTx > 0L ||
                counters.rxExpired > 0L ||
                counters.recorderDropped > 0L

        val hasData = mode != FrameTraceModeUi.Off ||
            tracks.isNotEmpty() ||
            peers.isNotEmpty() ||
            hasCounterActivity

        return FrameTraceSnapshotUi(
            version = 1,
            mode = mode,
            diagnosticRemainingMs = diagnosticRemainingMs,
            trailerGate = trailerGate,
            counters = counters,
            peers = peers,
            tracks = tracks,
            unavailableStages = unavailableStages,
            hasData = hasData,
        )
    }

    fun toSanitizedJson(snapshot: FrameTraceSnapshotUi): JSONObject {
        val root = JSONObject()
        root.put("version", 1)
        root.put("mode", snapshot.mode.wireName)
        root.put("diagnosticRemainingMs", snapshot.diagnosticRemainingMs)
        root.put("trailerGate", snapshot.trailerGate)
        root.put(
            "counters",
            JSONObject().apply {
                val c = snapshot.counters
                put("txSentBatches", c.txSentBatches)
                put("txSentFrames", c.txSentFrames)
                put("txDroppedCaptureOverwrite", c.txDroppedCaptureOverwrite)
                put("txDroppedCapacity", c.txDroppedCapacity)
                put("txBudgetDropped", c.txBudgetDropped)
                put("rxTrailersSeen", c.rxTrailersSeen)
                put("rxMatched", c.rxMatched)
                put("rxMissingTrailer", c.rxMissingTrailer)
                put("rxMissingTx", c.rxMissingTx)
                put("rxExpired", c.rxExpired)
                put("recorderDropped", c.recorderDropped)
            }
        )

        val peersJson = JSONObject()
        for ((sid, peer) in snapshot.peers) {
            if (!isSafeOpaqueSid(sid)) continue
            peersJson.put(
                sid,
                JSONObject().apply {
                    put("capKnown", peer.capKnown)
                    put("ft", peer.ft)
                    put("rx", peer.rx)
                    put("clk", peer.clk)
                    put("pres", peer.pres)
                    put("clockState", peer.clockState)
                    put("clockUncertaintyUs", peer.clockUncertaintyUs)
                    put("acceptedClockSamples", peer.acceptedClockSamples)
                }
            )
        }
        root.put("peers", peersJson)

        val tracksJson = JSONObject()
        for ((sid, track) in snapshot.tracks) {
            if (!isSafeOpaqueSid(sid)) continue
            tracksJson.put(
                sid,
                JSONObject().apply {
                    put("participantSid", if (isSafeOpaqueSid(track.participantSid)) track.participantSid else "")
                    put("tracked", track.tracked)
                    put("trailerStripped", track.trailerStripped)
                    put("rxTrailersMatched", track.rxTrailersMatched)
                    put("completedCount", track.completedCount)
                    val pc = track.presentationCounts
                    put(
                        "presentationCounts",
                        JSONObject().apply {
                            put("pending", pc.pending)
                            put("confirmed", pc.confirmed)
                            put("superseded", pc.superseded)
                            put("disjoint", pc.disjoint)
                            put("occluded", pc.occluded)
                            put("timeout", pc.timeout)
                            put("unsupported", pc.unsupported)
                            put("reset", pc.reset)
                        }
                    )
                    val stagesJson = JSONObject()
                    for (key in STAGE_ORDER) {
                        val st = track.stages[key] ?: FrameTraceStageUi(key = key, kind = defaultStageKind(key), n = 0L)
                        stagesJson.put(
                            key,
                            JSONObject().apply {
                                put("kind", st.kind)
                                put("n", st.n)
                                put("p50Us", st.p50Us ?: JSONObject.NULL)
                                put("p95Us", st.p95Us ?: JSONObject.NULL)
                                put("p99Us", st.p99Us ?: JSONObject.NULL)
                            }
                        )
                    }
                    put("stages", stagesJson)
                    val lf = track.latestFrame
                    if (lf != null) {
                        put(
                            "latestFrame",
                            JSONObject().apply {
                                put("frameId", lf.frameId)
                                put("clockState", lf.clockState)
                                put("clockUncertaintyUs", lf.clockUncertaintyUs)
                                put("e2eUncertaintyUs", lf.e2eUncertaintyUs)
                                put("networkUncertaintyUs", lf.networkUncertaintyUs)
                                put("presentationStatus", lf.presentationStatus)
                                put("presentationSource", lf.presentationSource)
                                put("presentId", lf.presentId)
                                put("rxPkts", lf.rxPkts)
                                put("txPkts", lf.txPkts)
                                put("e2eCaptureToSubmitUs", lf.e2eCaptureToSubmitUs ?: JSONObject.NULL)
                                put("e2eCaptureToDisplayUs", lf.e2eCaptureToDisplayUs ?: JSONObject.NULL)
                                put("submitToDisplayUs", lf.submitToDisplayUs ?: JSONObject.NULL)
                                put("networkOneWayUs", lf.networkOneWayUs ?: JSONObject.NULL)
                            }
                        )
                    } else {
                        put("latestFrame", JSONObject.NULL)
                    }
                }
            )
        }
        root.put("tracks", tracksJson)
        root.put("unavailableStages", JSONArray(snapshot.unavailableStages))
        return root
    }

    fun sanitizeRawJson(raw: String?): JSONObject? {
        val parsed = parse(raw) ?: return null
        if (!parsed.hasData) return null
        return toSanitizedJson(parsed)
    }
}
