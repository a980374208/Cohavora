// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

import com.cohavora.kernel.ProtocolNative
import org.json.JSONObject

/**
 * User-facing prompt displayed after the local participant is disconnected from a meeting
 * by remote termination or unexpected network interruption.
 */
data class MeetingEndedNotice(
    val title: String,
    val message: String
)

/**
 * Thin fail-fast bridge over shared C++ core `cohavora::moderation::ClassifyRoomDisconnect`
 * (`ProtocolNative.moderationClassifyDisconnectJson`), mapping structured C++ classification
 * results into localized Android user dialogs.
 */
object MeetingDisconnectNoticeFormatter {

    private data class NativeDisconnectClassification(
        val kind: String,
        val reasonCode: String,
        val shouldNotifyUser: Boolean,
        val shouldSendBestEffortLeave: Boolean,
    )

    private fun classifyNative(rawReasonCode: Int, rawMessage: String?): NativeDisconnectClassification? {
        val rawJson = ProtocolNative.moderationClassifyDisconnectJson(rawReasonCode, rawMessage.orEmpty())
            ?: return null
        val obj = JSONObject(rawJson)
        return NativeDisconnectClassification(
            kind = obj.optString("kind", "unknown"),
            reasonCode = obj.optString("reasonCode", "UNKNOWN"),
            shouldNotifyUser = obj.optBoolean("shouldNotifyUser", true),
            shouldSendBestEffortLeave = obj.optBoolean("shouldSendBestEffortLeave", true),
        )
    }

    fun shouldSendBestEffortLeave(rawReasonCode: Int, rawMessage: String?): Boolean {
        if (rawReasonCode == 0 && rawMessage.isNullOrBlank()) return true
        return classifyNative(rawReasonCode, rawMessage)?.shouldSendBestEffortLeave ?: true
    }

    fun fromDisconnectReason(reason: String?): MeetingEndedNotice? =
        fromDisconnectReason(0, reason)

    fun fromDisconnectReason(rawReasonCode: Int, rawMessage: String?): MeetingEndedNotice? {
        if (rawReasonCode == 0 && rawMessage.isNullOrBlank()) return null
        val classified = classifyNative(rawReasonCode, rawMessage) ?: return null
        if (!classified.shouldNotifyUser || classified.kind == "user_left") return null

        return when {
            classified.reasonCode == "ROOM_DELETED" ||
                classified.reasonCode == "HOST_ENDED" ||
                classified.kind == "host_ended" -> MeetingEndedNotice(
                title = AppStrings.get(S.model_disconnect_meeting_ended_title),
                message = AppStrings.get(S.model_disconnect_room_deleted_msg)
            )
            classified.reasonCode == "ROOM_CLOSED" ||
                classified.kind == "room_closed" -> MeetingEndedNotice(
                title = AppStrings.get(S.model_disconnect_meeting_ended_title),
                message = AppStrings.get(S.model_disconnect_room_closed_msg)
            )
            classified.kind == "removed_by_host" -> MeetingEndedNotice(
                title = AppStrings.get(S.model_disconnect_removed_title),
                message = AppStrings.get(S.model_disconnect_removed_msg)
            )
            classified.kind == "duplicate_identity" -> MeetingEndedNotice(
                title = AppStrings.get(S.model_disconnect_duplicate_title),
                message = AppStrings.get(S.model_disconnect_duplicate_msg)
            )
            classified.reasonCode == "SERVER_SHUTDOWN" -> MeetingEndedNotice(
                title = AppStrings.get(S.model_disconnect_server_shutdown_title),
                message = AppStrings.get(S.model_disconnect_server_shutdown_msg)
            )
            classified.kind == "network_lost" -> MeetingEndedNotice(
                title = AppStrings.get(S.model_disconnect_network_title),
                message = AppStrings.get(S.model_disconnect_network_msg)
            )
            classified.kind == "auth_revoked" -> MeetingEndedNotice(
                title = AppStrings.get(S.model_disconnect_fallback_title),
                message = AppStrings.get(S.model_disconnect_fallback_msg)
            )
            else -> MeetingEndedNotice(
                title = AppStrings.get(S.model_disconnect_fallback_title),
                message = AppStrings.get(S.model_disconnect_fallback_msg)
            )
        }
    }
}
