// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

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

data class AppSettingsState(
    val appearanceMode: AppearanceMode = AppearanceMode.Obsidian,
    val appLanguage: AppLanguage = AppLanguage.System,
    val autoMicOnJoin: Boolean = false,
    val autoCamOnJoin: Boolean = true,
    val keepScreenOn: Boolean = true,
    val camMirror: Boolean = true,
    val preferFrontCamera: Boolean = true,
    val videoSpecLabel: String = "1080p 30fps",
    val codecPreference: VideoCodecPreference = VideoCodecPreference.H264Hardware,
    val audioRoute: AudioRoute = AudioRoute.SystemDefault,
    val e2eeDefault: Boolean = false,
    val sharePrivacyShield: Boolean = true,
    val shareQualityMode: ShareQualityMode = ShareQualityMode.Smooth,
    val shareSystemAudioDefault: Boolean = true,
    val shareCallProtection: Boolean = true,
    val shareFloatingBar: Boolean = true,
    val skipSharePreSheet: Boolean = false,
    val copilotAutoCaptions: Boolean = true,
    val copilotTranslate: Boolean = false,
    val copilotAutoMinutes: Boolean = true,
    val aiAssistantEndpoint: String = "",
    val aiAssistantModel: String = "",
    val aiAssistantAllowActions: Boolean = false,
    val aiAssistantAllowDirectory: Boolean = false
)
