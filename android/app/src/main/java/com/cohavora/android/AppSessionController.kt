// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.app.Activity
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.net.ConnectivityManager
import android.net.Network
import android.os.Build
import android.os.CancellationSignal
import android.os.Process
import com.cohavora.core.model.AiAgentProfile
import com.cohavora.core.model.AiCaptionDisplayMode
import com.cohavora.core.model.AiChatMode
import com.cohavora.core.model.AiKeyStoragePolicy
import com.cohavora.core.model.AiProtocolDialect
import com.cohavora.core.model.AiSpeechProfile
import com.cohavora.core.model.AiSpeechSourceMode
import com.cohavora.core.model.AiTranslationWorkingMode
import com.cohavora.core.model.AppSettingsState
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.AppearanceMode
import com.cohavora.core.model.VisualEffectMode
import com.cohavora.core.model.AudioRoute
import com.cohavora.core.model.ActiveSessionInfo
import com.cohavora.core.model.ApiError
import com.cohavora.core.model.ApiFailureLayer
import com.cohavora.core.model.mergeEncryptionRequirement
import com.cohavora.core.model.ApiResult
import com.cohavora.core.model.EncryptionAdmission
import com.cohavora.core.model.decideEncryptionAdmission
import com.cohavora.core.model.AuthUserSession
import com.cohavora.core.model.S as ModelS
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
import com.cohavora.core.model.MeetingAssistantUi
import com.cohavora.core.model.MeetingDisconnectNoticeFormatter
import com.cohavora.core.model.MeetingEndedNotice
import com.cohavora.core.model.MeetingLayoutMode
import com.cohavora.core.model.MeetingScheduleItem
import com.cohavora.core.model.MeetingViewportCommand
import com.cohavora.core.model.OpenMeetingErrorFormatter
import com.cohavora.core.model.OrgDepartmentUi
import com.cohavora.core.model.PresenceStatus
import com.cohavora.core.model.RoomAgentTranslationConfig
import com.cohavora.core.model.RoomSessionKey
import com.cohavora.core.model.ShareQualityMode
import com.cohavora.core.model.VideoCodecPreference
import com.cohavora.core.model.ViewportIntentUi
import com.cohavora.core.model.WorkspaceMode
import com.cohavora.feature.channel.ChannelWorkspaceController
import com.cohavora.kernel.GuildPolicyNative
import com.cohavora.core.model.normalizeMeetingId
import com.cohavora.core.model.removeEndedMeetingFromList
import com.cohavora.core.media.MeetingAssistantCommand
import com.cohavora.core.media.MeetingRoomEngine
import com.cohavora.core.media.PrejoinDeviceChecks
import com.cohavora.feature.annotation.OverlayAnnotationService
import com.cohavora.core.network.AuthRequestPolicy
import com.cohavora.core.network.CredentialRejection
import com.cohavora.core.network.CredentialRejectionV2
import com.cohavora.core.network.MeetingCatalogCoordinatorBridge
import com.cohavora.core.network.OpenMeetingHttpClient
import com.cohavora.core.network.OpenMeetingJsonParsers
import com.cohavora.core.network.S as NetworkS
import com.cohavora.core.network.ServiceEndpointPolicy
import com.cohavora.core.network.SessionRecoveryAction
import com.cohavora.core.network.TokenRefreshOutcome
import com.cohavora.core.network.UserEventStreamClient
import com.cohavora.core.network.UserStreamEvent
import com.cohavora.kernel.CohavoraLog
import com.cohavora.kernel.PresenceWatchNative
import com.cohavora.kernel.ProtocolNative
import com.cohavora.kernel.runCatchingLogged
import com.cohavora.core.storage.AiSecretStore
import com.cohavora.core.storage.AiSessionHistoryStore
import com.cohavora.core.storage.AppSettingsStore
import com.cohavora.core.storage.BiometricEnrollPrepareResult
import com.cohavora.core.storage.BiometricProtectionMode
import com.cohavora.core.storage.BiometricRestoreResult
import com.cohavora.core.storage.BiometricUnlockPrepareResult
import com.cohavora.core.storage.CredentialStore
import com.cohavora.core.storage.PushRegistrationStore
import com.cohavora.feature.auth.AndroidBiometricAuth
import com.cohavora.feature.auth.BiometricAvailability
import com.cohavora.feature.auth.BiometricStrength
import com.cohavora.feature.home.ScheduledMeetingChanges
import com.cohavora.kernel.AuthRequestPolicyNative
import com.cohavora.android.push.PushWakeManager
import com.cohavora.android.push.PushWakeSignal
import com.cohavora.core.storage.SavedSessionMetadata
import java.util.Locale
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Deferred
import kotlinx.coroutines.withContext
import kotlinx.coroutines.channels.Channel
import com.cohavora.core.model.CopilotSessionData
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.async
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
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
    val biometricProtected: Boolean = false,
    val biometricLoginMode: Int = AuthRequestPolicyNative.BIO_LOGIN_PASSWORD_ONLY,
    val biometricLogoutMode: Int = AuthRequestPolicyNative.BIO_LOGOUT_DIRECT_REVOKE,
    val shouldAutoPromptBiometric: Boolean = false,
    val shouldHideUnprotectedResume: Boolean = false,
    val showBiometricEnrollDialog: Boolean = false,
    val biometricPromptActive: Boolean = false,
    val biometricDeviceReady: Boolean = false,
    val biometricStrongCrypto: Boolean = false,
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
    val blockedContacts: List<ContactUi> = emptyList(),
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
    val isActiveDirectCall: Boolean = false,
    val endingMeetingBusy: Boolean = false,
    val hasMeetingKey: Boolean = false,
    val userProfile: UserProfileDetail = UserProfileDetail(),
    val incomingCall: CallSessionUi? = null,
    val outgoingCall: CallSessionUi? = null,
    val activeSessions: List<ActiveSessionInfo> = emptyList(),
    val activeSessionsLoading: Boolean = false,
    val revokingSessionId: String? = null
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
    private val sessionEndedFlow: Flow<Pair<String, String?>> = meetingEngine.currentSessionEnded,
    private val hostRefreshIntervalMs: Long = 5_000L,
    private val httpReadTimeoutMs: Long = 15_000L,
    private val httpRetryDelayMs: Long = 120L,
    private val pushRegistrationStore: PushRegistrationStore = PushRegistrationStore(context.applicationContext),
    private val aiSecretStore: AiSecretStore = AiSecretStore(context.applicationContext),
    private val aiSessionHistoryStore: AiSessionHistoryStore = AiSessionHistoryStore(context.applicationContext),
    private val activePushProviderResolver: (() -> String?)? = null,
) {
    private val appContext = context.applicationContext
    val deviceChecks = PrejoinDeviceChecks(context)
    private val scope = CoroutineScope(SupervisorJob() + mainDispatcher)
    private val sessionJobs = kotlinx.coroutines.SupervisorJob()
    private val sessionScope = CoroutineScope(sessionJobs + mainDispatcher)
    private var cancelPendingJoin: (() -> Unit)? = null
    private var pendingAdmissionMeetingId: String = ""
    @Volatile
    private var inFlightPushSyncKey: String? = null
    @Volatile
    private var inFlightPushSyncProvider: String? = null
    private var meetingKey: ByteArray? = null
    private val catalogCoordinator = MeetingCatalogCoordinatorBridge()
    private val refreshMutex = Mutex()
    private var inFlightRefresh: CompletableDeferred<TokenRefreshOutcome>? = null
    private var proactiveRefreshJob: Job? = null
    val assistantState: StateFlow<MeetingAssistantUi> = meetingEngine.assistantState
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
    private val viewportCommandSeq = java.util.concurrent.atomic.AtomicLong(0L)
    private val mutableViewportCommand = MutableStateFlow<MeetingViewportCommand?>(null)
    val viewportCommand: StateFlow<MeetingViewportCommand?> = mutableViewportCommand.asStateFlow()

    fun dispatchMeetingViewportCommand(
        layoutMode: MeetingLayoutMode? = null,
        page: Int? = null,
        clearPinned: Boolean = false
    ) {
        mutableViewportCommand.value = MeetingViewportCommand(
            sequence = viewportCommandSeq.incrementAndGet(),
            layoutMode = layoutMode,
            page = page,
            clearPinned = clearPinned
        )
    }

    fun clearMeetingViewportCommand() {
        mutableViewportCommand.value = null
    }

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
        val protocol: AiProtocolDialect = AiProtocolDialect.OpenAiChatSse,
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

    private fun reloadActiveAiSecretState(
        user: AuthUserSession? = mutableUiState.value.currentUser,
        allowLegacyMigration: Boolean = false,
    ) {
        val scopeKey = currentAccountScopeKey(user)
        aiSecretStore.setActiveAccountScope(scopeKey.orEmpty(), allowLegacyMigration = allowLegacyMigration)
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

    private val historyWriteLock = Any()
    @Volatile private var historyWrites: Channel<Pair<String, List<CopilotSessionData>>>? = null

    private var historyWriter: Deferred<Boolean>? = null

    private fun stopHistoryWrites(discard: Boolean = false) {
        meetingEngine.setAssistantSessionPersistenceListener(null)
        val old = historyWrites
        if (discard) {
            historyWrites = null
            historyWriter = null
            old?.cancel()
        } else {
            // Closing, unlike cancellation, delivers the last accepted snapshot to its original account.
            old?.close()
        }
    }

    private fun startHistoryWrites(key: String) {
        val writes = Channel<Pair<String, List<CopilotSessionData>>>(Channel.CONFLATED)
        historyWrites = writes
        historyWriter = scope.async(Dispatchers.IO) {
            var saved = true
            for ((activeId, sessions) in writes) {
                saved = synchronized(historyWriteLock) {
                    if (historyWrites !== writes || !settingsStore.state.value.activeAiProfile().persistHistory) {
                        return@synchronized true
                    }
                    runCatching { aiSessionHistoryStore.saveSessions(key, activeId, sessions) }.getOrDefault(false)
                }
                if (!saved) scope.launch {
                    if (historyWrites === writes) mutableUiState.update {
                        it.copy(statusMessage = AppStrings.get(S.app_ai_history_save_failed), statusIsError = true)
                    }
                }
            }
            saved
        }
        meetingEngine.setAssistantSessionPersistenceListener { activeId, sessions ->
            if (settingsStore.state.value.activeAiProfile().persistHistory) writes.trySend(activeId to sessions)
        }
    }

    fun clearSavedAiChatHistory(): Boolean {
        val key = currentAccountScopeKey() ?: return false
        stopHistoryWrites(discard = true)
        // Drain an already started save before removing its files.
        val cleared = synchronized(historyWriteLock) { aiSessionHistoryStore.clearSessions(key) }
        if (cleared) meetingEngine.setAssistantSessions("", emptyList())
        startHistoryWrites(key)
        return cleared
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
            protocol = profile.protocol,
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

    internal inline fun <T> runSuspendCatching(op: String = "suspend_op", block: () -> T): Result<T> = try {
        Result.success(block())
    } catch (e: CancellationException) {
        throw e
    } catch (t: Throwable) {
        CohavoraLog.w("CohavoraE2E", op, t)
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

    fun updateMeetingVideoRouteVisible(visible: Boolean, channelStage: RoomSessionKey?) =
        meetingEngine.setMeetingVideoRouteVisible(visible, channelStage)

    private fun syncCoordinatorsAuthGeneration() {
        val rev = httpClient.currentAuthRevision()
        callSignalingCoordinator.resetForAuthGeneration(rev)
        catalogCoordinator.resetForAuthGeneration(rev)
        contactsOrgCoordinator.resetForAuthGeneration(rev)
    }

    private fun retireAccountWork() {
        cancelPendingJoin?.invoke()
        cancelPendingJoin = null
        stopHistoryWrites()
        stopHostRefresh()
        proactiveRefreshJob?.cancel()
        proactiveRefreshJob = null
        contactsOrgCoordinator.retireAccountWork()
        inFlightPushSyncKey = null
        inFlightPushSyncProvider = null
        sessionJobs.children.forEach { it.cancel() }
        meetingEngine.resetAssistantSession()
        syncCoordinatorsAuthGeneration()
        meetingKey?.fill(0)
        meetingKey = null
        aiSecretStore.setActiveAccountScope("")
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
        if (activeWorkspaceMode == WorkspaceMode.CHANNEL) {
            channelWorkspaceController.disconnectVoice(notifyBackend = false)
            channelWorkspaceController.bindAuthenticatedSession(null)
        }
        mutableUiState.update { it.copy(hasMeetingKey = false) }
    }

    private val credentialStore = CredentialStore(context.applicationContext)
    private val eventStream = UserEventStreamClient()

    /**
     * Process-locked workspace mode determined once at startup; changes to
     * [AppSettingsState.configuredWorkspaceMode] take effect only after restarting the app process.
     */
    val activeWorkspaceMode: WorkspaceMode =
        (context.applicationContext as? CohavoraApplication)?.activeWorkspaceMode
            ?: settingsStore.state.value.configuredWorkspaceMode

    private val httpClient = OpenMeetingHttpClient(
        retryDelayMs = httpRetryDelayMs,
        readTimeoutMs = httpReadTimeoutMs,
        onCredentialRejected = { revision, rejection ->
            scope.launch {
                handleCredentialRejected(revision, rejection)
            }
        }
    )

    private var lastDefaultMeetingTitle: String = AppStrings.get(S.app_default_meeting_title)
    private var lastDefaultHostName: String = AppStrings.get(NetworkS.net_default_host_name)

    private val mutableUiState = MutableStateFlow(
        AppSessionUiState(
            savedMeta = credentialStore.loadSavedMetadata(),
            hasSavedToken = credentialStore.hasSavedToken(),
            biometricProtected = credentialStore.isBiometricProtected()
        )
    )
    val uiState: StateFlow<AppSessionUiState> = mutableUiState.asStateFlow()

    private val mutableNavEvents = MutableSharedFlow<AppNavEvent>(extraBufferCapacity = 16)
    val navEvents: SharedFlow<AppNavEvent> = mutableNavEvents.asSharedFlow()

    private val contactsOrgCoordinator = ContactsOrgCoordinator(
        appContext = appContext,
        sessionScopeProvider = { sessionScope },
        httpClient = httpClient,
        eventStream = eventStream,
        uiStateProvider = { mutableUiState.value },
        updateUiState = { transform -> mutableUiState.update(transform) },
        formatApiError = ::formatApiError,
    )

    val channelWorkspaceController: ChannelWorkspaceController by lazy(LazyThreadSafetyMode.SYNCHRONIZED) {
        ChannelWorkspaceController(
            httpClient = httpClient,
            eventStream = eventStream,
            meetingEngine = meetingEngine,
            settingsStore = settingsStore,
            mainDispatcher = mainDispatcher,
            hasActiveDirectCallProvider = {
                val st = mutableUiState.value
                st.isActiveDirectCall || st.incomingCall != null || st.outgoingCall != null
            },
        )
    }

    @Volatile
    private var workspaceRestartInProgress = false

    @Volatile
    private var logoutVoiceCleanupInProgress = false

    fun needsWorkspaceModeRestart(
        configuredMode: WorkspaceMode = settingsStore.state.value.configuredWorkspaceMode
    ): Boolean = GuildPolicyNative.needsWorkspaceModeRestart(
        activeWorkspaceMode.code,
        configuredMode.code
    )

    /**
     * Cleanly tears down active MeetingRoomEngine / voice channel sessions (awaiting `/guild/leave_voice`
     * or `/meeting/leave_meeting` up to 600ms so no ghost voice seat remains on the server), stops foreground
     * media & screen-share services, closes UserEventStreamClient, synchronously flushes AppSettingsStore
     * to disk, and restarts the application task in a fresh process.
     */
    fun restartApplicationForWorkspaceMode(hostContext: Context = appContext) {
        if (workspaceRestartInProgress) return
        workspaceRestartInProgress = true
        val hostActivityRef = java.lang.ref.WeakReference(hostContext as? Activity)
        val safeAppContext = hostContext.applicationContext ?: appContext
        scope.launch {
            var triggered = false
            try {
                if (activeWorkspaceMode == WorkspaceMode.CHANNEL &&
                    (channelWorkspaceController.uiState.value.isVoiceConnected ||
                        channelWorkspaceController.uiState.value.voiceJoining)
                ) {
                    channelWorkspaceController.disconnectVoiceBeforeRestart(timeoutMs = 600L)
                }
                val activeMeetingId = mutableUiState.value.activeMeetingId
                if (activeMeetingId.isNotEmpty() || meetingEngine.uiState.value.hasActiveMeeting) {
                    val shouldNotifyMeetingLeave = activeMeetingId.isNotEmpty() &&
                        !activeMeetingIsDirectLiveKit &&
                        mutableUiState.value.currentUser?.effectiveIsLocalOnlyGuest != true
                    clearMeetingViewportCommand()
                    stopHostRefresh()
                    meetingEngine.stopScreenShare()
                    meetingEngine.leaveRoom()
                    stopOverlayAnnotationIfRunning()
                    if (shouldNotifyMeetingLeave) {
                        kotlinx.coroutines.withTimeoutOrNull(600L) {
                            runSuspendCatching("leave_meeting_before_restart") {
                                httpClient.leaveMeeting(activeMeetingId)
                            }
                        }
                    }
                } else {
                    meetingEngine.stopScreenShare()
                    meetingEngine.leaveRoom()
                }
                ScreenShareForegroundService.stop(appContext)
                MeetingForegroundService.sync(context = appContext, active = false, title = "")
                stopOverlayAnnotationIfRunning()
                eventStream.stop()
                settingsStore.flushSynchronously()

                val launchCtx: Context = hostActivityRef.get()?.takeUnless { it.isDestroyed } ?: safeAppContext
                WorkspaceRestartActivity.triggerRestart(
                    hostContext = launchCtx,
                    finishHostAction = { hostActivityRef.get()?.finishAffinity() }
                )
                triggered = true
            } finally {
                if (!triggered) {
                    workspaceRestartInProgress = false
                }
            }
        }
    }

    private val callSignalingCoordinator = CallSignalingCoordinator(
        sessionScopeProvider = { sessionScope },
        mainDispatcher = mainDispatcher,
        httpClient = httpClient,
        eventStream = eventStream,
        settingsStore = settingsStore,
        meetingEngine = meetingEngine,
        catalogCoordinator = catalogCoordinator,
        uiStateProvider = { mutableUiState.value },
        updateUiState = { transform -> mutableUiState.update(transform) },
        formatApiError = ::formatApiError,
        formatMeetingCode = ::formatMeetingCode,
        copyMeetingKey = { meetingKey?.copyOf() },
        startRealMeetingWithCredentials = { creds, title, code, mediaType, encReq, key, callMode ->
            startRealMeetingWithCredentials(
                credentials = creds,
                title = title,
                code = code,
                mediaType = mediaType,
                encryptionRequired = encReq,
                e2eeKeyOverride = key,
                callMode = callMode,
            )
        },
        canAutoResumeForPush = {
            !mutableUiState.value.isAuthenticated &&
                !credentialStore.isBiometricProtected() &&
                mutableUiState.value.savedMeta.autoLogin &&
                credentialStore.hasSavedToken()
        },
        resumeSavedSessionAutomatic = { resumeSavedSession(automatic = true) },
    )

    private var isColdStartLaunch: Boolean = true
    private var coldStartAutoPromptConsumed: Boolean = false
    private var lockedByUserThisSession: Boolean = false
    private var exitedFromError: Boolean = false
    private var activeBiometricCancel: CancellationSignal? = null
    private var registeredNetworkCallback: ConnectivityManager.NetworkCallback? = null
    private var connectivityManagerRef: ConnectivityManager? = null
    @Volatile
    private var lastObservedNetworkHandle: Long? = null
    @Volatile
    private var activeMeetingIsDirectLiveKit: Boolean = false

    init {
        meetingEngine.setAssistantChatMode(settingsStore.state.value.aiChatMode)
        meetingEngine.setTranslationIncludeLocalMic(settingsStore.state.value.aiTranslationIncludeLocalMic)
        observeAppLanguageChanges()
        observeEventStream()
        observeMeetingSessionEnded()
        registerNetworkChangeObserver()
        httpClient.onTokenRefreshNeeded = { failedToken ->
            refreshAccessTokenSingleFlight(failedToken)
        }
        httpClient.onCredentialRejectedV2 = { revision, rejection ->
            scope.launch {
                handleCredentialRejectedV2(revision, rejection)
            }
        }
        eventStream.onRecoverableAccessExpired = { failedToken ->
            refreshAccessTokenSingleFlight(failedToken)
        }
        val initialMeta = mutableUiState.value.savedMeta
        val initialBioReady = AndroidBiometricAuth.checkAvailability(appContext) == BiometricAvailability.Ready
        evaluateAndApplyBiometricPolicy(deviceReady = initialBioReady)
        if (!credentialStore.isBiometricProtected() && initialMeta.autoLogin && credentialStore.hasSavedToken()) {
            resumeSavedSession(automatic = true)
        }
    }

    fun onLoginScreenBiometricAvailabilityChanged(deviceReady: Boolean) {
        evaluateAndApplyBiometricPolicy(deviceReady = deviceReady)
    }

    private fun evaluateAndApplyBiometricPolicy(
        deviceReady: Boolean = AndroidBiometricAuth.checkAvailability(appContext) == BiometricAvailability.Ready,
        showEnrollPromptAfterPasswordLogin: Boolean = false,
        promptActiveOverride: Boolean? = null
    ) {
        var hasSaved = credentialStore.hasSavedToken()
        var bioProtected = credentialStore.isBiometricProtected()
        val meta = credentialStore.loadSavedMetadata()
        val user = mutableUiState.value.currentUser
        val scopeServer = user?.serverBaseUrl ?: meta.serverUrl
        val scopeUser = user?.userId ?: meta.userId
        val enrollDismissed = if (scopeUser.isNotBlank()) {
            credentialStore.isEnrollPromptDismissed(scopeServer, scopeUser)
        } else {
            false
        }
        val promptActive = promptActiveOverride ?: mutableUiState.value.biometricPromptActive
        var decision = AuthRequestPolicyNative.evaluateBiometric(
            hasSaved,
            bioProtected,
            deviceReady,
            lockedByUserThisSession,
            exitedFromError,
            meta.rememberAccount,
            enrollDismissed,
            false,
            isColdStartLaunch && !coldStartAutoPromptConsumed,
            promptActive
        )
        var invalidatedNotice: String? = null
        if (decision.shouldInvalidateBiometricBinding) {
            credentialStore.invalidateBiometricBinding()
            hasSaved = credentialStore.hasSavedToken()
            bioProtected = credentialStore.isBiometricProtected()
            invalidatedNotice = AppStrings.get(S.app_auth_err_biometric_unenrolled)
            decision = AuthRequestPolicyNative.evaluateBiometric(
                hasSaved,
                bioProtected,
                deviceReady,
                lockedByUserThisSession,
                exitedFromError,
                meta.rememberAccount,
                enrollDismissed,
                false,
                isColdStartLaunch && !coldStartAutoPromptConsumed,
                promptActive
            )
        }
        val isStrong = credentialStore.biometricMode() == BiometricProtectionMode.STRONG_CRYPTO
        mutableUiState.update { state ->
            state.copy(
                savedMeta = credentialStore.loadSavedMetadata(),
                hasSavedToken = hasSaved,
                biometricProtected = bioProtected,
                biometricLoginMode = decision.loginMode,
                biometricLogoutMode = decision.logoutMode,
                shouldAutoPromptBiometric = decision.shouldAutoPromptBiometric,
                shouldHideUnprotectedResume = decision.shouldHideUnprotectedResume,
                showBiometricEnrollDialog = if (showEnrollPromptAfterPasswordLogin) {
                    decision.shouldShowEnrollPrompt
                } else {
                    state.showBiometricEnrollDialog
                },
                biometricPromptActive = promptActive,
                biometricDeviceReady = deviceReady,
                biometricStrongCrypto = isStrong,
                authError = invalidatedNotice ?: state.authError
            )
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
        val prevTitle = lastDefaultMeetingTitle
        val prevHost = lastDefaultHostName
        val nextTitle = AppStrings.get(S.app_default_meeting_title)
        val nextHost = AppStrings.get(NetworkS.net_default_host_name)
        lastDefaultMeetingTitle = nextTitle
        lastDefaultHostName = nextHost
        meetingEngine.refreshLocaleLabels()
        mutableUiState.update { state ->
            val updatedGroups = contactsOrgCoordinator.refreshLocalizedGroupDefaults(state.contactGroups)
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
            val deviceId = credentialStore.getOrCreateDeviceId()
            val deviceName = listOfNotNull(Build.MANUFACTURER, Build.MODEL)
                .map { it.trim() }
                .filter { it.isNotEmpty() }
                .distinct()
                .joinToString(" ")
                .ifBlank { "Android" }
            val appVersion = runCatchingLogged(E2E_LOG_TAG, "build_version_name") { BuildConfig.VERSION_NAME }.getOrDefault("1.0.0")
            when (val result = httpClient.login(
                account = account,
                password = password,
                registrationBaseUrl = regEval.canonicalUrl,
                deviceId = deviceId,
                deviceName = deviceName,
                appVersion = appVersion
            )) {
                is ApiResult.Success -> {
                    CohavoraLog.i(E2E_LOG_TAG, "Auth", "login success")
                    completeAuthenticatedLogin(
                        session = result.data,
                        rememberAccount = remember,
                        autoLogin = autoLogin,
                        fromExplicitPasswordLogin = true
                    )
                }
                is ApiResult.Failure -> {
                    CohavoraLog.warn(E2E_LOG_TAG, "Auth", "login failed code=${result.error.code} layer=${result.error.layer}")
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

    fun guestLogin(
        nickname: String,
        serverUrl: String,
        allowInsecureHttp: Boolean
    ) {
        if (mutableUiState.value.authBusy) return
        val cleanNick = nickname.trim().ifEmpty {
            AppStrings.get(
                S.app_guest_default_nickname_fmt,
                (1000 + (System.currentTimeMillis() % 9000L)).toInt()
            )
        }
        val trimmedServer = serverUrl.trim()
        if (trimmedServer.isEmpty()) {
            val localGuest = AuthUserSession(
                userId = "guest_local_${java.util.UUID.randomUUID().toString().replace("-", "").take(12)}",
                account = "",
                nickname = cleanNick,
                faceUrl = "",
                token = "guest_token_${java.util.UUID.randomUUID().toString().replace("-", "")}",
                serverBaseUrl = mutableUiState.value.savedMeta.serverUrl,
                allowInsecureHttp = allowInsecureHttp,
                isGuest = true,
                isLocalOnlyGuest = true
            )
            httpClient.setSession(localGuest)
            completeAuthenticatedLogin(
                session = localGuest,
                rememberAccount = false,
                autoLogin = false,
                persistSession = false,
                fromExplicitPasswordLogin = false
            )
            mutableUiState.update {
                it.copy(
                    statusMessage = AppStrings.get(S.app_guest_offline_direct_mode_info),
                    statusIsError = false
                )
            }
            return
        }

        val endpointEval = httpClient.configureEndpoint(trimmedServer, allowInsecureHttp)
        if (!endpointEval.requestAllowed) {
            mutableUiState.update {
                it.copy(authError = endpointEval.reason.ifBlank { AppStrings.get(S.app_auth_err_invalid_server) })
            }
            return
        }

        mutableUiState.update {
            it.copy(authBusy = true, authError = null, kickedNotice = null, statusMessage = null, statusIsError = false)
        }

        sessionScope.launch {
            val deviceId = credentialStore.getOrCreateDeviceId()
            val deviceName = listOfNotNull(Build.MANUFACTURER, Build.MODEL)
                .map { it.trim() }
                .filter { it.isNotEmpty() }
                .distinct()
                .joinToString(" ")
                .ifBlank { "Android" }
            val appVersion = runCatchingLogged(E2E_LOG_TAG, "build_version_name") { BuildConfig.VERSION_NAME }.getOrDefault("1.0.0")
            when (val result = httpClient.guestLogin(
                nickname = cleanNick,
                deviceId = deviceId,
                deviceName = deviceName,
                appVersion = appVersion
            )) {
                is ApiResult.Success -> {
                    CohavoraLog.i(E2E_LOG_TAG, "Auth", "guestLogin success")
                    completeAuthenticatedLogin(
                        session = result.data.copy(isGuest = true, isLocalOnlyGuest = false),
                        rememberAccount = false,
                        autoLogin = false,
                        persistSession = false,
                        fromExplicitPasswordLogin = false
                    )
                }
                is ApiResult.Failure -> {
                    val err = result.error
                    val serverUnreachable =
                        err.layer == ApiFailureLayer.Network ||
                            err.layer == ApiFailureLayer.Http ||
                            err.httpStatus == 404 ||
                            err.httpStatus >= 500 ||
                            err.code < 0
                    if (serverUnreachable) {
                        CohavoraLog.warn(E2E_LOG_TAG, "Auth", "guestLogin server unreachable; falling back to local direct-token guest mode")
                        val fallbackSession = AuthUserSession(
                            userId = "guest_local_${java.util.UUID.randomUUID().toString().replace("-", "").take(12)}",
                            account = "",
                            nickname = cleanNick,
                            faceUrl = "",
                            token = "guest_token_${java.util.UUID.randomUUID().toString().replace("-", "")}",
                            serverBaseUrl = endpointEval.canonicalUrl,
                            allowInsecureHttp = allowInsecureHttp,
                            isGuest = true,
                            isLocalOnlyGuest = true
                        )
                        httpClient.setSession(fallbackSession)
                        completeAuthenticatedLogin(
                            session = fallbackSession,
                            rememberAccount = false,
                            autoLogin = false,
                            persistSession = false,
                            fromExplicitPasswordLogin = false
                        )
                        mutableUiState.update {
                            it.copy(
                                statusMessage = AppStrings.get(S.app_guest_offline_direct_mode_info),
                                statusIsError = false
                            )
                        }
                    } else {
                        CohavoraLog.warn(E2E_LOG_TAG, "Auth", "guestLogin failed code=${err.code} layer=${err.layer}")
                        mutableUiState.update {
                            it.copy(
                                authBusy = false,
                                authError = formatApiError(AppStrings.get(S.app_err_prefix_login), err)
                            )
                        }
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

    fun resumeSavedSession() = resumeSavedSession(automatic = false, bypassBiometricGuard = false)

    fun resumeSavedSessionAfterBiometric() = resumeSavedSession(automatic = false, bypassBiometricGuard = true)

    fun requestBiometricUnlock(activity: Activity, automatic: Boolean = false) {
        if (mutableUiState.value.authBusy || mutableUiState.value.biometricPromptActive) return
        if (automatic) {
            if (!mutableUiState.value.shouldAutoPromptBiometric) return
            coldStartAutoPromptConsumed = true
        }
        val deviceReady = AndroidBiometricAuth.checkAvailability(activity) == BiometricAvailability.Ready
        if (!deviceReady) {
            evaluateAndApplyBiometricPolicy(deviceReady = false)
            return
        }
        when (val prep = credentialStore.prepareBiometricUnlock()) {
            BiometricUnlockPrepareResult.KeyPermanentlyInvalidated -> {
                exitedFromError = true
                mutableUiState.update { it.copy(authError = AppStrings.get(S.app_auth_err_biometric_invalidated)) }
                evaluateAndApplyBiometricPolicy(deviceReady = deviceReady, promptActiveOverride = false)
            }
            BiometricUnlockPrepareResult.UnavailableOrCorrupt -> {
                mutableUiState.update { it.copy(authError = AppStrings.get(S.app_auth_err_saved_session_invalid)) }
                evaluateAndApplyBiometricPolicy(deviceReady = deviceReady, promptActiveOverride = false)
            }
            is BiometricUnlockPrepareResult.StrongCipherReady -> {
                val meta = credentialStore.loadSavedMetadata()
                val accountLabel = meta.accountEmail.ifBlank { meta.displayName }
                activeBiometricCancel?.cancel()
                evaluateAndApplyBiometricPolicy(deviceReady = deviceReady, promptActiveOverride = true)
                activeBiometricCancel = AndroidBiometricAuth.authenticateWithCrypto(
                    activity = activity,
                    cipher = prep.cipher,
                    title = AppStrings.get(S.app_biometric_prompt_title),
                    subtitle = AppStrings.get(S.app_biometric_prompt_subtitle, accountLabel),
                    negativeButtonText = AppStrings.get(S.app_biometric_prompt_cancel),
                    notEnrolledMessage = AppStrings.get(S.app_biometric_err_not_enrolled),
                    unavailableMessage = AppStrings.get(S.app_biometric_err_unavailable),
                    fallbackErrorMessage = AppStrings.get(S.app_biometric_failed),
                    onSuccess = { authedCipher ->
                        activeBiometricCancel = null
                        if (authedCipher == null) {
                            mutableUiState.update { it.copy(authError = AppStrings.get(S.app_auth_err_saved_session_invalid)) }
                            evaluateAndApplyBiometricPolicy(promptActiveOverride = false)
                            return@authenticateWithCrypto
                        }
                        when (val restored = credentialStore.restoreSessionWithBiometricCipher(meta, authedCipher)) {
                            is BiometricRestoreResult.Success -> {
                                evaluateAndApplyBiometricPolicy(promptActiveOverride = false)
                                finishBiometricSessionRestore(restored.session)
                            }
                            BiometricRestoreResult.KeyPermanentlyInvalidated -> {
                                exitedFromError = true
                                mutableUiState.update { it.copy(authError = AppStrings.get(S.app_auth_err_biometric_invalidated)) }
                                evaluateAndApplyBiometricPolicy(promptActiveOverride = false)
                            }
                            BiometricRestoreResult.InvalidOrMismatch -> {
                                mutableUiState.update { it.copy(authError = AppStrings.get(S.app_auth_err_saved_session_invalid)) }
                                evaluateAndApplyBiometricPolicy(promptActiveOverride = false)
                            }
                        }
                    },
                    onCanceled = {
                        activeBiometricCancel = null
                        evaluateAndApplyBiometricPolicy(promptActiveOverride = false)
                    },
                    onError = { msg ->
                        activeBiometricCancel = null
                        mutableUiState.update { it.copy(authError = msg) }
                        evaluateAndApplyBiometricPolicy(promptActiveOverride = false)
                    }
                )
            }
            BiometricUnlockPrepareResult.WeakGateReady -> {
                val meta = credentialStore.loadSavedMetadata()
                val accountLabel = meta.accountEmail.ifBlank { meta.displayName }
                activeBiometricCancel?.cancel()
                evaluateAndApplyBiometricPolicy(deviceReady = deviceReady, promptActiveOverride = true)
                activeBiometricCancel = AndroidBiometricAuth.authenticate(
                    activity = activity,
                    title = AppStrings.get(S.app_biometric_prompt_title),
                    subtitle = AppStrings.get(S.app_biometric_prompt_subtitle, accountLabel),
                    negativeButtonText = AppStrings.get(S.app_biometric_prompt_cancel),
                    notEnrolledMessage = AppStrings.get(S.app_biometric_err_not_enrolled),
                    unavailableMessage = AppStrings.get(S.app_biometric_err_unavailable),
                    fallbackErrorMessage = AppStrings.get(S.app_biometric_failed),
                    onSuccess = {
                        activeBiometricCancel = null
                        val restored = credentialStore.restoreSessionAfterWeakBiometricGate(meta)
                        evaluateAndApplyBiometricPolicy(promptActiveOverride = false)
                        if (restored != null) {
                            finishBiometricSessionRestore(restored)
                        } else {
                            mutableUiState.update { it.copy(authError = AppStrings.get(S.app_auth_err_saved_session_invalid)) }
                            evaluateAndApplyBiometricPolicy()
                        }
                    },
                    onCanceled = {
                        activeBiometricCancel = null
                        evaluateAndApplyBiometricPolicy(promptActiveOverride = false)
                    },
                    onError = { msg ->
                        activeBiometricCancel = null
                        mutableUiState.update { it.copy(authError = msg) }
                        evaluateAndApplyBiometricPolicy(promptActiveOverride = false)
                    }
                )
            }
        }
    }

    private fun finishBiometricSessionRestore(restored: AuthUserSession) {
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
            persistSession = false,
            fromExplicitPasswordLogin = false
        )
    }

    fun dismissBiometricEnrollPrompt() {
        val user = mutableUiState.value.currentUser
        if (user != null) {
            credentialStore.setEnrollPromptDismissed(user.serverBaseUrl, user.userId, true)
        }
        mutableUiState.update { it.copy(showBiometricEnrollDialog = false) }
        evaluateAndApplyBiometricPolicy()
    }

    fun confirmBiometricEnrollPrompt(activity: Activity) {
        val user = mutableUiState.value.currentUser
        mutableUiState.update { it.copy(showBiometricEnrollDialog = false) }
        setBiometricProtectionEnabled(activity, true) { ok, err ->
            if (ok) {
                mutableUiState.update {
                    it.copy(
                        statusMessage = AppStrings.get(S.app_biometric_enroll_success),
                        statusIsError = false
                    )
                }
            } else {
                if (user != null) {
                    credentialStore.setEnrollPromptDismissed(user.serverBaseUrl, user.userId, true)
                }
                if (!err.isNullOrBlank()) {
                    mutableUiState.update { it.copy(statusMessage = err, statusIsError = true) }
                }
            }
            evaluateAndApplyBiometricPolicy()
        }
    }

    fun setBiometricProtectionEnabled(
        activity: Activity?,
        enable: Boolean,
        onFinished: (Boolean, String?) -> Unit
    ) {
        val st = mutableUiState.value
        val user = st.currentUser
        if (!st.isAuthenticated || user == null || user.effectiveIsGuest) {
            onFinished(false, AppStrings.get(S.app_password_unauthenticated))
            return
        }
        if (!enable) {
            credentialStore.disableBiometricProtection(user)
            evaluateAndApplyBiometricPolicy()
            onFinished(true, null)
            return
        }
        val meta = credentialStore.loadSavedMetadata()
        if (!meta.rememberAccount) {
            onFinished(false, AppStrings.get(S.app_biometric_require_remember_session))
            return
        }
        if (activity == null) {
            onFinished(false, AppStrings.get(S.app_biometric_err_unavailable))
            return
        }
        val strength = AndroidBiometricAuth.checkStrength(activity)
        if (strength == BiometricStrength.NONE) {
            val msg = if (AndroidBiometricAuth.checkAvailability(activity) == BiometricAvailability.NotEnrolled) {
                AppStrings.get(S.app_biometric_err_not_enrolled)
            } else {
                AppStrings.get(S.app_biometric_err_unavailable)
            }
            evaluateAndApplyBiometricPolicy(deviceReady = false)
            onFinished(false, msg)
            return
        }
        val accountLabel = user.account.ifBlank { user.displayName }
        if (strength == BiometricStrength.STRONG_CRYPTO) {
            val prep = credentialStore.prepareStrongBiometricEnrollment(
                session = user,
                rememberAccount = meta.rememberAccount,
                autoLogin = meta.autoLogin
            )
            if (prep is BiometricEnrollPrepareResult.StrongCipherReady) {
                activeBiometricCancel?.cancel()
                evaluateAndApplyBiometricPolicy(deviceReady = true, promptActiveOverride = true)
                activeBiometricCancel = AndroidBiometricAuth.authenticateWithCrypto(
                    activity = activity,
                    cipher = prep.cipher,
                    title = AppStrings.get(S.app_biometric_prompt_title),
                    subtitle = AppStrings.get(S.app_biometric_prompt_enroll_subtitle, accountLabel),
                    negativeButtonText = AppStrings.get(S.app_biometric_prompt_cancel),
                    notEnrolledMessage = AppStrings.get(S.app_biometric_err_not_enrolled),
                    unavailableMessage = AppStrings.get(S.app_biometric_err_unavailable),
                    fallbackErrorMessage = AppStrings.get(S.app_biometric_failed),
                    onSuccess = { authedCipher ->
                        activeBiometricCancel = null
                        val latestUser = mutableUiState.value.currentUser ?: user
                        val latestMeta = credentialStore.loadSavedMetadata()
                        val ok = authedCipher != null && credentialStore.commitStrongBiometricEnrollment(
                            session = latestUser,
                            rememberAccount = latestMeta.rememberAccount,
                            autoLogin = latestMeta.autoLogin,
                            pending = prep,
                            authedCipher = authedCipher
                        )
                        evaluateAndApplyBiometricPolicy(deviceReady = true, promptActiveOverride = false)
                        onFinished(ok, if (ok) null else AppStrings.get(S.app_biometric_err_enable_failed))
                    },
                    onCanceled = {
                        activeBiometricCancel = null
                        evaluateAndApplyBiometricPolicy(deviceReady = true, promptActiveOverride = false)
                        onFinished(false, null)
                    },
                    onError = { msg ->
                        activeBiometricCancel = null
                        evaluateAndApplyBiometricPolicy(deviceReady = true, promptActiveOverride = false)
                        onFinished(false, msg)
                    }
                )
                return
            }
        }
        // WEAK_GATE fallback (Class 2 biometrics or hardware key fallback)
        activeBiometricCancel?.cancel()
        evaluateAndApplyBiometricPolicy(deviceReady = true, promptActiveOverride = true)
        activeBiometricCancel = AndroidBiometricAuth.authenticate(
            activity = activity,
            title = AppStrings.get(S.app_biometric_prompt_title),
            subtitle = AppStrings.get(S.app_biometric_prompt_enroll_subtitle, accountLabel),
            negativeButtonText = AppStrings.get(S.app_biometric_prompt_cancel),
            notEnrolledMessage = AppStrings.get(S.app_biometric_err_not_enrolled),
            unavailableMessage = AppStrings.get(S.app_biometric_err_unavailable),
            fallbackErrorMessage = AppStrings.get(S.app_biometric_failed),
            onSuccess = {
                activeBiometricCancel = null
                val latestUser = mutableUiState.value.currentUser ?: user
                val latestMeta = credentialStore.loadSavedMetadata()
                val ok = credentialStore.enableWeakBiometricProtection(
                    session = latestUser,
                    rememberAccount = latestMeta.rememberAccount,
                    autoLogin = latestMeta.autoLogin
                )
                evaluateAndApplyBiometricPolicy(deviceReady = true, promptActiveOverride = false)
                onFinished(ok, if (ok) null else AppStrings.get(S.app_biometric_err_enable_failed))
            },
            onCanceled = {
                activeBiometricCancel = null
                evaluateAndApplyBiometricPolicy(deviceReady = true, promptActiveOverride = false)
                onFinished(false, null)
            },
            onError = { msg ->
                activeBiometricCancel = null
                evaluateAndApplyBiometricPolicy(deviceReady = true, promptActiveOverride = false)
                onFinished(false, msg)
            }
        )
    }

    fun clearSavedBiometricCredentials() {
        activeBiometricCancel?.cancel()
        activeBiometricCancel = null
        credentialStore.clearSessionToken()
        lockedByUserThisSession = false
        exitedFromError = false
        mutableUiState.update {
            it.copy(authError = null, kickedNotice = null, biometricPromptActive = false)
        }
        evaluateAndApplyBiometricPolicy()
    }

    private fun resumeSavedSession(
        automatic: Boolean,
        bypassBiometricGuard: Boolean = false
    ) {
        if (mutableUiState.value.authBusy) return
        if (!bypassBiometricGuard && credentialStore.isBiometricProtected()) {
            if (!automatic) {
                mutableUiState.update {
                    it.copy(
                        biometricProtected = true,
                        authError = AppStrings.get(S.app_auth_err_biometric_required)
                    )
                }
            }
            return
        }
        val restored = credentialStore.restoreSession(mutableUiState.value.savedMeta, automatic)
        if (restored == null) {
            CohavoraLog.i(E2E_LOG_TAG, "Auth", "resumeSavedSession empty")
            mutableUiState.update {
                it.copy(
                    hasSavedToken = credentialStore.hasSavedToken(),
                    biometricProtected = credentialStore.isBiometricProtected(),
                    authError = if (automatic) it.authError else AppStrings.get(S.app_auth_err_saved_session_invalid)
                )
            }
            evaluateAndApplyBiometricPolicy()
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
            persistSession = false,
            fromExplicitPasswordLogin = false
        )
    }

    fun logout() = logoutWithChoice(keepBiometric = false)

    fun logoutWithChoice(keepBiometric: Boolean) {
        if (activeWorkspaceMode == WorkspaceMode.CHANNEL &&
            (channelWorkspaceController.uiState.value.isVoiceConnected ||
                channelWorkspaceController.uiState.value.voiceJoining)
        ) {
            if (logoutVoiceCleanupInProgress) return
            logoutVoiceCleanupInProgress = true
            scope.launch {
                try {
                    channelWorkspaceController.disconnectVoiceBeforeRestart(timeoutMs = 600L)
                } finally {
                    logoutVoiceCleanupInProgress = false
                }
                completeLogoutWithChoice(keepBiometric)
            }
            return
        }
        completeLogoutWithChoice(keepBiometric)
    }

    private fun completeLogoutWithChoice(keepBiometric: Boolean) {
        val currentAccount = mutableUiState.value.currentUser
        val leavingSession = httpClient.currentSession()
        val wasGuest = currentAccount?.effectiveIsGuest == true || leavingSession?.effectiveIsGuest == true
        val bioProtected = credentialStore.isBiometricProtected()
        val choice = if (keepBiometric) {
            AuthRequestPolicyNative.BIO_CHOICE_LOCK_KEEP_BIOMETRIC
        } else {
            AuthRequestPolicyNative.BIO_CHOICE_WIPE_AND_REVOKE
        }
        val effect = AuthRequestPolicyNative.resolveLogoutChoice(bioProtected, choice)
        val pushDeviceId = pushRegistrationStore.getOrCreateDeviceId()
        val pushProviders = collectProvidersForUnregister()
        activeBiometricCancel?.cancel()
        activeBiometricCancel = null
        retireAccountWork()
        if (!wasGuest && effect.shouldUnbindPushToken) {
            pushRegistrationStore.clearSyncedFingerprints()
        }
        meetingEngine.leaveRoom()
        stopOverlayAnnotationIfRunning()
        if (effect.shouldStopEventStream) {
            eventStream.stop()
        }
        if (!wasGuest && effect.shouldSetLockedByUser) {
            credentialStore.setLockedByUser(true)
            lockedByUserThisSession = true
            coldStartAutoPromptConsumed = true
            exitedFromError = false
        } else if (!wasGuest) {
            lockedByUserThisSession = false
            exitedFromError = false
        } else {
            exitedFromError = false
        }
        if (!wasGuest && (effect.shouldClearSavedCredentials || effect.shouldClearBiometricBinding)) {
            credentialStore.clearSessionToken()
        }
        httpClient.setSession(null)
        syncCoordinatorsAuthGeneration()
        teardownLocalSession(kickedNotice = null)
        // Never wait on the UI thread or defer local credential revocation for disk I/O.
        historyWriter?.let { closing ->
            scope.launch {
                if (!closing.await() && historyWriter === closing && !mutableUiState.value.isAuthenticated) {
                    mutableUiState.update {
                        it.copy(statusMessage = AppStrings.get(S.app_ai_history_save_failed), statusIsError = true)
                    }
                }
            }
        }

        val serverUrl = currentAccount?.serverBaseUrl ?: leavingSession?.serverBaseUrl
        val userId = currentAccount?.userId ?: leavingSession?.userId
        if (!wasGuest && !effect.shouldSetLockedByUser && !serverUrl.isNullOrBlank() && !userId.isNullOrBlank()) {
            contactsOrgCoordinator.clearAccountCache(serverUrl, userId)
        }
        if (leavingSession != null) {
            scope.launch {
                if (effect.shouldUnbindPushToken && !leavingSession.effectiveIsGuest) {
                    for (provider in pushProviders) {
                        runSuspendCatching("unregister_push_logout") {
                            httpClient.unregisterDetachedPushToken(
                                session = leavingSession,
                                deviceId = pushDeviceId,
                                provider = provider
                            )
                        }
                    }
                }
                if (effect.shouldRevokeServerToken && !leavingSession.effectiveIsLocalOnlyGuest) {
                    runSuspendCatching("revoke_session_logout") { httpClient.revokeDetachedSession(leavingSession) }
                }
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
                if (args.has("visual_effect_mode")) next = next.copy(visualEffectMode = VisualEffectMode.fromKey(args.optString("visual_effect_mode")))
                if (args.has("panel_opacity_percent")) next = next.copy(panelOpacityDelta = AppSettingsState.panelOpacityDeltaFromPercent(args.optInt("panel_opacity_percent")))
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

        val currentUser = st.currentUser
        if (command.toolId == "join_or_start_meeting" && currentUser?.effectiveIsLocalOnlyGuest == true) {
            complete(false, AppStrings.get(S.app_guest_offline_quick_blocked))
            return
        }
        if (currentUser?.effectiveIsGuest == true && command.toolId in setOf(
                "schedule_meeting",
                "update_scheduled_meeting",
                "cancel_scheduled_meeting",
                "manage_contact_group",
                "update_contact_relation",
                "manage_contact_request",
                "update_my_profile",
                "call_contact",
            )
        ) {
            complete(false, AppStrings.get(S.app_guest_schedule_requires_account))
            return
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
                    val targetSession = activeMeetingSession(meetingId)
                    val res = httpClient.cancelMeeting(meetingId)
                    if (authRev != httpClient.currentAuthRevision()) return@launch
                    val done = catalogCoordinator.completeWriteOperation(authRev, writeId, res is ApiResult.Success)
                    if (done.ignoredStale) return@launch
                    val activeSession = targetSession?.takeIf { it === activeMeetingSession(meetingId) && isCurrent() }
                    if (res is ApiResult.Success) {
                        if (activeSession != null) {
                            stopHostRefresh()
                            meetingEngine.leaveRoomForSession(activeSession)
                            stopOverlayAnnotationIfRunning()
                            catalogCoordinator.setActiveMeeting(authRev, "", "")
                        }
                        val activeLocally = activeSession != null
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
                    contactsOrgCoordinator.executeAssistantManageContactGroup(
                        authRev = authRev,
                        args = args,
                        isCurrent = ::isCurrent,
                        complete = complete,
                    )
                }
                "update_contact_relation" -> {
                    contactsOrgCoordinator.executeAssistantUpdateContactRelation(
                        authRev = authRev,
                        args = args,
                        stringList = ::stringList,
                        isCurrent = ::isCurrent,
                        complete = complete,
                    )
                }
                "manage_contact_request" -> {
                    contactsOrgCoordinator.executeAssistantManageContactRequest(
                        authRev = authRev,
                        args = args,
                        isCurrent = ::isCurrent,
                        complete = complete,
                    )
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
                    callSignalingCoordinator.executeAssistantCallContact(
                        authRev = authRev,
                        inMeeting = inMeeting,
                        args = args,
                        isCurrent = ::isCurrent,
                        complete = complete,
                    )
                }
                else -> complete(false, AppStrings.get(S.app_assistant_unsupported_action))
            }
        }
    }

    fun refreshMeetings() {
        val st = mutableUiState.value
        if (!st.isAuthenticated || st.currentUser?.effectiveIsGuest == true) return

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
        if (st.currentUser?.effectiveIsLocalOnlyGuest == true) {
            val msg = AppStrings.get(S.app_guest_offline_quick_blocked)
            mutableUiState.update { it.copy(statusMessage = msg, statusIsError = true) }
            onOutcome?.invoke(false, msg)
            return
        }
        if (st.actionBusy) {
            onOutcome?.invoke(false, AppStrings.get(S.app_meeting_op_busy))
            return
        }
        activeMeetingIsDirectLiveKit = false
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
        val cancel = {
            onOutcome?.invoke(false, AppStrings.get(S.app_meeting_join_cancelled))
            Unit
        }
        cancelPendingJoin = cancel
        pendingAdmissionMeetingId = ""
        mutableUiState.update { it.copy(actionBusy = true, statusMessage = null, statusIsError = false) }
        sessionScope.launch {
            val res = httpClient.createImmediateMeeting(
                title = title,
                durationSeconds = durationSeconds,
                e2eeRequired = settingsStore.state.value.e2eeDefault,
            )
            if (cancelPendingJoin !== cancel) {
                if (authRev == httpClient.currentAuthRevision() && res is ApiResult.Success) {
                    val lateMeetingId = res.data.meetingId.trim()
                    if (lateMeetingId.isNotEmpty() && !isSameMeetingActiveOrPending(lateMeetingId)) {
                        notifyBackendLeaveBestEffort(lateMeetingId)
                    }
                }
                return@launch
            }
            cancelPendingJoin = null
            when (res) {
                is ApiResult.Success -> {
                    if (authRev != httpClient.currentAuthRevision()) return@launch
                    if (meetingEngine.uiState.value.hasActiveMeeting) {
                        val lateMeetingId = res.data.meetingId.trim()
                        if (lateMeetingId.isNotEmpty() && !isSameMeetingActiveOrPending(lateMeetingId)) {
                            notifyBackendLeaveBestEffort(lateMeetingId)
                        }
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

    internal fun executeJoinMeeting(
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
        if (st.currentUser?.effectiveIsLocalOnlyGuest == true) {
            val msg = AppStrings.get(S.app_guest_offline_quick_blocked)
            mutableUiState.update { it.copy(statusMessage = msg, statusIsError = true) }
            onOutcome?.invoke(false, msg)
            return
        }
        activeMeetingIsDirectLiveKit = false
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
        val targetJoinId = existing?.id ?: cleanedId
        val targetJoinNorm = normalizeMeetingId(targetJoinId)
        // Leaving while HTTP admission is pending must also invalidate its late result.
        val cancel = {
            if (pendingAdmissionMeetingId == targetJoinNorm) {
                pendingAdmissionMeetingId = ""
            }
            keyBytesSnapshot?.fill(0)
            onOutcome?.invoke(false, AppStrings.get(S.app_meeting_join_cancelled))
            Unit
        }
        cancelPendingJoin = cancel
        pendingAdmissionMeetingId = targetJoinNorm
        mutableUiState.update { it.copy(actionBusy = true, statusMessage = null, statusIsError = false) }
        sessionScope.launch {
            val res = httpClient.joinMeetingAndGetToken(targetJoinId, password.trim())
            if (cancelPendingJoin !== cancel) {
                if (authRev == httpClient.currentAuthRevision() && res is ApiResult.Success) {
                    val lateMeetingId = res.data.meetingId.trim().ifEmpty { targetJoinId.trim() }
                    if (lateMeetingId.isNotEmpty() && !isSameMeetingActiveOrPending(lateMeetingId)) {
                        notifyBackendLeaveBestEffort(lateMeetingId)
                    }
                }
                return@launch
            }
            cancelPendingJoin = null
            if (pendingAdmissionMeetingId == targetJoinNorm) {
                pendingAdmissionMeetingId = ""
            }
            if (authRev != httpClient.currentAuthRevision()) {
                keyBytesSnapshot?.fill(0)
                return@launch
            }
            when (res) {
                is ApiResult.Success -> {
                    if (meetingEngine.uiState.value.hasActiveMeeting) {
                        val lateMeetingId = res.data.meetingId.trim().ifEmpty { targetJoinId.trim() }
                        if (lateMeetingId.isNotEmpty() && !isSameMeetingActiveOrPending(lateMeetingId)) {
                            notifyBackendLeaveBestEffort(lateMeetingId)
                        }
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

    fun joinDirectLiveKit(
        url: String,
        token: String,
        roomLabel: String,
        micOn: Boolean? = null,
        camOn: Boolean? = null,
        enableE2ee: Boolean? = null,
        e2eeKey: String? = null
    ) {
        val cleanUrl = url.trim()
        val cleanToken = token.trim()
        if (cleanUrl.isEmpty() || cleanToken.isEmpty()) return
        val st = mutableUiState.value
        if (st.actionBusy) return
        if (meetingEngine.uiState.value.hasActiveMeeting) {
            mutableUiState.update {
                it.copy(statusMessage = AppStrings.get(S.app_meeting_other_in_progress), statusIsError = true)
            }
            return
        }
        val trimmedKey = e2eeKey?.trim()
        if (!trimmedKey.isNullOrEmpty() && !validMeetingKey(trimmedKey)) {
            mutableUiState.update {
                it.copy(statusMessage = AppStrings.get(S.app_meeting_key_invalid_ascii), statusIsError = true)
            }
            return
        }
        val effectiveE2ee = enableE2ee == true
        val keyBytes = when {
            !trimmedKey.isNullOrEmpty() -> trimmedKey.toByteArray(Charsets.US_ASCII)
            effectiveE2ee -> meetingKey?.copyOf()
            else -> null
        }
        if (effectiveE2ee && (keyBytes == null || keyBytes.isEmpty())) {
            mutableUiState.update {
                it.copy(statusMessage = AppStrings.get(S.app_meeting_e2ee_key_required), statusIsError = true)
            }
            return
        }
        val cleanRoom = roomLabel.trim().ifEmpty { "livekit_room" }
        val creds = LiveKitAuthCredentials(
            url = cleanUrl,
            token = cleanToken,
            meetingId = cleanRoom,
            e2eeRequired = effectiveE2ee
        )
        activeMeetingIsDirectLiveKit = true
        mutableUiState.update {
            it.copy(
                activeLiveKit = creds,
                activeMeetingId = cleanRoom,
                activeMeetingCode = cleanRoom,
                activeMeetingTitle = cleanRoom,
                isActiveMeetingHost = false,
                isActiveDirectCall = false,
                statusMessage = null,
                statusIsError = false
            )
        }
        val err = startRealMeetingWithCredentials(
            credentials = creds,
            title = cleanRoom,
            code = cleanRoom,
            encryptionRequired = effectiveE2ee,
            autoMicOverride = micOn,
            autoCamOverride = camOn,
            enableE2eeOverride = effectiveE2ee,
            e2eeKeyOverride = keyBytes
        )
        if (err != null) {
            activeMeetingIsDirectLiveKit = false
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
        bookMeetingWithReceipt(title, delayMinutes, durationMinutes, password, repeatType, inviteeUserIds, e2eeRequired)
    }

    // Null means not admitted. Once admitted, only the matching write can
    // deliver its server-assigned meeting ID, even when several titles match.
    internal fun bookMeetingWithReceipt(
        title: String,
        delayMinutes: Int,
        durationMinutes: Int,
        password: String,
        repeatType: String = "None",
        inviteeUserIds: List<String> = emptyList(),
        e2eeRequired: Boolean = settingsStore.state.value.e2eeDefault
    ): kotlinx.coroutines.Deferred<MeetingScheduleItem?>? {
        val st = mutableUiState.value
        if (st.currentUser?.effectiveIsGuest == true) {
            mutableUiState.update {
                it.copy(
                    statusMessage = AppStrings.get(S.app_guest_schedule_requires_account),
                    statusIsError = true
                )
            }
            return null
        }
        if (st.actionBusy) return null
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
        val writeId = catalogCoordinator.beginWriteOperation(authRev) ?: return null
        mutableUiState.update { it.copy(actionBusy = true, statusMessage = null, statusIsError = false) }
        val receipt = CompletableDeferred<MeetingScheduleItem?>()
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
                    receipt.complete(res.data)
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
        }.invokeOnCompletion {
            // A cancelled scope may never enter the coroutine. Stale account
            // or write generations must also release the caller.
            if (!receipt.isCompleted) receipt.complete(null)
        }
        return receipt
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

    fun updateScheduledMeeting(meetingId: String, changes: ScheduledMeetingChanges) {
        val st = mutableUiState.value
        val cleanId = meetingId.trim()
        if (cleanId.isEmpty() || st.actionBusy) return
        val finalTitle = changes.title?.trim()?.ifBlank { AppStrings.get(S.app_default_meeting_title) }
        val displayTitle = finalTitle ?: st.meetings.firstOrNull { it.id == cleanId }?.title ?: cleanId
        val scheduledEpochSec = changes.delayMinutes?.let { System.currentTimeMillis() / 1000L + it * 60L }

        val authRev = httpClient.currentAuthRevision()
        val writeId = catalogCoordinator.beginWriteOperation(authRev) ?: return
        mutableUiState.update { it.copy(actionBusy = true, statusMessage = null, statusIsError = false) }
        sessionScope.launch {
            val res = httpClient.updateMeeting(
                meetingId = cleanId,
                title = finalTitle,
                scheduledTimeSeconds = scheduledEpochSec,
                durationSeconds = changes.durationMinutes?.times(60L),
                password = changes.password?.trim(),
                repeatType = changes.repeatType,
                inviteeUserIds = changes.inviteeUserIds?.map { it.trim() }?.filter { it.isNotEmpty() }?.distinct()
            )
            if (authRev != httpClient.currentAuthRevision()) return@launch
            val writeDone = catalogCoordinator.completeWriteOperation(authRev, writeId, res is ApiResult.Success)
            if (writeDone.ignoredStale) return@launch
            when (res) {
                is ApiResult.Success -> {
                    mutableUiState.update {
                        it.copy(
                            actionBusy = false,
                            statusMessage = AppStrings.get(S.app_meeting_updated_status, displayTitle),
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

    private fun activeMeetingSession(meetingId: String): RoomSessionKey? {
        val key = meetingEngine.uiState.value.sessionKey ?: return null
        if (key !== meetingEngine.latestSessionKey || mutableUiState.value.activeMeetingId.isEmpty()) return null
        return key.takeIf { isLocallyActiveMeeting(meetingId) }
    }

    fun cancelScheduledMeeting(meetingId: String) {
        val st = mutableUiState.value
        val cleanId = meetingId.trim()
        if (cleanId.isEmpty() || st.actionBusy) return
        val targetSession = activeMeetingSession(cleanId)

        val authRev = httpClient.currentAuthRevision()
        val writeId = catalogCoordinator.beginWriteOperation(authRev) ?: return
        mutableUiState.update { it.copy(actionBusy = true, statusMessage = null, statusIsError = false) }
        sessionScope.launch {
            val res = httpClient.cancelMeeting(cleanId)
            if (authRev != httpClient.currentAuthRevision()) return@launch
            val writeDone = catalogCoordinator.completeWriteOperation(authRev, writeId, res is ApiResult.Success)
            if (writeDone.ignoredStale) return@launch
            if (targetSession != null && targetSession !== activeMeetingSession(cleanId)) {
                mutableUiState.update { it.copy(actionBusy = false) }
                if (writeDone.shouldRefreshUpcoming) refreshMeetings()
                return@launch
            }
            when (res) {
                is ApiResult.Success -> {
                    val activeLocally = targetSession != null
                    if (targetSession != null) {
                        stopHostRefresh()
                        meetingEngine.leaveRoomForSession(targetSession)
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

    private fun ownsChannelSession(key: RoomSessionKey): Boolean =
        activeWorkspaceMode == WorkspaceMode.CHANNEL &&
            channelWorkspaceController.uiState.value.voiceSessionKey === key

    internal fun toggleSystemMicrophone(key: RoomSessionKey) {
        val room = meetingEngine.uiState.value
        if (!room.hasActiveMeeting || key !== room.sessionKey || key !== meetingEngine.latestSessionKey) return
        if (ownsChannelSession(key)) channelWorkspaceController.toggleVoiceMicMute()
        else meetingEngine.setMicrophoneForSession(key, !room.micEnabled)
    }

    internal fun leaveFromMediaSession(key: RoomSessionKey) {
        val room = meetingEngine.uiState.value
        if (!room.hasActiveMeeting || key !== room.sessionKey || key !== meetingEngine.latestSessionKey) return
        val channel = ownsChannelSession(key)
        leaveActiveMeeting()
        if (!channel && mutableUiState.value.isAuthenticated) navigateOutOfMeeting()
    }

    fun leaveActiveMeeting() {
        val sessionKey = meetingEngine.latestSessionKey
        if (sessionKey != null && ownsChannelSession(sessionKey)) {
            channelWorkspaceController.disconnectVoice()
            stopOverlayAnnotationIfRunning()
            return
        }
        clearMeetingViewportCommand()
        cancelPendingJoin?.let { cancel ->
            cancelPendingJoin = null
            mutableUiState.update { it.copy(actionBusy = false) }
            cancel()
        }
        val st = mutableUiState.value
        val meetingId = st.activeMeetingId
        val authRev = httpClient.currentAuthRevision()
        stopHostRefresh()
        catalogCoordinator.setActiveMeeting(authRev, "", "")
        if (sessionKey != null) meetingEngine.leaveRoomForSession(sessionKey) else meetingEngine.leaveRoom()
        stopOverlayAnnotationIfRunning()
        mutableUiState.update {
            it.copy(
                activeMeetingId = "",
                activeMeetingCode = "",
                activeLiveKit = null,
                isActiveMeetingHost = false,
                isActiveDirectCall = false,
                endingMeetingBusy = false
            )
        }
        val wasDirectLiveKit = activeMeetingIsDirectLiveKit
        activeMeetingIsDirectLiveKit = false
        if (!st.isAuthenticated) {
            mutableNavEvents.tryEmit(AppNavEvent.NavigateLogin)
            return
        }
        if (meetingId.isNotEmpty() && !wasDirectLiveKit && st.currentUser?.effectiveIsLocalOnlyGuest != true) {
            sessionScope.launch {
                runSuspendCatching("leave_meeting_http") { httpClient.leaveMeeting(meetingId) }
                if (authRev == httpClient.currentAuthRevision() && sessionKey === meetingEngine.latestSessionKey &&
                    mutableUiState.value.activeMeetingId.isEmpty()
                ) refreshMeetings()
            }
        }
    }

    fun removeMeetingParticipant(targetIdentity: String) {
        val cleanTarget = targetIdentity.trim()
        val st = mutableUiState.value
        val meetingId = st.activeMeetingId.ifBlank { meetingEngine.uiState.value.meetingId }
        if (cleanTarget.isEmpty() || meetingId.isBlank()) return
        if (!st.isActiveMeetingHost && !meetingEngine.uiState.value.localIsHost) return
        val targetSession = meetingEngine.latestSessionKey
        val authRev = httpClient.currentAuthRevision()
        meetingEngine.sendRemoveParticipantModeration(cleanTarget)
        sessionScope.launch {
            when (val res = httpClient.removeParticipants(meetingId, listOf(cleanTarget))) {
                is ApiResult.Success -> Unit
                is ApiResult.Failure -> {
                    if (authRev != httpClient.currentAuthRevision() ||
                        targetSession == null || targetSession !== activeMeetingSession(meetingId)
                    ) return@launch
                    meetingEngine.showBanner(
                        formatApiError(AppStrings.get(S.app_err_prefix_remove_participant), res.error)
                    )
                }
            }
        }
    }

    fun endActiveMeetingForAll(onFinished: () -> Unit = {}) {
        val st = mutableUiState.value
        val meetingId = st.activeMeetingId
        if (st.endingMeetingBusy) return
        if (meetingId.isEmpty()) {
            leaveActiveMeeting()
            onFinished()
            return
        }
        val targetSession = meetingEngine.latestSessionKey ?: return
        val authRev = httpClient.currentAuthRevision()

        val writeId = catalogCoordinator.beginWriteOperation(authRev) ?: return
        mutableUiState.update { it.copy(endingMeetingBusy = true) }
        sessionScope.launch {
            val res = httpClient.cancelOrEndMeeting(meetingId, endAll = true)
            if (authRev != httpClient.currentAuthRevision()) return@launch
            val writeDone = catalogCoordinator.completeWriteOperation(authRev, writeId, res is ApiResult.Success)
            val current = mutableUiState.value
            if (writeDone.ignoredStale || !current.endingMeetingBusy ||
                targetSession !== meetingEngine.latestSessionKey || current.activeMeetingId != meetingId ||
                current.activeLiveKit !== st.activeLiveKit
            ) return@launch
            when (res) {
                is ApiResult.Success -> {
                    CohavoraLog.i(E2E_LOG_TAG, "Meeting", "endMeeting ok meetingRef=${CohavoraLog.ref(meetingId)}")
                    stopHostRefresh()
                    catalogCoordinator.setActiveMeeting(authRev, "", "")
                    meetingEngine.leaveRoomForSession(targetSession)
                    stopOverlayAnnotationIfRunning()
                    mutableUiState.update {
                        it.copy(
                            activeMeetingId = "",
                            activeMeetingCode = "",
                            activeLiveKit = null,
                            isActiveMeetingHost = false,
                            isActiveDirectCall = false,
                            endingMeetingBusy = false,
                            meetings = removeEndedMeetingFromList(it.meetings, meetingId),
                            statusMessage = AppStrings.get(S.app_meeting_ended_all_status),
                            statusIsError = false
                        )
                    }
                    if (writeDone.shouldRefreshUpcoming) refreshMeetings()
                    onFinished()
                }
                is ApiResult.Failure -> {
                    CohavoraLog.warn(E2E_LOG_TAG, "Meeting", "endMeeting failed meetingRef=${CohavoraLog.ref(meetingId)} code=${res.error.code}")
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
        val user = mutableUiState.value.currentUser
        if (activeMeetingIsDirectLiveKit || user?.effectiveIsLocalOnlyGuest == true) return
        val selfId = user?.userId.orEmpty()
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

    fun refreshContacts(includeRequests: Boolean = true) =
        contactsOrgCoordinator.refreshContacts(includeRequests)

    fun refreshContactRequests() =
        contactsOrgCoordinator.refreshContactRequests()

    fun refreshOrgTree(force: Boolean = false) =
        contactsOrgCoordinator.refreshOrgTree(force)

    fun expandDepartment(deptId: String) =
        contactsOrgCoordinator.expandDepartment(deptId)

    fun watchVisibleContacts(ids: List<String>, source: Int = PresenceWatchNative.SOURCE_PAGE) =
        contactsOrgCoordinator.watchVisibleContacts(ids, source)

    fun searchDirectory(keyword: String) =
        contactsOrgCoordinator.searchDirectory(keyword)

    fun handleContactRequest(requestId: String, accept: Boolean) =
        contactsOrgCoordinator.handleContactRequest(requestId, accept)

    fun sendContactRequest(userId: String, greeting: String) =
        contactsOrgCoordinator.sendContactRequest(userId, greeting)

    fun toggleFavorite(userId: String, favorite: Boolean) =
        contactsOrgCoordinator.toggleFavorite(userId, favorite)

    fun setContactIntimate(userId: String, intimate: Boolean) =
        contactsOrgCoordinator.setContactIntimate(userId, intimate)

    fun setContactBlocked(userId: String, blocked: Boolean) =
        contactsOrgCoordinator.setContactBlocked(userId, blocked)

    fun updateContactRelation(
        targetUserId: String,
        remark: String,
        groupIds: List<String>,
        favorite: Boolean
    ) = contactsOrgCoordinator.updateContactRelation(targetUserId, remark, groupIds, favorite)

    fun removeContact(targetUserId: String) =
        contactsOrgCoordinator.removeContact(targetUserId)

    fun createContactGroup(name: String) =
        contactsOrgCoordinator.createContactGroup(name)

    fun renameContactGroup(groupId: String, newName: String) =
        contactsOrgCoordinator.renameContactGroup(groupId, newName)

    fun deleteContactGroup(groupId: String) =
        contactsOrgCoordinator.deleteContactGroup(groupId)

    fun refreshMyProfile() {
        val st = mutableUiState.value
        if (!st.isAuthenticated || st.currentUser?.effectiveIsGuest == true) return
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
        val st = mutableUiState.value
        if (st.currentUser?.effectiveIsGuest == true) {
            mutableUiState.update {
                it.copy(statusMessage = AppStrings.get(S.app_guest_schedule_requires_account), statusIsError = true)
            }
            return
        }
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

    fun updateMyPassword(
        currentPassword: String,
        newPassword: String,
        onResult: (Boolean, String?) -> Unit = { _, _ -> }
    ) {
        val st = mutableUiState.value
        if (!st.isAuthenticated || st.actionBusy) {
            val msg = AppStrings.get(S.app_password_unauthenticated)
            onResult(false, msg)
            return
        }
        sessionScope.launch {
            when (val res = httpClient.updateUserPassword(currentPassword, newPassword)) {
                is ApiResult.Success -> {
                    val okMsg = AppStrings.get(S.app_password_updated_status)
                    mutableUiState.update {
                        it.copy(statusMessage = okMsg, statusIsError = false)
                    }
                    onResult(true, null)
                    // Option 3A: revoke all sessions including the initiating device.
                    forceKickToLogin(AppStrings.get(ModelS.model_err_password_changed))
                }
                is ApiResult.Failure -> {
                    val err = formatApiError(AppStrings.get(S.app_err_prefix_update_password), res.error)
                    mutableUiState.update {
                        it.copy(statusMessage = err, statusIsError = true)
                    }
                    onResult(false, err)
                }
            }
        }
    }

    fun startCall(calleeUserId: String, mediaType: CallMediaType) {
        if (activeWorkspaceMode == WorkspaceMode.CHANNEL) {
            val chState = channelWorkspaceController.uiState.value
            if (chState.isVoiceConnected || chState.voiceJoining) {
                val authRev = httpClient.currentAuthRevision()
                sessionScope.launch {
                    channelWorkspaceController.disconnectVoiceAndAwait(notifyBackend = true)
                    if (authRev == httpClient.currentAuthRevision()) {
                        callSignalingCoordinator.startDirectCall(calleeUserId = calleeUserId, mediaType = mediaType)
                    }
                }
                return
            }
        }
        callSignalingCoordinator.startDirectCall(calleeUserId = calleeUserId, mediaType = mediaType)
    }

    fun acceptIncomingCall() {
        if (activeWorkspaceMode == WorkspaceMode.CHANNEL) {
            val chState = channelWorkspaceController.uiState.value
            if (chState.isVoiceConnected || chState.voiceJoining) {
                val authRev = httpClient.currentAuthRevision()
                sessionScope.launch {
                    channelWorkspaceController.disconnectVoiceAndAwait(notifyBackend = true)
                    if (authRev == httpClient.currentAuthRevision()) {
                        callSignalingCoordinator.acceptIncomingCall()
                    }
                }
                return
            }
        }
        callSignalingCoordinator.acceptIncomingCall()
    }

    fun inviteContactToMeeting(userId: String, name: String, complete: (Boolean, String) -> Unit) {
        val authRev = httpClient.currentAuthRevision()
        sessionScope.launch {
            callSignalingCoordinator.inviteActiveMeeting(authRev, userId, name, CallMediaType.Video,
                { authRev == httpClient.currentAuthRevision() }, complete)
        }
    }

    fun rejectIncomingCall() =
        callSignalingCoordinator.rejectIncomingCall()

    fun cancelOutgoingCall() =
        callSignalingCoordinator.cancelOutgoingCall()

    private fun completeAuthenticatedLogin(
        session: AuthUserSession,
        rememberAccount: Boolean,
        autoLogin: Boolean,
        persistSession: Boolean = true,
        fromExplicitPasswordLogin: Boolean = false
    ) {
        val prevUser = mutableUiState.value.currentUser
        val isAccountSwitch = prevUser != null &&
            (prevUser.userId != session.userId || prevUser.serverBaseUrl != session.serverBaseUrl)
        if (prevUser != null && isAccountSwitch) {
            contactsOrgCoordinator.clearAccountCache(prevUser.serverBaseUrl, prevUser.userId)
            aiSecretStore.clearMemorySecrets()
        }
        val allowLegacyAiMigration = !fromExplicitPasswordLogin && !isAccountSwitch
        if (!allowLegacyAiMigration) {
            aiSecretStore.disableLegacyMigration()
        }
        retireAccountWork()
        val revision = httpClient.currentAuthRevision()
        val key = aiSessionHistoryStore.accountScopeKey(session.serverBaseUrl, session.userId)
        val closing = historyWriter
        sessionScope.launch {
            // Login may finish before the previous account's final write. Wait without blocking the UI.
            closing?.join()
            val history = if (settingsStore.state.value.activeAiProfile().persistHistory) {
                withContext(Dispatchers.IO) {
                    synchronized(historyWriteLock) { aiSessionHistoryStore.loadSessions(key) }
                }
            } else null
            if (httpClient.currentAuthRevision() != revision) return@launch
            finishAuthenticatedLogin(session, rememberAccount, autoLogin, persistSession,
                fromExplicitPasswordLogin, key, history, allowLegacyAiMigration)
        }
    }

    private fun finishAuthenticatedLogin(
        session: AuthUserSession,
        rememberAccount: Boolean,
        autoLogin: Boolean,
        persistSession: Boolean,
        fromExplicitPasswordLogin: Boolean,
        historyScopeKey: String,
        history: Pair<String, List<CopilotSessionData>>?,
        allowLegacyAiMigration: Boolean = false,
    ) {
        lockedByUserThisSession = false
        exitedFromError = false
        isColdStartLaunch = false
        coldStartAutoPromptConsumed = true
        val isGuest = session.effectiveIsGuest
        val isLocalGuest = session.effectiveIsLocalOnlyGuest
        if (persistSession && !isGuest) {
            credentialStore.saveAuthenticatedSession(session, rememberAccount, autoLogin)
        }
        val (cachedSnap, cachedTree, savedSeq) = if (isGuest) {
            Triple(null, null, 0L)
        } else {
            contactsOrgCoordinator.loadCachedState(session.serverBaseUrl, session.userId)
        }
        eventStream.setInitialSinceSeq(savedSeq)

        mutableUiState.update {
            it.copy(
                savedMeta = credentialStore.loadSavedMetadata(),
                hasSavedToken = credentialStore.hasSavedToken(),
                biometricProtected = credentialStore.isBiometricProtected(),
                isAuthenticated = true,
                currentUser = session,
                authBusy = false,
                authError = null,
                kickedNotice = null,
                contacts = cachedSnap?.contacts ?: emptyList(),
                blockedContacts = cachedSnap?.blockedContacts ?: emptyList(),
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
                activeSessions = normalizeActiveSessions(session.initialActiveSessions, session.sessionId),
                activeSessionsLoading = false,
                revokingSessionId = null,
                syncSeq = savedSeq
            )
        }

        reloadActiveAiSecretState(session, allowLegacyMigration = allowLegacyAiMigration)
        val curSettings = settingsStore.state.value
        meetingEngine.setAssistantChatMode(curSettings.aiChatMode)
        if (history != null && curSettings.activeAiProfile().persistHistory) {
            meetingEngine.setAssistantSessions(history.first, history.second)
        } else {
            meetingEngine.setAssistantSessions("", emptyList())
        }
        startHistoryWrites(historyScopeKey)

        if (!isLocalGuest && session.refreshToken.isNotBlank()) {
            scheduleProactiveRefresh(session)
        }
        if (!isGuest) {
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
            if (activeWorkspaceMode == WorkspaceMode.CHANNEL) {
                channelWorkspaceController.bindAuthenticatedSession(session)
            }
        }
        syncPushTokenIfAuthenticated()
        evaluateAndApplyBiometricPolicy(showEnrollPromptAfterPasswordLogin = fromExplicitPasswordLogin)
        mutableNavEvents.tryEmit(AppNavEvent.NavigateHome)
    }

    fun onAppReturnedToForeground() {
        if (!mutableUiState.value.isAuthenticated) return
        httpClient.evictIdleConnections()
        val session = httpClient.currentSession()
        if (session != null && session.refreshToken.isNotBlank() && session.accessTokenExpiresAtMs > 0L) {
            val delayMs = AuthRequestPolicy.nextProactiveRefreshDelayMs(
                clientNowMs = System.currentTimeMillis(),
                serverClockOffsetMs = session.serverClockOffsetMs,
                accessIssuedAtMs = session.accessIssuedAtMs,
                accessExpiresAtMs = session.accessTokenExpiresAtMs,
                jitterPermille = 0
            )
            if (delayMs in 0L..60_000L) {
                sessionScope.launch {
                    refreshAccessTokenSingleFlight("")
                }
            }
        }
        eventStream.notifyAppForegrounded()
        syncPushTokenIfAuthenticated()
    }

    private fun registerNetworkChangeObserver() {
        runCatchingLogged(E2E_LOG_TAG, "registerNetworkCallback") {
            val cm = appContext.getSystemService(Context.CONNECTIVITY_SERVICE) as? ConnectivityManager ?: return
            val callback = object : ConnectivityManager.NetworkCallback() {
                override fun onAvailable(network: Network) {
                    val handle = network.networkHandle
                    val prev = lastObservedNetworkHandle
                    lastObservedNetworkHandle = handle
                    if (prev == null || prev == handle) return
                    if (!mutableUiState.value.isAuthenticated) return
                    CohavoraLog.i(E2E_LOG_TAG, "NET", "networkSwitched prev=$prev next=$handle")
                    httpClient.evictIdleConnections()
                    eventStream.notifyNetworkChanged()
                }

                override fun onLost(network: Network) {
                    if (lastObservedNetworkHandle == network.networkHandle) {
                        lastObservedNetworkHandle = -1L
                    }
                }
            }
            cm.registerDefaultNetworkCallback(callback)
            connectivityManagerRef = cm
            registeredNetworkCallback = callback
        }
    }

    private fun unregisterNetworkChangeObserver() {
        val cb = registeredNetworkCallback ?: return
        registeredNetworkCallback = null
        val cm = connectivityManagerRef
        connectivityManagerRef = null
        if (cm != null) {
            runCatchingLogged(E2E_LOG_TAG, "unregisterNetworkCallback") {
                cm.unregisterNetworkCallback(cb)
            }
        }
    }

    private fun resolveTargetPushProvider(explicitProvider: String? = null): String? {
        val normalizedExplicit = explicitProvider?.trim()?.lowercase(Locale.ROOT)?.ifEmpty { null }
        if (activePushProviderResolver != null) {
            val active = activePushProviderResolver.invoke()?.trim()?.lowercase(Locale.ROOT)?.ifEmpty { null }
                ?: return null
            return if (normalizedExplicit == null || normalizedExplicit == active) active else null
        }
        if (PushWakeManager.isInitialized()) {
            val active = PushWakeManager.activeProviderId()?.wire ?: return null
            return if (normalizedExplicit == null || normalizedExplicit == active) active else null
        }
        if (normalizedExplicit != null) {
            return normalizedExplicit
        }
        if (appContext is CohavoraApplication) {
            return null
        }
        return pushRegistrationStore.loadLocalToken()?.first
    }

    private fun collectProvidersForUnregister(): List<String> {
        val providers = LinkedHashSet<String>()
        for (synced in pushRegistrationStore.loadSyncedProviders()) {
            val clean = synced.trim().lowercase(Locale.ROOT)
            if (clean.isNotEmpty()) providers.add(clean)
        }
        inFlightPushSyncProvider?.trim()?.lowercase(Locale.ROOT)?.takeIf { it.isNotEmpty() }?.let {
            providers.add(it)
        }
        if (providers.isEmpty()) {
            resolveTargetPushProvider(null)?.takeIf { it.isNotEmpty() }?.let {
                providers.add(it)
            }
        }
        return providers.toList()
    }

    @JvmOverloads
    fun syncPushTokenIfAuthenticated(targetProvider: String? = null) {
        sessionScope.launch(mainDispatcher) {
            val st = mutableUiState.value
            val user = st.currentUser ?: return@launch
            if (!st.isAuthenticated || user.effectiveIsGuest) return@launch
            val provider = resolveTargetPushProvider(targetProvider) ?: return@launch
            val token = pushRegistrationStore.loadLocalToken(provider) ?: return@launch
            if (!pushRegistrationStore.needsServerSync(user.userId, user.serverBaseUrl, provider, token)) {
                return@launch
            }
            val rev = httpClient.currentAuthRevision()
            val syncKey = "$rev|${user.userId}|${user.serverBaseUrl}|$provider|$token"
            if (inFlightPushSyncKey == syncKey) {
                return@launch
            }
            inFlightPushSyncKey = syncKey
            inFlightPushSyncProvider = provider
            try {
                val deviceId = pushRegistrationStore.getOrCreateDeviceId()
                val appId = appContext.packageName.orEmpty().ifBlank { "com.cohavora.android" }
                CohavoraLog.i(E2E_LOG_TAG, "Push", "syncing device push token provider=$provider rev=$rev")
                val resResult = runSuspendCatching("register_push_token") {
                    httpClient.registerPushToken(
                        deviceId = deviceId,
                        provider = provider,
                        token = token,
                        appId = appId,
                        platform = "android"
                    )
                }
                resResult.onFailure { err ->
                    CohavoraLog.warn(E2E_LOG_TAG, "Push", "sync push token exception=${err.javaClass.simpleName}")
                }
                val res = resResult.getOrNull()
                if (rev == httpClient.currentAuthRevision() && res is ApiResult.Success) {
                    pushRegistrationStore.markServerSynced(user.userId, user.serverBaseUrl, provider, token)
                    CohavoraLog.i(E2E_LOG_TAG, "Push", "synced device push token provider=$provider")
                } else if (res is ApiResult.Failure) {
                    CohavoraLog.warn(
                        E2E_LOG_TAG,
                        "Push", "sync push token failed provider=$provider code=${res.error.code} layer=${res.error.layer}"
                    )
                } else if (rev != httpClient.currentAuthRevision()) {
                    CohavoraLog.warn(E2E_LOG_TAG, "Push", "sync push token discarded stale rev=$rev")
                }
            } finally {
                if (inFlightPushSyncKey == syncKey) {
                    inFlightPushSyncKey = null
                    inFlightPushSyncProvider = null
                }
            }
        }
    }

    suspend fun handlePushWakeSignal(signal: PushWakeSignal): Boolean =
        callSignalingCoordinator.handlePushWakeSignal(signal)

    private fun isSameMeetingActiveOrPending(meetingId: String): Boolean {
        val norm = normalizeMeetingId(meetingId)
        if (norm.isEmpty()) return false
        if (pendingAdmissionMeetingId == norm) return true
        val activeNorm = normalizeMeetingId(mutableUiState.value.activeMeetingId)
        return meetingEngine.uiState.value.hasActiveMeeting && activeNorm == norm
    }

    private fun notifyBackendLeaveBestEffort(meetingId: String) {
        val cleanId = meetingId.trim()
        val st = mutableUiState.value
        if (cleanId.isEmpty() || !st.isAuthenticated ||
            activeMeetingIsDirectLiveKit ||
            st.currentUser?.effectiveIsLocalOnlyGuest == true
        ) return
        sessionScope.launch {
            runSuspendCatching("leave_meeting_http_rollback") { httpClient.leaveMeeting(cleanId) }
        }
    }

    private fun observeMeetingSessionEnded() {
        scope.launch {
            sessionEndedFlow.collect { (endedId, reason) ->
                val st = mutableUiState.value
                val normEnded = normalizeMeetingId(endedId)
                val normActive = normalizeMeetingId(st.activeMeetingId)
                if (normEnded == normActive && (normActive.isNotEmpty() || !st.isAuthenticated)) {
                    if (normActive.isNotEmpty() &&
                        st.isAuthenticated &&
                        !activeMeetingIsDirectLiveKit &&
                        st.currentUser?.effectiveIsLocalOnlyGuest != true &&
                        !st.endingMeetingBusy &&
                        MeetingDisconnectNoticeFormatter.shouldSendBestEffortLeave(0, reason)
                    ) {
                        notifyBackendLeaveBestEffort(normActive)
                    }
                    activeMeetingIsDirectLiveKit = false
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
                            isActiveDirectCall = false,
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
                CohavoraLog.i(E2E_LOG_TAG, "WS", "streamState=$connState syncSeq=${mutableUiState.value.syncSeq}")
                mutableUiState.update { it.copy(streamState = connState) }
                val authRev = httpClient.currentAuthRevision()
                if (connState == EventStreamConnectionState.Connected) {
                    contactsOrgCoordinator.onStreamConnected(authRev)
                    syncPushTokenIfAuthenticated()
                } else if (connState == EventStreamConnectionState.Disconnected ||
                    connState == EventStreamConnectionState.Reconnecting) {
                    contactsOrgCoordinator.onStreamDisconnected(authRev)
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
                CohavoraLog.i(
                    E2E_LOG_TAG,
                    "WS", "hello latestSeq=${ev.latestSeq} syncReset=${ev.syncResetRequired} incomingCall=${ev.activeIncomingCall != null}"
                )
                if (ev.syncResetRequired && user != null) {
                    contactsOrgCoordinator.resetEventSeq(user.serverBaseUrl, user.userId)
                    mutableUiState.update { it.copy(syncSeq = 0L) }
                    refreshContacts(includeRequests = true)
                    refreshOrgTree(force = true)
                    refreshMeetings()
                }
                callSignalingCoordinator.handleHelloIncomingCall(
                    authRev = eventAuthRevision,
                    incoming = ev.activeIncomingCall,
                    nowMs = nowMs,
                    localInMeeting = localInMeeting,
                )
                contactsOrgCoordinator.onHelloWatchFixedIds(eventAuthRevision, st.contacts)
                if (ev.hasActiveSessions) {
                    val sid = mutableUiState.value.currentUser?.sessionId.orEmpty()
                    mutableUiState.update { it.copy(activeSessions = normalizeActiveSessions(ev.activeSessions, sid)) }
                }
            }
            is UserStreamEvent.SyncSeqAdvanced -> if (user != null) {
                contactsOrgCoordinator.saveEventSeq(user.serverBaseUrl, user.userId, ev.seq)
                mutableUiState.update { it.copy(syncSeq = ev.seq) }
            }
            is UserStreamEvent.SessionDevicesChanged -> {
                val sid = mutableUiState.value.currentUser?.sessionId.orEmpty()
                mutableUiState.update { it.copy(activeSessions = normalizeActiveSessions(ev.sessions, sid)) }
            }
            is UserStreamEvent.SessionKicked -> {
                CohavoraLog.warn(E2E_LOG_TAG, "WS", "session.kicked")
                val rejV2 = AuthRequestPolicy.classifyV2(401, 0, ev.reason)
                val notice = when (rejV2) {
                    CredentialRejectionV2.None,
                    CredentialRejectionV2.RecoverableAccessExpired,
                    CredentialRejectionV2.TransientBackendUnavailable -> AppStrings.get(
                        S.app_session_kicked_other_device,
                        ev.reason.ifBlank { "duplicated_login" }
                    )
                    else -> localizedRejectionNotice(rejV2, ev.reason)
                }
                forceKickToLogin(notice)
            }
            is UserStreamEvent.SessionAuthRejected -> {
                CohavoraLog.warn(E2E_LOG_TAG, "WS", "auth rejected")
                val rejV2 = AuthRequestPolicy.classifyV2(401, 0, ev.reason)
                val notice = when (rejV2) {
                    CredentialRejectionV2.None,
                    CredentialRejectionV2.RecoverableAccessExpired,
                    CredentialRejectionV2.TransientBackendUnavailable -> AppStrings.get(
                        S.app_session_auth_rejected,
                        ev.reason.ifBlank { "unauthorized" }
                    )
                    else -> localizedRejectionNotice(rejV2, ev.reason)
                }
                forceKickToLogin(notice)
            }
            UserStreamEvent.ContactRelationUpdated,
            UserStreamEvent.ContactRequestHandled -> {
                refreshContacts(includeRequests = true)
            }
            UserStreamEvent.ContactRequestReceived -> {
                refreshContactRequests()
            }
            is UserStreamEvent.OrgTreeUpdated -> {
                contactsOrgCoordinator.onOrgTreeUpdated(ev.treeVersion)
            }
            UserStreamEvent.MeetingInvited -> {
                refreshMeetings()
            }
            is UserStreamEvent.PresenceBatch -> {
                contactsOrgCoordinator.onPresenceBatch(ev.items)
            }
            is UserStreamEvent.CallIncoming -> {
                callSignalingCoordinator.handleCallIncoming(eventAuthRevision, ev.session, nowMs, localInMeeting)
            }
            is UserStreamEvent.CallAccepted -> {
                callSignalingCoordinator.handleCallAccepted(eventAuthRevision, ev.payload, nowMs, localInMeeting)
            }
            is UserStreamEvent.CallRejected -> {
                CohavoraLog.i(E2E_LOG_TAG, "Call", "rejected")
                callSignalingCoordinator.handleTerminalCallStreamEvent(
                    eventAuthRevision,
                    com.cohavora.kernel.CallInviteNative.EVENT_REJECTED,
                    ev.session,
                    AppStrings.get(S.app_call_rejected),
                    nowMs,
                    localInMeeting
                )
            }
            is UserStreamEvent.CallCancelled -> {
                CohavoraLog.i(E2E_LOG_TAG, "Call", "cancelled")
                callSignalingCoordinator.handleTerminalCallStreamEvent(
                    eventAuthRevision,
                    com.cohavora.kernel.CallInviteNative.EVENT_CANCELLED,
                    ev.session,
                    AppStrings.get(S.app_call_cancelled),
                    nowMs,
                    localInMeeting
                )
            }
            is UserStreamEvent.CallTimeout -> {
                CohavoraLog.i(E2E_LOG_TAG, "Call", "timeout")
                callSignalingCoordinator.handleTerminalCallStreamEvent(
                    eventAuthRevision,
                    com.cohavora.kernel.CallInviteNative.EVENT_TIMEOUT,
                    ev.session,
                    AppStrings.get(S.app_call_timeout_no_answer),
                    nowMs,
                    localInMeeting
                )
            }
            is UserStreamEvent.CallHandledElsewhere -> {
                callSignalingCoordinator.handleCallHandledElsewhere(
                    authRev = eventAuthRevision,
                    callId = ev.callId,
                    handledSessionId = ev.handledSessionId,
                    action = ev.action,
                    nowMs = nowMs,
                    localInMeeting = localInMeeting,
                )
            }
            is UserStreamEvent.GuildJoined,
            is UserStreamEvent.GuildLeft,
            is UserStreamEvent.GuildStructureUpdated,
            is UserStreamEvent.GuildMemberRoleUpdated,
            is UserStreamEvent.GuildVoiceStateUpdated,
            is UserStreamEvent.ChannelMessageCreated,
            is UserStreamEvent.ChannelMessageUpdated,
            is UserStreamEvent.ChannelMessageDeleted,
            is UserStreamEvent.DmMessageCreated -> {
                if (activeWorkspaceMode == WorkspaceMode.CHANNEL) {
                    channelWorkspaceController.onUserStreamEvent(ev)
                }
            }
        }
        if (ev is UserStreamEvent.Hello && activeWorkspaceMode == WorkspaceMode.CHANNEL) {
            channelWorkspaceController.onUserStreamEvent(ev)
        }
    }

    private fun normalizeActiveSessions(
        sessions: List<ActiveSessionInfo>,
        currentSessionId: String
    ): List<ActiveSessionInfo> {
        val cleanSid = currentSessionId.trim()
        return sessions.map { item ->
            val isCur = if (cleanSid.isNotEmpty()) item.sessionId == cleanSid else item.isCurrent
            item.copy(isCurrent = isCur, online = if (isCur) true else item.online)
        }.sortedWith(
            compareByDescending<ActiveSessionInfo> { it.isCurrent }
                .thenByDescending { it.online }
                .thenByDescending { it.lastActiveAtMs }
        )
    }

    fun refreshActiveSessions() {
        val st = mutableUiState.value
        if (!st.isAuthenticated || st.currentUser?.effectiveIsGuest == true) return
        mutableUiState.update { it.copy(activeSessionsLoading = true) }
        sessionScope.launch {
            when (val res = httpClient.listUserSessions()) {
                is ApiResult.Success -> {
                    mutableUiState.update { state ->
                        val sid = state.currentUser?.sessionId.orEmpty()
                        state.copy(
                            activeSessions = normalizeActiveSessions(res.data, sid),
                            activeSessionsLoading = false
                        )
                    }
                }
                is ApiResult.Failure -> {
                    mutableUiState.update { it.copy(activeSessionsLoading = false) }
                }
            }
        }
    }

    fun revokeRemoteSession(sessionId: String) {
        val cleanId = sessionId.trim()
        val st = mutableUiState.value
        if (cleanId.isEmpty() || !st.isAuthenticated || st.currentUser?.effectiveIsGuest == true) return
        mutableUiState.update { it.copy(revokingSessionId = cleanId) }
        sessionScope.launch {
            when (val res = httpClient.revokeSession(cleanId)) {
                is ApiResult.Success -> {
                    mutableUiState.update { state ->
                        state.copy(
                            activeSessions = state.activeSessions.filterNot { it.sessionId == cleanId },
                            revokingSessionId = null
                        )
                    }
                    refreshActiveSessions()
                }
                is ApiResult.Failure -> {
                    mutableUiState.update {
                        it.copy(
                            revokingSessionId = null,
                            statusMessage = res.error.message.ifBlank { null },
                            statusIsError = res.error.message.isNotBlank()
                        )
                    }
                }
            }
        }
    }

    private fun scheduleProactiveRefresh(session: AuthUserSession) {
        proactiveRefreshJob?.cancel()
        proactiveRefreshJob = null
        if (session.refreshToken.isBlank() || session.accessTokenExpiresAtMs <= 0L) return
        val jitter = ((System.nanoTime() and 0x7fffffffL) % 1000L).toInt()
        val delayMs = AuthRequestPolicy.nextProactiveRefreshDelayMs(
            clientNowMs = System.currentTimeMillis(),
            serverClockOffsetMs = session.serverClockOffsetMs,
            accessIssuedAtMs = session.accessIssuedAtMs,
            accessExpiresAtMs = session.accessTokenExpiresAtMs,
            jitterPermille = jitter
        )
        if (delayMs < 0L) return
        proactiveRefreshJob = sessionScope.launch {
            delay(delayMs)
            refreshAccessTokenSingleFlight("")
        }
    }

    private suspend fun refreshAccessTokenSingleFlight(failedToken: String): TokenRefreshOutcome {
        val existingOrCreated: Pair<CompletableDeferred<TokenRefreshOutcome>, Boolean>
        val capturedRev: Long
        val capturedSession: AuthUserSession
        refreshMutex.withLock {
            val current = httpClient.currentSession() ?: return TokenRefreshOutcome.TerminalFailure
            if (failedToken.isNotBlank() && current.token != failedToken) {
                return TokenRefreshOutcome.Refreshed(current.token)
            }
            val inFlight = inFlightRefresh
            if (inFlight != null) {
                existingOrCreated = inFlight to false
                capturedRev = httpClient.currentAuthRevision()
                capturedSession = current
            } else {
                if (current.refreshToken.isBlank()) {
                    return TokenRefreshOutcome.TerminalFailure
                }
                val created = CompletableDeferred<TokenRefreshOutcome>()
                inFlightRefresh = created
                existingOrCreated = created to true
                capturedRev = httpClient.currentAuthRevision()
                capturedSession = current
            }
        }

        val (deferred, isLeader) = existingOrCreated
        if (!isLeader) {
            return deferred.await()
        }

        var outcome: TokenRefreshOutcome = TokenRefreshOutcome.TransientFailure
        try {
            val deviceId = credentialStore.getOrCreateDeviceId()
            outcome = when (val res = httpClient.refreshToken(
                refreshToken = capturedSession.refreshToken,
                deviceId = deviceId,
                platform = "android"
            )) {
                is ApiResult.Success -> {
                    val data = res.data
                    val latest = httpClient.currentSession()
                    if (httpClient.currentAuthRevision() != capturedRev || latest == null) {
                        TokenRefreshOutcome.TerminalFailure
                    } else if (data.tokenVersion > 0L &&
                        latest.tokenVersion > 0L &&
                        data.tokenVersion < latest.tokenVersion
                    ) {
                        TokenRefreshOutcome.Refreshed(latest.token)
                    } else {
                        val nowMs = System.currentTimeMillis()
                        val clockOffset = if (data.serverTimeMs > 0L) {
                            data.serverTimeMs - nowMs
                        } else {
                            latest.serverClockOffsetMs
                        }
                        val updated = latest.copy(
                            token = data.accessToken,
                            refreshToken = data.refreshToken.ifBlank { latest.refreshToken },
                            sessionId = data.sessionId.ifBlank { latest.sessionId },
                            tokenVersion = maxOf(data.tokenVersion, latest.tokenVersion),
                            accessIssuedAtMs = nowMs,
                            accessTokenExpiresAtMs = if (data.accessTokenExpiresAtMs > 0L) {
                                data.accessTokenExpiresAtMs
                            } else {
                                latest.accessTokenExpiresAtMs
                            },
                            refreshTokenExpiresAtMs = if (data.refreshTokenExpiresAtMs > 0L) {
                                data.refreshTokenExpiresAtMs
                            } else {
                                latest.refreshTokenExpiresAtMs
                            },
                            serverClockOffsetMs = clockOffset
                        )
                        httpClient.updateRefreshedSession(updated)
                        if (!updated.effectiveIsGuest) {
                            eventStream.updateToken(updated.token)
                        }
                        val meta = credentialStore.loadSavedMetadata()
                        if (meta.rememberAccount && !updated.effectiveIsGuest) {
                            credentialStore.saveAuthenticatedSession(updated, meta.rememberAccount, meta.autoLogin)
                        }
                        mutableUiState.update { it.copy(currentUser = updated) }
                        scheduleProactiveRefresh(updated)
                        TokenRefreshOutcome.Refreshed(updated.token)
                    }
                }
                is ApiResult.Failure -> {
                    val err = res.error
                    val bizCode = if (err.businessCode != 0) err.businessCode else err.code
                    val rejV2 = AuthRequestPolicy.classifyV2(err.httpStatus, bizCode, err.message)
                    val transportFailed = err.layer == ApiFailureLayer.Network ||
                        err.httpStatus == 503 || err.httpStatus == 502 || err.httpStatus == 504
                    val action = AuthRequestPolicy.decideRecoveryAction(
                        rejection = rejV2,
                        refreshTransportFailed = transportFailed,
                        hasRefreshToken = false
                    )
                    if (action == SessionRecoveryAction.ForceLogoutWithReason) {
                        scope.launch {
                            handleCredentialRejectedV2(capturedRev, rejV2)
                        }
                        TokenRefreshOutcome.TerminalFailure
                    } else {
                        TokenRefreshOutcome.TransientFailure
                    }
                }
            }
        } catch (t: Throwable) {
            if (t is CancellationException) throw t
            CohavoraLog.w(E2E_LOG_TAG, "refresh_token", t)
            outcome = TokenRefreshOutcome.TransientFailure
        } finally {
            refreshMutex.withLock {
                if (inFlightRefresh === deferred) {
                    inFlightRefresh = null
                }
            }
            deferred.complete(outcome)
        }
        return outcome
    }

    private fun localizedRejectionNotice(rejection: CredentialRejectionV2, rawReason: String = ""): String =
        when (rejection) {
            CredentialRejectionV2.TerminalDuplicatedLogin -> AppStrings.get(
                S.app_session_kicked_other_device,
                rawReason.ifBlank { "duplicated_login" }
            )
            CredentialRejectionV2.TerminalPasswordChanged -> AppStrings.get(ModelS.model_err_password_changed)
            CredentialRejectionV2.TerminalAccountDisabled -> AppStrings.get(ModelS.model_err_account_disabled)
            CredentialRejectionV2.TerminalSessionRevoked -> AppStrings.get(ModelS.model_err_session_revoked)
            CredentialRejectionV2.TerminalRefreshExpired -> AppStrings.get(S.app_session_refresh_expired)
            CredentialRejectionV2.RecoverableAccessExpired -> AppStrings.get(S.app_session_cred_expired)
            CredentialRejectionV2.TransientBackendUnavailable,
            CredentialRejectionV2.None -> AppStrings.get(
                S.app_session_revoked_generic,
                rawReason.ifBlank { "session_revoked" }
            )
        }

    private fun handleCredentialRejectedV2(revision: Long, rejection: CredentialRejectionV2) {
        if (revision != httpClient.currentAuthRevision()) return
        if (httpClient.currentSession()?.effectiveIsLocalOnlyGuest == true ||
            mutableUiState.value.currentUser?.effectiveIsLocalOnlyGuest == true
        ) {
            return
        }
        val effect = AuthRequestPolicyNative.resolveServerRejection(rejection.ordinal)
        if (!effect.shouldClearSavedCredentials && !effect.shouldClearBiometricBinding) return
        forceKickToLogin(localizedRejectionNotice(rejection))
    }

    private fun handleCredentialRejected(revision: Long, rejection: CredentialRejection) {
        if (revision != httpClient.currentAuthRevision()) return
        if (httpClient.currentSession()?.effectiveIsLocalOnlyGuest == true ||
            mutableUiState.value.currentUser?.effectiveIsLocalOnlyGuest == true
        ) {
            return
        }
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
        val currentAccount = mutableUiState.value.currentUser
        val leavingSession = httpClient.currentSession()
        val wasGuest = currentAccount?.effectiveIsGuest == true || leavingSession?.effectiveIsGuest == true
        val leavingServerUrl = currentAccount?.serverBaseUrl ?: leavingSession?.serverBaseUrl
        val leavingUserId = currentAccount?.userId ?: leavingSession?.userId
        val pushDeviceId = pushRegistrationStore.getOrCreateDeviceId()
        val pushProviders = collectProvidersForUnregister()
        activeBiometricCancel?.cancel()
        activeBiometricCancel = null
        if (!wasGuest) {
            lockedByUserThisSession = false
        }
        exitedFromError = true
        coldStartAutoPromptConsumed = true
        retireAccountWork()
        if (!wasGuest) {
            pushRegistrationStore.clearSyncedFingerprints()
        }
        CohavoraLog.warn(E2E_LOG_TAG, "Auth", "forceKickToLogin")
        meetingEngine.leaveRoom()
        stopOverlayAnnotationIfRunning()
        eventStream.stop()
        if (!wasGuest) {
            credentialStore.clearSessionToken()
        }
        httpClient.setSession(null)
        syncCoordinatorsAuthGeneration()
        teardownLocalSession(kickedNotice = reason)
        if (!wasGuest && !leavingServerUrl.isNullOrBlank() && !leavingUserId.isNullOrBlank()) {
            contactsOrgCoordinator.clearAccountCache(leavingServerUrl, leavingUserId)
        }
        aiSecretStore.clearMemorySecrets()
        if (!wasGuest && leavingSession != null && pushProviders.isNotEmpty()) {
            scope.launch {
                for (provider in pushProviders) {
                    runSuspendCatching("unregister_push_kicked") {
                        httpClient.unregisterDetachedPushToken(
                            session = leavingSession,
                            deviceId = pushDeviceId,
                            provider = provider
                        )
                    }
                }
            }
        }
    }

    internal fun joinDirectLiveKitForAutomation(
        url: String,
        token: String,
        meetingId: String = "direct",
        title: String = "FrameTrace Direct",
        allowInsecure: Boolean = true,
        micOn: Boolean = false,
        camOn: Boolean = false,
        localDisplayName: String = "android",
    ) {
        val settings = settingsStore.state.value
        meetingEngine.joinRoom(
            credentials = LiveKitAuthCredentials(
                url = url,
                token = token,
                meetingId = meetingId,
                e2eeRequired = false,
            ),
            title = title,
            code = meetingId,
            localDisplayName = localDisplayName,
            allowInsecureHttp = allowInsecure,
            autoMicOnJoin = micOn,
            autoCamOnJoin = camOn,
            enableE2ee = false,
            codecPreference = settings.codecPreference,
            audioRoute = settings.audioRoute,
            initialFrontCamera = settings.preferFrontCamera,
            cameraPreset = settings.cameraVideoPreset,
        )
        mutableNavEvents.tryEmit(AppNavEvent.NavigateMeeting)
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
        callMode: CallMode? = null,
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
            notifyBackendLeaveBestEffort(credentials.meetingId)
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
                    isActiveDirectCall = false,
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
        CohavoraLog.i(E2E_LOG_TAG, "Call", "startRealMeeting meetingRef=${CohavoraLog.ref(credentials.meetingId)} allowInsecure=$allowInsecure")
        logPrejoinDeviceChecks()
        val (resolvedMic, resolvedCam) = resolveCallJoinMediaDefaults(
            mode = callMode,
            mediaType = mediaType,
            defaultMicOn = settings.autoMicOnJoin,
            defaultCamOn = settings.autoCamOnJoin,
        )
        meetingEngine.joinRoom(
            credentials = credentials,
            title = title,
            code = code,
            localDisplayName = displayName,
            allowInsecureHttp = allowInsecure,
            autoMicOnJoin = autoMicOverride ?: resolvedMic,
            autoCamOnJoin = autoCamOverride ?: resolvedCam,
            e2eeSharedKey = finalKey,
            enableE2ee = finalE2ee,
            codecPreference = settings.codecPreference,
            audioRoute = settings.audioRoute,
            participantNameResolver = ::resolveKnownUserDisplayName,
            initialFrontCamera = settings.preferFrontCamera,
            cameraPreset = settings.cameraVideoPreset,
        )
        val isDirectCall = callMode == CallMode.Direct
        mutableUiState.update {
            it.copy(
                isActiveDirectCall = isDirectCall,
                isActiveMeetingHost = if (isDirectCall) false else it.isActiveMeetingHost
            )
        }
        if (isDirectCall) {
            stopHostRefresh()
        } else {
            initialHostUserId?.trim()?.takeIf { it.isNotEmpty() }?.let {
                meetingEngine.updateMeetingHost(credentials.meetingId, it)
            }
            refreshActiveMeetingHostRole(credentials.meetingId)
        }
        mutableNavEvents.tryEmit(AppNavEvent.NavigateMeeting)
        return null
    }

    private fun resolveKnownUserDisplayName(userId: String): String? {
        if (userId.isBlank()) return null
        val st = mutableUiState.value
        st.currentUser?.takeIf { it.userId == userId }?.let { return it.displayName }
        contactsOrgCoordinator.resolveDisplayName(userId, st)?.let { return it }
        callSignalingCoordinator.resolveDisplayNameFromCalls(userId, st)?.let { return it }
        return null
    }

    private fun logPrejoinDeviceChecks() {
        val settings = settingsStore.state.value
        val check = deviceChecks.snapshot(settings.preferFrontCamera, settings.audioRoute)
        CohavoraLog.i(E2E_LOG_TAG, "PrejoinDevices", "mic=${check.microphone} camera=${check.camera} speaker=${check.speaker}")
    }

    private fun stopOverlayAnnotationIfRunning() {
        if (overlayStopper != null) {
            overlayStopper.invoke()
        } else {
            runCatchingLogged(E2E_LOG_TAG, "stop_overlay_annotation") { OverlayAnnotationService.stop(appContext) }
        }
    }

    internal fun closeForTest() {
        unregisterNetworkChangeObserver()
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
                biometricProtected = credentialStore.isBiometricProtected(),
                kickedNotice = kickedNotice
            )
        }
        evaluateAndApplyBiometricPolicy()
        meetingEngine.setAssistantSessions("", emptyList())
        mutableNavEvents.tryEmit(AppNavEvent.NavigateLogin)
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
