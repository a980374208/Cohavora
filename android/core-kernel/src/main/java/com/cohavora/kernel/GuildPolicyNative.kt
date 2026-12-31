// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel

/**
 * Pure C++ guild policy, workspace mode, voice mute/deafen, participant gain,
 * DND schedule, and event-stream classification JNI bridge (`src/kernel_jni/guild_policy_jni.cpp`).
 */
object GuildPolicyNative {
    init {
        CohavoraKernelBridge.nativeAbiTag()
    }

    const val WORKSPACE_MODE_MEETING: Int = 0
    const val WORKSPACE_MODE_CHANNEL: Int = 1

    const val VOICE_BIT_SELF_MUTED: Int = 1 shl 0
    const val VOICE_BIT_SELF_DEAFENED: Int = 1 shl 1
    const val VOICE_BIT_PRE_DEAFEN_MUTED: Int = 1 shl 2

    const val EVENT_FRAME_UNKNOWN: Int = 0
    const val EVENT_FRAME_HELLO_OK: Int = 1
    const val EVENT_FRAME_PONG: Int = 2
    const val EVENT_FRAME_SESSION_KICKED: Int = 3
    const val EVENT_FRAME_CONTACT_RELATION_UPDATED: Int = 4
    const val EVENT_FRAME_CONTACT_REQUEST_RECEIVED: Int = 5
    const val EVENT_FRAME_CONTACT_REQUEST_HANDLED: Int = 6
    const val EVENT_FRAME_ORG_TREE_UPDATED: Int = 7
    const val EVENT_FRAME_MEETING_INVITED: Int = 8
    const val EVENT_FRAME_PRESENCE_CHANGED_BATCH: Int = 9
    const val EVENT_FRAME_CALL_INCOMING: Int = 10
    const val EVENT_FRAME_CALL_ACCEPTED: Int = 11
    const val EVENT_FRAME_CALL_REJECTED: Int = 12
    const val EVENT_FRAME_CALL_CANCELLED: Int = 13
    const val EVENT_FRAME_CALL_TIMEOUT: Int = 14
    const val EVENT_FRAME_SESSION_DEVICES_CHANGED: Int = 15
    const val EVENT_FRAME_CALL_HANDLED_ELSEWHERE: Int = 16
    const val EVENT_FRAME_GUILD_JOINED: Int = 17
    const val EVENT_FRAME_GUILD_LEFT: Int = 18
    const val EVENT_FRAME_GUILD_STRUCTURE_UPDATED: Int = 19
    const val EVENT_FRAME_GUILD_MEMBER_ROLE_UPDATED: Int = 20
    const val EVENT_FRAME_GUILD_VOICE_STATE_UPDATED: Int = 21
    const val EVENT_FRAME_CHANNEL_MESSAGE_CREATED: Int = 22
    const val EVENT_FRAME_CHANNEL_MESSAGE_UPDATED: Int = 23
    const val EVENT_FRAME_CHANNEL_MESSAGE_DELETED: Int = 24
    const val EVENT_FRAME_DM_MESSAGE_CREATED: Int = 25

    @JvmStatic
    external fun workspaceModeFromString(raw: String): Int

    @JvmStatic
    external fun workspaceModeToString(mode: Int): String

    @JvmStatic
    external fun needsWorkspaceModeRestart(activeMode: Int, configuredMode: Int): Boolean

    @JvmStatic
    external fun buildGuildTemplatesCatalogJson(langCode: String): String

    @JvmStatic
    external fun buildGuildWatchFrameJson(guildIds: Array<String>): String

    @JvmStatic
    external fun planMessageHistoryJson(requestJson: String): String

    @JvmStatic
    external fun toggleVoiceMicMute(
        selfMuted: Boolean,
        selfDeafened: Boolean,
        preDeafenMuted: Boolean
    ): Int

    @JvmStatic
    external fun toggleVoiceMicMuteJson(
        selfMuted: Boolean,
        selfDeafened: Boolean,
        preDeafenMuted: Boolean
    ): String

    @JvmStatic
    external fun toggleVoiceDeafen(
        selfMuted: Boolean,
        selfDeafened: Boolean,
        preDeafenMuted: Boolean
    ): Int

    @JvmStatic
    external fun toggleVoiceDeafenJson(
        selfMuted: Boolean,
        selfDeafened: Boolean,
        preDeafenMuted: Boolean
    ): String

    @JvmStatic
    external fun clampParticipantVolumePercent(volumePercent: Int): Int

    @JvmStatic
    external fun participantVolumeToLinearGain(volumePercent: Int): Float

    @JvmStatic
    external fun linearGainToParticipantVolumePercent(gain: Float): Int

    @JvmStatic
    external fun applyParticipantGainPcm16(
        pcm: ShortArray,
        sampleCount: Int,
        volumePercent: Int,
        locallyMuted: Boolean
    ): Boolean

    @JvmStatic
    external fun isSupportedDndDuration(durationMinutes: Int): Boolean

    @JvmStatic
    external fun computeDndMuteUntilMs(durationMinutes: Int, nowMs: Long): Long

    @JvmStatic
    external fun isDndMutedAt(muteUntilMs: Long, nowMs: Long): Boolean

    @JvmStatic
    external fun classifyEventStreamFrameType(typeName: String): Int
}
