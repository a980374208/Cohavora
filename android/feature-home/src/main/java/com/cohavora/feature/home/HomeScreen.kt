// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.home

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import androidx.compose.animation.Crossfade
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.snap
import androidx.compose.animation.core.tween
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.ime
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.union
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.CalendarMonth
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.ContentCopy
import androidx.compose.material.icons.rounded.DeleteOutline
import androidx.compose.material.icons.rounded.Edit
import androidx.compose.material.icons.rounded.ExpandLess
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material.icons.rounded.Lock
import androidx.compose.material.icons.rounded.People
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.Repeat
import androidx.compose.material.icons.rounded.ScreenShare
import androidx.compose.material.icons.rounded.SmartToy
import androidx.compose.material.icons.rounded.Videocam
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Checkbox
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.BottomSheetDefaults
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.designsystem.AvatarCircle
import com.cohavora.core.designsystem.BadgeTone
import com.cohavora.core.designsystem.CohavoraCard
import com.cohavora.core.designsystem.CohavoraComboBox
import com.cohavora.core.designsystem.CohavoraPresetComboBox
import com.cohavora.core.designsystem.CohavoraHeroCard
import com.cohavora.core.designsystem.EffectBox
import com.cohavora.core.designsystem.EffectScene
import com.cohavora.core.designsystem.EffectState
import com.cohavora.core.designsystem.LocalVisualEffectMode
import com.cohavora.core.designsystem.cardAltGlass
import com.cohavora.core.designsystem.cardGlass
import com.cohavora.core.designsystem.controlPillGlass
import com.cohavora.core.designsystem.headerGlass
import com.cohavora.core.designsystem.scheduleGlass
import com.cohavora.core.designsystem.CohavoraOutlineButton
import com.cohavora.core.designsystem.CohavoraPrimaryButton
import com.cohavora.core.designsystem.CohavoraSwitchRow
import com.cohavora.core.designsystem.CohavoraTestTags
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.CopilotChatPanel
import com.cohavora.core.designsystem.StatusBadgePill
import com.cohavora.core.designsystem.cohavoraSemanticsRoot
import com.cohavora.core.designsystem.hasCompactImeViewport
import com.cohavora.core.designsystem.rememberIsExpandedLayout
import com.cohavora.core.designsystem.rememberReduceMotionEnabled
import com.cohavora.core.designsystem.tr
import com.cohavora.core.model.ActiveSessionInfo
import com.cohavora.core.model.AiChatMode
import com.cohavora.core.model.VisualEffectMode
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.ContactUi
import com.cohavora.core.model.CopilotContextChipKind
import com.cohavora.core.model.CopilotConversationUiState
import com.cohavora.core.model.CopilotImageAttachment
import com.cohavora.core.model.CopilotMessageRole
import com.cohavora.core.model.CopilotMessageUi
import com.cohavora.core.model.CopilotPendingActionUi
import com.cohavora.core.model.E2eePolicyState
import com.cohavora.core.model.MeetingAssistantUi
import com.cohavora.core.model.MeetingRepeatOption
import com.cohavora.core.model.MeetingScheduleItem
import com.cohavora.core.model.PresenceStatus
import com.cohavora.core.model.ScheduleStatus
import com.cohavora.core.model.UserProfileDetail
import com.cohavora.core.model.VoiceInputPhase
import com.cohavora.core.model.VoiceInputTarget
import com.cohavora.core.model.VoiceInputUiState
import com.cohavora.core.model.normalizeMeetingId
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import kotlinx.coroutines.delay

private enum class HomeSheet { Join, WirelessShare, Schedule, MeetingDetail, ProfileEdit, Assistant, ActiveSessions }

class ScheduledMeetingChanges(
    val title: String?,
    val delayMinutes: Int?,
    val durationMinutes: Int?,
    val password: String?,
    val repeatType: String?,
    val inviteeUserIds: List<String>?
)

// Capture the controls as first displayed. Recomputing the delay on save moves the meeting.
internal class ScheduleEditBaseline(
    private val title: String,
    private val delayMinutes: String,
    private val durationMinutes: String,
    private val repeatType: String,
    private val inviteeUserIds: List<String>
) : java.io.Serializable {
    fun changes(
        newTitle: String,
        newDelay: String,
        newDuration: String,
        editedPassword: String?,
        newRepeat: String,
        newInvitees: List<String>
    ): ScheduledMeetingChanges? {
        val changes = ScheduledMeetingChanges(
            newTitle.trim().takeIf { it != title.trim() },
            newDelay.takeIf { it != delayMinutes }?.toIntOrNull()?.takeIf { it > 0 },
            newDuration.takeIf { it != durationMinutes }?.toIntOrNull()?.coerceIn(15, 240),
            editedPassword,
            newRepeat.takeIf { it != repeatType },
            newInvitees.takeIf { it != inviteeUserIds }?.toList()
        )
        return changes.takeUnless {
            it.title == null && it.delayMinutes == null && it.durationMinutes == null &&
                it.password == null && it.repeatType == null && it.inviteeUserIds == null
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class, ExperimentalLayoutApi::class)
@Composable
fun HomeScreen(
    userName: String = "",
    userRole: String = "",
    userInitials: String = "",
    userMeetingCode: String = "",
    currentUserId: String = "",
    userProfile: UserProfileDetail = UserProfileDetail(),
    activeMeetingId: String? = null,
    activeMeetingCode: String? = null,
    defaultMicOnJoin: Boolean = false,
    defaultCamOnJoin: Boolean = true,
    defaultE2eeEnabled: Boolean = false,
    hasMeetingKey: Boolean = false,
    isGuestSession: Boolean = false,
    isLocalOnlyGuest: Boolean = false,
    meetings: List<MeetingScheduleItem> = emptyList(),
    contacts: List<ContactUi> = emptyList(),
    meetingsLoading: Boolean = false,
    actionBusy: Boolean = false,
    statusMessage: String? = null,
    onRefreshMeetings: () -> Unit = {},
    onCreateImmediateMeeting: () -> Unit = {},
    onJoinMeeting: (
        meetingId: String,
        password: String,
        micOn: Boolean?,
        camOn: Boolean?,
        enableE2ee: Boolean?,
        e2eeKey: String?
    ) -> Unit = { _, _, _, _, _, _ -> },
    onJoinDirectLiveKit: (
        url: String,
        token: String,
        roomLabel: String,
        micOn: Boolean?,
        camOn: Boolean?,
        enableE2ee: Boolean?,
        e2eeKey: String?
    ) -> Unit = { _, _, _, _, _, _, _ -> },
    onBookMeeting: (
        title: String,
        delayMinutes: Int,
        durationMinutes: Int,
        password: String,
        repeatType: String,
        inviteeUserIds: List<String>,
        e2eeRequired: Boolean
    ) -> Unit = { _, _, _, _, _, _, _ -> },
    onInspectMeeting: (meetingId: String) -> Unit = {},
    onUpdateMeeting: (meetingId: String, changes: ScheduledMeetingChanges) -> Unit = { _, _ -> },
    onCancelMeeting: (meetingId: String) -> Unit = {},
    onUpdateProfile: (nickname: String, signature: String, email: String, phone: String) -> Unit = { _, _, _, _ -> },
    onOpenShare: () -> Unit = {},
    onStartWirelessShareQuickMeeting: () -> Unit = onCreateImmediateMeeting,
    onJoinMeetingAndWirelessShare: (
        meetingId: String,
        password: String,
        micOn: Boolean,
        enableE2ee: Boolean,
        e2eeKey: String,
    ) -> Unit = { id, pwd, mic, e2ee, key ->
        onJoinMeeting(id, pwd, mic, false, e2ee, key)
    },
    onClearStatusMessage: () -> Unit = {},
    assistantState: MeetingAssistantUi = MeetingAssistantUi(),
    aiAssistantEndpoint: String = "",
    aiAssistantModel: String = "",
    aiAssistantApiKey: String = "",
    aiAssistantAllowActions: Boolean = false,
    aiAssistantAllowDirectory: Boolean = false,
    aiAssistantConfigured: Boolean = aiAssistantEndpoint.isNotBlank() &&
        aiAssistantModel.isNotBlank() &&
        aiAssistantApiKey.isNotBlank(),
    voiceInputState: VoiceInputUiState = VoiceInputUiState(),
    onToggleVoiceInput: () -> Unit = {},
    onCancelVoiceInput: () -> Unit = {},
    onClearVoiceInputError: () -> Unit = {},
    onOpenAiAssistantSettings: () -> Unit = {},
    onOpenAiVoiceSettings: () -> Unit = onOpenAiAssistantSettings,
    onAskLobbyAssistant: (
        endpoint: String,
        model: String,
        key: String,
        question: String,
        allowActions: Boolean,
        allowDirectory: Boolean,
    ) -> Unit = { _, _, _, _, _, _ -> },
    onResolveLobbyAssistantAction: (pendingId: Long, approved: Boolean) -> Unit = { _, _ -> },
    onCancelLobbyAssistant: () -> Unit = {},
    activeSessions: List<ActiveSessionInfo> = emptyList(),
    activeSessionsLoading: Boolean = false,
    revokingSessionId: String? = null,
    onRefreshActiveSessions: () -> Unit = {},
    onRevokeRemoteSession: (String) -> Unit = {},
    assistantConversation: CopilotConversationUiState = assistantState.conversation,
    assistantProfileSummary: String = "",
    pendingAssistantImages: List<CopilotImageAttachment> = emptyList(),
    onPickAssistantImages: (() -> Unit)? = null,
    onRemovePendingAssistantImage: (String) -> Unit = {},
    onChangeAssistantChatMode: (AiChatMode) -> Unit = {},
    onNewAssistantSession: () -> Unit = {},
    onSelectAssistantSession: (String) -> Unit = {},
    onRenameAssistantSession: (String, String) -> Unit = { _, _ -> },
    onDeleteAssistantSession: (String) -> Unit = {},
    onClearAssistantSession: () -> Unit = {},
    onExportAssistantMarkdown: () -> Unit = {},
    onRetryLastAssistantTurn: () -> Unit = {},
    onRegenerateAssistantMessage: (String) -> Unit = {},
    onEditAndResendAssistantMessage: (String, String) -> Unit = { _, _ -> },
    onSendLobbyAssistantPrompt: ((text: String, chips: List<CopilotContextChipKind>) -> Unit)? = null,
    onSendLobbyAssistantFollowup: ((com.cohavora.core.model.CopilotFollowupUi) -> Unit)? = null,
    reopenAssistantNonce: Long = 0L,
    onConsumeReopenAssistant: () -> Unit = {},
    bottomBarPadding: PaddingValues = PaddingValues(0.dp),
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val context = LocalContext.current

    var activeSheet by rememberSaveable { mutableStateOf<HomeSheet?>(null) }
    LaunchedEffect(reopenAssistantNonce) {
        if (reopenAssistantNonce > 0L) {
            if (activeMeetingId == null) {
                activeSheet = HomeSheet.Assistant
            }
            onConsumeReopenAssistant()
        }
    }
    var localToast by rememberSaveable { mutableStateOf<String?>(null) }
    var localToastNonce by remember { mutableLongStateOf(0L) }
    val showLocalToast: (String) -> Unit = { msg ->
        localToast = msg
        localToastNonce += 1L
    }
    var joinCode by rememberSaveable { mutableStateOf("") }
    var joinPwd by rememberSaveable { mutableStateOf("") }
    var joinMicOn by rememberSaveable { mutableStateOf(defaultMicOnJoin) }
    var joinCamOn by rememberSaveable { mutableStateOf(defaultCamOnJoin) }
    var joinE2ee by rememberSaveable { mutableStateOf(defaultE2eeEnabled) }
    var joinE2eeKey by rememberSaveable { mutableStateOf("") }
    var joinDirectExpanded by rememberSaveable(isLocalOnlyGuest) { mutableStateOf(isLocalOnlyGuest) }
    var joinDirectUrl by rememberSaveable { mutableStateOf("ws://127.0.0.1:7880") }
    var joinDirectToken by rememberSaveable { mutableStateOf("") }
    var joinSheetError by rememberSaveable { mutableStateOf<String?>(null) }
    var pendingPasswordMeeting by remember { mutableStateOf<MeetingScheduleItem?>(null) }
    var pendingMeetingPassword by rememberSaveable { mutableStateOf("") }
    var pendingPasswordError by rememberSaveable { mutableStateOf<String?>(null) }
    val isMeetingLocallyActive: (MeetingScheduleItem) -> Boolean = { m ->
        val normItemId = normalizeMeetingId(m.id)
        val normItemCode = normalizeMeetingId(m.meetingCode)
        val normActiveId = activeMeetingId?.let(::normalizeMeetingId).orEmpty()
        val normActiveCode = activeMeetingCode?.let(::normalizeMeetingId).orEmpty()
        (normActiveId.isNotEmpty() && (normItemId == normActiveId || normItemCode == normActiveId)) ||
            (normActiveCode.isNotEmpty() && (normItemId == normActiveCode || normItemCode == normActiveCode))
    }
    val requestJoinScheduledMeeting: (MeetingScheduleItem) -> Unit = { meeting ->
        val targetJoinId = meeting.id.ifBlank { meeting.meetingCode }
        if (isMeetingLocallyActive(meeting)) {
            onJoinMeeting(targetJoinId, meeting.password, null, null, null, null)
        } else if (meeting.hasPassword) {
            pendingPasswordMeeting = meeting
            pendingMeetingPassword = meeting.password
            pendingPasswordError = null
        } else {
            onJoinMeeting(targetJoinId, "", null, null, null, null)
        }
    }
    var wsCode by rememberSaveable { mutableStateOf("") }
    var wsPwd by rememberSaveable { mutableStateOf("") }
    var wsMicOn by rememberSaveable { mutableStateOf(defaultMicOnJoin) }
    var wsE2ee by rememberSaveable { mutableStateOf(defaultE2eeEnabled) }
    var wsE2eeKey by remember { mutableStateOf("") }
    var wsError by rememberSaveable { mutableStateOf<String?>(null) }
    val defaultScheduleTitle = tr(S.home_default_schedule_title)
    var scheduleTitle by rememberSaveable { mutableStateOf(defaultScheduleTitle) }
    var scheduleDelayMin by rememberSaveable { mutableStateOf("30") }
    var scheduleDurationMin by rememberSaveable { mutableStateOf("45") }
    var schedulePwd by rememberSaveable { mutableStateOf("") }
    var scheduleRepeatType by rememberSaveable { mutableStateOf("None") }
    var scheduleInviteeIds by rememberSaveable { mutableStateOf<List<String>>(emptyList()) }
    var scheduleE2ee by rememberSaveable { mutableStateOf(defaultE2eeEnabled) }
    var showInviteePicker by rememberSaveable { mutableStateOf(false) }
    var editingMeetingId by rememberSaveable { mutableStateOf<String?>(null) }
    var editBaseline by rememberSaveable { mutableStateOf<ScheduleEditBaseline?>(null) }
    var schedulePwdEdited by rememberSaveable { mutableStateOf(false) }
    var inspectedMeetingId by rememberSaveable { mutableStateOf<String?>(null) }
    var cancelConfirmMeetingId by rememberSaveable { mutableStateOf<String?>(null) }
    var profileNick by rememberSaveable { mutableStateOf("") }
    var profileSig by rememberSaveable { mutableStateOf("") }
    var profileEmail by rememberSaveable { mutableStateOf("") }
    var profilePhone by rememberSaveable { mutableStateOf("") }
    var legacyAssistantMessages by remember { mutableStateOf<List<CopilotMessageUi>>(emptyList()) }
    var legacyAssistantNextMsgId by remember { mutableLongStateOf(1L) }
    var assistantSeenAnswerSeq by remember { mutableLongStateOf(assistantState.answerSeq) }
    val latestVoiceInputState by rememberUpdatedState(voiceInputState)
    val latestCancelVoiceInput by rememberUpdatedState(onCancelVoiceInput)

    DisposableEffect(Unit) {
        onDispose {
            if (latestVoiceInputState.target == VoiceInputTarget.LOBBY &&
                latestVoiceInputState.phase != VoiceInputPhase.Idle
            ) {
                latestCancelVoiceInput()
            }
        }
    }

    LaunchedEffect(activeSheet, activeMeetingId) {
        if ((activeSheet != HomeSheet.Assistant || activeMeetingId != null) &&
            voiceInputState.target == VoiceInputTarget.LOBBY &&
            voiceInputState.phase != VoiceInputPhase.Idle
        ) {
            onCancelVoiceInput()
        }
    }

    LaunchedEffect(currentUserId) {
        legacyAssistantMessages = emptyList()
        assistantSeenAnswerSeq = assistantState.answerSeq
    }

    LaunchedEffect(activeMeetingId) {
        legacyAssistantMessages = emptyList()
        assistantSeenAnswerSeq = assistantState.answerSeq
        if (activeMeetingId != null &&
            (activeSheet == HomeSheet.Assistant || activeSheet == HomeSheet.WirelessShare)
        ) {
            activeSheet = null
        }
    }

    LaunchedEffect(assistantState.answerSeq, assistantState.answer) {
        val text = assistantState.answer?.takeIf { it.isNotBlank() } ?: return@LaunchedEffect
        if (assistantState.answerSeq > assistantSeenAnswerSeq) {
            assistantSeenAnswerSeq = assistantState.answerSeq
            if (onSendLobbyAssistantPrompt == null && assistantConversation.messages.isEmpty()) {
                legacyAssistantMessages = legacyAssistantMessages + CopilotMessageUi(
                    id = "lobby-assistant-${legacyAssistantNextMsgId++}",
                    role = CopilotMessageRole.Assistant,
                    content = text,
                )
            }
        }
    }

    val openCreateScheduleSheet: () -> Unit = {
        if (isGuestSession) {
            showLocalToast(AppStrings.get(S.home_guest_schedule_requires_account))
        } else {
            editingMeetingId = null
            editBaseline = null
            schedulePwdEdited = false
            scheduleTitle = AppStrings.get(S.home_default_schedule_title)
            scheduleDelayMin = "30"
            scheduleDurationMin = "45"
            schedulePwd = ""
            scheduleRepeatType = "None"
            scheduleInviteeIds = emptyList()
            scheduleE2ee = defaultE2eeEnabled
            showInviteePicker = false
            activeSheet = HomeSheet.Schedule
        }
    }

    val openEditScheduleSheet: (MeetingScheduleItem) -> Unit = { item ->
        editingMeetingId = item.id
        scheduleTitle = item.title
        val remMin = if (item.scheduledTimeSeconds > 0L) {
            ((item.scheduledTimeSeconds - System.currentTimeMillis() / 1000L) / 60L).coerceAtLeast(5L)
        } else 30L
        scheduleDelayMin = remMin.toString()
        scheduleDurationMin = if (item.durationSeconds > 0L) (item.durationSeconds / 60L).coerceIn(15L, 240L).toString() else "45"
        schedulePwd = item.password
        scheduleRepeatType = item.repeatType.ifBlank { "None" }
        scheduleInviteeIds = item.inviteeUserIds
        editBaseline = ScheduleEditBaseline(
            scheduleTitle, scheduleDelayMin, scheduleDurationMin, scheduleRepeatType, scheduleInviteeIds.toList()
        )
        schedulePwdEdited = false
        scheduleE2ee = item.e2eeState == E2eePolicyState.ENABLED
        showInviteePicker = item.inviteeUserIds.isNotEmpty()
        activeSheet = HomeSheet.Schedule
    }

    val openProfileSheet: () -> Unit = {
        if (!isGuestSession) {
            profileNick = userProfile.nickname.ifBlank { userName }
            profileSig = userProfile.signature
            profileEmail = userProfile.email
            profilePhone = userProfile.phone
            activeSheet = HomeSheet.ProfileEdit
        }
    }

    val openJoinSheet: () -> Unit = {
        joinCode = ""
        joinPwd = ""
        joinMicOn = defaultMicOnJoin
        joinCamOn = defaultCamOnJoin
        joinE2ee = defaultE2eeEnabled
        joinE2eeKey = ""
        joinSheetError = null
        activeSheet = HomeSheet.Join
    }

    val handleWirelessShareEntry: () -> Unit = {
        if (activeMeetingId != null) {
            onOpenShare()
        } else {
            wsCode = ""
            wsPwd = ""
            wsMicOn = defaultMicOnJoin
            wsE2ee = defaultE2eeEnabled
            wsE2eeKey = ""
            wsError = null
            activeSheet = HomeSheet.WirelessShare
        }
    }

    val displayedNotice = statusMessage ?: localToast
    LaunchedEffect(statusMessage, localToast, localToastNonce) {
        if (statusMessage != null || localToast != null) {
            delay(5_000L)
            localToast = null
            if (statusMessage != null) {
                onClearStatusMessage()
            }
        }
    }

    val isSimpleFx = LocalVisualEffectMode.current == VisualEffectMode.Simple
    EffectBox(
        scene = EffectScene.FullWindow,
        modifier = modifier
            .fillMaxSize()
            .testTag(CohavoraTestTags.HOME_SCREEN)
            .background(p.bg),
        renderBackground = activeMeetingId == null,
        state = if (activeSheet != null) EffectState.Suspended else EffectState.Idle
    ) {
        Column(modifier = Modifier.fillMaxSize()) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .then(
                        if (isSimpleFx) Modifier.background(p.surface)
                        else Modifier.background(
                            Brush.verticalGradient(
                                listOf(
                                    p.headerGlass,
                                    p.headerGlass.copy(alpha = p.headerGlass.alpha * 0.5f),
                                    Color.Transparent
                                )
                            )
                        )
                    )
                    .statusBarsPadding()
                    .padding(horizontal = 16.dp, vertical = 10.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
            Row(
                modifier = Modifier.weight(1f),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                Box(
                    modifier = Modifier.clickable(onClick = openProfileSheet)
                ) {
                    AvatarCircle(userInitials, p.accent, size = 38.dp, status = PresenceStatus.Online)
                }
                Column(modifier = Modifier.weight(1f)) {
                    Row(
                        modifier = Modifier
                            .clip(RoundedCornerShape(8.dp))
                            .clickable(onClick = openProfileSheet)
                            .padding(end = 4.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(4.dp)
                    ) {
                        Text(
                            listOf(userName, userRole).filter { it.isNotBlank() }.joinToString(" · "),
                            color = p.text,
                            fontWeight = FontWeight.Bold,
                            fontSize = 13.5.sp,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                            modifier = Modifier.weight(1f, fill = false)
                        )
                        Icon(Icons.Rounded.Edit, contentDescription = tr(S.home_edit_profile_cd), tint = p.textSub, modifier = Modifier.size(13.dp))
                    }
                    Spacer(Modifier.height(3.dp))
                    Row(
                        modifier = Modifier
                            .clip(RoundedCornerShape(999.dp))
                            .background(p.cardAltGlass)
                            .then(
                                if (!isSimpleFx) Modifier.border(1.dp, p.glassBorder, RoundedCornerShape(999.dp))
                                else Modifier
                            )
                            .clickable {
                                val cm = context.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
                                cm.setPrimaryClip(ClipData.newPlainText("ID", userMeetingCode))
                                showLocalToast(AppStrings.get(S.home_copied_id_toast, userMeetingCode))
                            }
                            .padding(horizontal = 9.dp, vertical = 3.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(5.dp)
                    ) {
                        Text(
                            "ID $userMeetingCode",
                            color = p.textSub,
                            fontSize = 11.sp,
                            fontFamily = FontFamily.Monospace
                        )
                        Icon(Icons.Rounded.ContentCopy, contentDescription = tr(S.home_copy_cd), tint = p.textSub, modifier = Modifier.size(11.dp))
                    }
                }
            }
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                CircleActionIcon(Icons.Rounded.SmartToy, tr(S.home_ai_assistant)) { activeSheet = HomeSheet.Assistant }
                CircleActionIcon(Icons.Rounded.Refresh, tr(S.home_refresh_schedule_cd), onClick = onRefreshMeetings)
            }
        }

        displayedNotice?.let { msg ->
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(p.accentSoft)
                    .clickable {
                        localToast = null
                        onClearStatusMessage()
                    }
                    .padding(horizontal = 16.dp, vertical = 6.dp)
            ) {
                Text(msg, color = p.accent, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
            }
        }

        val onlineSessionsCount = activeSessions.count { it.isCurrent || it.online }
        if (onlineSessionsCount > 1) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(p.surfaceAlt)
                    .clickable {
                        onRefreshActiveSessions()
                        activeSheet = HomeSheet.ActiveSessions
                    }
                    .padding(horizontal = 16.dp, vertical = 8.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    modifier = Modifier.weight(1f)
                ) {
                    Icon(Icons.Rounded.People, contentDescription = null, tint = p.accent, modifier = Modifier.size(16.dp))
                    Text(
                        text = tr(S.home_multi_device_banner, onlineSessionsCount),
                        color = p.text,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.SemiBold,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                }
                Text(
                    text = ">",
                    color = p.textSub,
                    fontSize = 12.sp,
                    fontWeight = FontWeight.Bold
                )
            }
        }

        val isWide = rememberIsExpandedLayout()
        val listBottomPad = bottomBarPadding.calculateBottomPadding() + 14.dp
        val inspectMeetingItem: (MeetingScheduleItem) -> Unit = { m ->
            inspectedMeetingId = m.id
            cancelConfirmMeetingId = null
            onInspectMeeting(m.id)
            activeSheet = HomeSheet.MeetingDetail
        }
        val joinScheduledMeeting: (String) -> Unit = { targetJoinId ->
            val matched = meetings.firstOrNull {
                it.id == targetJoinId || it.meetingCode == targetJoinId
            }
            if (matched != null) {
                requestJoinScheduledMeeting(matched)
            } else {
                onJoinMeeting(targetJoinId, "", null, null, null, null)
            }
        }

        Box(modifier = Modifier.fillMaxWidth().weight(1f)) {
            if (isWide) {
                Row(
                    modifier = Modifier
                        .fillMaxSize()
                        .padding(horizontal = 16.dp),
                    horizontalArrangement = Arrangement.spacedBy(16.dp)
                ) {
                    Column(
                        modifier = Modifier
                            .weight(0.44f)
                            .fillMaxHeight()
                            .verticalScroll(rememberScrollState())
                            .padding(top = 12.dp, bottom = listBottomPad),
                        verticalArrangement = Arrangement.spacedBy(12.dp)
                    ) {
                        HomeHeroCard(
                            actionBusy = actionBusy,
                            onCreateImmediateMeeting = onCreateImmediateMeeting,
                            onOpenJoinSheet = openJoinSheet
                        )
                        HomeQuickActionsRow(
                            onOpenScheduleSheet = openCreateScheduleSheet,
                            onOpenShare = handleWirelessShareEntry
                        )
                        HomeAssistantEntryCard(
                            assistantState = assistantState,
                            assistantConversation = assistantConversation,
                            onClick = { activeSheet = HomeSheet.Assistant }
                        )
                    }
                    LazyColumn(
                        modifier = Modifier
                            .weight(0.56f)
                            .fillMaxHeight(),
                        contentPadding = PaddingValues(top = 12.dp, bottom = listBottomPad),
                        verticalArrangement = Arrangement.spacedBy(12.dp)
                    ) {
                        upcomingScheduleSection(
                            meetings = meetings,
                            meetingsLoading = meetingsLoading,
                            activeMeetingId = activeMeetingId,
                            activeMeetingCode = activeMeetingCode,
                            actionBusy = actionBusy,
                            onNewSchedule = openCreateScheduleSheet,
                            onInspectMeeting = inspectMeetingItem,
                            onJoinMeeting = joinScheduledMeeting
                        )
                    }
                }
            } else {
                LazyColumn(
                    modifier = Modifier
                        .fillMaxSize(),
                    contentPadding = PaddingValues(
                        start = 16.dp,
                        end = 16.dp,
                        top = 12.dp,
                        bottom = listBottomPad
                    ),
                    verticalArrangement = Arrangement.spacedBy(12.dp)
                ) {
                    item {
                        HomeHeroCard(
                            actionBusy = actionBusy,
                            onCreateImmediateMeeting = onCreateImmediateMeeting,
                            onOpenJoinSheet = openJoinSheet
                        )
                    }
                    item {
                        HomeQuickActionsRow(
                            onOpenScheduleSheet = openCreateScheduleSheet,
                            onOpenShare = handleWirelessShareEntry
                        )
                    }
                    item {
                        HomeAssistantEntryCard(
                            assistantState = assistantState,
                            assistantConversation = assistantConversation,
                            onClick = { activeSheet = HomeSheet.Assistant }
                        )
                    }
                    upcomingScheduleSection(
                        meetings = meetings,
                        meetingsLoading = meetingsLoading,
                        activeMeetingId = activeMeetingId,
                        activeMeetingCode = activeMeetingCode,
                        actionBusy = actionBusy,
                        onNewSchedule = openCreateScheduleSheet,
                        onInspectMeeting = inspectMeetingItem,
                        onJoinMeeting = joinScheduledMeeting
                    )
                }
            }
        }
        }
    }

    activeSheet?.let { sheet ->
        val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)
        ModalBottomSheet(
            onDismissRequest = { activeSheet = null },
            sheetState = sheetState,
            windowInsets = WindowInsets.statusBars,
            dragHandle = if (hasCompactImeViewport()) null else { { BottomSheetDefaults.DragHandle() } },
            containerColor = p.surface,
            contentColor = p.text
        ) {
            val isAssistantSheet = sheet == HomeSheet.Assistant
            val isActiveSessionsSheet = sheet == HomeSheet.ActiveSessions
            val usesInnerScroll = isAssistantSheet || isActiveSessionsSheet
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .windowInsetsPadding(WindowInsets.navigationBars.union(WindowInsets.ime))
                    .then(
                        when {
                            isAssistantSheet -> Modifier.fillMaxHeight(0.86f)
                            isActiveSessionsSheet -> Modifier.fillMaxHeight(0.68f)
                            else -> Modifier
                        }
                    )
                    .cohavoraSemanticsRoot()
                    .then(
                        when (sheet) {
                            HomeSheet.Join -> Modifier.testTag(CohavoraTestTags.HOME_JOIN_SHEET)
                            HomeSheet.WirelessShare -> Modifier.testTag(CohavoraTestTags.HOME_WIRELESS_SHARE_SHEET)
                            else -> Modifier
                        }
                    )
                    .then(if (usesInnerScroll) Modifier else Modifier.verticalScroll(rememberScrollState()))
                    .padding(horizontal = 18.dp)
                    .padding(bottom = 18.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                when (sheet) {
                    HomeSheet.Join -> {
                        Text(
                            tr(S.home_join_sheet_title),
                            fontWeight = FontWeight.Bold,
                            fontSize = 16.sp,
                            color = p.text
                        )
                        OutlinedTextField(
                            value = joinCode,
                            onValueChange = {
                                joinCode = it
                                joinSheetError = null
                            },
                            modifier = Modifier
                                .fillMaxWidth()
                                .testTag(CohavoraTestTags.HOME_JOIN_CODE_INPUT),
                            label = { Text(tr(S.home_meeting_code_label)) },
                            placeholder = { Text(tr(S.home_join_code_placeholder)) },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
                        OutlinedTextField(
                            value = joinPwd,
                            onValueChange = { joinPwd = it },
                            modifier = Modifier
                                .fillMaxWidth()
                                .testTag(CohavoraTestTags.HOME_JOIN_PASSWORD_INPUT),
                            label = { Text(tr(S.home_join_password_label)) },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
                        CohavoraCard(
                            modifier = Modifier.fillMaxWidth(),
                            cornerRadius = 16.dp,
                            contentPadding = PaddingValues(0.dp)
                        ) {
                            CohavoraSwitchRow(
                                tr(S.home_join_mic_on),
                                null,
                                joinMicOn,
                                { joinMicOn = it },
                                switchTag = CohavoraTestTags.HOME_JOIN_MIC_SWITCH
                            )
                            CohavoraSwitchRow(
                                tr(S.home_join_cam_on),
                                null,
                                joinCamOn,
                                { joinCamOn = it },
                                switchTag = CohavoraTestTags.HOME_JOIN_CAM_SWITCH
                            )
                            CohavoraSwitchRow(
                                tr(S.home_join_e2ee),
                                null,
                                joinE2ee,
                                { enabled ->
                                    joinE2ee = enabled
                                    joinSheetError = null
                                },
                                switchTag = CohavoraTestTags.HOME_JOIN_E2EE_SWITCH
                            )
                        }
                        if (joinE2ee) {
                            OutlinedTextField(
                                value = joinE2eeKey,
                                onValueChange = {
                                    joinE2eeKey = it.take(4096)
                                    joinSheetError = null
                                },
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .testTag(CohavoraTestTags.HOME_JOIN_E2EE_KEY_INPUT),
                                label = { Text(if (hasMeetingKey) tr(S.home_join_e2ee_key_optional) else tr(S.home_join_e2ee_key_required)) },
                                placeholder = { Text(tr(S.home_join_e2ee_key_placeholder)) },
                                visualTransformation = PasswordVisualTransformation(),
                                singleLine = true,
                                shape = RoundedCornerShape(14.dp)
                            )
                        }
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .testTag(CohavoraTestTags.HOME_JOIN_DIRECT_TOGGLE)
                                .clickable {
                                    joinDirectExpanded = !joinDirectExpanded
                                    joinSheetError = null
                                }
                                .padding(vertical = 4.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(6.dp)
                        ) {
                            Text(
                                text = tr(S.home_join_direct_toggle),
                                color = p.accent,
                                fontSize = 12.5.sp,
                                fontWeight = FontWeight.SemiBold
                            )
                            Icon(
                                imageVector = if (joinDirectExpanded) Icons.Rounded.ExpandLess else Icons.Rounded.ExpandMore,
                                contentDescription = null,
                                tint = p.accent,
                                modifier = Modifier.size(16.dp)
                            )
                        }
                        if (joinDirectExpanded) {
                            OutlinedTextField(
                                value = joinDirectUrl,
                                onValueChange = {
                                    joinDirectUrl = it
                                    joinSheetError = null
                                },
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .testTag(CohavoraTestTags.HOME_JOIN_DIRECT_URL_INPUT),
                                label = { Text(tr(S.home_join_direct_url_label)) },
                                placeholder = { Text(tr(S.home_join_direct_url_placeholder)) },
                                singleLine = true,
                                shape = RoundedCornerShape(14.dp)
                            )
                            OutlinedTextField(
                                value = joinDirectToken,
                                onValueChange = {
                                    joinDirectToken = it
                                    joinSheetError = null
                                },
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .testTag(CohavoraTestTags.HOME_JOIN_DIRECT_TOKEN_INPUT),
                                label = { Text(tr(S.home_join_direct_token_label)) },
                                placeholder = { Text(tr(S.home_join_direct_token_placeholder)) },
                                singleLine = true,
                                shape = RoundedCornerShape(14.dp)
                            )
                        }
                        if (!joinSheetError.isNullOrBlank()) {
                            Text(
                                text = joinSheetError!!,
                                color = p.danger,
                                fontSize = 12.sp,
                                fontWeight = FontWeight.SemiBold
                            )
                        }
                        CohavoraPrimaryButton(
                            text = tr(S.home_join_submit_btn),
                            onClick = {
                                val clean = normalizeMeetingId(joinCode)
                                val trimmedKey = joinE2eeKey.trim()
                                val trimmedDirectUrl = joinDirectUrl.trim()
                                val trimmedDirectToken = joinDirectToken.trim()
                                val useDirectLiveKit = joinDirectExpanded && trimmedDirectToken.isNotEmpty()
                                when {
                                    joinE2ee && trimmedKey.isEmpty() && !hasMeetingKey -> {
                                        joinSheetError = AppStrings.get(S.home_err_e2ee_key_required)
                                    }
                                    trimmedKey.isNotEmpty() &&
                                        (trimmedKey.length > 4096 || trimmedKey.any { it.code !in 0x20..0x7e }) -> {
                                        joinSheetError = AppStrings.get(S.home_err_e2ee_key_format)
                                    }
                                    useDirectLiveKit -> {
                                        if (trimmedDirectUrl.isEmpty()) {
                                            joinSheetError = AppStrings.get(S.home_err_direct_url_empty)
                                        } else {
                                            joinSheetError = null
                                            joinDirectToken = ""
                                            activeSheet = null
                                            onJoinDirectLiveKit(
                                                trimmedDirectUrl,
                                                trimmedDirectToken,
                                                clean.ifEmpty { "livekit_room" },
                                                joinMicOn,
                                                joinCamOn,
                                                joinE2ee,
                                                trimmedKey.ifEmpty { null }
                                            )
                                        }
                                    }
                                    isLocalOnlyGuest -> {
                                        joinDirectExpanded = true
                                        joinSheetError = AppStrings.get(S.home_err_offline_guest_requires_token)
                                    }
                                    clean.isEmpty() -> {
                                        joinSheetError = AppStrings.get(S.home_err_invalid_meeting_code)
                                    }
                                    else -> {
                                        joinSheetError = null
                                        activeSheet = null
                                        onJoinMeeting(
                                            clean,
                                            joinPwd,
                                            joinMicOn,
                                            joinCamOn,
                                            joinE2ee,
                                            trimmedKey.ifEmpty { null }
                                        )
                                    }
                                }
                            },
                            modifier = Modifier
                                .fillMaxWidth()
                                .testTag(CohavoraTestTags.HOME_JOIN_SUBMIT_BTN)
                        )
                    }

                    HomeSheet.WirelessShare -> {
                        Text(
                            tr(S.home_wireless_share_sheet_title),
                            fontWeight = FontWeight.Bold,
                            fontSize = 16.sp,
                            color = p.text
                        )
                        Text(
                            tr(S.home_wireless_share_sheet_subtitle),
                            color = p.textSub,
                            fontSize = 12.sp,
                            lineHeight = 17.sp
                        )
                        Text(
                            tr(S.home_wireless_share_join_section_title),
                            fontWeight = FontWeight.Bold,
                            fontSize = 13.5.sp,
                            color = p.text
                        )
                        OutlinedTextField(
                            value = wsCode,
                            onValueChange = {
                                wsCode = it
                                wsError = null
                            },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.home_meeting_code_label)) },
                            placeholder = { Text(tr(S.home_join_code_placeholder)) },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
                        OutlinedTextField(
                            value = wsPwd,
                            onValueChange = { wsPwd = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.home_join_password_label)) },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
                        CohavoraCard(
                            modifier = Modifier.fillMaxWidth(),
                            cornerRadius = 16.dp,
                            contentPadding = PaddingValues(0.dp)
                        ) {
                            CohavoraSwitchRow(
                                tr(S.home_join_mic_on),
                                null,
                                wsMicOn,
                                { wsMicOn = it }
                            )
                            CohavoraSwitchRow(
                                tr(S.home_join_e2ee),
                                null,
                                wsE2ee,
                                { enabled ->
                                    wsE2ee = enabled
                                    wsError = null
                                }
                            )
                        }
                        if (wsE2ee) {
                            OutlinedTextField(
                                value = wsE2eeKey,
                                onValueChange = {
                                    wsE2eeKey = it.take(4096)
                                    wsError = null
                                },
                                modifier = Modifier.fillMaxWidth(),
                                label = {
                                    Text(
                                        if (hasMeetingKey) tr(S.home_join_e2ee_key_optional)
                                        else tr(S.home_join_e2ee_key_required)
                                    )
                                },
                                placeholder = { Text(tr(S.home_join_e2ee_key_placeholder)) },
                                visualTransformation = PasswordVisualTransformation(),
                                singleLine = true,
                                shape = RoundedCornerShape(14.dp)
                            )
                        }
                        if (!wsError.isNullOrBlank()) {
                            Text(
                                text = wsError!!,
                                color = p.danger,
                                fontSize = 12.sp,
                                fontWeight = FontWeight.SemiBold
                            )
                        }
                        CohavoraPrimaryButton(
                            text = tr(S.home_wireless_share_join_btn),
                            icon = Icons.Rounded.ScreenShare,
                            enabled = !actionBusy,
                            onClick = {
                                val clean = normalizeMeetingId(wsCode)
                                val trimmedKey = wsE2eeKey.trim()
                                when {
                                    clean.isEmpty() -> {
                                        wsError = AppStrings.get(S.home_err_invalid_meeting_code)
                                    }
                                    wsE2ee && trimmedKey.isEmpty() && !hasMeetingKey -> {
                                        wsError = AppStrings.get(S.home_err_e2ee_key_required)
                                    }
                                    trimmedKey.isNotEmpty() &&
                                        (trimmedKey.length > 4096 || trimmedKey.any { it.code !in 0x20..0x7e }) -> {
                                        wsError = AppStrings.get(S.home_err_e2ee_key_format)
                                    }
                                    else -> {
                                        wsError = null
                                        wsE2eeKey = ""
                                        activeSheet = null
                                        onJoinMeetingAndWirelessShare(
                                            clean,
                                            wsPwd,
                                            wsMicOn,
                                            wsE2ee,
                                            trimmedKey,
                                        )
                                    }
                                }
                            },
                            modifier = Modifier
                                .fillMaxWidth()
                                .testTag(CohavoraTestTags.HOME_WIRELESS_SHARE_JOIN_BTN)
                        )
                        HorizontalDivider(color = p.border, modifier = Modifier.padding(vertical = 4.dp))
                        Text(
                            tr(S.home_wireless_share_quick_section_title),
                            fontWeight = FontWeight.Bold,
                            fontSize = 13.5.sp,
                            color = p.text
                        )
                        Text(
                            tr(S.home_wireless_share_quick_section_subtitle),
                            color = p.textSub,
                            fontSize = 12.sp,
                            lineHeight = 17.sp
                        )
                        if (defaultE2eeEnabled && !hasMeetingKey) {
                            Text(
                                text = tr(S.home_wireless_share_quick_e2ee_hint),
                                color = p.warning,
                                fontSize = 11.5.sp,
                                lineHeight = 16.sp
                            )
                        }
                        OutlinedButton(
                            onClick = {
                                wsError = null
                                wsE2eeKey = ""
                                activeSheet = null
                                onStartWirelessShareQuickMeeting()
                            },
                            enabled = !actionBusy,
                            modifier = Modifier
                                .fillMaxWidth()
                                .height(44.dp)
                                .testTag(CohavoraTestTags.HOME_WIRELESS_SHARE_QUICK_BTN),
                            shape = RoundedCornerShape(14.dp),
                            border = BorderStroke(1.dp, if (!actionBusy) p.accent else p.border),
                            colors = ButtonDefaults.outlinedButtonColors(
                                containerColor = p.surface,
                                contentColor = p.accent,
                                disabledContentColor = p.textMuted
                            )
                        ) {
                            Icon(Icons.Rounded.ScreenShare, contentDescription = null, modifier = Modifier.size(17.dp))
                            Spacer(Modifier.width(6.dp))
                            Text(tr(S.home_wireless_share_quick_btn), fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                        }
                    }

                    HomeSheet.Schedule -> {
                        val isEditing = editingMeetingId != null
                        Text(
                            if (isEditing) tr(S.home_edit_schedule_title) else tr(S.home_schedule_sheet_title),
                            fontWeight = FontWeight.Bold,
                            fontSize = 16.sp,
                            color = p.text
                        )
                        OutlinedTextField(
                            value = scheduleTitle,
                            onValueChange = { scheduleTitle = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.home_schedule_topic_label)) },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
                        Text(tr(S.home_schedule_delay_label), color = p.textSub, fontSize = 12.sp)
                        CohavoraPresetComboBox(
                            options = listOf(
                                "15" to tr(S.home_delay_15m),
                                "30" to tr(S.home_delay_30m),
                                "60" to tr(S.home_delay_1h),
                            ),
                            value = scheduleDelayMin,
                            customLabel = tr(S.home_combo_custom),
                            onSelect = { scheduleDelayMin = it },
                        ) {
                            OutlinedTextField(
                                value = scheduleDelayMin,
                                onValueChange = { scheduleDelayMin = it.filter(Char::isDigit).take(4) },
                                modifier = Modifier.fillMaxWidth(),
                                label = { Text(tr(S.home_schedule_delay_label)) },
                                singleLine = true,
                                shape = RoundedCornerShape(14.dp)
                            )
                        }
                        Text(tr(S.home_schedule_duration_label), color = p.textSub, fontSize = 12.sp)
                        CohavoraPresetComboBox(
                            options = listOf(30, 45, 60, 90).map { it.toString() to tr(S.home_duration_chip, it) },
                            value = scheduleDurationMin,
                            customLabel = tr(S.home_combo_custom),
                            onSelect = { scheduleDurationMin = it },
                        ) {
                            OutlinedTextField(
                                value = scheduleDurationMin,
                                onValueChange = { scheduleDurationMin = it.filter(Char::isDigit).take(3) },
                                modifier = Modifier.fillMaxWidth(),
                                label = { Text(tr(S.home_schedule_duration_label)) },
                                singleLine = true,
                                shape = RoundedCornerShape(14.dp)
                            )
                        }
                        Text(tr(S.home_repeat_label), color = p.textSub, fontSize = 12.sp)
                        CohavoraComboBox(
                            options = MeetingRepeatOption.entries.map { it.wire to it.label },
                            selected = scheduleRepeatType,
                            onSelect = { scheduleRepeatType = it },
                        )
                        OutlinedTextField(
                            value = schedulePwd,
                            onValueChange = {
                                schedulePwd = it
                                schedulePwdEdited = true
                            },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.home_schedule_password_label)) },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
                        val editingE2eeState = if (isEditing) {
                            meetings.firstOrNull {
                                normalizeMeetingId(it.id) == normalizeMeetingId(editingMeetingId.orEmpty())
                            }?.e2eeState
                        } else null
                        CohavoraCard(
                            containerColor = p.surfaceAlt,
                            cornerRadius = 14.dp,
                            contentPadding = PaddingValues(0.dp)
                        ) {
                            CohavoraSwitchRow(
                                title = tr(S.home_schedule_e2ee_title),
                                subtitle = tr(
                                    when {
                                        !isEditing -> S.home_schedule_e2ee_sub
                                        editingE2eeState == E2eePolicyState.UNKNOWN -> S.home_schedule_e2ee_unknown_sub
                                        else -> S.home_schedule_e2ee_locked_sub
                                    }
                                ),
                                checked = scheduleE2ee,
                                onCheckedChange = { checked ->
                                    if (!isEditing) {
                                        scheduleE2ee = checked
                                    }
                                },
                                switchTag = CohavoraTestTags.HOME_SCHEDULE_E2EE_SWITCH,
                                enabled = !isEditing
                            )
                        }
                        CohavoraCard(
                            containerColor = p.surfaceAlt,
                            cornerRadius = 14.dp,
                            contentPadding = PaddingValues(horizontal = 12.dp, vertical = 10.dp)
                        ) {
                            Row(
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .clickable { showInviteePicker = !showInviteePicker },
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.SpaceBetween
                            ) {
                                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                    Icon(Icons.Rounded.People, contentDescription = null, tint = p.accent, modifier = Modifier.size(18.dp))
                                    Text(
                                        tr(S.home_invite_participants_count, scheduleInviteeIds.size),
                                        color = p.text,
                                        fontWeight = FontWeight.SemiBold,
                                        fontSize = 13.sp
                                    )
                                }
                                Icon(
                                    if (showInviteePicker) Icons.Rounded.ExpandLess else Icons.Rounded.ExpandMore,
                                    contentDescription = null,
                                    tint = p.textSub
                                )
                            }
                            if (showInviteePicker) {
                                Spacer(Modifier.height(8.dp))
                                HorizontalDivider(color = p.border)
                                if (contacts.isEmpty()) {
                                    Spacer(Modifier.height(8.dp))
                                    Text(tr(S.home_no_contacts_available), color = p.textMuted, fontSize = 12.sp)
                                } else {
                                    LazyColumn(
                                        modifier = Modifier
                                            .fillMaxWidth()
                                            .heightIn(max = 220.dp)
                                    ) {
                                        items(contacts, key = { it.userId }) { contact ->
                                            val picked = contact.userId in scheduleInviteeIds
                                            Row(
                                                modifier = Modifier
                                                    .fillMaxWidth()
                                                    .clickable {
                                                        scheduleInviteeIds = if (picked) {
                                                            scheduleInviteeIds - contact.userId
                                                        } else {
                                                            scheduleInviteeIds + contact.userId
                                                        }
                                                    }
                                                    .padding(vertical = 4.dp),
                                                verticalAlignment = Alignment.CenterVertically,
                                                horizontalArrangement = Arrangement.SpaceBetween
                                            ) {
                                                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                                    AvatarCircle(contact.shortName, androidx.compose.ui.graphics.Color(contact.avatarColorHex), size = 28.dp)
                                                    Column {
                                                        Text(contact.name, color = p.text, fontSize = 12.5.sp, fontWeight = FontWeight.SemiBold)
                                                        Text(contact.department, color = p.textSub, fontSize = 11.sp)
                                                    }
                                                }
                                                Checkbox(
                                                    checked = picked,
                                                    onCheckedChange = { checked ->
                                                        scheduleInviteeIds = if (checked) {
                                                            (scheduleInviteeIds + contact.userId).distinct()
                                                        } else {
                                                            scheduleInviteeIds - contact.userId
                                                        }
                                                    }
                                                )
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        CohavoraPrimaryButton(
                            text = if (isEditing) tr(S.home_save_changes_btn) else tr(S.home_submit_schedule_btn),
                            onClick = {
                                val targetEditId = editingMeetingId
                                activeSheet = null
                                editingMeetingId = null
                                if (targetEditId != null) {
                                    editBaseline?.changes(
                                        scheduleTitle, scheduleDelayMin, scheduleDurationMin,
                                        schedulePwd.takeIf { schedulePwdEdited }, scheduleRepeatType, scheduleInviteeIds
                                    )?.let { onUpdateMeeting(targetEditId, it) }
                                    editBaseline = null
                                } else {
                                    val delay = scheduleDelayMin.toIntOrNull()?.coerceAtLeast(1) ?: 30
                                    val dur = scheduleDurationMin.toIntOrNull()?.coerceIn(15, 240) ?: 45
                                    onBookMeeting(scheduleTitle, delay, dur, schedulePwd, scheduleRepeatType, scheduleInviteeIds, scheduleE2ee)
                                }
                                schedulePwd = ""
                            },
                            modifier = Modifier.fillMaxWidth()
                        )
                    }

                    HomeSheet.MeetingDetail -> {
                        val detail = meetings.firstOrNull {
                            normalizeMeetingId(it.id) == normalizeMeetingId(inspectedMeetingId.orEmpty())
                        }
                        if (detail == null) {
                            Text(tr(S.home_meeting_not_found), color = p.text, fontWeight = FontWeight.Bold, fontSize = 15.sp)
                            CohavoraOutlineButton(tr(S.home_close_btn), onClick = { activeSheet = null }, modifier = Modifier.fillMaxWidth())
                        } else {
                            val normActiveId = activeMeetingId?.let(::normalizeMeetingId).orEmpty()
                            val normActiveCode = activeMeetingCode?.let(::normalizeMeetingId).orEmpty()
                            val normId = normalizeMeetingId(detail.id)
                            val normCode = normalizeMeetingId(detail.meetingCode)
                            val isLocalActive = (normActiveId.isNotEmpty() && (normId == normActiveId || normCode == normActiveId)) ||
                                (normActiveCode.isNotEmpty() && (normId == normActiveCode || normCode == normActiveCode))
                            val actionable = detail.status == ScheduleStatus.Live || detail.status == ScheduleStatus.Upcoming || detail.status == ScheduleStatus.Scheduled
                            val canManage = actionable && currentUserId.isNotBlank() &&
                                (currentUserId == detail.creatorUserId || currentUserId == detail.hostUserId)
                            val repeatOpt = MeetingRepeatOption.fromWire(detail.repeatType)
                            val confirmingCancel = cancelConfirmMeetingId == detail.id

                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                horizontalArrangement = Arrangement.SpaceBetween,
                                verticalAlignment = Alignment.CenterVertically
                            ) {
                                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                                    StatusBadgePill(
                                        text = when (detail.status) {
                                            ScheduleStatus.Live -> tr(S.home_meeting_status_live)
                                            ScheduleStatus.Upcoming -> tr(S.home_meeting_status_upcoming)
                                            ScheduleStatus.Scheduled -> tr(S.home_meeting_status_scheduled)
                                            ScheduleStatus.Unknown -> tr(S.home_meeting_status_unsupported)
                                            ScheduleStatus.Completed -> tr(S.home_meeting_status_completed)
                                        },
                                        tone = when (detail.status) {
                                            ScheduleStatus.Live -> BadgeTone.Success
                                            ScheduleStatus.Upcoming -> BadgeTone.Accent
                                            ScheduleStatus.Scheduled -> BadgeTone.Warning
                                            ScheduleStatus.Unknown -> BadgeTone.Warning
                                            ScheduleStatus.Completed -> BadgeTone.Warning
                                        }
                                    )
                                    if (detail.e2eeState == E2eePolicyState.ENABLED) {
                                        StatusBadgePill("E2EE", BadgeTone.Accent, Icons.Rounded.Lock)
                                    }
                                    if (repeatOpt != MeetingRepeatOption.None) {
                                        StatusBadgePill(repeatOpt.label, BadgeTone.Accent, Icons.Rounded.Repeat)
                                    }
                                }
                                TextButton(onClick = {
                                    val shareText = AppStrings.get(
                                        S.home_invite_share_template,
                                        detail.title,
                                        detail.meetingCode,
                                        detail.timeRange
                                    )
                                    val cm = context.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
                                    cm.setPrimaryClip(ClipData.newPlainText("CohavoraInvite", shareText))
                                    showLocalToast(AppStrings.get(S.home_copied_invite_toast))
                                }) {
                                    Icon(Icons.Rounded.ContentCopy, contentDescription = null, modifier = Modifier.size(14.dp))
                                    Spacer(Modifier.width(4.dp))
                                    Text(tr(S.home_copy_invite_btn), fontSize = 12.sp)
                                }
                            }

                            Text(detail.title, color = p.text, fontWeight = FontWeight.Bold, fontSize = 17.sp)

                            CohavoraCard(containerColor = p.surfaceAlt, cornerRadius = 14.dp, contentPadding = PaddingValues(12.dp)) {
                                DetailRow(tr(S.home_meeting_code_label), detail.meetingCode, monospace = true)
                                Spacer(Modifier.height(6.dp))
                                DetailRow(tr(S.home_detail_time_label), detail.timeRange)
                                Spacer(Modifier.height(6.dp))
                                DetailRow(tr(S.home_detail_host_label), detail.hostName)
                                Spacer(Modifier.height(6.dp))
                                DetailRow(tr(S.home_repeat_label), repeatOpt.label)
                                Spacer(Modifier.height(6.dp))
                                DetailRow(
                                    tr(S.home_detail_e2ee_label),
                                    when (detail.e2eeState) {
                                        E2eePolicyState.ENABLED -> tr(S.home_detail_e2ee_enabled)
                                        E2eePolicyState.DISABLED -> tr(S.home_detail_e2ee_disabled)
                                        E2eePolicyState.UNKNOWN -> tr(S.home_detail_e2ee_unknown)
                                    }
                                )
                                if (detail.password.isNotBlank()) {
                                    Spacer(Modifier.height(6.dp))
                                    DetailRow(tr(S.home_detail_password_label), detail.password, monospace = true)
                                }
                            }

                            if (detail.inviteeUserIds.isNotEmpty()) {
                                val resolvedNames = detail.inviteeUserIds.map { uid ->
                                    contacts.firstOrNull { it.userId == uid }?.name ?: uid
                                }
                                Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                                    Text(tr(S.home_detail_invitees_count, resolvedNames.size), color = p.textSub, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
                                    FlowRow(
                                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                                        verticalArrangement = Arrangement.spacedBy(6.dp)
                                    ) {
                                        resolvedNames.forEach { name ->
                                            StatusBadgePill(name, BadgeTone.Accent)
                                        }
                                    }
                                }
                            }

                            if (actionable) CohavoraPrimaryButton(
                                text = when {
                                    isLocalActive -> tr(S.home_detail_return_meeting)
                                    detail.status == ScheduleStatus.Live -> tr(S.home_btn_join_now)
                                    else -> tr(S.home_detail_enter_meeting)
                                },
                                icon = Icons.Rounded.Videocam,
                                onClick = {
                                    activeSheet = null
                                    requestJoinScheduledMeeting(detail)
                                },
                                modifier = Modifier.fillMaxWidth()
                            )

                            if (canManage) {
                                if (confirmingCancel) {
                                    CohavoraCard(
                                        containerColor = p.surfaceAlt,
                                        borderColor = p.danger,
                                        cornerRadius = 14.dp,
                                        contentPadding = PaddingValues(12.dp)
                                    ) {
                                        Text(tr(S.home_confirm_cancel_meeting_prompt), color = p.danger, fontWeight = FontWeight.Bold, fontSize = 13.sp)
                                        Spacer(Modifier.height(8.dp))
                                        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                            CohavoraOutlineButton(
                                                text = tr(S.home_keep_meeting_btn),
                                                onClick = { cancelConfirmMeetingId = null },
                                                modifier = Modifier.weight(1f)
                                            )
                                            Button(
                                                onClick = {
                                                    cancelConfirmMeetingId = null
                                                    activeSheet = null
                                                    onCancelMeeting(detail.id)
                                                },
                                                modifier = Modifier.weight(1f).height(44.dp),
                                                shape = RoundedCornerShape(14.dp),
                                                colors = ButtonDefaults.buttonColors(
                                                    containerColor = p.danger,
                                                    contentColor = androidx.compose.ui.graphics.Color.White
                                                )
                                            ) {
                                                Text(tr(S.home_confirm_cancel_btn), fontWeight = FontWeight.Bold)
                                            }
                                        }
                                    }
                                } else {
                                    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                        CohavoraOutlineButton(
                                            text = tr(S.home_edit_schedule_btn),
                                            icon = Icons.Rounded.Edit,
                                            onClick = { openEditScheduleSheet(detail) },
                                            modifier = Modifier.weight(1f)
                                        )
                                        CohavoraOutlineButton(
                                            text = tr(S.home_cancel_schedule_btn),
                                            icon = Icons.Rounded.DeleteOutline,
                                            onClick = { cancelConfirmMeetingId = detail.id },
                                            modifier = Modifier.weight(1f)
                                        )
                                    }
                                }
                            }
                        }
                    }

                    HomeSheet.ProfileEdit -> {
                        Text(
                            tr(S.home_edit_profile_title),
                            fontWeight = FontWeight.Bold,
                            fontSize = 16.sp,
                            color = p.text
                        )
                        OutlinedTextField(
                            value = profileNick,
                            onValueChange = { profileNick = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.home_profile_nickname_label)) },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
                        OutlinedTextField(
                            value = profileSig,
                            onValueChange = { profileSig = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.home_profile_signature_label)) },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
                        OutlinedTextField(
                            value = profileEmail,
                            onValueChange = { profileEmail = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.home_profile_email_label)) },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
                        OutlinedTextField(
                            value = profilePhone,
                            onValueChange = { profilePhone = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.home_profile_phone_label)) },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
                        CohavoraPrimaryButton(
                            text = tr(S.home_save_profile_btn),
                            icon = Icons.Rounded.Check,
                            onClick = {
                                if (profileNick.trim().isEmpty()) {
                                    showLocalToast(AppStrings.get(S.home_err_nickname_empty))
                                } else {
                                    activeSheet = null
                                    onUpdateProfile(profileNick, profileSig, profileEmail, profilePhone)
                                }
                            },
                            modifier = Modifier.fillMaxWidth()
                        )
                    }

                    HomeSheet.Assistant -> {
                        val resolvedProfileSummary = assistantProfileSummary.ifBlank {
                            if (aiAssistantConfigured) {
                                val onLabel = tr(S.home_toggle_on)
                                val offLabel = tr(S.home_toggle_off)
                                tr(
                                    S.home_assistant_config_summary,
                                    aiAssistantModel.trim(),
                                    if (aiAssistantAllowActions) onLabel else offLabel,
                                    if (aiAssistantAllowDirectory) onLabel else offLabel
                                )
                            } else {
                                ""
                            }
                        }
                        val useStructuredConversation = onSendLobbyAssistantPrompt != null ||
                            assistantConversation.messages.isNotEmpty() ||
                            assistantConversation.pendingActions.isNotEmpty() ||
                            assistantConversation.sessions.isNotEmpty() ||
                            assistantConversation.busy
                        val effectiveConversation = if (useStructuredConversation) {
                            assistantConversation
                        } else {
                            assistantConversation.copy(
                                messages = legacyAssistantMessages,
                                pendingActions = listOfNotNull(
                                    assistantState.pending?.let { preview ->
                                        CopilotPendingActionUi(
                                            pendingId = assistantState.pendingId,
                                            preview = preview,
                                            inMeeting = false,
                                        )
                                    }
                                ),
                                busy = assistantState.busy,
                            )
                        }

                        CopilotChatPanel(
                            title = tr(S.home_lobby_assistant_title),
                            inMeeting = false,
                            configured = aiAssistantConfigured,
                            profileSummary = resolvedProfileSummary,
                            conversation = effectiveConversation,
                            e2eeActive = false,
                            blockedReason = if (activeMeetingId != null) tr(S.home_assistant_paused_in_meeting) else null,
                            voiceInputState = voiceInputState,
                            voiceButtonTestTag = CohavoraTestTags.HOME_ASSISTANT_VOICE_BTN,
                            pendingImages = pendingAssistantImages,
                            onPickImages = onPickAssistantImages,
                            onRemovePendingImage = onRemovePendingAssistantImage,
                            onSendPrompt = { text, chips ->
                                val customSender = onSendLobbyAssistantPrompt
                                if (customSender != null) {
                                    customSender(text, chips)
                                } else {
                                    legacyAssistantMessages = legacyAssistantMessages + CopilotMessageUi(
                                        id = "lobby-user-${legacyAssistantNextMsgId++}",
                                        role = CopilotMessageRole.User,
                                        content = text,
                                        contextChips = chips,
                                    )
                                    onAskLobbyAssistant(
                                        aiAssistantEndpoint.trim(),
                                        aiAssistantModel.trim(),
                                        aiAssistantApiKey.trim(),
                                        text,
                                        aiAssistantAllowActions,
                                        aiAssistantAllowDirectory,
                                    )
                                }
                            },
                            onSendFollowup = onSendLobbyAssistantFollowup,
                            onStopGenerating = onCancelLobbyAssistant,
                            onResolvePendingAction = onResolveLobbyAssistantAction,
                            onChangeChatMode = onChangeAssistantChatMode,
                            onNewSession = {
                                legacyAssistantMessages = emptyList()
                                onNewAssistantSession()
                            },
                            onSelectSession = onSelectAssistantSession,
                            onRenameSession = onRenameAssistantSession,
                            onDeleteSession = onDeleteAssistantSession,
                            onClearSession = {
                                legacyAssistantMessages = emptyList()
                                onClearAssistantSession()
                            },
                            onExportSessionMarkdown = onExportAssistantMarkdown,
                            onRetryLastTurn = onRetryLastAssistantTurn,
                            onRegenerateMessage = onRegenerateAssistantMessage,
                            onEditAndResendMessage = onEditAndResendAssistantMessage,
                            onToggleVoiceInput = onToggleVoiceInput,
                            onCancelVoiceInput = onCancelVoiceInput,
                            onClearVoiceInputError = onClearVoiceInputError,
                            onOpenSettings = {
                                activeSheet = null
                                onOpenAiAssistantSettings()
                            },
                            onOpenVoiceSettings = {
                                activeSheet = null
                                onOpenAiVoiceSettings()
                            },
                            modifier = Modifier
                                .fillMaxWidth()
                                .weight(1f),
                        )
                    }
                    HomeSheet.ActiveSessions -> {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.SpaceBetween
                        ) {
                            Column(modifier = Modifier.weight(1f)) {
                                Text(tr(S.home_sessions_sheet_title), fontWeight = FontWeight.Bold, fontSize = 16.sp, color = p.text)
                                Text(tr(S.home_sessions_sheet_subtitle), fontSize = 12.sp, color = p.textSub)
                            }
                            TextButton(onClick = onRefreshActiveSessions, enabled = !activeSessionsLoading) {
                                Text(tr(S.home_sessions_refresh))
                            }
                        }
                        if (activeSessionsLoading && activeSessions.isEmpty()) {
                            Row(
                                modifier = Modifier.fillMaxWidth().padding(vertical = 24.dp),
                                horizontalArrangement = Arrangement.Center,
                                verticalAlignment = Alignment.CenterVertically
                            ) {
                                CircularProgressIndicator(color = p.accent, modifier = Modifier.size(20.dp), strokeWidth = 2.dp)
                                Spacer(Modifier.width(8.dp))
                                Text(tr(S.home_sessions_loading), color = p.textSub, fontSize = 13.sp)
                            }
                        } else if (activeSessions.isEmpty()) {
                            Text(tr(S.home_sessions_empty), color = p.textSub, fontSize = 13.sp, modifier = Modifier.padding(vertical = 12.dp))
                        } else {
                            LazyColumn(
                                modifier = Modifier.weight(1f).fillMaxWidth(),
                                verticalArrangement = Arrangement.spacedBy(8.dp)
                            ) {
                                items(activeSessions, key = { it.sessionId }) { item ->
                                    CohavoraCard(
                                        modifier = Modifier.fillMaxWidth(),
                                        contentPadding = PaddingValues(12.dp)
                                    ) {
                                        Row(
                                            modifier = Modifier.fillMaxWidth(),
                                            verticalAlignment = Alignment.CenterVertically,
                                            horizontalArrangement = Arrangement.SpaceBetween
                                        ) {
                                            Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(3.dp)) {
                                                val title = item.deviceName.ifBlank { tr(S.home_sessions_unknown_device) }
                                                Text(title, fontWeight = FontWeight.SemiBold, fontSize = 14.sp, color = p.text, maxLines = 1, overflow = TextOverflow.Ellipsis)
                                                val plat = formatSessionPlatformName(item.platform, item.platformGroup)
                                                val statusText = if (item.isCurrent || item.online) {
                                                    tr(S.home_sessions_status_online)
                                                } else {
                                                    tr(S.home_sessions_status_offline)
                                                }
                                                Text(
                                                    tr(S.home_sessions_meta, plat, statusText, formatSessionTimestamp(item.lastActiveAtMs)),
                                                    fontSize = 11.5.sp,
                                                    color = p.textSub,
                                                    maxLines = 1,
                                                    overflow = TextOverflow.Ellipsis
                                                )
                                            }
                                            Spacer(Modifier.width(8.dp))
                                            if (item.isCurrent) {
                                                StatusBadgePill(text = tr(S.home_sessions_current_badge), tone = BadgeTone.Success)
                                            } else {
                                                val busy = revokingSessionId == item.sessionId
                                                CohavoraOutlineButton(
                                                    text = tr(S.home_sessions_sign_out_btn),
                                                    height = 34.dp,
                                                    onClick = {
                                                        if (!busy) {
                                                            onRevokeRemoteSession(item.sessionId)
                                                        }
                                                    }
                                                )
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    pendingPasswordMeeting?.let { targetMeeting ->
        AlertDialog(
            onDismissRequest = {
                pendingPasswordMeeting = null
                pendingPasswordError = null
            },
            containerColor = p.surface,
            titleContentColor = p.text,
            textContentColor = p.textSub,
            title = {
                Text(
                    text = tr(S.home_schedule_pwd_dialog_title),
                    fontWeight = FontWeight.Bold,
                    fontSize = 16.sp
                )
            },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Text(
                        text = tr(
                            S.home_schedule_pwd_dialog_desc,
                            targetMeeting.title.ifBlank { targetMeeting.meetingCode }
                        ),
                        fontSize = 13.sp,
                        color = p.textSub
                    )
                    OutlinedTextField(
                        value = pendingMeetingPassword,
                        onValueChange = {
                            pendingMeetingPassword = it
                            pendingPasswordError = null
                        },
                        label = { Text(tr(S.home_schedule_pwd_input_label)) },
                        singleLine = true,
                        visualTransformation = PasswordVisualTransformation(),
                        isError = pendingPasswordError != null,
                        modifier = Modifier.fillMaxWidth()
                    )
                    pendingPasswordError?.let { err ->
                        Text(err, color = p.danger, fontSize = 12.sp)
                    }
                }
            },
            confirmButton = {
                TextButton(
                    onClick = {
                        val trimmedPwd = pendingMeetingPassword.trim()
                        if (trimmedPwd.isEmpty()) {
                            pendingPasswordError = AppStrings.get(S.home_schedule_pwd_empty_err)
                        } else {
                            val targetId = targetMeeting.id.ifBlank { targetMeeting.meetingCode }
                            pendingPasswordMeeting = null
                            pendingMeetingPassword = ""
                            pendingPasswordError = null
                            onJoinMeeting(targetId, trimmedPwd, null, null, null, null)
                        }
                    }
                ) {
                    Text(tr(S.home_schedule_pwd_join_btn), color = p.accent, fontWeight = FontWeight.Bold)
                }
            },
            dismissButton = {
                TextButton(
                    onClick = {
                        pendingPasswordMeeting = null
                        pendingPasswordError = null
                    }
                ) {
                    Text(tr(S.home_schedule_pwd_cancel_btn), color = p.textSub)
                }
            }
        )
    }
}

private fun formatSessionTimestamp(tsMs: Long): String {
    if (tsMs <= 0L) return "--"
    return SimpleDateFormat("MM-dd HH:mm", Locale.getDefault()).format(Date(tsMs))
}

@Composable
private fun HomeHeroCard(
    actionBusy: Boolean,
    onCreateImmediateMeeting: () -> Unit,
    onOpenJoinSheet: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    CohavoraHeroCard {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text(tr(S.home_hero_badge), color = p.accent, fontSize = 11.sp, fontWeight = FontWeight.Bold)
                Spacer(Modifier.height(2.dp))
                Text(tr(S.home_hero_tagline), color = p.text, fontSize = 17.sp, fontWeight = FontWeight.Bold)
            }
            Spacer(Modifier.width(8.dp))
            if (actionBusy) {
                CircularProgressIndicator(color = p.accent, modifier = Modifier.size(20.dp), strokeWidth = 2.dp)
            } else {
                StatusBadgePill(text = tr(S.home_e2ee_ready), tone = BadgeTone.Success, icon = Icons.Rounded.Lock)
            }
        }
        Spacer(Modifier.height(14.dp))
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            CohavoraPrimaryButton(
                text = tr(S.home_quick_meeting),
                icon = Icons.Rounded.Videocam,
                onClick = { if (!actionBusy) onCreateImmediateMeeting() },
                height = 42.dp,
                modifier = Modifier
                    .weight(1f)
                    .testTag(CohavoraTestTags.HOME_QUICK_MEETING_BTN)
            )
            CohavoraOutlineButton(
                text = tr(S.home_join_by_id),
                icon = Icons.Rounded.Add,
                onClick = onOpenJoinSheet,
                height = 42.dp,
                modifier = Modifier
                    .weight(1f)
                    .testTag(CohavoraTestTags.HOME_JOIN_MEETING_BTN)
            )
        }
    }
}

@Composable
private fun HomeQuickActionsRow(
    onOpenScheduleSheet: () -> Unit,
    onOpenShare: () -> Unit
) {
    // Two equal-width action pills (Schedule Meeting / Wireless Share)
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(10.dp)
    ) {
        HomeActionPill(
            label = tr(S.home_schedule_pill),
            icon = Icons.Rounded.CalendarMonth,
            onClick = onOpenScheduleSheet,
            modifier = Modifier.weight(1f)
        )
        HomeActionPill(
            label = tr(S.home_wireless_share),
            icon = Icons.Rounded.ScreenShare,
            onClick = onOpenShare,
            modifier = Modifier
                .weight(1f)
                .testTag(CohavoraTestTags.HOME_WIRELESS_SHARE_BTN)
        )
    }
}

@Composable
private fun HomeAssistantEntryCard(
    assistantState: MeetingAssistantUi,
    assistantConversation: CopilotConversationUiState,
    onClick: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val hasPendingConfirm = assistantConversation.pendingActions.isNotEmpty() || assistantState.pending != null
    val isAssistantBusy = assistantConversation.busy || assistantState.busy
    val badgeText = when {
        hasPendingConfirm -> tr(S.home_status_pending_confirm)
        isAssistantBusy -> tr(S.home_status_processing)
        assistantConversation.messages.isNotEmpty() -> tr(S.home_assistant_active_msgs, assistantConversation.messages.size)
        else -> tr(S.home_action_open)
    }
    CohavoraCard(
        modifier = Modifier.fillMaxWidth(),
        cornerRadius = 16.dp,
        onClick = onClick,
        contentPadding = PaddingValues(horizontal = 14.dp, vertical = 12.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Row(
                modifier = Modifier.weight(1f),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                Box(
                    modifier = Modifier
                        .size(34.dp)
                        .clip(CircleShape)
                        .background(p.accentSoft),
                    contentAlignment = Alignment.Center
                ) {
                    Icon(Icons.Rounded.SmartToy, contentDescription = null, tint = p.accent, modifier = Modifier.size(18.dp))
                }
                Column(modifier = Modifier.weight(1f)) {
                    Text(tr(S.home_ai_assistant), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                    Text(
                        tr(S.home_assistant_card_subtitle),
                        color = p.textSub,
                        fontSize = 11.5.sp,
                        lineHeight = 15.sp,
                        maxLines = 2,
                        overflow = TextOverflow.Ellipsis
                    )
                }
            }
            Spacer(Modifier.width(8.dp))
            StatusBadgePill(
                text = badgeText,
                tone = if (hasPendingConfirm) BadgeTone.Warning else BadgeTone.Accent
            )
        }
    }
}

@OptIn(ExperimentalFoundationApi::class)
private fun LazyListScope.upcomingScheduleSection(
    meetings: List<MeetingScheduleItem>,
    meetingsLoading: Boolean,
    activeMeetingId: String?,
    activeMeetingCode: String?,
    actionBusy: Boolean,
    onNewSchedule: () -> Unit,
    onInspectMeeting: (MeetingScheduleItem) -> Unit,
    onJoinMeeting: (String) -> Unit
) {
    item {
        val p = CohavoraThemeTokens.palette
        val isSimpleFx = LocalVisualEffectMode.current == VisualEffectMode.Simple
        val pillShape = RoundedCornerShape(999.dp)
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            Row(
                modifier = Modifier
                    .clip(pillShape)
                    .background(p.controlPillGlass)
                    .then(if (!isSimpleFx) Modifier.border(1.dp, p.glassBorder, pillShape) else Modifier)
                    .padding(horizontal = if (isSimpleFx) 0.dp else 10.dp, vertical = if (isSimpleFx) 0.dp else 4.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                Text(tr(S.home_upcoming_schedule_count, meetings.size), color = p.text, fontWeight = FontWeight.Bold, fontSize = 14.sp)
                if (meetingsLoading && meetings.isNotEmpty()) {
                    CircularProgressIndicator(color = p.accent, modifier = Modifier.size(14.dp), strokeWidth = 2.dp)
                }
            }
            Box(
                modifier = Modifier
                    .clip(pillShape)
                    .background(p.controlPillGlass)
                    .then(if (!isSimpleFx) Modifier.border(1.dp, p.glassBorder, pillShape) else Modifier)
                    .clickable(onClick = onNewSchedule)
                    .padding(horizontal = 10.dp, vertical = 5.dp)
            ) {
                Text(
                    tr(S.home_new_schedule_link),
                    color = p.accent,
                    fontSize = 12.sp,
                    fontWeight = FontWeight.SemiBold
                )
            }
        }
    }

    if (meetings.isEmpty()) {
        item(key = "home-schedule-empty-or-loading") {
            val p = CohavoraThemeTokens.palette
            val reduceMotion = rememberReduceMotionEnabled()
            Crossfade(
                targetState = meetingsLoading,
                animationSpec = if (reduceMotion) snap() else tween(150),
                label = "scheduleEmptyCrossfade"
            ) { isInitialLoading ->
                if (isInitialLoading) {
                    CohavoraShimmerSkeletonList(reduceMotion = reduceMotion)
                } else {
                    CohavoraCard(
                        modifier = Modifier.fillMaxWidth(),
                        containerColor = p.scheduleGlass,
                        cornerRadius = 16.dp,
                        contentPadding = PaddingValues(18.dp)
                    ) {
                        Text(tr(S.home_empty_meetings_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                        Spacer(Modifier.height(4.dp))
                        Text(tr(S.home_empty_meetings_hint), color = p.textSub, fontSize = 12.sp)
                    }
                }
            }
        }
    }

    items(meetings, key = { it.id }) { m ->
        Box(modifier = Modifier.animateItemPlacement()) {
            UpcomingMeetingCard(
                meeting = m,
                activeMeetingId = activeMeetingId,
                activeMeetingCode = activeMeetingCode,
                actionBusy = actionBusy,
                onInspect = { onInspectMeeting(m) },
                onJoin = onJoinMeeting
            )
        }
    }
}

@Composable
private fun CohavoraShimmerSkeletonList(reduceMotion: Boolean) {
    val p = CohavoraThemeTokens.palette
    val phaseState = remember { Animatable(-0.4f) }
    LaunchedEffect(reduceMotion) {
        if (!reduceMotion) {
            phaseState.snapTo(-0.4f)
            phaseState.animateTo(1.4f, tween(1150, easing = LinearEasing))
        }
    }
    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        repeat(3) {
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(82.dp)
                    .drawWithCache {
                        val radius = 16.dp.toPx()
                        val w = size.width
                        val h = size.height
                        val bandW = (w * 0.45f).coerceAtLeast(120f)
                        val staticBrush = Brush.horizontalGradient(listOf(p.surface, p.surface))
                        val shimmerColors = listOf(p.surface, p.surfaceAlt, p.surface)
                        onDrawBehind {
                            val brush = if (reduceMotion) {
                                staticBrush
                            } else {
                                val startX = phaseState.value * (w + bandW) - bandW
                                Brush.linearGradient(
                                    colors = shimmerColors,
                                    start = Offset(startX, 0f),
                                    end = Offset(startX + bandW, h * 0.45f)
                                )
                            }
                            drawRoundRect(
                                brush = brush,
                                cornerRadius = CornerRadius(radius, radius)
                            )
                        }
                    }
            )
        }
    }
}

@Composable
private fun UpcomingMeetingCard(
    meeting: MeetingScheduleItem,
    activeMeetingId: String?,
    activeMeetingCode: String?,
    actionBusy: Boolean,
    onInspect: () -> Unit,
    onJoin: (String) -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val tone = when (meeting.status) {
        ScheduleStatus.Live -> BadgeTone.Success
        ScheduleStatus.Upcoming -> BadgeTone.Accent
        ScheduleStatus.Scheduled -> BadgeTone.Warning
        ScheduleStatus.Unknown -> BadgeTone.Warning
        ScheduleStatus.Completed -> BadgeTone.Warning
    }
    val statusText = when (meeting.status) {
        ScheduleStatus.Live -> tr(S.home_meeting_status_live)
        ScheduleStatus.Upcoming -> tr(S.home_meeting_status_upcoming)
        ScheduleStatus.Scheduled -> tr(S.home_meeting_status_scheduled)
        ScheduleStatus.Unknown -> tr(S.home_meeting_status_unsupported)
        ScheduleStatus.Completed -> tr(S.home_meeting_status_completed)
    }
    val normItemId = normalizeMeetingId(meeting.id)
    val normItemCode = normalizeMeetingId(meeting.meetingCode)
    val normActiveId = activeMeetingId?.let(::normalizeMeetingId).orEmpty()
    val normActiveCode = activeMeetingCode?.let(::normalizeMeetingId).orEmpty()
    val isLocalActive = (normActiveId.isNotEmpty() && (normItemId == normActiveId || normItemCode == normActiveId)) ||
        (normActiveCode.isNotEmpty() && (normItemId == normActiveCode || normItemCode == normActiveCode))
    val targetJoinId = meeting.id.ifBlank { meeting.meetingCode }
    val actionable = meeting.status == ScheduleStatus.Live || meeting.status == ScheduleStatus.Upcoming || meeting.status == ScheduleStatus.Scheduled
    val showLocalActive = actionable && isLocalActive
    val canClickEntry = actionable && (isLocalActive || !actionBusy)
    val triggerEntry: () -> Unit = {
        if (canClickEntry) {
            onJoin(targetJoinId)
        }
    }
    CohavoraCard(
        modifier = Modifier.fillMaxWidth(),
        containerColor = p.scheduleGlass,
        cornerRadius = 18.dp,
        onClick = if (actionable) onInspect else null,
        contentPadding = PaddingValues(13.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    StatusBadgePill(statusText, tone)
                    if (meeting.e2eeState == E2eePolicyState.ENABLED) {
                        StatusBadgePill("E2EE", BadgeTone.Accent, Icons.Rounded.Lock)
                    }
                }
                Spacer(Modifier.height(6.dp))
                Text(
                    meeting.title,
                    color = p.text,
                    fontWeight = FontWeight.Bold,
                    fontSize = 13.5.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
                Spacer(Modifier.height(3.dp))
                Text(
                    tr(S.home_meeting_meta_line, meeting.timeRange, meeting.hostName, meeting.meetingCode),
                    color = p.textSub,
                    fontSize = 11.5.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
            }
            Spacer(Modifier.width(10.dp))
            Box(
                modifier = Modifier
                    .clip(RoundedCornerShape(999.dp))
                    .background(if (showLocalActive || meeting.status == ScheduleStatus.Live) p.accent else p.accentSoft)
                    .clickable(enabled = canClickEntry, onClick = triggerEntry)
                    .padding(horizontal = 13.dp, vertical = 7.dp)
            ) {
                Text(
                    text = when {
                        !actionable -> if (meeting.status == ScheduleStatus.Unknown) tr(S.home_meeting_status_unsupported) else tr(S.home_meeting_status_completed)
                        isLocalActive -> tr(S.home_btn_return_meeting)
                        meeting.status == ScheduleStatus.Live -> tr(S.home_btn_join_now)
                        else -> tr(S.home_btn_enter)
                    },
                    color = if (showLocalActive || meeting.status == ScheduleStatus.Live) p.onAccent else p.accent,
                    fontSize = 12.sp,
                    fontWeight = FontWeight.Bold
                )
            }
        }
    }
}

@Composable
private fun DetailRow(label: String, value: String, monospace: Boolean = false) {
    val p = CohavoraThemeTokens.palette
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text(label, color = p.textSub, fontSize = 12.sp)
        Text(
            text = value,
            color = p.text,
            fontSize = 12.5.sp,
            fontWeight = FontWeight.SemiBold,
            fontFamily = if (monospace) FontFamily.Monospace else FontFamily.Default
        )
    }
}

private fun formatSessionPlatformName(platform: String, platformGroup: String): String {
    return when (platform.trim().lowercase()) {
        "windows" -> "Windows"
        "macos" -> "macOS"
        "linux" -> "Linux"
        "android" -> "Android"
        "ios" -> "iOS"
        "harmonyos" -> "HarmonyOS"
        "web" -> "Web"
        "legacy" -> "Legacy"
        else -> platform.trim().ifBlank { platformGroup.trim().ifBlank { "-" } }
    }
}

@Composable
private fun CircleActionIcon(icon: ImageVector, desc: String, onClick: () -> Unit) {
    val p = CohavoraThemeTokens.palette
    val isSimpleFx = LocalVisualEffectMode.current == VisualEffectMode.Simple
    Surface(
        modifier = Modifier
            .size(36.dp)
            .clip(CircleShape)
            .clickable(onClick = onClick),
        shape = CircleShape,
        color = p.cardAltGlass,
        border = BorderStroke(1.dp, if (isSimpleFx) p.border else p.glassBorder)
    ) {
        Box(contentAlignment = Alignment.Center) {
            Icon(icon, contentDescription = desc, tint = p.text, modifier = Modifier.size(17.dp))
        }
    }
}

@Composable
private fun HomeActionPill(
    label: String,
    icon: ImageVector,
    onClick: () -> Unit,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val isSimpleFx = LocalVisualEffectMode.current == VisualEffectMode.Simple
    Surface(
        modifier = modifier
            .clip(RoundedCornerShape(999.dp))
            .clickable(onClick = onClick),
        shape = RoundedCornerShape(999.dp),
        color = p.cardGlass,
        border = BorderStroke(1.dp, if (isSimpleFx) p.border else p.glassBorder)
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 8.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.Center
        ) {
            Icon(icon, contentDescription = null, tint = p.accent, modifier = Modifier.size(15.dp))
            Spacer(Modifier.width(5.dp))
            Text(label, color = p.text, fontSize = 12.sp, fontWeight = FontWeight.SemiBold, maxLines = 1)
        }
    }
}
