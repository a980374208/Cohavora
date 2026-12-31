// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

import com.cohavora.kernel.GuildPolicyNative

enum class WorkspaceMode(val code: Int, val wire: String) {
    MEETING(0, "meeting"),
    CHANNEL(1, "channel");

    val titleRef: AppStringRef
        get() = when (this) {
            MEETING -> S.model_ws_mode_meeting_title
            CHANNEL -> S.model_ws_mode_channel_title
        }

    val title: String
        get() = AppStrings.get(titleRef)

    val subtitleRef: AppStringRef
        get() = when (this) {
            MEETING -> S.model_ws_mode_meeting_sub
            CHANNEL -> S.model_ws_mode_channel_sub
        }

    val subtitle: String
        get() = AppStrings.get(subtitleRef)

    companion object {
        fun fromCode(code: Int): WorkspaceMode =
            if (code == GuildPolicyNative.WORKSPACE_MODE_CHANNEL) CHANNEL else MEETING

        fun fromWire(raw: String?): WorkspaceMode =
            fromCode(GuildPolicyNative.workspaceModeFromString(raw.orEmpty()))
    }
}

enum class VoiceInputActivationMode(val wire: String) {
    VOICE_ACTIVITY("vad"),
    PUSH_TO_TALK("ptt");

    val labelRef: AppStringRef
        get() = when (this) {
            VOICE_ACTIVITY -> S.model_voice_input_vad
            PUSH_TO_TALK -> S.model_voice_input_ptt
        }

    val label: String
        get() = AppStrings.get(labelRef)

    companion object {
        fun fromWire(raw: String?): VoiceInputActivationMode =
            if (raw?.trim()?.equals("ptt", ignoreCase = true) == true) PUSH_TO_TALK else VOICE_ACTIVITY
    }
}

enum class AudioRoute {
    SystemDefault,
    Speaker,
    BluetoothSco,
    Earpiece;

    val labelRef: AppStringRef
        get() = when (this) {
            SystemDefault -> S.model_audio_route_system_default
            Speaker -> S.model_audio_route_speaker
            BluetoothSco -> S.model_audio_route_bluetooth_sco
            Earpiece -> S.model_audio_route_earpiece
        }

    val label: String
        get() = AppStrings.get(labelRef)
}

enum class CameraVideoPreset(val width: Int, val height: Int) {
    Low(640, 360),
    Medium(960, 540),
    Hd(1280, 720),
    FullHd(1920, 1080);

    val label: String get() = "${height}p"
}

enum class VideoCodecPreference {
    H264Hardware,
    HevcPowerSave,
    Av1Fallback;

    val labelRef: AppStringRef
        get() = when (this) {
            H264Hardware -> S.model_video_codec_h264_hw
            HevcPowerSave -> S.model_video_codec_hevc_power_save
            Av1Fallback -> S.model_video_codec_av1_fallback
        }

    val label: String
        get() = AppStrings.get(labelRef)
}

enum class ShareQualityMode {
    Smooth,
    Clarity;

    val labelRef: AppStringRef
        get() = when (this) {
            Smooth -> S.model_share_quality_smooth
            Clarity -> S.model_share_quality_clarity
        }

    val label: String
        get() = AppStrings.get(labelRef)
}

enum class AiVoiceInputMode {
    Auto,
    System,
    Cloud;

    val labelRef: AppStringRef
        get() = when (this) {
            Auto -> S.model_ai_voice_mode_auto
            System -> S.model_ai_voice_mode_system
            Cloud -> S.model_ai_voice_mode_cloud
        }

    val label: String
        get() = AppStrings.get(labelRef)
}

data class AppSettingsState(
    val configuredWorkspaceMode: WorkspaceMode = WorkspaceMode.MEETING,
    val channelVoiceInputMode: VoiceInputActivationMode = VoiceInputActivationMode.VOICE_ACTIVITY,
    val channelStatusOverlayEnabled: Boolean = false,
    val showChannelCameraButton: Boolean = false,
    val visualEffectMode: VisualEffectMode = VisualEffectMode.Simple,
    val backgroundIdlePowerSave: Boolean = true,
    val panelOpacityDelta: Int = 0,
    val appearanceMode: AppearanceMode = AppearanceMode.System,
    val appLanguage: AppLanguage = AppLanguage.System,
    val autoMicOnJoin: Boolean = false,
    val autoCamOnJoin: Boolean = true,
    val showNetworkHud: Boolean = true,
    val keepScreenOn: Boolean = true,
    val camMirror: Boolean = true,
    val preferFrontCamera: Boolean = true,
    val cameraVideoPreset: CameraVideoPreset = CameraVideoPreset.Hd,
    val codecPreference: VideoCodecPreference = VideoCodecPreference.H264Hardware,
    val audioRoute: AudioRoute = AudioRoute.SystemDefault,
    val e2eeDefault: Boolean = false,
    val persistEncryptedMeetingHistory: Boolean = false,
    val sharePrivacyShield: Boolean = false,
    val shareQualityMode: ShareQualityMode = ShareQualityMode.Smooth,
    val shareSystemAudioDefault: Boolean = false,
    val shareCallProtection: Boolean = false,
    val shareFloatingBar: Boolean = false,
    val skipSharePreSheet: Boolean = false,
    val shareDndProtection: Boolean = false,
    val shareStatusBarMask: Boolean = false,
    val copilotAutoCaptions: Boolean = true,
    val copilotTranslate: Boolean = false,
    val copilotAutoMinutes: Boolean = true,
    val aiAssistantEndpoint: String = "",
    val aiAssistantModel: String = "",
    val aiAssistantAllowActions: Boolean = false,
    val aiAssistantAllowDirectory: Boolean = false,
    val aiVoiceInputMode: AiVoiceInputMode = AiVoiceInputMode.Auto,
    val aiVoiceInputEndpoint: String = "",
    val aiVoiceInputModel: String = "",
    val aiProfiles: List<AiAgentProfile> = emptyList(),
    val activeAiProfileId: String = AiAgentProfile.DEFAULT_PROFILE_ID,
    val aiChatMode: AiChatMode = AiChatMode.Agent,
    val aiVadAutoSegment: Boolean = true,
    val aiVadThresholdDb: Int = DEFAULT_VAD_THRESHOLD_DB,
    val aiVadSilenceCommitMs: Int = DEFAULT_VAD_SILENCE_COMMIT_MS,
    val aiVoiceInputLanguage: String = "auto",
    val aiVoiceInputPrompt: String = "",
    val aiSpeechSourceMode: AiSpeechSourceMode = AiSpeechSourceMode.FollowChat,
    val aiSpeechProfiles: List<AiSpeechProfile> = emptyList(),
    val activeAiSpeechProfileId: String = AiSpeechProfile.DEFAULT_SPEECH_PROFILE_ID,
    val aiCaptionDisplayMode: AiCaptionDisplayMode = AiCaptionDisplayMode.Bilingual,
    val aiTranslationTargetLanguage: String = DEFAULT_TRANSLATION_TARGET_LANGUAGE,
    val aiTranslationWorkingMode: AiTranslationWorkingMode = AiTranslationWorkingMode.RoomAgentIfAvailable,
    val aiPreferRoomAgentTranslation: Boolean = true,
    val aiTranslationIncludeLocalMic: Boolean = true,
    val aiTranslationProfileId: String = "",
    val aiTranslationModelOverride: String = "",
    val aiTranslationSystemPrompt: String = "",
) {
    fun effectiveAiProfiles(): List<AiAgentProfile> {
        if (aiProfiles.isNotEmpty()) return aiProfiles
        return listOf(
            AiAgentProfile(
                id = AiAgentProfile.DEFAULT_PROFILE_ID,
                name = "",
                protocol = AiProtocolDialect.OpenAiChatSse,
                endpoint = aiAssistantEndpoint,
                model = aiAssistantModel,
            )
        )
    }

    fun activeAiProfile(): AiAgentProfile {
        val list = effectiveAiProfiles()
        return list.firstOrNull { it.id == activeAiProfileId } ?: list.first()
    }

    fun effectiveAiSpeechProfiles(): List<AiSpeechProfile> {
        if (aiSpeechProfiles.isNotEmpty()) return aiSpeechProfiles
        return listOf(
            AiSpeechProfile(
                id = AiSpeechProfile.DEFAULT_SPEECH_PROFILE_ID,
                name = "",
                endpoint = aiVoiceInputEndpoint,
                model = aiVoiceInputModel,
                language = aiVoiceInputLanguage,
                prompt = aiVoiceInputPrompt,
            )
        )
    }

    fun activeAiSpeechProfile(): AiSpeechProfile {
        val list = effectiveAiSpeechProfiles()
        return list.firstOrNull { it.id == activeAiSpeechProfileId } ?: list.first()
    }

    fun resolveSpeechProfileForRuntime(): AiSpeechProfile {
        return when (aiSpeechSourceMode) {
            AiSpeechSourceMode.FollowChat -> {
                val chat = activeAiProfile()
                val speech = activeAiSpeechProfile()
                val resolvedEndpoint = chat.endpoint.trim().ifBlank {
                    if (aiSpeechProfiles.isEmpty()) aiVoiceInputEndpoint.trim() else ""
                }
                AiSpeechProfile(
                    id = chat.id,
                    name = chat.name,
                    endpoint = resolvedEndpoint,
                    model = speech.model,
                    language = speech.language,
                    prompt = speech.prompt,
                    keyStoragePolicy = chat.keyStoragePolicy,
                    customHeaders = chat.customHeaders,
                    connectTimeoutMs = chat.connectTimeoutMs,
                    idleTimeoutMs = speech.idleTimeoutMs,
                )
            }
            AiSpeechSourceMode.CustomProfile -> activeAiSpeechProfile()
        }
    }

    fun resolveTranslationProfile(): AiAgentProfile {
        val targetId = aiTranslationProfileId.trim()
        if (targetId.isEmpty()) return activeAiProfile()
        return effectiveAiProfiles().firstOrNull { it.id == targetId } ?: activeAiProfile()
    }

    companion object {
        const val DEFAULT_VAD_THRESHOLD_DB = -42
        const val DEFAULT_VAD_SILENCE_COMMIT_MS = 600
        const val DEFAULT_TRANSLATION_TARGET_LANGUAGE = "zh"
        const val BASE_PANEL_OPACITY_PERCENT = 72
        const val MIN_PANEL_OPACITY_PERCENT = 40
        const val MAX_PANEL_OPACITY_PERCENT = 100
        const val MIN_PANEL_OPACITY_DELTA = MIN_PANEL_OPACITY_PERCENT - BASE_PANEL_OPACITY_PERCENT
        const val MAX_PANEL_OPACITY_DELTA = MAX_PANEL_OPACITY_PERCENT - BASE_PANEL_OPACITY_PERCENT

        fun clampPanelOpacityDelta(delta: Int): Int =
            delta.coerceIn(MIN_PANEL_OPACITY_DELTA, MAX_PANEL_OPACITY_DELTA)

        fun panelOpacityPercentFromDelta(delta: Int): Int =
            (BASE_PANEL_OPACITY_PERCENT + delta).coerceIn(MIN_PANEL_OPACITY_PERCENT, MAX_PANEL_OPACITY_PERCENT)

        fun panelOpacityDeltaFromPercent(percent: Int): Int =
            percent.coerceIn(MIN_PANEL_OPACITY_PERCENT, MAX_PANEL_OPACITY_PERCENT) - BASE_PANEL_OPACITY_PERCENT
    }
}
