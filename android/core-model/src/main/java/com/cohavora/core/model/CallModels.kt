// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

enum class CallMode(val wire: String) {
    Direct("direct"),
    MeetingInvite("meeting_invite");

    companion object {
        fun fromWire(value: String?): CallMode =
            if (value?.trim()?.lowercase() == MeetingInvite.wire) MeetingInvite else Direct
    }
}

enum class CallMediaType(val wire: String) {
    Audio("audio"),
    Video("video");

    companion object {
        fun fromWire(value: String?): CallMediaType =
            if (value?.trim()?.lowercase() == Audio.wire) Audio else Video
    }
}

enum class CallSessionState(val wire: String) {
    Ringing("ringing"),
    Accepted("accepted"),
    Rejected("rejected"),
    Busy("busy"),
    Cancelled("cancelled"),
    Timeout("timeout");

    companion object {
        fun fromWire(value: String?): CallSessionState =
            entries.firstOrNull { it.wire == value?.trim()?.lowercase() } ?: Ringing
    }
}

data class CallSessionUi(
    val callId: String,
    val mode: CallMode = CallMode.Direct,
    val mediaType: CallMediaType = CallMediaType.Video,
    val callerUserId: String = "",
    val callerNickname: String = "",
    val calleeUserId: String = "",
    val calleeNickname: String = "",
    val meetingId: String = "",
    val meetingTitle: String = "",
    val participantCount: Int = 0,
    val e2eeRequired: Boolean? = null,
    val state: CallSessionState = CallSessionState.Ringing,
    val createdAtMs: Long = 0L,
    val expiresAtMs: Long = 0L,
    val keyOffer: String = "",
    val keyRoomSid: String = "",
)

data class InviteKeySignal(val step: String, val message: String, val proof: String)

data class CallAcceptedPayload(
    val session: CallSessionUi,
    val liveKit: LiveKitAuthCredentials? = null
)
