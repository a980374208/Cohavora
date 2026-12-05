// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AnnotationSyncAction
import com.cohavora.core.model.AnnotationSyncMessage
import com.cohavora.core.model.NormalizedPoint
import com.cohavora.core.model.WhiteboardStrokeUi
import com.cohavora.core.model.WhiteboardTool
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
        val root = JSONObject().put("action", msg.action.wire)
        if (msg.revision > 0) {
            root.put("shareOwner", msg.shareOwner).put("shareTrackSid", msg.shareTrackSid)
                .put("revision", msg.revision).put("inVideo", msg.inVideo)
        }
        msg.stroke?.let { s ->
            val sObj = JSONObject()
                .put("id", s.id)
                .put("tool", s.tool.name)
                .put("color", s.colorArgb)
                .put("width", s.strokeWidthDp.toDouble())
            if (s.points.isNotEmpty()) {
                val arr = JSONArray()
                s.points.take(MAX_POINTS).forEach { pt ->
                    arr.put(JSONArray().put(pt.x.toDouble()).put(pt.y.toDouble()))
                }
                sObj.put("points", arr)
            }
            s.start?.let { st ->
                sObj.put("start", JSONArray().put(st.x.toDouble()).put(st.y.toDouble()))
            }
            s.end?.let { ed ->
                sObj.put("end", JSONArray().put(ed.x.toDouble()).put(ed.y.toDouble()))
            }
            if (!s.text.isNullOrEmpty()) {
                sObj.put("text", s.text)
            }
            root.put("stroke", sObj)
        }
        msg.laserPoint?.let { pt ->
            root.put("laser", JSONArray().put(pt.x.toDouble()).put(pt.y.toDouble()))
        }
        return root.toString().toByteArray(Charsets.UTF_8)
    }

    fun decode(senderIdentity: String, payload: ByteArray, scoped: Boolean = false): AnnotationSyncMessage? {
        if (senderIdentity.isBlank() || payload.size > MAX_PACKET_BYTES) return null
        val root = runCatching { JSONObject(payload.toString(Charsets.UTF_8)) }.getOrNull() ?: return null
        val action = AnnotationSyncAction.fromWire(root.optString("action")) ?: return null
        val owner = root.opt("shareOwner") as? String ?: ""
        val track = root.opt("shareTrackSid") as? String ?: ""
        val revision = when (val value = root.opt("revision")) {
            is Int -> value.toLong()
            is Long -> value
            else -> 0L
        }
        val inVideo = root.opt("inVideo") as? Boolean ?: false
        if (scoped && (owner.isBlank() || owner.length > 128 || track.isBlank() ||
                track.length > 128 || revision <= 0 || (inVideo && senderIdentity != owner))) return null

        val stroke = root.optJSONObject("stroke")?.let { sObj ->
            val id = sObj.optString("id").ifBlank { return@let null }
            val toolName = sObj.optString("tool")
            val tool = WhiteboardTool.entries.firstOrNull { it.name == toolName } ?: WhiteboardTool.Pen
            val color = sObj.optLong("color", 0xFFE11D48L)
            val width = sObj.optDouble("width", 3.5).toFloat().coerceIn(1f, 32f)

            val ptsArr = sObj.optJSONArray("points")
            if (ptsArr != null && ptsArr.length() > MAX_POINTS) return null
            val points = if (ptsArr != null) {
                val list = ArrayList<NormalizedPoint>(ptsArr.length())
                for (i in 0 until ptsArr.length()) list.add(parsePointPair(ptsArr.optJSONArray(i)) ?: return null)
                list
            } else {
                emptyList()
            }

            val start = parsePointPair(sObj.optJSONArray("start"))
            val end = parsePointPair(sObj.optJSONArray("end"))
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

        val laserPoint = parsePointPair(root.optJSONArray("laser"))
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
        val x = arr.opt(0) as? Number ?: return null
        val y = arr.opt(1) as? Number ?: return null
        val nx = x.toFloat()
        val ny = y.toFloat()
        if (nx !in 0f..1f || ny !in 0f..1f) return null
        return NormalizedPoint(nx, ny)
    }
}
