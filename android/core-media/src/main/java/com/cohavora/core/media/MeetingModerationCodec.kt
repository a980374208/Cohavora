// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import java.io.ByteArrayOutputStream

/**
 * Minimal protobuf codec wire-compatible with `NotifyMeetingData.StreamOperateData` in `protos/openmeeting_meeting.proto`
 * (used for bidirectional host all-participant/individual audio/video stream control between Windows and Android).
 */
internal object MeetingModerationCodec {
    private const val MAX_PAYLOAD_BYTES = 16384
    private const val MAX_TARGETS = 200

    data class StreamOperateEvent(
        val operatorUserId: String,
        val cameraOnEntry: Boolean? = null,
        val microphoneOnEntry: Boolean? = null,
    )

    fun encodeStreamOperate(
        operatorUserId: String,
        targetUserIds: List<String>,
        cameraOnEntry: Boolean? = null,
        microphoneOnEntry: Boolean? = null,
    ): ByteArray {
        val targets = targetUserIds.map { it.trim() }.filter { it.isNotEmpty() }.distinct().take(MAX_TARGETS)
        require(targets.isNotEmpty() && (cameraOnEntry != null || microphoneOnEntry != null))
        val streamOp = ByteArrayOutputStream()
        for (uid in targets) {
            val op = ByteArrayOutputStream()
            writeString(op, 1, uid)
            if (cameraOnEntry != null) writeBool(op, 2, cameraOnEntry)
            if (microphoneOnEntry != null) writeBool(op, 3, microphoneOnEntry)
            writeBytes(streamOp, 1, op.toByteArray())
        }
        val notify = ByteArrayOutputStream()
        if (operatorUserId.isNotBlank()) writeString(notify, 1, operatorUserId.trim())
        writeBytes(notify, 2, streamOp.toByteArray())
        return notify.toByteArray()
    }

    fun decodeStreamOperateForLocal(payload: ByteArray, localUserId: String): StreamOperateEvent? {
        val me = localUserId.trim()
        if (me.isEmpty() || payload.isEmpty() || payload.size > MAX_PAYLOAD_BYTES) return null
        val reader = Reader(payload, 0, payload.size)
        var operatorId = ""
        var streamOpRange: Pair<Int, Int>? = null
        while (reader.hasRemaining()) {
            val tag = reader.readVarint() ?: return null
            val field = (tag ushr 3).toInt()
            val wire = (tag and 7L).toInt()
            if (field == 1 && wire == 2) {
                operatorId = reader.readString() ?: return null
            } else if (field == 2 && wire == 2) {
                streamOpRange = reader.readLengthDelimitedRange() ?: return null
            } else if (!reader.skip(wire)) {
                return null
            }
        }
        val (sStart, sEnd) = streamOpRange ?: return null
        val sReader = Reader(payload, sStart, sEnd)
        var matchedCam: Boolean? = null
        var matchedMic: Boolean? = null
        var matched = false
        while (sReader.hasRemaining()) {
            val tag = sReader.readVarint() ?: return null
            val field = (tag ushr 3).toInt()
            val wire = (tag and 7L).toInt()
            if (field == 1 && wire == 2) {
                val (oStart, oEnd) = sReader.readLengthDelimitedRange() ?: return null
                val oReader = Reader(payload, oStart, oEnd)
                var uid = ""
                var cam: Boolean? = null
                var mic: Boolean? = null
                while (oReader.hasRemaining()) {
                    val oTag = oReader.readVarint() ?: return null
                    val oField = (oTag ushr 3).toInt()
                    val oWire = (oTag and 7L).toInt()
                    when {
                        oField == 1 && oWire == 2 -> uid = oReader.readString() ?: return null
                        oField == 2 && oWire == 0 -> cam = (oReader.readVarint() ?: return null) != 0L
                        oField == 3 && oWire == 0 -> mic = (oReader.readVarint() ?: return null) != 0L
                        !oReader.skip(oWire) -> return null
                    }
                }
                if (uid == me && (cam != null || mic != null)) {
                    matched = true
                    if (cam != null) matchedCam = cam
                    if (mic != null) matchedMic = mic
                }
            } else if (!sReader.skip(wire)) {
                return null
            }
        }
        return if (matched) StreamOperateEvent(operatorId, matchedCam, matchedMic) else null
    }

    private fun writeTag(out: ByteArrayOutputStream, field: Int, wire: Int) =
        writeVarint(out, ((field shl 3) or wire).toLong())

    private fun writeVarint(out: ByteArrayOutputStream, value: Long) {
        var v = value
        while (true) {
            if ((v and 0x7FL.inv()) == 0L) {
                out.write(v.toInt())
                return
            }
            out.write(((v and 0x7FL) or 0x80L).toInt())
            v = v ushr 7
        }
    }

    private fun writeBool(out: ByteArrayOutputStream, field: Int, value: Boolean) {
        writeTag(out, field, 0)
        out.write(if (value) 1 else 0)
    }

    private fun writeString(out: ByteArrayOutputStream, field: Int, value: String) =
        writeBytes(out, field, value.toByteArray(Charsets.UTF_8))

    private fun writeBytes(out: ByteArrayOutputStream, field: Int, bytes: ByteArray) {
        writeTag(out, field, 2)
        writeVarint(out, bytes.size.toLong())
        out.write(bytes)
    }

    private class Reader(private val data: ByteArray, start: Int, private val end: Int) {
        private var pos = start

        fun hasRemaining(): Boolean = pos < end

        fun readVarint(): Long? {
            var result = 0L
            var shift = 0
            while (shift < 64 && pos < end) {
                val b = data[pos++].toInt() and 0xFF
                result = result or ((b and 0x7F).toLong() shl shift)
                if ((b and 0x80) == 0) return result
                shift += 7
            }
            return null
        }

        fun readLengthDelimitedRange(): Pair<Int, Int>? {
            val len = readVarint() ?: return null
            if (len < 0 || len > (end - pos).toLong()) return null
            val start = pos
            pos += len.toInt()
            return start to pos
        }

        fun readString(): String? {
            val (s, e) = readLengthDelimitedRange() ?: return null
            return String(data, s, e - s, Charsets.UTF_8)
        }

        fun skip(wire: Int): Boolean = when (wire) {
            0 -> readVarint() != null
            1 -> if (pos + 8 <= end) { pos += 8; true } else false
            2 -> readLengthDelimitedRange() != null
            5 -> if (pos + 4 <= end) { pos += 4; true } else false
            else -> false
        }
    }
}
