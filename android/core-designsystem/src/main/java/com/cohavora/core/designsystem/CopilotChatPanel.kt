// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.designsystem

import android.graphics.BitmapFactory
import android.util.Base64
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Image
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
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.AddPhotoAlternate
import androidx.compose.material.icons.rounded.AutoAwesome
import androidx.compose.material.icons.rounded.Block
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.ChevronRight
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.ContentCopy
import androidx.compose.material.icons.rounded.DeleteOutline
import androidx.compose.material.icons.rounded.DeleteSweep
import androidx.compose.material.icons.rounded.Description
import androidx.compose.material.icons.rounded.Edit
import androidx.compose.material.icons.rounded.ErrorOutline
import androidx.compose.material.icons.rounded.ExpandLess
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material.icons.rounded.History
import androidx.compose.material.icons.rounded.Image
import androidx.compose.material.icons.rounded.Lock
import androidx.compose.material.icons.rounded.Mic
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.Schedule
import androidx.compose.material.icons.rounded.Send
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material.icons.rounded.SmartToy
import androidx.compose.material.icons.rounded.Stop
import androidx.compose.material.icons.rounded.Tag
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.model.AiChatMode
import com.cohavora.core.model.CopilotContextChipKind
import com.cohavora.core.model.CopilotConversationUiState
import com.cohavora.core.model.CopilotFollowupEffect
import com.cohavora.core.model.CopilotFollowupSubmitMode
import com.cohavora.core.model.CopilotFollowupUi
import com.cohavora.core.model.CopilotImageAttachment
import com.cohavora.core.model.CopilotMessageRole
import com.cohavora.core.model.CopilotMessageUi
import com.cohavora.core.model.CopilotPendingActionUi
import com.cohavora.core.model.CopilotSessionSummaryUi
import com.cohavora.core.model.CopilotSlashCommand
import com.cohavora.core.model.CopilotToolStepState
import com.cohavora.core.model.CopilotToolStepUi
import com.cohavora.core.model.VoiceInputPhase
import com.cohavora.core.model.VoiceInputTarget
import com.cohavora.core.model.VoiceInputUiState
import com.cohavora.core.model.appendVoiceInputText
import java.util.Locale
import kotlinx.coroutines.delay

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun CopilotChatPanel(
    title: String,
    inMeeting: Boolean,
    configured: Boolean,
    profileSummary: String,
    conversation: CopilotConversationUiState,
    e2eeActive: Boolean = false,
    blockedReason: String? = null,
    voiceInputState: VoiceInputUiState = VoiceInputUiState(),
    voiceButtonTestTag: String = CohavoraTestTags.HOME_ASSISTANT_VOICE_BTN,
    pendingImages: List<CopilotImageAttachment> = emptyList(),
    onPickImages: (() -> Unit)? = null,
    onRemovePendingImage: (String) -> Unit = {},
    onSendPrompt: (text: String, chips: List<CopilotContextChipKind>) -> Unit,
    onSendFollowup: ((CopilotFollowupUi) -> Unit)? = null,
    onStopGenerating: () -> Unit,
    onResolvePendingAction: (pendingId: Long, approved: Boolean) -> Unit,
    onChangeChatMode: (AiChatMode) -> Unit,
    onToggleE2eeAuthorized: (Boolean) -> Unit = {},
    onNewSession: () -> Unit,
    onSelectSession: (String) -> Unit,
    onRenameSession: (sessionId: String, newTitle: String) -> Unit,
    onDeleteSession: (String) -> Unit,
    onClearSession: () -> Unit,
    onExportSessionMarkdown: () -> Unit,
    onRetryLastTurn: () -> Unit,
    onRegenerateMessage: (String) -> Unit,
    onEditAndResendMessage: (messageId: String, newText: String) -> Unit,
    onToggleVoiceInput: () -> Unit,
    onCancelVoiceInput: () -> Unit,
    onClearVoiceInputError: () -> Unit,
    onOpenSettings: () -> Unit,
    onOpenVoiceSettings: () -> Unit = onOpenSettings,
    modifier: Modifier = Modifier,
) {
    val p = CohavoraThemeTokens.palette
    val expectedVoiceTarget = if (inMeeting) VoiceInputTarget.MEETING else VoiceInputTarget.LOBBY
    val canInteract = blockedReason == null

    var draftText by rememberSaveable(inMeeting) { mutableStateOf("") }
    var selectedChips by remember { mutableStateOf<List<CopilotContextChipKind>>(emptyList()) }
    var editingMessageId by remember { mutableStateOf<String?>(null) }
    var showHistoryDrawer by remember { mutableStateOf(false) }
    var showContextMenu by remember { mutableStateOf(false) }
    var renameTarget by remember { mutableStateOf<CopilotSessionSummaryUi?>(null) }
    var renameDraft by remember { mutableStateOf("") }
    var toggledThinking by remember { mutableStateOf<Map<String, Boolean>>(emptyMap()) }
    var lastCommittedVoiceSeq by remember { mutableLongStateOf(voiceInputState.committedSeq) }

    val listState = rememberLazyListState()
    var lastItemCount by remember { mutableIntStateOf(0) }

    LaunchedEffect(voiceInputState.committedSeq) {
        if (voiceInputState.committedSeq > lastCommittedVoiceSeq) {
            lastCommittedVoiceSeq = voiceInputState.committedSeq
            if (voiceInputState.committedTarget == expectedVoiceTarget &&
                voiceInputState.committedText.isNotBlank()
            ) {
                draftText = appendVoiceInputText(draftText, voiceInputState.committedText)
            }
        }
    }

    LaunchedEffect(conversation.messages) {
        val currentEditId = editingMessageId
        if (currentEditId != null && conversation.messages.none { it.id == currentEditId }) {
            editingMessageId = null
        }
    }

    val hasTrailingBusyCard = conversation.busy && conversation.messages.lastOrNull()?.isStreaming != true
    val totalListItems = if (
        conversation.messages.isEmpty() &&
        !conversation.busy &&
        conversation.pendingActions.isEmpty()
    ) {
        1
    } else {
        conversation.messages.size + (if (hasTrailingBusyCard) 1 else 0) + conversation.pendingActions.size
    }

    val lastMsgContentLen = conversation.messages.lastOrNull()?.content?.length ?: 0
    val lastMsgStreaming = conversation.messages.lastOrNull()?.isStreaming == true
    LaunchedEffect(totalListItems, lastMsgContentLen, showHistoryDrawer) {
        if (showHistoryDrawer || totalListItems <= 0) return@LaunchedEffect
        val lastVisible = listState.layoutInfo.visibleItemsInfo.lastOrNull()?.index ?: -1
        val nearBottom = lastVisible < 0 || lastVisible >= totalListItems - 3
        if (totalListItems > lastItemCount) {
            listState.animateScrollToItem(totalListItems - 1)
        } else if (lastMsgStreaming && nearBottom) {
            listState.scrollToItem(totalListItems - 1)
        }
        lastItemCount = totalListItems
    }

    // Keep the message list bounded while allowing the composer to scroll into view.
    val panelScroll = rememberScrollState()
    val compactPanel = LocalConfiguration.current.screenHeightDp < 480 || hasCompactImeViewport()
    Column(
        modifier = modifier.fillMaxWidth().then(
            if (compactPanel) Modifier.verticalScroll(panelScroll).height(480.dp) else Modifier
        ),
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        CopilotTopBar(
            title = title,
            configured = configured,
            blockedReason = blockedReason,
            conversation = conversation,
            showHistoryDrawer = showHistoryDrawer,
            onToggleHistory = { showHistoryDrawer = !showHistoryDrawer },
            onNewSession = {
                editingMessageId = null
                showHistoryDrawer = false
                onNewSession()
            },
            onOpenSettings = onOpenSettings,
            onChangeChatMode = onChangeChatMode,
            onClearSession = {
                editingMessageId = null
                onClearSession()
            },
            onExportSessionMarkdown = onExportSessionMarkdown
        )

        if (showHistoryDrawer) {
            CopilotHistoryView(
                conversation = conversation,
                onSelectSession = { sessionId ->
                    editingMessageId = null
                    showHistoryDrawer = false
                    onSelectSession(sessionId)
                },
                onRequestRename = { session ->
                    renameTarget = session
                    renameDraft = session.title
                },
                onDeleteSession = onDeleteSession,
                onNewSession = {
                    editingMessageId = null
                    showHistoryDrawer = false
                    onNewSession()
                },
                onExportSessionMarkdown = onExportSessionMarkdown,
                onCloseHistory = { showHistoryDrawer = false },
                modifier = Modifier
                    .fillMaxWidth()
                    .weight(1f)
            )
        } else {
            if (blockedReason != null) {
                CohavoraCard(
                    containerColor = p.warningSoft,
                    borderColor = p.warning,
                    cornerRadius = 14.dp,
                    contentPadding = PaddingValues(12.dp)
                ) {
                    Text(blockedReason, color = p.text, fontSize = 12.5.sp, lineHeight = 18.sp)
                }
            } else if (!configured) {
                CohavoraCard(
                    containerColor = p.accentSoft,
                    borderColor = p.accent,
                    cornerRadius = 14.dp,
                    contentPadding = PaddingValues(12.dp)
                ) {
                    Text(
                        text = tr(S.ds_copilot_not_configured_title),
                        color = p.accent,
                        fontWeight = FontWeight.Bold,
                        fontSize = 13.sp
                    )
                    Spacer(Modifier.height(4.dp))
                    Text(
                        text = tr(S.ds_copilot_not_configured_desc),
                        color = p.text,
                        fontSize = 12.sp,
                        lineHeight = 17.sp
                    )
                    Spacer(Modifier.height(8.dp))
                    CohavoraOutlineButton(
                        text = tr(S.ds_copilot_go_to_settings_btn),
                        icon = Icons.Rounded.Settings,
                        onClick = onOpenSettings,
                        height = 38.dp,
                        modifier = Modifier.fillMaxWidth()
                    )
                }
            } else if (profileSummary.isNotBlank()) {
                CohavoraCard(
                    containerColor = p.surfaceAlt,
                    cornerRadius = 12.dp,
                    onClick = onOpenSettings,
                    contentPadding = PaddingValues(horizontal = 12.dp, vertical = 8.dp)
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween
                    ) {
                        Text(
                            text = profileSummary,
                            color = p.textSub,
                            fontSize = 11.5.sp,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                            modifier = Modifier.weight(1f)
                        )
                        Spacer(Modifier.width(8.dp))
                        Text(
                            text = tr(S.ds_copilot_edit_link),
                            color = p.accent,
                            fontSize = 11.5.sp,
                            fontWeight = FontWeight.SemiBold
                        )
                    }
                }
            }

            if (inMeeting && e2eeActive) {
                CopilotE2eeBanner(
                    authorized = conversation.e2eeContextAuthorized,
                    enabled = canInteract && !conversation.busy,
                    onToggle = { onToggleE2eeAuthorized(!conversation.e2eeContextAuthorized) }
                )
            }

            LazyColumn(
                state = listState,
                modifier = Modifier
                    .fillMaxWidth()
                    .weight(1f),
                verticalArrangement = Arrangement.spacedBy(8.dp),
                contentPadding = PaddingValues(vertical = 4.dp)
            ) {
                if (conversation.messages.isEmpty() && !conversation.busy && conversation.pendingActions.isEmpty()) {
                    item(key = "copilot_empty_hint") {
                        CohavoraCard(
                            containerColor = p.surfaceAlt,
                            cornerRadius = 14.dp,
                            contentPadding = PaddingValues(12.dp)
                        ) {
                            Text(
                                text = tr(
                                    if (inMeeting) S.ds_copilot_empty_in_meeting_title
                                    else S.ds_copilot_empty_lobby_title
                                ),
                                color = p.text,
                                fontWeight = FontWeight.Bold,
                                fontSize = 12.5.sp
                            )
                            Spacer(Modifier.height(4.dp))
                            Text(
                                text = tr(
                                    if (inMeeting) S.ds_copilot_empty_in_meeting_desc
                                    else S.ds_copilot_empty_lobby_desc
                                ),
                                color = p.textSub,
                                fontSize = 12.sp,
                                lineHeight = 18.sp
                            )
                            val quickPromptHints = if (inMeeting) {
                                listOf(
                                    tr(S.ds_copilot_quick_meeting_summary),
                                    tr(S.ds_copilot_quick_meeting_qos),
                                    tr(S.ds_copilot_quick_meeting_chat),
                                )
                            } else {
                                listOf(
                                    tr(S.ds_copilot_quick_lobby_schedule),
                                    tr(S.ds_copilot_quick_lobby_devices),
                                    tr(S.ds_copilot_quick_lobby_start),
                                )
                            }
                            Spacer(Modifier.height(10.dp))
                            FlowRow(
                                horizontalArrangement = Arrangement.spacedBy(6.dp),
                                verticalArrangement = Arrangement.spacedBy(6.dp)
                            ) {
                                quickPromptHints.forEach { hint ->
                                    Surface(
                                        modifier = Modifier
                                            .clip(RoundedCornerShape(999.dp))
                                            .clickable(enabled = canInteract && !conversation.busy) {
                                                if (draftText.isBlank()) {
                                                    onSendPrompt(hint, selectedChips)
                                                } else {
                                                    draftText = hint
                                                }
                                            },
                                        shape = RoundedCornerShape(999.dp),
                                        color = p.surface,
                                        border = BorderStroke(1.dp, p.border)
                                    ) {
                                        Text(
                                            text = hint,
                                            color = p.accent,
                                            fontSize = 11.5.sp,
                                            fontWeight = FontWeight.Medium,
                                            modifier = Modifier.padding(horizontal = 10.dp, vertical = 6.dp)
                                        )
                                    }
                                }
                            }
                        }
                    }
                }

                val latestCompletedAssistantId = conversation.messages
                    .lastOrNull { it.role == CopilotMessageRole.Assistant && !it.isStreaming }
                    ?.id
                items(conversation.messages, key = { it.id }) { msg ->
                    when (msg.role) {
                        CopilotMessageRole.User -> {
                            CopilotUserBubble(
                                message = msg,
                                canEdit = canInteract && !conversation.busy && conversation.pendingActions.isEmpty(),
                                onEditAndResend = {
                                    editingMessageId = msg.id
                                    draftText = msg.content.take(2000)
                                    selectedChips = msg.contextChips
                                }
                            )
                        }

                        CopilotMessageRole.Assistant -> {
                            val isThinkingExpanded = toggledThinking[msg.id]
                                ?: (msg.isStreaming && msg.content.isBlank())
                            val showFollowups = msg.id == latestCompletedAssistantId &&
                                conversation.pendingActions.isEmpty() &&
                                editingMessageId == null
                            val dimFollowups = draftText.isNotBlank() || pendingImages.isNotEmpty()
                            CopilotAssistantBubble(
                                message = msg,
                                thinkingExpanded = isThinkingExpanded,
                                canInteract = canInteract && !conversation.busy && conversation.pendingActions.isEmpty(),
                                canRetryLastTurn = conversation.canRetryLastTurn,
                                showFollowups = showFollowups,
                                dimFollowups = dimFollowups,
                                onToggleThinking = {
                                    toggledThinking = toggledThinking + (msg.id to !isThinkingExpanded)
                                },
                                onRegenerate = { onRegenerateMessage(msg.id) },
                                onRetry = onRetryLastTurn,
                                onSelectFollowup = { followup ->
                                    if (followup.submitMode == CopilotFollowupSubmitMode.Prefill) {
                                        // Non-destructive prefill: preserve existing non-empty draft.
                                        draftText = if (draftText.isBlank()) {
                                            followup.prompt.take(2000)
                                        } else {
                                            (draftText.trimEnd() + "\n" + followup.prompt).take(2000)
                                        }
                                    } else {
                                        val dedicated = onSendFollowup
                                        if (dedicated != null) {
                                            dedicated(followup)
                                        } else {
                                            onSendPrompt(followup.prompt, emptyList())
                                        }
                                    }
                                }
                            )
                        }
                    }
                }

                if (hasTrailingBusyCard) {
                    item(key = "copilot_busy") {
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
                                Text(tr(S.ds_copilot_processing), color = p.textSub, fontSize = 12.5.sp)
                            }
                        }
                    }
                }

                items(conversation.pendingActions, key = { "pending_${it.pendingId}" }) { pending ->
                    CopilotPendingActionCard(
                        pending = pending,
                        onResolve = { approved -> onResolvePendingAction(pending.pendingId, approved) }
                    )
                }
            }

            if (editingMessageId != null) {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(10.dp))
                        .background(p.accentSoft)
                        .border(1.dp, p.accent.copy(alpha = 0.55f), RoundedCornerShape(10.dp))
                        .padding(horizontal = 10.dp, vertical = 6.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween
                ) {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                        modifier = Modifier.weight(1f)
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.Edit,
                            contentDescription = null,
                            tint = p.accent,
                            modifier = Modifier.size(14.dp)
                        )
                        Text(
                            text = tr(S.ds_copilot_editing_banner),
                            color = p.accent,
                            fontSize = 11.5.sp,
                            fontWeight = FontWeight.SemiBold,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                    Row(
                        modifier = Modifier
                            .clip(RoundedCornerShape(6.dp))
                            .clickable {
                                editingMessageId = null
                                draftText = ""
                            }
                            .padding(horizontal = 6.dp, vertical = 2.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.Close,
                            contentDescription = tr(S.ds_copilot_cancel_btn),
                            tint = p.accent,
                            modifier = Modifier.size(14.dp)
                        )
                    }
                }
            }

            CopilotVoiceStatusBar(
                voiceInputState = voiceInputState,
                expectedTarget = expectedVoiceTarget,
                onOpenSettings = onOpenVoiceSettings,
                onClearVoiceInputError = onClearVoiceInputError,
                onCancelVoiceInput = onCancelVoiceInput,
                onToggleVoiceInput = onToggleVoiceInput
            )

            val trimmedDraft = draftText.trimStart()
            val slashMatches = remember(trimmedDraft, inMeeting, canInteract, conversation.busy) {
                if (canInteract &&
                    !conversation.busy &&
                    trimmedDraft.startsWith("/") &&
                    !trimmedDraft.contains('\n') &&
                    !trimmedDraft.contains(' ')
                ) {
                    CopilotSlashCommand.matching(trimmedDraft, inMeeting)
                } else {
                    emptyList()
                }
            }
            if (slashMatches.isNotEmpty() && conversation.pendingActions.isEmpty()) {
                CopilotSlashCommandPopup(
                    commands = slashMatches,
                    onSelectCommand = { cmd ->
                        if (cmd.immediateAction) {
                            draftText = ""
                            when (cmd) {
                                CopilotSlashCommand.Ask -> onChangeChatMode(AiChatMode.Ask)
                                CopilotSlashCommand.Agent -> onChangeChatMode(AiChatMode.Agent)
                                CopilotSlashCommand.Clear -> {
                                    editingMessageId = null
                                    onClearSession()
                                }
                                else -> Unit
                            }
                        } else {
                            draftText = cmd.promptTemplate.take(2000)
                            if (cmd.autoChips.isNotEmpty()) {
                                selectedChips = (selectedChips + cmd.autoChips).distinct()
                            }
                        }
                    }
                )
            }

            if (selectedChips.isNotEmpty()) {
                FlowRow(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                    verticalArrangement = Arrangement.spacedBy(6.dp)
                ) {
                    selectedChips.forEach { chip ->
                        Row(
                            modifier = Modifier
                                .clip(RoundedCornerShape(999.dp))
                                .background(p.accentSoft)
                                .border(1.dp, p.accent.copy(alpha = 0.5f), RoundedCornerShape(999.dp))
                                .clickable(enabled = canInteract && !conversation.busy) {
                                    selectedChips = selectedChips - chip
                                }
                                .padding(horizontal = 9.dp, vertical = 4.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(4.dp)
                        ) {
                            Text(
                                text = chip.hashTag,
                                color = p.accent,
                                fontSize = 11.sp,
                                fontWeight = FontWeight.SemiBold,
                                fontFamily = FontFamily.Monospace
                            )
                            Icon(
                                imageVector = Icons.Rounded.Close,
                                contentDescription = tr(S.ds_copilot_remove_chip_cd),
                                tint = p.accent,
                                modifier = Modifier.size(12.dp)
                            )
                        }
                    }
                }
            }

            if (pendingImages.isNotEmpty()) {
                LazyRow(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    items(pendingImages, key = { it.id }) { img ->
                        CopilotPendingImageThumb(
                            attachment = img,
                            onRemove = { onRemovePendingImage(img.id) }
                        )
                    }
                }
            }

            val availableChips = remember(inMeeting) {
                CopilotContextChipKind.entries.filter { !it.inMeetingOnly || inMeeting }
            }
            val composerEnabled = canInteract && !conversation.busy && conversation.pendingActions.isEmpty()

            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                Box {
                    Row(
                        modifier = Modifier
                            .testTag(CohavoraTestTags.COPILOT_CONTEXT_BTN)
                            .clip(RoundedCornerShape(999.dp))
                            .background(if (selectedChips.isNotEmpty()) p.accentSoft else p.surfaceAlt)
                            .border(
                                1.dp,
                                if (selectedChips.isNotEmpty()) p.accent else p.border,
                                RoundedCornerShape(999.dp)
                            )
                            .clickable(enabled = composerEnabled) { showContextMenu = true }
                            .padding(horizontal = 10.dp, vertical = 5.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(4.dp)
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.Tag,
                            contentDescription = null,
                            tint = if (selectedChips.isNotEmpty()) p.accent else p.textSub,
                            modifier = Modifier.size(14.dp)
                        )
                        Text(
                            text = tr(S.ds_copilot_context_btn),
                            color = if (selectedChips.isNotEmpty()) p.accent else p.textSub,
                            fontSize = 11.5.sp,
                            fontWeight = FontWeight.SemiBold
                        )
                    }
                    DropdownMenu(
                        expanded = showContextMenu,
                        onDismissRequest = { showContextMenu = false }
                    ) {
                        availableChips.forEach { chip ->
                            val selected = chip in selectedChips
                            DropdownMenuItem(
                                text = {
                                    Row(
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                                    ) {
                                        Text(
                                            text = chip.hashTag,
                                            color = p.accent,
                                            fontSize = 12.sp,
                                            fontFamily = FontFamily.Monospace,
                                            fontWeight = FontWeight.Bold
                                        )
                                        Text(
                                            text = chip.label,
                                            color = p.text,
                                            fontSize = 12.5.sp
                                        )
                                    }
                                },
                                trailingIcon = if (selected) {
                                    {
                                        Icon(
                                            imageVector = Icons.Rounded.Check,
                                            contentDescription = null,
                                            tint = p.accent,
                                            modifier = Modifier.size(16.dp)
                                        )
                                    }
                                } else {
                                    null
                                },
                                onClick = {
                                    selectedChips = if (selected) {
                                        selectedChips - chip
                                    } else {
                                        selectedChips + chip
                                    }
                                    showContextMenu = false
                                }
                            )
                        }
                    }
                }

                if (onPickImages != null) {
                    Row(
                        modifier = Modifier
                            .testTag(CohavoraTestTags.COPILOT_ADD_IMAGE_BTN)
                            .clip(RoundedCornerShape(999.dp))
                            .background(if (pendingImages.isNotEmpty()) p.accentSoft else p.surfaceAlt)
                            .border(
                                1.dp,
                                if (pendingImages.isNotEmpty()) p.accent else p.border,
                                RoundedCornerShape(999.dp)
                            )
                            .clickable(enabled = composerEnabled, onClick = onPickImages)
                            .padding(horizontal = 10.dp, vertical = 5.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(4.dp)
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.AddPhotoAlternate,
                            contentDescription = null,
                            tint = if (pendingImages.isNotEmpty()) p.accent else p.textSub,
                            modifier = Modifier.size(14.dp)
                        )
                        Text(
                            text = tr(S.ds_copilot_add_image_btn),
                            color = if (pendingImages.isNotEmpty()) p.accent else p.textSub,
                            fontSize = 11.5.sp,
                            fontWeight = FontWeight.SemiBold
                        )
                    }
                }
            }

            val voiceActive = voiceInputState.target == expectedVoiceTarget
            val voiceListening = voiceActive && voiceInputState.phase == VoiceInputPhase.Listening
            val voiceTranscribing = voiceActive && voiceInputState.phase == VoiceInputPhase.Transcribing
            val voiceBtnEnabled = composerEnabled && !voiceTranscribing

            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                OutlinedTextField(
                    value = draftText,
                    onValueChange = { if (it.length <= 2000) draftText = it },
                    modifier = Modifier.weight(1f),
                    enabled = composerEnabled,
                    placeholder = {
                        Text(
                            text = tr(S.ds_copilot_input_placeholder),
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    },
                    maxLines = 4,
                    shape = RoundedCornerShape(14.dp)
                )

                Box(
                    modifier = Modifier
                        .size(48.dp)
                        .testTag(voiceButtonTestTag)
                        .clip(RoundedCornerShape(14.dp))
                        .background(
                            when {
                                !voiceBtnEnabled -> p.surfaceAlt.copy(alpha = 0.55f)
                                voiceListening -> p.danger
                                else -> p.surfaceAlt
                            }
                        )
                        .border(
                            1.dp,
                            if (voiceListening) p.danger else p.border,
                            RoundedCornerShape(14.dp)
                        )
                        .clickable(enabled = voiceBtnEnabled, onClick = onToggleVoiceInput),
                    contentAlignment = Alignment.Center
                ) {
                    Icon(
                        imageVector = if (voiceListening) Icons.Rounded.Stop else Icons.Rounded.Mic,
                        contentDescription = tr(
                            if (voiceListening) S.ds_copilot_voice_stop_cd else S.ds_copilot_voice_start_cd
                        ),
                        tint = when {
                            !voiceBtnEnabled -> p.textMuted
                            voiceListening -> Color.White
                            else -> p.accent
                        },
                        modifier = Modifier.size(20.dp)
                    )
                }

                if (conversation.busy) {
                    Button(
                        onClick = onStopGenerating,
                        modifier = Modifier
                            .height(48.dp)
                            .testTag(CohavoraTestTags.COPILOT_STOP_BTN),
                        shape = RoundedCornerShape(14.dp),
                        colors = ButtonDefaults.buttonColors(
                            containerColor = p.danger,
                            contentColor = Color.White
                        ),
                        contentPadding = PaddingValues(horizontal = 12.dp)
                    ) {
                        Icon(Icons.Rounded.Stop, contentDescription = null, modifier = Modifier.size(17.dp))
                        Spacer(Modifier.width(4.dp))
                        Text(tr(S.ds_copilot_stop_btn), fontWeight = FontWeight.Bold, fontSize = 13.sp)
                    }
                } else {
                    val hasImmediateCmd = editingMessageId == null &&
                        pendingImages.isEmpty() &&
                        CopilotSlashCommand.entries.any {
                            it.immediateAction && it.command.equals(draftText.trim(), ignoreCase = true)
                        }
                    val sendEnabled = composerEnabled &&
                        (hasImmediateCmd || (configured && (draftText.isNotBlank() || pendingImages.isNotEmpty())))

                    CohavoraPrimaryButton(
                        text = tr(S.ds_copilot_send_btn),
                        icon = Icons.Rounded.Send,
                        enabled = sendEnabled,
                        onClick = {
                            val clean = draftText.trim()
                            val editId = editingMessageId
                            if (editId != null) {
                                if (clean.isNotEmpty()) {
                                    editingMessageId = null
                                    draftText = ""
                                    selectedChips = emptyList()
                                    onEditAndResendMessage(editId, clean)
                                }
                            } else {
                                val immediateCmd = CopilotSlashCommand.entries.firstOrNull {
                                    it.immediateAction && it.command.equals(clean, ignoreCase = true)
                                }
                                if (immediateCmd != null && pendingImages.isEmpty()) {
                                    draftText = ""
                                    when (immediateCmd) {
                                        CopilotSlashCommand.Ask -> onChangeChatMode(AiChatMode.Ask)
                                        CopilotSlashCommand.Agent -> onChangeChatMode(AiChatMode.Agent)
                                        CopilotSlashCommand.Clear -> onClearSession()
                                        else -> Unit
                                    }
                                } else if (clean.isNotEmpty() || pendingImages.isNotEmpty()) {
                                    val chipsToSend = selectedChips
                                    draftText = ""
                                    selectedChips = emptyList()
                                    onSendPrompt(clean, chipsToSend)
                                }
                            }
                        },
                        height = 48.dp,
                        modifier = Modifier.testTag(CohavoraTestTags.COPILOT_SEND_BTN)
                    )
                }
            }
        }
    }

    renameTarget?.let { target ->
        AlertDialog(
            onDismissRequest = { renameTarget = null },
            containerColor = p.surface,
            titleContentColor = p.text,
            textContentColor = p.text,
            title = {
                Text(
                    text = tr(S.ds_copilot_rename_session_title),
                    fontWeight = FontWeight.Bold,
                    fontSize = 16.sp
                )
            },
            text = {
                OutlinedTextField(
                    value = renameDraft,
                    onValueChange = { if (it.length <= 80) renameDraft = it },
                    singleLine = true,
                    placeholder = { Text(tr(S.ds_copilot_rename_session_placeholder)) },
                    shape = RoundedCornerShape(12.dp),
                    modifier = Modifier.fillMaxWidth()
                )
            },
            confirmButton = {
                TextButton(
                    onClick = {
                        val cleaned = renameDraft.trim()
                        if (cleaned.isNotEmpty()) {
                            onRenameSession(target.sessionId, cleaned)
                        }
                        renameTarget = null
                    }
                ) {
                    Text(tr(S.ds_copilot_confirm_btn), color = p.accent, fontWeight = FontWeight.Bold)
                }
            },
            dismissButton = {
                TextButton(onClick = { renameTarget = null }) {
                    Text(tr(S.ds_copilot_cancel_btn), color = p.textSub)
                }
            }
        )
    }
}

@Composable
private fun CopilotTopBar(
    title: String,
    configured: Boolean,
    blockedReason: String?,
    conversation: CopilotConversationUiState,
    showHistoryDrawer: Boolean,
    onToggleHistory: () -> Unit,
    onNewSession: () -> Unit,
    onOpenSettings: () -> Unit,
    onChangeChatMode: (AiChatMode) -> Unit,
    onClearSession: () -> Unit,
    onExportSessionMarkdown: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    Column(
        modifier = Modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(6.dp)
    ) {
        EffectBox(
            EffectScene.Assistant,
            state = if (conversation.busy) EffectState.Processing else EffectState.Idle
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Row(
                    modifier = Modifier.weight(1f),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(7.dp)
                ) {
                    Icon(
                        imageVector = Icons.Rounded.SmartToy,
                        contentDescription = null,
                        tint = p.accent,
                        modifier = Modifier.size(19.dp)
                    )
                    Text(
                        text = title,
                        fontWeight = FontWeight.Bold,
                        fontSize = 15.5.sp,
                        color = p.text,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.weight(1f, fill = false)
                    )
                    StatusBadgePill(
                        text = when {
                            blockedReason != null -> tr(S.ds_copilot_status_paused)
                            configured -> tr(S.ds_copilot_status_configured)
                            else -> tr(S.ds_copilot_status_unconfigured)
                        },
                        tone = when {
                            blockedReason != null -> BadgeTone.Warning
                            configured -> BadgeTone.Success
                            else -> BadgeTone.Accent
                        }
                    )
                }
                Spacer(Modifier.width(6.dp))
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp)
                ) {
                    HeaderIconButton(
                        icon = Icons.Rounded.History,
                        contentDescription = tr(S.ds_copilot_history_cd),
                        active = showHistoryDrawer,
                        enabled = true,
                        onClick = onToggleHistory,
                        modifier = Modifier.testTag(CohavoraTestTags.COPILOT_HISTORY_BTN)
                    )
                    HeaderIconButton(
                        icon = Icons.Rounded.Add,
                        contentDescription = tr(S.ds_copilot_new_chat_cd),
                        active = false,
                        enabled = !conversation.busy,
                        onClick = onNewSession,
                        modifier = Modifier.testTag(CohavoraTestTags.COPILOT_NEW_CHAT_BTN)
                    )
                    HeaderIconButton(
                        icon = Icons.Rounded.Settings,
                        contentDescription = tr(S.ds_copilot_settings_btn),
                        active = false,
                        enabled = true,
                        onClick = onOpenSettings
                    )
                }
            }
        }

        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            val modeToggleDesc = tr(S.ds_copilot_mode_toggle_cd)
            val nextMode = if (conversation.chatMode == AiChatMode.Agent) AiChatMode.Ask else AiChatMode.Agent
            Row(
                modifier = Modifier
                    .testTag(CohavoraTestTags.COPILOT_MODE_TOGGLE)
                    .semantics { contentDescription = modeToggleDesc }
                    .clip(RoundedCornerShape(999.dp))
                    .background(p.surfaceAlt)
                    .border(1.dp, p.border, RoundedCornerShape(999.dp))
                    .clickable(enabled = !conversation.busy) { onChangeChatMode(nextMode) }
                    .padding(2.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                listOf(
                    AiChatMode.Agent to tr(S.ds_copilot_mode_agent),
                    AiChatMode.Ask to tr(S.ds_copilot_mode_ask)
                ).forEach { (mode, label) ->
                    val selected = conversation.chatMode == mode
                    Box(
                        modifier = Modifier
                            .clip(RoundedCornerShape(999.dp))
                            .background(if (selected) p.accent else Color.Transparent)
                            .padding(horizontal = 10.dp, vertical = 3.dp),
                        contentAlignment = Alignment.Center
                    ) {
                        Text(
                            text = label,
                            color = if (selected) p.onAccent else p.textSub,
                            fontSize = 11.sp,
                            fontWeight = FontWeight.Bold,
                            maxLines = 1
                        )
                    }
                }
            }

            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                val hasMessages = conversation.messages.isNotEmpty()
                CompactToolbarAction(
                    icon = Icons.Rounded.Description,
                    label = tr(S.ds_copilot_export_btn),
                    enabled = hasMessages && !conversation.busy,
                    onClick = onExportSessionMarkdown
                )
                CompactToolbarAction(
                    icon = Icons.Rounded.DeleteSweep,
                    label = tr(S.ds_copilot_clear_btn),
                    enabled = hasMessages && !conversation.busy,
                    onClick = onClearSession
                )
            }
        }
    }
}

@Composable
private fun HeaderIconButton(
    icon: ImageVector,
    contentDescription: String,
    active: Boolean,
    enabled: Boolean,
    onClick: () -> Unit,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    Box(
        modifier = modifier
            .size(32.dp)
            .clip(CircleShape)
            .background(if (active) p.accentSoft else p.surfaceAlt)
            .border(1.dp, if (active) p.accent else p.border, CircleShape)
            .clickable(enabled = enabled, onClick = onClick),
        contentAlignment = Alignment.Center
    ) {
        Icon(
            imageVector = icon,
            contentDescription = contentDescription,
            tint = when {
                !enabled -> p.textMuted
                active -> p.accent
                else -> p.text
            },
            modifier = Modifier.size(16.dp)
        )
    }
}

@Composable
private fun CompactToolbarAction(
    icon: ImageVector,
    label: String,
    enabled: Boolean,
    onClick: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    Row(
        modifier = Modifier
            .clip(RoundedCornerShape(999.dp))
            .background(p.surfaceAlt)
            .border(1.dp, p.border, RoundedCornerShape(999.dp))
            .clickable(enabled = enabled, onClick = onClick)
            .padding(horizontal = 8.dp, vertical = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(3.dp)
    ) {
        Icon(
            imageVector = icon,
            contentDescription = null,
            tint = if (enabled) p.textSub else p.textMuted,
            modifier = Modifier.size(13.dp)
        )
        Text(
            text = label,
            color = if (enabled) p.textSub else p.textMuted,
            fontSize = 11.sp,
            fontWeight = FontWeight.SemiBold,
            maxLines = 1
        )
    }
}

@Composable
private fun CopilotHistoryView(
    conversation: CopilotConversationUiState,
    onSelectSession: (String) -> Unit,
    onRequestRename: (CopilotSessionSummaryUi) -> Unit,
    onDeleteSession: (String) -> Unit,
    onNewSession: () -> Unit,
    onExportSessionMarkdown: () -> Unit,
    onCloseHistory: () -> Unit,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    Column(
        modifier = modifier,
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text(
                text = tr(S.ds_copilot_history_title),
                color = p.text,
                fontWeight = FontWeight.Bold,
                fontSize = 14.sp
            )
            TextButton(
                onClick = onCloseHistory,
                contentPadding = PaddingValues(horizontal = 8.dp, vertical = 2.dp)
            ) {
                Text(tr(S.ds_copilot_history_back_btn), color = p.accent, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
            }
        }

        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            CohavoraPrimaryButton(
                text = tr(S.ds_copilot_new_chat_cd),
                icon = Icons.Rounded.Add,
                enabled = !conversation.busy,
                onClick = onNewSession,
                height = 38.dp,
                modifier = Modifier.weight(1f)
            )
            CohavoraOutlineButton(
                text = tr(S.ds_copilot_export_btn),
                icon = Icons.Rounded.Description,
                onClick = {
                    if (conversation.messages.isNotEmpty() && !conversation.busy) {
                        onExportSessionMarkdown()
                    }
                },
                height = 38.dp,
                modifier = Modifier
                    .weight(1f)
                    .alpha(if (conversation.messages.isNotEmpty() && !conversation.busy) 1f else 0.45f)
            )
        }

        if (conversation.sessions.isEmpty()) {
            CohavoraCard(
                containerColor = p.surfaceAlt,
                cornerRadius = 14.dp,
                contentPadding = PaddingValues(16.dp)
            ) {
                Text(
                    text = tr(S.ds_copilot_history_empty),
                    color = p.textSub,
                    fontSize = 12.5.sp,
                    lineHeight = 18.sp
                )
            }
        } else {
            LazyColumn(
                modifier = Modifier
                    .fillMaxWidth()
                    .weight(1f),
                verticalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                items(conversation.sessions, key = { it.sessionId }) { session ->
                    val isCurrent = session.sessionId == conversation.sessionId
                    CohavoraCard(
                        containerColor = if (isCurrent) p.accentSoft else p.surfaceAlt,
                        borderColor = if (isCurrent) p.accent else p.border,
                        cornerRadius = 14.dp,
                        onClick = { onSelectSession(session.sessionId) },
                        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 10.dp)
                    ) {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.SpaceBetween
                        ) {
                            Column(modifier = Modifier.weight(1f)) {
                                Text(
                                    text = session.title.ifBlank { tr(S.ds_copilot_untitled_session) },
                                    color = if (isCurrent) p.accent else p.text,
                                    fontWeight = FontWeight.Bold,
                                    fontSize = 13.sp,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis
                                )
                                Spacer(Modifier.height(2.dp))
                                Text(
                                    text = tr(S.ds_copilot_session_msg_count, session.messageCount),
                                    color = p.textSub,
                                    fontSize = 11.5.sp
                                )
                            }
                            Row(
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(4.dp)
                            ) {
                                Box(
                                    modifier = Modifier
                                        .size(30.dp)
                                        .clip(CircleShape)
                                        .clickable(enabled = !conversation.busy) { onRequestRename(session) },
                                    contentAlignment = Alignment.Center
                                ) {
                                    Icon(
                                        imageVector = Icons.Rounded.Edit,
                                        contentDescription = tr(S.ds_copilot_rename_cd),
                                        tint = if (!conversation.busy) p.textSub else p.textMuted,
                                        modifier = Modifier.size(16.dp)
                                    )
                                }
                                Box(
                                    modifier = Modifier
                                        .size(30.dp)
                                        .clip(CircleShape)
                                        .clickable(enabled = !conversation.busy) { onDeleteSession(session.sessionId) },
                                    contentAlignment = Alignment.Center
                                ) {
                                    Icon(
                                        imageVector = Icons.Rounded.DeleteOutline,
                                        contentDescription = tr(S.ds_copilot_delete_cd),
                                        tint = if (!conversation.busy) p.danger else p.textMuted,
                                        modifier = Modifier.size(16.dp)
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

@Composable
private fun CopilotE2eeBanner(
    authorized: Boolean,
    enabled: Boolean,
    onToggle: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    CohavoraCard(
        containerColor = if (authorized) p.accentSoft else p.warningSoft,
        borderColor = if (authorized) p.accent else p.warning,
        cornerRadius = 12.dp,
        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 9.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Icon(
                imageVector = Icons.Rounded.Lock,
                contentDescription = null,
                tint = if (authorized) p.accent else p.warning,
                modifier = Modifier.size(16.dp)
            )
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = tr(S.ds_copilot_e2ee_title),
                    color = if (authorized) p.accent else p.warning,
                    fontWeight = FontWeight.Bold,
                    fontSize = 12.sp
                )
                Spacer(Modifier.height(2.dp))
                Text(
                    text = tr(
                        if (authorized) S.ds_copilot_e2ee_desc_authorized
                        else S.ds_copilot_e2ee_desc_blocked
                    ),
                    color = p.text,
                    fontSize = 11.5.sp,
                    lineHeight = 16.sp
                )
            }
        }
        Spacer(Modifier.height(8.dp))
        Box(
            modifier = Modifier
                .testTag(CohavoraTestTags.COPILOT_E2EE_AUTH_BTN)
                .clip(RoundedCornerShape(999.dp))
                .background(if (authorized) p.surface else p.accent)
                .border(1.dp, if (authorized) p.border else p.accent, RoundedCornerShape(999.dp))
                .clickable(enabled = enabled, onClick = onToggle)
                .padding(horizontal = 12.dp, vertical = 6.dp)
        ) {
            Text(
                text = tr(
                    if (authorized) S.ds_copilot_e2ee_revoke_btn
                    else S.ds_copilot_e2ee_authorize_btn
                ),
                color = if (authorized) p.text else p.onAccent,
                fontSize = 11.5.sp,
                fontWeight = FontWeight.Bold
            )
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun CopilotUserBubble(
    message: CopilotMessageUi,
    canEdit: Boolean,
    onEditAndResend: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val context = LocalContext.current
    var copied by remember(message.id) { mutableStateOf(false) }

    LaunchedEffect(copied) {
        if (copied) {
            delay(1600L)
            copied = false
        }
    }

    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.End
    ) {
        CohavoraCard(
            modifier = Modifier.fillMaxWidth(0.90f),
            containerColor = p.accentSoft,
            borderColor = p.accent.copy(alpha = 0.45f),
            cornerRadius = 14.dp,
            contentPadding = PaddingValues(horizontal = 12.dp, vertical = 10.dp)
        ) {
            Text(
                text = tr(S.ds_copilot_sender_me),
                color = p.accent,
                fontSize = 11.sp,
                fontWeight = FontWeight.Bold
            )
            if (message.images.isNotEmpty()) {
                Spacer(Modifier.height(6.dp))
                LazyRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    items(message.images, key = { it.id }) { img ->
                        CopilotMessageImagePreview(img)
                    }
                }
            }
            if (message.contextChips.isNotEmpty()) {
                Spacer(Modifier.height(6.dp))
                FlowRow(
                    horizontalArrangement = Arrangement.spacedBy(5.dp),
                    verticalArrangement = Arrangement.spacedBy(4.dp)
                ) {
                    message.contextChips.forEach { chip ->
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(999.dp))
                                .background(p.surface)
                                .border(1.dp, p.accent.copy(alpha = 0.4f), RoundedCornerShape(999.dp))
                                .padding(horizontal = 7.dp, vertical = 2.dp)
                        ) {
                            Text(
                                text = chip.hashTag,
                                color = p.accent,
                                fontSize = 10.5.sp,
                                fontWeight = FontWeight.SemiBold,
                                fontFamily = FontFamily.Monospace
                            )
                        }
                    }
                }
            }
            if (message.content.isNotBlank()) {
                Spacer(Modifier.height(4.dp))
                Text(
                    text = message.content,
                    color = p.text,
                    fontSize = 13.sp,
                    lineHeight = 19.sp
                )
            }
            Spacer(Modifier.height(6.dp))
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.End,
                verticalAlignment = Alignment.CenterVertically
            ) {
                BubbleFooterAction(
                    icon = if (copied) Icons.Rounded.Check else Icons.Rounded.ContentCopy,
                    label = tr(if (copied) S.ds_copilot_copied else S.ds_copilot_copy_btn),
                    tint = if (copied) p.success else p.textSub,
                    enabled = message.content.isNotBlank(),
                    onClick = {
                        copyTextToSystemClipboard(context, "CopilotUserMsg", message.content)
                        copied = true
                    }
                )
                Spacer(Modifier.width(8.dp))
                BubbleFooterAction(
                    icon = Icons.Rounded.Edit,
                    label = tr(S.ds_copilot_edit_resend_btn),
                    tint = if (canEdit) p.accent else p.textMuted,
                    enabled = canEdit,
                    onClick = onEditAndResend
                )
            }
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun CopilotAssistantBubble(
    message: CopilotMessageUi,
    thinkingExpanded: Boolean,
    canInteract: Boolean,
    canRetryLastTurn: Boolean,
    showFollowups: Boolean,
    dimFollowups: Boolean,
    onToggleThinking: () -> Unit,
    onRegenerate: () -> Unit,
    onRetry: () -> Unit,
    onSelectFollowup: (CopilotFollowupUi) -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val context = LocalContext.current
    var copied by remember(message.id) { mutableStateOf(false) }

    LaunchedEffect(copied) {
        if (copied) {
            delay(1600L)
            copied = false
        }
    }

    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.Start
    ) {
        CohavoraCard(
            modifier = Modifier.fillMaxWidth(0.95f),
            containerColor = if (message.isError) p.dangerSoft else p.surfaceAlt,
            borderColor = if (message.isError) p.danger else p.border,
            cornerRadius = 14.dp,
            contentPadding = PaddingValues(horizontal = 12.dp, vertical = 10.dp)
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(5.dp)
                ) {
                    Icon(
                        imageVector = Icons.Rounded.SmartToy,
                        contentDescription = null,
                        tint = if (message.isError) p.danger else p.accent,
                        modifier = Modifier.size(13.dp)
                    )
                    Text(
                        text = tr(S.ds_copilot_sender_assistant),
                        color = if (message.isError) p.danger else p.textSub,
                        fontSize = 11.sp,
                        fontWeight = FontWeight.Bold
                    )
                }
                if (message.isStreaming) {
                    StreamingBadge()
                }
            }

            if (message.thinking.isNotBlank()) {
                Spacer(Modifier.height(6.dp))
                val thinkingLabel = if (message.thinkingDurationMs > 0L) {
                    val secText = String.format(Locale.US, "%.1f", message.thinkingDurationMs / 1000.0)
                    tr(S.ds_copilot_thinking_with_duration, secText)
                } else {
                    tr(S.ds_copilot_thinking_title)
                }
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(10.dp))
                        .background(p.surface)
                        .border(1.dp, p.border, RoundedCornerShape(10.dp))
                ) {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clickable(onClick = onToggleThinking)
                            .padding(horizontal = 10.dp, vertical = 7.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween
                    ) {
                        Row(
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(6.dp)
                        ) {
                            Icon(
                                imageVector = Icons.Rounded.AutoAwesome,
                                contentDescription = null,
                                tint = p.accent,
                                modifier = Modifier.size(13.dp)
                            )
                            Text(
                                text = thinkingLabel,
                                color = p.textSub,
                                fontSize = 11.5.sp,
                                fontWeight = FontWeight.SemiBold
                            )
                        }
                        Icon(
                            imageVector = if (thinkingExpanded) Icons.Rounded.ExpandLess else Icons.Rounded.ExpandMore,
                            contentDescription = null,
                            tint = p.textSub,
                            modifier = Modifier.size(16.dp)
                        )
                    }
                    AnimatedVisibility(visible = thinkingExpanded) {
                        Column {
                            HorizontalDivider(color = p.border)
                            Text(
                                text = message.thinking,
                                color = p.textSub,
                                fontSize = 11.5.sp,
                                lineHeight = 17.sp,
                                modifier = Modifier.padding(horizontal = 10.dp, vertical = 8.dp)
                            )
                        }
                    }
                }
            }

            if (message.toolSteps.isNotEmpty()) {
                Spacer(Modifier.height(6.dp))
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(10.dp))
                        .background(p.surface)
                        .border(1.dp, p.border, RoundedCornerShape(10.dp))
                        .padding(horizontal = 10.dp, vertical = 8.dp),
                    verticalArrangement = Arrangement.spacedBy(6.dp)
                ) {
                    message.toolSteps.forEach { step ->
                        CopilotToolStepRow(step)
                    }
                }
            }

            if (message.content.isNotBlank()) {
                Spacer(Modifier.height(6.dp))
                CopilotMarkdownText(
                    markdown = message.content,
                    textColor = if (message.isError) p.danger else p.text,
                    fontSize = 13.sp,
                    lineHeight = 19.sp
                )
            } else if (message.isStreaming && message.thinking.isBlank() && message.toolSteps.isEmpty()) {
                Spacer(Modifier.height(6.dp))
                Text(
                    text = tr(S.ds_copilot_processing),
                    color = p.textSub,
                    fontSize = 12.sp
                )
            }

            if (!message.isStreaming) {
                Spacer(Modifier.height(8.dp))
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    if (message.content.isNotBlank()) {
                        BubbleFooterAction(
                            icon = if (copied) Icons.Rounded.Check else Icons.Rounded.ContentCopy,
                            label = tr(if (copied) S.ds_copilot_copied else S.ds_copilot_copy_btn),
                            tint = if (copied) p.success else p.textSub,
                            enabled = true,
                            onClick = {
                                copyTextToSystemClipboard(context, "CopilotAssistantMsg", message.content)
                                copied = true
                            }
                        )
                    }
                    BubbleFooterAction(
                        icon = Icons.Rounded.Refresh,
                        label = tr(S.ds_copilot_regenerate_btn),
                        tint = if (canInteract) p.textSub else p.textMuted,
                        enabled = canInteract,
                        onClick = onRegenerate
                    )
                    if (message.isError && canRetryLastTurn) {
                        BubbleFooterAction(
                            icon = Icons.Rounded.Refresh,
                            label = tr(S.ds_copilot_retry_btn),
                            tint = if (canInteract) p.accent else p.textMuted,
                            enabled = canInteract,
                            onClick = onRetry
                        )
                    }
                }
            }

            if (showFollowups && message.followups.isNotEmpty() && !message.isStreaming) {
                Spacer(Modifier.height(8.dp))
                FlowRow(
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                    verticalArrangement = Arrangement.spacedBy(6.dp)
                ) {
                    message.followups.forEach { followup ->
                        val isPrimary = followup.primary || followup.effect == CopilotFollowupEffect.ConfirmContinue
                        val isWrite = !isPrimary && followup.effect == CopilotFollowupEffect.WriteProposal
                        val isPrefill = !isPrimary && followup.submitMode == CopilotFollowupSubmitMode.Prefill
                        val bg = if (isPrimary) {
                            if (canInteract) p.accent else p.surfaceAlt
                        } else if (dimFollowups) {
                            p.surfaceAlt
                        } else {
                            p.surface
                        }
                        val fg = if (isPrimary) {
                            if (canInteract) p.onAccent else p.textMuted
                        } else if (dimFollowups || !canInteract) {
                            p.textMuted
                        } else {
                            p.accent
                        }
                        val borderAlpha = when {
                            dimFollowups -> 0.22f
                            isWrite -> 0.85f
                            else -> 0.45f
                        }
                        Row(
                            modifier = Modifier
                                .clip(RoundedCornerShape(999.dp))
                                .then(
                                    if (isPrimary) {
                                        Modifier.testTag(CohavoraTestTags.COPILOT_CONFIRM_FOLLOWUP_CHIP)
                                    } else {
                                        Modifier
                                    }
                                )
                                .background(bg)
                                .then(
                                    if (isPrimary) {
                                        Modifier
                                    } else {
                                        Modifier.border(
                                            if (isWrite) 1.25.dp else 1.dp,
                                            p.accent.copy(alpha = borderAlpha),
                                            RoundedCornerShape(999.dp)
                                        )
                                    }
                                )
                                .clickable(enabled = canInteract) { onSelectFollowup(followup) }
                                .padding(horizontal = if (isPrimary) 12.dp else 10.dp, vertical = 6.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(4.dp)
                        ) {
                            if (isPrimary) {
                                Icon(
                                    imageVector = Icons.Rounded.Check,
                                    contentDescription = null,
                                    tint = fg,
                                    modifier = Modifier.size(14.dp)
                                )
                            } else if (isWrite) {
                                Icon(
                                    imageVector = Icons.Rounded.AutoAwesome,
                                    contentDescription = null,
                                    tint = fg,
                                    modifier = Modifier.size(13.dp)
                                )
                            } else if (isPrefill) {
                                Icon(
                                    imageVector = Icons.Rounded.Edit,
                                    contentDescription = null,
                                    tint = fg,
                                    modifier = Modifier.size(13.dp)
                                )
                            }
                            Text(
                                text = followup.label,
                                color = fg,
                                fontSize = 11.5.sp,
                                fontWeight = if (isPrimary || isWrite) FontWeight.Bold else FontWeight.SemiBold,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis
                            )
                            if (!isPrimary && !isPrefill) {
                                Icon(
                                    imageVector = Icons.Rounded.ChevronRight,
                                    contentDescription = null,
                                    tint = fg,
                                    modifier = Modifier.size(13.dp)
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
private fun StreamingBadge() {
    val p = CohavoraThemeTokens.palette
    Row(
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(5.dp)
    ) {
        Box(
            modifier = Modifier
                .size(7.dp)
                .clip(CircleShape)
                .background(p.accent)
        )
        Text(
            text = tr(S.ds_copilot_streaming_badge),
            color = p.accent,
            fontSize = 10.5.sp,
            fontWeight = FontWeight.SemiBold
        )
    }
}

@Composable
private fun CopilotToolStepRow(step: CopilotToolStepUi) {
    val p = CohavoraThemeTokens.palette
    val stateLabel = when (step.state) {
        CopilotToolStepState.Running -> tr(S.ds_copilot_tool_running)
        CopilotToolStepState.WaitingConfirm -> tr(S.ds_copilot_tool_waiting)
        CopilotToolStepState.Completed -> tr(S.ds_copilot_tool_completed)
        CopilotToolStepState.Rejected -> tr(S.ds_copilot_tool_rejected)
        CopilotToolStepState.Failed -> tr(S.ds_copilot_tool_failed)
    }
    val stateTint = when (step.state) {
        CopilotToolStepState.Running -> p.accent
        CopilotToolStepState.WaitingConfirm -> p.warning
        CopilotToolStepState.Completed -> p.success
        CopilotToolStepState.Rejected -> p.textMuted
        CopilotToolStepState.Failed -> p.danger
    }

    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.Top,
        horizontalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        Box(
            modifier = Modifier
                .padding(top = 2.dp)
                .size(15.dp),
            contentAlignment = Alignment.Center
        ) {
            if (step.state == CopilotToolStepState.Running) {
                CircularProgressIndicator(
                    color = p.accent,
                    modifier = Modifier.size(13.dp),
                    strokeWidth = 2.dp
                )
            } else {
                val icon = when (step.state) {
                    CopilotToolStepState.WaitingConfirm -> Icons.Rounded.Schedule
                    CopilotToolStepState.Completed -> Icons.Rounded.CheckCircle
                    CopilotToolStepState.Rejected -> Icons.Rounded.Block
                    CopilotToolStepState.Failed -> Icons.Rounded.ErrorOutline
                    CopilotToolStepState.Running -> Icons.Rounded.Schedule
                }
                Icon(
                    imageVector = icon,
                    contentDescription = stateLabel,
                    tint = stateTint,
                    modifier = Modifier.size(14.dp)
                )
            }
        }
        Column(modifier = Modifier.weight(1f)) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = step.title.ifBlank { step.toolId },
                    color = p.text,
                    fontSize = 12.sp,
                    fontWeight = FontWeight.SemiBold,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.weight(1f)
                )
                Spacer(Modifier.width(6.dp))
                Text(
                    text = stateLabel,
                    color = stateTint,
                    fontSize = 10.5.sp,
                    fontWeight = FontWeight.SemiBold
                )
            }
            if (step.summary.isNotBlank()) {
                Text(
                    text = step.summary,
                    color = p.textSub,
                    fontSize = 11.sp,
                    lineHeight = 15.sp,
                    maxLines = 2,
                    overflow = TextOverflow.Ellipsis
                )
            }
        }
    }
}

@Composable
private fun BubbleFooterAction(
    icon: ImageVector,
    label: String,
    tint: Color,
    enabled: Boolean,
    onClick: () -> Unit
) {
    Row(
        modifier = Modifier
            .clip(RoundedCornerShape(8.dp))
            .clickable(enabled = enabled, onClick = onClick)
            .padding(horizontal = 4.dp, vertical = 2.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(3.dp)
    ) {
        Icon(icon, contentDescription = null, tint = tint, modifier = Modifier.size(13.dp))
        Text(text = label, color = tint, fontSize = 11.sp, fontWeight = FontWeight.SemiBold)
    }
}

@Composable
private fun CopilotPendingActionCard(
    pending: CopilotPendingActionUi,
    onResolve: (Boolean) -> Unit
) {
    val p = CohavoraThemeTokens.palette
    CohavoraCard(
        containerColor = p.surfaceAlt,
        borderColor = p.warning,
        cornerRadius = 14.dp,
        contentPadding = PaddingValues(12.dp)
    ) {
        Text(
            text = tr(S.ds_copilot_pending_action_title),
            color = p.warning,
            fontWeight = FontWeight.Bold,
            fontSize = 13.sp
        )
        Spacer(Modifier.height(6.dp))
        Text(
            text = pending.preview,
            color = p.text,
            fontSize = 12.5.sp,
            lineHeight = 18.sp
        )
        Spacer(Modifier.height(10.dp))
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            CohavoraOutlineButton(
                text = tr(S.ds_copilot_reject_btn),
                onClick = { onResolve(false) },
                height = 40.dp,
                modifier = Modifier.weight(1f)
            )
            CohavoraPrimaryButton(
                text = tr(S.ds_copilot_approve_btn),
                icon = Icons.Rounded.Check,
                onClick = { onResolve(true) },
                height = 40.dp,
                modifier = Modifier.weight(1f)
            )
        }
    }
}

@Composable
private fun CopilotVoiceStatusBar(
    voiceInputState: VoiceInputUiState,
    expectedTarget: String,
    onOpenSettings: () -> Unit,
    onClearVoiceInputError: () -> Unit,
    onCancelVoiceInput: () -> Unit,
    onToggleVoiceInput: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val voiceActive = voiceInputState.target == expectedTarget
    val voiceListening = voiceActive && voiceInputState.phase == VoiceInputPhase.Listening
    val voiceTranscribing = voiceActive && voiceInputState.phase == VoiceInputPhase.Transcribing
    val voiceError = voiceInputState.errorMessage.takeIf { voiceActive && !it.isNullOrBlank() }

    if (!voiceListening && !voiceTranscribing && voiceError == null) return

    CohavoraCard(
        containerColor = if (voiceError != null) p.dangerSoft else p.surfaceAlt,
        borderColor = if (voiceError != null) p.danger else p.accent.copy(alpha = 0.55f),
        cornerRadius = 12.dp,
        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 10.dp)
    ) {
        if (voiceError != null) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Text(
                    text = voiceError,
                    color = p.danger,
                    fontSize = 12.sp,
                    lineHeight = 17.sp,
                    modifier = Modifier.weight(1f)
                )
                TextButton(onClick = onOpenSettings) {
                    Text(tr(S.ds_copilot_settings_btn), fontSize = 11.5.sp)
                }
                TextButton(onClick = onClearVoiceInputError) {
                    Text(tr(S.ds_copilot_voice_dismiss_btn), fontSize = 11.5.sp, color = p.textSub)
                }
            }
        } else if (voiceTranscribing) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                CircularProgressIndicator(
                    color = p.accent,
                    modifier = Modifier.size(16.dp),
                    strokeWidth = 2.dp
                )
                Text(
                    text = tr(S.ds_copilot_voice_transcribing),
                    color = p.text,
                    fontSize = 12.sp,
                    modifier = Modifier.weight(1f)
                )
                TextButton(onClick = onCancelVoiceInput) {
                    Text(tr(S.ds_copilot_voice_cancel_btn), fontSize = 11.5.sp, color = p.textSub)
                }
            }
        } else {
            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    Box(
                        modifier = Modifier
                            .size(8.dp)
                            .clip(CircleShape)
                            .background(p.danger)
                    )
                    Text(
                        text = if (voiceInputState.backendLabel.isNotBlank()) {
                            tr(S.ds_copilot_voice_listening_with_backend, voiceInputState.backendLabel)
                        } else {
                            tr(S.ds_copilot_voice_listening)
                        },
                        color = p.text,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.SemiBold,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.weight(1f)
                    )
                    TextButton(onClick = onCancelVoiceInput) {
                        Text(tr(S.ds_copilot_voice_cancel_btn), fontSize = 11.5.sp, color = p.textSub)
                    }
                    TextButton(onClick = onToggleVoiceInput) {
                        Text(tr(S.ds_copilot_voice_finish_btn), fontSize = 11.5.sp, fontWeight = FontWeight.Bold)
                    }
                }
                LinearProgressIndicator(
                    progress = { voiceInputState.audioLevel.coerceIn(0.06f, 1f) },
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(4.dp)
                        .clip(RoundedCornerShape(999.dp)),
                    color = p.accent,
                    trackColor = p.surface
                )
                if (voiceInputState.partialText.isNotBlank()) {
                    Text(
                        text = voiceInputState.partialText,
                        color = p.textSub,
                        fontSize = 12.sp,
                        lineHeight = 17.sp,
                        maxLines = 2,
                        overflow = TextOverflow.Ellipsis
                    )
                }
            }
        }
    }
}

@Composable
private fun CopilotSlashCommandPopup(
    commands: List<CopilotSlashCommand>,
    onSelectCommand: (CopilotSlashCommand) -> Unit
) {
    val p = CohavoraThemeTokens.palette
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = RoundedCornerShape(12.dp),
        color = p.surface,
        border = BorderStroke(1.dp, p.border),
        shadowElevation = 4.dp
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .heightIn(max = 190.dp)
                .verticalScroll(rememberScrollState())
                .padding(vertical = 4.dp)
        ) {
            Text(
                text = tr(S.ds_copilot_slash_title),
                color = p.textMuted,
                fontSize = 10.5.sp,
                fontWeight = FontWeight.Bold,
                modifier = Modifier.padding(horizontal = 12.dp, vertical = 4.dp)
            )
            commands.forEach { cmd ->
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clickable { onSelectCommand(cmd) }
                        .padding(horizontal = 12.dp, vertical = 8.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(10.dp)
                ) {
                    Text(
                        text = cmd.command,
                        color = p.accent,
                        fontSize = 12.5.sp,
                        fontWeight = FontWeight.Bold,
                        fontFamily = FontFamily.Monospace
                    )
                    Text(
                        text = cmd.description,
                        color = p.textSub,
                        fontSize = 12.sp,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.weight(1f)
                    )
                }
            }
        }
    }
}

@Composable
private fun CopilotMessageImagePreview(attachment: CopilotImageAttachment) {
    val p = CohavoraThemeTokens.palette
    val bmp = rememberBase64ImageBitmap(attachment, maxDimPx = 256)
    Box(
        modifier = Modifier
            .size(64.dp)
            .clip(RoundedCornerShape(10.dp))
            .background(p.surface)
            .border(1.dp, p.border, RoundedCornerShape(10.dp)),
        contentAlignment = Alignment.Center
    ) {
        if (bmp != null) {
            Image(
                bitmap = bmp,
                contentDescription = attachment.fileName,
                contentScale = ContentScale.Crop,
                modifier = Modifier.fillMaxSize()
            )
        } else {
            Icon(
                imageVector = Icons.Rounded.Image,
                contentDescription = attachment.fileName,
                tint = p.textMuted,
                modifier = Modifier.size(22.dp)
            )
        }
    }
}

@Composable
private fun CopilotPendingImageThumb(
    attachment: CopilotImageAttachment,
    onRemove: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val bmp = rememberBase64ImageBitmap(attachment, maxDimPx = 192)
    Box(modifier = Modifier.size(58.dp)) {
        Box(
            modifier = Modifier
                .fillMaxSize()
                .padding(top = 4.dp, end = 4.dp)
                .clip(RoundedCornerShape(10.dp))
                .background(p.surfaceAlt)
                .border(1.dp, p.border, RoundedCornerShape(10.dp)),
            contentAlignment = Alignment.Center
        ) {
            if (bmp != null) {
                Image(
                    bitmap = bmp,
                    contentDescription = attachment.fileName,
                    contentScale = ContentScale.Crop,
                    modifier = Modifier.fillMaxSize()
                )
            } else {
                Icon(
                    imageVector = Icons.Rounded.Image,
                    contentDescription = attachment.fileName,
                    tint = p.textMuted,
                    modifier = Modifier.size(20.dp)
                )
            }
        }
        Box(
            modifier = Modifier
                .align(Alignment.TopEnd)
                .size(18.dp)
                .clip(CircleShape)
                .background(p.danger)
                .clickable(onClick = onRemove),
            contentAlignment = Alignment.Center
        ) {
            Icon(
                imageVector = Icons.Rounded.Close,
                contentDescription = tr(S.ds_copilot_remove_chip_cd),
                tint = Color.White,
                modifier = Modifier.size(11.dp)
            )
        }
    }
}

@Composable
private fun rememberBase64ImageBitmap(
    attachment: CopilotImageAttachment,
    maxDimPx: Int
): ImageBitmap? {
    return remember(attachment.id, attachment.base64Data) {
        decodeBase64Thumbnail(attachment.base64Data, maxDimPx)
    }
}

private fun decodeBase64Thumbnail(rawBase64: String, maxDimPx: Int): ImageBitmap? {
    val payload = rawBase64.substringAfter("base64,", rawBase64).trim()
    if (payload.isEmpty()) return null
    return runCatching {
        val bytes = Base64.decode(payload, Base64.DEFAULT)
        if (bytes.isEmpty()) return null
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeByteArray(bytes, 0, bytes.size, bounds)
        val w = bounds.outWidth
        val h = bounds.outHeight
        if (w <= 0 || h <= 0) return null
        var sample = 1
        while ((w / sample) > maxDimPx || (h / sample) > maxDimPx) {
            sample *= 2
        }
        val opts = BitmapFactory.Options().apply { inSampleSize = sample }
        BitmapFactory.decodeByteArray(bytes, 0, bytes.size, opts)?.asImageBitmap()
    }.getOrNull()
}
