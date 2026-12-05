// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.storage

import android.content.Context
import android.content.SharedPreferences
import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppSettingsState
import com.cohavora.core.model.AppearanceMode
import com.cohavora.core.model.AudioRoute
import com.cohavora.core.model.ShareQualityMode
import com.cohavora.core.model.VideoCodecPreference
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update

/**
 * Client preferences and appearance theme store (persists immediately and hot-swaps across the entire app).
 */
class AppSettingsStore internal constructor(
    private val prefs: SharedPreferences
) {
    constructor(context: Context) : this(
        context.applicationContext.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
    )

    private val mutableState = MutableStateFlow(loadInitial())
    val state: StateFlow<AppSettingsState> = mutableState.asStateFlow()

    private fun loadInitial(): AppSettingsState {
        val storedSchemaVersion = prefs.getInt(KEY_PREFS_SCHEMA_VERSION, 1)
        if (storedSchemaVersion < CURRENT_SCHEMA_VERSION) {
            val editor = prefs.edit()
            if (storedSchemaVersion < 2) {
                editor.putBoolean(KEY_E2EE_DEFAULT, false)
            }
            if (storedSchemaVersion < 3) {
                editor.putString(KEY_AUDIO_ROUTE, AudioRoute.SystemDefault.name)
            }
            editor.putInt(KEY_PREFS_SCHEMA_VERSION, CURRENT_SCHEMA_VERSION)
            editor.apply()
        }
        return AppSettingsState(
            appearanceMode = AppearanceMode.fromKey(prefs.getString(KEY_APPEARANCE, AppearanceMode.Obsidian.key)),
            appLanguage = AppLanguage.fromId(prefs.getString(KEY_APP_LANGUAGE, AppLanguage.System.id)),
            autoMicOnJoin = prefs.getBoolean("auto_mic", false),
            autoCamOnJoin = prefs.getBoolean("auto_cam", true),
            keepScreenOn = prefs.getBoolean("keep_screen_on", true),
            camMirror = prefs.getBoolean("cam_mirror", true),
            preferFrontCamera = prefs.getBoolean(KEY_PREFER_FRONT_CAMERA, true),
            codecPreference = VideoCodecPreference.entries.firstOrNull {
                it.name == prefs.getString(KEY_CODEC_PREF, VideoCodecPreference.H264Hardware.name)
            } ?: VideoCodecPreference.H264Hardware,
            audioRoute = AudioRoute.entries.firstOrNull {
                it.name == prefs.getString(KEY_AUDIO_ROUTE, AudioRoute.SystemDefault.name)
            } ?: AudioRoute.SystemDefault,
            e2eeDefault = prefs.getBoolean(KEY_E2EE_DEFAULT, false),
            sharePrivacyShield = prefs.getBoolean("share_privacy_shield", true),
            shareQualityMode = ShareQualityMode.entries.firstOrNull {
                it.name == prefs.getString(KEY_SHARE_QUALITY_MODE, ShareQualityMode.Smooth.name)
            } ?: ShareQualityMode.Smooth,
            shareSystemAudioDefault = prefs.getBoolean(KEY_SHARE_SYSTEM_AUDIO_DEFAULT, true),
            shareCallProtection = prefs.getBoolean(KEY_SHARE_CALL_PROTECTION, true),
            shareFloatingBar = prefs.getBoolean(KEY_SHARE_FLOATING_BAR, true),
            skipSharePreSheet = prefs.getBoolean(KEY_SKIP_SHARE_PRE_SHEET, false),
            copilotAutoCaptions = prefs.getBoolean("copilot_captions", true),
            copilotTranslate = prefs.getBoolean("copilot_translate", false),
            copilotAutoMinutes = prefs.getBoolean("copilot_minutes", true),
            aiAssistantEndpoint = prefs.getString(KEY_AI_ASSISTANT_ENDPOINT, "").orEmpty(),
            aiAssistantModel = prefs.getString(KEY_AI_ASSISTANT_MODEL, "").orEmpty(),
            aiAssistantAllowActions = prefs.getBoolean(KEY_AI_ASSISTANT_ALLOW_ACTIONS, false),
            aiAssistantAllowDirectory = prefs.getBoolean(KEY_AI_ASSISTANT_ALLOW_DIRECTORY, false)
        )
    }

    fun hasStoredAppLanguage(): Boolean = prefs.contains(KEY_APP_LANGUAGE)

    fun setAppLanguage(language: AppLanguage) {
        synchronized(this) {
            prefs.edit().putString(KEY_APP_LANGUAGE, language.id).apply()
            mutableState.update { it.copy(appLanguage = language) }
        }
    }

    fun setAppearanceMode(mode: AppearanceMode) {
        synchronized(this) {
            prefs.edit().putString(KEY_APPEARANCE, mode.key).apply()
            mutableState.update { it.copy(appearanceMode = mode) }
        }
    }

    fun update(transform: (AppSettingsState) -> AppSettingsState) {
        synchronized(this) {
            mutableState.update { current ->
                val next = transform(current)
                prefs.edit()
                    .putString(KEY_APPEARANCE, next.appearanceMode.key)
                    .putString(KEY_APP_LANGUAGE, next.appLanguage.id)
                    .putBoolean("auto_mic", next.autoMicOnJoin)
                    .putBoolean("auto_cam", next.autoCamOnJoin)
                    .putBoolean("keep_screen_on", next.keepScreenOn)
                    .putBoolean("cam_mirror", next.camMirror)
                    .putBoolean(KEY_PREFER_FRONT_CAMERA, next.preferFrontCamera)
                    .putString(KEY_CODEC_PREF, next.codecPreference.name)
                    .putString(KEY_AUDIO_ROUTE, next.audioRoute.name)
                    .putBoolean(KEY_E2EE_DEFAULT, next.e2eeDefault)
                    .putBoolean("share_privacy_shield", next.sharePrivacyShield)
                    .putString(KEY_SHARE_QUALITY_MODE, next.shareQualityMode.name)
                    .putBoolean(KEY_SHARE_SYSTEM_AUDIO_DEFAULT, next.shareSystemAudioDefault)
                    .putBoolean(KEY_SHARE_CALL_PROTECTION, next.shareCallProtection)
                    .putBoolean(KEY_SHARE_FLOATING_BAR, next.shareFloatingBar)
                    .putBoolean(KEY_SKIP_SHARE_PRE_SHEET, next.skipSharePreSheet)
                    .putBoolean("copilot_captions", next.copilotAutoCaptions)
                    .putBoolean("copilot_translate", next.copilotTranslate)
                    .putBoolean("copilot_minutes", next.copilotAutoMinutes)
                    .putString(KEY_AI_ASSISTANT_ENDPOINT, next.aiAssistantEndpoint)
                    .putString(KEY_AI_ASSISTANT_MODEL, next.aiAssistantModel)
                    .putBoolean(KEY_AI_ASSISTANT_ALLOW_ACTIONS, next.aiAssistantAllowActions)
                    .putBoolean(KEY_AI_ASSISTANT_ALLOW_DIRECTORY, next.aiAssistantAllowDirectory)
                    .putInt(KEY_PREFS_SCHEMA_VERSION, CURRENT_SCHEMA_VERSION)
                    .apply()
                next
            }
        }
    }

    fun setPreferFrontCamera(front: Boolean) {
        update { it.copy(preferFrontCamera = front) }
    }

    fun setShareQualityMode(mode: ShareQualityMode) {
        update { it.copy(shareQualityMode = mode) }
    }

    fun setSharePrivacyShield(enabled: Boolean) {
        update { it.copy(sharePrivacyShield = enabled) }
    }

    fun setShareSystemAudioDefault(enabled: Boolean) {
        update { it.copy(shareSystemAudioDefault = enabled) }
    }

    fun setShareCallProtection(enabled: Boolean) {
        update { it.copy(shareCallProtection = enabled) }
    }

    fun setShareFloatingBar(enabled: Boolean) {
        update { it.copy(shareFloatingBar = enabled) }
    }

    fun setSkipSharePreSheet(skip: Boolean) {
        update { it.copy(skipSharePreSheet = skip) }
    }

    fun setCodecPreference(pref: VideoCodecPreference) {
        update { it.copy(codecPreference = pref) }
    }

    fun setAudioRoute(route: AudioRoute) {
        update { it.copy(audioRoute = route) }
    }

    fun cycleCodecPreference() {
        val all = VideoCodecPreference.entries
        update { it.copy(codecPreference = all[(all.indexOf(it.codecPreference) + 1) % all.size]) }
    }

    fun cycleAudioRoute() {
        val all = AudioRoute.entries
        update { it.copy(audioRoute = all[(all.indexOf(it.audioRoute) + 1) % all.size]) }
    }

    private companion object {
        const val PREFS_NAME = "cohavora_app_settings"
        const val KEY_APPEARANCE = "appearance_mode"
        const val KEY_APP_LANGUAGE = "ui_language"
        const val KEY_PREFER_FRONT_CAMERA = "prefer_front_camera"
        const val KEY_CODEC_PREF = "codec_pref"
        const val KEY_AUDIO_ROUTE = "audio_route"
        const val KEY_E2EE_DEFAULT = "e2ee_default"
        const val KEY_SHARE_QUALITY_MODE = "share_quality_mode"
        const val KEY_SHARE_SYSTEM_AUDIO_DEFAULT = "share_system_audio_default"
        const val KEY_SHARE_CALL_PROTECTION = "share_call_protection"
        const val KEY_SHARE_FLOATING_BAR = "share_floating_bar"
        const val KEY_SKIP_SHARE_PRE_SHEET = "skip_share_pre_sheet"
        const val KEY_AI_ASSISTANT_ENDPOINT = "ai_assistant_endpoint"
        const val KEY_AI_ASSISTANT_MODEL = "ai_assistant_model"
        const val KEY_AI_ASSISTANT_ALLOW_ACTIONS = "ai_assistant_allow_actions"
        const val KEY_AI_ASSISTANT_ALLOW_DIRECTORY = "ai_assistant_allow_directory"
        const val KEY_PREFS_SCHEMA_VERSION = "prefs_schema_version"
        const val CURRENT_SCHEMA_VERSION = 3
    }
}
