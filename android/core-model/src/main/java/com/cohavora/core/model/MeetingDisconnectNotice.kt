// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

/**
 * User-facing prompt displayed after the local participant is disconnected from a meeting
 * by remote termination or unexpected network interruption.
 */
data class MeetingEndedNotice(
    val title: String,
    val message: String
)

/**
 * Converts raw LiveKit disconnect reason strings emitted by native/room callbacks into
 * localized user dialogs while keeping low-level diagnostics unchanged.
 */
object MeetingDisconnectNoticeFormatter {

    fun fromDisconnectReason(reason: String?): MeetingEndedNotice? {
        val normalized = reason
            ?.trim()
            ?.uppercase()
            ?.replace('-', '_')
            ?.replace(' ', '_')
            .orEmpty()
        if (normalized.isEmpty()) return null

        return when (normalized) {
            "USER_LEAVE", "CLIENT_INITIATED" -> null
            "ROOM_DELETED" -> MeetingEndedNotice(
                title = AppStrings.get(S.model_disconnect_meeting_ended_title),
                message = AppStrings.get(S.model_disconnect_room_deleted_msg)
            )
            "ROOM_CLOSED" -> MeetingEndedNotice(
                title = AppStrings.get(S.model_disconnect_meeting_ended_title),
                message = AppStrings.get(S.model_disconnect_room_closed_msg)
            )
            "PARTICIPANT_REMOVED", "REMOVED_BY_HOST" -> MeetingEndedNotice(
                title = AppStrings.get(S.model_disconnect_removed_title),
                message = AppStrings.get(S.model_disconnect_removed_msg)
            )
            "DUPLICATE_IDENTITY" -> MeetingEndedNotice(
                title = AppStrings.get(S.model_disconnect_duplicate_title),
                message = AppStrings.get(S.model_disconnect_duplicate_msg)
            )
            "SERVER_SHUTDOWN" -> MeetingEndedNotice(
                title = AppStrings.get(S.model_disconnect_server_shutdown_title),
                message = AppStrings.get(S.model_disconnect_server_shutdown_msg)
            )
            "NETWORK_ERROR", "SIGNAL_CLOSE", "CONNECTION_TIMEOUT", "MEDIA_FAILURE" -> MeetingEndedNotice(
                title = AppStrings.get(S.model_disconnect_network_title),
                message = AppStrings.get(S.model_disconnect_network_msg)
            )
            else -> MeetingEndedNotice(
                title = AppStrings.get(S.model_disconnect_fallback_title),
                message = AppStrings.get(S.model_disconnect_fallback_msg)
            )
        }
    }
}
