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

    data class RoomAuthorityInfo(
        val valid: Boolean = false,
        val meetingId: String = "",
        val creatorUserId: String = "",
        val hostUserId: String = "",
        val effectiveHostUserId: String = "",
        val coHostUserIds: Set<String> = emptySet(),
        val canParticipantsEnableCamera: Boolean = true,
        val canParticipantsUnmuteMicrophone: Boolean = true,
        val canParticipantsShareScreen: Boolean = true,
    )

    sealed class NotifyMeetingEvent {
        data class StreamOperate(
            val event: StreamOperateEvent,
            val matchedLocal: Boolean,
        ) : NotifyMeetingEvent()

        data class MeetingHost(
            val operatorUserId: String,
            val operatorNickname: String,
            val userId: String,
            val hostType: String,
        ) : NotifyMeetingEvent()

        data class KickOff(
            val operatorUserId: String,
            val userId: String,
            val nickname: String,
            val reasonCode: Int,
            val reason: String,
        ) : NotifyMeetingEvent()
    }

    fun parseRoomAuthority(rawMetadataJson: String?): RoomAuthorityInfo {
        val raw = rawMetadataJson?.trim().orEmpty()
        if (raw.isEmpty()) return RoomAuthorityInfo()
        val json = ProtocolNative.moderationParseRoomAuthorityJson(raw) ?: return RoomAuthorityInfo()
        val obj = runCatching { JSONObject(json) }.getOrNull() ?: return RoomAuthorityInfo()
        val cohosts = LinkedHashSet<String>()
        val arr = obj.optJSONArray("coHostUserIds")
        if (arr != null) {
            for (i in 0 until arr.length()) {
                val cid = arr.optString(i, "").trim()
                if (cid.isNotEmpty()) cohosts.add(cid)
            }
        }
        return RoomAuthorityInfo(
            valid = obj.optBoolean("valid", false),
            meetingId = obj.optString("meetingId", "").trim(),
            creatorUserId = obj.optString("creatorUserId", "").trim(),
            hostUserId = obj.optString("hostUserId", "").trim(),
            effectiveHostUserId = obj.optString("effectiveHostUserId", "").trim(),
            coHostUserIds = cohosts,
            canParticipantsEnableCamera = obj.optBoolean("canParticipantsEnableCamera", true),
            canParticipantsUnmuteMicrophone = obj.optBoolean("canParticipantsUnmuteMicrophone", true),
            canParticipantsShareScreen = obj.optBoolean("canParticipantsShareScreen", true),
        )
    }

    fun authorizeAction(
        originIsServer: Boolean,
        senderIdentity: String,
        claimedOperatorId: String,
        targetIdentity: String,
        effectiveHostId: String,
        coHostIds: Collection<String>,
        actionKind: Int,
    ): Boolean = ProtocolNative.moderationAuthorizeAction(
        originIsServer,
        senderIdentity,
        claimedOperatorId,
        targetIdentity,
        effectiveHostId,
        coHostIds.toTypedArray(),
        actionKind,
    )

    fun decodeNotifyForLocal(payload: ByteArray, localUserId: String): NotifyMeetingEvent? {
        if (payload.isEmpty()) return null
        val json = ProtocolNative.moderationDecodeNotifyJson(payload, localUserId) ?: return null
        val obj = runCatching { JSONObject(json) }.getOrNull() ?: return null
        val opUserId = obj.optString("operatorUserId", "").trim()
        return when (obj.optString("type", "")) {
            "streamOperate" -> NotifyMeetingEvent.StreamOperate(
                event = StreamOperateEvent(
                    operatorUserId = opUserId,
                    cameraOnEntry = if (obj.optBoolean("hasCameraOnEntry", false)) {
                        obj.optBoolean("cameraOnEntry", false)
                    } else null,
                    microphoneOnEntry = if (obj.optBoolean("hasMicrophoneOnEntry", false)) {
                        obj.optBoolean("microphoneOnEntry", false)
                    } else null,
                ),
                matchedLocal = obj.optBoolean("matchedLocal", false),
            )
            "meetingHost" -> NotifyMeetingEvent.MeetingHost(
                operatorUserId = opUserId,
                operatorNickname = obj.optString("operatorNickname", "").trim(),
                userId = obj.optString("userId", "").trim(),
                hostType = obj.optString("hostType", "").trim(),
            )
            "kickOff" -> NotifyMeetingEvent.KickOff(
                operatorUserId = opUserId,
                userId = obj.optString("userId", "").trim(),
                nickname = obj.optString("nickname", "").trim(),
                reasonCode = if (obj.has("reasonCode") && !obj.isNull("reasonCode")) obj.optInt("reasonCode", -1) else -1,
                reason = obj.optString("reason", ""),
            )
            else -> null
        }
    }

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
