// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.kernel.ProtocolNative
import org.json.JSONObject

/**
 * Minimal protobuf codec wire-compatible with `NotifyMeetingData.StreamOperateData` in `protos/openmeeting_meeting.proto`
 * (used for bidirectional host all-participant/individual audio/video stream control between Windows and Android).
 */
internal object MeetingModerationCodec {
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
        return ProtocolNative.moderationEncodeStreamOperate(
            operatorUserId,
            targets.toTypedArray(),
            cameraOnEntry != null,
            cameraOnEntry == true,
            microphoneOnEntry != null,
            microphoneOnEntry == true
        ) ?: throw IllegalArgumentException("Failed to encode StreamOperate payload")
    }

    fun decodeStreamOperateForLocal(payload: ByteArray, localUserId: String): StreamOperateEvent? {
        if (localUserId.isBlank() || payload.isEmpty()) return null
        val json = ProtocolNative.moderationDecodeStreamOperateLocalJson(payload, localUserId) ?: return null
        val obj = runCatching { JSONObject(json) }.getOrNull() ?: return null
        return StreamOperateEvent(
            operatorUserId = obj.optString("operatorUserId", ""),
            cameraOnEntry = if (obj.optBoolean("hasCameraOnEntry", false)) obj.optBoolean("cameraOnEntry", false) else null,
            microphoneOnEntry = if (obj.optBoolean("hasMicrophoneOnEntry", false)) obj.optBoolean("microphoneOnEntry", false) else null,
        )
    }
}
