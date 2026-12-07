// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AnnotationSyncAction
import com.cohavora.core.model.AnnotationSyncMessage
import com.cohavora.core.model.NormalizedPoint
import com.cohavora.core.model.WhiteboardStrokeUi
import com.cohavora.core.model.WhiteboardTool
import com.cohavora.kernel.ProtocolNative
import org.json.JSONArray
import org.json.JSONObject

/**
 * DataChannel packet codec for screen-sharing overlay annotations (topic = "cohavora.annotation.v1").
 */
object AnnotationPacketCodec {
    const val TOPIC = "cohavora.annotation.v1"
    const val SCOPED_TOPIC = "cohavora.annotation.v2"
    private const val MAX_POINTS = 512
    internal const val MAX_PACKET_BYTES = 64 * 1024

    fun encode(msg: AnnotationSyncMessage): ByteArray {
        val stroke = msg.stroke
        val pts = stroke?.points?.take(MAX_POINTS).orEmpty()
        val flatPts = FloatArray(pts.size * 2)
        for (i in pts.indices) {
            flatPts[i * 2] = pts[i].x
            flatPts[i * 2 + 1] = pts[i].y
        }
        val actionInt = when (msg.action) {
            AnnotationSyncAction.Add -> 0
            AnnotationSyncAction.Undo -> 1
            AnnotationSyncAction.Clear -> 2
            AnnotationSyncAction.Laser -> 4
        }
        val scoped = msg.revision > 0L && msg.shareOwner.isNotBlank() && msg.shareTrackSid.isNotBlank()
        val json = ProtocolNative.annotationEncodeJson(
            actionInt,
            msg.shareOwner,
            msg.shareTrackSid,
            msg.revision,
            msg.inVideo,
            scoped,
            msg.senderIdentity,
            stroke != null,
            stroke?.id.orEmpty(),
            stroke?.tool?.ordinal ?: WhiteboardTool.Pen.ordinal,
            stroke?.colorArgb ?: 0xFFE11D48L,
            stroke?.strokeWidthDp?.toDouble() ?: 3.5,
            flatPts,
            stroke?.start != null,
            stroke?.start?.x ?: 0f,
            stroke?.start?.y ?: 0f,
            stroke?.end != null,
            stroke?.end?.x ?: 0f,
            stroke?.end?.y ?: 0f,
            stroke?.text.orEmpty(),
            msg.laserPoint != null,
            msg.laserPoint?.x ?: 0f,
            msg.laserPoint?.y ?: 0f
        ) ?: ""
        return json.toByteArray(Charsets.UTF_8)
    }

    fun decode(senderIdentity: String, payload: ByteArray, scoped: Boolean = false): AnnotationSyncMessage? {
        if (senderIdentity.isBlank() || payload.isEmpty() || payload.size > MAX_PACKET_BYTES) return null
        val json = ProtocolNative.annotationDecodeJson(senderIdentity, payload, scoped) ?: return null
        val root = runCatching { JSONObject(json) }.getOrNull() ?: return null
        val action = when (root.optInt("action", -1)) {
            0 -> AnnotationSyncAction.Add
            1 -> AnnotationSyncAction.Undo
            2 -> AnnotationSyncAction.Clear
            4 -> AnnotationSyncAction.Laser
            else -> return null
        }
        val owner = root.optString("shareOwner", "")
        val track = root.optString("shareTrackSid", "")
        val revision = root.optLong("revision", 0L)
        val inVideo = root.optBoolean("inVideo", false)

        val stroke = if (root.optBoolean("hasStroke", false)) {
            root.optJSONObject("stroke")?.let { sObj ->
                val id = sObj.optString("id", "").ifBlank { return null }
                val toolIdx = sObj.optInt("tool", 0)
                val tool = WhiteboardTool.entries.getOrElse(toolIdx) { WhiteboardTool.Pen }
                val color = sObj.optLong("colorArgb", 0xFFE11D48L)
                val width = sObj.optDouble("width", 3.5).toFloat().coerceIn(1f, 32f)
                val ptsArr = sObj.optJSONArray("points")
                val points = if (ptsArr != null) {
                    val list = ArrayList<NormalizedPoint>(ptsArr.length())
                    for (i in 0 until ptsArr.length()) {
                        parsePointPair(ptsArr.optJSONArray(i))?.let { list.add(it) }
                    }
                    list
                } else {
                    emptyList()
                }
                val start = if (sObj.optBoolean("hasStart", false)) parsePointPair(sObj.optJSONArray("start")) else null
                val end = if (sObj.optBoolean("hasEnd", false)) parsePointPair(sObj.optJSONArray("end")) else null
                val text = sObj.optString("text", "").takeIf { it.isNotEmpty() }
                WhiteboardStrokeUi(
                    id = id,
                    tool = tool,
                    colorArgb = color,
                    strokeWidthDp = width,
                    points = points,
                    start = start,
                    end = end,
                    text = text
                )
            }
        } else {
            null
        }
        val laserPoint = if (root.optBoolean("hasLaser", false)) {
            parsePointPair(root.optJSONArray("laser"))
        } else {
            null
        }
        if (action == AnnotationSyncAction.Add && stroke == null) return null

        return AnnotationSyncMessage(
            action = action,
            senderIdentity = senderIdentity,
            stroke = stroke,
            laserPoint = laserPoint,
            shareOwner = owner,
            shareTrackSid = track,
            revision = revision,
            inVideo = inVideo
        )
    }

    private fun parsePointPair(arr: JSONArray?): NormalizedPoint? {
        if (arr == null || arr.length() < 2) return null
        val x = arr.optDouble(0, Double.NaN).toFloat()
        val y = arr.optDouble(1, Double.NaN).toFloat()
        if (!x.isFinite() || !y.isFinite() || x !in 0f..1f || y !in 0f..1f) return null
        return NormalizedPoint(x, y)
    }
}
