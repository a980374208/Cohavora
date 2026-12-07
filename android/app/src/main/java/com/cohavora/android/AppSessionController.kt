// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.content.Context
import android.util.Log
import com.cohavora.core.model.AiAgentProfile
import com.cohavora.core.model.AiCaptionDisplayMode
import com.cohavora.core.model.AiChatMode
import com.cohavora.core.model.AiKeyStoragePolicy
import com.cohavora.core.model.AiSpeechProfile
import com.cohavora.core.model.AiSpeechSourceMode
import com.cohavora.core.model.AiTranslationWorkingMode
import com.cohavora.core.model.AppSettingsState
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.AppearanceMode
import com.cohavora.core.model.AudioRoute
import com.cohavora.core.model.ApiError
import com.cohavora.core.model.mergeEncryptionRequirement
import com.cohavora.core.model.ApiResult
import com.cohavora.core.model.EncryptionAdmission
import com.cohavora.core.model.decideEncryptionAdmission
import com.cohavora.core.model.AuthUserSession
import com.cohavora.core.model.CallAcceptedPayload
import com.cohavora.core.model.CallMediaType
import com.cohavora.core.model.CallMode
import com.cohavora.core.model.CallSessionState
import com.cohavora.core.model.CallSessionUi
import com.cohavora.core.model.ContactGroupUi
import com.cohavora.core.model.ContactRequestUi
import com.cohavora.core.model.ContactUi
import com.cohavora.core.model.EventStreamConnectionState
import com.cohavora.core.model.UserProfileDetail
import com.cohavora.core.model.LiveKitAuthCredentials
import com.cohavora.core.model.MeetingDisconnectNoticeFormatter
import com.cohavora.core.model.MeetingEndedNotice
import com.cohavora.core.model.MeetingScheduleItem
import com.cohavora.core.model.OpenMeetingErrorFormatter
import com.cohavora.core.model.OrgDepartmentUi
import com.cohavora.core.model.PresenceStatus
import com.cohavora.core.model.RoomAgentTranslationConfig
import com.cohavora.core.model.ShareQualityMode
import com.cohavora.core.model.VideoCodecPreference
import com.cohavora.core.model.ContactPresenceSnapshot
import com.cohavora.core.model.ViewportIntentUi
import com.cohavora.core.model.normalizeMeetingId
import com.cohavora.core.model.removeEndedMeetingFromList
import com.cohavora.core.media.MeetingAssistantCommand
import com.cohavora.core.media.MeetingRoomEngine
import com.cohavora.core.media.PrejoinDeviceChecks
import com.cohavora.feature.annotation.OverlayAnnotationService
import com.cohavora.core.network.CallInviteCoordinatorBridge
import com.cohavora.core.network.CallTransitionPlan
import com.cohavora.core.network.CredentialRejection
import com.cohavora.core.network.MeetingCatalogCoordinatorBridge
import com.cohavora.core.network.OpenMeetingHttpClient
import com.cohavora.core.network.OpenMeetingJsonParsers
import com.cohavora.core.network.PresenceWatchCoordinatorBridge
import com.cohavora.core.network.S as NetworkS
import com.cohavora.core.network.SafeLogRedactor
import com.cohavora.core.network.ServiceEndpointPolicy
import com.cohavora.core.network.UserEventStreamClient
import com.cohavora.core.network.UserStreamEvent
import com.cohavora.kernel.CallInviteNative
import com.cohavora.kernel.PresenceWatchNative
import com.cohavora.kernel.ProtocolNative
import com.cohavora.core.storage.AiSecretStore
import com.cohavora.core.storage.AiSessionHistoryStore
import com.cohavora.core.storage.AppSettingsStore
import com.cohavora.core.storage.ContactSnapshotCache
import com.cohavora.core.storage.CredentialStore
import com.cohavora.core.storage.PushRegistrationStore
import com.cohavora.android.push.PushWakeSignal
import com.cohavora.core.storage.SavedSessionMetadata
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.async
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.drop
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.isActive
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

sealed class AppNavEvent {
    data object NavigateHome : AppNavEvent()
    data object NavigateMeeting : AppNavEvent()
    data object NavigateLogin : AppNavEvent()
}

data class AppSessionUiState(
    val savedMeta: SavedSessionMetadata,
    val hasSavedToken: Boolean = false,
    val isAuthenticated: Boolean = false,
    val currentUser: AuthUserSession? = null,
    val authBusy: Boolean = false,
    val authError: String? = null,
    val kickedNotice: String? = null,
    val meetingEndedNotice: MeetingEndedNotice? = null,
    val statusMessage: String? = null,
    val statusIsError: Boolean = false,
    val meetings: List<MeetingScheduleItem> = emptyList(),
    val meetingsLoading: Boolean = false,
    val actionBusy: Boolean = false,
    val contacts: List<ContactUi> = emptyList(),
    val contactGroups: List<ContactGroupUi> = defaultGroups(),
    val contactRequests: List<ContactRequestUi> = emptyList(),
    val orgDepartments: List<OrgDepartmentUi> = emptyList(),
    val deptMembers: Map<String, List<ContactUi>> = emptyMap(),
    val nextDeptOffsets: Map<String, Long> = emptyMap(),
    val loadingDeptIds: Set<String> = emptySet(),
    val restrictedDeptIds: Set<String> = emptySet(),
    val directoryResults: List<ContactUi> = emptyList(),
    val streamState: EventStreamConnectionState = EventStreamConnectionState.Disconnected,
    val syncSeq: Long = 0L,
    val activeMeetingId: String = "",
    val activeMeetingTitle: String = AppStrings.get(S.app_default_meeting_title),
    val activeMeetingCode: String = "",
    val activeLiveKit: LiveKitAuthCredentials? = null,
    val isActiveMeetingHost: Boolean = false,
    val endingMeetingBusy: Boolean = false,
    val hasMeetingKey: Boolean = false,
    val userProfile: UserProfileDetail = UserProfileDetail(),
    val incomingCall: CallSessionUi? = null,
    val outgoingCall: CallSessionUi? = null
) {
    companion object {
        fun defaultGroups(): List<ContactGroupUi> = listOf(
            ContactGroupUi("core", AppStrings.get(S.app_group_core), 1),
            ContactGroupUi("collab", AppStrings.get(S.app_group_collab), 2)
        )
    }
}

/**
 * App-wide singleton session and business state controller:
 * - Single logical owner (Main.immediate serializes UI state updates; I/O tasks dispatch to the OkHttp thread pool)
 * - Centrally manages login restoration, WebSocket incremental sync and kicked-session cleanup, meeting lists, contacts/org tree, and 1v1 call ringing state
 */
class AppSessionController(
    context: Context,
    private val settingsStore: AppSettingsStore,
    private val meetingEngine: MeetingRoomEngine,
    private val mainDispatcher: CoroutineDispatcher = Dispatchers.Main.immediate,
    private val overlayStopper: (() -> Unit)? = null,
    private val sessionEndedFlow: Flow<Pair<String, String?>> = meetingEngine.sessionEnded,
    private val hostRefreshIntervalMs: Long = 5_000L,
    private val httpReadTimeoutMs: Long = 15_000L,
    private val httpRetryDelayMs: Long = 120L,
    private val pushRegistrationStore: PushRegistrationStore = PushRegistrationStore(context.applicationContext),
    private val aiSecretStore: AiSecretStore = AiSecretStore(context.applicationContext),
    private val aiSessionHistoryStore: AiSessionHistoryStore = AiSessionHistoryStore(context.applicationContext),
) {
    private val appContext = context.applicationContext
    val deviceChecks = PrejoinDeviceChecks(context)
    private val scope = CoroutineScope(SupervisorJob() + mainDispatcher)
    private val sessionJobs = kotlinx.coroutines.SupervisorJob()
    private val sessionScope = CoroutineScope(sessionJobs + mainDispatcher)
    private var meetingKey: ByteArray? = null
    private val callCoordinator = CallInviteCoordinatorBridge()
    private val catalogCoordinator = MeetingCatalogCoordinatorBridge()
    private val presenceCoordinator = PresenceWatchCoordinatorBridge()
    private val earlyAcceptedPayloads = HashMap<String, CallAcceptedPayload>()
    private var callTimeoutJob: kotlinx.coroutines.Job? = null
    private var presenceFlushJob: kotlinx.coroutines.Job? = null
    private val mutableAiAssistantApiKey = MutableStateFlow("")
    val aiAssistantApiKey: StateFlow<String> = mutableAiAssistantApiKey.asStateFlow()
    private val mutableAiApiKeyPersisted = MutableStateFlow(false)
    val aiApiKeyPersisted: StateFlow<Boolean> = mutableAiApiKeyPersisted.asStateFlow()
    private val mutableAiVoiceApiKey = MutableStateFlow("")
    val aiVoiceApiKey: StateFlow<String> = mutableAiVoiceApiKey.asStateFlow()
    private val mutableAiSpeechApiKeyPersisted = MutableStateFlow(false)
    val aiSpeechApiKeyPersisted: StateFlow<Boolean> = mutableAiSpeechApiKeyPersisted.asStateFlow()
    private val sessionFallbackKeyLock = Any()
    private val sessionFallbackChatKeys = HashMap<String, String>()
    private val sessionFallbackSpeechKeys = HashMap<String, String>()
    private val mutablePendingWirelessShareNonce = MutableStateFlow(0L)
    val pendingWirelessShareNonce: StateFlow<Long> = mutablePendingWirelessShareNonce.asStateFlow()

    fun consumePendingWirelessShare() {
        mutablePendingWirelessShareNonce.value = 0L
    }

    private fun nextNonZeroNonce(): Long {
        val raw = System.nanoTime()
        return if (raw == 0L) 1L else raw
    }

    data class ResolvedTranslationDefaults(
        val endpoint: String = "",
        val model: String = "",
        val apiKey: String = "",
        val targetLanguage: String = AppSettingsState.DEFAULT_TRANSLATION_TARGET_LANGUAGE,
        val systemPrompt: String = "",
        val customHeaders: Map<String, String> = emptyMap(),
        val connectTimeoutMs: Int = AiAgentProfile.DEFAULT_CONNECT_TIMEOUT_MS,
        val idleTimeoutMs: Int = AiAgentProfile.DEFAULT_IDLE_TIMEOUT_MS,
    )

    private fun currentAccountScopeKey(user: AuthUserSession? = mutableUiState.value.currentUser): String? {
        val uid = user?.userId?.trim().orEmpty()
        if (uid.isEmpty()) return null
        return aiSessionHistoryStore.accountScopeKey(user?.serverBaseUrl.orEmpty(), uid)
    }

    private fun secretStorageKey(scopeKey: String, profileId: String): String =
        "${scopeKey}_$profileId"

    private fun speechSecretProfileKey(scopeKey: String, speechProfileId: String): String =
        "${scopeKey}_${speechProfileId}"

    private fun reloadActiveAiSecretState(user: AuthUserSession? = mutableUiState.value.currentUser) {
        val scopeKey = currentAccountScopeKey(user)
        if (scopeKey == null) {
            mutableAiAssistantApiKey.value = ""
            mutableAiApiKeyPersisted.value = false
            mutableAiVoiceApiKey.value = ""
            mutableAiSpeechApiKeyPersisted.value = false
            return
        }
        val state = settingsStore.state.value
        val activeProfile = state.activeAiProfile()
        val secretKey = secretStorageKey(scopeKey, activeProfile.id)
        val fallbackChatKey = synchronized(sessionFallbackKeyLock) {
            sessionFallbackChatKeys[secretKey].orEmpty()
        }
        val loaded = aiSecretStore.loadApiKey(secretKey, activeProfile.keyStoragePolicy)
            .ifEmpty { fallbackChatKey }
        mutableAiAssistantApiKey.value = loaded
        mutableAiApiKeyPersisted.value = loaded.isNotEmpty() &&
            activeProfile.keyStoragePolicy == AiKeyStoragePolicy.EncryptedStore &&
            aiSecretStore.isPersistedOnDisk(secretKey)

        val activeSpeech = state.activeAiSpeechProfile()
        val speechKey = speechSecretProfileKey(scopeKey, activeSpeech.id)
        val fallbackSpeechKey = synchronized(sessionFallbackKeyLock) {
            sessionFallbackSpeechKeys[speechKey].orEmpty()
        }
        val loadedSpeech = aiSecretStore.readSpeechKey(speechKey, activeSpeech.keyStoragePolicy)
            .ifEmpty { fallbackSpeechKey }
        mutableAiVoiceApiKey.value = loadedSpeech
        mutableAiSpeechApiKeyPersisted.value = loadedSpeech.isNotEmpty() &&
            activeSpeech.keyStoragePolicy == AiKeyStoragePolicy.EncryptedStore &&
            aiSecretStore.isSpeechPersistedOnDisk(speechKey)
    }

    fun setAiAssistantApiKey(key: String) {
        val clean = key.trim()
        val scopeKey = currentAccountScopeKey()
        if (scopeKey == null) {
            mutableAiAssistantApiKey.value = clean
            mutableAiApiKeyPersisted.value = false
            return
        }
        val activeProfile = settingsStore.state.value.activeAiProfile()
        val secretKey = secretStorageKey(scopeKey, activeProfile.id)
        val saved = aiSecretStore.saveApiKey(secretKey, clean, activeProfile.keyStoragePolicy)
        synchronized(sessionFallbackKeyLock) {
            if (clean.isEmpty() || saved) {
                sessionFallbackChatKeys.remove(secretKey)
            } else {
                sessionFallbackChatKeys[secretKey] = clean
            }
        }
        mutableAiAssistantApiKey.value = clean
        mutableAiApiKeyPersisted.value = clean.isNotEmpty() &&
            saved &&
            activeProfile.keyStoragePolicy == AiKeyStoragePolicy.EncryptedStore &&
            aiSecretStore.isPersistedOnDisk(secretKey)
    }

    fun clearAiAssistantApiKey() {
        setAiAssistantApiKey("")
    }

    fun setAiVoiceApiKey(key: String) {
        val clean = key.trim()
        val scopeKey = currentAccountScopeKey()
        if (scopeKey == null) {
            mutableAiVoiceApiKey.value = clean
            mutableAiSpeechApiKeyPersisted.value = false
            return
        }
        val activeSpeech = settingsStore.state.value.activeAiSpeechProfile()
        val speechKey = speechSecretProfileKey(scopeKey, activeSpeech.id)
        val saved = aiSecretStore.saveSpeechKey(speechKey, clean, activeSpeech.keyStoragePolicy)
        synchronized(sessionFallbackKeyLock) {
            if (clean.isEmpty() || saved) {
                sessionFallbackSpeechKeys.remove(speechKey)
            } else {
                sessionFallbackSpeechKeys[speechKey] = clean
            }
        }
        mutableAiVoiceApiKey.value = clean
        mutableAiSpeechApiKeyPersisted.value = clean.isNotEmpty() &&
            saved &&
            activeSpeech.keyStoragePolicy == AiKeyStoragePolicy.EncryptedStore &&
            aiSecretStore.isSpeechPersistedOnDisk(speechKey)
    }

    fun clearAiVoiceApiKey() {
        setAiVoiceApiKey("")
    }

    fun setAiChatMode(mode: AiChatMode) {
        settingsStore.setAiChatMode(mode)
        meetingEngine.setAssistantChatMode(mode)
    }

    fun selectAiProfile(profileId: String) {
        settingsStore.selectAiProfile(profileId)
        reloadActiveAiSecretState()
    }

    fun createAiProfile(name: String = "") {
        settingsStore.createAiProfile(name)
        reloadActiveAiSecretState()
    }

    fun duplicateAiProfile(sourceId: String, nameSuffix: String = " 副本"): AiAgentProfile? {
        val cleanSourceId = sourceId.trim()
        val cloned = settingsStore.duplicateAiProfile(cleanSourceId, nameSuffix) ?: return null
        currentAccountScopeKey()?.let { scopeKey ->
            val fromKey = secretStorageKey(scopeKey, cleanSourceId)
            val toKey = secretStorageKey(scopeKey, cloned.id)
            val copied = aiSecretStore.copyKey(
                fromProfileId = fromKey,
                toProfileId = toKey,
                targetPolicy = cloned.keyStoragePolicy,
            )
            if (!copied) {
                val fallback = synchronized(sessionFallbackKeyLock) { sessionFallbackChatKeys[fromKey].orEmpty() }
                if (fallback.isNotEmpty()) {
                    val saved = aiSecretStore.saveApiKey(toKey, fallback, cloned.keyStoragePolicy)
                    synchronized(sessionFallbackKeyLock) {
                        if (saved) {
                            sessionFallbackChatKeys.remove(toKey)
                        } else {
                            sessionFallbackChatKeys[toKey] = fallback
                        }
                    }
                }
            }
        }
        reloadActiveAiSecretState()
        return cloned
    }

    fun deleteAiProfile(profileId: String) {
        val existing = settingsStore.state.value.effectiveAiProfiles()
        val targetId = profileId.trim()
        if (existing.size <= 1 || existing.none { it.id == targetId }) return
        currentAccountScopeKey()?.let { scopeKey ->
            val secretKey = secretStorageKey(scopeKey, targetId)
            aiSecretStore.clearApiKey(secretKey)
            synchronized(sessionFallbackKeyLock) {
                sessionFallbackChatKeys.remove(secretKey)
            }
        }
        settingsStore.deleteAiProfile(targetId)
        reloadActiveAiSecretState()
    }

    fun clearSavedAiChatHistory() {
        meetingEngine.setAssistantSessions("", emptyList())
        val scopeKey = currentAccountScopeKey() ?: return
        aiSessionHistoryStore.clearSessions(scopeKey)
    }

    fun resetActiveAiProfileAdvancedDefaults() {
        settingsStore.resetActiveAiProfileAdvancedDefaults()
    }

    fun setAiSpeechSourceMode(mode: AiSpeechSourceMode) {
        settingsStore.setAiSpeechSourceMode(mode)
    }

    fun selectAiSpeechProfile(profileId: String) {
        settingsStore.selectAiSpeechProfile(profileId)
        reloadActiveAiSecretState()
    }

    fun createAiSpeechProfile(name: String = "") {
        settingsStore.createAiSpeechProfile(name)
        reloadActiveAiSecretState()
    }

    fun duplicateAiSpeechProfile(sourceId: String, nameSuffix: String = " 副本"): AiSpeechProfile? {
        val cleanSourceId = sourceId.trim()
        val cloned = settingsStore.duplicateAiSpeechProfile(cleanSourceId, nameSuffix) ?: return null
        currentAccountScopeKey()?.let { scopeKey ->
            val fromKey = speechSecretProfileKey(scopeKey, cleanSourceId)
            val toKey = speechSecretProfileKey(scopeKey, cloned.id)
            val copied = aiSecretStore.copySpeechKey(
                fromProfileId = fromKey,
                toProfileId = toKey,
                targetPolicy = cloned.keyStoragePolicy,
            )
            if (!copied) {
                val fallback = synchronized(sessionFallbackKeyLock) { sessionFallbackSpeechKeys[fromKey].orEmpty() }
                if (fallback.isNotEmpty()) {
                    val saved = aiSecretStore.saveSpeechKey(toKey, fallback, cloned.keyStoragePolicy)
                    synchronized(sessionFallbackKeyLock) {
                        if (saved) {
                            sessionFallbackSpeechKeys.remove(toKey)
                        } else {
                            sessionFallbackSpeechKeys[toKey] = fallback
                        }
                    }
                }
            }
        }
        reloadActiveAiSecretState()
        return cloned
    }

    fun deleteAiSpeechProfile(profileId: String) {
        val existing = settingsStore.state.value.effectiveAiSpeechProfiles()
        val targetId = profileId.trim()
        if (existing.size <= 1 || existing.none { it.id == targetId }) return
        currentAccountScopeKey()?.let { scopeKey ->
            val speechKey = speechSecretProfileKey(scopeKey, targetId)
            aiSecretStore.clearSpeechKey(speechKey)
            synchronized(sessionFallbackKeyLock) {
                sessionFallbackSpeechKeys.remove(speechKey)
            }
        }
        settingsStore.deleteAiSpeechProfile(targetId)
        reloadActiveAiSecretState()
    }

    fun saveAiSpeechProfile(updated: AiSpeechProfile) {
        val before = settingsStore.state.value.effectiveAiSpeechProfiles().firstOrNull { it.id == updated.id }
        val currentKey = if (before != null && before.id == settingsStore.state.value.activeAiSpeechProfileId) {
            mutableAiVoiceApiKey.value
        } else {
            ""
        }
        settingsStore.saveAiSpeechProfile(updated)
        if (before != null && before.keyStoragePolicy != updated.keyStoragePolicy) {
            val scopeKey = currentAccountScopeKey()
            if (scopeKey == null) {
                mutableAiSpeechApiKeyPersisted.value = false
            } else {
                val speechKey = speechSecretProfileKey(scopeKey, updated.id)
                aiSecretStore.migrateSpeechPolicy(speechKey, before.keyStoragePolicy, updated.keyStoragePolicy)
                if (currentKey.isNotEmpty() &&
                    (updated.keyStoragePolicy == AiKeyStoragePolicy.MemoryOnly ||
                        !aiSecretStore.isSpeechPersistedOnDisk(speechKey))
                ) {
                    val saved = aiSecretStore.saveSpeechKey(speechKey, currentKey, updated.keyStoragePolicy)
                    synchronized(sessionFallbackKeyLock) {
                        if (saved) {
                            sessionFallbackSpeechKeys.remove(speechKey)
                        } else {
                            sessionFallbackSpeechKeys[speechKey] = currentKey
                        }
                    }
                }
            }
        }
        reloadActiveAiSecretState()
    }

    fun changeAiSpeechKeyStoragePolicy(newPolicy: AiKeyStoragePolicy) {
        val activeSpeech = settingsStore.state.value.activeAiSpeechProfile()
        val oldPolicy = activeSpeech.keyStoragePolicy
        val currentKey = mutableAiVoiceApiKey.value
        settingsStore.updateActiveAiSpeechProfile { it.copy(keyStoragePolicy = newPolicy) }
        val scopeKey = currentAccountScopeKey()
        if (scopeKey == null) {
            mutableAiSpeechApiKeyPersisted.value = false
            return
        }
        val speechKey = speechSecretProfileKey(scopeKey, activeSpeech.id)
        aiSecretStore.migrateSpeechPolicy(speechKey, oldPolicy, newPolicy)
        if (currentKey.isNotEmpty() &&
            (newPolicy == AiKeyStoragePolicy.MemoryOnly || !aiSecretStore.isSpeechPersistedOnDisk(speechKey))
        ) {
            val saved = aiSecretStore.saveSpeechKey(speechKey, currentKey, newPolicy)
            synchronized(sessionFallbackKeyLock) {
                if (saved) {
                    sessionFallbackSpeechKeys.remove(speechKey)
                } else {
                    sessionFallbackSpeechKeys[speechKey] = currentKey
                }
            }
        }
        mutableAiVoiceApiKey.value = currentKey
        mutableAiSpeechApiKeyPersisted.value = currentKey.isNotEmpty() &&
            newPolicy == AiKeyStoragePolicy.EncryptedStore &&
            aiSecretStore.isSpeechPersistedOnDisk(speechKey)
    }

    fun setAiVadConfig(autoSegment: Boolean, thresholdDb: Int, silenceCommitMs: Int) {
        settingsStore.setAiVadConfig(autoSegment, thresholdDb, silenceCommitMs)
    }

    fun setAiVoiceLanguageAndPrompt(language: String, prompt: String) {
        settingsStore.setAiVoiceInputLanguageAndPrompt(language, prompt)
    }

    fun resetSpeechAdvancedDefaults() {
        settingsStore.resetSpeechAdvancedDefaults()
    }

    fun setAiCaptionDisplayMode(mode: AiCaptionDisplayMode) {
        settingsStore.setAiCaptionDisplayMode(mode)
    }

    fun setAiTranslationConfig(
        targetLanguage: String,
        workingMode: AiTranslationWorkingMode,
        preferRoomAgent: Boolean,
        includeLocalMic: Boolean,
        profileId: String,
        modelOverride: String,
        systemPrompt: String,
    ) {
        settingsStore.setAiTranslationConfig(targetLanguage, workingMode, preferRoomAgent, includeLocalMic)
        settingsStore.setAiTranslationRouting(profileId, modelOverride, systemPrompt)
        meetingEngine.setTranslationIncludeLocalMic(includeLocalMic)
    }

    fun resetTranslationAdvancedDefaults() {
        settingsStore.resetTranslationAdvancedDefaults()
    }

    fun resolveTranslationDefaults(
        settings: AppSettingsState = settingsStore.state.value,
    ): ResolvedTranslationDefaults {
        val profile = settings.resolveTranslationProfile()
        val activeChat = settings.activeAiProfile()
        val resolvedKey = if (profile.id == activeChat.id) {
            mutableAiAssistantApiKey.value
        } else {
            val scopeKey = currentAccountScopeKey()
            if (scopeKey == null) "" else {
                val secretKey = secretStorageKey(scopeKey, profile.id)
                aiSecretStore.loadApiKey(
                    secretKey,
                    profile.keyStoragePolicy,
                ).ifEmpty {
                    synchronized(sessionFallbackKeyLock) {
                        sessionFallbackChatKeys[secretKey].orEmpty()
                    }
                }
            }
        }
        val resolvedModel = settings.aiTranslationModelOverride.trim().ifBlank { profile.model }
        val resolvedLang = settings.aiTranslationTargetLanguage.trim()
            .ifBlank { AppSettingsState.DEFAULT_TRANSLATION_TARGET_LANGUAGE }
        return ResolvedTranslationDefaults(
            endpoint = profile.endpoint,
            model = resolvedModel,
            apiKey = resolvedKey,
            targetLanguage = resolvedLang,
            systemPrompt = settings.aiTranslationSystemPrompt,
            customHeaders = profile.customHeaders,
            connectTimeoutMs = profile.connectTimeoutMs,
            idleTimeoutMs = profile.idleTimeoutMs,
        )
    }

    fun changeAiKeyStoragePolicy(newPolicy: AiKeyStoragePolicy) {
        val activeProfile = settingsStore.state.value.activeAiProfile()
        val oldPolicy = activeProfile.keyStoragePolicy
        val currentKey = mutableAiAssistantApiKey.value
        settingsStore.updateActiveAiProfile { it.copy(keyStoragePolicy = newPolicy) }
        val scopeKey = currentAccountScopeKey()
        if (scopeKey == null) {
            mutableAiApiKeyPersisted.value = false
            return
        }
        val secretKey = secretStorageKey(scopeKey, activeProfile.id)
        aiSecretStore.migratePolicy(secretKey, oldPolicy, newPolicy)
        if (currentKey.isNotEmpty() &&
            (newPolicy == AiKeyStoragePolicy.MemoryOnly || !aiSecretStore.isPersistedOnDisk(secretKey))
        ) {
            val saved = aiSecretStore.saveApiKey(secretKey, currentKey, newPolicy)
            synchronized(sessionFallbackKeyLock) {
                if (saved) {
                    sessionFallbackChatKeys.remove(secretKey)
                } else {
                    sessionFallbackChatKeys[secretKey] = currentKey
                }
            }
        }
        mutableAiAssistantApiKey.value = currentKey
        mutableAiApiKeyPersisted.value = currentKey.isNotEmpty() &&
            newPolicy == AiKeyStoragePolicy.EncryptedStore &&
            aiSecretStore.isPersistedOnDisk(secretKey)
    }

    fun updateActiveAiProfile(transform: (AiAgentProfile) -> AiAgentProfile) {
        val before = settingsStore.state.value.activeAiProfile()
        val currentKey = mutableAiAssistantApiKey.value
        settingsStore.updateActiveAiProfile(transform)
        val after = settingsStore.state.value.activeAiProfile()
        if (before.keyStoragePolicy != after.keyStoragePolicy) {
            val scopeKey = currentAccountScopeKey()
            if (scopeKey == null) {
                mutableAiApiKeyPersisted.value = false
            } else {
                val secretKey = secretStorageKey(scopeKey, after.id)
                aiSecretStore.migratePolicy(secretKey, before.keyStoragePolicy, after.keyStoragePolicy)
                if (currentKey.isNotEmpty() &&
                    (after.keyStoragePolicy == AiKeyStoragePolicy.MemoryOnly || !aiSecretStore.isPersistedOnDisk(secretKey))
                ) {
                    val saved = aiSecretStore.saveApiKey(secretKey, currentKey, after.keyStoragePolicy)
                    synchronized(sessionFallbackKeyLock) {
                        if (saved) {
                            sessionFallbackChatKeys.remove(secretKey)
                        } else {
                            sessionFallbackChatKeys[secretKey] = currentKey
                        }
                    }
                }
                mutableAiAssistantApiKey.value = currentKey
                mutableAiApiKeyPersisted.value = currentKey.isNotEmpty() &&
                    after.keyStoragePolicy == AiKeyStoragePolicy.EncryptedStore &&
                    aiSecretStore.isPersistedOnDisk(secretKey)
            }
        }
    }

    internal inline fun <T> runSuspendCatching(block: () -> T): Result<T> = try {
        Result.success(block())
    } catch (e: CancellationException) {
        throw e
    } catch (t: Throwable) {
        Result.failure(t)
    }

    private fun validMeetingKey(material: String) =
        material.length in 1..4096 && material.all { it.code in 0x20..0x7e }

    fun setMeetingKey(material: String): Boolean {
        if (!validMeetingKey(material)) return false
        meetingKey?.fill(0)
        meetingKey = material.toByteArray(Charsets.US_ASCII)
        mutableUiState.update { it.copy(hasMeetingKey = true) }
        return true
    }

    fun clearMeetingKey() {
        meetingKey?.fill(0)
        meetingKey = null
        mutableUiState.update { it.copy(hasMeetingKey = false) }
    }

    fun recoverInMeetingEncryptionKey(material: String, onFinished: (Boolean) -> Unit = {}) {
        if (!validMeetingKey(material)) {
            onFinished(false)
            return
        }
        val keyBytes = material.toByteArray(Charsets.US_ASCII)
        meetingEngine.recoverEncryptionKey(keyBytes) { installed ->
            scope.launch { onFinished(installed) }
        }
    }

    fun updateMeetingViewportIntent(intent: ViewportIntentUi) =
        meetingEngine.updateViewportIntent(intent)

    fun updateMeetingVideoRouteVisible(visible: Boolean) =
        meetingEngine.setMeetingVideoRouteVisible(visible)

    private fun syncCoordinatorsAuthGeneration() {
        val rev = httpClient.currentAuthRevision()
        callTimeoutJob?.cancel()
        callTimeoutJob = null
        presenceFlushJob?.cancel()
        presenceFlushJob = null
        earlyAcceptedPayloads.clear()
        callCoordinator.setAuthGeneration(rev)
        catalogCoordinator.resetForAuthGeneration(rev)
        presenceCoordinator.reset(rev)
    }

    private fun retireAccountWork() {
        stopHostRefresh()
        ++deptTreeGeneration
        ++directorySearchGeneration
        presenceSnapshot.clear()
        sessionJobs.children.forEach { it.cancel() }
        meetingEngine.resetAssistantSession()
        syncCoordinatorsAuthGeneration()
        meetingKey?.fill(0)
        meetingKey = null
        aiSecretStore.clearMemorySecrets()
        synchronized(sessionFallbackKeyLock) {
            sessionFallbackChatKeys.clear()
            sessionFallbackSpeechKeys.clear()
        }
        mutableAiAssistantApiKey.value = ""
        mutableAiApiKeyPersisted.value = false
        mutableAiVoiceApiKey.value = ""
        mutableAiSpeechApiKeyPersisted.value = false
        mutablePendingWirelessShareNonce.value = 0L
        mutableUiState.update { it.copy(hasMeetingKey = false) }
    }

    private val credentialStore = CredentialStore(context.applicationContext)
    private val contactCache = ContactSnapshotCache(context.applicationContext)
    private val eventStream = UserEventStreamClient()
    private val presenceSnapshot = ContactPresenceSnapshot()

    private val httpClient = OpenMeetingHttpClient(
        retryDelayMs = httpRetryDelayMs,
        readTimeoutMs = httpReadTimeoutMs,
        onCredentialRejected = { revision, rejection ->
            scope.launch {
                handleCredentialRejected(revision, rejection)
            }
        }
    )

    private var lastDefaultCoreGroupName: String = AppStrings.get(S.app_group_core)
    private var lastDefaultCollabGroupName: String = AppStrings.get(S.app_group_collab)
    private var lastDefaultMeetingTitle: String = AppStrings.get(S.app_default_meeting_title)
    private var lastDefaultHostName: String = AppStrings.get(NetworkS.net_default_host_name)

    private val mutableUiState = MutableStateFlow(
        AppSessionUiState(
            savedMeta = credentialStore.loadSavedMetadata(),
            hasSavedToken = credentialStore.hasSavedToken()
        )
    )
    val uiState: StateFlow<AppSessionUiState> = mutableUiState.asStateFlow()

    private val mutableNavEvents = MutableSharedFlow<AppNavEvent>(extraBufferCapacity = 16)
    val navEvents: SharedFlow<AppNavEvent> = mutableNavEvents.asSharedFlow()

    @Volatile
    private var lastLoadedOrgTreeVersion: Long = 0L

    init {
        meetingEngine.setAssistantChatMode(settingsStore.state.value.aiChatMode)
        meetingEngine.setTranslationIncludeLocalMic(settingsStore.state.value.aiTranslationIncludeLocalMic)
        meetingEngine.setAssistantSessionPersistenceListener { activeId, sessions ->
            val st = mutableUiState.value
            val scopeKey = currentAccountScopeKey(st.currentUser)
            if (st.isAuthenticated &&
                scopeKey != null &&
                settingsStore.state.value.activeAiProfile().persistHistory
            ) {
                aiSessionHistoryStore.saveSessions(scopeKey, activeId, sessions)
            }
        }
        observeAppLanguageChanges()
        observeEventStream()
        observeMeetingSessionEnded()
        val initialMeta = mutableUiState.value.savedMeta
        if (initialMeta.autoLogin && mutableUiState.value.hasSavedToken) {
            resumeSavedSession(automatic = true)
        }
    }

    private fun observeAppLanguageChanges() {
        scope.launch {
            settingsStore.state
                .map { it.appLanguage }
                .distinctUntilChanged()
                .drop(1)
                .collect { language ->
                    AppLocale.setSelectedLanguage(language)
                    refreshLocalizedDefaults()
                }
        }
    }

    internal fun refreshLocalizedDefaults() {
        val prevCore = lastDefaultCoreGroupName
        val prevCollab = lastDefaultCollabGroupName
        val prevTitle = lastDefaultMeetingTitle
        val prevHost = lastDefaultHostName
        val nextCore = AppStrings.get(S.app_group_core)
        val nextCollab = AppStrings.get(S.app_group_collab)
        val nextTitle = AppStrings.get(S.app_default_meeting_title)
        val nextHost = AppStrings.get(NetworkS.net_default_host_name)
        lastDefaultCoreGroupName = nextCore
        lastDefaultCollabGroupName = nextCollab
        lastDefaultMeetingTitle = nextTitle
        lastDefaultHostName = nextHost
        meetingEngine.refreshLocaleLabels()
        mutableUiState.update { state ->
            val updatedGroups = state.contactGroups.map { grp ->
                when {
                    grp.groupId == "core" && grp.name == prevCore -> grp.copy(name = nextCore)
                    grp.groupId == "collab" && grp.name == prevCollab -> grp.copy(name = nextCollab)
                    else -> grp
                }
            }
            val updatedMeetings = state.meetings.map { item ->
                val refreshedTimeRange = if (
                    item.displayStartTimeSeconds > 0L ||
                    item.timeRange == "即时会议" ||
                    item.timeRange == "Instant Meeting"
                ) {
                    OpenMeetingJsonParsers.formatMeetingTimeRange(item.displayStartTimeSeconds, item.durationSeconds)
                } else {
                    item.timeRange
                }
                val refreshedHost = if (item.hostName == prevHost) nextHost else item.hostName
                if (refreshedTimeRange == item.timeRange && refreshedHost == item.hostName) {
                    item
                } else {
                    item.copy(timeRange = refreshedTimeRange, hostName = refreshedHost)
                }
            }
            val updatedTitle = if (state.activeMeetingTitle == prevTitle) nextTitle else state.activeMeetingTitle
            if (updatedGroups == state.contactGroups &&
                updatedMeetings == state.meetings &&
                updatedTitle == state.activeMeetingTitle
            ) {
                state
            } else {
                state.copy(
                    contactGroups = updatedGroups,
                    meetings = updatedMeetings,
                    activeMeetingTitle = updatedTitle
                )
            }
        }
    }

    fun isLocallyActiveMeeting(meetingIdOrCode: String): Boolean {
        val room = meetingEngine.uiState.value
        if (!room.hasActiveMeeting) return false
        val st = mutableUiState.value
        return catalogCoordinator.matchesActiveMeeting(
            sessionActiveId = st.activeMeetingId,
            sessionActiveCode = st.activeMeetingCode,
            engineActiveId = room.meetingId,
            engineActiveCode = room.meetingCode,
            candidateId = meetingIdOrCode,
            candidateCode = meetingIdOrCode
        )
    }

    fun clearStatusMessage() {
        mutableUiState.update { it.copy(statusMessage = null, statusIsError = false) }
    }

    fun dismissMeetingEndedNotice() {
        mutableUiState.update { it.copy(meetingEndedNotice = null) }
    }

    internal fun navigateOutOfMeeting() {
        val st = mutableUiState.value
        mutableNavEvents.tryEmit(
            if (st.isAuthenticated) AppNavEvent.NavigateHome else AppNavEvent.NavigateLogin
        )
    }

    fun login(
        account: String,
        password: String,
        serverUrl: String,
        regUrl: String,
        allowInsecureHttp: Boolean,
        remember: Boolean,
        autoLogin: Boolean
    ) {
        if (mutableUiState.value.authBusy) return
        val endpointEval = httpClient.configureEndpoint(serverUrl, allowInsecureHttp)
        if (!endpointEval.requestAllowed) {
            mutableUiState.update {
                it.copy(authError = endpointEval.reason.ifBlank { AppStrings.get(S.app_auth_err_invalid_server) })
            }
            return
        }
        val effectiveRegUrl = regUrl.trim().ifBlank { endpointEval.canonicalUrl }
        val regEval = ServiceEndpointPolicy.evaluate(effectiveRegUrl, allowInsecureHttp)
        if (!regEval.requestAllowed) {
            mutableUiState.update {
                it.copy(authError = AppStrings.get(S.app_auth_err_invalid_reg_url, regEval.reason))
            }
            return
        }

        mutableUiState.update {
            it.copy(authBusy = true, authError = null, kickedNotice = null, statusMessage = null, statusIsError = false)
        }

        sessionScope.launch {
            when (val result = httpClient.login(account, password, regEval.canonicalUrl)) {
                is ApiResult.Success -> {
                    Log.i(E2E_LOG_TAG, "[Auth] login success userId=${result.data.userId}")
                    completeAuthenticatedLogin(
                        session = result.data,
                        rememberAccount = remember,
                        autoLogin = autoLogin
                    )
                }
                is ApiResult.Failure -> {
                    Log.w(E2E_LOG_TAG, "[Auth] login failed code=${result.error.code} layer=${result.error.layer}")
                    mutableUiState.update {
                        it.copy(
                            authBusy = false,
                            authError = formatApiError(AppStrings.get(S.app_err_prefix_login), result.error)
                        )
                    }
                }
            }
        }
    }

    fun registerUser(
        account: String,
        password: String,
        nickname: String,
        serverUrl: String,
        regUrl: String,
        allowInsecureHttp: Boolean
    ) {
        if (mutableUiState.value.authBusy) return
        val endpointEval = httpClient.configureEndpoint(serverUrl, allowInsecureHttp)
        if (!endpointEval.requestAllowed) {
            mutableUiState.update { it.copy(authError = endpointEval.reason) }
            return
        }
        val effectiveRegUrl = regUrl.trim().ifBlank { endpointEval.canonicalUrl }
        val regEval = ServiceEndpointPolicy.evaluate(effectiveRegUrl, allowInsecureHttp)
        if (!regEval.requestAllowed) {
            mutableUiState.update { it.copy(authError = AppStrings.get(S.app_auth_err_invalid_reg_url, regEval.reason)) }
            return
        }

        mutableUiState.update {
            it.copy(authBusy = true, authError = null, kickedNotice = null)
        }

        scope.launch {
            when (val res = httpClient.registerUser(account, password, nickname, regEval.canonicalUrl)) {
                is ApiResult.Success -> {
                    mutableUiState.update { it.copy(authBusy = false) }
                    login(
                        account = account,
                        password = password,
                        serverUrl = endpointEval.canonicalUrl,
                        regUrl = regEval.canonicalUrl,
                        allowInsecureHttp = allowInsecureHttp,
                        remember = true,
                        autoLogin = true
                    )
                }
                is ApiResult.Failure -> {
                    mutableUiState.update {
                        it.copy(authBusy = false, authError = formatApiError(AppStrings.get(S.app_err_prefix_register), res.error))
                    }
                }
            }
        }
    }

    fun resumeSavedSession() = resumeSavedSession(automatic = false)

    private fun resumeSavedSession(automatic: Boolean) {
        if (mutableUiState.value.authBusy) return
        val restored = credentialStore.restoreSession(mutableUiState.value.savedMeta, automatic)
        if (restored == null) {
            Log.i(E2E_LOG_TAG, "[Auth] resumeSavedSession empty")
            mutableUiState.update {
                it.copy(
                    hasSavedToken = credentialStore.hasSavedToken(),
                    authError = AppStrings.get(S.app_auth_err_saved_session_invalid)
                )
            }
            return
        }

        val eval = httpClient.configureEndpoint(restored.serverBaseUrl, restored.allowInsecureHttp)
        if (!eval.requestAllowed) {
            mutableUiState.update {
                it.copy(authError = AppStrings.get(S.app_auth_err_saved_server_blocked, eval.reason))
            }
            return
        }

        val normalizedSession = restored.copy(serverBaseUrl = eval.canonicalUrl)
        httpClient.setSession(normalizedSession)
        val cachedMeta = credentialStore.loadSavedMetadata()
        completeAuthenticatedLogin(
            session = normalizedSession,
            rememberAccount = cachedMeta.rememberAccount,
            autoLogin = cachedMeta.autoLogin,
            persistSession = false
        )
    }

    fun logout() {
        val currentAccount = mutableUiState.value.currentUser
        retireAccountWork()
        val leavingSession = httpClient.currentSession()
        val pushDeviceId = pushRegistrationStore.getOrCreateDeviceId()
        val pushProvider = pushRegistrationStore.loadLocalToken()?.first.orEmpty()
        pushRegistrationStore.clearSyncedFingerprint()
        meetingEngine.leaveRoom()
        stopOverlayAnnotationIfRunning()
        eventStream.stop()
        credentialStore.clearSessionToken()
        httpClient.setSession(null)
        syncCoordinatorsAuthGeneration()
        teardownLocalSession(kickedNotice = null)

        val serverUrl = currentAccount?.serverBaseUrl ?: leavingSession?.serverBaseUrl
        val userId = currentAccount?.userId ?: leavingSession?.userId
        if (!serverUrl.isNullOrBlank() && !userId.isNullOrBlank()) {
            contactCache.clearAccount(serverUrl, userId)
        }
        if (leavingSession != null) {
            scope.launch {
                runSuspendCatching {
                    httpClient.unregisterDetachedPushToken(
                        session = leavingSession,
                        deviceId = pushDeviceId,
                        provider = pushProvider
                    )
                }
                runSuspendCatching { httpClient.revokeDetachedSession(leavingSession) }
            }
        }
    }

    fun startRoomCaptionAgent(
        forceTakeover: Boolean,
        translation: RoomAgentTranslationConfig? = null,
    ) {
        meetingEngine.startRoomCaptionAgent(forceTakeover, translation) { meetingId, force, targetLanguage, complete ->
            sessionScope.launch {
                val account = httpClient.currentSession()
                if (account == null || mutableUiState.value.activeMeetingId != meetingId) {
                    complete(ApiResult.Failure(ApiError()), false)
                    return@launch
                }
                val revision = httpClient.currentAuthRevision()
                val result = httpClient.requestRoomCaptionAgent(meetingId, force, targetLanguage)
                if (httpClient.currentAuthRevision() == revision) complete(result, account.allowInsecureHttp)
            }
        }
    }

    fun executeAssistantCommand(
        command: MeetingAssistantCommand,
        epoch: Long,
        complete: (Boolean, String) -> Unit,
        inMeeting: Boolean = true,
    ) {
        val st = mutableUiState.value
        val args = command.args
        if (!st.isAuthenticated || !meetingEngine.isCurrentAssistantSession(epoch, inMeeting)) {
            complete(false, AppStrings.get(S.app_assistant_session_stale))
            return
        }
        val authRev = httpClient.currentAuthRevision()
        fun isCurrent(): Boolean =
            authRev == httpClient.currentAuthRevision() && meetingEngine.isCurrentAssistantSession(epoch, inMeeting)

        if (command.toolId == "set_join_media_preferences") {
            settingsStore.update { cur ->
                var next = cur
                if (args.has("enable_microphone_on_join")) next = next.copy(autoMicOnJoin = args.optBoolean("enable_microphone_on_join"))
                if (args.has("enable_camera_on_join")) next = next.copy(autoCamOnJoin = args.optBoolean("enable_camera_on_join"))
                if (args.has("cam_mirror")) next = next.copy(camMirror = args.optBoolean("cam_mirror"))
                if (args.has("prefer_front_camera")) next = next.copy(preferFrontCamera = args.optBoolean("prefer_front_camera"))
                next
            }
            complete(true, AppStrings.get(S.app_assistant_join_prefs_saved))
            return
        }

        if (command.toolId == "update_client_preferences") {
            settingsStore.update { cur ->
                var next = cur
                if (args.has("enable_microphone_on_join")) next = next.copy(autoMicOnJoin = args.optBoolean("enable_microphone_on_join"))
                if (args.has("enable_camera_on_join")) next = next.copy(autoCamOnJoin = args.optBoolean("enable_camera_on_join"))
                if (args.has("keep_screen_on")) next = next.copy(keepScreenOn = args.optBoolean("keep_screen_on"))
                if (args.has("prefer_front_camera")) next = next.copy(preferFrontCamera = args.optBoolean("prefer_front_camera"))
                if (args.has("share_privacy_shield")) next = next.copy(sharePrivacyShield = args.optBoolean("share_privacy_shield"))
                if (args.has("copilot_auto_captions")) next = next.copy(copilotAutoCaptions = args.optBoolean("copilot_auto_captions"))
                if (args.has("copilot_translate")) next = next.copy(copilotTranslate = args.optBoolean("copilot_translate"))
                if (args.has("copilot_auto_minutes")) next = next.copy(copilotAutoMinutes = args.optBoolean("copilot_auto_minutes"))
                if (args.has("e2ee_default")) next = next.copy(e2eeDefault = args.optBoolean("e2ee_default"))
                if (args.has("cam_mirror")) next = next.copy(camMirror = args.optBoolean("cam_mirror"))
                if (args.has("appearance_mode")) next = next.copy(appearanceMode = AppearanceMode.fromKey(args.optString("appearance_mode")))
                if (args.has("codec_preference")) {
                    VideoCodecPreference.entries.firstOrNull { it.name == args.optString("codec_preference") }?.let {
                        next = next.copy(codecPreference = it)
                    }
                }
                if (args.has("share_quality_mode")) {
                    ShareQualityMode.entries.firstOrNull { it.name == args.optString("share_quality_mode") }?.let {
                        next = next.copy(shareQualityMode = it)
                    }
                }
                if (args.has("audio_route")) {
                    AudioRoute.entries.firstOrNull { it.name == args.optString("audio_route") }?.let {
                        next = next.copy(audioRoute = it)
                    }
                }
                next
            }
            val updated = settingsStore.state.value
            if (args.has("audio_route")) meetingEngine.applyAudioRoute(updated.audioRoute)
            if (args.has("copilot_auto_minutes")) meetingEngine.updateCopilotAutoMinutes(updated.copilotAutoMinutes)
            complete(true, AppStrings.get(S.app_assistant_prefs_updated))
            return
        }

        fun stringList(key: String): List<String>? {
            if (!args.has(key) || args.isNull(key)) return null
            val arr = args.optJSONArray(key) ?: return null
            return (0 until arr.length()).mapNotNull { arr.optString(it).trim().takeIf(String::isNotEmpty) }
        }

        fun intList(key: String): List<Int> {
            val arr = args.optJSONArray(key) ?: return emptyList()
            return (0 until arr.length()).map { arr.optInt(it) }
        }

        sessionScope.launch {
            when (command.toolId) {
                "join_or_start_meeting" -> {
                    if (inMeeting || meetingEngine.uiState.value.hasActiveMeeting) {
                        complete(false, AppStrings.get(S.app_meeting_already_in_leave_first))
                        return@launch
                    }
                    if (mutableUiState.value.actionBusy) {
                        complete(false, AppStrings.get(S.app_meeting_join_or_create_busy))
                        return@launch
                    }
                    val mode = args.optString("mode").trim()
                    val micOn = if (args.has("enable_microphone_on_join")) args.optBoolean("enable_microphone_on_join") else null
                    val camOn = if (args.has("enable_camera_on_join")) args.optBoolean("enable_camera_on_join") else null
                    val displayNameOverride = args.optString("display_name").trim().ifBlank { null }
                    when (mode) {
                        "quick_meeting" -> {
                            val title = args.optString("title").trim().ifBlank {
                                val ownerName = mutableUiState.value.currentUser?.displayName?.takeIf { it.isNotBlank() }
                                if (ownerName != null) {
                                    AppStrings.get(S.app_quick_meeting_title_named, ownerName)
                                } else {
                                    AppStrings.get(S.app_quick_meeting_title_mine)
                                }
                            }
                            val durationSec = args.optInt("duration_minutes", 60).coerceIn(15, 480) * 60L
                            executeImmediateMeetingJoin(
                                title = title,
                                durationSeconds = durationSec,
                                micOn = micOn,
                                camOn = camOn,
                                displayNameOverride = displayNameOverride,
                                onOutcome = { ok, msg -> if (ok || isCurrent()) complete(ok, msg) },
                            )
                        }
                        "join" -> {
                            val meetingId = normalizeMeetingId(args.optString("meeting_id"))
                            val password = args.optString("password")
                            val titleOverride = args.optString("title").trim().ifBlank { null }
                            executeJoinMeeting(
                                meetingId = meetingId,
                                password = password,
                                titleOverride = titleOverride,
                                micOn = micOn,
                                camOn = camOn,
                                enableE2ee = null,
                                e2eeKey = null,
                                displayNameOverride = displayNameOverride,
                                onOutcome = { ok, msg -> if (ok || isCurrent()) complete(ok, msg) },
                            )
                        }
                        else -> complete(false, AppStrings.get(S.app_assistant_unsupported_launch_mode))
                    }
                }
                "moderate_participants" -> {
                    if (!inMeeting) {
                        complete(false, AppStrings.get(S.app_assistant_host_in_meeting_only))
                        return@launch
                    }
                    val activeMeetingId = mutableUiState.value.activeMeetingId
                    if (!mutableUiState.value.isActiveMeetingHost || activeMeetingId.isBlank()) {
                        complete(false, AppStrings.get(S.app_assistant_host_permission_required))
                        return@launch
                    }
                    val targetId = args.optString("target_user_id").trim()
                    val displayName = args.optString("display_name").ifBlank { targetId }
                    when (args.optString("action")) {
                        "transfer_host" -> {
                            when (val res = httpClient.setMeetingHost(activeMeetingId, targetId)) {
                                is ApiResult.Success -> {
                                    if (!isCurrent() || mutableUiState.value.activeMeetingId != activeMeetingId) return@launch
                                    mutableUiState.update { it.copy(isActiveMeetingHost = false) }
                                    meetingEngine.updateMeetingHost(activeMeetingId, targetId)
                                    refreshActiveMeetingHostRole(activeMeetingId)
                                    complete(true, AppStrings.get(S.app_assistant_host_transferred, displayName))
                                }
                                is ApiResult.Failure -> if (isCurrent()) complete(false, formatApiError(AppStrings.get(S.app_err_prefix_transfer_host), res.error))
                            }
                        }
                        "kick_participant" -> {
                            when (val res = httpClient.removeParticipants(activeMeetingId, listOf(targetId))) {
                                is ApiResult.Success -> if (isCurrent()) complete(true, AppStrings.get(S.app_assistant_participant_removed, displayName))
                                is ApiResult.Failure -> if (isCurrent()) complete(false, formatApiError(AppStrings.get(S.app_err_prefix_remove_participant), res.error))
                            }
                        }
                        else -> complete(false, AppStrings.get(S.app_assistant_unsupported_host_action))
                    }
                }
                "schedule_meeting" -> {
                    val writeId = catalogCoordinator.beginWriteOperation(authRev)
                    if (writeId == null) {
                        complete(false, AppStrings.get(S.app_schedule_write_busy))
                        return@launch
                    }
                    val res = httpClient.bookMeeting(
                        title = args.optString("title"),
                        scheduledTimeSeconds = args.optLong("scheduled_time_seconds"),
                        durationSeconds = args.optInt("duration_minutes", 60) * 60L,
                        password = args.optString("password"),
                        timeZone = args.optString("time_zone", "Asia/Shanghai"),
                        inviteeUserIds = stringList("invitee_user_ids").orEmpty(),
                        repeatType = args.optString("repeat_type", "None"),
                        e2eeRequired = settingsStore.state.value.e2eeDefault,
                        disableCameraOnJoin = if (args.has("disable_camera_on_join")) args.optBoolean("disable_camera_on_join") else null,
                        disableMicrophoneOnJoin = if (args.has("disable_microphone_on_join")) args.optBoolean("disable_microphone_on_join") else null,
                        allowEarlyJoin = if (args.has("allow_early_join")) args.optBoolean("allow_early_join") else null,
                        repeatEndDateSeconds = args.optLong("repeat_end_seconds", 0L),
                        repeatTimes = args.optInt("repeat_times", 0),
                        repeatUnit = args.optString("repeat_unit"),
                        repeatInterval = args.optInt("repeat_interval", 0),
                        repeatDaysOfWeek = intList("repeat_days_of_week"),
                    )
                    if (authRev != httpClient.currentAuthRevision()) return@launch
                    val done = catalogCoordinator.completeWriteOperation(authRev, writeId, res is ApiResult.Success)
                    if (done.shouldRefreshUpcoming) refreshMeetings()
                    if (!isCurrent()) return@launch
                    when (res) {
                        is ApiResult.Success -> complete(true, AppStrings.get(S.app_assistant_meeting_booked, res.data.title, res.data.id))
                        is ApiResult.Failure -> complete(false, formatApiError(AppStrings.get(S.app_err_prefix_book_meeting), res.error))
                    }
                }
                "update_scheduled_meeting" -> {
                    val writeId = catalogCoordinator.beginWriteOperation(authRev)
                    if (writeId == null) {
                        complete(false, AppStrings.get(S.app_schedule_write_busy))
                        return@launch
                    }
                    val meetingId = args.optString("meeting_id")
                    val res = httpClient.updateMeeting(
                        meetingId = meetingId,
                        title = if (args.has("title")) args.optString("title") else null,
                        scheduledTimeSeconds = if (args.has("scheduled_time_seconds")) args.optLong("scheduled_time_seconds") else null,
                        durationSeconds = if (args.has("duration_minutes")) args.optInt("duration_minutes") * 60L else null,
                        password = if (args.has("password")) args.optString("password") else null,
                        timeZone = if (args.has("time_zone")) args.optString("time_zone") else null,
                        repeatType = if (args.has("repeat_type")) args.optString("repeat_type") else null,
                        inviteeUserIds = stringList("invitee_user_ids"),
                        disableCameraOnJoin = if (args.has("disable_camera_on_join")) args.optBoolean("disable_camera_on_join") else null,
                        disableMicrophoneOnJoin = if (args.has("disable_microphone_on_join")) args.optBoolean("disable_microphone_on_join") else null,
                        allowEarlyJoin = if (args.has("allow_early_join")) args.optBoolean("allow_early_join") else null,
                        repeatEndDateSeconds = args.optLong("repeat_end_seconds", 0L),
                        repeatTimes = args.optInt("repeat_times", 0),
                        repeatUnit = args.optString("repeat_unit"),
                        repeatInterval = args.optInt("repeat_interval", 0),
                        repeatDaysOfWeek = intList("repeat_days_of_week"),
                    )
                    if (authRev != httpClient.currentAuthRevision()) return@launch
                    val done = catalogCoordinator.completeWriteOperation(authRev, writeId, res is ApiResult.Success)
                    if (done.shouldRefreshUpcoming) refreshMeetings()
                    if (!isCurrent()) return@launch
                    when (res) {
                        is ApiResult.Success -> complete(true, AppStrings.get(S.app_assistant_meeting_updated, meetingId))
                        is ApiResult.Failure -> complete(false, formatApiError(AppStrings.get(S.app_err_prefix_update_booked_meeting), res.error))
                    }
                }
                "cancel_scheduled_meeting" -> {
                    val meetingId = args.optString("meeting_id").trim()
                    val writeId = catalogCoordinator.beginWriteOperation(authRev)
                    if (writeId == null) {
                        complete(false, AppStrings.get(S.app_schedule_write_busy))
                        return@launch
                    }
                    val activeLocally = isLocallyActiveMeeting(meetingId)
                    val res = httpClient.cancelMeeting(meetingId)
                    if (authRev != httpClient.currentAuthRevision()) return@launch
                    val done = catalogCoordinator.completeWriteOperation(authRev, writeId, res is ApiResult.Success)
                    if (res is ApiResult.Success) {
                        if (activeLocally) {
                            stopHostRefresh()
                            meetingEngine.leaveRoom()
                            stopOverlayAnnotationIfRunning()
                            catalogCoordinator.setActiveMeeting(authRev, "", "")
                        }
                        mutableUiState.update { state ->
                            state.copy(
                                meetings = removeEndedMeetingFromList(state.meetings, meetingId),
                                activeMeetingId = if (activeLocally) "" else state.activeMeetingId,
                                activeMeetingCode = if (activeLocally) "" else state.activeMeetingCode,
                                activeLiveKit = if (activeLocally) null else state.activeLiveKit,
                                isActiveMeetingHost = if (activeLocally) false else state.isActiveMeetingHost,
                            )
                        }
                    }
                    if (done.shouldRefreshUpcoming) refreshMeetings()
                    if (!isCurrent()) return@launch
                    when (res) {
                        is ApiResult.Success -> complete(true, AppStrings.get(S.app_assistant_meeting_cancelled, meetingId))
                        is ApiResult.Failure -> complete(false, formatApiError(AppStrings.get(S.app_err_prefix_cancel_booking), res.error))
                    }
                }
                "manage_contact_group" -> {
                    val act = args.optString("action")
                    val groupId = args.optString("group_id")
                    val name = args.optString("name")
                    val sortOrder = when (act) {
                        "create" -> mutableUiState.value.contactGroups.size + 1
                        "reorder" -> args.optInt("sort_order", 0)
                        else -> 0
                    }
                    val res = httpClient.manageContactGroup(action = act, groupId = groupId, name = name, sortOrder = sortOrder)
                    if (authRev != httpClient.currentAuthRevision()) return@launch
                    when (res) {
                        is ApiResult.Success -> {
                            if (res.data.isNotEmpty()) {
                                mutableUiState.update { it.copy(contactGroups = res.data) }
                            }
                            refreshContacts(includeRequests = false)
                            if (isCurrent()) complete(true, AppStrings.get(S.app_assistant_group_action_done, act))
                        }
                        is ApiResult.Failure -> if (isCurrent()) complete(false, formatApiError(AppStrings.get(S.app_err_prefix_group_action), res.error))
                    }
                }
                "update_contact_relation" -> {
                    val act = args.optString("action", "update")
                    val targetId = args.optString("target_user_id")
                    val displayName = args.optString("display_name").ifBlank { targetId }
                    val res = if (act == "remove") {
                        httpClient.removeContactRelation(targetId)
                    } else {
                        httpClient.upsertContactRelation(
                            targetUserId = targetId,
                            remark = if (args.has("remark")) args.optString("remark") else null,
                            isFavorite = if (args.has("is_favorite")) args.optBoolean("is_favorite") else null,
                            isBlocked = if (args.has("is_blocked")) args.optBoolean("is_blocked") else null,
                            groupIds = stringList("group_ids"),
                        )
                    }
                    if (authRev != httpClient.currentAuthRevision()) return@launch
                    when (res) {
                        is ApiResult.Success -> {
                            refreshContacts(includeRequests = false)
                            if (isCurrent()) {
                                complete(
                                    true,
                                    AppStrings.get(
                                        if (act == "remove") S.app_assistant_contact_removed else S.app_assistant_contact_updated,
                                        displayName
                                    )
                                )
                            }
                        }
                        is ApiResult.Failure -> if (isCurrent()) complete(false, formatApiError(AppStrings.get(S.app_err_prefix_update_contact), res.error))
                    }
                }
                "manage_contact_request" -> {
                    when (val act = args.optString("action")) {
                        "accept", "reject" -> {
                            val reqId = args.optString("request_id")
                            val peerName = args.optString("peer_name").ifBlank { reqId }
                            val accept = act == "accept"
                            val res = httpClient.handleContactRequest(reqId, accept)
                            if (authRev != httpClient.currentAuthRevision()) return@launch
                            when (res) {
                                is ApiResult.Success -> {
                                    refreshContacts(includeRequests = true)
                                    if (isCurrent()) {
                                        complete(
                                            true,
                                            AppStrings.get(
                                                if (accept) S.app_assistant_contact_req_accepted else S.app_assistant_contact_req_rejected,
                                                peerName
                                            )
                                        )
                                    }
                                }
                                is ApiResult.Failure -> if (isCurrent()) complete(false, formatApiError(AppStrings.get(S.app_err_prefix_handle_contact_req), res.error))
                            }
                        }
                        "send" -> {
                            val greeting = args.optString("greeting")
                            var targetId = args.optString("target_user_id").trim()
                            var displayName = args.optString("display_name").ifBlank { targetId }
                            if (targetId.isEmpty()) {
                                val keyword = args.optString("account_or_keyword").trim()
                                when (val lookup = httpClient.searchDirectory(keyword = keyword, limit = 20L)) {
                                    is ApiResult.Failure -> {
                                        if (isCurrent()) complete(false, formatApiError(AppStrings.get(S.app_err_prefix_search_contact), lookup.error))
                                        return@launch
                                    }
                                    is ApiResult.Success -> {
                                        if (authRev != httpClient.currentAuthRevision()) return@launch
                                        val matches = lookup.data.filter { c ->
                                            c.userId.equals(keyword, ignoreCase = true) ||
                                                c.account.equals(keyword, ignoreCase = true) ||
                                                c.email.equals(keyword, ignoreCase = true) ||
                                                c.employeeNo.equals(keyword, ignoreCase = true)
                                        }
                                        if (matches.size != 1) {
                                            if (isCurrent()) {
                                                complete(
                                                    false,
                                                    AppStrings.get(
                                                        if (matches.isEmpty()) S.app_assistant_user_not_found else S.app_assistant_user_ambiguous
                                                    )
                                                )
                                            }
                                            return@launch
                                        }
                                        val recipient = matches.first()
                                        if (recipient.userId == mutableUiState.value.currentUser?.userId) {
                                            if (isCurrent()) complete(false, AppStrings.get(S.app_assistant_cannot_add_self))
                                            return@launch
                                        }
                                        if (mutableUiState.value.contacts.any { it.userId == recipient.userId }) {
                                            if (isCurrent()) complete(false, AppStrings.get(S.app_assistant_already_contact, recipient.name))
                                            return@launch
                                        }
                                        targetId = recipient.userId
                                        displayName = recipient.name.ifBlank { recipient.userId }
                                    }
                                }
                            }
                            val res = httpClient.sendContactRequest(targetId, greeting)
                            if (authRev != httpClient.currentAuthRevision()) return@launch
                            when (res) {
                                is ApiResult.Success -> {
                                    refreshContacts(includeRequests = true)
                                    if (isCurrent()) complete(true, AppStrings.get(S.app_assistant_contact_req_sent, displayName))
                                }
                                is ApiResult.Failure -> if (isCurrent()) complete(false, formatApiError(AppStrings.get(S.app_err_prefix_send_contact_req), res.error))
                            }
                        }
                        else -> complete(false, AppStrings.get(S.app_assistant_unsupported_contact_req_action))
                    }
                }
                "update_my_profile" -> {
                    val nickname = if (args.has("nickname")) args.optString("nickname") else null
                    val signature = if (args.has("signature")) args.optString("signature") else null
                    val email = if (args.has("email")) args.optString("email") else null
                    val phone = if (args.has("phone")) args.optString("phone") else null
                    val res = httpClient.updateUserProfile(nickname = nickname, signature = signature, email = email, phone = phone)
                    if (authRev != httpClient.currentAuthRevision()) return@launch
                    when (res) {
                        is ApiResult.Success -> {
                            val detail = res.data
                            val resolvedNick = detail.nickname.trim()
                            if (resolvedNick.isNotEmpty()) credentialStore.updateDisplayName(resolvedNick)
                            mutableUiState.update { state ->
                                state.copy(
                                    userProfile = detail,
                                    currentUser = if (resolvedNick.isNotEmpty()) state.currentUser?.copy(nickname = resolvedNick) else state.currentUser,
                                    savedMeta = if (resolvedNick.isNotEmpty()) state.savedMeta.copy(displayName = resolvedNick) else state.savedMeta,
                                )
                            }
                            if (isCurrent()) complete(true, AppStrings.get(S.app_assistant_profile_updated))
                        }
                        is ApiResult.Failure -> if (isCurrent()) complete(false, formatApiError(AppStrings.get(S.app_err_prefix_update_profile), res.error))
                    }
                }
                "call_contact" -> {
                    val targetId = args.optString("target_user_id").trim()
                    val displayName = args.optString("display_name").ifBlank { targetId }
                    val mediaType = CallMediaType.fromWire(args.optString("media_type", "video"))
                    if (!inMeeting) {
                        if (targetId.isEmpty()) {
                            complete(false, AppStrings.get(S.app_assistant_user_not_found))
                            return@launch
                        }
                        startDirectCallInternal(
                            calleeUserId = targetId,
                            mediaType = mediaType,
                            displayNameOverride = displayName,
                        ) { ok, msg ->
                            if (isCurrent()) complete(ok, msg)
                        }
                        return@launch
                    }
                    val activeMeetingId = mutableUiState.value.activeMeetingId
                    if (activeMeetingId.isBlank()) {
                        complete(false, AppStrings.get(S.app_assistant_no_active_meeting_to_invite))
                        return@launch
                    }
                    val res = httpClient.startCall(
                        calleeUserId = targetId,
                        mode = CallMode.MeetingInvite,
                        mediaType = mediaType,
                        meetingId = activeMeetingId,
                        e2eeRequired = meetingEngine.uiState.value.e2eeEnabled,
                    )
                    if (authRev != httpClient.currentAuthRevision()) return@launch
                    when (res) {
                        is ApiResult.Success -> if (isCurrent()) complete(true, AppStrings.get(S.app_assistant_meeting_invite_sent, displayName))
                        is ApiResult.Failure -> if (isCurrent()) complete(false, formatApiError(AppStrings.get(S.app_err_prefix_send_meeting_invite), res.error))
                    }
                }
                else -> complete(false, AppStrings.get(S.app_assistant_unsupported_action))
            }
        }
    }

    fun refreshMeetings() {
        val st = mutableUiState.value
        if (!st.isAuthenticated) return

        val authRev = httpClient.currentAuthRevision()
        val listGen = catalogCoordinator.beginUpcomingRefresh(authRev) ?: return
        mutableUiState.update { it.copy(meetingsLoading = true) }
        sessionScope.launch {
            val res = httpClient.getMeetings()
            if (authRev != httpClient.currentAuthRevision()) return@launch
            val done = catalogCoordinator.completeUpcomingRefresh(authRev, listGen, res is ApiResult.Success)
            if (!done.accepted || done.ignoredStale) return@launch
            when (res) {
                is ApiResult.Success -> {
                    if (done.commitSnapshot) {
                        mutableUiState.update {
                            it.copy(meetings = res.data, meetingsLoading = false)
                        }
                    } else if (done.deferredDueToWrite) {
                        mutableUiState.update { it.copy(meetingsLoading = false) }
                    }
                }
                is ApiResult.Failure -> {
                    mutableUiState.update {
                        it.copy(
                            meetingsLoading = false,
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_refresh_meetings), res.error),
                            statusIsError = true
                        )
                    }
                }
            }
        }
    }

    fun createImmediateMeeting() {
        val st = mutableUiState.value
        if (st.actionBusy) return

        val displayName = st.currentUser?.displayName?.takeIf { it.isNotBlank() }
        val title = if (displayName != null) {
            AppStrings.get(S.app_quick_meeting_title_named, displayName)
        } else {
            AppStrings.get(S.app_quick_meeting_title_mine)
        }
        executeImmediateMeetingJoin(title = title, durationSeconds = 3600L)
    }

    fun startWirelessShareQuickMeeting() {
        val st = mutableUiState.value
        if (st.actionBusy) return
        val displayName = st.currentUser?.displayName?.takeIf { it.isNotBlank() }
        val title = if (displayName != null) {
            AppStrings.get(S.app_quick_meeting_title_named, displayName)
        } else {
            AppStrings.get(S.app_quick_meeting_title_mine)
        }
        val nonce = nextNonZeroNonce()
        mutablePendingWirelessShareNonce.value = nonce
        executeImmediateMeetingJoin(
            title = title,
            durationSeconds = 3600L,
            camOn = false,
            onOutcome = { ok, _ ->
                if (!ok && mutablePendingWirelessShareNonce.value == nonce) {
                    mutablePendingWirelessShareNonce.value = 0L
                }
            },
        )
    }

    fun joinMeetingAndWirelessShare(
        meetingId: String,
        password: String,
        micOn: Boolean,
        enableE2ee: Boolean,
        e2eeKey: String,
    ) {
        val nonce = nextNonZeroNonce()
        mutablePendingWirelessShareNonce.value = nonce
        executeJoinMeeting(
            meetingId = meetingId,
            password = password,
            titleOverride = null,
            micOn = micOn,
            camOn = false,
            enableE2ee = enableE2ee.takeIf { it || settingsStore.state.value.e2eeDefault } ?: false,
            e2eeKey = e2eeKey,
            displayNameOverride = null,
            onOutcome = { ok, _ ->
                if (!ok && mutablePendingWirelessShareNonce.value == nonce) {
                    mutablePendingWirelessShareNonce.value = 0L
                }
            },
        )
    }

    private fun executeImmediateMeetingJoin(
        title: String,
        durationSeconds: Long = 3600L,
        micOn: Boolean? = null,
        camOn: Boolean? = null,
        displayNameOverride: String? = null,
        onOutcome: ((Boolean, String) -> Unit)? = null,
    ) {
        val st = mutableUiState.value
        if (st.actionBusy) {
            onOutcome?.invoke(false, AppStrings.get(S.app_meeting_op_busy))
            return
        }
        if (meetingEngine.uiState.value.hasActiveMeeting) {
            val msg = AppStrings.get(S.app_meeting_already_in_short)
            mutableUiState.update { it.copy(statusMessage = msg, statusIsError = true) }
            onOutcome?.invoke(false, msg)
            return
        }
        if (settingsStore.state.value.e2eeDefault && (meetingKey == null || meetingKey!!.isEmpty())) {
            val msg = AppStrings.get(S.app_meeting_e2ee_default_key_missing)
            mutableUiState.update { it.copy(statusMessage = msg, statusIsError = true) }
            onOutcome?.invoke(false, msg)
            return
        }
        val authRev = httpClient.currentAuthRevision()
        mutableUiState.update { it.copy(actionBusy = true, statusMessage = null, statusIsError = false) }
        sessionScope.launch {
            when (val res = httpClient.createImmediateMeeting(
                title = title,
                durationSeconds = durationSeconds,
                e2eeRequired = settingsStore.state.value.e2eeDefault,
            )) {
                is ApiResult.Success -> {
                    if (authRev != httpClient.currentAuthRevision()) return@launch
                    if (meetingEngine.uiState.value.hasActiveMeeting) {
                        mutableUiState.update { it.copy(actionBusy = false) }
                        onOutcome?.invoke(false, AppStrings.get(S.app_meeting_cannot_start_duplicate))
                        return@launch
                    }
                    val creds = res.data
                    val code = formatMeetingCode(creds.meetingId)
                    catalogCoordinator.setActiveMeeting(authRev, creds.meetingId, code)
                    mutableUiState.update {
                        it.copy(
                            actionBusy = false,
                            activeMeetingId = creds.meetingId,
                            activeMeetingTitle = title,
                            activeMeetingCode = code,
                            activeLiveKit = creds,
                            isActiveMeetingHost = true,
                            endingMeetingBusy = false,
                            meetingEndedNotice = null
                        )
                    }
                    refreshMeetings()
                    val admissionError = startRealMeetingWithCredentials(
                        credentials = creds,
                        title = title,
                        code = code,
                        autoMicOverride = micOn,
                        autoCamOverride = camOn,
                        localDisplayNameOverride = displayNameOverride,
                        initialHostUserId = st.currentUser?.userId,
                    )
                    if (admissionError != null) {
                        onOutcome?.invoke(false, admissionError)
                    } else {
                        onOutcome?.invoke(true, AppStrings.get(S.app_assistant_entering_quick_meeting, title, creds.meetingId))
                    }
                }
                is ApiResult.Failure -> {
                    if (authRev != httpClient.currentAuthRevision()) return@launch
                    val err = formatApiError(AppStrings.get(S.app_err_prefix_start_meeting), res.error)
                    mutableUiState.update {
                        it.copy(
                            actionBusy = false,
                            statusMessage = err,
                            statusIsError = true
                        )
                    }
                    onOutcome?.invoke(false, err)
                }
            }
        }
    }

    fun joinMeeting(
        meetingId: String,
        password: String,
        micOn: Boolean? = null,
        camOn: Boolean? = null,
        enableE2ee: Boolean? = null,
        e2eeKey: String? = null
    ) {
        executeJoinMeeting(
            meetingId = meetingId,
            password = password,
            titleOverride = null,
            micOn = micOn,
            camOn = camOn,
            enableE2ee = enableE2ee,
            e2eeKey = e2eeKey,
            displayNameOverride = null,
            onOutcome = null,
        )
    }

    private fun executeJoinMeeting(
        meetingId: String,
        password: String,
        titleOverride: String?,
        micOn: Boolean?,
        camOn: Boolean?,
        enableE2ee: Boolean?,
        e2eeKey: String?,
        displayNameOverride: String?,
        onOutcome: ((Boolean, String) -> Unit)?,
    ) {
        val cleanedId = normalizeMeetingId(meetingId)
        if (cleanedId.isEmpty()) {
            val msg = AppStrings.get(S.app_meeting_invalid_code)
            mutableUiState.update { it.copy(statusMessage = msg, statusIsError = true) }
            onOutcome?.invoke(false, msg)
            return
        }
        val st = mutableUiState.value
        val existing = st.meetings.firstOrNull {
            normalizeMeetingId(it.id) == cleanedId || normalizeMeetingId(it.meetingCode) == cleanedId
        }
        if (isLocallyActiveMeeting(cleanedId) || (existing != null && isLocallyActiveMeeting(existing.id))) {
            mutableUiState.update { it.copy(statusMessage = null, statusIsError = false, meetingEndedNotice = null) }
            mutableNavEvents.tryEmit(AppNavEvent.NavigateMeeting)
            onOutcome?.invoke(true, AppStrings.get(S.app_assistant_returned_to_meeting))
            return
        }
        if (meetingEngine.uiState.value.hasActiveMeeting) {
            val msg = AppStrings.get(S.app_meeting_other_in_progress)
            mutableUiState.update { it.copy(statusMessage = msg, statusIsError = true) }
            onOutcome?.invoke(false, msg)
            return
        }
        if (st.actionBusy) {
            onOutcome?.invoke(false, AppStrings.get(S.app_meeting_join_busy))
            return
        }

        val resolvedTitle = titleOverride?.takeIf { it.isNotBlank() }
            ?: existing?.title
            ?: AppStrings.get(S.app_meeting_fallback_title_with_id, cleanedId)
        val resolvedCode = existing?.meetingCode ?: formatMeetingCode(cleanedId)
        val selfId = st.currentUser?.userId.orEmpty()
        val initialIsHost = existing != null && selfId.isNotEmpty() &&
            (existing.hostUserId == selfId || existing.creatorUserId == selfId)

        val trimmedKey = e2eeKey?.trim()
        if (!trimmedKey.isNullOrEmpty() && !validMeetingKey(trimmedKey)) {
            val msg = AppStrings.get(S.app_meeting_key_invalid_ascii)
            mutableUiState.update { it.copy(statusMessage = msg, statusIsError = true) }
            onOutcome?.invoke(false, msg)
            return
        }
        val effectiveE2ee = enableE2ee ?: settingsStore.state.value.e2eeDefault
        val keyBytesSnapshot = when {
            !trimmedKey.isNullOrEmpty() -> trimmedKey.toByteArray(Charsets.US_ASCII)
            effectiveE2ee -> meetingKey?.copyOf()
            else -> null
        }
        if (effectiveE2ee && (keyBytesSnapshot == null || keyBytesSnapshot.isEmpty())) {
            val msg = AppStrings.get(S.app_meeting_e2ee_key_required)
            mutableUiState.update { it.copy(statusMessage = msg, statusIsError = true) }
            onOutcome?.invoke(false, msg)
            return
        }

        val authRev = httpClient.currentAuthRevision()
        mutableUiState.update { it.copy(actionBusy = true, statusMessage = null, statusIsError = false) }
        sessionScope.launch {
            when (val res = httpClient.joinMeetingAndGetToken(existing?.id ?: cleanedId, password.trim())) {
                is ApiResult.Success -> {
                    if (authRev != httpClient.currentAuthRevision()) {
                        keyBytesSnapshot?.fill(0)
                        return@launch
                    }
                    if (meetingEngine.uiState.value.hasActiveMeeting) {
                        keyBytesSnapshot?.fill(0)
                        mutableUiState.update { it.copy(actionBusy = false) }
                        onOutcome?.invoke(false, AppStrings.get(S.app_meeting_cannot_join_duplicate))
                        return@launch
                    }
                    val creds = res.data
                    val code = formatMeetingCode(creds.meetingId)
                    catalogCoordinator.setActiveMeeting(authRev, creds.meetingId, code)
                    mutableUiState.update {
                        it.copy(
                            actionBusy = false,
                            activeMeetingId = creds.meetingId,
                            activeMeetingTitle = resolvedTitle,
                            activeMeetingCode = code,
                            activeLiveKit = creds,
                            isActiveMeetingHost = initialIsHost,
                            meetingEndedNotice = null,
                            endingMeetingBusy = false
                        )
                    }
                    val admissionError = startRealMeetingWithCredentials(
                        credentials = creds,
                        title = resolvedTitle,
                        code = code,
                        autoMicOverride = micOn,
                        autoCamOverride = camOn,
                        enableE2eeOverride = effectiveE2ee,
                        e2eeKeyOverride = keyBytesSnapshot,
                        localDisplayNameOverride = displayNameOverride,
                        initialHostUserId = existing?.let { it.hostUserId.ifBlank { it.creatorUserId } },
                    )
                    if (admissionError != null) {
                        onOutcome?.invoke(false, admissionError)
                    } else {
                        onOutcome?.invoke(true, AppStrings.get(S.app_assistant_joining_meeting, resolvedTitle, creds.meetingId))
                    }
                }
                is ApiResult.Failure -> {
                    keyBytesSnapshot?.fill(0)
                    val err = formatApiError(AppStrings.get(S.app_err_prefix_join_meeting), res.error)
                    mutableUiState.update {
                        it.copy(
                            actionBusy = false,
                            statusMessage = err,
                            statusIsError = true
                        )
                    }
                    onOutcome?.invoke(false, err)
                }
            }
        }
    }

    fun bookMeeting(
        title: String,
        delayMinutes: Int,
        durationMinutes: Int,
        password: String,
        repeatType: String = "None",
        inviteeUserIds: List<String> = emptyList(),
        e2eeRequired: Boolean = settingsStore.state.value.e2eeDefault
    ) {
        val st = mutableUiState.value
        if (st.actionBusy) return
        val finalTitle = title.trim().ifBlank {
            AppStrings.get(
                S.app_scheduled_meeting_default_title,
                st.currentUser?.displayName?.takeIf { it.isNotBlank() } ?: "Cohavora"
            )
        }
        val safeDuration = durationMinutes.coerceIn(15, 240)
        val safeDelay = delayMinutes.coerceAtLeast(1)
        val cleanRepeat = repeatType.trim().ifBlank { "None" }
        val cleanInvitees = inviteeUserIds.map { it.trim() }.filter { it.isNotEmpty() }.distinct()
        val scheduledEpochSec = (System.currentTimeMillis() / 1000L) + safeDelay * 60L

        val authRev = httpClient.currentAuthRevision()
        val writeId = catalogCoordinator.beginWriteOperation(authRev) ?: return
        mutableUiState.update { it.copy(actionBusy = true, statusMessage = null, statusIsError = false) }
        sessionScope.launch {
            val res = httpClient.bookMeeting(
                title = finalTitle,
                scheduledTimeSeconds = scheduledEpochSec,
                durationSeconds = safeDuration * 60L,
                password = password.trim(),
                inviteeUserIds = cleanInvitees,
                repeatType = cleanRepeat,
                e2eeRequired = e2eeRequired
            )
            if (authRev != httpClient.currentAuthRevision()) return@launch
            val writeDone = catalogCoordinator.completeWriteOperation(authRev, writeId, res is ApiResult.Success)
            if (writeDone.ignoredStale) return@launch
            when (res) {
                is ApiResult.Success -> {
                    mutableUiState.update {
                        it.copy(
                            actionBusy = false,
                            statusMessage = AppStrings.get(S.app_meeting_booked_status, res.data.title),
                            statusIsError = false
                        )
                    }
                    if (writeDone.shouldRefreshUpcoming) refreshMeetings()
                }
                is ApiResult.Failure -> {
                    mutableUiState.update {
                        it.copy(
                            actionBusy = false,
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_book_meeting), res.error),
                            statusIsError = true
                        )
                    }
                    if (writeDone.shouldRefreshUpcoming) refreshMeetings()
                }
            }
        }
    }

    fun refreshMeetingDetail(meetingId: String) {
        val st = mutableUiState.value
        val cleanId = normalizeMeetingId(meetingId)
        if (!st.isAuthenticated || cleanId.isEmpty()) return
        val authRev = httpClient.currentAuthRevision()
        val detailGen = catalogCoordinator.beginDetailRefresh(authRev, cleanId) ?: return
        sessionScope.launch {
            val res = httpClient.getMeeting(cleanId)
            if (authRev != httpClient.currentAuthRevision()) return@launch
            val done = catalogCoordinator.completeDetailRefresh(authRev, cleanId, detailGen, res is ApiResult.Success)
            if (!done.accepted || done.ignoredStale || !done.commitSnapshot) return@launch
            when (res) {
                is ApiResult.Success -> {
                    val detail = res.data
                    mutableUiState.update { state ->
                        val next = state.meetings.map { item ->
                            if (normalizeMeetingId(item.id) == normalizeMeetingId(detail.id)) detail else item
                        }
                        state.copy(meetings = next)
                    }
                }
                is ApiResult.Failure -> Unit
            }
        }
    }

    fun updateScheduledMeeting(
        meetingId: String,
        title: String,
        delayMinutes: Int,
        durationMinutes: Int,
        password: String,
        repeatType: String = "None",
        inviteeUserIds: List<String> = emptyList()
    ) {
        val st = mutableUiState.value
        val cleanId = meetingId.trim()
        if (cleanId.isEmpty() || st.actionBusy) return
        val finalTitle = title.trim().ifBlank { AppStrings.get(S.app_default_meeting_title) }
        val safeDuration = durationMinutes.coerceIn(15, 240)
        val safeDelay = delayMinutes.coerceAtLeast(1)
        val cleanRepeat = repeatType.trim().ifBlank { "None" }
        val cleanInvitees = inviteeUserIds.map { it.trim() }.filter { it.isNotEmpty() }.distinct()
        val scheduledEpochSec = (System.currentTimeMillis() / 1000L) + safeDelay * 60L

        val authRev = httpClient.currentAuthRevision()
        val writeId = catalogCoordinator.beginWriteOperation(authRev) ?: return
        mutableUiState.update { it.copy(actionBusy = true, statusMessage = null, statusIsError = false) }
        sessionScope.launch {
            val res = httpClient.updateMeeting(
                meetingId = cleanId,
                title = finalTitle,
                scheduledTimeSeconds = scheduledEpochSec,
                durationSeconds = safeDuration * 60L,
                password = password.trim(),
                timeZone = "Asia/Shanghai",
                repeatType = cleanRepeat,
                inviteeUserIds = cleanInvitees
            )
            if (authRev != httpClient.currentAuthRevision()) return@launch
            val writeDone = catalogCoordinator.completeWriteOperation(authRev, writeId, res is ApiResult.Success)
            if (writeDone.ignoredStale) return@launch
            when (res) {
                is ApiResult.Success -> {
                    mutableUiState.update {
                        it.copy(
                            actionBusy = false,
                            statusMessage = AppStrings.get(S.app_meeting_updated_status, finalTitle),
                            statusIsError = false
                        )
                    }
                    if (writeDone.shouldRefreshUpcoming) refreshMeetings()
                }
                is ApiResult.Failure -> {
                    mutableUiState.update {
                        it.copy(
                            actionBusy = false,
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_update_booking), res.error),
                            statusIsError = true
                        )
                    }
                    if (writeDone.shouldRefreshUpcoming) refreshMeetings()
                }
            }
        }
    }

    fun cancelScheduledMeeting(meetingId: String) {
        val st = mutableUiState.value
        val cleanId = meetingId.trim()
        if (cleanId.isEmpty() || st.actionBusy) return
        val activeLocally = isLocallyActiveMeeting(cleanId)

        val authRev = httpClient.currentAuthRevision()
        val writeId = catalogCoordinator.beginWriteOperation(authRev) ?: return
        mutableUiState.update { it.copy(actionBusy = true, statusMessage = null, statusIsError = false) }
        sessionScope.launch {
            val res = httpClient.cancelMeeting(cleanId)
            if (authRev != httpClient.currentAuthRevision()) return@launch
            val writeDone = catalogCoordinator.completeWriteOperation(authRev, writeId, res is ApiResult.Success)
            if (writeDone.ignoredStale) return@launch
            when (res) {
                is ApiResult.Success -> {
                    if (activeLocally) {
                        stopHostRefresh()
                        meetingEngine.leaveRoom()
                        stopOverlayAnnotationIfRunning()
                        catalogCoordinator.setActiveMeeting(authRev, "", "")
                    }
                    mutableUiState.update {
                        it.copy(
                            actionBusy = false,
                            meetings = removeEndedMeetingFromList(it.meetings, cleanId),
                            activeMeetingId = if (activeLocally) "" else it.activeMeetingId,
                            activeMeetingCode = if (activeLocally) "" else it.activeMeetingCode,
                            activeLiveKit = if (activeLocally) null else it.activeLiveKit,
                            isActiveMeetingHost = if (activeLocally) false else it.isActiveMeetingHost,
                            statusMessage = AppStrings.get(S.app_meeting_cancelled_status),
                            statusIsError = false
                        )
                    }
                    if (writeDone.shouldRefreshUpcoming) refreshMeetings()
                }
                is ApiResult.Failure -> {
                    mutableUiState.update {
                        it.copy(
                            actionBusy = false,
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_cancel_booking), res.error),
                            statusIsError = true
                        )
                    }
                    if (writeDone.shouldRefreshUpcoming) refreshMeetings()
                }
            }
        }
    }

    fun leaveActiveMeeting() {
        val st = mutableUiState.value
        val meetingId = st.activeMeetingId
        val authRev = httpClient.currentAuthRevision()
        stopHostRefresh()
        catalogCoordinator.setActiveMeeting(authRev, "", "")
        meetingEngine.leaveRoom()
        stopOverlayAnnotationIfRunning()
        mutableUiState.update {
            it.copy(
                activeMeetingId = "",
                activeMeetingCode = "",
                activeLiveKit = null,
                isActiveMeetingHost = false,
                endingMeetingBusy = false
            )
        }
        if (!st.isAuthenticated) {
            mutableNavEvents.tryEmit(AppNavEvent.NavigateLogin)
            return
        }
        if (meetingId.isNotEmpty()) {
            sessionScope.launch {
                runSuspendCatching { httpClient.leaveMeeting(meetingId) }
                if (authRev == httpClient.currentAuthRevision()) refreshMeetings()
            }
        }
    }

    fun endActiveMeetingForAll(onFinished: () -> Unit = {}) {
        val st = mutableUiState.value
        val meetingId = st.activeMeetingId
        if (st.endingMeetingBusy) return
        if (meetingId.isEmpty()) {
            meetingEngine.leaveRoom()
            stopOverlayAnnotationIfRunning()
            onFinished()
            return
        }
        val authRev = httpClient.currentAuthRevision()

        val writeId = catalogCoordinator.beginWriteOperation(authRev) ?: return
        mutableUiState.update { it.copy(endingMeetingBusy = true) }
        sessionScope.launch {
            val res = httpClient.cancelOrEndMeeting(meetingId, endAll = true)
            if (authRev != httpClient.currentAuthRevision()) return@launch
            val writeDone = catalogCoordinator.completeWriteOperation(authRev, writeId, res is ApiResult.Success)
            when (res) {
                is ApiResult.Success -> {
                    Log.i(E2E_LOG_TAG, "[Meeting] endMeeting ok meetingId=$meetingId")
                    stopHostRefresh()
                    catalogCoordinator.setActiveMeeting(authRev, "", "")
                    meetingEngine.leaveRoom()
                    stopOverlayAnnotationIfRunning()
                    mutableUiState.update {
                        it.copy(
                            activeMeetingId = "",
                            activeMeetingCode = "",
                            activeLiveKit = null,
                            isActiveMeetingHost = false,
                            endingMeetingBusy = false,
                            meetings = removeEndedMeetingFromList(it.meetings, meetingId),
                            statusMessage = AppStrings.get(S.app_meeting_ended_all_status),
                            statusIsError = false
                        )
                    }
                    if (!writeDone.ignoredStale && writeDone.shouldRefreshUpcoming) refreshMeetings()
                    onFinished()
                }
                is ApiResult.Failure -> {
                    Log.w(E2E_LOG_TAG, "[Meeting] endMeeting failed meetingId=$meetingId code=${res.error.code}")
                    val msg = formatApiError(AppStrings.get(S.app_err_prefix_end_meeting_all), res.error)
                    mutableUiState.update {
                        it.copy(
                            endingMeetingBusy = false,
                            statusMessage = msg,
                            statusIsError = true
                        )
                    }
                    meetingEngine.showBanner(msg)
                }
            }
        }
    }

    private var hostRefreshJob: kotlinx.coroutines.Job? = null
    private var hostRefreshGeneration = 0L

    private fun stopHostRefresh() {
        ++hostRefreshGeneration
        hostRefreshJob?.cancel()
        hostRefreshJob = null
    }

    private fun refreshActiveMeetingHostRole(meetingId: String) {
        stopHostRefresh()
        val selfId = mutableUiState.value.currentUser?.userId.orEmpty()
        if (meetingId.isBlank() || selfId.isBlank()) return
        val pollGen = hostRefreshGeneration
        val authRev = httpClient.currentAuthRevision()
        hostRefreshJob = sessionScope.launch {
            while (isActive &&
                pollGen == hostRefreshGeneration &&
                authRev == httpClient.currentAuthRevision() &&
                mutableUiState.value.activeMeetingId == meetingId
            ) {
                val response = httpClient.getMeeting(meetingId)
                if (!isActive ||
                    pollGen != hostRefreshGeneration ||
                    authRev != httpClient.currentAuthRevision() ||
                    mutableUiState.value.activeMeetingId != meetingId
                ) {
                    return@launch
                }
                val detail = (response as? ApiResult.Success)?.data
                val host = detail?.run { hostUserId.ifBlank { creatorUserId } }.orEmpty()
                if (detail == null || host.isBlank()) {
                    kotlinx.coroutines.delay(hostRefreshIntervalMs)
                    continue
                }
                var applied = false
                mutableUiState.update { state ->
                    if (state.activeMeetingId != meetingId ||
                        pollGen != hostRefreshGeneration ||
                        authRev != httpClient.currentAuthRevision()
                    ) {
                        state
                    } else {
                        applied = true
                        state.copy(
                            isActiveMeetingHost = host == selfId,
                            activeMeetingTitle = detail.title.takeIf { it.isNotBlank() } ?: state.activeMeetingTitle
                        )
                    }
                }
                if (applied) {
                    meetingEngine.updateMeetingHost(meetingId, host)
                }
                kotlinx.coroutines.delay(hostRefreshIntervalMs)
            }
        }
    }

    fun refreshContacts(includeRequests: Boolean = true) {
        val st = mutableUiState.value
        val user = st.currentUser ?: return
        val authRev = httpClient.currentAuthRevision()
        sessionScope.launch {
            val snapDeferred = async { httpClient.syncContactSnapshot() }
            val reqDeferred = if (includeRequests) async { httpClient.listContactRequests() } else null

            when (val snapRes = snapDeferred.await()) {
                is ApiResult.Success -> {
                    if (authRev != httpClient.currentAuthRevision()) return@launch
                    val snap = snapRes.data
                    contactCache.saveSnapshot(user.serverBaseUrl, user.userId, snap)
                    val merged = applyPresence(snap.contacts)
                    mutableUiState.update {
                        it.copy(
                            contacts = merged,
                            contactGroups = snap.groups
                        )
                    }
                    val streamConnected = eventStream.state.value == EventStreamConnectionState.Connected
                    presenceCoordinator.setFixedIds(
                        authGen = authRev,
                        ids = merged.filter { it.starred }.take(500).map { c -> c.userId },
                        streamConnected = streamConnected
                    )?.let { plan ->
                        eventStream.sendPresenceWatch(fixedUserIds = plan.fixedIds, viewportUserIds = plan.viewportIds)
                    }
                }
                is ApiResult.Failure -> {
                    if (authRev != httpClient.currentAuthRevision()) return@launch
                    mutableUiState.update {
                        it.copy(
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_sync_contacts), snapRes.error),
                            statusIsError = true
                        )
                    }
                }
            }

            reqDeferred?.let { deferred ->
                when (val reqRes = deferred.await()) {
                    is ApiResult.Success -> {
                        if (authRev != httpClient.currentAuthRevision()) return@launch
                        mutableUiState.update { it.copy(contactRequests = reqRes.data) }
                    }
                    is ApiResult.Failure -> Unit
                }
            }
        }
    }

    fun refreshContactRequests() {
        val st = mutableUiState.value
        if (!st.isAuthenticated) return
        sessionScope.launch {
            when (val res = httpClient.listContactRequests()) {
                is ApiResult.Success -> mutableUiState.update { it.copy(contactRequests = res.data) }
                is ApiResult.Failure -> Unit
            }
        }
    }

    private var deptTreeGeneration = 0L

    fun refreshOrgTree(force: Boolean = false) {
        val st = mutableUiState.value
        val user = st.currentUser ?: return
        val version = if (force) 0L else lastLoadedOrgTreeVersion
        sessionScope.launch {
            when (val res = httpClient.getOrgTree(version)) {
                is ApiResult.Success -> {
                    val tree = res.data
                    if (!tree.notModified) {
                        ++deptTreeGeneration
                        lastLoadedOrgTreeVersion = tree.treeVersion
                        contactCache.saveOrgTree(user.serverBaseUrl, user.userId, tree)
                        mutableUiState.update {
                            it.copy(
                                orgDepartments = tree.departments,
                                deptMembers = emptyMap(),
                                nextDeptOffsets = emptyMap(),
                                loadingDeptIds = emptySet(),
                                restrictedDeptIds = emptySet()
                            )
                        }
                    } else if (force) {
                        ++deptTreeGeneration
                        mutableUiState.update {
                            it.copy(
                                deptMembers = emptyMap(),
                                nextDeptOffsets = emptyMap(),
                                loadingDeptIds = emptySet(),
                                restrictedDeptIds = emptySet()
                            )
                        }
                    }
                }
                is ApiResult.Failure -> Unit
            }
        }
    }

    fun expandDepartment(deptId: String) {
        val st = mutableUiState.value
        if (deptId.isBlank()) return
        if (!st.isAuthenticated) return
        if (deptId in st.loadingDeptIds) return
        val offset = st.nextDeptOffsets[deptId] ?: if (deptId in st.deptMembers) return else 0L
        val generation = deptTreeGeneration
        val pageSize = 100L

        mutableUiState.update { it.copy(loadingDeptIds = it.loadingDeptIds + deptId) }
        sessionScope.launch {
            val res = httpClient.getDeptMembersPage(deptId, offset, pageSize)
            if (generation != deptTreeGeneration) return@launch
            when (res) {
                is ApiResult.Success -> {
                    val page = res.data
                    val nextOffset = offset + page.receivedCount
                    val hasMore = !page.restricted && page.receivedCount > 0 &&
                        (if (page.total >= 0) nextOffset < page.total else page.receivedCount.toLong() == pageSize)
                    val members = applyPresence(page.members)
                    mutableUiState.update { state ->
                        val nextRestricted = if (page.restricted) {
                            state.restrictedDeptIds + deptId
                        } else {
                            state.restrictedDeptIds - deptId
                        }
                        val merged = if (page.restricted) emptyList() else
                            (state.deptMembers[deptId].orEmpty() + members).distinctBy { it.userId }
                        state.copy(
                            deptMembers = state.deptMembers + (deptId to merged),
                            nextDeptOffsets = if (hasMore) state.nextDeptOffsets + (deptId to nextOffset)
                                else state.nextDeptOffsets - deptId,
                            loadingDeptIds = state.loadingDeptIds - deptId,
                            restrictedDeptIds = nextRestricted
                        )
                    }
                }
                is ApiResult.Failure -> {
                    mutableUiState.update { state ->
                        state.copy(loadingDeptIds = state.loadingDeptIds - deptId)
                    }
                }
            }
        }
    }

    fun watchVisibleContacts(ids: List<String>, source: Int = PresenceWatchNative.SOURCE_PAGE) {
        val st = mutableUiState.value
        if (!st.isAuthenticated) return
        val authRev = httpClient.currentAuthRevision()
        val delayMs = presenceCoordinator.setViewportIds(
            authGen = authRev,
            source = source,
            ids = ids,
            nowMs = System.currentTimeMillis()
        )
        if (delayMs < 0L) return
        schedulePresenceFlush(authRev, delayMs)
    }

    private fun schedulePresenceFlush(authRev: Long, delayMs: Long) {
        presenceFlushJob?.cancel()
        presenceFlushJob = sessionScope.launch {
            if (delayMs > 0L) kotlinx.coroutines.delay(delayMs)
            if (authRev != httpClient.currentAuthRevision()) return@launch
            val streamConnected = eventStream.state.value == EventStreamConnectionState.Connected
            presenceCoordinator.flushIfDue(
                authGen = authRev,
                nowMs = System.currentTimeMillis(),
                streamConnected = streamConnected
            )?.let { plan ->
                eventStream.sendPresenceWatch(fixedUserIds = plan.fixedIds, viewportUserIds = plan.viewportIds)
            }
        }
    }

    private var directorySearchJob: kotlinx.coroutines.Job? = null
    private var directorySearchGeneration = 0L

    fun searchDirectory(keyword: String) {
        directorySearchJob?.cancel()
        mutableUiState.update { it.copy(directoryResults = emptyList()) }
        val generation = ++directorySearchGeneration
        val q = keyword.trim()
        val st = mutableUiState.value
        if (q.isEmpty()) return
        if (!st.isAuthenticated) return
        val authRev = httpClient.currentAuthRevision()
        directorySearchJob = sessionScope.launch {
            kotlinx.coroutines.delay(300L)
            when (val res = httpClient.searchDirectory(q)) {
                is ApiResult.Success -> {
                    if (generation != directorySearchGeneration || authRev != httpClient.currentAuthRevision()) return@launch
                    val merged = applyPresence(res.data)
                    mutableUiState.update { it.copy(directoryResults = merged) }
                }
                is ApiResult.Failure -> Unit
            }
        }
    }

    fun handleContactRequest(requestId: String, accept: Boolean) {
        sessionScope.launch {
            when (val res = httpClient.handleContactRequest(requestId, accept)) {
                is ApiResult.Success -> {
                    mutableUiState.update {
                        it.copy(
                            statusMessage = AppStrings.get(
                                if (accept) S.app_contact_req_accepted_status else S.app_contact_req_rejected_status
                            ),
                            statusIsError = false
                        )
                    }
                    refreshContacts(includeRequests = true)
                }
                is ApiResult.Failure -> {
                    mutableUiState.update {
                        it.copy(
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_handle_contact_req), res.error),
                            statusIsError = true
                        )
                    }
                }
            }
        }
    }

    fun sendContactRequest(userId: String, greeting: String) {
        val target = userId.trim()
        if (target.isEmpty()) return
        sessionScope.launch {
            when (val res = httpClient.sendContactRequest(target, greeting.trim())) {
                is ApiResult.Success -> {
                    mutableUiState.update {
                        it.copy(statusMessage = AppStrings.get(S.app_contact_req_sent_status), statusIsError = false)
                    }
                }
                is ApiResult.Failure -> {
                    mutableUiState.update {
                        it.copy(
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_send_request), res.error),
                            statusIsError = true
                        )
                    }
                }
            }
        }
    }

    fun toggleFavorite(userId: String, favorite: Boolean) {
        mutableUiState.update { state ->
            state.copy(
                contacts = state.contacts.map {
                    if (it.userId == userId) it.copy(starred = favorite) else it
                }
            )
        }
        sessionScope.launch {
            when (val res = httpClient.upsertContactFavorite(userId, favorite)) {
                is ApiResult.Failure -> {
                    mutableUiState.update { state ->
                        state.copy(
                            contacts = state.contacts.map {
                                if (it.userId == userId) it.copy(starred = !favorite) else it
                            },
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_update_favorite), res.error),
                            statusIsError = true
                        )
                    }
                }
                is ApiResult.Success -> Unit
            }
        }
    }

    fun updateContactRelation(
        targetUserId: String,
        remark: String,
        groupIds: List<String>,
        favorite: Boolean
    ) {
        val cleanId = targetUserId.trim()
        if (cleanId.isEmpty()) return
        val st = mutableUiState.value
        val cleanRemark = remark.trim()
        val cleanGroups = groupIds.map { it.trim() }.filter { it.isNotEmpty() }.distinct()
        sessionScope.launch {
            when (
                val res = httpClient.upsertContactRelation(
                    targetUserId = cleanId,
                    remark = cleanRemark,
                    isFavorite = favorite,
                    groupIds = cleanGroups
                )
            ) {
                is ApiResult.Success -> {
                    mutableUiState.update {
                        it.copy(statusMessage = AppStrings.get(S.app_contact_info_updated_status), statusIsError = false)
                    }
                    refreshContacts(includeRequests = false)
                }
                is ApiResult.Failure -> {
                    mutableUiState.update {
                        it.copy(
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_update_contact), res.error),
                            statusIsError = true
                        )
                    }
                }
            }
        }
    }

    fun removeContact(targetUserId: String) {
        val cleanId = targetUserId.trim()
        if (cleanId.isEmpty()) return
        sessionScope.launch {
            when (val res = httpClient.removeContactRelation(cleanId)) {
                is ApiResult.Success -> {
                    mutableUiState.update { state ->
                        state.copy(
                            contacts = state.contacts.filterNot { it.userId == cleanId },
                            statusMessage = AppStrings.get(S.app_contact_removed_status),
                            statusIsError = false
                        )
                    }
                    refreshContacts(includeRequests = false)
                }
                is ApiResult.Failure -> {
                    mutableUiState.update {
                        it.copy(
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_remove_contact), res.error),
                            statusIsError = true
                        )
                    }
                }
            }
        }
    }

    fun createContactGroup(name: String) {
        val clean = name.trim()
        if (clean.isEmpty()) {
            mutableUiState.update {
                it.copy(statusMessage = AppStrings.get(S.app_group_name_empty), statusIsError = true)
            }
            return
        }
        val st = mutableUiState.value
        sessionScope.launch {
            when (val res = httpClient.manageContactGroup(action = "create", name = clean, sortOrder = st.contactGroups.size + 1)) {
                is ApiResult.Success -> {
                    mutableUiState.update { state ->
                        state.copy(
                            contactGroups = if (res.data.isNotEmpty()) res.data else state.contactGroups,
                            statusMessage = AppStrings.get(S.app_group_created_status, clean),
                            statusIsError = false
                        )
                    }
                    refreshContacts(includeRequests = false)
                }
                is ApiResult.Failure -> {
                    mutableUiState.update {
                        it.copy(
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_create_group), res.error),
                            statusIsError = true
                        )
                    }
                }
            }
        }
    }

    fun renameContactGroup(groupId: String, newName: String) {
        val cleanId = groupId.trim()
        val clean = newName.trim()
        if (cleanId.isEmpty() || clean.isEmpty()) {
            mutableUiState.update {
                it.copy(statusMessage = AppStrings.get(S.app_group_name_empty), statusIsError = true)
            }
            return
        }
        sessionScope.launch {
            when (val res = httpClient.manageContactGroup(action = "rename", groupId = cleanId, name = clean)) {
                is ApiResult.Success -> {
                    mutableUiState.update { state ->
                        state.copy(
                            contactGroups = if (res.data.isNotEmpty()) res.data else state.contactGroups.map {
                                if (it.groupId == cleanId) it.copy(name = clean) else it
                            },
                            statusMessage = AppStrings.get(S.app_group_renamed_status, clean),
                            statusIsError = false
                        )
                    }
                    refreshContacts(includeRequests = false)
                }
                is ApiResult.Failure -> {
                    mutableUiState.update {
                        it.copy(
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_rename_group), res.error),
                            statusIsError = true
                        )
                    }
                }
            }
        }
    }

    fun deleteContactGroup(groupId: String) {
        val cleanId = groupId.trim()
        if (cleanId.isEmpty()) return
        sessionScope.launch {
            when (val res = httpClient.manageContactGroup(action = "delete", groupId = cleanId)) {
                is ApiResult.Success -> {
                    mutableUiState.update { state ->
                        state.copy(
                            contactGroups = if (res.data.isNotEmpty()) res.data else state.contactGroups.filterNot { it.groupId == cleanId },
                            statusMessage = AppStrings.get(S.app_group_deleted_status),
                            statusIsError = false
                        )
                    }
                    refreshContacts(includeRequests = false)
                }
                is ApiResult.Failure -> {
                    mutableUiState.update {
                        it.copy(
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_delete_group), res.error),
                            statusIsError = true
                        )
                    }
                }
            }
        }
    }

    fun refreshMyProfile() {
        val st = mutableUiState.value
        if (!st.isAuthenticated) return
        val targetId = st.currentUser?.userId.orEmpty()
        if (targetId.isBlank()) return
        sessionScope.launch {
            when (val res = httpClient.getUserProfile(targetId)) {
                is ApiResult.Success -> {
                    val detail = res.data
                    val cleanNick = detail.nickname.trim()
                    if (cleanNick.isNotEmpty()) {
                        credentialStore.updateDisplayName(cleanNick)
                    }
                    mutableUiState.update { state ->
                        state.copy(
                            userProfile = detail,
                            currentUser = if (cleanNick.isNotEmpty()) {
                                state.currentUser?.copy(nickname = cleanNick)
                            } else {
                                state.currentUser
                            },
                            savedMeta = if (cleanNick.isNotEmpty()) {
                                state.savedMeta.copy(displayName = cleanNick)
                            } else {
                                state.savedMeta
                            }
                        )
                    }
                }
                is ApiResult.Failure -> Unit
            }
        }
    }

    fun updateMyProfile(nickname: String, signature: String, email: String, phone: String) {
        val cleanNick = nickname.trim()
        if (cleanNick.isEmpty()) {
            mutableUiState.update {
                it.copy(statusMessage = AppStrings.get(S.app_profile_nickname_empty), statusIsError = true)
            }
            return
        }
        val cleanSig = signature.trim()
        val cleanEmail = email.trim()
        val cleanPhone = phone.trim()
        val st = mutableUiState.value
        if (st.actionBusy) return
        mutableUiState.update { it.copy(actionBusy = true, statusMessage = null, statusIsError = false) }
        sessionScope.launch {
            when (
                val res = httpClient.updateUserProfile(
                    nickname = cleanNick,
                    signature = cleanSig,
                    email = cleanEmail,
                    phone = cleanPhone
                )
            ) {
                is ApiResult.Success -> {
                    val detail = res.data
                    val resolvedNick = detail.nickname.trim().ifBlank { cleanNick }
                    credentialStore.updateDisplayName(resolvedNick)
                    mutableUiState.update { state ->
                        state.copy(
                            actionBusy = false,
                            userProfile = detail.copy(nickname = resolvedNick),
                            currentUser = state.currentUser?.copy(nickname = resolvedNick),
                            savedMeta = state.savedMeta.copy(displayName = resolvedNick),
                            statusMessage = AppStrings.get(S.app_profile_updated_status),
                            statusIsError = false
                        )
                    }
                }
                is ApiResult.Failure -> {
                    mutableUiState.update {
                        it.copy(
                            actionBusy = false,
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_update_profile), res.error),
                            statusIsError = true
                        )
                    }
                }
            }
        }
    }

    fun startCall(calleeUserId: String, mediaType: CallMediaType) {
        startDirectCallInternal(calleeUserId = calleeUserId, mediaType = mediaType)
    }

    private fun startDirectCallInternal(
        calleeUserId: String,
        mediaType: CallMediaType,
        displayNameOverride: String? = null,
        onOutcome: ((Boolean, String) -> Unit)? = null,
    ) {
        val cleanCalleeId = calleeUserId.trim()
        val st = mutableUiState.value
        val callee = st.contacts.firstOrNull { it.userId == cleanCalleeId }
            ?: st.directoryResults.firstOrNull { it.userId == cleanCalleeId }
        val calleeName = displayNameOverride?.trim()?.takeIf { it.isNotEmpty() }
            ?: callee?.name
            ?: cleanCalleeId

        val authRev = httpClient.currentAuthRevision()
        val localInMeeting = st.activeMeetingId.isNotEmpty() || meetingEngine.uiState.value.hasActiveMeeting
        val callerId = st.currentUser?.userId
        if (callerId == null) {
            onOutcome?.invoke(false, AppStrings.get(S.app_assistant_session_stale))
            return
        }
        val beginPlan = callCoordinator.beginOutgoing(authRev, callerId, cleanCalleeId, localInMeeting)
        if (!beginPlan.accepted) {
            val blockedMsg = AppStrings.get(
                if (localInMeeting) S.app_call_blocked_in_meeting else S.app_call_blocked_busy
            )
            mutableUiState.update {
                it.copy(
                    statusMessage = blockedMsg,
                    statusIsError = true
                )
            }
            onOutcome?.invoke(false, blockedMsg)
            return
        }

        val callGen = beginPlan.callGeneration
        sessionScope.launch {
            val res = httpClient.startCall(
                cleanCalleeId,
                CallMode.Direct,
                mediaType,
                e2eeRequired = settingsStore.state.value.e2eeDefault
            )
            if (authRev != httpClient.currentAuthRevision()) {
                onOutcome?.invoke(false, AppStrings.get(S.app_assistant_session_stale))
                return@launch
            }
            when (res) {
                is ApiResult.Success -> {
                    val session = res.data.let { raw ->
                        if (raw.calleeNickname.isBlank()) raw.copy(calleeNickname = calleeName) else raw
                    }
                    val startedPlan = callCoordinator.onOutgoingStarted(
                        authGen = authRev,
                        callGen = callGen,
                        ok = true,
                        session = session,
                        nowMs = System.currentTimeMillis()
                    )
                    if (startedPlan.ignoredStale) {
                        onOutcome?.invoke(false, AppStrings.get(S.app_assistant_session_stale))
                        return@launch
                    }
                    if (startedPlan.sendCancelCallId.isNotEmpty()) {
                        mutableUiState.update {
                            it.copy(
                                outgoingCall = null,
                                statusMessage = AppStrings.get(S.app_call_cancelling),
                                statusIsError = false
                            )
                        }
                        val cancelRes = httpClient.cancelCall(startedPlan.sendCancelCallId)
                        if (authRev == httpClient.currentAuthRevision()) {
                            callCoordinator.onCancelOutgoingFinished(authRev, startedPlan.callGeneration, cancelRes is ApiResult.Success)
                            mutableUiState.update {
                                it.copy(
                                    outgoingCall = null,
                                    statusMessage = AppStrings.get(S.app_call_cancelled),
                                    statusIsError = false
                                )
                            }
                        }
                        onOutcome?.invoke(false, AppStrings.get(S.app_call_cancelled))
                        return@launch
                    }
                    if (startedPlan.emitAcceptedHandoff) {
                        val payload = earlyAcceptedPayloads.remove(startedPlan.sessionCallId)
                        if (payload != null) {
                            completeAcceptedCallHandoff(authRev, startedPlan.callGeneration, payload, matchedOutgoing = true)
                            onOutcome?.invoke(true, AppStrings.get(S.app_assistant_direct_call_started, calleeName))
                        } else {
                            callCoordinator.completeMeetingHandoff(authRev, startedPlan.callGeneration)
                            val err = AppStrings.get(S.app_call_answered_missing_media)
                            mutableUiState.update {
                                it.copy(
                                    outgoingCall = null,
                                    statusMessage = err,
                                    statusIsError = true
                                )
                            }
                            onOutcome?.invoke(false, err)
                        }
                        return@launch
                    }
                    if (startedPlan.emitEnded) {
                        earlyAcceptedPayloads.remove(startedPlan.sessionCallId)
                        val err = terminalReasonMessage(startedPlan.terminalReason)
                        mutableUiState.update {
                            it.copy(
                                outgoingCall = null,
                                statusMessage = err,
                                statusIsError = startedPlan.terminalReason != CallInviteNative.REASON_CANCELLED
                            )
                        }
                        onOutcome?.invoke(false, err)
                        return@launch
                    }
                    mutableUiState.update { it.copy(outgoingCall = session) }
                    if (startedPlan.armTimeout && startedPlan.timeoutMs > 0L) {
                        scheduleCallTimeout(authRev, startedPlan.callGeneration, startedPlan.timeoutMs, outgoing = true)
                    }
                    onOutcome?.invoke(true, AppStrings.get(S.app_assistant_direct_call_started, calleeName))
                }
                is ApiResult.Failure -> {
                    callCoordinator.onOutgoingStarted(
                        authGen = authRev,
                        callGen = callGen,
                        ok = false,
                        session = null,
                        nowMs = System.currentTimeMillis(),
                        errorCode = res.error.code.toString()
                    )
                    val err = formatApiError(AppStrings.get(S.app_err_prefix_start_call), res.error)
                    mutableUiState.update {
                        it.copy(
                            outgoingCall = null,
                            statusMessage = err,
                            statusIsError = true
                        )
                    }
                    onOutcome?.invoke(false, err)
                }
            }
        }
    }

    fun acceptIncomingCall() {
        val call = mutableUiState.value.incomingCall ?: return
        val authRev = httpClient.currentAuthRevision()
        val acceptPlan = callCoordinator.beginAcceptIncoming(authRev)
        if (!acceptPlan.accepted) return
        callTimeoutJob?.cancel()
        val callGen = acceptPlan.callGeneration
        Log.i(E2E_LOG_TAG, "[Call] accepting callId=${call.callId}")
        sessionScope.launch {
            val res = httpClient.acceptCall(call.callId)
            if (authRev != httpClient.currentAuthRevision()) return@launch
            when (res) {
                is ApiResult.Success -> {
                    val accepted = res.data
                    val donePlan = callCoordinator.onIncomingAccepted(authRev, callGen, true, accepted)
                    if (donePlan.ignoredStale || !donePlan.emitAcceptedHandoff) {
                        Log.i(E2E_LOG_TAG, "[Call] ignore stale accept response callId=${call.callId}")
                        return@launch
                    }
                    completeAcceptedCallHandoff(authRev, callGen, accepted, matchedOutgoing = false, fallbackIncoming = call)
                }
                is ApiResult.Failure -> {
                    val donePlan = callCoordinator.onIncomingAccepted(authRev, callGen, false, null, res.error.code.toString())
                    if (donePlan.ignoredStale) return@launch
                    Log.w(E2E_LOG_TAG, "[Call] accept failed callId=${call.callId} code=${res.error.code}")
                    mutableUiState.update {
                        it.copy(
                            incomingCall = null,
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_accept_call), res.error),
                            statusIsError = true
                        )
                    }
                }
            }
        }
    }

    fun rejectIncomingCall() {
        val call = mutableUiState.value.incomingCall ?: return
        val authRev = httpClient.currentAuthRevision()
        val plan = callCoordinator.rejectIncoming(authRev)
        if (!plan.accepted) return
        callTimeoutJob?.cancel()
        val targetCallId = plan.sendRejectCallId.ifEmpty { call.callId }
        Log.i(E2E_LOG_TAG, "[Call] rejecting callId=$targetCallId")
        mutableUiState.update { it.copy(incomingCall = null) }
        sessionScope.launch {
            runSuspendCatching { httpClient.rejectCall(targetCallId, plan.sendRejectReason.ifEmpty { "declined" }) }
        }
    }

    fun cancelOutgoingCall() {
        val authRev = httpClient.currentAuthRevision()
        val plan = callCoordinator.beginCancelOutgoing(authRev)
        if (!plan.accepted) return
        callTimeoutJob?.cancel()
        val targetCallId = plan.sendCancelCallId
        Log.i(E2E_LOG_TAG, "[Call] cancelling callId=$targetCallId phase=${plan.phase}")
        mutableUiState.update { it.copy(outgoingCall = null) }
        if (targetCallId.isNotEmpty()) {
            val callGen = plan.callGeneration
            sessionScope.launch {
                val res = runSuspendCatching { httpClient.cancelCall(targetCallId) }.getOrNull()
                if (authRev == httpClient.currentAuthRevision()) {
                    callCoordinator.onCancelOutgoingFinished(authRev, callGen, res is ApiResult.Success)
                }
            }
        }
    }

    private fun completeAuthenticatedLogin(
        session: AuthUserSession,
        rememberAccount: Boolean,
        autoLogin: Boolean,
        persistSession: Boolean = true
    ) {
        retireAccountWork()
        if (persistSession) {
            credentialStore.saveAuthenticatedSession(session, rememberAccount, autoLogin)
        }
        val cachedSnap = contactCache.loadSnapshot(session.serverBaseUrl, session.userId)
        val cachedTree = contactCache.loadOrgTree(session.serverBaseUrl, session.userId)
        lastLoadedOrgTreeVersion = cachedTree?.treeVersion ?: 0L
        val savedSeq = contactCache.loadEventSeq(session.serverBaseUrl, session.userId)
        eventStream.setInitialSinceSeq(savedSeq)

        mutableUiState.update {
            it.copy(
                savedMeta = credentialStore.loadSavedMetadata(),
                hasSavedToken = credentialStore.hasSavedToken(),
                isAuthenticated = true,
                currentUser = session,
                authBusy = false,
                authError = null,
                kickedNotice = null,
                contacts = cachedSnap?.contacts ?: emptyList(),
                contactGroups = cachedSnap?.groups ?: emptyList(),
                orgDepartments = cachedTree?.departments ?: emptyList(),
                deptMembers = emptyMap(),
                nextDeptOffsets = emptyMap(),
                loadingDeptIds = emptySet(),
                restrictedDeptIds = emptySet(),
                directoryResults = emptyList(),
                userProfile = UserProfileDetail(
                    userId = session.userId,
                    account = session.account,
                    nickname = session.nickname
                ),
                syncSeq = savedSeq
            )
        }

        reloadActiveAiSecretState(session)
        val curSettings = settingsStore.state.value
        meetingEngine.setAssistantChatMode(curSettings.aiChatMode)
        if (curSettings.activeAiProfile().persistHistory) {
            val historyScopeKey = aiSessionHistoryStore.accountScopeKey(session.serverBaseUrl, session.userId)
            val (savedActiveId, savedSessions) = aiSessionHistoryStore.loadSessions(historyScopeKey)
            meetingEngine.setAssistantSessions(savedActiveId, savedSessions)
        } else {
            meetingEngine.setAssistantSessions("", emptyList())
        }

        eventStream.start(
            authGeneration = httpClient.currentAuthRevision(),
            httpBaseUrl = session.serverBaseUrl,
            token = session.token,
            sinceSeq = savedSeq
        )

        refreshMyProfile()
        refreshMeetings()
        refreshContacts(includeRequests = true)
        refreshOrgTree(force = cachedTree == null)
        syncPushTokenIfAuthenticated()
        mutableNavEvents.tryEmit(AppNavEvent.NavigateHome)
    }

    fun onAppReturnedToForeground() {
        if (!mutableUiState.value.isAuthenticated) return
        httpClient.evictIdleConnections()
        eventStream.reconnectNow(forceProbeIfConnected = true)
        syncPushTokenIfAuthenticated()
    }

    fun syncPushTokenIfAuthenticated() {
        sessionScope.launch(mainDispatcher) {
            val st = mutableUiState.value
            val user = st.currentUser ?: return@launch
            if (!st.isAuthenticated) return@launch
            val local = pushRegistrationStore.loadLocalToken() ?: return@launch
            val (provider, token) = local
            if (!pushRegistrationStore.needsServerSync(user.userId, user.serverBaseUrl, provider, token)) {
                return@launch
            }
            val deviceId = pushRegistrationStore.getOrCreateDeviceId()
            val rev = httpClient.currentAuthRevision()
            val appId = appContext.packageName.orEmpty().ifBlank { "com.cohavora.android" }
            Log.i(E2E_LOG_TAG, "[Push] syncing device push token provider=$provider rev=$rev")
            val resResult = runSuspendCatching {
                httpClient.registerPushToken(
                    deviceId = deviceId,
                    provider = provider,
                    token = token,
                    appId = appId,
                    platform = "android"
                )
            }
            resResult.onFailure { err ->
                Log.w(E2E_LOG_TAG, "[Push] sync push token exception=${err.javaClass.simpleName}")
            }
            val res = resResult.getOrNull()
            if (rev == httpClient.currentAuthRevision() && res is ApiResult.Success) {
                pushRegistrationStore.markServerSynced(user.userId, user.serverBaseUrl, provider, token)
                Log.i(E2E_LOG_TAG, "[Push] synced device push token provider=$provider")
            } else if (res is ApiResult.Failure) {
                Log.w(
                    E2E_LOG_TAG,
                    "[Push] sync push token failed provider=$provider code=${res.error.code} layer=${res.error.layer} msg=${SafeLogRedactor.redactText(res.error.message)}"
                )
            } else if (rev != httpClient.currentAuthRevision()) {
                Log.w(E2E_LOG_TAG, "[Push] sync push token discarded stale rev=$rev")
            }
        }
    }

    suspend fun handlePushWakeSignal(signal: PushWakeSignal): Boolean {
        val nowMs = System.currentTimeMillis()
        if (signal.callId.isBlank() || signal.type.isBlank() || signal.isExpired(nowMs)) {
            return false
        }
        val authReady = kotlinx.coroutines.withContext(mainDispatcher) {
            if (!mutableUiState.value.isAuthenticated &&
                mutableUiState.value.savedMeta.autoLogin &&
                credentialStore.hasSavedToken()
            ) {
                resumeSavedSession(automatic = true)
            }
            mutableUiState.value.isAuthenticated
        }
        if (!authReady) return false

        val authRev = httpClient.currentAuthRevision()
        return when (signal.type) {
            PushWakeSignal.TYPE_CALL_INCOMING -> {
                httpClient.evictIdleConnections()
                eventStream.reconnectNow(forceProbeIfConnected = true)
                val activeRes = runSuspendCatching { httpClient.getActiveIncomingCall() }.getOrNull()
                if (activeRes !is ApiResult.Success) return false
                val activeSession = activeRes.data
                kotlinx.coroutines.withContext(mainDispatcher) {
                    val st = mutableUiState.value
                    if (authRev != httpClient.currentAuthRevision() || !st.isAuthenticated) {
                        return@withContext false
                    }
                    val localInMeeting = st.activeMeetingId.isNotEmpty() || meetingEngine.uiState.value.hasActiveMeeting
                    if (activeSession != null) {
                        val plan = callCoordinator.applyStreamEvent(
                            authGen = authRev,
                            kind = CallInviteNative.EVENT_INCOMING,
                            session = activeSession,
                            nowMs = System.currentTimeMillis(),
                            localInMeeting = localInMeeting
                        )
                        if (plan.emitIncoming) {
                            mutableUiState.update { it.copy(incomingCall = activeSession) }
                            if (plan.armTimeout && plan.timeoutMs > 0L) {
                                scheduleCallTimeout(authRev, plan.callGeneration, plan.timeoutMs, outgoing = false)
                            }
                        } else if (plan.sendRejectCallId.isNotEmpty()) {
                            sessionScope.launch {
                                runSuspendCatching {
                                    httpClient.rejectCall(plan.sendRejectCallId, plan.sendRejectReason.ifEmpty { "busy" })
                                }
                            }
                        }
                        return@withContext true
                    }
                    val currentIncoming = st.incomingCall
                    if (currentIncoming != null && currentIncoming.callId == signal.callId) {
                        handleTerminalCallStreamEvent(
                            authRev = authRev,
                            kind = CallInviteNative.EVENT_CANCELLED,
                            session = currentIncoming,
                            notice = AppStrings.get(S.app_call_cancelled),
                            nowMs = System.currentTimeMillis(),
                            localInMeeting = localInMeeting
                        )
                    }
                    false
                }
            }
            PushWakeSignal.TYPE_CALL_CANCELLED,
            PushWakeSignal.TYPE_CALL_TIMEOUT,
            PushWakeSignal.TYPE_CALL_ENDED -> {
                kotlinx.coroutines.withContext(mainDispatcher) {
                    val st = mutableUiState.value
                    if (authRev != httpClient.currentAuthRevision() || !st.isAuthenticated) {
                        return@withContext false
                    }
                    val currentIncoming = st.incomingCall ?: return@withContext false
                    if (currentIncoming.callId != signal.callId) {
                        return@withContext false
                    }
                    val localInMeeting = st.activeMeetingId.isNotEmpty() || meetingEngine.uiState.value.hasActiveMeeting
                    val isTimeout = signal.type == PushWakeSignal.TYPE_CALL_TIMEOUT
                    handleTerminalCallStreamEvent(
                        authRev = authRev,
                        kind = if (isTimeout) CallInviteNative.EVENT_TIMEOUT else CallInviteNative.EVENT_CANCELLED,
                        session = currentIncoming,
                        notice = AppStrings.get(if (isTimeout) S.app_call_timeout_no_answer else S.app_call_cancelled),
                        nowMs = System.currentTimeMillis(),
                        localInMeeting = localInMeeting
                    )
                    true
                }
            }
            else -> false
        }
    }

    private fun observeMeetingSessionEnded() {
        scope.launch {
            sessionEndedFlow.collect { (endedId, reason) ->
                val st = mutableUiState.value
                val normEnded = normalizeMeetingId(endedId)
                val normActive = normalizeMeetingId(st.activeMeetingId)
                if (normEnded.isEmpty() || normEnded == normActive) {
                    stopHostRefresh()
                    mutablePendingWirelessShareNonce.value = 0L
                    val notice = if (st.endingMeetingBusy) {
                        null
                    } else {
                        MeetingDisconnectNoticeFormatter.fromDisconnectReason(reason)
                    }
                    mutableUiState.update { state ->
                        state.copy(
                            activeMeetingId = "",
                            activeMeetingCode = "",
                            activeLiveKit = null,
                            isActiveMeetingHost = false,
                            endingMeetingBusy = false,
                            statusMessage = notice?.message ?: state.statusMessage,
                            statusIsError = if (notice != null) false else state.statusIsError,
                            meetingEndedNotice = notice ?: state.meetingEndedNotice
                        )
                    }
                    if (!st.isAuthenticated) {
                        mutableNavEvents.tryEmit(AppNavEvent.NavigateLogin)
                    } else {
                        mutableNavEvents.tryEmit(AppNavEvent.NavigateHome)
                        refreshMeetings()
                    }
                }
            }
        }
    }

    private fun observeEventStream() {
        scope.launch {
            eventStream.state.collect { connState ->
                Log.i(E2E_LOG_TAG, "[WS] streamState=$connState syncSeq=${mutableUiState.value.syncSeq}")
                mutableUiState.update { it.copy(streamState = connState) }
                val authRev = httpClient.currentAuthRevision()
                if (connState == EventStreamConnectionState.Connected) {
                    presenceCoordinator.onStreamConnected(authRev)?.let { plan ->
                        eventStream.sendPresenceWatch(fixedUserIds = plan.fixedIds, viewportUserIds = plan.viewportIds)
                    }
                    syncPushTokenIfAuthenticated()
                } else if (connState == EventStreamConnectionState.Disconnected ||
                    connState == EventStreamConnectionState.Reconnecting) {
                    presenceCoordinator.onStreamDisconnected(authRev)
                }
            }
        }
        eventStream.onSessionEvent = { revision, event ->
            kotlinx.coroutines.withContext(mainDispatcher) {
                if (revision == httpClient.currentAuthRevision()) handleStreamEvent(event, eventAuthRevision = revision)
            }
        }
    }

    private fun handleStreamEvent(ev: UserStreamEvent, eventAuthRevision: Long = httpClient.currentAuthRevision()) {
        val st = mutableUiState.value
        if (!st.isAuthenticated) return
        if (eventAuthRevision != httpClient.currentAuthRevision()) return
        val user = st.currentUser
        val nowMs = System.currentTimeMillis()
        val localInMeeting = st.activeMeetingId.isNotEmpty() || meetingEngine.uiState.value.hasActiveMeeting

        when (ev) {
            is UserStreamEvent.Hello -> {
                Log.i(
                    E2E_LOG_TAG,
                    "[WS] hello latestSeq=${ev.latestSeq} syncReset=${ev.syncResetRequired} incomingCall=${ev.activeIncomingCall?.callId.orEmpty()}"
                )
                if (ev.syncResetRequired && user != null) {
                    contactCache.resetEventSeq(user.serverBaseUrl, user.userId)
                    mutableUiState.update { it.copy(syncSeq = 0L) }
                    refreshContacts(includeRequests = true)
                    refreshOrgTree(force = true)
                    refreshMeetings()
                }
                ev.activeIncomingCall?.let { incoming ->
                    val plan = callCoordinator.applyStreamEvent(
                        authGen = eventAuthRevision,
                        kind = CallInviteNative.EVENT_INCOMING,
                        session = incoming,
                        nowMs = nowMs,
                        localInMeeting = localInMeeting
                    )
                    if (plan.emitIncoming) {
                        mutableUiState.update { it.copy(incomingCall = incoming) }
                        if (plan.armTimeout && plan.timeoutMs > 0L) {
                            scheduleCallTimeout(eventAuthRevision, plan.callGeneration, plan.timeoutMs, outgoing = false)
                        }
                    } else if (plan.sendRejectCallId.isNotEmpty()) {
                        sessionScope.launch { runSuspendCatching { httpClient.rejectCall(plan.sendRejectCallId, plan.sendRejectReason.ifEmpty { "busy" }) } }
                    }
                }
                val watchIds = st.contacts.filter { it.starred }.take(500).map { it.userId }
                presenceCoordinator.setFixedIds(eventAuthRevision, watchIds, streamConnected = true)?.let { plan ->
                    eventStream.sendPresenceWatch(fixedUserIds = plan.fixedIds, viewportUserIds = plan.viewportIds)
                }
            }
            is UserStreamEvent.SyncSeqAdvanced -> if (user != null) {
                contactCache.saveEventSeq(user.serverBaseUrl, user.userId, ev.seq)
                mutableUiState.update { it.copy(syncSeq = ev.seq) }
            }
            is UserStreamEvent.SessionKicked -> {
                Log.w(E2E_LOG_TAG, "[WS] session.kicked reason=${ev.reason}")
                forceKickToLogin(
                    AppStrings.get(S.app_session_kicked_other_device, ev.reason.ifBlank { "duplicated_login" })
                )
            }
            is UserStreamEvent.SessionAuthRejected -> {
                Log.w(E2E_LOG_TAG, "[WS] auth rejected reason=${ev.reason}")
                forceKickToLogin(
                    AppStrings.get(S.app_session_auth_rejected, ev.reason.ifBlank { "unauthorized" })
                )
            }
            UserStreamEvent.ContactRelationUpdated,
            UserStreamEvent.ContactRequestHandled -> {
                refreshContacts(includeRequests = true)
            }
            UserStreamEvent.ContactRequestReceived -> {
                refreshContactRequests()
            }
            is UserStreamEvent.OrgTreeUpdated -> {
                if (ev.treeVersion > lastLoadedOrgTreeVersion) {
                    refreshOrgTree(force = true)
                }
            }
            UserStreamEvent.MeetingInvited -> {
                refreshMeetings()
            }
            is UserStreamEvent.PresenceBatch -> {
                var changed = false
                ev.items.forEach { item -> if (presenceSnapshot.update(item)) changed = true }
                if (!changed) return
                mutableUiState.update { state ->
                    state.copy(
                        contacts = applyPresence(state.contacts),
                        directoryResults = applyPresence(state.directoryResults),
                        deptMembers = state.deptMembers.mapValues { (_, list) -> applyPresence(list) }
                    )
                }
            }
            is UserStreamEvent.CallIncoming -> {
                Log.i(E2E_LOG_TAG, "[Call] incoming callId=${ev.session.callId} from=${ev.session.callerUserId} state=${ev.session.state}")
                val plan = callCoordinator.applyStreamEvent(
                    authGen = eventAuthRevision,
                    kind = CallInviteNative.EVENT_INCOMING,
                    session = ev.session,
                    nowMs = nowMs,
                    localInMeeting = localInMeeting
                )
                if (plan.emitIncoming) {
                    mutableUiState.update { it.copy(incomingCall = ev.session) }
                    if (plan.armTimeout && plan.timeoutMs > 0L) {
                        scheduleCallTimeout(eventAuthRevision, plan.callGeneration, plan.timeoutMs, outgoing = false)
                    }
                } else if (plan.sendRejectCallId.isNotEmpty()) {
                    sessionScope.launch {
                        runSuspendCatching { httpClient.rejectCall(plan.sendRejectCallId, plan.sendRejectReason.ifEmpty { "busy" }) }
                    }
                }
            }
            is UserStreamEvent.CallAccepted -> {
                Log.i(E2E_LOG_TAG, "[Call] accepted callId=${ev.payload.session.callId} meetingId=${ev.payload.liveKit?.meetingId ?: ev.payload.session.meetingId}")
                val plan = callCoordinator.applyStreamEvent(
                    authGen = eventAuthRevision,
                    kind = CallInviteNative.EVENT_ACCEPTED,
                    session = ev.payload.session,
                    liveKit = ev.payload.liveKit,
                    nowMs = nowMs,
                    localInMeeting = localInMeeting
                )
                if (plan.buffered) {
                    if (earlyAcceptedPayloads.size >= 32) earlyAcceptedPayloads.clear()
                    earlyAcceptedPayloads[ev.payload.session.callId] = ev.payload
                    return
                }
                if (plan.emitAcceptedHandoff) {
                    callTimeoutJob?.cancel()
                    completeAcceptedCallHandoff(eventAuthRevision, plan.callGeneration, ev.payload, matchedOutgoing = plan.matchedOutgoing)
                }
            }
            is UserStreamEvent.CallRejected -> {
                Log.i(E2E_LOG_TAG, "[Call] rejected callId=${ev.session.callId}")
                handleTerminalCallStreamEvent(
                    eventAuthRevision,
                    CallInviteNative.EVENT_REJECTED,
                    ev.session,
                    AppStrings.get(S.app_call_rejected),
                    nowMs,
                    localInMeeting
                )
            }
            is UserStreamEvent.CallCancelled -> {
                Log.i(E2E_LOG_TAG, "[Call] cancelled callId=${ev.session.callId}")
                handleTerminalCallStreamEvent(
                    eventAuthRevision,
                    CallInviteNative.EVENT_CANCELLED,
                    ev.session,
                    AppStrings.get(S.app_call_cancelled),
                    nowMs,
                    localInMeeting
                )
            }
            is UserStreamEvent.CallTimeout -> {
                Log.i(E2E_LOG_TAG, "[Call] timeout callId=${ev.session.callId}")
                handleTerminalCallStreamEvent(
                    eventAuthRevision,
                    CallInviteNative.EVENT_TIMEOUT,
                    ev.session,
                    AppStrings.get(S.app_call_timeout_no_answer),
                    nowMs,
                    localInMeeting
                )
            }
        }
    }

    private fun handleTerminalCallStreamEvent(
        authRev: Long,
        kind: Int,
        session: CallSessionUi,
        notice: String,
        nowMs: Long,
        localInMeeting: Boolean
    ) {
        val plan = callCoordinator.applyStreamEvent(authRev, kind, session, nowMs = nowMs, localInMeeting = localInMeeting)
        if (plan.buffered || !plan.emitEnded) return
        callTimeoutJob?.cancel()
        earlyAcceptedPayloads.remove(session.callId)
        mutableUiState.update { state ->
            val clearOut = state.outgoingCall?.callId == session.callId
            val clearIn = state.incomingCall?.callId == session.callId
            state.copy(
                outgoingCall = if (clearOut) null else state.outgoingCall,
                incomingCall = if (clearIn) null else state.incomingCall,
                statusMessage = notice,
                statusIsError = kind != CallInviteNative.EVENT_CANCELLED
            )
        }
    }

    private fun completeAcceptedCallHandoff(
        authRev: Long,
        callGen: Long,
        payload: CallAcceptedPayload,
        matchedOutgoing: Boolean,
        fallbackIncoming: CallSessionUi? = null
    ) {
        val lk = payload.liveKit
        val roomId = lk?.meetingId ?: payload.session.meetingId
        val peerName = if (matchedOutgoing) {
            payload.session.calleeNickname.ifBlank { payload.session.calleeUserId }
        } else {
            val callerNick = payload.session.callerNickname.ifBlank { fallbackIncoming?.callerNickname.orEmpty() }
            val callerId = payload.session.callerUserId.ifBlank { fallbackIncoming?.callerUserId.orEmpty() }
            callerNick.ifBlank { callerId }
        }
        val title = payload.session.meetingTitle.ifBlank { AppStrings.get(S.app_call_title_direct, peerName) }
        val code = formatMeetingCode(roomId)
        catalogCoordinator.setActiveMeeting(authRev, roomId, code)
        mutableUiState.update {
            it.copy(
                outgoingCall = if (matchedOutgoing) null else it.outgoingCall,
                incomingCall = if (!matchedOutgoing) null else it.incomingCall,
                activeLiveKit = lk,
                activeMeetingId = roomId,
                activeMeetingTitle = title,
                activeMeetingCode = code
            )
        }
        callCoordinator.completeMeetingHandoff(authRev, callGen)
        if (lk != null) {
            startRealMeetingWithCredentials(lk, title, code, payload.session.mediaType, payload.session.e2eeRequired)
        } else {
            mutableUiState.update {
                it.copy(statusMessage = AppStrings.get(S.app_call_accepted_missing_media), statusIsError = true)
            }
        }
    }

    private fun scheduleCallTimeout(authRev: Long, callGen: Long, timeoutMs: Long, outgoing: Boolean) {
        callTimeoutJob?.cancel()
        callTimeoutJob = sessionScope.launch {
            kotlinx.coroutines.delay(timeoutMs)
            if (authRev != httpClient.currentAuthRevision()) return@launch
            val plan = if (outgoing) {
                callCoordinator.onOutgoingTimeout(authRev, callGen)
            } else {
                callCoordinator.onIncomingTimeout(authRev, callGen)
            }
            if (plan.ignoredStale || !plan.accepted) return@launch
            if (outgoing) {
                mutableUiState.update {
                    it.copy(outgoingCall = null, statusMessage = AppStrings.get(S.app_call_timeout_no_answer), statusIsError = true)
                }
                if (plan.sendCancelCallId.isNotEmpty()) {
                    val cancelRes = runSuspendCatching { httpClient.cancelCall(plan.sendCancelCallId, "timeout") }.getOrNull()
                    if (authRev == httpClient.currentAuthRevision()) {
                        callCoordinator.onCancelOutgoingFinished(authRev, callGen, cancelRes is ApiResult.Success)
                    }
                }
            } else {
                mutableUiState.update {
                    it.copy(incomingCall = null, statusMessage = AppStrings.get(S.app_call_incoming_timeout), statusIsError = true)
                }
            }
        }
    }

    private fun terminalReasonMessage(reason: Int): String = AppStrings.get(
        when (reason) {
            CallInviteNative.REASON_REJECTED -> S.app_call_rejected
            CallInviteNative.REASON_TIMEOUT -> S.app_call_timeout_no_answer
            CallInviteNative.REASON_CANCELLED -> S.app_call_cancelled
            else -> S.app_call_ended
        }
    )

    private fun handleCredentialRejected(revision: Long, rejection: CredentialRejection) {
        if (revision != httpClient.currentAuthRevision()) return
        val notice = AppStrings.get(
            when (rejection) {
                CredentialRejection.Expired -> S.app_session_cred_expired
                CredentialRejection.Invalid -> S.app_session_cred_invalid
                CredentialRejection.Replaced -> S.app_session_cred_replaced
                CredentialRejection.None -> return
            }
        )
        forceKickToLogin(notice)
    }

    private fun forceKickToLogin(reason: String) {
        retireAccountWork()
        pushRegistrationStore.clearSyncedFingerprint()
        Log.w(E2E_LOG_TAG, "[Auth] forceKickToLogin")
        meetingEngine.leaveRoom()
        stopOverlayAnnotationIfRunning()
        eventStream.stop()
        credentialStore.clearSessionToken()
        httpClient.setSession(null)
        syncCoordinatorsAuthGeneration()
        teardownLocalSession(kickedNotice = reason)
    }

    private fun startRealMeetingWithCredentials(
        credentials: LiveKitAuthCredentials,
        title: String,
        code: String,
        mediaType: CallMediaType? = null,
        encryptionRequired: Boolean? = null,
        autoMicOverride: Boolean? = null,
        autoCamOverride: Boolean? = null,
        enableE2eeOverride: Boolean? = null,
        e2eeKeyOverride: ByteArray? = null,
        localDisplayNameOverride: String? = null,
        initialHostUserId: String? = null,
    ): String? {
        val st = mutableUiState.value
        val settings = settingsStore.state.value
        val displayName = localDisplayNameOverride?.trim()?.takeIf { it.isNotEmpty() }
            ?: st.currentUser?.displayName
            ?: st.savedMeta.displayName
        val allowInsecure = st.currentUser?.allowInsecureHttp ?: st.savedMeta.allowInsecureHttp
        val selectedKey = e2eeKeyOverride ?: meetingKey
        val admission = decideEncryptionAdmission(
            mergeEncryptionRequirement(encryptionRequired, credentials.e2eeRequired), enableE2eeOverride, settings.e2eeDefault,
            selectedKey != null && selectedKey.isNotEmpty()
        )
        if (admission == EncryptionAdmission.MissingKey || admission == EncryptionAdmission.UnknownPolicy) {
            e2eeKeyOverride?.fill(0)
            val reason = AppStrings.get(
                if (admission == EncryptionAdmission.UnknownPolicy) {
                    S.app_meeting_e2ee_unknown_policy
                } else {
                    S.app_meeting_e2ee_key_missing_join
                }
            )
            mutableUiState.update {
                if (it.activeLiveKit !== credentials) it else it.copy(
                    activeLiveKit = null,
                    activeMeetingId = "",
                    activeMeetingTitle = AppStrings.get(S.app_default_meeting_title),
                    activeMeetingCode = "",
                    isActiveMeetingHost = false,
                    actionBusy = false,
                    statusMessage = reason,
                    statusIsError = true
                )
            }
            return reason
        }
        val finalE2ee = admission == EncryptionAdmission.Encrypted
        val finalKey = if (finalE2ee) {
            e2eeKeyOverride ?: selectedKey?.copyOf()
        } else {
            e2eeKeyOverride?.fill(0)
            null
        }
        Log.i(E2E_LOG_TAG, "[Call] startRealMeeting meetingId=${credentials.meetingId} allowInsecure=$allowInsecure")
        logPrejoinDeviceChecks()
        meetingEngine.joinRoom(
            credentials = credentials,
            title = title,
            code = code,
            localDisplayName = displayName,
            allowInsecureHttp = allowInsecure,
            autoMicOnJoin = autoMicOverride ?: settings.autoMicOnJoin,
            autoCamOnJoin = if (mediaType == CallMediaType.Audio) false else (autoCamOverride ?: settings.autoCamOnJoin),
            e2eeSharedKey = finalKey,
            enableE2ee = finalE2ee,
            codecPreference = settings.codecPreference,
            audioRoute = settings.audioRoute,
            participantNameResolver = ::resolveKnownUserDisplayName,
            initialFrontCamera = settings.preferFrontCamera
        )
        initialHostUserId?.trim()?.takeIf { it.isNotEmpty() }?.let {
            meetingEngine.updateMeetingHost(credentials.meetingId, it)
        }
        refreshActiveMeetingHostRole(credentials.meetingId)
        mutableNavEvents.tryEmit(AppNavEvent.NavigateMeeting)
        return null
    }

    private fun resolveKnownUserDisplayName(userId: String): String? {
        if (userId.isBlank()) return null
        val st = mutableUiState.value
        st.currentUser?.takeIf { it.userId == userId }?.let { return it.displayName }
        st.contacts.firstOrNull { it.userId == userId }?.name?.takeIf { it.isNotBlank() }?.let { return it }
        st.directoryResults.firstOrNull { it.userId == userId }?.name?.takeIf { it.isNotBlank() }?.let { return it }
        for (members in st.deptMembers.values) {
            members.firstOrNull { it.userId == userId }?.name?.takeIf { it.isNotBlank() }?.let { return it }
        }
        st.incomingCall?.takeIf { it.callerUserId == userId }?.callerNickname?.takeIf { it.isNotBlank() }?.let { return it }
        st.outgoingCall?.takeIf { it.calleeUserId == userId }?.calleeNickname?.takeIf { it.isNotBlank() }?.let { return it }
        return null
    }

    private fun logPrejoinDeviceChecks() {
        val settings = settingsStore.state.value
        val check = deviceChecks.snapshot(settings.preferFrontCamera, settings.audioRoute)
        Log.i(E2E_LOG_TAG, "[PrejoinDevices] mic=${check.microphone} camera=${check.camera} speaker=${check.speaker}")
    }

    private fun stopOverlayAnnotationIfRunning() {
        if (overlayStopper != null) {
            overlayStopper.invoke()
        } else {
            runCatching { OverlayAnnotationService.stop(appContext) }
        }
    }

    internal fun closeForTest() {
        meetingEngine.setAssistantSessionPersistenceListener(null)
        retireAccountWork()
        eventStream.stop()
        scope.cancel()
    }

    private fun teardownLocalSession(kickedNotice: String?) {
        stopOverlayAnnotationIfRunning()
        deviceChecks.clear()
        synchronized(sessionFallbackKeyLock) {
            sessionFallbackChatKeys.clear()
            sessionFallbackSpeechKeys.clear()
        }
        mutableAiAssistantApiKey.value = ""
        mutableAiApiKeyPersisted.value = false
        mutableAiVoiceApiKey.value = ""
        mutableAiSpeechApiKeyPersisted.value = false
        mutableUiState.update {
            AppSessionUiState(
                savedMeta = credentialStore.loadSavedMetadata(),
                hasSavedToken = credentialStore.hasSavedToken(),
                kickedNotice = kickedNotice
            )
        }
        meetingEngine.setAssistantSessions("", emptyList())
        mutableNavEvents.tryEmit(AppNavEvent.NavigateLogin)
    }

    private fun applyPresence(items: List<ContactUi>): List<ContactUi> {
        if (items.isEmpty()) return items
        return items.map { contact ->
            val p = presenceSnapshot[contact.userId] ?: return@map contact
            contact.copy(
                status = p.status,
                statusDetail = p.status.label
            )
        }
    }

    private fun formatMeetingCode(rawId: String): String {
        val clean = rawId.trim()
        if (clean.length == 9 && clean.all { it.isDigit() }) {
            return "${clean.substring(0, 3)} ${clean.substring(3, 6)} ${clean.substring(6, 9)}"
        }
        return clean
    }

    private fun formatApiError(prefix: String, error: ApiError): String {
        val key = ProtocolNative.classifyOpenMeetingError(
            error.layer.ordinal,
            error.code,
            error.businessCode,
            error.message,
            error.isTokenExpired
        )
        return OpenMeetingErrorFormatter.formatByErrorKey(prefix, key, error)
    }

    private companion object {
        const val E2E_LOG_TAG = "CohavoraE2E"
    }
}
