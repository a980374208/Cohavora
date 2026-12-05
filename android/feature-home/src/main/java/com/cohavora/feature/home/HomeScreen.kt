// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.home

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import androidx.compose.foundation.BorderStroke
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
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material.icons.rounded.SmartToy
import androidx.compose.material.icons.rounded.Stop
import androidx.compose.material.icons.rounded.Videocam
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Checkbox
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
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
import com.cohavora.core.designsystem.CohavoraHeroCard
import com.cohavora.core.designsystem.CohavoraOutlineButton
import com.cohavora.core.designsystem.CohavoraPrimaryButton
import com.cohavora.core.designsystem.CohavoraSwitchRow
import com.cohavora.core.designsystem.CohavoraTestTags
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.StatusBadgePill
import com.cohavora.core.designsystem.cohavoraSemanticsRoot
import com.cohavora.core.designsystem.tr
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.ContactUi
import com.cohavora.core.model.MeetingAssistantUi
import com.cohavora.core.model.MeetingRepeatOption
import com.cohavora.core.model.MeetingScheduleItem
import com.cohavora.core.model.PresenceStatus
import com.cohavora.core.model.ScheduleStatus
import com.cohavora.core.model.UserProfileDetail
import com.cohavora.core.model.normalizeMeetingId
import kotlinx.coroutines.delay

private enum class HomeSheet { Join, Schedule, MeetingDetail, ProfileEdit, Assistant }

private data class LobbyAssistantMessage(
    val id: Long,
    val isUser: Boolean,
    val text: String,
)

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
    onBookMeeting: (
        title: String,
        delayMinutes: Int,
        durationMinutes: Int,
        password: String,
        repeatType: String,
        inviteeUserIds: List<String>
    ) -> Unit = { _, _, _, _, _, _ -> },
    onInspectMeeting: (meetingId: String) -> Unit = {},
    onUpdateMeeting: (
        meetingId: String,
        title: String,
        delayMinutes: Int,
        durationMinutes: Int,
        password: String,
        repeatType: String,
        inviteeUserIds: List<String>
    ) -> Unit = { _, _, _, _, _, _, _ -> },
    onCancelMeeting: (meetingId: String) -> Unit = {},
    onUpdateProfile: (nickname: String, signature: String, email: String, phone: String) -> Unit = { _, _, _, _ -> },
    onOpenShare: () -> Unit = {},
    onClearStatusMessage: () -> Unit = {},
    assistantState: MeetingAssistantUi = MeetingAssistantUi(),
    aiAssistantEndpoint: String = "",
    aiAssistantModel: String = "",
    aiAssistantApiKey: String = "",
    aiAssistantAllowActions: Boolean = false,
    aiAssistantAllowDirectory: Boolean = false,
    onOpenAiAssistantSettings: () -> Unit = {},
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
    bottomBarPadding: PaddingValues = PaddingValues(0.dp),
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val context = LocalContext.current

    var activeSheet by rememberSaveable { mutableStateOf<HomeSheet?>(null) }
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
    var joinSheetError by rememberSaveable { mutableStateOf<String?>(null) }
    val defaultScheduleTitle = tr(S.home_default_schedule_title)
    var scheduleTitle by rememberSaveable { mutableStateOf(defaultScheduleTitle) }
    var scheduleDelayMin by rememberSaveable { mutableStateOf("30") }
    var scheduleDurationMin by rememberSaveable { mutableStateOf("45") }
    var schedulePwd by rememberSaveable { mutableStateOf("") }
    var scheduleRepeatType by rememberSaveable { mutableStateOf("None") }
    var scheduleInviteeIds by rememberSaveable { mutableStateOf<List<String>>(emptyList()) }
    var showInviteePicker by rememberSaveable { mutableStateOf(false) }
    var editingMeetingId by rememberSaveable { mutableStateOf<String?>(null) }
    var inspectedMeetingId by rememberSaveable { mutableStateOf<String?>(null) }
    var cancelConfirmMeetingId by rememberSaveable { mutableStateOf<String?>(null) }
    var profileNick by rememberSaveable { mutableStateOf("") }
    var profileSig by rememberSaveable { mutableStateOf("") }
    var profileEmail by rememberSaveable { mutableStateOf("") }
    var profilePhone by rememberSaveable { mutableStateOf("") }
    var assistantPrompt by remember { mutableStateOf("") }
    var assistantMessages by remember { mutableStateOf<List<LobbyAssistantMessage>>(emptyList()) }
    var assistantNextMsgId by remember { mutableLongStateOf(1L) }
    var assistantSeenAnswerSeq by remember { mutableLongStateOf(0L) }

    LaunchedEffect(currentUserId) {
        assistantPrompt = ""
        assistantMessages = emptyList()
        assistantSeenAnswerSeq = assistantState.answerSeq
    }

    LaunchedEffect(activeMeetingId) {
        assistantMessages = emptyList()
        assistantSeenAnswerSeq = assistantState.answerSeq
        if (activeMeetingId != null && activeSheet == HomeSheet.Assistant) {
            activeSheet = null
        }
    }

    LaunchedEffect(assistantState.answerSeq, assistantState.answer) {
        val text = assistantState.answer?.takeIf { it.isNotBlank() } ?: return@LaunchedEffect
        if (assistantState.answerSeq > assistantSeenAnswerSeq) {
            assistantSeenAnswerSeq = assistantState.answerSeq
            assistantMessages = assistantMessages + LobbyAssistantMessage(
                id = assistantNextMsgId++,
                isUser = false,
                text = text,
            )
        }
    }

    val openCreateScheduleSheet: () -> Unit = {
        editingMeetingId = null
        scheduleTitle = AppStrings.get(S.home_default_schedule_title)
        scheduleDelayMin = "30"
        scheduleDurationMin = "45"
        schedulePwd = ""
        scheduleRepeatType = "None"
        scheduleInviteeIds = emptyList()
        showInviteePicker = false
        activeSheet = HomeSheet.Schedule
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
        showInviteePicker = item.inviteeUserIds.isNotEmpty()
        activeSheet = HomeSheet.Schedule
    }

    val openProfileSheet: () -> Unit = {
        profileNick = userProfile.nickname.ifBlank { userName }
        profileSig = userProfile.signature
        profileEmail = userProfile.email
        profilePhone = userProfile.phone
        activeSheet = HomeSheet.ProfileEdit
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

    Column(
        modifier = modifier
            .fillMaxSize()
            .testTag(CohavoraTestTags.HOME_SCREEN)
            .background(p.bg)
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .background(p.surface.copy(alpha = 0.88f))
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
                    modifier = Modifier
                        .clip(CircleShape)
                        .clickable(onClick = openProfileSheet)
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
                            .background(p.surfaceAlt)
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

        LazyColumn(
            modifier = Modifier
                .fillMaxWidth()
                .weight(1f),
            contentPadding = PaddingValues(
                start = 16.dp,
                end = 16.dp,
                top = 12.dp,
                bottom = bottomBarPadding.calculateBottomPadding() + 14.dp
            ),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            item {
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
                            onClick = openJoinSheet,
                            height = 42.dp,
                            modifier = Modifier
                                .weight(1f)
                                .testTag(CohavoraTestTags.HOME_JOIN_MEETING_BTN)
                        )
                    }
                }
            }

            // Two equal-width action pills (Schedule Meeting / Wireless Share)
            item {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(10.dp)
                ) {
                    HomeActionPill(
                        label = tr(S.home_schedule_pill),
                        icon = Icons.Rounded.CalendarMonth,
                        onClick = openCreateScheduleSheet,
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

            item {
                CohavoraCard(
                    modifier = Modifier.fillMaxWidth(),
                    cornerRadius = 16.dp,
                    onClick = { activeSheet = HomeSheet.Assistant },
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
                            text = if (assistantState.pending != null) tr(S.home_status_pending_confirm) else if (assistantState.busy) tr(S.home_status_processing) else tr(S.home_action_open),
                            tone = if (assistantState.pending != null) BadgeTone.Warning else BadgeTone.Accent
                        )
                    }
                }
            }

            item {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        Text(tr(S.home_upcoming_schedule_count, meetings.size), color = p.text, fontWeight = FontWeight.Bold, fontSize = 14.sp)
                        if (meetingsLoading) {
                            CircularProgressIndicator(color = p.accent, modifier = Modifier.size(14.dp), strokeWidth = 2.dp)
                        }
                    }
                    Text(
                        tr(S.home_new_schedule_link),
                        color = p.accent,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.SemiBold,
                        modifier = Modifier.clickable(onClick = openCreateScheduleSheet)
                    )
                }
            }

            if (meetings.isEmpty() && !meetingsLoading) {
                item {
                    CohavoraCard(
                        modifier = Modifier.fillMaxWidth(),
                        cornerRadius = 16.dp,
                        contentPadding = PaddingValues(18.dp)
                    ) {
                        Text(tr(S.home_empty_meetings_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                        Spacer(Modifier.height(4.dp))
                        Text(tr(S.home_empty_meetings_hint), color = p.textSub, fontSize = 12.sp)
                    }
                }
            }

            items(meetings, key = { it.id }) { m ->
                val tone = when (m.status) {
                    ScheduleStatus.Live -> BadgeTone.Success
                    ScheduleStatus.Upcoming -> BadgeTone.Accent
                    ScheduleStatus.Scheduled -> BadgeTone.Warning
                }
                val statusText = when (m.status) {
                    ScheduleStatus.Live -> tr(S.home_meeting_status_live)
                    ScheduleStatus.Upcoming -> tr(S.home_meeting_status_upcoming)
                    ScheduleStatus.Scheduled -> tr(S.home_meeting_status_scheduled)
                }
                val normItemId = normalizeMeetingId(m.id)
                val normItemCode = normalizeMeetingId(m.meetingCode)
                val normActiveId = activeMeetingId?.let(::normalizeMeetingId).orEmpty()
                val normActiveCode = activeMeetingCode?.let(::normalizeMeetingId).orEmpty()
                val isLocalActive = (normActiveId.isNotEmpty() && (normItemId == normActiveId || normItemCode == normActiveId)) ||
                    (normActiveCode.isNotEmpty() && (normItemId == normActiveCode || normItemCode == normActiveCode))
                val targetJoinId = m.id.ifBlank { m.meetingCode }
                val canClickEntry = isLocalActive || !actionBusy
                val triggerEntry: () -> Unit = {
                    if (canClickEntry) {
                        onJoinMeeting(targetJoinId, "", null, null, null, null)
                    }
                }
                CohavoraCard(
                    modifier = Modifier.fillMaxWidth(),
                    cornerRadius = 18.dp,
                    onClick = {
                        inspectedMeetingId = m.id
                        cancelConfirmMeetingId = null
                        onInspectMeeting(m.id)
                        activeSheet = HomeSheet.MeetingDetail
                    },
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
                                if (m.e2eeEnabled) {
                                    StatusBadgePill("E2EE", BadgeTone.Accent, Icons.Rounded.Lock)
                                }
                            }
                            Spacer(Modifier.height(6.dp))
                            Text(
                                m.title,
                                color = p.text,
                                fontWeight = FontWeight.Bold,
                                fontSize = 13.5.sp,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis
                            )
                            Spacer(Modifier.height(3.dp))
                            Text(
                                tr(S.home_meeting_meta_line, m.timeRange, m.hostName, m.meetingCode),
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
                                .background(if (isLocalActive || m.status == ScheduleStatus.Live) p.accent else p.accentSoft)
                                .clickable(enabled = canClickEntry, onClick = triggerEntry)
                                .padding(horizontal = 13.dp, vertical = 7.dp)
                        ) {
                            Text(
                                text = when {
                                    isLocalActive -> tr(S.home_btn_return_meeting)
                                    m.status == ScheduleStatus.Live -> tr(S.home_btn_join_now)
                                    else -> tr(S.home_btn_enter)
                                },
                                color = if (isLocalActive || m.status == ScheduleStatus.Live) p.onAccent else p.accent,
                                fontSize = 12.sp,
                                fontWeight = FontWeight.Bold
                            )
                        }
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
            containerColor = p.surface,
            contentColor = p.text
        ) {
            val isAssistantSheet = sheet == HomeSheet.Assistant
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .then(if (isAssistantSheet) Modifier.fillMaxHeight(0.86f) else Modifier)
                    .cohavoraSemanticsRoot()
                    .then(
                        if (sheet == HomeSheet.Join) Modifier.testTag(CohavoraTestTags.HOME_JOIN_SHEET)
                        else Modifier
                    )
                    .windowInsetsPadding(WindowInsets.navigationBars.union(WindowInsets.ime))
                    .then(if (isAssistantSheet) Modifier else Modifier.verticalScroll(rememberScrollState()))
                    .padding(horizontal = 18.dp)
                    .padding(bottom = 18.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                when (sheet) {
                    HomeSheet.Join -> {
                        Text(tr(S.home_join_sheet_title), fontWeight = FontWeight.Bold, fontSize = 16.sp, color = p.text)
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
                                when {
                                    clean.isEmpty() -> {
                                        joinSheetError = AppStrings.get(S.home_err_invalid_meeting_code)
                                    }
                                    joinE2ee && trimmedKey.isEmpty() && !hasMeetingKey -> {
                                        joinSheetError = AppStrings.get(S.home_err_e2ee_key_required)
                                    }
                                    trimmedKey.isNotEmpty() &&
                                        (trimmedKey.length > 4096 || trimmedKey.any { it.code !in 0x20..0x7e }) -> {
                                        joinSheetError = AppStrings.get(S.home_err_e2ee_key_format)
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

                    HomeSheet.Schedule -> {
                        val isEditing = editingMeetingId != null
                        Text(if (isEditing) tr(S.home_edit_schedule_title) else tr(S.home_schedule_sheet_title), fontWeight = FontWeight.Bold, fontSize = 16.sp, color = p.text)
                        OutlinedTextField(
                            value = scheduleTitle,
                            onValueChange = { scheduleTitle = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.home_schedule_topic_label)) },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
                        FlowRow(
                            horizontalArrangement = Arrangement.spacedBy(6.dp),
                            verticalArrangement = Arrangement.spacedBy(6.dp)
                        ) {
                            listOf(
                                "15" to tr(S.home_delay_15m),
                                "30" to tr(S.home_delay_30m),
                                "60" to tr(S.home_delay_1h)
                            ).forEach { (mins, label) ->
                                val picked = scheduleDelayMin == mins
                                Box(
                                    modifier = Modifier
                                        .clip(RoundedCornerShape(999.dp))
                                        .background(if (picked) p.accentSoft else p.surfaceAlt)
                                        .border(1.dp, if (picked) p.accent else p.border, RoundedCornerShape(999.dp))
                                        .clickable { scheduleDelayMin = mins }
                                        .padding(horizontal = 10.dp, vertical = 5.dp)
                                ) {
                                    Text(label, color = if (picked) p.accent else p.textSub, fontSize = 11.5.sp, fontWeight = FontWeight.SemiBold)
                                }
                            }
                            listOf(30, 45, 60, 90).forEach { mins ->
                                val minsStr = mins.toString()
                                val picked = scheduleDurationMin == minsStr
                                Box(
                                    modifier = Modifier
                                        .clip(RoundedCornerShape(999.dp))
                                        .background(if (picked) p.accentSoft else p.surfaceAlt)
                                        .border(1.dp, if (picked) p.accent else p.border, RoundedCornerShape(999.dp))
                                        .clickable { scheduleDurationMin = minsStr }
                                        .padding(horizontal = 10.dp, vertical = 5.dp)
                                ) {
                                    Text(tr(S.home_duration_chip, mins), color = if (picked) p.accent else p.textSub, fontSize = 11.5.sp, fontWeight = FontWeight.SemiBold)
                                }
                            }
                        }
                        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            OutlinedTextField(
                                value = scheduleDelayMin,
                                onValueChange = { scheduleDelayMin = it.filter(Char::isDigit).take(4) },
                                modifier = Modifier.weight(1f),
                                label = { Text(tr(S.home_schedule_delay_label)) },
                                singleLine = true,
                                shape = RoundedCornerShape(14.dp)
                            )
                            OutlinedTextField(
                                value = scheduleDurationMin,
                                onValueChange = { scheduleDurationMin = it.filter(Char::isDigit).take(3) },
                                modifier = Modifier.weight(1f),
                                label = { Text(tr(S.home_schedule_duration_label)) },
                                singleLine = true,
                                shape = RoundedCornerShape(14.dp)
                            )
                        }
                        Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                            Text(tr(S.home_repeat_label), color = p.textSub, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
                            FlowRow(
                                horizontalArrangement = Arrangement.spacedBy(8.dp),
                                verticalArrangement = Arrangement.spacedBy(6.dp)
                            ) {
                                MeetingRepeatOption.entries.forEach { opt ->
                                    val selected = scheduleRepeatType.equals(opt.wire, ignoreCase = true)
                                    Box(
                                        modifier = Modifier
                                            .clip(RoundedCornerShape(999.dp))
                                            .background(if (selected) p.accent else p.surfaceAlt)
                                            .border(1.dp, if (selected) p.accent else p.border, RoundedCornerShape(999.dp))
                                            .clickable { scheduleRepeatType = opt.wire }
                                            .padding(horizontal = 12.dp, vertical = 6.dp)
                                    ) {
                                        Text(
                                            text = opt.label,
                                            color = if (selected) p.onAccent else p.textSub,
                                            fontSize = 12.sp,
                                            fontWeight = FontWeight.SemiBold
                                        )
                                    }
                                }
                            }
                        }
                        OutlinedTextField(
                            value = schedulePwd,
                            onValueChange = { schedulePwd = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.home_schedule_password_label)) },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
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
                                    contacts.forEach { contact ->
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
                        CohavoraPrimaryButton(
                            text = if (isEditing) tr(S.home_save_changes_btn) else tr(S.home_submit_schedule_btn),
                            onClick = {
                                val delay = scheduleDelayMin.toIntOrNull()?.coerceAtLeast(1) ?: 30
                                val dur = scheduleDurationMin.toIntOrNull()?.coerceIn(15, 240) ?: 45
                                val targetEditId = editingMeetingId
                                activeSheet = null
                                editingMeetingId = null
                                if (targetEditId != null) {
                                    onUpdateMeeting(targetEditId, scheduleTitle, delay, dur, schedulePwd, scheduleRepeatType, scheduleInviteeIds)
                                } else {
                                    onBookMeeting(scheduleTitle, delay, dur, schedulePwd, scheduleRepeatType, scheduleInviteeIds)
                                }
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
                            val canManage = currentUserId.isNotBlank() &&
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
                                        },
                                        tone = when (detail.status) {
                                            ScheduleStatus.Live -> BadgeTone.Success
                                            ScheduleStatus.Upcoming -> BadgeTone.Accent
                                            ScheduleStatus.Scheduled -> BadgeTone.Warning
                                        }
                                    )
                                    if (detail.e2eeEnabled) {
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

                            CohavoraPrimaryButton(
                                text = when {
                                    isLocalActive -> tr(S.home_detail_return_meeting)
                                    detail.status == ScheduleStatus.Live -> tr(S.home_btn_join_now)
                                    else -> tr(S.home_detail_enter_meeting)
                                },
                                icon = Icons.Rounded.Videocam,
                                onClick = {
                                    val targetId = detail.id.ifBlank { detail.meetingCode }
                                    activeSheet = null
                                    onJoinMeeting(targetId, detail.password, null, null, null, null)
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
                        Text(tr(S.home_edit_profile_title), fontWeight = FontWeight.Bold, fontSize = 16.sp, color = p.text)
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
                        val endpointConfigured = aiAssistantEndpoint.isNotBlank() &&
                            aiAssistantModel.isNotBlank() &&
                            aiAssistantApiKey.isNotBlank()
                        val lobbyBlockedReason = if (activeMeetingId != null) {
                            tr(S.home_assistant_paused_in_meeting)
                        } else {
                            null
                        }
                        val canInteract = lobbyBlockedReason == null
                        val navigateToAiSettings: () -> Unit = {
                            activeSheet = null
                            onOpenAiAssistantSettings()
                        }

                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                Icon(Icons.Rounded.SmartToy, contentDescription = null, tint = p.accent, modifier = Modifier.size(20.dp))
                                Text(tr(S.home_lobby_assistant_title), fontWeight = FontWeight.Bold, fontSize = 16.sp, color = p.text)
                                StatusBadgePill(
                                    text = when {
                                        activeMeetingId != null -> tr(S.home_assistant_status_paused)
                                        endpointConfigured -> tr(S.home_assistant_status_configured)
                                        else -> tr(S.home_assistant_status_unconfigured)
                                    },
                                    tone = when {
                                        activeMeetingId != null -> BadgeTone.Warning
                                        endpointConfigured -> BadgeTone.Success
                                        else -> BadgeTone.Accent
                                    }
                                )
                            }
                            Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                                if (assistantMessages.isNotEmpty() && !assistantState.busy) {
                                    TextButton(onClick = { assistantMessages = emptyList() }) {
                                        Text(tr(S.home_clear_btn), fontSize = 12.sp, color = p.textSub)
                                    }
                                }
                                TextButton(onClick = navigateToAiSettings) {
                                    Icon(Icons.Rounded.Settings, contentDescription = null, modifier = Modifier.size(15.dp))
                                    Spacer(Modifier.width(4.dp))
                                    Text(tr(S.home_settings_btn), fontSize = 12.sp)
                                }
                            }
                        }

                        if (lobbyBlockedReason != null) {
                            CohavoraCard(
                                containerColor = p.warningSoft,
                                borderColor = p.warning,
                                cornerRadius = 14.dp,
                                contentPadding = PaddingValues(12.dp)
                            ) {
                                Text(lobbyBlockedReason, color = p.text, fontSize = 12.5.sp, lineHeight = 18.sp)
                            }
                        } else if (!endpointConfigured) {
                            CohavoraCard(
                                containerColor = p.accentSoft,
                                borderColor = p.accent,
                                cornerRadius = 14.dp,
                                contentPadding = PaddingValues(12.dp)
                            ) {
                                Text(tr(S.home_assistant_not_configured_title), color = p.accent, fontWeight = FontWeight.Bold, fontSize = 13.sp)
                                Spacer(Modifier.height(4.dp))
                                Text(
                                    tr(S.home_assistant_not_configured_desc),
                                    color = p.text,
                                    fontSize = 12.sp,
                                    lineHeight = 17.sp
                                )
                                Spacer(Modifier.height(8.dp))
                                CohavoraOutlineButton(
                                    text = tr(S.home_go_to_settings_btn),
                                    icon = Icons.Rounded.Settings,
                                    onClick = navigateToAiSettings,
                                    height = 38.dp,
                                    modifier = Modifier.fillMaxWidth()
                                )
                            }
                        } else {
                            CohavoraCard(
                                containerColor = p.surfaceAlt,
                                cornerRadius = 12.dp,
                                onClick = navigateToAiSettings,
                                contentPadding = PaddingValues(horizontal = 12.dp, vertical = 9.dp)
                            ) {
                                Row(
                                    modifier = Modifier.fillMaxWidth(),
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.SpaceBetween
                                ) {
                                    val onLabel = tr(S.home_toggle_on)
                                    val offLabel = tr(S.home_toggle_off)
                                    Text(
                                        text = tr(
                                            S.home_assistant_config_summary,
                                            aiAssistantModel.trim(),
                                            if (aiAssistantAllowActions) onLabel else offLabel,
                                            if (aiAssistantAllowDirectory) onLabel else offLabel
                                        ),
                                        color = p.textSub,
                                        fontSize = 11.5.sp,
                                        maxLines = 1,
                                        overflow = TextOverflow.Ellipsis,
                                        modifier = Modifier.weight(1f)
                                    )
                                    Spacer(Modifier.width(8.dp))
                                    Text(
                                        text = tr(S.home_edit_link),
                                        color = p.accent,
                                        fontSize = 11.5.sp,
                                        fontWeight = FontWeight.SemiBold
                                    )
                                }
                            }
                        }

                        LazyColumn(
                            modifier = Modifier
                                .fillMaxWidth()
                                .weight(1f),
                            verticalArrangement = Arrangement.spacedBy(8.dp),
                            contentPadding = PaddingValues(vertical = 4.dp)
                        ) {
                            if (assistantMessages.isEmpty() && !assistantState.busy && assistantState.pending == null) {
                                item(key = "empty_hint") {
                                    CohavoraCard(
                                        containerColor = p.surfaceAlt,
                                        cornerRadius = 14.dp,
                                        contentPadding = PaddingValues(12.dp)
                                    ) {
                                        Text(tr(S.home_assistant_capabilities_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 12.5.sp)
                                        Spacer(Modifier.height(4.dp))
                                        Text(
                                            tr(S.home_assistant_capabilities_desc),
                                            color = p.textSub,
                                            fontSize = 12.sp,
                                            lineHeight = 18.sp
                                        )
                                    }
                                }
                            }

                            items(assistantMessages, key = { it.id }) { msg ->
                                Row(
                                    modifier = Modifier.fillMaxWidth(),
                                    horizontalArrangement = if (msg.isUser) Arrangement.End else Arrangement.Start
                                ) {
                                    CohavoraCard(
                                        modifier = Modifier.fillMaxWidth(0.92f),
                                        containerColor = if (msg.isUser) p.accentSoft else p.surfaceAlt,
                                        borderColor = if (msg.isUser) p.accent.copy(alpha = 0.45f) else p.border,
                                        cornerRadius = 14.dp,
                                        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 10.dp)
                                    ) {
                                        Text(
                                            text = if (msg.isUser) tr(S.home_assistant_sender_me) else tr(S.home_ai_assistant),
                                            color = if (msg.isUser) p.accent else p.textSub,
                                            fontSize = 11.sp,
                                            fontWeight = FontWeight.Bold
                                        )
                                        Spacer(Modifier.height(3.dp))
                                        Text(
                                            text = msg.text,
                                            color = p.text,
                                            fontSize = 12.5.sp,
                                            lineHeight = 18.sp
                                        )
                                    }
                                }
                            }

                            if (assistantState.busy) {
                                item(key = "assistant_busy") {
                                    CohavoraCard(
                                        containerColor = p.surfaceAlt,
                                        cornerRadius = 14.dp,
                                        contentPadding = PaddingValues(12.dp)
                                    ) {
                                        Row(
                                            verticalAlignment = Alignment.CenterVertically,
                                            horizontalArrangement = Arrangement.spacedBy(10.dp)
                                        ) {
                                            CircularProgressIndicator(
                                                color = p.accent,
                                                modifier = Modifier.size(16.dp),
                                                strokeWidth = 2.dp
                                            )
                                            Text(tr(S.home_assistant_processing), color = p.textSub, fontSize = 12.5.sp)
                                        }
                                    }
                                }
                            }

                            assistantState.pending?.let { pendingPreview ->
                                item(key = "assistant_pending_${assistantState.pendingId}") {
                                    CohavoraCard(
                                        containerColor = p.surfaceAlt,
                                        borderColor = p.warning,
                                        cornerRadius = 14.dp,
                                        contentPadding = PaddingValues(12.dp)
                                    ) {
                                        Text(tr(S.home_assistant_pending_action_title), color = p.warning, fontWeight = FontWeight.Bold, fontSize = 13.sp)
                                        Spacer(Modifier.height(6.dp))
                                        Text(pendingPreview, color = p.text, fontSize = 12.5.sp, lineHeight = 18.sp)
                                        Spacer(Modifier.height(10.dp))
                                        Row(
                                            modifier = Modifier.fillMaxWidth(),
                                            horizontalArrangement = Arrangement.spacedBy(8.dp)
                                        ) {
                                            CohavoraOutlineButton(
                                                text = tr(S.home_reject_btn),
                                                onClick = { onResolveLobbyAssistantAction(assistantState.pendingId, false) },
                                                height = 40.dp,
                                                modifier = Modifier.weight(1f)
                                            )
                                            CohavoraPrimaryButton(
                                                text = tr(S.home_approve_btn),
                                                icon = Icons.Rounded.Check,
                                                onClick = { onResolveLobbyAssistantAction(assistantState.pendingId, true) },
                                                height = 40.dp,
                                                modifier = Modifier.weight(1f)
                                            )
                                        }
                                    }
                                }
                            }
                        }

                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(8.dp)
                        ) {
                            OutlinedTextField(
                                value = assistantPrompt,
                                onValueChange = { if (it.length <= 2000) assistantPrompt = it },
                                modifier = Modifier.weight(1f),
                                enabled = canInteract && !assistantState.busy && assistantState.pending == null,
                                placeholder = { Text(tr(S.home_assistant_input_placeholder)) },
                                maxLines = 3,
                                shape = RoundedCornerShape(14.dp)
                            )
                            if (assistantState.busy) {
                                Button(
                                    onClick = onCancelLobbyAssistant,
                                    modifier = Modifier.height(48.dp),
                                    shape = RoundedCornerShape(14.dp),
                                    colors = ButtonDefaults.buttonColors(
                                        containerColor = p.danger,
                                        contentColor = androidx.compose.ui.graphics.Color.White
                                    ),
                                    contentPadding = PaddingValues(horizontal = 14.dp)
                                ) {
                                    Icon(Icons.Rounded.Stop, contentDescription = null, modifier = Modifier.size(17.dp))
                                    Spacer(Modifier.width(4.dp))
                                    Text(tr(S.home_stop_btn), fontWeight = FontWeight.Bold, fontSize = 13.sp)
                                }
                            } else {
                                CohavoraPrimaryButton(
                                    text = tr(S.home_send_btn),
                                    enabled = canInteract &&
                                        endpointConfigured &&
                                        assistantPrompt.isNotBlank() &&
                                        assistantState.pending == null,
                                    onClick = {
                                        val cleanPrompt = assistantPrompt.trim()
                                        if (cleanPrompt.isNotEmpty()) {
                                            assistantMessages = assistantMessages + LobbyAssistantMessage(
                                                id = assistantNextMsgId++,
                                                isUser = true,
                                                text = cleanPrompt,
                                            )
                                            assistantPrompt = ""
                                            onAskLobbyAssistant(
                                                aiAssistantEndpoint.trim(),
                                                aiAssistantModel.trim(),
                                                aiAssistantApiKey.trim(),
                                                cleanPrompt,
                                                aiAssistantAllowActions,
                                                aiAssistantAllowDirectory,
                                            )
                                        }
                                    },
                                    height = 48.dp
                                )
                            }
                        }
                    }
                }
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

@Composable
private fun CircleActionIcon(icon: ImageVector, desc: String, onClick: () -> Unit) {
    val p = CohavoraThemeTokens.palette
    Surface(
        modifier = Modifier
            .size(36.dp)
            .clip(CircleShape)
            .clickable(onClick = onClick),
        shape = CircleShape,
        color = p.surfaceAlt,
        border = BorderStroke(1.dp, p.border)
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
    Surface(
        modifier = modifier
            .clip(RoundedCornerShape(999.dp))
            .clickable(onClick = onClick),
        shape = RoundedCornerShape(999.dp),
        color = p.surface,
        border = BorderStroke(1.dp, p.border)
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
