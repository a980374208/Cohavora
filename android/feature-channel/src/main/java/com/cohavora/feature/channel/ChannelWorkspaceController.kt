// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.channel

import com.cohavora.core.media.AudioDenoiseModeUi
import com.cohavora.core.media.MeetingRoomEngine
import com.cohavora.core.model.ApiResult
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.AudioRoute
import com.cohavora.core.model.AuthUserSession
import com.cohavora.core.model.ChannelMessageUi
import com.cohavora.core.model.DeleteGuildRoleResultUi
import com.cohavora.core.model.DmMessageUi
import com.cohavora.core.model.DmThreadUi
import com.cohavora.core.model.DndDurationOption
import com.cohavora.core.model.GuildBanUi
import com.cohavora.core.model.GuildChannelUi
import com.cohavora.core.model.GuildSnapshotUi
import com.cohavora.core.model.GuildTemplatesCatalogUi
import com.cohavora.core.model.LiveKitAuthCredentials
import com.cohavora.core.model.MeetingLayoutMode
import com.cohavora.core.model.ParticipantLocalAudioPref
import com.cohavora.core.model.RoomConnectionBannerState
import com.cohavora.core.model.RoomSessionKey
import com.cohavora.core.model.UploadedMediaUi
import com.cohavora.core.model.UpsertGuildRoleResultUi
import com.cohavora.core.model.ViewportIntentUi
import com.cohavora.core.model.VoiceInputActivationMode
import com.cohavora.core.model.VoiceMemberStateUi
import com.cohavora.core.model.VoiceSelfAudioStateUi
import com.cohavora.core.network.GuildJsonParsers
import com.cohavora.core.network.OpenMeetingHttpClient
import com.cohavora.core.network.UserEventStreamClient
import com.cohavora.core.network.UserStreamEvent
import com.cohavora.core.storage.AppSettingsStore
import com.cohavora.kernel.CohavoraLog
import com.cohavora.kernel.GuildPolicyNative
import com.cohavora.kernel.runCatchingLogged
import java.util.concurrent.atomic.AtomicLong
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CompletableJob
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.async
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeoutOrNull

/**
 * Single logical state owner for the Oopz Community Channel Workspace:
 * - Coordinates joined guild snapshots, channel trees, text/side-chat history, 1v1 DMs, and member roles;
 * - Synchronizes `guild.watch` and consumes all 9 real-time WebSocket guild/channel/DM events;
 * - Orchestrates voice channel connection via `/guild/join_voice` + [MeetingRoomEngine], PTT / VAD,
 *   linked mic-mute / deafen state transitions via [GuildPolicyNative], and per-participant 0%-200% local gain.
 */
class ChannelWorkspaceController(
    private val httpClient: OpenMeetingHttpClient,
    private val eventStream: UserEventStreamClient,
    private val meetingEngine: MeetingRoomEngine,
    private val settingsStore: AppSettingsStore,
    private val mainDispatcher: CoroutineDispatcher = Dispatchers.Main.immediate,
    private val hasActiveDirectCallProvider: () -> Boolean = { false },
) {
    private val controllerJob: CompletableJob = SupervisorJob()
    private val controllerScope = CoroutineScope(controllerJob + mainDispatcher)

    private val channelHistory = MessageHistoryRequests()
    private val dmHistory = MessageHistoryRequests()
    private val dmOpenRevision = AtomicLong()
    @Volatile
    private var directoryChanges: MessageDirectoryChanges? = null
    private val pinQueries = MessageHistoryRequests()
    private val searchQueries = MessageHistoryRequests()

    private fun retireOverlays() {
        pinQueries.clear()
        searchQueries.clear()
    }
    private val sessionEpochCounter = AtomicLong(0L)
    private val sessionEpoch: Long get() = sessionEpochCounter.get()

    @Volatile
    private var sessionJob: CompletableJob = SupervisorJob(controllerJob)

    @Volatile
    private var sessionScope: CoroutineScope = CoroutineScope(sessionJob + mainDispatcher)

    private val voiceGenerationCounter = AtomicLong(0L)

    private val pendingVoiceLeaves = mutableMapOf<Pair<String, String>, CompletableDeferred<Unit>>()
    private var deferredVoiceRollback: Pair<String, String>? = null

    private class VoiceAdmission(val target: Pair<String, String>) {
        val removedJoins = mutableSetOf<Long>()
        // On overflow retain the streamed roster instead of reintroducing a
        // member from an HTTP snapshot that can no longer be reconciled.
        var peerDepartures: MutableMap<String, Long>? = mutableMapOf()
            private set

        fun recordDeparture(userId: String, joinedAt: Long) {
            val peers = peerDepartures ?: return
            val previous = peers[userId]
            if (previous == null && peers.size >= MAX_VOICE_ADMISSION_DEPARTURES) {
                peerDepartures = null
            } else if (joinedAt > (previous ?: 0L)) {
                peers[userId] = joinedAt
            }
        }
    }

    @Volatile
    private var joiningVoiceTarget: VoiceAdmission? = null

    private data class VoiceMedia(
        val key: RoomSessionKey?,
        val ready: Boolean,
        val micEnabled: Boolean,
        val camEnabled: Boolean,
    )

    private data class VoiceReport(
        val key: RoomSessionKey,
        val guildId: String,
        val channelId: String,
        val selfMuted: Boolean,
        val selfDeafened: Boolean,
        val screenSharing: Boolean,
        val cameraOn: Boolean,
    )

    private val voiceReports = MutableStateFlow<VoiceReport?>(null)
    private var voiceReportJob: Job? = null
    private var initialVoiceMicRequest: RoomSessionKey? = null
    private var activeVoiceJoinedAtMs = 0L

    private val bootstrapGenerationCounter = AtomicLong(0L)

    @Volatile
    private var hasCompletedInitialBootstrap: Boolean = false

    @Volatile
    private var bootstrapInFlight: Boolean = false

    private val reconnectReconcileGenerationCounter = AtomicLong(0L)

    @Volatile
    private var reconnectReconcileJob: Job? = null

    @Volatile
    private var pendingReconnectReconcile: Boolean = false

    private var boundUserKey: String = ""

    private val mutableState = MutableStateFlow(
        ChannelWorkspaceUiState(
            voiceInputMode = settingsStore.state.value.channelVoiceInputMode,
            statusFloatingOverlayEnabled = settingsStore.state.value.channelStatusOverlayEnabled,
            participantAudioPrefs = emptyMap(),
        )
    )
    val uiState: StateFlow<ChannelWorkspaceUiState> = mutableState.asStateFlow()

    private fun ensureVoiceReporter() {
        if (voiceReportJob?.isActive == true) return
        // One in-flight report. StateFlow coalesces intermediate changes while the HTTP call runs.
        voiceReportJob = launchSession { epoch ->
            voiceReports.collect { report ->
                if (epoch != sessionEpoch || report == null || report.key !== mutableState.value.voiceSessionKey ||
                    report.key !== meetingEngine.latestSessionKey
                ) return@collect
                httpClient.updateGuildVoiceState(
                    guildId = report.guildId,
                    channelId = report.channelId,
                    selfMuted = report.selfMuted,
                    selfDeafened = report.selfDeafened,
                    screenSharing = report.screenSharing,
                    shareTitle = if (report.screenSharing) AppStrings.get(S.ch_voice_share_title) else "",
                    cameraOn = report.cameraOn,
                )
            }
        }
    }

    init {
        controllerScope.launch {
            meetingEngine.uiState
                .map {
                    VoiceMedia(
                        key = it.sessionKey,
                        ready = it.connectionState == RoomConnectionBannerState.Connected && it.operationalReady,
                        micEnabled = it.micEnabled && !it.micBusy,
                        camEnabled = it.camEnabled,
                    )
                }
                .distinctUntilChanged()
                .collect { media ->
                    val key = media.key ?: return@collect
                    if (key !== mutableState.value.voiceSessionKey || key !== meetingEngine.latestSessionKey) return@collect
                    mutableState.update { st ->
                        if (st.voiceSessionKey !== key) st else st.copy(
                            voiceRoomReady = media.ready,
                            voiceMicEnabled = media.micEnabled,
                            voiceJoining = !media.ready || joiningVoiceTarget != null,
                            connectingVoiceChannelName = when {
                                joiningVoiceTarget != null -> st.connectingVoiceChannelName
                                !media.ready -> st.connectedVoiceChannelName
                                else -> ""
                            },
                            pttHolding = media.ready && st.pttHolding,
                        )
                    }
                    if (media.ready && initialVoiceMicRequest === key) {
                        initialVoiceMicRequest = null
                        if (mutableState.value.voiceMicDesired) meetingEngine.enableInitialMicrophoneForSession(key)
                    }
                    syncVoiceReport()
                    syncChannelViewportSubscription()
                }
        }
        controllerScope.launch {
            meetingEngine.uiState
                .map { st ->
                    st.participants.map { p ->
                        "${p.identity}|${p.screenShareActive}|${p.screenShareTrackKey.orEmpty()}|${p.videoEnabled}"
                    }
                }
                .distinctUntilChanged()
                .collect {
                    if (mutableState.value.isVoiceConnected) {
                        syncChannelViewportSubscription()
                    }
                }
        }
        controllerScope.launch {
            var prevLocalShare = meetingEngine.screenShareState.value.active
            meetingEngine.screenShareState
                .map { it.active }
                .distinctUntilChanged()
                .collect { shareActive ->
                    val st = mutableState.value
                    val engineState = meetingEngine.uiState.value
                    if (!prevLocalShare && shareActive && st.isVoiceConnected && st.watchedStreamUserId.isEmpty()) {
                        val selfUid = httpClient.currentSession()?.userId.orEmpty()
                        if (selfUid.isNotEmpty()) {
                            mutableState.update { it.copy(watchedStreamUserId = selfUid) }
                        }
                    } else if (prevLocalShare && !shareActive) {
                        val selfUid = httpClient.currentSession()?.userId.orEmpty()
                        if (selfUid.isNotEmpty() && st.watchedStreamUserId == selfUid && !engineState.camEnabled) {
                            mutableState.update { it.copy(watchedStreamUserId = "") }
                        }
                    }
                    prevLocalShare = shareActive
                    syncVoiceReport()
                }
        }
        controllerScope.launch {
            settingsStore.state
                .map { it.showChannelCameraButton }
                .distinctUntilChanged()
                .collect { showCam ->
                    if (!showCam && mutableState.value.isVoiceConnected && meetingEngine.uiState.value.camEnabled) {
                        meetingEngine.setCamera(false)
                    }
                }
        }
        controllerScope.launch {
            meetingEngine.currentSessionEnded.collect { (endedId, reason) ->
                val st = mutableState.value
                if (st.voiceSessionKey != null && st.voiceSessionKey === meetingEngine.latestSessionKey &&
                    endedId == st.activeVoiceRoomName
                ) {
                    CohavoraLog.w(
                        LOG_TAG,
                        "voiceRoomEndedRollback room=${CohavoraLog.ref(endedId)}",
                        null,
                    )
                    retireVoiceRoom(notifyBackend = true)
                    if (joiningVoiceTarget == null && !reason.isNullOrBlank()) {
                        mutableState.update {
                            it.copy(
                                bannerMessage = reason,
                                bannerIsError = true,
                            )
                        }
                    }
                }
            }
        }
    }

    private fun rotateSessionScope(): Long {
        val nextEpoch = sessionEpochCounter.incrementAndGet()
        directoryChanges = null
        channelHistory.clear()
        dmHistory.clear()
        retireOverlays()
        mutableState.value.voiceSessionKey?.let(meetingEngine::leaveRoomForSession)
        voiceGenerationCounter.incrementAndGet()
        pendingVoiceLeaves.clear()
        deferredVoiceRollback = null
        joiningVoiceTarget = null
        initialVoiceMicRequest = null
        activeVoiceJoinedAtMs = 0L
        voiceReports.value = null
        voiceReportJob = null
        bootstrapGenerationCounter.incrementAndGet()
        hasCompletedInitialBootstrap = false
        bootstrapInFlight = false
        reconnectReconcileGenerationCounter.incrementAndGet()
        reconnectReconcileJob?.cancel()
        reconnectReconcileJob = null
        pendingReconnectReconcile = false
        val oldJob = sessionJob
        val newJob = SupervisorJob(controllerJob)
        sessionJob = newJob
        sessionScope = CoroutineScope(newJob + mainDispatcher)
        oldJob.cancel()
        return nextEpoch
    }

    private fun launchSession(block: suspend CoroutineScope.(epoch: Long) -> Unit): Job {
        val epoch = sessionEpoch
        return sessionScope.launch {
            if (epoch != sessionEpoch) return@launch
            block(epoch)
        }
    }

    fun bindAuthenticatedSession(session: AuthUserSession?) {
        if (session == null) {
            rotateSessionScope()
            boundUserKey = ""
            ChannelInlineBitmapCache.clearCache()
            meetingEngine.clearParticipantLocalAudioConfigs()
            mutableState.value = ChannelWorkspaceUiState(
                voiceInputMode = settingsStore.state.value.channelVoiceInputMode,
                statusFloatingOverlayEnabled = settingsStore.state.value.channelStatusOverlayEnabled,
                participantAudioPrefs = emptyMap(),
            )
            return
        }
        val nextKey = "${session.serverBaseUrl}|${session.userId}"
        val scopedPrefs = settingsStore.loadAllParticipantAudioPrefs(
            serverUrl = session.serverBaseUrl,
            accountUserId = session.userId,
        )
        if (nextKey != boundUserKey) {
            rotateSessionScope()
            boundUserKey = nextKey
            ChannelInlineBitmapCache.clearCache()
            meetingEngine.replaceParticipantLocalAudioConfigs(scopedPrefs)
            mutableState.value = ChannelWorkspaceUiState(
                voiceInputMode = settingsStore.state.value.channelVoiceInputMode,
                statusFloatingOverlayEnabled = settingsStore.state.value.channelStatusOverlayEnabled,
                participantAudioPrefs = scopedPrefs,
            )
            refreshBootstrap()
            return
        }
        meetingEngine.replaceParticipantLocalAudioConfigs(scopedPrefs)
        mutableState.update { it.copy(participantAudioPrefs = scopedPrefs) }
    }

    fun refreshBootstrap() {
        val session = httpClient.currentSession() ?: return
        val rev = httpClient.currentAuthRevision()
        val bootGen = bootstrapGenerationCounter.incrementAndGet()
        val changes = MessageDirectoryChanges()
        directoryChanges = changes
        bootstrapInFlight = true
        reconnectReconcileGenerationCounter.incrementAndGet()
        reconnectReconcileJob?.cancel()
        reconnectReconcileJob = null
        pendingReconnectReconcile = false
        mutableState.update { it.copy(loading = true, bannerMessage = null) }
        launchSession { epoch ->
            try {
                val guildsDeferred = async { httpClient.listJoinedGuilds() }
                val dmDeferred = async { httpClient.listDmThreads() }
                val guildsRes = guildsDeferred.await()
                val dmRes = dmDeferred.await()
                if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision() ||
                    bootGen != bootstrapGenerationCounter.get()) return@launchSession
                bootstrapInFlight = false
                hasCompletedInitialBootstrap = true
                when (guildsRes) {
                    is ApiResult.Success -> {
                        val guilds = changes.mergeGuilds(guildsRes.data, mutableState.value.guilds)
                        eventStream.sendGuildWatch(guilds.map { it.guildId })
                        val directory = guilds.associate { guild ->
                            guild.guildId to guild.channels.mapTo(HashSet()) { it.channelId }
                        }
                        retireOverlays()
                        channelHistory.retainChannels(directory)
                        val channelIds = directory.values.flatten().toHashSet()
                        mutableState.update { cur ->
                            applyJoinedGuilds(cur, guilds).copy(
                                loading = false,
                                channelMessages = cur.channelMessages.filterKeys { it in channelIds },
                                pinnedMessagesByChannelId = emptyMap(),
                                pinnedDrawerOpen = false,
                                channelSearchOpen = false,
                                channelSearchKeyword = "",
                                channelSearchResults = emptyList(),
                            )
                        }
                        val activeGuild = mutableState.value.activeGuild
                        if (activeGuild != null) {
                            ensureGuildDataLoaded(activeGuild, session.userId)
                        }
                    }
                    is ApiResult.Failure -> {
                        mutableState.update {
                            it.copy(
                                loading = false,
                                bannerMessage = guildsRes.error.message,
                                bannerIsError = true,
                            )
                        }
                    }
                }

                if (dmRes is ApiResult.Success) {
                    mutableState.update { st ->
                        val threads = changes.mergeThreads(dmRes.data, st.dmThreads)
                        val ids = threads.mapTo(HashSet()) { it.threadId }
                        val selected = st.friendsPaneMode as? FriendsMainPaneMode.DirectMessage
                        val removed = selected != null && selected.threadId !in ids
                        st.copy(
                            dmThreads = threads,
                            dmMessagesByThreadId = st.dmMessagesByThreadId.filterKeys { it in ids },
                            friendsPaneMode = if (removed) FriendsMainPaneMode.FriendCards else st.friendsPaneMode,
                            replyDraft = if (removed && st.navTarget is ChannelNavTarget.FriendsAndDm) null else st.replyDraft,
                        )
                    }
                    dmHistory.retainThreads(mutableState.value.dmThreads.mapTo(HashSet()) { it.threadId })
                    activeDmCacheKeys(mutableState.value).singleOrNull()?.let(::loadDmHistory)
                }
            } finally {
                if (directoryChanges === changes) directoryChanges = null
                if (bootGen == bootstrapGenerationCounter.get()) {
                    bootstrapInFlight = false
                }
            }
        }
    }

    fun clearBanner() {
        mutableState.update { it.copy(bannerMessage = null, bannerIsError = false) }
    }

    fun showMicPermissionDeniedNotice() {
        mutableState.update {
            it.copy(
                bannerMessage = AppStrings.get(S.ch_mic_perm_denied_notice),
                bannerIsError = true,
            )
        }
    }

    fun loadTemplatesCatalog(): GuildTemplatesCatalogUi {
        val langCode = AppLocale.resolveEffectiveLanguage().bcp47Tag
        val rawJson = GuildPolicyNative.buildGuildTemplatesCatalogJson(langCode)
        return GuildJsonParsers.parseGuildTemplatesCatalog(rawJson)
    }

    fun selectFriendsRoot() {
        dmOpenRevision.incrementAndGet()
        retireOverlays()
        mutableState.update {
            it.copy(
                navTarget = ChannelNavTarget.FriendsAndDm,
                replyDraft = null,
                channelSearchOpen = false,
                channelSearchKeyword = "",
                channelSearchResults = emptyList(),
                pinnedDrawerOpen = false,
                memberRosterSheetOpen = false,
                compactShowStagePane = false,
            )
        }
    }

    fun selectFriendFilter(filter: ChannelFriendFilter) {
        dmOpenRevision.incrementAndGet()
        mutableState.update {
            it.copy(
                navTarget = ChannelNavTarget.FriendsAndDm,
                friendFilter = filter,
                friendsPaneMode = FriendsMainPaneMode.FriendCards,
                compactShowStagePane = true,
            )
        }
    }

    fun setCompactShowStagePane(show: Boolean) {
        mutableState.update { it.copy(compactShowStagePane = show) }
    }

    fun setCompactVoiceConsoleExpanded(expanded: Boolean) {
        mutableState.update { it.copy(compactVoiceConsoleExpanded = expanded) }
    }

    fun selectGuild(guildId: String) {
        dmOpenRevision.incrementAndGet()
        retireOverlays()
        val session = httpClient.currentSession() ?: return
        val guild = mutableState.value.guilds.firstOrNull { it.guildId == guildId } ?: return
        mutableState.update { cur ->
            val stage = cur.activeGuildStage(guild)
            val nextLastText = if (stage is GuildMainStageMode.TextChannel && stage.channelId.isNotEmpty()) {
                cur.lastTextChannelByGuildId + (guildId to stage.channelId)
            } else {
                cur.lastTextChannelByGuildId
            }
            val touchedChannelId = when (stage) {
                is GuildMainStageMode.TextChannel -> stage.channelId
                is GuildMainStageMode.VoiceStage -> stage.channelId
            }
            cur.copy(
                navTarget = ChannelNavTarget.Guild(guildId),
                guildStageByGuildId = cur.guildStageByGuildId + (guildId to stage),
                lastTextChannelByGuildId = nextLastText,
                channelMessages = touchBoundedMessages(cur.channelMessages, touchedChannelId),
                replyDraft = null,
                channelSearchOpen = false,
                channelSearchKeyword = "",
                channelSearchResults = emptyList(),
                pinnedDrawerOpen = false,
                memberRosterSheetOpen = false,
                compactShowStagePane = false,
            )
        }
        ensureGuildDataLoaded(guild, session.userId)
    }

    private fun ensureGuildDataLoaded(guild: GuildSnapshotUi, currentUserId: String) {
        loadGuildMembers(guild.guildId)
        val stage = mutableState.value.activeGuildStage(guild)
        when (stage) {
            is GuildMainStageMode.TextChannel -> {
                if (stage.channelId.isNotEmpty()) {
                    loadChannelHistory(guild.guildId, stage.channelId)
                }
            }
            is GuildMainStageMode.VoiceStage -> {
                if (stage.channelId.isNotEmpty()) {
                    loadChannelHistory(guild.guildId, stage.channelId)
                }
            }
        }
    }

    fun selectTextChannel(guildId: String, channelId: String) {
        dmOpenRevision.incrementAndGet()
        retireOverlays()
        if (channelId.isBlank()) return
        mutableState.update { cur ->
            cur.copy(
                navTarget = ChannelNavTarget.Guild(guildId),
                guildStageByGuildId = cur.guildStageByGuildId + (guildId to GuildMainStageMode.TextChannel(channelId)),
                lastTextChannelByGuildId = cur.lastTextChannelByGuildId + (guildId to channelId),
                channelMessages = touchBoundedMessages(cur.channelMessages, channelId),
                replyDraft = null,
                channelSearchOpen = false,
                channelSearchKeyword = "",
                channelSearchResults = emptyList(),
                pinnedDrawerOpen = false,
                memberRosterSheetOpen = false,
                compactShowStagePane = true,
            )
        }
        loadChannelHistory(guildId, channelId)
        markChannelRead(guildId, channelId)
    }

    fun openConnectedVoiceStage() {
        openConnectedVoiceStageInternal(ensureSideChatOpen = false)
    }

    private fun openConnectedVoiceStageInternal(ensureSideChatOpen: Boolean) {
        dmOpenRevision.incrementAndGet()
        val st = mutableState.value
        if (!st.isVoiceConnected) return
        val gid = st.connectedGuildId
        val cid = st.connectedVoiceChannelId
        mutableState.update { cur ->
            cur.copy(
                navTarget = ChannelNavTarget.Guild(gid),
                guildStageByGuildId = cur.guildStageByGuildId + (gid to GuildMainStageMode.VoiceStage(cid)),
                channelMessages = touchBoundedMessages(cur.channelMessages, cid),
                voiceSideChatOpen = if (ensureSideChatOpen) true else cur.voiceSideChatOpen,
                compactShowStagePane = true,
                compactVoiceConsoleExpanded = false,
            )
        }
        loadChannelHistory(gid, cid)
    }

    fun returnToLastTextChannel(guildId: String) {
        val st = mutableState.value
        val guild = st.guilds.firstOrNull { it.guildId == guildId } ?: return
        val targetId = st.lastTextChannelByGuildId[guildId]
            ?.takeIf { id -> guild.channels.any { it.channelId == id && it.isText } }
            ?: guild.channels.firstOrNull { it.isText }?.channelId
            ?: return
        selectTextChannel(guildId, targetId)
    }

    fun toggleSectionCollapsed(sectionId: String) {
        mutableState.update { cur ->
            val next = if (sectionId in cur.collapsedSections) {
                cur.collapsedSections - sectionId
            } else {
                cur.collapsedSections + sectionId
            }
            cur.copy(collapsedSections = next)
        }
    }

    fun toggleVoiceChannelCollapsed(channelId: String) {
        mutableState.update { cur ->
            val next = if (channelId in cur.collapsedVoiceChannels) {
                cur.collapsedVoiceChannels - channelId
            } else {
                cur.collapsedVoiceChannels + channelId
            }
            cur.copy(collapsedVoiceChannels = next)
        }
    }

    fun toggleMemberRoster(isExpandedLayout: Boolean) {
        mutableState.update {
            if (isExpandedLayout) {
                it.copy(memberRosterRailExpanded = !it.memberRosterRailExpanded)
            } else {
                it.copy(memberRosterSheetOpen = !it.memberRosterSheetOpen)
            }
        }
    }

    fun setMemberRosterSheetOpen(open: Boolean) {
        mutableState.update { it.copy(memberRosterSheetOpen = open) }
    }

    fun toggleVoiceSideChat() {
        val nextOpen = !mutableState.value.voiceSideChatOpen
        mutableState.update { it.copy(voiceSideChatOpen = nextOpen) }
        val st = mutableState.value
        if (nextOpen && st.isVoiceConnected) {
            loadChannelHistory(st.connectedGuildId, st.connectedVoiceChannelId)
        }
    }

    fun setVoiceAllMembersSheetOpen(open: Boolean) {
        mutableState.update { it.copy(voiceAllMembersSheetOpen = open) }
    }

    fun togglePinnedDrawer(guildId: String, channelId: String, password: String = "") {
        pinQueries.clear()
        val nextOpen = !mutableState.value.pinnedDrawerOpen
        mutableState.update { it.copy(pinnedDrawerOpen = nextOpen) }
        if (nextOpen && guildId.isNotBlank() && channelId.isNotBlank()) {
            launchSession { epoch -> fetchPins(epoch, guildId, channelId, password) }
        }
    }

    private fun List<ChannelMessageUi>.belongsTo(guildId: String, channelId: String) = all {
        (it.guildId.isEmpty() || it.guildId == guildId) && (it.channelId.isEmpty() || it.channelId == channelId)
    }

    private suspend fun fetchPins(epoch: Long, guildId: String, channelId: String, password: String = "") {
        val target = guildId to channelId
        if (resolveActivelyViewedChannel(mutableState.value) != target) return
        pinQueries.fetch(channelId, guildId) { request ->
            val res = httpClient.getChannelMessageHistory(guildId, channelId, pinnedOnly = true, password = password)
            if (res !is ApiResult.Success || epoch != sessionEpoch || !request.isCurrent()) return@fetch
            val selfUid = httpClient.currentSession()?.userId.orEmpty()
            if ((res.data.guildId.isNotEmpty() && res.data.guildId != guildId) ||
                (res.data.channelId.isNotEmpty() && res.data.channelId != channelId) ||
                !res.data.messages.belongsTo(guildId, channelId)) return@fetch
            val page = res.data.messages.map { GuildJsonParsers.normalizeChannelMessageForViewer(it, selfUid) }
            mutableState.update { st ->
                if (!st.pinnedDrawerOpen || resolveActivelyViewedChannel(st) != target) return@update st
                val live = st.channelMessages[channelId].orEmpty().filter { it.pinned }
                val rows = request.project(live, page, false) ?: return@update st
                st.copy(pinnedMessagesByChannelId = st.pinnedMessagesByChannelId + (channelId to rows))
            }
        }
    }

    fun setChannelSearchOpen(open: Boolean) {
        if (!open) searchQueries.clear()
        mutableState.update {
            it.copy(
                channelSearchOpen = open,
                channelSearchKeyword = if (open) it.channelSearchKeyword else "",
                channelSearchResults = if (open) it.channelSearchResults else emptyList(),
            )
        }
    }

    fun searchInChannel(guildId: String, channelId: String, keyword: String, password: String = "") {
        searchQueries.clear()
        mutableState.update { it.copy(channelSearchKeyword = keyword, channelSearchResults = emptyList()) }
        val trimmed = keyword.trim()
        if (trimmed.isEmpty()) return
        launchSession { epoch ->
            searchQueries.fetch(channelId, guildId) { request ->
                val res = httpClient.searchChannelMessages(guildId, channelId, trimmed, password = password)
                if (res !is ApiResult.Success || epoch != sessionEpoch || !request.isCurrent()) return@fetch
                if (!res.data.belongsTo(guildId, channelId)) return@fetch
                val selfUid = httpClient.currentSession()?.userId.orEmpty()
                mutableState.update { st ->
                    if (!st.channelSearchOpen || !request.isCurrent() || st.channelSearchKeyword != keyword ||
                        resolveActivelyViewedChannel(st) != (guildId to channelId)) return@update st
                    // Preserve server ranking. An edit invalidates the previous search hit.
                    val hits = res.data.filterNot { it.deleted || it.messageId in request.changed }.map {
                        GuildJsonParsers.normalizeChannelMessageForViewer(it, selfUid)
                    }
                    st.copy(channelSearchResults = hits)
                }
            }
        }
    }

    fun setReplyDraft(draft: ReplyDraftUi?) {
        mutableState.update { it.copy(replyDraft = draft) }
    }

    fun queueMention(nickname: String) {
        val clean = nickname.trim()
        if (clean.isEmpty()) return
        mutableState.update { it.copy(pendingMentionInsertion = "@$clean ") }
    }

    fun consumePendingMention() {
        mutableState.update { it.copy(pendingMentionInsertion = null) }
    }

    // ---- Voice Channel Session & Audio Policy ----

    fun joinVoiceChannel(
        guildId: String,
        channelId: String,
        micPermissionGranted: Boolean = true,
        initialWatchUserId: String = "",
        password: String = "",
    ) {
        val session = httpClient.currentSession() ?: return
        if (hasActiveDirectCallProvider()) {
            mutableState.update {
                it.copy(
                    bannerMessage = AppStrings.get(S.ch_voice_blocked_by_direct_call),
                    bannerIsError = true,
                )
            }
            return
        }
        val cur = mutableState.value
        val cleanWatchUid = initialWatchUserId.trim()
        if (cur.voiceJoining) return
        if (cur.connectedGuildId == guildId && cur.connectedVoiceChannelId == channelId) {
            if (cleanWatchUid.isNotEmpty()) {
                mutableState.update { it.copy(watchedStreamUserId = cleanWatchUid) }
                openConnectedVoiceStageInternal(ensureSideChatOpen = false)
            } else {
                openConnectedVoiceStageInternal(ensureSideChatOpen = true)
            }
            return
        }
        val guild = cur.guilds.firstOrNull { it.guildId == guildId }
        val channel = guild?.channels?.firstOrNull { it.channelId == channelId }
        val channelName = channel?.name?.ifBlank { channelId } ?: channelId
        val regionTag = guild?.regionTag?.ifBlank { "cn-east" } ?: "cn-east"
        val prevGuildId = cur.connectedGuildId
        val prevChannelId = cur.connectedVoiceChannelId
        val forcedListenOnly = !micPermissionGranted
        if (cur.pttHolding) setPttPressed(false)
        ensureVoiceReporter()
        dmOpenRevision.incrementAndGet()
        val voiceGen = voiceGenerationCounter.incrementAndGet()
        val admission = VoiceAdmission(guildId to channelId)
        joiningVoiceTarget = admission
        mutableState.update {
            it.copy(
                voiceJoining = true,
                connectingVoiceChannelName = channelName,
                bannerMessage = null,
                collapsedVoiceChannels = it.collapsedVoiceChannels - channelId,
            )
        }
        launchSession { epoch ->
            try {
                // A previously submitted leave must finish before this same seat is reacquired.
                pendingVoiceLeaves[guildId to channelId]?.await()
                if (epoch != sessionEpoch || voiceGen != voiceGenerationCounter.get()) return@launchSession
                // Confirm target voice channel admission BEFORE leaving any cross-guild previous channel.
                val joinRes = httpClient.joinGuildVoice(
                    guildId = guildId,
                    channelId = channelId,
                    // There is no microphone in the target room until the engine confirms capture.
                    selfMuted = true,
                    selfDeafened = cur.voiceAudioState.selfDeafened,
                    password = password,
                )
                if (epoch != sessionEpoch || voiceGen != voiceGenerationCounter.get()) {
                    if (joinRes is ApiResult.Success && epoch == sessionEpoch) {
                        rollbackStaleVoiceJoin(guildId, channelId, epoch)
                    }
                    return@launchSession
                }
                when (joinRes) {
                    is ApiResult.Success -> {
                        val joinData = joinRes.data
                        val joinedAt = joinData.voiceStates.firstOrNull {
                            it.userId == session.userId && it.guildId == guildId && it.channelId == channelId
                        }?.joinedAtMs ?: 0L
                        // The stream can evict the target before HTTP returns. Retire only
                        // the matching admission, without disconnecting the previous room.
                        fun removedBeforeBinding(): Boolean {
                            if (joinedAt <= 0L || joinedAt !in admission.removedJoins) return false
                            joiningVoiceTarget = null
                            deferredVoiceRollback = null
                            mutableState.update {
                                it.copy(
                                    voiceJoining = it.voiceSessionKey != null && !it.voiceRoomReady,
                                    connectingVoiceChannelName = if (it.voiceRoomReady) "" else it.connectedVoiceChannelName,
                                    bannerMessage = AppStrings.get(S.ch_voice_join_media_failed),
                                    bannerIsError = true,
                                )
                            }
                            return true
                        }
                        if (removedBeforeBinding()) return@launchSession
                        val targetRoomName = joinData.roomName.ifBlank { "guild_${guildId}_$channelId" }
                        if (joinData.livekitUrl.isBlank() || joinData.token.isBlank()) {
                            leaveVoiceTarget(guildId, channelId, voiceGen)
                            if (epoch == sessionEpoch && voiceGen == voiceGenerationCounter.get()) {
                                mutableState.update {
                                    it.copy(
                                        voiceJoining = it.voiceSessionKey != null && !it.voiceRoomReady,
                                        connectingVoiceChannelName = if (it.voiceRoomReady) "" else it.connectedVoiceChannelName,
                                        bannerMessage = AppStrings.get(S.ch_voice_join_media_failed),
                                        bannerIsError = true,
                                    )
                                }
                            }
                            return@launchSession
                        }

                        if (prevGuildId.isNotEmpty() && prevGuildId != guildId &&
                            mutableState.value.voiceSessionKey === cur.voiceSessionKey
                        ) {
                            leaveVoiceTarget(prevGuildId, prevChannelId, voiceGen)
                            if (epoch != sessionEpoch || voiceGen != voiceGenerationCounter.get()) {
                                if (epoch == sessionEpoch) rollbackStaleVoiceJoin(guildId, channelId, epoch)
                                return@launchSession
                            }
                            if (removedBeforeBinding()) {
                                // The previous seat has already been released over HTTP.
                                if (cur.voiceSessionKey != null && mutableState.value.voiceSessionKey === cur.voiceSessionKey) {
                                    retireVoiceRoom(notifyBackend = false)
                                }
                                return@launchSession
                            }
                        }

                        val settings = settingsStore.state.value
                        val creds = LiveKitAuthCredentials(
                            url = joinData.livekitUrl,
                            token = joinData.token,
                            meetingId = targetRoomName,
                            e2eeRequired = false,
                        )

                        // Bind the target before submitting the join so an immediate rollback is matched.
                        val key = RoomSessionKey()
                        joiningVoiceTarget = null
                        deferredVoiceRollback = null
                        initialVoiceMicRequest = key
                        activeVoiceJoinedAtMs = joinedAt
                        voiceReports.value = null
                        lastSubmittedChannelViewport = null
                        mutableState.update { st ->
                            val updatedGuilds = st.guilds.map { g ->
                                if (g.guildId != guildId) {
                                    if (g.guildId == prevGuildId) {
                                        g.copy(voiceStates = g.voiceStates.filterNot { vs -> vs.userId == session.userId })
                                    } else g
                                } else {
                                    val departures = admission.peerDepartures
                                    val incoming = joinData.voiceStates.filter { member ->
                                        member.userId == session.userId || (departures != null &&
                                            (departures[member.userId] ?: -1L) < member.joinedAtMs)
                                    }.associateByTo(linkedMapOf()) { it.userId }
                                    val retained = g.voiceStates.filter { member ->
                                        if (member.userId == session.userId) return@filter false
                                        if (departures == null) return@filter true
                                        val listed = incoming[member.userId]
                                        if (listed == null) {
                                            member.channelId != channelId || (joinedAt > 0L && member.joinedAtMs > joinedAt)
                                        } else if (member.joinedAtMs > listed.joinedAtMs) {
                                            incoming.remove(member.userId)
                                            true
                                        } else false
                                    }
                                    g.copy(voiceStates = retained + incoming.values)
                                }
                            }
                            st.copy(
                                voiceJoining = true,
                                connectingVoiceChannelName = channelName,
                                voiceSessionKey = key,
                                voiceRoomReady = false,
                                voiceMicEnabled = false,
                                pttHolding = false,
                                voiceAudioState = if (forcedListenOnly) st.voiceAudioState.copy(selfMuted = true)
                                    else st.voiceAudioState,
                                guilds = updatedGuilds,
                                connectedGuildId = guildId,
                                connectedVoiceChannelId = channelId,
                                connectedVoiceChannelName = channelName,
                                connectedVoiceRegionTag = regionTag,
                                activeVoiceRoomName = targetRoomName,
                                watchedStreamUserId = cleanWatchUid,
                                navTarget = ChannelNavTarget.Guild(guildId),
                                guildStageByGuildId = st.guildStageByGuildId + (guildId to GuildMainStageMode.VoiceStage(channelId)),
                                compactShowStagePane = true,
                                bannerMessage = if (forcedListenOnly) {
                                    AppStrings.get(S.ch_mic_perm_denied_listen_only)
                                } else {
                                    null
                                },
                                bannerIsError = forcedListenOnly,
                            )
                        }

                        val joinedEngineOk = try {
                            meetingEngine.joinRoom(
                                credentials = creds,
                                title = "${guild?.name.orEmpty()} · $channelName".trim(' ', '·'),
                                code = channelId,
                                localDisplayName = session.displayName,
                                allowInsecureHttp = session.allowInsecureHttp,
                                // Apply the latest input once, after the shared lifecycle is ready.
                                autoMicOnJoin = false,
                                autoCamOnJoin = false,
                                e2eeSharedKey = null,
                                enableE2ee = false,
                                codecPreference = settings.codecPreference,
                                audioRoute = settings.audioRoute,
                                initialFrontCamera = settings.preferFrontCamera,
                                cameraPreset = settings.cameraVideoPreset,
                                sessionKey = key,
                            )
                            meetingEngine.setSpeakerMuted(mutableState.value.voiceAudioState.selfDeafened)
                            true
                        } catch (e: CancellationException) {
                            throw e
                        } catch (e: Exception) {
                            CohavoraLog.w(LOG_TAG, "voiceJoinRoomException", e)
                            false
                        }

                        if (!joinedEngineOk) {
                            disconnectVoice(notifyBackend = true)
                            if (epoch == sessionEpoch) {
                                mutableState.update {
                                    it.copy(
                                        bannerMessage = AppStrings.get(S.ch_voice_join_media_failed),
                                        bannerIsError = true,
                                    )
                                }
                            }
                            return@launchSession
                        }
                        loadChannelHistory(guildId, channelId)
                    }
                    is ApiResult.Failure -> {
                        mutableState.update {
                            it.copy(
                                voiceJoining = it.voiceSessionKey != null && !it.voiceRoomReady,
                                connectingVoiceChannelName = if (it.voiceRoomReady) "" else it.connectedVoiceChannelName,
                                bannerMessage = joinRes.error.message,
                                bannerIsError = true,
                            )
                        }
                    }
                }
            } finally {
                if (epoch == sessionEpoch && voiceGen == voiceGenerationCounter.get()) {
                    joiningVoiceTarget = null
                    if (deferredVoiceRollback == (guildId to channelId)) {
                        deferredVoiceRollback = null
                        leaveVoiceTarget(guildId, channelId)
                    }
                }
            }
        }
    }

    private suspend fun rollbackStaleVoiceJoin(guildId: String, channelId: String, epoch: Long) {
        // An early hangup may have reached the backend before admission. Compensate after it.
        pendingVoiceLeaves[guildId to channelId]?.await()
        if (epoch == sessionEpoch) leaveVoiceTarget(guildId, channelId)
    }

    private suspend fun leaveVoiceTarget(guildId: String, channelId: String, joinGeneration: Long? = null) {
        val target = guildId to channelId
        if (joinGeneration == null) {
            val st = mutableState.value
            if (st.connectedGuildId == guildId && st.connectedVoiceChannelId == channelId) return
            if (joiningVoiceTarget?.target == target) {
                // Admission is pending. The retry only owns the old seat once it binds the room.
                deferredVoiceRollback = target
                return
            }
        } else if (joinGeneration != voiceGenerationCounter.get()) return
        if (deferredVoiceRollback == target) deferredVoiceRollback = null
        pendingVoiceLeaves[target]?.let { it.await(); return }
        val done = CompletableDeferred<Unit>()
        pendingVoiceLeaves[target] = done
        try {
            runCatchingLogged(LOG_TAG, "leaveGuildVoice") { httpClient.leaveGuildVoice(guildId, channelId) }
        } finally {
            if (pendingVoiceLeaves[target] === done) pendingVoiceLeaves.remove(target)
            done.complete(Unit)
        }
    }

    fun disconnectVoice(notifyBackend: Boolean = true) {
        val targets = cancelVoiceAndCollectLeaves()
        if (notifyBackend) targets.forEach { (guildId, channelId) ->
            launchSession { leaveVoiceTarget(guildId, channelId) }
        }
    }

    private fun cancelVoiceAndCollectLeaves(): List<Pair<String, String>> {
        // Invalidate the join immediately. Its session-owned HTTP continuation must still undo a
        // late admission unless a newer request now owns that target. Account rotation cancels it.
        voiceGenerationCounter.incrementAndGet()
        val st = mutableState.value
        val target = if (st.connectedGuildId.isNotEmpty()) st.connectedGuildId to st.connectedVoiceChannelId
            else joiningVoiceTarget?.target
        val leaves = listOfNotNull(target, deferredVoiceRollback).distinct()
        joiningVoiceTarget = null
        deferredVoiceRollback = null
        retireVoiceRoom(notifyBackend = false)
        return leaves
    }

    private fun retireVoiceRoom(notifyBackend: Boolean) {
        val cur = mutableState.value
        val gid = cur.connectedGuildId
        val cid = cur.connectedVoiceChannelId
        val selfUid = httpClient.currentSession()?.userId.orEmpty()

        if (gid.isEmpty() && !cur.voiceJoining) return

        initialVoiceMicRequest = null
        activeVoiceJoinedAtMs = 0L
        voiceReports.value = null
        cur.voiceSessionKey?.let(meetingEngine::leaveRoomForSession)
        lastSubmittedChannelViewport = null
        mutableState.update { st ->
            val updatedGuilds = st.guilds.map { g ->
                if (g.guildId != gid) g
                else g.copy(voiceStates = g.voiceStates.filterNot { vs -> vs.userId == selfUid && vs.channelId == cid })
            }
            val currentStage = st.guildStageByGuildId[gid]
            val fallbackTextId = st.lastTextChannelByGuildId[gid]
                ?: updatedGuilds.firstOrNull { it.guildId == gid }?.channels?.firstOrNull { it.isText }?.channelId
            val nextStageMap = if (currentStage is GuildMainStageMode.VoiceStage && currentStage.channelId == cid && !fallbackTextId.isNullOrEmpty()) {
                st.guildStageByGuildId + (gid to GuildMainStageMode.TextChannel(fallbackTextId))
            } else {
                st.guildStageByGuildId
            }
            st.copy(
                guilds = updatedGuilds,
                connectedGuildId = "",
                connectedVoiceChannelId = "",
                connectedVoiceChannelName = "",
                connectingVoiceChannelName = if (joiningVoiceTarget != null) st.connectingVoiceChannelName else "",
                activeVoiceRoomName = "",
                voiceSessionKey = null,
                voiceRoomReady = false,
                voiceMicEnabled = false,
                watchedStreamUserId = "",
                pttHolding = false,
                voiceJoining = joiningVoiceTarget != null,
                compactVoiceConsoleExpanded = false,
                guildStageByGuildId = nextStageMap,
            )
        }
        if (notifyBackend && gid.isNotEmpty()) {
            launchSession { leaveVoiceTarget(gid, cid) }
        }
    }

    /**
     * Tears down local voice media, waits for [MeetingRoomEngine] to leave active meeting state,
     * and awaits `/guild/leave_voice` up to [timeoutMs] before handing off to 1v1 calls, logout,
     * or workspace mode restarts so no ghost voice seat remains on the server.
     */
    suspend fun disconnectVoiceAndAwait(notifyBackend: Boolean = true, timeoutMs: Long = 1500L) {
        val cur = mutableState.value
        val epoch = sessionEpoch
        val targets = cancelVoiceAndCollectLeaves()
        if (cur.voiceSessionKey != null && meetingEngine.uiState.value.sessionKey === cur.voiceSessionKey) {
            withTimeoutOrNull(400L) {
                meetingEngine.uiState.first { !it.hasActiveMeeting || it.sessionKey !== cur.voiceSessionKey }
            }
        }
        if (notifyBackend && targets.isNotEmpty()) {
            withTimeoutOrNull(timeoutMs) {
                targets.forEach { (guildId, channelId) ->
                    if (epoch == sessionEpoch) leaveVoiceTarget(guildId, channelId)
                }
            }
        }
    }

    /**
     * Tears down local voice media and awaits the `/guild/leave_voice` HTTP request up to [timeoutMs]
     * so process restarts or active logouts never leave a ghost voice participant on the server.
     */
    suspend fun disconnectVoiceBeforeRestart(timeoutMs: Long = 600L) {
        disconnectVoiceAndAwait(notifyBackend = true, timeoutMs = timeoutMs)
    }

    fun toggleVoiceMicMute() {
        val cur = mutableState.value
        val room = meetingEngine.uiState.value
        if (cur.isVoiceConnected && cur.voiceMicDesired && !cur.pttHolding &&
            room.sessionKey === cur.voiceSessionKey && !room.micEnabled && !room.micBusy
        ) {
            // MuteOnReconnect preserves the preference. A deliberate tap retries that request.
            applyVoiceAudioState(cur.voiceAudioState)
            return
        }
        val packed = GuildPolicyNative.toggleVoiceMicMute(
            cur.voiceAudioState.selfMuted,
            cur.voiceAudioState.selfDeafened,
            cur.voiceAudioState.preDeafenMuted,
        )
        applyVoiceAudioState(VoiceSelfAudioStateUi.fromPackedBits(packed))
    }

    fun toggleVoiceDeafen() {
        val cur = mutableState.value
        val packed = GuildPolicyNative.toggleVoiceDeafen(
            cur.voiceAudioState.selfMuted,
            cur.voiceAudioState.selfDeafened,
            cur.voiceAudioState.preDeafenMuted,
        )
        applyVoiceAudioState(VoiceSelfAudioStateUi.fromPackedBits(packed))
    }

    private fun applyVoiceAudioState(next: VoiceSelfAudioStateUi) {
        mutableState.update { it.copy(voiceAudioState = next) }
        val cur = mutableState.value
        val key = cur.voiceSessionKey ?: return
        if (key !== meetingEngine.latestSessionKey) return
        if (cur.isVoiceConnected) meetingEngine.setMicrophoneForSession(key, cur.voiceMicDesired)
        meetingEngine.setSpeakerMuted(next.selfDeafened)
        syncVoiceReport()
    }

    fun setVoiceInputMode(mode: VoiceInputActivationMode) {
        settingsStore.setChannelVoiceInputMode(mode)
        mutableState.update { it.copy(voiceInputMode = mode, pttHolding = false) }
        applyVoiceAudioState(mutableState.value.voiceAudioState)
    }

    fun setPttPressed(pressed: Boolean) {
        val cur = mutableState.value
        if (cur.voiceInputMode != VoiceInputActivationMode.PUSH_TO_TALK) return
        if (pressed && (!cur.isVoiceConnected || cur.voiceJoining)) return
        if (cur.pttHolding == pressed) return
        mutableState.update { it.copy(pttHolding = pressed) }
        applyVoiceAudioState(mutableState.value.voiceAudioState)
    }

    fun toggleAiDenoise() {
        val next = !mutableState.value.aiDenoiseEnabled
        mutableState.update { it.copy(aiDenoiseEnabled = next) }
        meetingEngine.ensureMediaEffectsBound()
        meetingEngine.mediaEffectsController.setAudioDenoiseMode(
            if (next) AudioDenoiseModeUi.Rnnoise else AudioDenoiseModeUi.Off
        )
    }

    fun toggleStatusFloatingOverlay() {
        val next = !mutableState.value.statusFloatingOverlayEnabled
        settingsStore.setChannelStatusOverlayEnabled(next)
        mutableState.update { it.copy(statusFloatingOverlayEnabled = next) }
    }

    fun toggleLinkMonitor() {
        mutableState.update { it.copy(linkMonitorExpanded = !it.linkMonitorExpanded) }
    }

    private var lastSubmittedChannelViewport: ViewportIntentUi? = null

    private fun syncChannelViewportSubscription(force: Boolean = false) {
        val st = mutableState.value
        if (!st.isVoiceConnected) {
            lastSubmittedChannelViewport = null
            return
        }
        val engineState = meetingEngine.uiState.value
        val shareActive = meetingEngine.screenShareState.value.active
        val selfUid = httpClient.currentSession()?.userId.orEmpty()
        val watchedUid = st.watchedStreamUserId.trim()
        val watchingRemote = watchedUid.isNotEmpty() && watchedUid != selfUid

        val intent = if (!watchingRemote) {
            ViewportIntentUi(
                layoutMode = MeetingLayoutMode.SpeakerFocus,
                remoteVideoEnabled = false,
                localParticipantPresent = engineState.camEnabled,
                localScreenSharePresent = shareActive,
            )
        } else {
            val part = engineState.participants.firstOrNull { it.identity == watchedUid }
            val guildMemberShare = st.guilds
                .firstOrNull { it.guildId == st.connectedGuildId }
                ?.voiceStates
                ?.firstOrNull { it.channelId == st.connectedVoiceChannelId && it.userId == watchedUid }
                ?.screenSharing == true
            val preferShare = (part?.screenShareActive == true) || guildMemberShare
            val shareTrackKey = part?.screenShareTrackKey?.takeIf { it.isNotBlank() }
            ViewportIntentUi(
                layoutMode = MeetingLayoutMode.SpeakerFocus,
                remoteVideoEnabled = true,
                localParticipantPresent = engineState.camEnabled,
                localScreenSharePresent = shareActive,
                pinnedParticipantId = if (preferShare) null else watchedUid,
                shareTrackKey = if (preferShare) shareTrackKey else null,
            )
        }
        if (force || intent != lastSubmittedChannelViewport) {
            lastSubmittedChannelViewport = intent
            meetingEngine.updateViewportIntent(intent)
        }
    }

    fun watchVoiceMemberStream(
        guildId: String,
        channelId: String,
        memberUserId: String,
        micPermissionGranted: Boolean = true,
    ) {
        val cleanUid = memberUserId.trim()
        if (cleanUid.isEmpty()) return
        val cur = mutableState.value
        if (cur.connectedGuildId == guildId && cur.connectedVoiceChannelId == channelId) {
            mutableState.update { it.copy(watchedStreamUserId = cleanUid) }
            syncChannelViewportSubscription()
            openConnectedVoiceStageInternal(ensureSideChatOpen = false)
        } else {
            joinVoiceChannel(
                guildId = guildId,
                channelId = channelId,
                micPermissionGranted = micPermissionGranted,
                initialWatchUserId = cleanUid,
            )
        }
    }

    fun stopWatchingVoiceStream() {
        mutableState.update { it.copy(watchedStreamUserId = "") }
        syncChannelViewportSubscription()
    }

    fun toggleVoiceCamera() {
        if (!mutableState.value.isVoiceConnected) return
        val currentlyOn = meetingEngine.uiState.value.camEnabled
        val nextOn = !currentlyOn
        meetingEngine.setCamera(nextOn)
        val selfUid = httpClient.currentSession()?.userId.orEmpty()
        if (nextOn && mutableState.value.watchedStreamUserId.isEmpty() && selfUid.isNotEmpty()) {
            mutableState.update { it.copy(watchedStreamUserId = selfUid) }
        } else if (!nextOn && mutableState.value.watchedStreamUserId == selfUid && !meetingEngine.screenShareState.value.active) {
            mutableState.update { it.copy(watchedStreamUserId = "") }
        }
        syncChannelViewportSubscription()
    }

    fun toggleLocalRecording() {
        if (!mutableState.value.isVoiceConnected) return
        meetingEngine.toggleLocalRecording()
    }

    fun selectAudioRoute(route: AudioRoute) {
        settingsStore.setAudioRoute(route)
        meetingEngine.applyAudioRoute(route)
    }

    fun setMemberLocalAudioPref(
        userId: String,
        volumePercent: Int,
        locallyMuted: Boolean,
        persist: Boolean = true,
    ) {
        val clean = userId.trim()
        if (clean.isEmpty()) return
        val session = httpClient.currentSession()
        val clamped = GuildPolicyNative.clampParticipantVolumePercent(volumePercent)
        val pref = ParticipantLocalAudioPref(clamped, locallyMuted)
        if (persist) {
            settingsStore.setParticipantAudioPref(
                userId = clean,
                volumePercent = clamped,
                locallyMuted = locallyMuted,
                serverUrl = session?.serverBaseUrl.orEmpty(),
                accountUserId = session?.userId.orEmpty(),
            )
        }
        meetingEngine.setParticipantLocalAudioConfig(clean, clamped, locallyMuted)
        mutableState.update { st ->
            val nextPrefs = if (clamped == 100 && !locallyMuted) {
                st.participantAudioPrefs - clean
            } else {
                st.participantAudioPrefs + (clean to pref)
            }
            st.copy(participantAudioPrefs = nextPrefs)
        }
    }

    private fun syncVoiceReport() {
        val st = mutableState.value
        val key = st.voiceSessionKey ?: return
        val room = meetingEngine.uiState.value
        if (key !== room.sessionKey || key !== meetingEngine.latestSessionKey) return
        val selfUid = httpClient.currentSession()?.userId ?: return
        val report = VoiceReport(
            key = key,
            guildId = st.connectedGuildId,
            channelId = st.connectedVoiceChannelId,
            selfMuted = st.effectiveMicMuted || !room.micEnabled || room.micBusy,
            selfDeafened = st.voiceAudioState.selfDeafened,
            screenSharing = meetingEngine.screenShareState.value.active,
            cameraOn = room.camEnabled,
        )
        mutableState.update { state ->
            if (state.voiceSessionKey !== key) state else state.copy(
                guilds = state.guilds.map { guild ->
                    if (guild.guildId != report.guildId) guild else guild.copy(
                        voiceStates = guild.voiceStates.map { member ->
                            if (member.userId != selfUid || member.channelId != report.channelId) member
                            else member.copy(selfMuted = report.selfMuted, selfDeafened = report.selfDeafened)
                        }
                    )
                }
            )
        }
        voiceReports.value = report
    }

    // ---- Guild, Channel, Role, DND & Messaging Actions ----

    fun createGuild(
        name: String,
        iconText: String,
        iconColor: String,
        templateKey: String,
        regionTag: String,
        inviteOnly: Boolean = false,
        iconUrl: String = "",
        onSuccess: (GuildSnapshotUi) -> Unit = {},
    ) {
        val cleanName = name.trim()
        if (cleanName.isEmpty()) return
        mutableState.update { it.copy(actionBusy = true, bannerMessage = null) }
        val rev = httpClient.currentAuthRevision()
        launchSession { epoch ->
            when (val res = httpClient.createGuild(
                name = cleanName,
                iconText = iconText,
                iconColor = iconColor,
                templateKey = templateKey,
                regionTag = regionTag,
                inviteOnly = inviteOnly,
                iconUrl = iconUrl,
            )) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision()) return@launchSession
                    val created = res.data
                    upsertGuildInState(created, select = true)
                    mutableState.update { it.copy(actionBusy = false) }
                    onSuccess(created)
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision()) return@launchSession
                    mutableState.update {
                        it.copy(actionBusy = false, bannerMessage = res.error.message, bannerIsError = true)
                    }
                }
            }
        }
    }

    fun updateGuild(
        guildId: String,
        name: String? = null,
        iconText: String? = null,
        iconColor: String? = null,
        iconUrl: String? = null,
        description: String? = null,
        regionTag: String? = null,
        inviteOnly: Boolean? = null,
        onSuccess: (GuildSnapshotUi) -> Unit = {},
    ) {
        val cleanGuildId = guildId.trim()
        if (cleanGuildId.isEmpty()) return
        mutableState.update { it.copy(actionBusy = true, bannerMessage = null) }
        val rev = httpClient.currentAuthRevision()
        launchSession { epoch ->
            when (val res = httpClient.updateGuild(
                guildId = cleanGuildId,
                name = name,
                iconText = iconText,
                iconColor = iconColor,
                iconUrl = iconUrl,
                description = description,
                regionTag = regionTag,
                inviteOnly = inviteOnly,
            )) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision()) return@launchSession
                    val updated = res.data
                    val targetId = updated.guildId.ifBlank { cleanGuildId }
                    val normalizedUpdated = if (updated.guildId.isBlank()) updated.copy(guildId = targetId) else updated
                    var finalSnapshot = normalizedUpdated
                    mutableState.update { cur ->
                        finalSnapshot = normalizedUpdated
                        val exists = cur.guilds.any { it.guildId == targetId }
                        val nextGuilds = if (exists) {
                            cur.guilds.map { existing ->
                                if (existing.guildId == targetId) {
                                    mergeUpdatedGuildSnapshot(
                                        existing = existing,
                                        updated = normalizedUpdated,
                                        explicitIconText = iconText,
                                        explicitDescription = description,
                                        explicitIconUrl = iconUrl,
                                        explicitInviteOnly = inviteOnly,
                                    ).also { finalSnapshot = it }
                                } else existing
                            }
                        } else {
                            cur.guilds + normalizedUpdated
                        }
                        cur.copy(actionBusy = false, guilds = nextGuilds)
                    }
                    onSuccess(finalSnapshot)
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision()) return@launchSession
                    mutableState.update {
                        it.copy(actionBusy = false, bannerMessage = res.error.message, bannerIsError = true)
                    }
                }
            }
        }
    }

    fun deleteGuild(guildId: String, onSuccess: () -> Unit = {}) {
        val cleanGuildId = guildId.trim()
        if (cleanGuildId.isEmpty()) return
        mutableState.update { it.copy(actionBusy = true, bannerMessage = null) }
        val rev = httpClient.currentAuthRevision()
        launchSession { epoch ->
            when (val res = httpClient.deleteGuild(cleanGuildId)) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision()) return@launchSession
                    if (mutableState.value.connectedGuildId == cleanGuildId) {
                        disconnectVoice(notifyBackend = false)
                    }
                    removeGuildFromState(cleanGuildId)
                    mutableState.update { it.copy(actionBusy = false) }
                    onSuccess()
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision()) return@launchSession
                    mutableState.update {
                        it.copy(actionBusy = false, bannerMessage = res.error.message, bannerIsError = true)
                    }
                }
            }
        }
    }

    fun kickGuildMember(
        guildId: String,
        targetUserId: String,
        onSuccess: () -> Unit = {},
    ) {
        val cleanGuildId = guildId.trim()
        val cleanTargetId = targetUserId.trim()
        if (cleanGuildId.isEmpty() || cleanTargetId.isEmpty()) return
        val rev = httpClient.currentAuthRevision()
        launchSession { epoch ->
            when (val res = httpClient.kickGuildMember(cleanGuildId, cleanTargetId)) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision()) return@launchSession
                    mutableState.update { st ->
                        val nextMembers = st.guildMembersByGuildId[cleanGuildId]?.let { members ->
                            st.guildMembersByGuildId + (cleanGuildId to members.filterNot { it.userId == cleanTargetId })
                        } ?: st.guildMembersByGuildId
                        st.copy(
                            guildMembersByGuildId = nextMembers,
                            guilds = st.guilds.map { g ->
                                if (g.guildId != cleanGuildId) g
                                else g.copy(voiceStates = g.voiceStates.filterNot { it.userId == cleanTargetId })
                            },
                        )
                    }
                    onSuccess()
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision()) return@launchSession
                    mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
                }
            }
        }
    }

    fun upsertGuildRole(
        guildId: String,
        roleId: String = "",
        name: String,
        description: String = "",
        colorHex: String = "#94A3B8",
        permissions: Long = 0L,
        hoist: Boolean = false,
        mentionable: Boolean = false,
        onSuccess: (UpsertGuildRoleResultUi) -> Unit = {},
    ) {
        val cleanGuildId = guildId.trim()
        val cleanName = name.trim()
        if (cleanGuildId.isEmpty() || cleanName.isEmpty()) return
        val rev = httpClient.currentAuthRevision()
        launchSession { epoch ->
            when (val res = httpClient.upsertGuildRole(
                guildId = cleanGuildId,
                roleId = roleId,
                name = cleanName,
                description = description,
                colorHex = colorHex,
                permissions = permissions,
                hoist = hoist,
                mentionable = mentionable,
            )) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision()) return@launchSession
                    val result = res.data
                    val selfUid = httpClient.currentSession()?.userId.orEmpty()
                    mutableState.update { st ->
                        st.copy(
                            guilds = st.guilds.map { g ->
                                if (g.guildId != cleanGuildId) g
                                else {
                                    val nextRoles = when {
                                        result.roles.isNotEmpty() -> result.roles
                                        result.role.roleId.isNotEmpty() -> {
                                            val exists = g.roles.any { it.roleId == result.role.roleId }
                                            if (exists) {
                                                g.roles.map { if (it.roleId == result.role.roleId) result.role else it }
                                            } else {
                                                g.roles + result.role
                                            }
                                        }
                                        else -> g.roles
                                    }
                                    val nextPerms = if (g.ownerUserId != selfUid) {
                                        var recomputed = 0L
                                        var matchedRoleBasis = false
                                        for (r in nextRoles) {
                                            if (r.key == "member" || r.roleId in g.myRoleIds) {
                                                recomputed = recomputed or r.permissions
                                                matchedRoleBasis = true
                                            }
                                        }
                                        if (matchedRoleBasis) recomputed else g.myPermissions
                                    } else g.myPermissions
                                    g.copy(roles = nextRoles, myPermissions = nextPerms)
                                }
                            }
                        )
                    }
                    onSuccess(result)
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision()) return@launchSession
                    mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
                }
            }
        }
    }

    fun deleteGuildRole(
        guildId: String,
        roleId: String,
        onSuccess: (DeleteGuildRoleResultUi) -> Unit = {},
    ) {
        val cleanGuildId = guildId.trim()
        val cleanRoleId = roleId.trim()
        if (cleanGuildId.isEmpty() || cleanRoleId.isEmpty()) return
        val rev = httpClient.currentAuthRevision()
        launchSession { epoch ->
            when (val res = httpClient.deleteGuildRole(cleanGuildId, cleanRoleId)) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision()) return@launchSession
                    val result = res.data
                    val selfUid = httpClient.currentSession()?.userId.orEmpty()
                    mutableState.update { st ->
                        val nextMembers = st.guildMembersByGuildId[cleanGuildId]?.let { members ->
                            st.guildMembersByGuildId + (
                                cleanGuildId to members.map { m ->
                                    if (cleanRoleId in m.roleIds) m.copy(roleIds = m.roleIds.filterNot { it == cleanRoleId })
                                    else m
                                }
                            )
                        } ?: st.guildMembersByGuildId
                        st.copy(
                            guildMembersByGuildId = nextMembers,
                            guilds = st.guilds.map { g ->
                                if (g.guildId != cleanGuildId) g
                                else {
                                    val nextRoles = if (result.roles.isNotEmpty()) {
                                        result.roles
                                    } else {
                                        g.roles.filterNot { it.roleId == cleanRoleId }
                                    }
                                    val removedSelfRole = cleanRoleId in g.myRoleIds
                                    val nextMyRoles = g.myRoleIds.filterNot { it == cleanRoleId }
                                    val nextPerms = if (g.ownerUserId != selfUid) {
                                        var recomputed = 0L
                                        var matchedRoleBasis = false
                                        for (r in nextRoles) {
                                            if (r.key == "member" || r.roleId in nextMyRoles) {
                                                recomputed = recomputed or r.permissions
                                                matchedRoleBasis = true
                                            }
                                        }
                                        if (matchedRoleBasis || removedSelfRole) recomputed else g.myPermissions
                                    } else g.myPermissions
                                    g.copy(
                                        roles = nextRoles,
                                        myRoleIds = nextMyRoles,
                                        myPermissions = nextPerms,
                                    )
                                }
                            },
                        )
                    }
                    onSuccess(result)
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision()) return@launchSession
                    mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
                }
            }
        }
    }

    suspend fun listGuildBans(
        guildId: String,
        keyword: String = "",
    ): ApiResult<List<GuildBanUi>> {
        val cleanGuildId = guildId.trim()
        if (cleanGuildId.isEmpty()) return ApiResult.Success(emptyList())
        val epoch = sessionEpoch
        val rev = httpClient.currentAuthRevision()
        val res = httpClient.listGuildBans(cleanGuildId, keyword)
        if (epoch == sessionEpoch && rev == httpClient.currentAuthRevision() && res is ApiResult.Failure) {
            mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
        }
        return res
    }

    fun banGuildMember(
        guildId: String,
        targetUserId: String,
        reason: String = "",
        onSuccess: (GuildBanUi) -> Unit = {},
    ) {
        val cleanGuildId = guildId.trim()
        val cleanTargetId = targetUserId.trim()
        if (cleanGuildId.isEmpty() || cleanTargetId.isEmpty()) return
        val rev = httpClient.currentAuthRevision()
        launchSession { epoch ->
            when (val res = httpClient.banGuildMember(cleanGuildId, cleanTargetId, reason)) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision()) return@launchSession
                    val ban = res.data
                    val evictedUid = ban.userId.ifBlank { cleanTargetId }
                    mutableState.update { st ->
                        val nextMembers = st.guildMembersByGuildId[cleanGuildId]?.let { members ->
                            st.guildMembersByGuildId + (cleanGuildId to members.filterNot { it.userId == evictedUid })
                        } ?: st.guildMembersByGuildId
                        st.copy(
                            guildMembersByGuildId = nextMembers,
                            guilds = st.guilds.map { g ->
                                if (g.guildId != cleanGuildId) g
                                else g.copy(voiceStates = g.voiceStates.filterNot { it.userId == evictedUid })
                            },
                        )
                    }
                    onSuccess(ban)
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision()) return@launchSession
                    mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
                }
            }
        }
    }

    fun unbanGuildMember(
        guildId: String,
        targetUserId: String,
        onSuccess: () -> Unit = {},
    ) {
        val cleanGuildId = guildId.trim()
        val cleanTargetId = targetUserId.trim()
        if (cleanGuildId.isEmpty() || cleanTargetId.isEmpty()) return
        val rev = httpClient.currentAuthRevision()
        launchSession { epoch ->
            when (val res = httpClient.unbanGuildMember(cleanGuildId, cleanTargetId)) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision()) return@launchSession
                    onSuccess()
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision()) return@launchSession
                    mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
                }
            }
        }
    }

    suspend fun uploadMedia(
        rawBytes: ByteArray,
        mimeType: String = "image/png",
        width: Int = 0,
        height: Int = 0,
    ): ApiResult<UploadedMediaUi> {
        val epoch = sessionEpoch
        val rev = httpClient.currentAuthRevision()
        val res = httpClient.uploadMedia(
            rawBytes = rawBytes,
            mimeType = mimeType,
            width = width,
            height = height,
        )
        if (epoch == sessionEpoch && rev == httpClient.currentAuthRevision() && res is ApiResult.Failure) {
            mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
        }
        return res
    }

    fun joinGuildByInvite(codeOrGuildId: String, onSuccess: (GuildSnapshotUi) -> Unit = {}) {
        val clean = codeOrGuildId.trim()
        if (clean.isEmpty()) return
        mutableState.update { it.copy(actionBusy = true, bannerMessage = null) }
        launchSession { epoch ->
            when (val res = httpClient.joinGuildByInvite(clean)) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch) return@launchSession
                    val joined = res.data
                    upsertGuildInState(joined, select = true)
                    mutableState.update { it.copy(actionBusy = false) }
                    onSuccess(joined)
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch) return@launchSession
                    mutableState.update {
                        it.copy(actionBusy = false, bannerMessage = res.error.message, bannerIsError = true)
                    }
                }
            }
        }
    }

    fun leaveGuild(guildId: String) {
        if (guildId.isBlank()) return
        if (mutableState.value.connectedGuildId == guildId) {
            disconnectVoice(notifyBackend = true)
        }
        launchSession { epoch ->
            when (val res = httpClient.leaveGuild(guildId)) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch) return@launchSession
                    removeGuildFromState(guildId)
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch) return@launchSession
                    mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
                }
            }
        }
    }

    fun generateInviteCode(guildId: String, channelId: String = "", onCodeReady: (String) -> Unit) {
        launchSession { epoch ->
            when (val res = httpClient.createGuildInvite(guildId, channelId)) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch) return@launchSession
                    onCodeReady(res.data.inviteCode)
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch) return@launchSession
                    mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
                }
            }
        }
    }

    fun createChannel(
        guildId: String,
        kind: String,
        name: String,
        topic: String = "",
        userLimit: Int = 0,
        bitrateKbps: Int = 64,
        password: String = "",
        exposeVoicePresence: Boolean = false,
        parentId: String = "",
        onSuccess: (GuildChannelUi) -> Unit = {},
    ) {
        val cleanName = name.trim()
        if (cleanName.isEmpty()) return
        val rev = httpClient.currentAuthRevision()
        launchSession { epoch ->
            when (val res = httpClient.createGuildChannel(
                guildId = guildId,
                kind = kind,
                name = cleanName,
                parentId = parentId,
                topic = topic,
                userLimit = userLimit,
                bitrateKbps = bitrateKbps,
                password = password,
                exposeVoicePresence = exposeVoicePresence,
            )) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision()) return@launchSession
                    val created = res.data
                    applyChannelUpsert(guildId, created)
                    if (created.isText) {
                        selectTextChannel(guildId, created.channelId)
                    }
                    onSuccess(created)
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision()) return@launchSession
                    mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
                }
            }
        }
    }

    fun updateChannel(
        guildId: String,
        channelId: String,
        name: String? = null,
        topic: String? = null,
        userLimit: Int? = null,
        bitrateKbps: Int? = null,
        position: Int? = null,
        password: String? = null,
        exposeVoicePresence: Boolean? = null,
        onSuccess: (GuildChannelUi) -> Unit = {},
    ) {
        val cleanGuildId = guildId.trim()
        val cleanChannelId = channelId.trim()
        if (cleanGuildId.isEmpty() || cleanChannelId.isEmpty()) return
        val rev = httpClient.currentAuthRevision()
        launchSession { epoch ->
            when (val res = httpClient.updateGuildChannel(
                guildId = cleanGuildId,
                channelId = cleanChannelId,
                name = name,
                topic = topic,
                userLimit = userLimit,
                bitrateKbps = bitrateKbps,
                position = position,
                password = password,
                exposeVoicePresence = exposeVoicePresence,
            )) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision()) return@launchSession
                    applyChannelUpsert(cleanGuildId, res.data)
                    onSuccess(res.data)
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision()) return@launchSession
                    mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
                }
            }
        }
    }

    fun deleteChannel(guildId: String, channelId: String) {
        if (mutableState.value.connectedVoiceChannelId == channelId) {
            disconnectVoice(notifyBackend = true)
        }
        launchSession { epoch ->
            when (val res = httpClient.deleteGuildChannel(guildId, channelId)) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch) return@launchSession
                    applyChannelDeleted(guildId, channelId)
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch) return@launchSession
                    mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
                }
            }
        }
    }

    fun setDndDuration(guildId: String, channelId: String = "", durationMinutes: Int) {
        if (!GuildPolicyNative.isSupportedDndDuration(durationMinutes)) return
        val nowMs = System.currentTimeMillis()
        val optimisticUntil = GuildPolicyNative.computeDndMuteUntilMs(durationMinutes, nowMs)
        updateLocalPrefMuteUntil(guildId, channelId, optimisticUntil)
        launchSession { epoch ->
            when (val res = httpClient.setGuildPref(
                guildId = guildId,
                channelId = channelId,
                muteDurationMinutes = durationMinutes,
            )) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch) return@launchSession
                    updateLocalPrefMuteUntil(guildId, channelId, res.data.muteUntilMs)
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch) return@launchSession
                    mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
                }
            }
        }
    }

    fun setDndPreset(guildId: String, channelId: String = "", option: DndDurationOption) {
        setDndDuration(guildId, channelId, option.durationMinutes)
    }

    fun clearDnd(guildId: String, channelId: String = "") {
        setDndDuration(guildId, channelId, 0)
    }

    fun toggleFollowChannel(guildId: String, channelId: String, followed: Boolean) {
        launchSession { epoch ->
            when (val res = httpClient.setGuildPref(guildId = guildId, channelId = channelId, followed = followed)) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch) return@launchSession
                    directoryChanges?.followed(guildId, channelId, res.data.followed)
                    mutableState.update { st ->
                        st.copy(
                            guilds = st.guilds.map { g ->
                                if (g.guildId != guildId) g
                                else g.copy(
                                    channels = g.channels.map { ch ->
                                        if (ch.channelId == channelId) ch.copy(followed = res.data.followed) else ch
                                    }
                                )
                            }
                        )
                    }
                }
                is ApiResult.Failure -> Unit
            }
        }
    }

    fun updateGuildPrivacy(guildId: String, allowDirectMessages: Boolean? = null, suppressEveryone: Boolean? = null) {
        launchSession { epoch ->
            when (val res = httpClient.setGuildPref(
                guildId = guildId,
                allowDirectMessages = allowDirectMessages,
                suppressEveryone = suppressEveryone,
            )) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch) return@launchSession
                    mutableState.update { st ->
                        st.copy(
                            guilds = st.guilds.map { g ->
                                if (g.guildId != guildId) g
                                else g.copy(
                                    allowDirectMessages = res.data.allowDirectMessages,
                                    suppressEveryone = res.data.suppressEveryone,
                                )
                            }
                        )
                    }
                }
                is ApiResult.Failure -> Unit
            }
        }
    }

    fun markChannelRead(guildId: String, channelId: String) {
        val guild = mutableState.value.guilds.firstOrNull { it.guildId == guildId } ?: return
        val ch = guild.channels.firstOrNull { it.channelId == channelId } ?: return
        val latestSeq = maxOf(
            ch.lastReadSeq, ch.lastMsgSeq,
            mutableState.value.channelMessages[channelId]?.maxOfOrNull { it.seq } ?: 0L,
        )
        directoryChanges?.read(guildId, channelId, latestSeq)
        mutableState.update { st ->
            st.copy(
                guilds = st.guilds.map { g ->
                    if (g.guildId != guildId) g
                    else {
                        val updatedChannels = g.channels.map { c ->
                            if (c.channelId == channelId) c.copy(unreadCount = 0, lastReadSeq = latestSeq) else c
                        }
                        g.copy(
                            channels = updatedChannels,
                            unreadCount = updatedChannels.sumOf { it.unreadCount },
                        )
                    }
                }
            )
        }
        if (latestSeq > ch.lastReadSeq || ch.unreadCount > 0) {
            launchSession { epoch ->
                if (epoch != sessionEpoch) return@launchSession
                httpClient.setGuildPref(guildId = guildId, channelId = channelId, markReadSeq = latestSeq)
            }
        }
    }

    fun markGuildAllRead(guildId: String) {
        val guild = mutableState.value.guilds.firstOrNull { it.guildId == guildId } ?: return
        guild.channels.filter { it.isText && it.unreadCount > 0 }.forEach { ch ->
            markChannelRead(guildId, ch.channelId)
        }
    }

    fun loadGuildMembers(guildId: String) {
        launchSession { epoch ->
            when (val res = httpClient.listGuildMembers(guildId)) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch) return@launchSession
                    mutableState.update {
                        it.copy(guildMembersByGuildId = it.guildMembersByGuildId + (guildId to res.data))
                    }
                }
                is ApiResult.Failure -> Unit
            }
        }
    }

    fun updateMemberRoles(guildId: String, targetUserId: String, roleIds: List<String>) {
        launchSession { epoch ->
            when (val res = httpClient.updateGuildMemberRoles(guildId, targetUserId, roleIds)) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch) return@launchSession
                    loadGuildMembers(guildId)
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch) return@launchSession
                    mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
                }
            }
        }
    }

    fun kickMemberFromVoice(guildId: String, channelId: String, targetUserId: String) {
        launchSession { epoch ->
            when (val res = httpClient.kickVoiceMember(guildId, channelId, targetUserId)) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch) return@launchSession
                    mutableState.update { st ->
                        st.copy(
                            guilds = st.guilds.map { g ->
                                if (g.guildId != guildId) g
                                else g.copy(
                                    voiceStates = g.voiceStates.filterNot {
                                        it.channelId == channelId && it.userId == targetUserId
                                    }
                                )
                            }
                        )
                    }
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch) return@launchSession
                    mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
                }
            }
        }
    }

    fun loadChannelHistory(guildId: String, channelId: String, password: String = "") {
        if (guildId.isBlank() || channelId.isBlank()) return
        launchSession { epoch -> fetchChannelHistory(epoch, guildId, channelId, password) }
    }

    private suspend fun fetchChannelHistory(
        epoch: Long,
        guildId: String,
        channelId: String,
        password: String = "",
        revision: Long = httpClient.currentAuthRevision(),
    ) {
        channelHistory.fetch(channelId, guildId) { request ->
            val res = httpClient.getChannelMessageHistory(guildId, channelId, limit = 60L, password = password)
            if (res !is ApiResult.Success || epoch != sessionEpoch || revision != httpClient.currentAuthRevision() ||
                !request.isCurrent()) return@fetch
            val data = res.data
            if ((data.guildId.isNotEmpty() && data.guildId != guildId) ||
                (data.channelId.isNotEmpty() && data.channelId != channelId) ||
                !data.messages.belongsTo(guildId, channelId)) return@fetch
            val selfUid = httpClient.currentSession()?.userId.orEmpty()
            val page = data.messages.map { GuildJsonParsers.normalizeChannelMessageForViewer(it, selfUid) }
            mutableState.update { st ->
                val merged = request.project(st.channelMessages[channelId].orEmpty(), page, data.hasMore)
                    ?: return@update st
                st.copy(channelMessages = putBoundedMessages(
                    st.channelMessages, channelId, merged, activeChannelCacheKeys(st),
                ))
            }
        }
    }

    fun sendChannelTextMessage(
        guildId: String,
        channelId: String,
        content: String,
        mentions: List<String> = emptyList(),
        kind: String = "text",
        imageUrl: String = "",
        imageWidth: Int = 0,
        imageHeight: Int = 0,
        password: String = "",
    ) {
        val clean = content.trim()
        val cleanImageUrl = imageUrl.trim()
        val cleanKind = kind.trim().ifBlank { "text" }
        val effectiveKind = if (cleanImageUrl.isNotEmpty() && cleanKind == "text") "image" else cleanKind
        if ((clean.isEmpty() && cleanImageUrl.isEmpty()) || guildId.isBlank() || channelId.isBlank()) return
        val replyId = mutableState.value.replyDraft?.messageId.orEmpty()
        mutableState.update { it.copy(replyDraft = null) }
        launchSession { epoch ->
            when (val res = httpClient.sendChannelMessage(
                guildId = guildId,
                channelId = channelId,
                content = clean,
                kind = effectiveKind,
                replyToId = replyId,
                mentions = mentions,
                imageUrl = cleanImageUrl,
                imageWidth = imageWidth,
                imageHeight = imageHeight,
                password = password,
            )) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch) return@launchSession
                    appendOrReplaceChannelMessage(res.data)
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch) return@launchSession
                    mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
                }
            }
        }
    }

    fun sendVoiceInviteToChannel(guildId: String, targetTextChannelId: String, voiceChannelId: String, voiceChannelName: String) {
        if (guildId.isBlank() || targetTextChannelId.isBlank() || voiceChannelId.isBlank()) return
        val text = AppStrings.get(S.ch_voice_invite_channel_msg, voiceChannelName)
        launchSession { epoch ->
            when (val res = httpClient.sendChannelMessage(
                guildId = guildId,
                channelId = targetTextChannelId,
                content = text,
                kind = "voice_invite",
                inviteChannelId = voiceChannelId,
            )) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch) return@launchSession
                    appendOrReplaceChannelMessage(res.data)
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch) return@launchSession
                    mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
                }
            }
        }
    }

    fun toggleMessageReaction(
        guildId: String,
        channelId: String,
        message: ChannelMessageUi,
        emoji: String,
        password: String = "",
    ) {
        val selfUid = httpClient.currentSession()?.userId.orEmpty()
        val latestMsg = mutableState.value.channelMessages[channelId]
            ?.firstOrNull { it.messageId == message.messageId }
            ?: message
        val alreadyMe = latestMsg.reactions.any { r ->
            r.emoji == emoji && (r.me || (selfUid.isNotBlank() && r.userIds.contains(selfUid)))
        }
        launchSession { epoch ->
            when (val res = httpClient.reactChannelMessage(guildId, channelId, latestMsg.messageId, emoji, add = !alreadyMe, password = password)) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch) return@launchSession
                    appendOrReplaceChannelMessage(res.data)
                }
                is ApiResult.Failure -> Unit
            }
        }
    }

    fun togglePinMessage(guildId: String, channelId: String, message: ChannelMessageUi) {
        launchSession { epoch ->
            when (val res = httpClient.pinChannelMessage(guildId, channelId, message.messageId, pinned = !message.pinned)) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch) return@launchSession
                    appendOrReplaceChannelMessage(res.data)
                    if (mutableState.value.pinnedDrawerOpen) fetchPins(epoch, guildId, channelId)
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch) return@launchSession
                    mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
                }
            }
        }
    }

    fun deleteChannelMessage(guildId: String, channelId: String, messageId: String) {
        launchSession { epoch ->
            when (val res = httpClient.deleteChannelMessage(guildId, channelId, messageId)) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch) return@launchSession
                    removeChannelMessageFromState(channelId, messageId)
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch) return@launchSession
                    mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
                }
            }
        }
    }

    // ---- 1v1 Direct Messages ----

    fun openDirectMessageWithPeer(peerUserId: String) {
        val cleanPeer = peerUserId.trim()
        if (cleanPeer.isEmpty()) return
        val existing = mutableState.value.dmThreads.firstOrNull { it.peerUserId == cleanPeer }
        if (existing != null) {
            selectDmThread(existing.threadId, existing.peerUserId, existing.lastSeq)
            return
        }
        val open = dmOpenRevision.incrementAndGet()
        val revision = httpClient.currentAuthRevision()
        launchSession { epoch ->
            fun current() = epoch == sessionEpoch && open == dmOpenRevision.get() &&
                revision == httpClient.currentAuthRevision()
            if (!current()) return@launchSession
            when (val res = httpClient.openDmThread(peerUserId = cleanPeer)) {
                is ApiResult.Success -> {
                    if (!current()) return@launchSession
                    val rawThread = res.data
                    directoryChanges?.threads?.add(rawThread.threadId)
                    val hasUnreadHistory = rawThread.unreadCount > 0 && rawThread.lastSeq > 0L
                    val thread = if (hasUnreadHistory) {
                        rawThread.copy(
                            unreadCount = 0,
                            lastReadSeq = maxOf(rawThread.lastReadSeq, rawThread.lastSeq),
                        )
                    } else {
                        rawThread
                    }
                    directoryChanges?.threadRead(thread.threadId, thread.lastReadSeq)
                    retireOverlays()
                    mutableState.update { st ->
                        if (!current()) return@update st
                        val merged = (listOf(thread) + st.dmThreads.filterNot { it.threadId == thread.threadId })
                            .sortedByDescending { it.lastMsgAtMs }
                        st.copy(
                            navTarget = ChannelNavTarget.FriendsAndDm,
                            friendsPaneMode = FriendsMainPaneMode.DirectMessage(thread.threadId),
                            dmThreads = merged,
                            dmMessagesByThreadId = touchBoundedMessages(st.dmMessagesByThreadId, thread.threadId),
                            replyDraft = null,
                            compactShowStagePane = true,
                        )
                    }
                    if (hasUnreadHistory) {
                        httpClient.openDmThread(peerUserId = cleanPeer, markReadSeq = rawThread.lastSeq)
                        if (!current()) return@launchSession
                    }
                    loadDmHistory(thread.threadId)
                }
                is ApiResult.Failure -> {
                    if (!current()) return@launchSession
                    mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
                }
            }
        }
    }

    fun selectDmThread(threadId: String, peerUserId: String = "", markReadSeq: Long = 0L) {
        if (threadId.isBlank()) return
        dmOpenRevision.incrementAndGet()
        retireOverlays()
        directoryChanges?.threadRead(threadId, markReadSeq)
        mutableState.update { st ->
            st.copy(
                navTarget = ChannelNavTarget.FriendsAndDm,
                friendsPaneMode = FriendsMainPaneMode.DirectMessage(threadId),
                dmThreads = st.dmThreads.map { t ->
                    if (t.threadId == threadId) {
                        t.copy(unreadCount = 0, lastReadSeq = maxOf(t.lastReadSeq, markReadSeq))
                    } else t
                },
                dmMessagesByThreadId = touchBoundedMessages(st.dmMessagesByThreadId, threadId),
                replyDraft = null,
                compactShowStagePane = true,
            )
        }
        loadDmHistory(threadId)
        val resolvedPeer = peerUserId.ifBlank {
            mutableState.value.dmThreads.firstOrNull { it.threadId == threadId }?.peerUserId.orEmpty()
        }
        if (resolvedPeer.isNotBlank() && markReadSeq > 0L) {
            launchSession { epoch ->
                if (epoch != sessionEpoch) return@launchSession
                httpClient.openDmThread(peerUserId = resolvedPeer, markReadSeq = markReadSeq)
            }
        }
    }

    private fun loadDmHistory(threadId: String) {
        launchSession { epoch ->
            val revision = httpClient.currentAuthRevision()
            dmHistory.fetch(threadId) { request ->
                val owner = mutableState.value
                if (threadId !in activeDmCacheKeys(owner) && owner.dmThreads.none { it.threadId == threadId }) return@fetch
                val res = httpClient.getDmHistory(threadId, limit = 60L)
                if (res !is ApiResult.Success || epoch != sessionEpoch || revision != httpClient.currentAuthRevision() ||
                    !request.isCurrent()) return@fetch
                val data = res.data
                if ((data.threadId.isNotEmpty() && data.threadId != threadId) ||
                    data.messages.any { it.threadId.isNotEmpty() && it.threadId != threadId }) return@fetch
                val selfUid = httpClient.currentSession()?.userId.orEmpty()
                val page = data.messages.map { GuildJsonParsers.normalizeDmMessageForViewer(it, selfUid) }
                mutableState.update { st ->
                    val merged = request.project(st.dmMessagesByThreadId[threadId].orEmpty(), page, data.hasMore)
                        ?: return@update st
                    st.copy(dmMessagesByThreadId = putBoundedMessages(
                        st.dmMessagesByThreadId, threadId, merged, activeDmCacheKeys(st),
                    ))
                }
            }
        }
    }

    fun sendDmText(threadId: String, peerUserId: String, content: String) {
        val clean = content.trim()
        if (clean.isEmpty() || peerUserId.isBlank()) return
        val replyId = mutableState.value.replyDraft?.messageId.orEmpty()
        mutableState.update { it.copy(replyDraft = null) }
        launchSession { epoch ->
            when (val res = httpClient.sendDmMessage(
                peerUserId = peerUserId,
                threadId = threadId,
                content = clean,
                kind = "text",
                replyToId = replyId,
            )) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch) return@launchSession
                    applyDmSendResult(res.data.thread, res.data.message)
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch) return@launchSession
                    mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
                }
            }
        }
    }

    fun sendVoiceInviteDm(peerUserId: String) {
        val cur = mutableState.value
        if (!cur.isVoiceConnected || peerUserId.isBlank()) return
        val guild = cur.guilds.firstOrNull { it.guildId == cur.connectedGuildId }
        val text = AppStrings.get(S.ch_voice_invite_dm_msg, cur.connectedVoiceChannelName)
        launchSession { epoch ->
            when (val res = httpClient.sendDmMessage(
                peerUserId = peerUserId,
                content = text,
                kind = "voice_invite",
                inviteGuildId = cur.connectedGuildId,
                inviteChannelId = cur.connectedVoiceChannelId,
                inviteChannelName = "${guild?.name.orEmpty()} · ${cur.connectedVoiceChannelName}".trim(' ', '·'),
            )) {
                is ApiResult.Success -> {
                    if (epoch != sessionEpoch) return@launchSession
                    applyDmSendResult(res.data.thread, res.data.message)
                    mutableState.update {
                        it.copy(
                            bannerMessage = AppStrings.get(S.ch_voice_invite_dm_sent),
                            bannerIsError = false,
                        )
                    }
                }
                is ApiResult.Failure -> {
                    if (epoch != sessionEpoch) return@launchSession
                    mutableState.update { it.copy(bannerMessage = res.error.message, bannerIsError = true) }
                }
            }
        }
    }

    // ---- WebSocket Real-time Event Stream Ingestion ----

    fun onUserStreamEvent(event: UserStreamEvent) {
        when (event) {
            is UserStreamEvent.Hello -> {
                if (event.syncResetRequired) {
                    refreshBootstrap()
                } else {
                    val ids = mutableState.value.guilds.map { it.guildId }
                    if (ids.isNotEmpty()) eventStream.sendGuildWatch(ids)
                    if (hasCompletedInitialBootstrap && !bootstrapInFlight) {
                        reconcileAfterReconnect()
                    }
                }
            }
            is UserStreamEvent.GuildJoined -> {
                val snap = event.event.guild
                if (snap != null) {
                    upsertGuildInState(snap, select = mutableState.value.guilds.isEmpty())
                } else {
                    refreshBootstrap()
                }
            }
            is UserStreamEvent.GuildLeft -> {
                val gid = event.event.guildId
                val selfUid = httpClient.currentSession()?.userId.orEmpty()
                if (event.event.userId.isEmpty() || event.event.userId == selfUid) {
                    if (mutableState.value.connectedGuildId == gid) {
                        disconnectVoice(notifyBackend = false)
                    }
                    removeGuildFromState(gid)
                } else {
                    loadGuildMembers(gid)
                }
            }
            is UserStreamEvent.GuildStructureUpdated -> {
                val ev = event.event
                when (ev.action) {
                    "channel_deleted" -> applyChannelDeleted(ev.guildId, ev.channelId)
                    else -> {
                        val ch = ev.channel
                        if (ch != null) {
                            applyChannelUpsert(ev.guildId, ch)
                        } else {
                            refreshBootstrap()
                        }
                    }
                }
            }
            is UserStreamEvent.GuildMemberRoleUpdated -> {
                val ev = event.event
                val selfUid = httpClient.currentSession()?.userId.orEmpty()
                if (ev.targetUserId == selfUid) {
                    mutableState.update { st ->
                        st.copy(
                            guilds = st.guilds.map { g ->
                                if (g.guildId != ev.guildId) g
                                else g.copy(myRoleIds = ev.roleIds, myPermissions = ev.permissions)
                            }
                        )
                    }
                }
                loadGuildMembers(ev.guildId)
            }
            is UserStreamEvent.GuildVoiceStateUpdated -> {
                applyVoiceStateEvent(event.event.voiceState, event.event.left)
            }
            is UserStreamEvent.ChannelMessageCreated -> {
                appendOrReplaceChannelMessage(event.message, incrementUnreadIfBackground = true)
            }
            is UserStreamEvent.ChannelMessageUpdated -> {
                appendOrReplaceChannelMessage(event.message, incrementUnreadIfBackground = false)
            }
            is UserStreamEvent.ChannelMessageDeleted -> {
                removeChannelMessageFromState(event.event.channelId, event.event.messageId)
            }
            is UserStreamEvent.DmMessageCreated -> {
                val thread = event.event.thread
                val selfUid = httpClient.currentSession()?.userId.orEmpty()
                val msg = GuildJsonParsers.normalizeDmMessageForViewer(event.event.message, selfUid)
                if (thread != null) {
                    applyDmSendResult(thread, msg, fromRemoteStream = true)
                } else {
                    dmHistory.changed(msg.threadId, msg.messageId)
                    var activePeerToMarkRead = ""
                    mutableState.update { st ->
                        activePeerToMarkRead = ""
                        val activelyViewing = st.navTarget is ChannelNavTarget.FriendsAndDm &&
                            (st.friendsPaneMode as? FriendsMainPaneMode.DirectMessage)?.threadId == msg.threadId
                        if (activelyViewing && msg.senderUserId != selfUid && msg.seq > 0L) {
                            activePeerToMarkRead = st.dmThreads.firstOrNull { it.threadId == msg.threadId }
                                ?.peerUserId.orEmpty()
                        }
                        val existing = st.dmMessagesByThreadId[msg.threadId].orEmpty()
                        val merged = (existing.filterNot { it.messageId == msg.messageId } + msg).sortedBy { it.seq }
                        st.copy(
                            dmMessagesByThreadId = putBoundedMessages(
                                currentMap = st.dmMessagesByThreadId,
                                key = msg.threadId,
                                messages = merged,
                                activeKeys = activeDmCacheKeys(st),
                            )
                        )
                    }
                    if (activePeerToMarkRead.isNotBlank()) {
                        launchSession { epoch ->
                            if (epoch != sessionEpoch) return@launchSession
                            httpClient.openDmThread(peerUserId = activePeerToMarkRead, markReadSeq = msg.seq)
                        }
                    }
                }
            }
            else -> Unit
        }
    }

    // ---- WebSocket Short-Disconnect Reconcile ----

    internal fun reconcileAfterReconnect() {
        if (httpClient.currentSession() == null || bootstrapInFlight) return
        val state = mutableState.value
        if (state.guilds.isEmpty() || activeDmCacheKeys(state).isNotEmpty()) {
            refreshBootstrap()
            return
        }
        if (reconnectReconcileJob?.isActive == true) {
            pendingReconnectReconcile = true
            return
        }
        pendingReconnectReconcile = false
        val rev = httpClient.currentAuthRevision()
        val reconcileGen = reconnectReconcileGenerationCounter.incrementAndGet()
        val changes = MessageDirectoryChanges()
        directoryChanges = changes
        reconnectReconcileJob = launchSession { epoch ->
            try {
                val guildsRes = httpClient.listJoinedGuilds()
                if (epoch != sessionEpoch || rev != httpClient.currentAuthRevision() ||
                    reconcileGen != reconnectReconcileGenerationCounter.get()) return@launchSession
                if (guildsRes is ApiResult.Success) {
                    val guilds = changes.mergeGuilds(guildsRes.data, mutableState.value.guilds)
                    // Reconciliation discards inactive caches and re-requests the active page.
                    // Retire all earlier fetches before publishing the replacement directory.
                    channelHistory.clear()
                    retireOverlays()
                    eventStream.sendGuildWatch(guilds.map { it.guildId })
                    var activeTarget: Pair<String, String>? = null
                    mutableState.update { cur ->
                        activeTarget = null
                        val updated = applyJoinedGuilds(cur, guilds)
                        val resolvedTarget = resolveActivelyViewedChannel(updated)
                        activeTarget = resolvedTarget
                        val keepChannelId = resolvedTarget?.second
                        val prunedMessages = if (keepChannelId != null) {
                            cur.channelMessages.filterKeys { it == keepChannelId }
                        } else {
                            emptyMap()
                        }
                        updated.copy(
                            channelMessages = prunedMessages,
                            pinnedMessagesByChannelId = emptyMap(),
                            pinnedDrawerOpen = false,
                            channelSearchOpen = false,
                            channelSearchKeyword = "",
                            channelSearchResults = emptyList(),
                        )
                    }

                    val target = activeTarget
                    if (target != null) {
                        val (activeGuildId, activeChannelId) = target
                        fetchChannelHistory(epoch, activeGuildId, activeChannelId, revision = rev)
                    }
                }
            } finally {
                if (directoryChanges === changes) directoryChanges = null
                val shouldFollowUp = if (reconcileGen == reconnectReconcileGenerationCounter.get()) {
                    reconnectReconcileJob = null
                    val pending = pendingReconnectReconcile
                    pendingReconnectReconcile = false
                    pending
                } else {
                    false
                }
                if (shouldFollowUp &&
                    epoch == sessionEpoch &&
                    rev == httpClient.currentAuthRevision() &&
                    !bootstrapInFlight &&
                    mutableState.value.guilds.isNotEmpty()
                ) {
                    reconcileAfterReconnect()
                }
            }
        }
    }

    private fun applyJoinedGuilds(
        cur: ChannelWorkspaceUiState,
        guilds: List<GuildSnapshotUi>,
    ): ChannelWorkspaceUiState {
        val validGuildIds = guilds.mapTo(HashSet()) { it.guildId }
        val nextStageMap = LinkedHashMap(cur.guildStageByGuildId)
        val nextLastText = LinkedHashMap(cur.lastTextChannelByGuildId)
        nextStageMap.keys.retainAll(validGuildIds)
        nextLastText.keys.retainAll(validGuildIds)
        for (g in guilds) {
            val firstText = g.channels.firstOrNull { it.isText }?.channelId.orEmpty()
            val curLastText = nextLastText[g.guildId]
            if (firstText.isNotEmpty() && (curLastText == null || g.channels.none { it.channelId == curLastText && it.isText })) {
                nextLastText[g.guildId] = firstText
            } else if (firstText.isEmpty()) {
                nextLastText.remove(g.guildId)
            }
            val curStage = nextStageMap[g.guildId]
            val stageValid = when (curStage) {
                is GuildMainStageMode.TextChannel -> g.channels.any { it.channelId == curStage.channelId && it.isText }
                is GuildMainStageMode.VoiceStage -> g.channels.any { it.channelId == curStage.channelId && it.isVoice }
                null -> false
            }
            if (!stageValid) {
                if (firstText.isNotEmpty()) {
                    nextStageMap[g.guildId] = GuildMainStageMode.TextChannel(firstText)
                } else {
                    nextStageMap.remove(g.guildId)
                }
            }
        }
        val validNav = when (val nav = cur.navTarget) {
            ChannelNavTarget.FriendsAndDm -> nav
            is ChannelNavTarget.Guild ->
                if (guilds.any { it.guildId == nav.guildId }) nav
                else guilds.firstOrNull()?.let { ChannelNavTarget.Guild(it.guildId) }
                    ?: ChannelNavTarget.FriendsAndDm
        }
        return cur.copy(
            guilds = guilds,
            navTarget = validNav,
            guildStageByGuildId = nextStageMap,
            lastTextChannelByGuildId = nextLastText,
            guildMembersByGuildId = cur.guildMembersByGuildId.filterKeys { it in validGuildIds },
        )
    }

    private fun resolveActivelyViewedChannel(st: ChannelWorkspaceUiState): Pair<String, String>? {
        val activeGuild = st.activeGuild ?: return null
        return when (val stage = st.activeGuildStage(activeGuild)) {
            is GuildMainStageMode.TextChannel -> {
                stage.channelId.takeIf { id ->
                    id.isNotEmpty() && activeGuild.channels.any { it.channelId == id }
                }?.let { activeGuild.guildId to it }
            }
            is GuildMainStageMode.VoiceStage -> {
                if (st.voiceSideChatOpen) {
                    stage.channelId.takeIf { id ->
                        id.isNotEmpty() && activeGuild.channels.any { it.channelId == id }
                    }?.let { activeGuild.guildId to it }
                } else {
                    null
                }
            }
        }
    }

    private fun mergeUpdatedGuildSnapshot(
        existing: GuildSnapshotUi,
        updated: GuildSnapshotUi,
        explicitIconText: String? = null,
        explicitDescription: String? = null,
        explicitIconUrl: String? = null,
        explicitInviteOnly: Boolean? = null,
    ): GuildSnapshotUi {
        val hasFullStructure = updated.channels.isNotEmpty()
        return existing.copy(
            name = updated.name.ifBlank { existing.name },
            iconText = if (hasFullStructure || explicitIconText != null || updated.iconText.isNotEmpty()) {
                updated.iconText
            } else existing.iconText,
            iconColor = updated.iconColor.ifBlank { existing.iconColor },
            ownerUserId = updated.ownerUserId.ifBlank { existing.ownerUserId },
            templateKey = updated.templateKey.ifBlank { existing.templateKey },
            regionTag = updated.regionTag.ifBlank { existing.regionTag },
            inviteCode = updated.inviteCode.ifBlank { existing.inviteCode },
            muteUntilMs = if (updated.muteUntilMs != 0L) updated.muteUntilMs else existing.muteUntilMs,
            allowDirectMessages = if (hasFullStructure) updated.allowDirectMessages else existing.allowDirectMessages,
            suppressEveryone = if (hasFullStructure) updated.suppressEveryone else existing.suppressEveryone,
            unreadCount = if (hasFullStructure) updated.unreadCount else existing.unreadCount,
            roles = if (updated.roles.isNotEmpty()) updated.roles else existing.roles,
            myRoleIds = if (updated.myRoleIds.isNotEmpty()) updated.myRoleIds else existing.myRoleIds,
            myPermissions = if (updated.myPermissions != 0L) updated.myPermissions else existing.myPermissions,
            channels = if (hasFullStructure) updated.channels else existing.channels,
            voiceStates = if (hasFullStructure) updated.voiceStates else existing.voiceStates,
            description = if (hasFullStructure || explicitDescription != null || updated.description.isNotEmpty()) {
                updated.description
            } else existing.description,
            iconUrl = if (hasFullStructure || explicitIconUrl != null || updated.iconUrl.isNotEmpty()) {
                updated.iconUrl
            } else existing.iconUrl,
            inviteOnly = if (hasFullStructure || explicitInviteOnly != null || updated.inviteOnly) {
                updated.inviteOnly
            } else existing.inviteOnly,
        )
    }

    // ---- Internal State Reducers & Bounded LRU Cache Helpers ----

    private fun activeChannelCacheKeys(st: ChannelWorkspaceUiState): Set<String> = buildSet {
        if (st.connectedVoiceChannelId.isNotEmpty()) add(st.connectedVoiceChannelId)
        val activeGuild = st.activeGuild ?: return@buildSet
        when (val stage = st.activeGuildStage(activeGuild)) {
            is GuildMainStageMode.TextChannel -> if (stage.channelId.isNotEmpty()) add(stage.channelId)
            is GuildMainStageMode.VoiceStage -> if (stage.channelId.isNotEmpty()) add(stage.channelId)
        }
    }

    private fun activeDmCacheKeys(st: ChannelWorkspaceUiState): Set<String> = buildSet {
        if (st.navTarget is ChannelNavTarget.FriendsAndDm) {
            val activeTid = (st.friendsPaneMode as? FriendsMainPaneMode.DirectMessage)?.threadId.orEmpty()
            if (activeTid.isNotEmpty()) add(activeTid)
        }
    }

    private fun <T> touchBoundedMessages(
        currentMap: Map<String, List<T>>,
        key: String,
    ): Map<String, List<T>> {
        if (key.isEmpty()) return currentMap
        val existing = currentMap[key] ?: return currentMap
        val next = LinkedHashMap<String, List<T>>(currentMap.size)
        for ((k, v) in currentMap) {
            if (k != key) next[k] = v
        }
        next[key] = existing
        return next
    }

    private fun <T> putBoundedMessages(
        currentMap: Map<String, List<T>>,
        key: String,
        messages: List<T>,
        activeKeys: Set<String>,
    ): Map<String, List<T>> {
        if (key.isEmpty()) return currentMap
        val trimmed = if (messages.size > MAX_MESSAGES_PER_CONVERSATION) {
            messages.takeLast(MAX_MESSAGES_PER_CONVERSATION)
        } else {
            messages
        }
        val next = LinkedHashMap<String, List<T>>(currentMap.size + 1)
        for ((k, v) in currentMap) {
            if (k != key) next[k] = v
        }
        next[key] = trimmed
        var inactiveCount = next.keys.count { it !in activeKeys }
        if (inactiveCount > MAX_INACTIVE_CACHED_CONVERSATIONS) {
            val iter = next.entries.iterator()
            while (iter.hasNext() && inactiveCount > MAX_INACTIVE_CACHED_CONVERSATIONS) {
                val entry = iter.next()
                if (entry.key !in activeKeys) {
                    iter.remove()
                    inactiveCount--
                }
            }
        }
        return next
    }

    private fun upsertGuildInState(snapshot: GuildSnapshotUi, select: Boolean) {
        directoryChanges?.guilds?.add(snapshot.guildId)
        mutableState.update { cur ->
            val exists = cur.guilds.any { it.guildId == snapshot.guildId }
            val nextGuilds = if (exists) {
                cur.guilds.map { if (it.guildId == snapshot.guildId) snapshot else it }
            } else {
                cur.guilds + snapshot
            }
            val firstText = snapshot.channels.firstOrNull { it.isText }?.channelId.orEmpty()
            val nextStageMap = if (snapshot.guildId !in cur.guildStageByGuildId && firstText.isNotEmpty()) {
                cur.guildStageByGuildId + (snapshot.guildId to GuildMainStageMode.TextChannel(firstText))
            } else cur.guildStageByGuildId
            val nextLastText = if (snapshot.guildId !in cur.lastTextChannelByGuildId && firstText.isNotEmpty()) {
                cur.lastTextChannelByGuildId + (snapshot.guildId to firstText)
            } else cur.lastTextChannelByGuildId
            cur.copy(
                guilds = nextGuilds,
                navTarget = if (select) ChannelNavTarget.Guild(snapshot.guildId) else cur.navTarget,
                guildStageByGuildId = nextStageMap,
                lastTextChannelByGuildId = nextLastText,
            )
        }
        eventStream.sendGuildWatch(mutableState.value.guilds.map { it.guildId })
        if (select) {
            val session = httpClient.currentSession()
            if (session != null) ensureGuildDataLoaded(snapshot, session.userId)
        }
    }

    private fun ChannelWorkspaceUiState.closeChannelOverlays() = copy(
        channelSearchOpen = false,
        channelSearchKeyword = "",
        channelSearchResults = emptyList(),
        pinnedDrawerOpen = false,
        replyDraft = null,
    )

    private fun removeGuildFromState(guildId: String) {
        directoryChanges?.guilds?.add(guildId)
        channelHistory.retireGuild(guildId)
        pinQueries.retireGuild(guildId)
        searchQueries.retireGuild(guildId)
        mutableState.update { cur ->
            val removed = cur.guilds.firstOrNull { it.guildId == guildId }
                ?.channels?.mapTo(HashSet()) { it.channelId }.orEmpty()
            val remaining = cur.guilds.filterNot { it.guildId == guildId }
            val nextNav = if ((cur.navTarget as? ChannelNavTarget.Guild)?.guildId == guildId) {
                remaining.firstOrNull()?.let { ChannelNavTarget.Guild(it.guildId) }
                    ?: ChannelNavTarget.FriendsAndDm
            } else cur.navTarget
            cur.copy(
                guilds = remaining,
                channelMessages = cur.channelMessages - removed,
                pinnedMessagesByChannelId = cur.pinnedMessagesByChannelId - removed,
                navTarget = nextNav,
                guildStageByGuildId = cur.guildStageByGuildId - guildId,
                lastTextChannelByGuildId = cur.lastTextChannelByGuildId - guildId,
                guildMembersByGuildId = cur.guildMembersByGuildId - guildId,
            ).let { if (nextNav != cur.navTarget) it.closeChannelOverlays() else it }
        }
        eventStream.sendGuildWatch(mutableState.value.guilds.map { it.guildId })
    }

    private fun applyChannelUpsert(guildId: String, channel: GuildChannelUi) {
        directoryChanges?.channel(guildId, channel.channelId, channel)
        mutableState.update { cur ->
            cur.copy(
                guilds = cur.guilds.map { g ->
                    if (g.guildId != guildId) g
                    else {
                        val exists = g.channels.any { it.channelId == channel.channelId }
                        val merged = if (exists) {
                            g.channels.map { existing ->
                                if (existing.channelId == channel.channelId) {
                                    channel.withPriorActivity(existing).copy(
                                        unreadCount = existing.unreadCount,
                                        muteUntilMs = existing.muteUntilMs,
                                        followed = existing.followed,
                                        collapsed = existing.collapsed,
                                        lastReadSeq = existing.lastReadSeq,
                                    )
                                } else existing
                            }
                        } else {
                            g.channels + channel
                        }
                        g.copy(channels = merged.sortedBy { it.position })
                    }
                }
            )
        }
    }

    private fun applyChannelDeleted(guildId: String, channelId: String) {
        directoryChanges?.channel(guildId, channelId)
        channelHistory.retire(channelId)
        pinQueries.retire(channelId)
        searchQueries.retire(channelId)
        if (mutableState.value.connectedVoiceChannelId == channelId) {
            disconnectVoice(notifyBackend = false)
        }
        mutableState.update { cur ->
            val nextGuilds = cur.guilds.map { g ->
                if (g.guildId != guildId) g
                else g.copy(
                    channels = g.channels.filterNot { it.channelId == channelId },
                    voiceStates = g.voiceStates.filterNot { it.channelId == channelId },
                )
            }
            val guild = nextGuilds.firstOrNull { it.guildId == guildId }
            val fallbackText = guild?.channels?.firstOrNull { it.isText }?.channelId.orEmpty()
            val curStage = cur.guildStageByGuildId[guildId]
            val stageInvalid = (curStage is GuildMainStageMode.TextChannel && curStage.channelId == channelId) ||
                (curStage is GuildMainStageMode.VoiceStage && curStage.channelId == channelId)
            cur.copy(
                guilds = nextGuilds,
                channelMessages = cur.channelMessages - channelId,
                pinnedMessagesByChannelId = cur.pinnedMessagesByChannelId - channelId,
                guildStageByGuildId = when {
                    !stageInvalid -> cur.guildStageByGuildId
                    fallbackText.isNotEmpty() -> cur.guildStageByGuildId + (guildId to GuildMainStageMode.TextChannel(fallbackText))
                    else -> cur.guildStageByGuildId - guildId
                },
                lastTextChannelByGuildId = if (cur.lastTextChannelByGuildId[guildId] == channelId)
                    cur.lastTextChannelByGuildId - guildId else cur.lastTextChannelByGuildId,
            ).let { if (resolveActivelyViewedChannel(cur) == (guildId to channelId)) it.closeChannelOverlays() else it }
        }
    }

    private fun updateLocalPrefMuteUntil(guildId: String, channelId: String, muteUntilMs: Long) {
        if (channelId.isNotEmpty()) directoryChanges?.muted(guildId, channelId, muteUntilMs)
        mutableState.update { st ->
            st.copy(
                guilds = st.guilds.map { g ->
                    if (g.guildId != guildId) g
                    else if (channelId.isBlank()) {
                        g.copy(muteUntilMs = muteUntilMs)
                    } else {
                        g.copy(
                            channels = g.channels.map { ch ->
                                if (ch.channelId == channelId) ch.copy(muteUntilMs = muteUntilMs) else ch
                            }
                        )
                    }
                }
            )
        }
    }

    private fun applyVoiceStateEvent(state: VoiceMemberStateUi, left: Boolean) {
        if (state.guildId.isBlank() || state.channelId.isBlank() || state.userId.isBlank()) return
        val selfUid = httpClient.currentSession()?.userId.orEmpty()
        val cur = mutableState.value
        val self = state.userId == selfUid
        val activeSelf = self && cur.voiceSessionKey != null && cur.connectedGuildId == state.guildId
        val admission = joiningVoiceTarget
        if (!self && left && state.joinedAtMs > 0L && admission != null && admission.target.first == state.guildId) {
            admission.recordDeparture(state.userId, state.joinedAtMs)
        }
        if (self && admission != null && admission.target == (state.guildId to state.channelId)) {
            if (left && state.joinedAtMs > 0L) admission.removedJoins.add(state.joinedAtMs)
            return
        }
        if (activeSelf && cur.connectedVoiceChannelId != state.channelId) return

        // A channel can be re-entered before its old leave reaches the stream.
        // Bind local membership to the server's admission, even during a roster reload.
        val previous = cur.guilds.firstOrNull { it.guildId == state.guildId }
            ?.voiceStates?.firstOrNull { it.userId == state.userId }
        val joinedAt = if (activeSelf && activeVoiceJoinedAtMs > 0L) activeVoiceJoinedAtMs
            else previous?.joinedAtMs ?: 0L
        if (joinedAt > 0L && (state.joinedAtMs < joinedAt ||
                ((left || activeSelf) && state.joinedAtMs != joinedAt))
        ) return
        if (left && activeSelf) {
            CohavoraLog.i(LOG_TAG, "voiceRemovedRemotely", "channel=${CohavoraLog.ref(state.channelId)}")
            retireVoiceRoom(notifyBackend = false)
            return
        }
        mutableState.update { st ->
            st.copy(
                guilds = st.guilds.map { g ->
                    if (g.guildId != state.guildId) g
                    else {
                        val filtered = g.voiceStates.filterNot {
                            it.userId == state.userId && (!left || it.channelId == state.channelId)
                        }
                        val member = if (state.userId == selfUid && st.voiceSessionKey != null &&
                            st.connectedGuildId == state.guildId && st.connectedVoiceChannelId == state.channelId
                        ) state.copy(selfMuted = st.effectiveMicMuted, selfDeafened = st.voiceAudioState.selfDeafened)
                        else state
                        val nextStates = if (left) filtered else filtered + member
                        g.copy(voiceStates = nextStates)
                    }
                }
            )
        }
    }

    private fun appendOrReplaceChannelMessage(rawMsg: ChannelMessageUi, incrementUnreadIfBackground: Boolean = false) {
        if (rawMsg.messageId.isEmpty() || rawMsg.channelId.isEmpty()) return
        val selfUid = httpClient.currentSession()?.userId.orEmpty()
        val msg = GuildJsonParsers.normalizeChannelMessageForViewer(rawMsg, selfUid)
        channelHistory.changed(msg.channelId, msg.messageId)
        pinQueries.changed(msg.channelId, msg.messageId)
        searchQueries.changed(msg.channelId, msg.messageId)
        val cur = mutableState.value
        val activeGuildId = (cur.navTarget as? ChannelNavTarget.Guild)?.guildId
        val activeStage = cur.activeGuild?.let { cur.activeGuildStage(it) }
        val activelyViewing = activeGuildId == msg.guildId && (
            (activeStage is GuildMainStageMode.TextChannel && activeStage.channelId == msg.channelId) ||
                (activeStage is GuildMainStageMode.VoiceStage && activeStage.channelId == msg.channelId && cur.voiceSideChatOpen)
            )
        val isNewMessage = cur.channelMessages[msg.channelId]?.none { it.messageId == msg.messageId } != false
        val bumpUnread = incrementUnreadIfBackground && isNewMessage &&
            !activelyViewing && msg.senderUserId != selfUid
        directoryChanges?.message(msg, bumpUnread)

        mutableState.update { st ->
            val existing = st.channelMessages[msg.channelId].orEmpty()
            val merged = (existing.filterNot { it.messageId == msg.messageId } + msg)
                .filterNot { it.deleted }
                .sortedBy { it.seq }
            val nextGuilds = st.guilds.map { g ->
                if (g.guildId != msg.guildId) g
                else {
                    val nextChannels = g.channels.map { ch ->
                        if (ch.channelId != msg.channelId) ch
                        else {
                            ch.copy(
                                lastMsgSeq = maxOf(ch.lastMsgSeq, msg.seq),
                                lastMsgPreview = if (msg.seq < ch.lastMsgSeq) ch.lastMsgPreview else msg.directoryPreview(),
                                lastMsgAtMs = maxOf(ch.lastMsgAtMs, msg.createdAtMs),
                                unreadCount = if (activelyViewing) 0 else ch.unreadCount + (if (bumpUnread) 1 else 0),
                            )
                        }
                    }
                    g.copy(
                        channels = nextChannels,
                        unreadCount = nextChannels.sumOf { it.unreadCount },
                    )
                }
            }
            val pins = st.pinnedMessagesByChannelId[msg.channelId]?.let { rows ->
                val retained = rows.filterNot { it.messageId == msg.messageId }
                if (!msg.deleted && msg.pinned) (retained + msg).sortedBy { it.seq } else retained
            }
            st.copy(
                channelSearchResults = st.channelSearchResults.filterNot {
                    it.channelId == msg.channelId && it.messageId == msg.messageId
                },
                pinnedMessagesByChannelId = if (pins == null) st.pinnedMessagesByChannelId
                    else st.pinnedMessagesByChannelId + (msg.channelId to pins),
                channelMessages = putBoundedMessages(
                    currentMap = st.channelMessages,
                    key = msg.channelId,
                    messages = merged,
                    activeKeys = activeChannelCacheKeys(st),
                ),
                guilds = nextGuilds,
            )
        }
        if (activelyViewing && incrementUnreadIfBackground && msg.senderUserId != selfUid) {
            markChannelRead(msg.guildId, msg.channelId)
        }
    }

    private fun removeChannelMessageFromState(channelId: String, messageId: String) {
        channelHistory.changed(channelId, messageId)
        pinQueries.changed(channelId, messageId)
        searchQueries.changed(channelId, messageId)
        mutableState.update { st ->
            val updated = st.channelMessages[channelId].orEmpty().filterNot { it.messageId == messageId }
            val updatedPins = st.pinnedMessagesByChannelId[channelId].orEmpty().filterNot { it.messageId == messageId }
            st.copy(
                channelMessages = if (channelId in st.channelMessages) {
                    putBoundedMessages(
                        currentMap = st.channelMessages,
                        key = channelId,
                        messages = updated,
                        activeKeys = activeChannelCacheKeys(st),
                    )
                } else st.channelMessages,
                channelSearchResults = st.channelSearchResults.filterNot {
                    it.channelId == channelId && it.messageId == messageId
                },
                pinnedMessagesByChannelId = if (channelId in st.pinnedMessagesByChannelId)
                    st.pinnedMessagesByChannelId + (channelId to updatedPins) else st.pinnedMessagesByChannelId,
            )
        }
    }

    private fun applyDmSendResult(
        thread: DmThreadUi,
        rawMessage: DmMessageUi,
        fromRemoteStream: Boolean = false,
    ) {
        val selfUid = httpClient.currentSession()?.userId.orEmpty()
        val message = GuildJsonParsers.normalizeDmMessageForViewer(rawMessage, selfUid)
        directoryChanges?.threads?.add(thread.threadId)
        dmHistory.changed(thread.threadId, message.messageId)
        var persistReadPeerId = ""
        mutableState.update { st ->
            persistReadPeerId = ""
            val activelyViewing = st.navTarget is ChannelNavTarget.FriendsAndDm &&
                (st.friendsPaneMode as? FriendsMainPaneMode.DirectMessage)?.threadId == thread.threadId
            if (activelyViewing && fromRemoteStream && message.senderUserId != selfUid && message.seq > 0L) {
                persistReadPeerId = thread.peerUserId
            }
            val effectiveThread = if (activelyViewing || message.senderUserId == selfUid) {
                thread.copy(
                    unreadCount = 0,
                    lastReadSeq = maxOf(thread.lastReadSeq, message.seq),
                )
            } else if (fromRemoteStream) {
                val prevUnread = st.dmThreads.firstOrNull { it.threadId == thread.threadId }?.unreadCount ?: 0
                thread.copy(unreadCount = maxOf(thread.unreadCount, prevUnread + 1))
            } else {
                thread
            }
            val mergedThreads = (listOf(effectiveThread) + st.dmThreads.filterNot { it.threadId == effectiveThread.threadId })
                .sortedByDescending { it.lastMsgAtMs }
            val existingMsgs = st.dmMessagesByThreadId[effectiveThread.threadId].orEmpty()
            val mergedMsgs = (existingMsgs.filterNot { it.messageId == message.messageId } + message)
                .sortedBy { it.seq }
            st.copy(
                dmThreads = mergedThreads,
                dmMessagesByThreadId = putBoundedMessages(
                    currentMap = st.dmMessagesByThreadId,
                    key = effectiveThread.threadId,
                    messages = mergedMsgs,
                    activeKeys = activeDmCacheKeys(st),
                ),
            )
        }
        if (persistReadPeerId.isNotBlank()) {
            launchSession { epoch ->
                if (epoch != sessionEpoch) return@launchSession
                httpClient.openDmThread(peerUserId = persistReadPeerId, markReadSeq = message.seq)
            }
        }
    }

    private companion object {
        const val LOG_TAG = "ChannelWorkspaceCtrl"
        const val MAX_VOICE_ADMISSION_DEPARTURES = 512
        const val MAX_MESSAGES_PER_CONVERSATION = 200
        const val MAX_INACTIVE_CACHED_CONVERSATIONS = 16
    }
}
