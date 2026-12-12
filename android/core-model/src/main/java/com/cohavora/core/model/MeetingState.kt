// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

private val MEETING_ID_STRIP_REGEX = Regex("[\\s\\-]+")

fun normalizeMeetingId(raw: String): String =
    raw.replace(MEETING_ID_STRIP_REGEX, "").trim()

/**
 * Meeting startup transaction state machine, strictly aligned with project architecture rules:
 * Idle -> ConnectingRoom -> RoomConnected -> StartingLocalMedia -> InMeeting
 * Only a single terminal transition is permitted; failure at any stage must roll back to Idle and increment generation to reject stale callbacks.
 */
enum class StartupPhase {
    Idle,
    ConnectingRoom,
    RoomConnected,
    StartingLocalMedia,
    InMeeting
}

data class StartupTransactionSnapshot(
    val phase: StartupPhase = StartupPhase.Idle,
    val generation: Long = 0L,
    val failureReason: String? = null
)

class MeetingStartupStateMachine {
    private var snapshot = StartupTransactionSnapshot()

    fun current(): StartupTransactionSnapshot = snapshot

    fun beginConnecting(): Long {
        if (snapshot.phase != StartupPhase.Idle) {
            return -1L
        }
        val nextGen = snapshot.generation + 1L
        snapshot = StartupTransactionSnapshot(
            phase = StartupPhase.ConnectingRoom,
            generation = nextGen,
            failureReason = null
        )
        return nextGen
    }

    fun onRoomConnected(generation: Long): Boolean {
        if (generation != snapshot.generation || snapshot.phase != StartupPhase.ConnectingRoom) {
            return false
        }
        snapshot = snapshot.copy(phase = StartupPhase.RoomConnected)
        return true
    }

    fun onStartingLocalMedia(generation: Long): Boolean {
        if (generation != snapshot.generation || snapshot.phase != StartupPhase.RoomConnected) {
            return false
        }
        snapshot = snapshot.copy(phase = StartupPhase.StartingLocalMedia)
        return true
    }

    fun onInMeeting(generation: Long): Boolean {
        if (generation != snapshot.generation ||
            (snapshot.phase != StartupPhase.StartingLocalMedia && snapshot.phase != StartupPhase.RoomConnected)
        ) {
            return false
        }
        snapshot = snapshot.copy(phase = StartupPhase.InMeeting)
        return true
    }

    fun rollback(generation: Long, reason: String? = null): Boolean {
        if (generation != snapshot.generation || snapshot.phase == StartupPhase.Idle) {
            return false
        }
        snapshot = StartupTransactionSnapshot(
            phase = StartupPhase.Idle,
            generation = snapshot.generation + 1L,
            failureReason = reason
        )
        return true
    }

    fun reset() {
        snapshot = StartupTransactionSnapshot(
            phase = StartupPhase.Idle,
            generation = snapshot.generation + 1L,
            failureReason = null
        )
    }
}

enum class MeetingLayoutMode {
    ImmersivePip,
    SpeakerFocus,
    Grid2x2;

    val labelRef: AppStringRef
        get() = when (this) {
            ImmersivePip -> S.model_layout_immersive_pip
            SpeakerFocus -> S.model_layout_speaker_focus
            Grid2x2 -> S.model_layout_grid_2x2
        }

    val label: String
        get() = AppStrings.get(labelRef)
}

enum class ScheduleStatus {
    Live,
    Upcoming,
    Scheduled
}

enum class E2eePolicyState {
    ENABLED,
    DISABLED,
    UNKNOWN;

    companion object {
        fun fromConfirmedBoolean(value: Boolean?): E2eePolicyState = when (value) {
            true -> ENABLED
            false -> DISABLED
            null -> UNKNOWN
        }
    }
}

enum class MeetingRepeatOption(val wire: String) {
    None("None"),
    Daily("Daily"),
    Weekly("Weekly"),
    Monthly("Monthly");

    val labelRef: AppStringRef
        get() = when (this) {
            None -> S.model_repeat_none
            Daily -> S.model_repeat_daily
            Weekly -> S.model_repeat_weekly
            Monthly -> S.model_repeat_monthly
        }

    val label: String
        get() = AppStrings.get(labelRef)

    companion object {
        fun fromWire(raw: String?): MeetingRepeatOption =
            entries.firstOrNull { it.wire.equals(raw?.trim(), ignoreCase = true) } ?: None
    }
}

data class MeetingScheduleItem(
    val id: String,
    val title: String,
    val meetingCode: String,
    val timeRange: String,
    val hostName: String,
    val participantCount: Int,
    val status: ScheduleStatus,
    val e2eeEnabled: Boolean = false,
    val creatorUserId: String = "",
    val hostUserId: String = "",
    val scheduledTimeSeconds: Long = 0L,
    val durationSeconds: Long = 0L,
    val password: String = "",
    val timeZone: String = "Asia/Shanghai",
    val repeatType: String = "None",
    val inviteeUserIds: List<String> = emptyList(),
    val canParticipantsEnableCamera: Boolean = true,
    val canParticipantsUnmuteMicrophone: Boolean = true,
    val canParticipantsShareScreen: Boolean = true,
    val displayStartTimeSeconds: Long = scheduledTimeSeconds,
    val e2eeState: E2eePolicyState = if (e2eeEnabled) E2eePolicyState.ENABLED else E2eePolicyState.DISABLED
) {
    val e2eeConfirmed: Boolean?
        get() = when (e2eeState) {
            E2eePolicyState.ENABLED -> true
            E2eePolicyState.DISABLED -> false
            E2eePolicyState.UNKNOWN -> null
        }

    fun withE2eeState(state: E2eePolicyState): MeetingScheduleItem =
        copy(e2eeEnabled = state == E2eePolicyState.ENABLED, e2eeState = state)
}

data class VideoFrameSize(
    val width: Int,
    val height: Int
) {
    val isValid: Boolean
        get() = width > 0 && height > 0

    val aspectRatio: Float
        get() = if (isValid) width.toFloat() / height.toFloat() else 16f / 9f
}

data class CameraPreviewGeometry(
    val bufferWidth: Int = 1280,
    val bufferHeight: Int = 720,
    val sensorOrientationDeg: Int = 270,
    val frontCamera: Boolean = true
)

data class FloatingDockState(
    val collapsed: Boolean = false,
    val dockRight: Boolean = true,
    val yRatio: Float = 0.08f
)

data class StageSafeInsets(
    val topPx: Float = 0f,
    val bottomPx: Float = 0f,
    val leftPx: Float = 0f,
    val rightPx: Float = 0f
)

enum class ParticipantKind(val nativeValue: Int) {
    Standard(0),
    Ingress(1),
    Egress(2),
    Sip(3),
    Agent(4),
    Connector(7),
    Bridge(8);

    val isSip: Boolean
        get() = this == Sip

    companion object {
        fun fromNative(raw: Int): ParticipantKind =
            entries.firstOrNull { it.nativeValue == raw } ?: Standard
    }
}

data class ParticipantUi(
    val identity: String,
    val displayName: String,
    val shortName: String,
    val roleLabel: String,
    val department: String,
    val audioMuted: Boolean,
    val videoEnabled: Boolean,
    val speaking: Boolean,
    val handRaised: Boolean,
    val accentHex: Long,
    val deviceType: String,
    val isLocal: Boolean = false,
    val videoTrackKey: String = identity,
    val screenShareActive: Boolean = false,
    val cameraEnabled: Boolean = videoEnabled && !screenShareActive,
    val cameraTrackKey: String? = if (cameraEnabled) videoTrackKey else null,
    val screenShareTrackKey: String? = if (screenShareActive) videoTrackKey else null,
    val participantKind: ParticipantKind = ParticipantKind.Standard,
    val isSip: Boolean = participantKind == ParticipantKind.Sip
)

fun remoteSipParticipants(participants: List<ParticipantUi>): List<ParticipantUi> =
    participants.filter {
        !it.isLocal &&
            (it.isSip || it.participantKind == ParticipantKind.Sip) &&
            it.identity.isNotBlank()
    }

fun resolveSipDtmfTargetIdentity(
    sipParticipants: List<ParticipantUi>,
    selectedIdentity: String?
): String? = when (sipParticipants.size) {
    0 -> null
    1 -> sipParticipants.single().identity.trim().takeIf { it.isNotEmpty() }
    else -> {
        val cleanSelected = selectedIdentity?.trim().orEmpty()
        sipParticipants.firstOrNull { it.identity == cleanSelected }?.identity
            ?: sipParticipants.first().identity.trim().takeIf { it.isNotEmpty() }
    }
}

enum class RoomConnectionBannerState {
    Idle,
    Connecting,
    Connected,
    Reconnecting,
    Leaving;

    val labelRef: AppStringRef
        get() = when (this) {
            Idle -> S.model_room_conn_idle
            Connecting -> S.model_room_conn_connecting
            Connected -> S.model_room_conn_connected
            Reconnecting -> S.model_room_conn_reconnecting
            Leaving -> S.model_room_conn_leaving
        }

    val label: String
        get() = AppStrings.get(labelRef)
}

data class VideoRendererMetrics(
    val activeSurfaces: Int = 0,
    val hwZeroCopyFrames: Long = 0L,
    val i420GpuFrames: Long = 0L,
    val droppedFrames: Long = 0L,
    val cpuSyncFallbacks: Long = 0L,
    val rendererModeLabel: String = AppStrings.get(S.model_renderer_gles2_ready)
)

data class MeetingCaptionEntry(
    val segmentId: String,
    val speakerIdentity: String,
    val speakerName: String,
    val text: String,
    val translatedText: String = "",
    val language: String = "",
    val isFinal: Boolean = true,
    val isLocalSpeaker: Boolean = false,
    val timestampMs: Long = 0L
)

data class ViewportIntentUi(
    val layoutMode: MeetingLayoutMode = MeetingLayoutMode.SpeakerFocus,
    val page: Int = 0,
    val pageSize: Int = 4,
    val stageWidthDp: Int = 360,
    val stageHeightDp: Int = 640,
    val devicePixelRatio: Double = 2.0,
    val remoteVideoEnabled: Boolean = true,
    val localParticipantPresent: Boolean = true,
    val localScreenSharePresent: Boolean = false,
    val pinnedParticipantId: String? = null,
    val shareTrackKey: String? = null,
    val detachedShareActive: Boolean = false,
    val detachedShareWidthDp: Int = 0,
    val detachedShareHeightDp: Int = 0,
    val detachedShareTrackKey: String? = null
)

data class RemoteMediaPlanStatusUi(
    val enabled: Boolean = false,
    val roomGeneration: Long = 0L,
    val catalogRevision: Long = 0L,
    val policyRevision: Long = 0L,
    val viewRevision: Long = 0L,
    val page: Int = 0,
    val pageCount: Int = 1,
    val effectiveMode: Int = 0,
    val accepted: Boolean = false,
    val pendingReconnect: Boolean = false,
    val pendingSend: Boolean = false,
    val rejectionReason: Int = 0,
    val selectedVideoTrackKeys: Set<String> = emptySet(),
    val selectedAudioCount: Int = 0
)

enum class SystemNetworkHint { None, Missing, Changed, AvailableAgain }

enum class MeetingSpeechMode { Off, Starting, Device, RoomAgent, Conflict, Failed }

data class RoomAgentTranslationConfig(
    val endpoint: String,
    val model: String,
    val key: String,
    val targetLanguage: String,
    val systemPrompt: String = "",
    val customHeaders: Map<String, String> = emptyMap(),
    val connectTimeoutMs: Int = AiAgentProfile.DEFAULT_CONNECT_TIMEOUT_MS,
    val idleTimeoutMs: Int = AiAgentProfile.DEFAULT_IDLE_TIMEOUT_MS,
)

data class MeetingAssistantUi(
    val busy: Boolean = false,
    val answer: String? = null,
    val pending: String? = null,
    val pendingId: Long = 0,
    val answerSeq: Long = 0,
    val conversation: CopilotConversationUiState = CopilotConversationUiState(),
)

enum class VoiceInputPhase {
    Idle,
    Listening,
    Transcribing,
}

object VoiceInputTarget {
    const val LOBBY = "lobby"
    const val MEETING = "meeting"
}

data class VoiceInputUiState(
    val phase: VoiceInputPhase = VoiceInputPhase.Idle,
    val target: String = "",
    val partialText: String = "",
    val audioLevel: Float = 0f,
    val backendLabel: String = "",
    val errorMessage: String? = null,
    val committedSeq: Long = 0L,
    val committedText: String = "",
    val committedTarget: String = "",
)

fun appendVoiceInputText(existing: String, recognized: String, maxLength: Int = 2000): String {
    val cleanRecognized = recognized.trim()
    if (cleanRecognized.isEmpty() || maxLength <= 0) {
        return existing.take(maxLength.coerceAtLeast(0))
    }
    if (existing.isBlank()) {
        return cleanRecognized.take(maxLength)
    }
    val trimmedEnd = existing.trimEnd()
    if (trimmedEnd.isEmpty()) {
        return cleanRecognized.take(maxLength)
    }
    val lastCh = trimmedEnd.last()
    val firstCh = cleanRecognized.first()
    fun isAsciiWord(c: Char): Boolean = c in '0'..'9' || c in 'a'..'z' || c in 'A'..'Z'
    val needsSpace = (isAsciiWord(lastCh) && isAsciiWord(firstCh)) ||
        (lastCh in charArrayOf(',', '.', '!', '?', ';', ':') && isAsciiWord(firstCh))
    val joined = if (needsSpace) "$trimmedEnd $cleanRecognized" else "$trimmedEnd$cleanRecognized"
    return joined.take(maxLength)
}

data class AssistantMediaDeviceInfo(
    val id: String,
    val name: String,
    val isDefault: Boolean = false,
    val kind: String = "",
)

data class AssistantMediaDevicesSnapshot(
    val cameras: List<AssistantMediaDeviceInfo> = emptyList(),
    val microphones: List<AssistantMediaDeviceInfo> = emptyList(),
    val speakers: List<AssistantMediaDeviceInfo> = emptyList(),
    val selectedCameraDeviceId: String = "",
    val selectedMicrophoneDeviceId: String = "",
    val selectedSpeakerDeviceId: String = "",
    val activeAudioRoute: String = "",
)

data class AssistantAppUpdateSnapshot(
    val appName: String = "Cohavora",
    val currentVersion: String = "",
    val supported: Boolean = false,
    val stage: AppUpdateStage = AppUpdateStage.Idle,
    val availableVersion: String? = null,
    val releaseNotes: String = "",
    val forceUpdate: Boolean = false,
    val progress: Int? = null,
    val message: String? = null,
    val timedOut: Boolean = false,
)

data class MeetingAssistantReadContext(
    val preferences: AppSettingsState,
    val meetings: List<MeetingScheduleItem>,
    val contacts: List<ContactUi>,
    val groups: List<ContactGroupUi>,
    val accountDirectoryAllowed: Boolean,
    val accountUserId: String = "",
    val accountDisplayName: String = "",
    val contactRequests: List<ContactRequestUi> = emptyList(),
    val orgDepartments: List<OrgDepartmentUi> = emptyList(),
    val deptMembers: Map<String, List<ContactUi>> = emptyMap(),
    val restrictedDeptIds: Set<String> = emptySet(),
    val userProfile: UserProfileDetail = UserProfileDetail(),
    val mediaDevices: AssistantMediaDevicesSnapshot = AssistantMediaDevicesSnapshot(),
    val appUpdate: AssistantAppUpdateSnapshot = AssistantAppUpdateSnapshot(),
    val uiGroundingLabelsJson: String = "{}",
)

data class MeetingLiveTickerUi(
    val elapsedSeconds: Long = 0L,
    val localRecordingSeconds: Long = 0L,
    val qosMetrics: MeetingQosMetrics = MeetingQosMetrics()
)

data class MeetingRoomUiState(
    val meetingId: String = "",
    val meetingTitle: String = AppStrings.get(S.model_default_meeting_title),
    val meetingCode: String = "",
    val startupPhase: StartupPhase = StartupPhase.Idle,
    val startupOutcome: StartupOutcome = StartupOutcome.Pending,
    val audioStartupState: TrackStartupState = TrackStartupState.Skipped,
    val videoStartupState: TrackStartupState = TrackStartupState.Skipped,
    val startupCommitted: Boolean = false,
    val operationalReady: Boolean = false,
    val connectionState: RoomConnectionBannerState = RoomConnectionBannerState.Idle,
    val elapsedSeconds: Long = 0L,
    val e2eeEnabled: Boolean = false,
    val e2eeStatusLabel: String = "E2EE",
    val canRecoverE2eeKey: Boolean = false,
    val chatAttachmentsSupported: Boolean = true,
    val participants: List<ParticipantUi> = emptyList(),
    val chatMessages: List<ChatMessageUi> = emptyList(),
    val micEnabled: Boolean = false,
    val micBusy: Boolean = false,
    val speakerMuted: Boolean = false,
    val camEnabled: Boolean = false,
    val camBusy: Boolean = false,
    val frontCamera: Boolean = true,
    val localCameraAspectRatio: Float = 9f / 16f,
    val localCameraGeometry: CameraPreviewGeometry = CameraPreviewGeometry(),
    val handRaised: Boolean = false,
    val audioRoute: AudioRoute = AudioRoute.SystemDefault,
    val activeAudioDeviceLabel: String = "",
    val audioInterrupted: Boolean = false,
    val audioInterruptionLabel: String? = null,
    val pausedMicForInterruption: Boolean = false,
    val pausedCamForBackground: Boolean = false,
    val bannerMessage: String? = null,
    val rendererMetrics: VideoRendererMetrics = VideoRendererMetrics(),
    val qosMetrics: MeetingQosMetrics = MeetingQosMetrics(),
    val activeScreenShareTrackKey: String? = null,
    val activeScreenShareSize: VideoFrameSize? = null,
    val localRecordingActive: Boolean = false,
    val localRecordingSeconds: Long = 0L,
    val localRecordingSummary: String? = null,
    val localRecordingFilePath: String? = null,
    val captions: List<MeetingCaptionEntry> = emptyList(),
    val copilotSummary: CopilotSummaryUi? = null,
    val copilotAiSummary: CopilotSummaryUi? = null,
    val copilotAiBusy: Boolean = false,
    val copilotAiMessage: String? = null,
    val speechMode: MeetingSpeechMode = MeetingSpeechMode.Off,
    val speechStatus: String? = null,
    val speechTargetLanguage: String = "",
    val assistant: MeetingAssistantUi = MeetingAssistantUi(),
    val remoteControl: RemoteControlUiState = RemoteControlUiState(),
    val remoteMediaPlan: RemoteMediaPlanStatusUi = RemoteMediaPlanStatusUi(),
    val subscribedVideoTrackKeys: Set<String> = emptySet(),
    val systemNetworkHint: SystemNetworkHint = SystemNetworkHint.None
) {
    val isRealMeetingActive: Boolean
        get() = connectionState in setOf(
            RoomConnectionBannerState.Connecting,
            RoomConnectionBannerState.Connected,
            RoomConnectionBannerState.Reconnecting
        )

    val hasActiveMeeting: Boolean
        get() = isRealMeetingActive

    val canStartScreenShare: Boolean
        get() = operationalReady
}

enum class ChatMessageKind {
    Text,
    Image,
    File
}

enum class ChatTransferStatus {
    None,
    Sending,
    Receiving,
    Completed,
    Failed,
    Cancelled
}

data class ChatMessageUi(
    val id: String,
    val senderName: String,
    val timeLabel: String,
    val content: String,
    val isMine: Boolean,
    val kind: ChatMessageKind = ChatMessageKind.Text,
    val transferStatus: ChatTransferStatus = ChatTransferStatus.None,
    val progress: Int = 100,
    val fileName: String = "",
    val fileSizeBytes: Long = 0L,
    val fileHashHex: String = "",
    val localFilePath: String = "",
    val failureReason: String = "",
    val isPrivate: Boolean = false,
    val senderIdentity: String = "",
    val attachmentSequence: Long = 0L,
    val displayOrder: Long = 0L
)

data class CopilotActionItemUi(
    val owner: String,
    val task: String
)

data class CopilotSummaryUi(
    val highlights: List<String>,
    val actionItems: List<CopilotActionItemUi>,
    val decisions: List<String> = emptyList(),
    val overview: String = "",
    val isAiGenerated: Boolean = false,
)

data class MeetingStageSelection(
    val primary: ParticipantUi?,
    val pip: ParticipantUi?,
    val secondary: List<ParticipantUi>
)

data class StageDoubleTapResult(
    val nextLayoutMode: MeetingLayoutMode,
    val nextPinnedId: String?,
    val nextPreviousPrimaryId: String?,
    val switchedToName: String?
)

object MeetingStageSelector {

    fun resolveStage(
        participants: List<ParticipantUi>,
        pinnedId: String?,
        previousPrimaryId: String?
    ): MeetingStageSelection {
        if (participants.isEmpty()) {
            return MeetingStageSelection(primary = null, pip = null, secondary = emptyList())
        }
        val defaultPrimary = participants.firstOrNull { !it.isLocal && it.screenShareActive }
            ?: participants.firstOrNull { !it.isLocal && it.videoEnabled }
            ?: participants.firstOrNull { !it.isLocal }
            ?: participants.firstOrNull()
        val primary = pinnedId?.let { id -> participants.firstOrNull { it.identity == id } } ?: defaultPrimary
        val secondary = participants.filter { it.identity != primary?.identity }
        val pip = previousPrimaryId?.let { prevId -> secondary.firstOrNull { it.identity == prevId } }
            ?: if (primary?.isLocal == false) {
                secondary.firstOrNull { it.isLocal }
                    ?: secondary.firstOrNull { it.screenShareActive || it.videoEnabled }
                    ?: secondary.firstOrNull()
            } else {
                secondary.firstOrNull { !it.isLocal && it.screenShareActive }
                    ?: secondary.firstOrNull { !it.isLocal && it.videoEnabled }
                    ?: secondary.firstOrNull { !it.isLocal }
                    ?: secondary.firstOrNull()
            }
        return MeetingStageSelection(primary = primary, pip = pip, secondary = secondary)
    }

    fun onTileDoubleTap(
        tapped: ParticipantUi,
        layoutMode: MeetingLayoutMode,
        participants: List<ParticipantUi>,
        currentPinnedId: String?,
        currentPreviousPrimaryId: String?
    ): StageDoubleTapResult {
        if (participants.size <= 1) {
            return StageDoubleTapResult(
                nextLayoutMode = layoutMode,
                nextPinnedId = currentPinnedId,
                nextPreviousPrimaryId = currentPreviousPrimaryId,
                switchedToName = null
            )
        }
        val stage = resolveStage(participants, currentPinnedId, currentPreviousPrimaryId)
        if (layoutMode == MeetingLayoutMode.Grid2x2) {
            val nextMode = if (participants.size <= 2) {
                MeetingLayoutMode.ImmersivePip
            } else {
                MeetingLayoutMode.SpeakerFocus
            }
            val nextPrev = stage.primary?.identity?.takeIf { it != tapped.identity }
                ?: currentPreviousPrimaryId?.takeIf { prev ->
                    prev != tapped.identity && participants.any { it.identity == prev }
                }
            return StageDoubleTapResult(
                nextLayoutMode = nextMode,
                nextPinnedId = tapped.identity,
                nextPreviousPrimaryId = nextPrev,
                switchedToName = tapped.displayName
            )
        }
        if (tapped.identity != stage.primary?.identity) {
            return StageDoubleTapResult(
                nextLayoutMode = layoutMode,
                nextPinnedId = tapped.identity,
                nextPreviousPrimaryId = stage.primary?.identity,
                switchedToName = tapped.displayName
            )
        }
        return StageDoubleTapResult(
            nextLayoutMode = layoutMode,
            nextPinnedId = currentPinnedId,
            nextPreviousPrimaryId = currentPreviousPrimaryId,
            switchedToName = null
        )
    }

    /**
     * Selects the participant to display in the floating PiP window while viewing the main screen-share stage (supports sharer camera and debounced speaker priority).
     */
    fun resolveShareOverlaySpeaker(
        participants: List<ParticipantUi>,
        stickySpeakerId: String? = null
    ): ParticipantUi? {
        if (participants.isEmpty()) return null
        val remoteSharerWithCam = participants.firstOrNull { !it.isLocal && it.screenShareActive && it.cameraEnabled }
        if (remoteSharerWithCam != null) return remoteSharerWithCam

        val stickySpeaker = stickySpeakerId?.let { id ->
            participants.firstOrNull { it.identity == id }
        }
        val activeRemoteSpeaker = participants.firstOrNull { !it.isLocal && it.speaking && it.cameraEnabled }
            ?: participants.firstOrNull { !it.isLocal && it.speaking }
        if (stickySpeaker != null && (!stickySpeaker.isLocal || activeRemoteSpeaker == null)) {
            return stickySpeaker
        }
        if (activeRemoteSpeaker != null) return activeRemoteSpeaker

        return participants.firstOrNull { !it.isLocal && it.screenShareActive }
            ?: participants.firstOrNull { !it.isLocal && it.cameraEnabled }
            ?: participants.firstOrNull { !it.isLocal }
            ?: participants.firstOrNull { it.isLocal && it.cameraEnabled }
            ?: participants.firstOrNull()
    }

    fun nextLayoutMode(current: MeetingLayoutMode): MeetingLayoutMode {
        val all = MeetingLayoutMode.entries
        return all[(all.indexOf(current) + 1) % all.size]
    }

    const val TABLET_SHORTEST_WIDTH_DP = 600

    fun isTabletFormFactor(shortestWidthDp: Int): Boolean =
        shortestWidthDp >= TABLET_SHORTEST_WIDTH_DP

    fun resolveGridPageSize(shortestWidthDp: Int): Int =
        if (isTabletFormFactor(shortestWidthDp)) 9 else 4

    fun resolveVideoBudget(shortestWidthDp: Int): Int =
        if (isTabletFormFactor(shortestWidthDp)) 9 else 4

    fun resolveSidebarLimit(shortestWidthDp: Int): Int =
        if (isTabletFormFactor(shortestWidthDp)) 4 else 3

    fun resolveStagePagerPageCount(
        hasRemoteShare: Boolean,
        layoutMode: MeetingLayoutMode,
        gridPageCount: Int
    ): Int {
        if (hasRemoteShare) {
            return resolveSharePagerPageCount(true, layoutMode, gridPageCount)
        }
        return if (layoutMode == MeetingLayoutMode.Grid2x2) {
            gridPageCount.coerceAtLeast(1)
        } else {
            1
        }
    }

    fun resolveSharePagerPageCount(
        hasRemoteShare: Boolean,
        layoutMode: MeetingLayoutMode,
        gridPageCount: Int
    ): Int {
        if (!hasRemoteShare) return 1
        return if (layoutMode == MeetingLayoutMode.Grid2x2) {
            1 + gridPageCount.coerceAtLeast(1)
        } else {
            2
        }
    }
}
