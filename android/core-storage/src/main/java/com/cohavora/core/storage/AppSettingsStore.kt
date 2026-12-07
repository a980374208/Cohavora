// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.storage

import android.content.Context
import android.content.SharedPreferences
import com.cohavora.core.model.AiAgentProfile
import com.cohavora.core.model.AiCaptionDisplayMode
import com.cohavora.core.model.AiChatMode
import com.cohavora.core.model.AiKeyStoragePolicy
import com.cohavora.core.model.AiProtocolDialect
import com.cohavora.core.model.AiReasoningEffort
import com.cohavora.core.model.AiSpeechProfile
import com.cohavora.core.model.AiSpeechSourceMode
import com.cohavora.core.model.AiTranslationWorkingMode
import com.cohavora.core.model.AiVoiceInputMode
import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppSettingsState
import com.cohavora.core.model.AppearanceMode
import com.cohavora.core.model.AudioRoute
import com.cohavora.core.model.ShareQualityMode
import com.cohavora.core.model.VideoCodecPreference
import java.util.UUID
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import org.json.JSONArray
import org.json.JSONObject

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

        val legacyEndpoint = prefs.getString(KEY_AI_ASSISTANT_ENDPOINT, "").orEmpty()
        val legacyModel = prefs.getString(KEY_AI_ASSISTANT_MODEL, "").orEmpty()
        val parsedProfiles = parseProfilesJson(prefs.getString(KEY_AI_PROFILES_JSON, "").orEmpty())
        val profiles = when {
            parsedProfiles.isNotEmpty() -> parsedProfiles
            legacyEndpoint.isNotBlank() || legacyModel.isNotBlank() -> listOf(
                AiAgentProfile(
                    id = AiAgentProfile.DEFAULT_PROFILE_ID,
                    endpoint = legacyEndpoint,
                    model = legacyModel,
                )
            )
            else -> emptyList()
        }

        val rawActiveProfileId = prefs.getString(
            KEY_ACTIVE_AI_PROFILE_ID,
            AiAgentProfile.DEFAULT_PROFILE_ID
        ).orEmpty().ifBlank { AiAgentProfile.DEFAULT_PROFILE_ID }

        val resolvedActiveId: String
        val effectiveEndpoint: String
        val effectiveModel: String
        if (profiles.isNotEmpty()) {
            val active = profiles.firstOrNull { it.id == rawActiveProfileId } ?: profiles.first()
            resolvedActiveId = active.id
            effectiveEndpoint = active.endpoint
            effectiveModel = active.model
        } else {
            resolvedActiveId = AiAgentProfile.DEFAULT_PROFILE_ID
            effectiveEndpoint = legacyEndpoint
            effectiveModel = legacyModel
        }

        val legacyVoiceEndpoint = prefs.getString(KEY_AI_VOICE_INPUT_ENDPOINT, "").orEmpty()
        val legacyVoiceModel = prefs.getString(KEY_AI_VOICE_INPUT_MODEL, "").orEmpty()
        val rawVoiceLanguage = prefs.getString(KEY_AI_VOICE_INPUT_LANGUAGE, "auto")
            .orEmpty().trim().ifBlank { "auto" }
        val rawVoicePrompt = prefs.getString(KEY_AI_VOICE_INPUT_PROMPT, "").orEmpty()
        val speechSourceMode = if (prefs.contains(KEY_AI_SPEECH_SOURCE_MODE)) {
            AiSpeechSourceMode.fromWire(prefs.getString(KEY_AI_SPEECH_SOURCE_MODE, null))
        } else if (legacyVoiceEndpoint.isNotBlank()) {
            AiSpeechSourceMode.CustomProfile
        } else {
            AiSpeechSourceMode.FollowChat
        }
        val parsedSpeechProfiles = parseSpeechProfilesJson(
            prefs.getString(KEY_AI_SPEECH_PROFILES_JSON, "").orEmpty()
        )
        val speechProfiles = when {
            parsedSpeechProfiles.isNotEmpty() -> parsedSpeechProfiles
            legacyVoiceEndpoint.isNotBlank() || legacyVoiceModel.isNotBlank() -> listOf(
                AiSpeechProfile(
                    id = AiSpeechProfile.DEFAULT_SPEECH_PROFILE_ID,
                    endpoint = legacyVoiceEndpoint,
                    model = legacyVoiceModel,
                    language = rawVoiceLanguage,
                    prompt = rawVoicePrompt,
                )
            )
            else -> emptyList()
        }
        val rawActiveSpeechProfileId = prefs.getString(
            KEY_ACTIVE_AI_SPEECH_PROFILE_ID,
            AiSpeechProfile.DEFAULT_SPEECH_PROFILE_ID
        ).orEmpty().ifBlank { AiSpeechProfile.DEFAULT_SPEECH_PROFILE_ID }

        val resolvedActiveSpeechId: String
        val effectiveVoiceEndpoint: String
        val effectiveVoiceModel: String
        val effectiveVoiceLanguage: String
        val effectiveVoicePrompt: String
        if (speechProfiles.isNotEmpty()) {
            val activeSpeech = speechProfiles.firstOrNull { it.id == rawActiveSpeechProfileId }
                ?: speechProfiles.first()
            resolvedActiveSpeechId = activeSpeech.id
            effectiveVoiceEndpoint = activeSpeech.endpoint
            effectiveVoiceModel = activeSpeech.model
            effectiveVoiceLanguage = activeSpeech.language
            effectiveVoicePrompt = activeSpeech.prompt
        } else {
            resolvedActiveSpeechId = AiSpeechProfile.DEFAULT_SPEECH_PROFILE_ID
            effectiveVoiceEndpoint = legacyVoiceEndpoint
            effectiveVoiceModel = legacyVoiceModel
            effectiveVoiceLanguage = rawVoiceLanguage
            effectiveVoicePrompt = rawVoicePrompt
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
            sharePrivacyShield = prefs.getBoolean("share_privacy_shield", false),
            shareQualityMode = ShareQualityMode.entries.firstOrNull {
                it.name == prefs.getString(KEY_SHARE_QUALITY_MODE, ShareQualityMode.Smooth.name)
            } ?: ShareQualityMode.Smooth,
            shareSystemAudioDefault = prefs.getBoolean(KEY_SHARE_SYSTEM_AUDIO_DEFAULT, false),
            shareCallProtection = prefs.getBoolean(KEY_SHARE_CALL_PROTECTION, false),
            shareFloatingBar = prefs.getBoolean(KEY_SHARE_FLOATING_BAR, false),
            skipSharePreSheet = prefs.getBoolean(KEY_SKIP_SHARE_PRE_SHEET, false),
            shareDndProtection = prefs.getBoolean(KEY_SHARE_DND_PROTECTION, false),
            shareStatusBarMask = prefs.getBoolean(KEY_SHARE_STATUS_BAR_MASK, false),
            copilotAutoCaptions = prefs.getBoolean("copilot_captions", true),
            copilotTranslate = prefs.getBoolean("copilot_translate", false),
            copilotAutoMinutes = prefs.getBoolean("copilot_minutes", true),
            aiAssistantEndpoint = effectiveEndpoint,
            aiAssistantModel = effectiveModel,
            aiAssistantAllowActions = prefs.getBoolean(KEY_AI_ASSISTANT_ALLOW_ACTIONS, false),
            aiAssistantAllowDirectory = prefs.getBoolean(KEY_AI_ASSISTANT_ALLOW_DIRECTORY, false),
            aiVoiceInputMode = AiVoiceInputMode.entries.firstOrNull {
                it.name == prefs.getString(KEY_AI_VOICE_INPUT_MODE, AiVoiceInputMode.Auto.name)
            } ?: AiVoiceInputMode.Auto,
            aiVoiceInputEndpoint = effectiveVoiceEndpoint,
            aiVoiceInputModel = effectiveVoiceModel,
            aiProfiles = profiles,
            activeAiProfileId = resolvedActiveId,
            aiChatMode = AiChatMode.fromName(prefs.getString(KEY_AI_CHAT_MODE, AiChatMode.Agent.name)),
            aiVadAutoSegment = prefs.getBoolean(KEY_AI_VAD_AUTO_SEGMENT, true),
            aiVadThresholdDb = prefs.getInt(
                KEY_AI_VAD_THRESHOLD_DB,
                AppSettingsState.DEFAULT_VAD_THRESHOLD_DB
            ).coerceIn(MIN_VAD_THRESHOLD_DB, MAX_VAD_THRESHOLD_DB),
            aiVadSilenceCommitMs = prefs.getInt(
                KEY_AI_VAD_SILENCE_COMMIT_MS,
                AppSettingsState.DEFAULT_VAD_SILENCE_COMMIT_MS
            ).coerceIn(MIN_VAD_SILENCE_COMMIT_MS, MAX_VAD_SILENCE_COMMIT_MS),
            aiVoiceInputLanguage = effectiveVoiceLanguage,
            aiVoiceInputPrompt = effectiveVoicePrompt,
            aiSpeechSourceMode = speechSourceMode,
            aiSpeechProfiles = speechProfiles,
            activeAiSpeechProfileId = resolvedActiveSpeechId,
            aiCaptionDisplayMode = AiCaptionDisplayMode.fromWire(
                prefs.getString(KEY_AI_CAPTION_DISPLAY_MODE, AiCaptionDisplayMode.Bilingual.wireValue)
            ),
            aiTranslationTargetLanguage = prefs.getString(
                KEY_AI_TRANSLATION_TARGET_LANGUAGE,
                AppSettingsState.DEFAULT_TRANSLATION_TARGET_LANGUAGE
            ).orEmpty().trim().ifBlank { AppSettingsState.DEFAULT_TRANSLATION_TARGET_LANGUAGE },
            aiTranslationWorkingMode = AiTranslationWorkingMode.fromWire(
                prefs.getString(
                    KEY_AI_TRANSLATION_WORKING_MODE,
                    AiTranslationWorkingMode.RoomAgentIfAvailable.wireValue
                )
            ),
            aiPreferRoomAgentTranslation = prefs.getBoolean(KEY_AI_PREFER_ROOM_AGENT_TRANSLATION, true),
            aiTranslationIncludeLocalMic = prefs.getBoolean(KEY_AI_TRANSLATION_INCLUDE_LOCAL_MIC, true),
            aiTranslationProfileId = prefs.getString(KEY_AI_TRANSLATION_PROFILE_ID, "").orEmpty().trim(),
            aiTranslationModelOverride = prefs.getString(KEY_AI_TRANSLATION_MODEL_OVERRIDE, "").orEmpty().trim(),
            aiTranslationSystemPrompt = prefs.getString(KEY_AI_TRANSLATION_SYSTEM_PROMPT, "").orEmpty(),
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
                val rawNext = transform(current)
                val profileReconciled = reconcileAiProfileConsistency(current, rawNext)
                val speechReconciled = reconcileAiSpeechProfileConsistency(current, profileReconciled)
                val next = speechReconciled.copy(
                    aiVadThresholdDb = speechReconciled.aiVadThresholdDb
                        .coerceIn(MIN_VAD_THRESHOLD_DB, MAX_VAD_THRESHOLD_DB),
                    aiVadSilenceCommitMs = speechReconciled.aiVadSilenceCommitMs
                        .coerceIn(MIN_VAD_SILENCE_COMMIT_MS, MAX_VAD_SILENCE_COMMIT_MS),
                    aiVoiceInputLanguage = speechReconciled.aiVoiceInputLanguage
                        .trim().ifBlank { "auto" },
                    aiTranslationTargetLanguage = speechReconciled.aiTranslationTargetLanguage
                        .trim().ifBlank { AppSettingsState.DEFAULT_TRANSLATION_TARGET_LANGUAGE },
                    aiTranslationProfileId = speechReconciled.aiTranslationProfileId.trim(),
                    aiTranslationModelOverride = speechReconciled.aiTranslationModelOverride.trim(),
                )
                val editor = prefs.edit()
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
                    .putBoolean(KEY_SHARE_DND_PROTECTION, next.shareDndProtection)
                    .putBoolean(KEY_SHARE_STATUS_BAR_MASK, next.shareStatusBarMask)
                    .putBoolean("copilot_captions", next.copilotAutoCaptions)
                    .putBoolean("copilot_translate", next.copilotTranslate)
                    .putBoolean("copilot_minutes", next.copilotAutoMinutes)
                    .putString(KEY_AI_ASSISTANT_ENDPOINT, next.aiAssistantEndpoint)
                    .putString(KEY_AI_ASSISTANT_MODEL, next.aiAssistantModel)
                    .putBoolean(KEY_AI_ASSISTANT_ALLOW_ACTIONS, next.aiAssistantAllowActions)
                    .putBoolean(KEY_AI_ASSISTANT_ALLOW_DIRECTORY, next.aiAssistantAllowDirectory)
                    .putString(KEY_AI_VOICE_INPUT_MODE, next.aiVoiceInputMode.name)
                    .putString(KEY_AI_VOICE_INPUT_ENDPOINT, next.aiVoiceInputEndpoint)
                    .putString(KEY_AI_VOICE_INPUT_MODEL, next.aiVoiceInputModel)
                    .putString(KEY_ACTIVE_AI_PROFILE_ID, next.activeAiProfileId)
                    .putString(KEY_AI_CHAT_MODE, next.aiChatMode.name)
                    .putBoolean(KEY_AI_VAD_AUTO_SEGMENT, next.aiVadAutoSegment)
                    .putInt(KEY_AI_VAD_THRESHOLD_DB, next.aiVadThresholdDb)
                    .putInt(KEY_AI_VAD_SILENCE_COMMIT_MS, next.aiVadSilenceCommitMs)
                    .putString(KEY_AI_VOICE_INPUT_LANGUAGE, next.aiVoiceInputLanguage)
                    .putString(KEY_AI_VOICE_INPUT_PROMPT, next.aiVoiceInputPrompt)
                    .putString(KEY_AI_SPEECH_SOURCE_MODE, next.aiSpeechSourceMode.wireValue)
                    .putString(KEY_ACTIVE_AI_SPEECH_PROFILE_ID, next.activeAiSpeechProfileId)
                    .putString(KEY_AI_CAPTION_DISPLAY_MODE, next.aiCaptionDisplayMode.wireValue)
                    .putString(KEY_AI_TRANSLATION_TARGET_LANGUAGE, next.aiTranslationTargetLanguage)
                    .putString(KEY_AI_TRANSLATION_WORKING_MODE, next.aiTranslationWorkingMode.wireValue)
                    .putBoolean(KEY_AI_PREFER_ROOM_AGENT_TRANSLATION, next.aiPreferRoomAgentTranslation)
                    .putBoolean(KEY_AI_TRANSLATION_INCLUDE_LOCAL_MIC, next.aiTranslationIncludeLocalMic)
                    .putString(KEY_AI_TRANSLATION_PROFILE_ID, next.aiTranslationProfileId)
                    .putString(KEY_AI_TRANSLATION_MODEL_OVERRIDE, next.aiTranslationModelOverride)
                    .putString(KEY_AI_TRANSLATION_SYSTEM_PROMPT, next.aiTranslationSystemPrompt)
                    .putInt(KEY_PREFS_SCHEMA_VERSION, CURRENT_SCHEMA_VERSION)
                if (next.aiProfiles.isNotEmpty()) {
                    editor.putString(KEY_AI_PROFILES_JSON, serializeProfilesJson(next.aiProfiles))
                } else {
                    editor.remove(KEY_AI_PROFILES_JSON)
                }
                if (next.aiSpeechProfiles.isNotEmpty()) {
                    editor.putString(KEY_AI_SPEECH_PROFILES_JSON, serializeSpeechProfilesJson(next.aiSpeechProfiles))
                } else {
                    editor.remove(KEY_AI_SPEECH_PROFILES_JSON)
                }
                editor.apply()
                next
            }
        }
    }

    fun updateActiveAiProfile(transform: (AiAgentProfile) -> AiAgentProfile) {
        update { current ->
            val profiles = current.effectiveAiProfiles()
            val active = current.activeAiProfile()
            val updated = sanitizeProfile(transform(active).copy(id = active.id))
            val nextProfiles = profiles.map { if (it.id == active.id) updated else it }
            current.copy(
                aiProfiles = nextProfiles,
                activeAiProfileId = active.id,
                aiAssistantEndpoint = updated.endpoint,
                aiAssistantModel = updated.model,
            )
        }
    }

    fun selectAiProfile(profileId: String) {
        val targetId = profileId.trim()
        if (targetId.isEmpty()) return
        update { current ->
            val profiles = current.effectiveAiProfiles()
            val target = profiles.firstOrNull { it.id == targetId } ?: return@update current
            current.copy(
                aiProfiles = profiles,
                activeAiProfileId = target.id,
                aiAssistantEndpoint = target.endpoint,
                aiAssistantModel = target.model,
            )
        }
    }

    fun createAiProfile(name: String = ""): String {
        var createdId = ""
        update { current ->
            val existing = current.effectiveAiProfiles()
            if (existing.size >= MAX_AI_PROFILES) {
                return@update current
            }
            val candidate = generateUniqueProfileId("profile", existing.mapTo(HashSet()) { it.id })
            createdId = candidate
            val created = AiAgentProfile(
                id = candidate,
                name = name.trim(),
            )
            current.copy(
                aiProfiles = existing + created,
                activeAiProfileId = candidate,
                aiAssistantEndpoint = created.endpoint,
                aiAssistantModel = created.model,
            )
        }
        return createdId
    }

    fun duplicateAiProfile(sourceId: String, nameSuffix: String = " 副本"): AiAgentProfile? {
        val targetId = sourceId.trim()
        if (targetId.isEmpty()) return null
        var created: AiAgentProfile? = null
        update { current ->
            val existing = current.effectiveAiProfiles()
            if (existing.size >= MAX_AI_PROFILES) {
                return@update current
            }
            val source = existing.firstOrNull { it.id == targetId } ?: return@update current
            val candidate = generateUniqueProfileId("profile", existing.mapTo(HashSet()) { it.id })
            val duplicated = sanitizeProfile(
                source.copy(
                    id = candidate,
                    name = buildDuplicateName(source.name, source.displayName, nameSuffix),
                )
            )
            created = duplicated
            current.copy(
                aiProfiles = existing + duplicated,
                activeAiProfileId = duplicated.id,
                aiAssistantEndpoint = duplicated.endpoint,
                aiAssistantModel = duplicated.model,
            )
        }
        return created
    }

    fun deleteAiProfile(profileId: String) {
        val targetId = profileId.trim()
        if (targetId.isEmpty()) return
        update { current ->
            val existing = current.effectiveAiProfiles()
            if (existing.size <= 1 || existing.none { it.id == targetId }) {
                return@update current
            }
            val remaining = existing.filterNot { it.id == targetId }
            val nextActive = if (current.activeAiProfileId == targetId) {
                remaining.first()
            } else {
                remaining.firstOrNull { it.id == current.activeAiProfileId } ?: remaining.first()
            }
            current.copy(
                aiProfiles = remaining,
                activeAiProfileId = nextActive.id,
                aiAssistantEndpoint = nextActive.endpoint,
                aiAssistantModel = nextActive.model,
                aiTranslationProfileId = if (current.aiTranslationProfileId == targetId) {
                    ""
                } else {
                    current.aiTranslationProfileId
                },
            )
        }
    }

    fun setAiChatMode(mode: AiChatMode) {
        update { it.copy(aiChatMode = mode) }
    }

    fun setAiSpeechSourceMode(mode: AiSpeechSourceMode) {
        update { it.copy(aiSpeechSourceMode = mode) }
    }

    fun saveAiSpeechProfile(profile: AiSpeechProfile) {
        update { current ->
            val existing = current.effectiveAiSpeechProfiles()
            val sanitized = sanitizeSpeechProfile(profile)
            val existingIdx = existing.indexOfFirst { it.id == sanitized.id }
            val nextProfiles = if (existingIdx >= 0) {
                existing.toMutableList().apply { this[existingIdx] = sanitized }
            } else {
                if (existing.size >= MAX_AI_SPEECH_PROFILES) {
                    return@update current
                }
                existing + sanitized
            }
            val targetActiveId = if (existingIdx >= 0) {
                current.activeAiSpeechProfileId
            } else {
                sanitized.id
            }
            val active = nextProfiles.firstOrNull { it.id == targetActiveId } ?: nextProfiles.first()
            current.copy(
                aiSpeechProfiles = nextProfiles,
                activeAiSpeechProfileId = active.id,
                aiVoiceInputEndpoint = active.endpoint,
                aiVoiceInputModel = active.model,
                aiVoiceInputLanguage = active.language,
                aiVoiceInputPrompt = active.prompt,
            )
        }
    }

    fun updateActiveAiSpeechProfile(transform: (AiSpeechProfile) -> AiSpeechProfile) {
        update { current ->
            val profiles = current.effectiveAiSpeechProfiles()
            val active = current.activeAiSpeechProfile()
            val updated = sanitizeSpeechProfile(transform(active).copy(id = active.id))
            val nextProfiles = profiles.map { if (it.id == active.id) updated else it }
            current.copy(
                aiSpeechProfiles = nextProfiles,
                activeAiSpeechProfileId = active.id,
                aiVoiceInputEndpoint = updated.endpoint,
                aiVoiceInputModel = updated.model,
                aiVoiceInputLanguage = updated.language,
                aiVoiceInputPrompt = updated.prompt,
            )
        }
    }

    fun createAiSpeechProfile(name: String = ""): AiSpeechProfile? {
        var created: AiSpeechProfile? = null
        update { current ->
            val existing = current.effectiveAiSpeechProfiles()
            if (existing.size >= MAX_AI_SPEECH_PROFILES) {
                return@update current
            }
            val candidate = generateUniqueProfileId("speech", existing.mapTo(HashSet()) { it.id })
            val profile = AiSpeechProfile(
                id = candidate,
                name = name.trim(),
            )
            created = profile
            current.copy(
                aiSpeechProfiles = existing + profile,
                activeAiSpeechProfileId = profile.id,
                aiVoiceInputEndpoint = profile.endpoint,
                aiVoiceInputModel = profile.model,
                aiVoiceInputLanguage = profile.language,
                aiVoiceInputPrompt = profile.prompt,
            )
        }
        return created
    }

    fun duplicateAiSpeechProfile(sourceId: String, nameSuffix: String = " 副本"): AiSpeechProfile? {
        val targetId = sourceId.trim()
        if (targetId.isEmpty()) return null
        var created: AiSpeechProfile? = null
        update { current ->
            val existing = current.effectiveAiSpeechProfiles()
            if (existing.size >= MAX_AI_SPEECH_PROFILES) {
                return@update current
            }
            val source = existing.firstOrNull { it.id == targetId } ?: return@update current
            val candidate = generateUniqueProfileId("speech", existing.mapTo(HashSet()) { it.id })
            val duplicated = sanitizeSpeechProfile(
                source.copy(
                    id = candidate,
                    name = buildDuplicateName(source.name, source.displayName, nameSuffix),
                )
            )
            created = duplicated
            current.copy(
                aiSpeechProfiles = existing + duplicated,
                activeAiSpeechProfileId = duplicated.id,
                aiVoiceInputEndpoint = duplicated.endpoint,
                aiVoiceInputModel = duplicated.model,
                aiVoiceInputLanguage = duplicated.language,
                aiVoiceInputPrompt = duplicated.prompt,
            )
        }
        return created
    }

    fun selectAiSpeechProfile(profileId: String) {
        val targetId = profileId.trim()
        if (targetId.isEmpty()) return
        update { current ->
            val profiles = current.effectiveAiSpeechProfiles()
            val target = profiles.firstOrNull { it.id == targetId } ?: return@update current
            current.copy(
                aiSpeechProfiles = profiles,
                activeAiSpeechProfileId = target.id,
                aiVoiceInputEndpoint = target.endpoint,
                aiVoiceInputModel = target.model,
                aiVoiceInputLanguage = target.language,
                aiVoiceInputPrompt = target.prompt,
            )
        }
    }

    fun deleteAiSpeechProfile(profileId: String): Boolean {
        val targetId = profileId.trim()
        if (targetId.isEmpty()) return false
        var deleted = false
        update { current ->
            val existing = current.effectiveAiSpeechProfiles()
            if (existing.size <= 1 || existing.none { it.id == targetId }) {
                return@update current
            }
            val remaining = existing.filterNot { it.id == targetId }
            val nextActive = if (current.activeAiSpeechProfileId == targetId) {
                remaining.first()
            } else {
                remaining.firstOrNull { it.id == current.activeAiSpeechProfileId } ?: remaining.first()
            }
            deleted = true
            current.copy(
                aiSpeechProfiles = remaining,
                activeAiSpeechProfileId = nextActive.id,
                aiVoiceInputEndpoint = nextActive.endpoint,
                aiVoiceInputModel = nextActive.model,
                aiVoiceInputLanguage = nextActive.language,
                aiVoiceInputPrompt = nextActive.prompt,
            )
        }
        return deleted
    }

    fun setAiVoiceInputConfig(mode: AiVoiceInputMode, endpoint: String, model: String) {
        update { current ->
            val profiles = current.effectiveAiSpeechProfiles()
            val active = current.activeAiSpeechProfile()
            val updated = sanitizeSpeechProfile(
                active.copy(
                    endpoint = endpoint.trim(),
                    model = model.trim(),
                )
            )
            val nextProfiles = profiles.map { if (it.id == active.id) updated else it }
            current.copy(
                aiVoiceInputMode = mode,
                aiSpeechProfiles = nextProfiles,
                activeAiSpeechProfileId = active.id,
                aiVoiceInputEndpoint = updated.endpoint,
                aiVoiceInputModel = updated.model,
                aiVoiceInputLanguage = updated.language,
                aiVoiceInputPrompt = updated.prompt,
            )
        }
    }

    fun setAiVadAutoSegment(enabled: Boolean) {
        update { it.copy(aiVadAutoSegment = enabled) }
    }

    fun setAiVadConfig(autoSegment: Boolean, thresholdDb: Int, silenceCommitMs: Int) {
        update {
            it.copy(
                aiVadAutoSegment = autoSegment,
                aiVadThresholdDb = thresholdDb.coerceIn(MIN_VAD_THRESHOLD_DB, MAX_VAD_THRESHOLD_DB),
                aiVadSilenceCommitMs = silenceCommitMs.coerceIn(MIN_VAD_SILENCE_COMMIT_MS, MAX_VAD_SILENCE_COMMIT_MS),
            )
        }
    }

    fun setAiVoiceInputLanguageAndPrompt(language: String, prompt: String) {
        val cleanLang = language.trim().ifBlank { "auto" }
        updateActiveAiSpeechProfile {
            it.copy(
                language = cleanLang,
                prompt = prompt,
            )
        }
    }

    fun setAiCaptionDisplayMode(mode: AiCaptionDisplayMode) {
        update { it.copy(aiCaptionDisplayMode = mode) }
    }

    fun setAiTranslationTargetLanguage(language: String) {
        val clean = language.trim().ifBlank { AppSettingsState.DEFAULT_TRANSLATION_TARGET_LANGUAGE }
        update { it.copy(aiTranslationTargetLanguage = clean) }
    }

    fun setAiTranslationWorkingMode(mode: AiTranslationWorkingMode) {
        update { it.copy(aiTranslationWorkingMode = mode) }
    }

    fun setAiPreferRoomAgentTranslation(prefer: Boolean) {
        update { it.copy(aiPreferRoomAgentTranslation = prefer) }
    }

    fun setAiTranslationIncludeLocalMic(include: Boolean) {
        update { it.copy(aiTranslationIncludeLocalMic = include) }
    }

    fun setAiTranslationConfig(
        targetLanguage: String,
        workingMode: AiTranslationWorkingMode,
        preferRoomAgent: Boolean,
        includeLocalMic: Boolean,
    ) {
        val cleanLang = targetLanguage.trim().ifBlank { AppSettingsState.DEFAULT_TRANSLATION_TARGET_LANGUAGE }
        update {
            it.copy(
                aiTranslationTargetLanguage = cleanLang,
                aiTranslationWorkingMode = workingMode,
                aiPreferRoomAgentTranslation = preferRoomAgent,
                aiTranslationIncludeLocalMic = includeLocalMic,
            )
        }
    }

    fun setAiTranslationRouting(profileId: String, modelOverride: String, systemPrompt: String) {
        update {
            it.copy(
                aiTranslationProfileId = profileId.trim(),
                aiTranslationModelOverride = modelOverride.trim(),
                aiTranslationSystemPrompt = systemPrompt,
            )
        }
    }

    fun resetActiveAiProfileAdvancedDefaults() {
        updateActiveAiProfile {
            it.copy(
                temperature = AiAgentProfile.DEFAULT_TEMPERATURE,
                maxContextMessages = AiAgentProfile.DEFAULT_MAX_CONTEXT_MESSAGES,
                reasoningEffort = AiReasoningEffort.Default,
                persistHistory = true,
                customHeaders = emptyMap(),
                connectTimeoutMs = AiAgentProfile.DEFAULT_CONNECT_TIMEOUT_MS,
                idleTimeoutMs = AiAgentProfile.DEFAULT_IDLE_TIMEOUT_MS,
            )
        }
    }

    fun resetSpeechAdvancedDefaults() {
        update { current ->
            val profiles = current.effectiveAiSpeechProfiles()
            val active = current.activeAiSpeechProfile()
            val updated = sanitizeSpeechProfile(
                active.copy(
                    language = "auto",
                    prompt = "",
                    customHeaders = emptyMap(),
                    connectTimeoutMs = AiAgentProfile.DEFAULT_CONNECT_TIMEOUT_MS,
                    idleTimeoutMs = AiSpeechProfile.DEFAULT_SPEECH_IDLE_TIMEOUT_MS,
                )
            )
            val nextProfiles = profiles.map { if (it.id == active.id) updated else it }
            current.copy(
                aiVoiceInputLanguage = "auto",
                aiVoiceInputPrompt = "",
                aiVadAutoSegment = true,
                aiVadThresholdDb = AppSettingsState.DEFAULT_VAD_THRESHOLD_DB,
                aiVadSilenceCommitMs = AppSettingsState.DEFAULT_VAD_SILENCE_COMMIT_MS,
                aiSpeechProfiles = nextProfiles,
                activeAiSpeechProfileId = active.id,
                aiVoiceInputEndpoint = updated.endpoint,
                aiVoiceInputModel = updated.model,
            )
        }
    }

    fun resetTranslationAdvancedDefaults() {
        update {
            it.copy(
                aiTranslationProfileId = "",
                aiTranslationModelOverride = "",
                aiTranslationSystemPrompt = "",
            )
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

    fun setShareDndProtection(enabled: Boolean) {
        update { it.copy(shareDndProtection = enabled) }
    }

    fun setShareStatusBarMask(enabled: Boolean) {
        update { it.copy(shareStatusBarMask = enabled) }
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

    private fun reconcileAiProfileConsistency(
        current: AppSettingsState,
        rawNext: AppSettingsState,
    ): AppSettingsState {
        val profilesChanged = rawNext.aiProfiles != current.aiProfiles
        val activeChanged = rawNext.activeAiProfileId != current.activeAiProfileId
        val flatFieldsChanged = rawNext.aiAssistantEndpoint != current.aiAssistantEndpoint ||
            rawNext.aiAssistantModel != current.aiAssistantModel

        if (rawNext.aiProfiles.isEmpty() &&
            !profilesChanged &&
            !activeChanged &&
            rawNext.aiAssistantEndpoint.isEmpty() &&
            rawNext.aiAssistantModel.isEmpty()
        ) {
            return rawNext.copy(activeAiProfileId = AiAgentProfile.DEFAULT_PROFILE_ID)
        }

        val sanitizedBase = normalizeProfilesList(
            if (rawNext.aiProfiles.isNotEmpty()) rawNext.aiProfiles else rawNext.effectiveAiProfiles()
        )
        val activeIdx = sanitizedBase.indexOfFirst { it.id == rawNext.activeAiProfileId }
            .let { if (it >= 0) it else 0 }
        val active = sanitizedBase[activeIdx]

        return if (profilesChanged || activeChanged) {
            rawNext.copy(
                aiProfiles = sanitizedBase,
                activeAiProfileId = active.id,
                aiAssistantEndpoint = active.endpoint,
                aiAssistantModel = active.model,
            )
        } else if (flatFieldsChanged) {
            val updatedActive = active.copy(
                endpoint = rawNext.aiAssistantEndpoint,
                model = rawNext.aiAssistantModel,
            )
            val updatedList = sanitizedBase.toMutableList().apply {
                this[activeIdx] = updatedActive
            }
            rawNext.copy(
                aiProfiles = updatedList,
                activeAiProfileId = updatedActive.id,
                aiAssistantEndpoint = updatedActive.endpoint,
                aiAssistantModel = updatedActive.model,
            )
        } else {
            rawNext.copy(
                aiProfiles = sanitizedBase,
                activeAiProfileId = active.id,
                aiAssistantEndpoint = active.endpoint,
                aiAssistantModel = active.model,
            )
        }
    }

    private fun generateUniqueProfileId(prefix: String, existingIds: Set<String>): String {
        var candidate: String
        do {
            candidate = "${prefix}_${UUID.randomUUID().toString().replace("-", "").take(8)}"
        } while (candidate in existingIds)
        return candidate
    }

    private fun buildDuplicateName(rawName: String, fallbackDisplayName: String, nameSuffix: String): String {
        val baseName = rawName.trim().ifBlank { fallbackDisplayName }
        return if (nameSuffix.isEmpty()) baseName else "$baseName$nameSuffix".trim()
    }

    private fun reconcileAiSpeechProfileConsistency(
        current: AppSettingsState,
        rawNext: AppSettingsState,
    ): AppSettingsState {
        val profilesChanged = rawNext.aiSpeechProfiles != current.aiSpeechProfiles
        val activeChanged = rawNext.activeAiSpeechProfileId != current.activeAiSpeechProfileId
        val cleanLang = rawNext.aiVoiceInputLanguage.trim().ifBlank { "auto" }
        val flatFieldsChanged = rawNext.aiVoiceInputEndpoint != current.aiVoiceInputEndpoint ||
            rawNext.aiVoiceInputModel != current.aiVoiceInputModel ||
            cleanLang != current.aiVoiceInputLanguage ||
            rawNext.aiVoiceInputPrompt != current.aiVoiceInputPrompt

        if (rawNext.aiSpeechProfiles.isEmpty() &&
            !profilesChanged &&
            !activeChanged &&
            rawNext.aiVoiceInputEndpoint.isEmpty() &&
            rawNext.aiVoiceInputModel.isEmpty() &&
            cleanLang == "auto" &&
            rawNext.aiVoiceInputPrompt.isEmpty()
        ) {
            return rawNext.copy(
                activeAiSpeechProfileId = AiSpeechProfile.DEFAULT_SPEECH_PROFILE_ID,
                aiVoiceInputLanguage = "auto",
            )
        }

        val sanitizedBase = normalizeSpeechProfilesList(
            if (rawNext.aiSpeechProfiles.isNotEmpty()) rawNext.aiSpeechProfiles else rawNext.effectiveAiSpeechProfiles()
        )
        val activeIdx = sanitizedBase.indexOfFirst { it.id == rawNext.activeAiSpeechProfileId }
            .let { if (it >= 0) it else 0 }
        val active = sanitizedBase[activeIdx]

        return if (profilesChanged || activeChanged) {
            rawNext.copy(
                aiSpeechProfiles = sanitizedBase,
                activeAiSpeechProfileId = active.id,
                aiVoiceInputEndpoint = active.endpoint,
                aiVoiceInputModel = active.model,
                aiVoiceInputLanguage = active.language,
                aiVoiceInputPrompt = active.prompt,
            )
        } else if (flatFieldsChanged) {
            val updatedActive = sanitizeSpeechProfile(
                active.copy(
                    endpoint = rawNext.aiVoiceInputEndpoint,
                    model = rawNext.aiVoiceInputModel,
                    language = cleanLang,
                    prompt = rawNext.aiVoiceInputPrompt,
                )
            )
            val updatedList = sanitizedBase.toMutableList().apply {
                this[activeIdx] = updatedActive
            }
            rawNext.copy(
                aiSpeechProfiles = updatedList,
                activeAiSpeechProfileId = updatedActive.id,
                aiVoiceInputEndpoint = updatedActive.endpoint,
                aiVoiceInputModel = updatedActive.model,
                aiVoiceInputLanguage = updatedActive.language,
                aiVoiceInputPrompt = updatedActive.prompt,
            )
        } else {
            rawNext.copy(
                aiSpeechProfiles = sanitizedBase,
                activeAiSpeechProfileId = active.id,
                aiVoiceInputEndpoint = active.endpoint,
                aiVoiceInputModel = active.model,
                aiVoiceInputLanguage = active.language,
                aiVoiceInputPrompt = active.prompt,
            )
        }
    }

    private fun normalizeProfilesList(profiles: List<AiAgentProfile>): List<AiAgentProfile> {
        val seenIds = HashSet<String>()
        val result = ArrayList<AiAgentProfile>(profiles.size.coerceAtMost(MAX_AI_PROFILES))
        for (profile in profiles) {
            val sanitized = sanitizeProfile(profile)
            if (seenIds.add(sanitized.id)) {
                result.add(sanitized)
                if (result.size >= MAX_AI_PROFILES) break
            }
        }
        return if (result.isNotEmpty()) result else listOf(AiAgentProfile())
    }

    private fun normalizeSpeechProfilesList(profiles: List<AiSpeechProfile>): List<AiSpeechProfile> {
        val seenIds = HashSet<String>()
        val result = ArrayList<AiSpeechProfile>(profiles.size.coerceAtMost(MAX_AI_SPEECH_PROFILES))
        for (profile in profiles) {
            val sanitized = sanitizeSpeechProfile(profile)
            if (seenIds.add(sanitized.id)) {
                result.add(sanitized)
                if (result.size >= MAX_AI_SPEECH_PROFILES) break
            }
        }
        return if (result.isNotEmpty()) result else listOf(AiSpeechProfile())
    }

    private fun sanitizeCustomHeaders(headers: Map<String, String>): Map<String, String> {
        if (headers.isEmpty()) return emptyMap()
        val result = LinkedHashMap<String, String>(headers.size)
        for ((rawKey, rawValue) in headers) {
            val cleanKey = rawKey.trim()
            if (cleanKey.isNotEmpty()) {
                result[cleanKey] = rawValue.trim()
            }
        }
        return result
    }

    private fun sanitizeProfile(profile: AiAgentProfile): AiAgentProfile {
        val cleanId = profile.id.trim().ifEmpty { AiAgentProfile.DEFAULT_PROFILE_ID }
        val cleanTemp = if (profile.temperature.isFinite()) {
            profile.temperature.coerceIn(0.0, 2.0)
        } else {
            AiAgentProfile.DEFAULT_TEMPERATURE
        }
        val cleanMaxCtx = profile.maxContextMessages.coerceIn(1, 256)
        val cleanConnectTimeout = profile.connectTimeoutMs.coerceIn(MIN_CONNECT_TIMEOUT_MS, MAX_CONNECT_TIMEOUT_MS)
        val cleanIdleTimeout = profile.idleTimeoutMs.coerceIn(MIN_IDLE_TIMEOUT_MS, MAX_IDLE_TIMEOUT_MS)
        return profile.copy(
            id = cleanId,
            name = profile.name.trim(),
            temperature = cleanTemp,
            maxContextMessages = cleanMaxCtx,
            customHeaders = sanitizeCustomHeaders(profile.customHeaders),
            connectTimeoutMs = cleanConnectTimeout,
            idleTimeoutMs = cleanIdleTimeout,
        )
    }

    private fun sanitizeSpeechProfile(profile: AiSpeechProfile): AiSpeechProfile {
        val cleanId = profile.id.trim().ifEmpty { AiSpeechProfile.DEFAULT_SPEECH_PROFILE_ID }
        val cleanLang = profile.language.trim().ifBlank { "auto" }
        val cleanConnectTimeout = profile.connectTimeoutMs.coerceIn(MIN_CONNECT_TIMEOUT_MS, MAX_CONNECT_TIMEOUT_MS)
        val cleanIdleTimeout = profile.idleTimeoutMs.coerceIn(MIN_IDLE_TIMEOUT_MS, MAX_IDLE_TIMEOUT_MS)
        return profile.copy(
            id = cleanId,
            name = profile.name.trim(),
            language = cleanLang,
            customHeaders = sanitizeCustomHeaders(profile.customHeaders),
            connectTimeoutMs = cleanConnectTimeout,
            idleTimeoutMs = cleanIdleTimeout,
        )
    }

    private fun serializeCustomHeaders(headers: Map<String, String>): JSONObject {
        val json = JSONObject()
        for ((k, v) in sanitizeCustomHeaders(headers)) {
            json.put(k, v)
        }
        return json
    }

    private fun parseCustomHeaders(obj: JSONObject?): Map<String, String> {
        if (obj == null || obj.length() == 0) return emptyMap()
        val result = LinkedHashMap<String, String>(obj.length())
        val keys = obj.keys()
        while (keys.hasNext()) {
            val rawKey = keys.next()
            if (obj.isNull(rawKey)) continue
            val cleanKey = rawKey.trim()
            if (cleanKey.isNotEmpty()) {
                result[cleanKey] = obj.optString(rawKey, "").trim()
            }
        }
        return result
    }

    private fun serializeProfilesJson(profiles: List<AiAgentProfile>): String {
        val arr = JSONArray()
        for (p in profiles.take(MAX_AI_PROFILES)) {
            val s = sanitizeProfile(p)
            arr.put(
                JSONObject()
                    .put("id", s.id)
                    .put("name", s.name)
                    .put("protocol", s.protocol.wireId)
                    .put("endpoint", s.endpoint)
                    .put("model", s.model)
                    .put("systemPrompt", s.systemPrompt)
                    .put("temperature", s.temperature)
                    .put("maxContextMessages", s.maxContextMessages)
                    .put("keyStoragePolicy", s.keyStoragePolicy.name)
                    .put("reasoningEffort", s.reasoningEffort.name)
                    .put("persistHistory", s.persistHistory)
                    .put("customHeaders", serializeCustomHeaders(s.customHeaders))
                    .put("connectTimeoutMs", s.connectTimeoutMs)
                    .put("idleTimeoutMs", s.idleTimeoutMs)
            )
        }
        return arr.toString()
    }

    private fun parseProfilesJson(raw: String): List<AiAgentProfile> {
        if (raw.isBlank()) return emptyList()
        return runCatching {
            val arr = JSONArray(raw)
            val seenIds = HashSet<String>()
            val parsed = ArrayList<AiAgentProfile>(arr.length().coerceAtMost(MAX_AI_PROFILES))
            for (i in 0 until arr.length()) {
                val obj = arr.optJSONObject(i) ?: continue
                val id = obj.safeString("id").trim().ifEmpty { AiAgentProfile.DEFAULT_PROFILE_ID }
                if (!seenIds.add(id)) continue
                val rawTemp = obj.optDouble("temperature", AiAgentProfile.DEFAULT_TEMPERATURE)
                val temp = if (rawTemp.isFinite()) rawTemp.coerceIn(0.0, 2.0) else AiAgentProfile.DEFAULT_TEMPERATURE
                val maxCtx = obj.safeInt("maxContextMessages", AiAgentProfile.DEFAULT_MAX_CONTEXT_MESSAGES)
                    .coerceIn(1, 256)
                val connectTimeout = obj.safeInt("connectTimeoutMs", AiAgentProfile.DEFAULT_CONNECT_TIMEOUT_MS)
                    .coerceIn(MIN_CONNECT_TIMEOUT_MS, MAX_CONNECT_TIMEOUT_MS)
                val idleTimeout = obj.safeInt("idleTimeoutMs", AiAgentProfile.DEFAULT_IDLE_TIMEOUT_MS)
                    .coerceIn(MIN_IDLE_TIMEOUT_MS, MAX_IDLE_TIMEOUT_MS)
                parsed.add(
                    AiAgentProfile(
                        id = id,
                        name = obj.safeString("name").trim(),
                        protocol = AiProtocolDialect.fromWireOrName(obj.safeString("protocol")),
                        endpoint = obj.safeString("endpoint"),
                        model = obj.safeString("model"),
                        systemPrompt = obj.safeString("systemPrompt"),
                        temperature = temp,
                        maxContextMessages = maxCtx,
                        keyStoragePolicy = AiKeyStoragePolicy.fromName(obj.safeString("keyStoragePolicy")),
                        reasoningEffort = AiReasoningEffort.fromName(obj.safeString("reasoningEffort")),
                        persistHistory = obj.optBoolean("persistHistory", true),
                        customHeaders = parseCustomHeaders(obj.optJSONObject("customHeaders")),
                        connectTimeoutMs = connectTimeout,
                        idleTimeoutMs = idleTimeout,
                    )
                )
                if (parsed.size >= MAX_AI_PROFILES) break
            }
            parsed
        }.getOrElse { emptyList() }
    }

    private fun serializeSpeechProfilesJson(profiles: List<AiSpeechProfile>): String {
        val arr = JSONArray()
        for (p in profiles.take(MAX_AI_SPEECH_PROFILES)) {
            val s = sanitizeSpeechProfile(p)
            arr.put(
                JSONObject()
                    .put("id", s.id)
                    .put("name", s.name)
                    .put("endpoint", s.endpoint)
                    .put("model", s.model)
                    .put("language", s.language)
                    .put("prompt", s.prompt)
                    .put("keyStoragePolicy", s.keyStoragePolicy.name)
                    .put("customHeaders", serializeCustomHeaders(s.customHeaders))
                    .put("connectTimeoutMs", s.connectTimeoutMs)
                    .put("idleTimeoutMs", s.idleTimeoutMs)
            )
        }
        return arr.toString()
    }

    private fun parseSpeechProfilesJson(raw: String): List<AiSpeechProfile> {
        if (raw.isBlank()) return emptyList()
        return runCatching {
            val arr = JSONArray(raw)
            val seenIds = HashSet<String>()
            val parsed = ArrayList<AiSpeechProfile>(arr.length().coerceAtMost(MAX_AI_SPEECH_PROFILES))
            for (i in 0 until arr.length()) {
                val obj = arr.optJSONObject(i) ?: continue
                val id = obj.safeString("id").trim().ifEmpty { AiSpeechProfile.DEFAULT_SPEECH_PROFILE_ID }
                if (!seenIds.add(id)) continue
                val connectTimeout = obj.safeInt("connectTimeoutMs", AiAgentProfile.DEFAULT_CONNECT_TIMEOUT_MS)
                    .coerceIn(MIN_CONNECT_TIMEOUT_MS, MAX_CONNECT_TIMEOUT_MS)
                val idleTimeout = obj.safeInt("idleTimeoutMs", AiSpeechProfile.DEFAULT_SPEECH_IDLE_TIMEOUT_MS)
                    .coerceIn(MIN_IDLE_TIMEOUT_MS, MAX_IDLE_TIMEOUT_MS)
                parsed.add(
                    AiSpeechProfile(
                        id = id,
                        name = obj.safeString("name").trim(),
                        endpoint = obj.safeString("endpoint"),
                        model = obj.safeString("model"),
                        language = obj.safeString("language", "auto").trim().ifBlank { "auto" },
                        prompt = obj.safeString("prompt"),
                        keyStoragePolicy = AiKeyStoragePolicy.fromName(obj.safeString("keyStoragePolicy")),
                        customHeaders = parseCustomHeaders(obj.optJSONObject("customHeaders")),
                        connectTimeoutMs = connectTimeout,
                        idleTimeoutMs = idleTimeout,
                    )
                )
                if (parsed.size >= MAX_AI_SPEECH_PROFILES) break
            }
            parsed
        }.getOrElse { emptyList() }
    }

    private fun JSONObject.safeString(key: String, fallback: String = ""): String =
        if (isNull(key)) fallback else optString(key, fallback)

    private fun JSONObject.safeInt(key: String, fallback: Int): Int =
        if (!has(key) || isNull(key)) fallback else optInt(key, fallback)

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
        const val KEY_SHARE_DND_PROTECTION = "share_dnd_protection"
        const val KEY_SHARE_STATUS_BAR_MASK = "share_status_bar_mask"
        const val KEY_AI_ASSISTANT_ENDPOINT = "ai_assistant_endpoint"
        const val KEY_AI_ASSISTANT_MODEL = "ai_assistant_model"
        const val KEY_AI_ASSISTANT_ALLOW_ACTIONS = "ai_assistant_allow_actions"
        const val KEY_AI_ASSISTANT_ALLOW_DIRECTORY = "ai_assistant_allow_directory"
        const val KEY_AI_VOICE_INPUT_MODE = "ai_voice_input_mode"
        const val KEY_AI_VOICE_INPUT_ENDPOINT = "ai_voice_input_endpoint"
        const val KEY_AI_VOICE_INPUT_MODEL = "ai_voice_input_model"
        const val KEY_AI_PROFILES_JSON = "ai_profiles_json"
        const val KEY_ACTIVE_AI_PROFILE_ID = "active_ai_profile_id"
        const val KEY_AI_CHAT_MODE = "ai_chat_mode"
        const val KEY_AI_VAD_AUTO_SEGMENT = "ai_vad_auto_segment"
        const val KEY_AI_VAD_THRESHOLD_DB = "ai_vad_threshold_db"
        const val KEY_AI_VAD_SILENCE_COMMIT_MS = "ai_vad_silence_commit_ms"
        const val KEY_AI_VOICE_INPUT_LANGUAGE = "ai_voice_input_language"
        const val KEY_AI_VOICE_INPUT_PROMPT = "ai_voice_input_prompt"
        const val KEY_AI_SPEECH_SOURCE_MODE = "ai_speech_source_mode"
        const val KEY_AI_SPEECH_PROFILES_JSON = "ai_speech_profiles_json"
        const val KEY_ACTIVE_AI_SPEECH_PROFILE_ID = "active_ai_speech_profile_id"
        const val KEY_AI_CAPTION_DISPLAY_MODE = "ai_caption_display_mode"
        const val KEY_AI_TRANSLATION_TARGET_LANGUAGE = "ai_translation_target_language"
        const val KEY_AI_TRANSLATION_WORKING_MODE = "ai_translation_working_mode"
        const val KEY_AI_PREFER_ROOM_AGENT_TRANSLATION = "ai_prefer_room_agent_translation"
        const val KEY_AI_TRANSLATION_INCLUDE_LOCAL_MIC = "ai_translation_include_local_mic"
        const val KEY_AI_TRANSLATION_PROFILE_ID = "ai_translation_profile_id"
        const val KEY_AI_TRANSLATION_MODEL_OVERRIDE = "ai_translation_model_override"
        const val KEY_AI_TRANSLATION_SYSTEM_PROMPT = "ai_translation_system_prompt"
        const val KEY_PREFS_SCHEMA_VERSION = "prefs_schema_version"
        const val CURRENT_SCHEMA_VERSION = 3
        const val MAX_AI_PROFILES = AiAgentProfile.MAX_PROFILES
        const val MAX_AI_SPEECH_PROFILES = AiSpeechProfile.MAX_SPEECH_PROFILES
        const val MIN_CONNECT_TIMEOUT_MS = 1_000
        const val MAX_CONNECT_TIMEOUT_MS = 120_000
        const val MIN_IDLE_TIMEOUT_MS = 5_000
        const val MAX_IDLE_TIMEOUT_MS = 600_000
        const val MIN_VAD_THRESHOLD_DB = -70
        const val MAX_VAD_THRESHOLD_DB = -15
        const val MIN_VAD_SILENCE_COMMIT_MS = 200
        const val MAX_VAD_SILENCE_COMMIT_MS = 3_000
    }
}
