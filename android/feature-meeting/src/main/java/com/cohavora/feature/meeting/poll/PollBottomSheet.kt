// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.meeting.poll

import android.content.Context
import android.content.Intent
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.ime
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.layout.union
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.Download
import androidx.compose.material.icons.rounded.HowToVote
import androidx.compose.material.icons.rounded.Share
import androidx.compose.material3.BottomSheetDefaults
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.content.FileProvider
import com.cohavora.core.designsystem.BadgeTone
import com.cohavora.core.designsystem.CohavoraCard
import com.cohavora.core.designsystem.CohavoraComboBox
import com.cohavora.core.designsystem.CohavoraOutlineButton
import com.cohavora.core.designsystem.CohavoraPrimaryButton
import com.cohavora.core.designsystem.CohavoraSwitchRow
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.StatusBadgePill
import com.cohavora.core.designsystem.cohavoraSemanticsRoot
import com.cohavora.core.designsystem.hasCompactImeViewport
import com.cohavora.core.media.PollChoiceModeUi
import com.cohavora.core.media.PollCreateInput
import com.cohavora.core.media.PollDetailUi
import com.cohavora.core.media.PollExportFormatUi
import com.cohavora.core.media.PollItemUi
import com.cohavora.core.media.PollManageActionUi
import com.cohavora.core.media.PollOptionUi
import com.cohavora.core.media.PollRoomUiState
import com.cohavora.core.media.PollStatusUi
import com.cohavora.core.media.PollVisibilityUi
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.ResolvedAppLanguage
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File
import java.util.Locale

data class PollSheetStrings(
    val sheetTitle: String,
    val createPollBtn: String,
    val createTitle: String,
    val backLabel: String,
    val closeLabel: String,
    val emptyTitle: String,
    val emptySubtitle: String,
    val statusOpen: String,
    val statusClosed: String,
    val statusPublished: String,
    val statusCancelled: String,
    val statusArchived: String,
    val singleChoiceTag: String,
    val multipleChoiceTag: String,
    val anonymousTag: String,
    val namedTag: String,
    val votersCountFormat: String,
    val creatorFormat: String,
    val votedBadge: String,
    val submitVote: String,
    val updateVote: String,
    val resultsHiddenUntilPublished: String,
    val resultsHiddenAfterVote: String,
    val actionClose: String,
    val actionPublish: String,
    val actionUnpublish: String,
    val actionCancel: String,
    val actionArchive: String,
    val viewVoters: String,
    val exportJson: String,
    val exportCsv: String,
    val shareJson: String,
    val shareCsv: String,
    val voterDetailTitle: String,
    val noVotersYet: String,
    val loadMoreVoters: String,
    val loadingVoters: String,
    val retryVoters: String,
    val voterLoadFailed: String,
    val titlePlaceholder: String,
    val optionPlaceholderFormat: String,
    val addOption: String,
    val removeOptionDesc: String,
    val choiceModeLabel: String,
    val minMaxChoicesFormat: String,
    val anonymousSwitchTitle: String,
    val allowChangeSwitchTitle: String,
    val publishOnCloseSwitchTitle: String,
    val visibilityLabel: String,
    val visLivePublic: String,
    val visAfterVote: String,
    val visHostOnly: String,
    val durationLabel: String,
    val durationManual: String,
    val createSubmit: String,
    val createInvalidHint: String,
    val exportSavedToast: String,
    val exportFailedToast: String,
    val exportUnavailableToast: String
) {
    companion object {
        fun defaults(): PollSheetStrings {
            val zh = AppLocale.resolveEffectiveLanguage() == ResolvedAppLanguage.Chinese
            return if (zh) {
                PollSheetStrings(
                    sheetTitle = "会议投票",
                    createPollBtn = "发起投票",
                    createTitle = "创建新投票",
                    backLabel = "返回",
                    closeLabel = "关闭",
                    emptyTitle = "暂无会议投票",
                    emptySubtitle = "主持人或联席主持人可在此发起单选、多选或匿名投票",
                    statusOpen = "进行中",
                    statusClosed = "已截止",
                    statusPublished = "已公示",
                    statusCancelled = "已作废",
                    statusArchived = "已归档",
                    singleChoiceTag = "单选",
                    multipleChoiceTag = "多选",
                    anonymousTag = "匿名",
                    namedTag = "实名",
                    votersCountFormat = "%d 人参与",
                    creatorFormat = "发起人：%s",
                    votedBadge = "已投票",
                    submitVote = "提交投票",
                    updateVote = "修改投票",
                    resultsHiddenUntilPublished = "票数将在主持人公布结果后显示",
                    resultsHiddenAfterVote = "完成投票后可见实时票数",
                    actionClose = "结束投票",
                    actionPublish = "公布结果",
                    actionUnpublish = "停止公示",
                    actionCancel = "作废",
                    actionArchive = "归档",
                    viewVoters = "实名明细",
                    exportJson = "保存 JSON",
                    exportCsv = "保存 CSV",
                    shareJson = "分享 JSON",
                    shareCsv = "分享 CSV",
                    voterDetailTitle = "实名投票明细",
                    noVotersYet = "暂无投票人",
                    loadMoreVoters = "加载更多投票人",
                    loadingVoters = "正在加载投票人…",
                    retryVoters = "重试",
                    voterLoadFailed = "加载投票人失败。",
                    titlePlaceholder = "输入投票主题（1–200 字）",
                    optionPlaceholderFormat = "选项 %d",
                    addOption = "添加选项",
                    removeOptionDesc = "删除选项",
                    choiceModeLabel = "选择模式",
                    minMaxChoicesFormat = "最少 %1\$d 项 · 最多 %2\$d 项",
                    anonymousSwitchTitle = "匿名投票（物理隐藏身份）",
                    allowChangeSwitchTitle = "允许截止前修改选票",
                    publishOnCloseSwitchTitle = "截止时自动公布结果",
                    visibilityLabel = "结果可见性",
                    visLivePublic = "实时公开",
                    visAfterVote = "投后可见",
                    visHostOnly = "仅主持/公示后",
                    durationLabel = "截止时长",
                    durationManual = "手动截止",
                    createSubmit = "发布投票",
                    createInvalidHint = "请填写主题并至少保留 2 个非空选项",
                    exportSavedToast = "已导出投票结果",
                    exportFailedToast = "导出失败",
                    exportUnavailableToast = "当前暂无可导出快照"
                )
            } else {
                PollSheetStrings(
                    sheetTitle = "Meeting Polls",
                    createPollBtn = "New Poll",
                    createTitle = "Create Poll",
                    backLabel = "Back",
                    closeLabel = "Close",
                    emptyTitle = "No polls yet",
                    emptySubtitle = "Hosts and co-hosts can launch single-choice, multi-choice, or anonymous polls here",
                    statusOpen = "Open",
                    statusClosed = "Closed",
                    statusPublished = "Published",
                    statusCancelled = "Cancelled",
                    statusArchived = "Archived",
                    singleChoiceTag = "Single",
                    multipleChoiceTag = "Multiple",
                    anonymousTag = "Anonymous",
                    namedTag = "Named",
                    votersCountFormat = "%d voters",
                    creatorFormat = "Created by %s",
                    votedBadge = "Voted",
                    submitVote = "Submit Vote",
                    updateVote = "Update Vote",
                    resultsHiddenUntilPublished = "Results hidden until published by the host",
                    resultsHiddenAfterVote = "Vote to reveal live counts",
                    actionClose = "Close Poll",
                    actionPublish = "Publish",
                    actionUnpublish = "Unpublish",
                    actionCancel = "Cancel",
                    actionArchive = "Archive",
                    viewVoters = "Voters",
                    exportJson = "Save JSON",
                    exportCsv = "Save CSV",
                    shareJson = "Share JSON",
                    shareCsv = "Share CSV",
                    voterDetailTitle = "Voter Details",
                    noVotersYet = "No votes recorded",
                    loadMoreVoters = "Load more voters",
                    loadingVoters = "Loading voters…",
                    retryVoters = "Retry",
                    voterLoadFailed = "Could not load voters.",
                    titlePlaceholder = "Poll title (1–200 chars)",
                    optionPlaceholderFormat = "Option %d",
                    addOption = "Add Option",
                    removeOptionDesc = "Remove option",
                    choiceModeLabel = "Choice Mode",
                    minMaxChoicesFormat = "Min %1\$d · Max %2\$d",
                    anonymousSwitchTitle = "Anonymous poll (strip all identities)",
                    allowChangeSwitchTitle = "Allow changing vote before close",
                    publishOnCloseSwitchTitle = "Auto-publish results on close",
                    visibilityLabel = "Result Visibility",
                    visLivePublic = "Live Public",
                    visAfterVote = "After Vote",
                    visHostOnly = "Host Until Published",
                    durationLabel = "Duration",
                    durationManual = "Manual",
                    createSubmit = "Launch Poll",
                    createInvalidHint = "Enter a title and at least 2 non-empty options",
                    exportSavedToast = "Poll snapshot saved",
                    exportFailedToast = "Failed to save snapshot",
                    exportUnavailableToast = "Poll snapshot is unavailable"
                )
            }
        }
    }
}

private enum class PollSheetMode {
    List,
    Create,
    Detail
}

/**
 * Material3 BottomSheet for `cohavora.poll.v1` using MVD (`LazyColumn` + stateless row Delegates),
 * SAF `CreateDocument` (`application/json` & `text/csv`) + Android Share export.
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun PollBottomSheet(
    pollState: PollRoomUiState,
    onDismiss: () -> Unit,
    onCreatePoll: (PollCreateInput) -> Unit,
    onCastVote: (pollId: String, optionIndices: List<Int>) -> Unit,
    onManagePoll: (pollId: String, action: PollManageActionUi) -> Unit,
    onRequestDetail: (pollId: String) -> Unit,
    onClearDetail: () -> Unit,
    onExportSnapshot: (pollId: String, format: PollExportFormatUi) -> String?,
    onShareExportedContent: ((fileName: String, mimeType: String, content: String) -> Unit)? = null,
    strings: PollSheetStrings = remember { PollSheetStrings.defaults() }
) {
    val p = CohavoraThemeTokens.palette
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)

    var mode by rememberSaveable { mutableStateOf(PollSheetMode.List) }
    var detailPollId by rememberSaveable { mutableStateOf<String?>(null) }
    var pendingSaveContent by remember { mutableStateOf<String?>(null) }
    val detailPoll = pollState.polls.firstOrNull {
        it.pollId == detailPollId && !it.anonymous && it.countsVisible
    }
    val clearDetail by rememberUpdatedState(onClearDetail)
    DisposableEffect(Unit) {
        onDispose { clearDetail() }
    }
    LaunchedEffect(mode, detailPoll?.pollId) {
        if (mode == PollSheetMode.Detail && detailPoll == null) {
            clearDetail()
            mode = PollSheetMode.List
        }
    }

    val saveJsonLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.CreateDocument("application/json")
    ) { uri ->
        val content = pendingSaveContent
        pendingSaveContent = null
        if (uri != null && content != null) {
            scope.launch {
                val ok = writeTextToUri(context, uri, content)
                Toast.makeText(
                    context,
                    if (ok) strings.exportSavedToast else strings.exportFailedToast,
                    Toast.LENGTH_SHORT
                ).show()
            }
        }
    }

    val saveCsvLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.CreateDocument("text/csv")
    ) { uri ->
        val content = pendingSaveContent
        pendingSaveContent = null
        if (uri != null && content != null) {
            scope.launch {
                val ok = writeTextToUri(context, uri, content)
                Toast.makeText(
                    context,
                    if (ok) strings.exportSavedToast else strings.exportFailedToast,
                    Toast.LENGTH_SHORT
                ).show()
            }
        }
    }

    val triggerSafSave = { poll: PollItemUi, format: PollExportFormatUi ->
        val payload = onExportSnapshot(poll.pollId, format)
        if (payload.isNullOrBlank()) {
            Toast.makeText(context, strings.exportUnavailableToast, Toast.LENGTH_SHORT).show()
        } else {
            pendingSaveContent = payload
            val fileName = buildSafeExportFileName(poll, format)
            runCatching {
                when (format) {
                    PollExportFormatUi.Json -> saveJsonLauncher.launch(fileName)
                    PollExportFormatUi.Csv -> saveCsvLauncher.launch(fileName)
                }
            }.onFailure {
                pendingSaveContent = null
                Toast.makeText(context, strings.exportFailedToast, Toast.LENGTH_SHORT).show()
            }
        }
    }

    val triggerShare = { poll: PollItemUi, format: PollExportFormatUi ->
        val payload = onExportSnapshot(poll.pollId, format)
        if (payload.isNullOrBlank()) {
            Toast.makeText(context, strings.exportUnavailableToast, Toast.LENGTH_SHORT).show()
        } else {
            val fileName = buildSafeExportFileName(poll, format)
            if (onShareExportedContent != null) {
                onShareExportedContent(fileName, format.mimeType, payload)
            } else {
                scope.launch {
                    shareSnapshotFallback(context, fileName, format.mimeType, payload)
                }
            }
        }
    }

    val compactEditor = mode == PollSheetMode.Create && hasCompactImeViewport()
    ModalBottomSheet(
        onDismissRequest = onDismiss,
        sheetState = sheetState,
        dragHandle = if (compactEditor) null else { { BottomSheetDefaults.DragHandle() } },
        windowInsets = WindowInsets.statusBars,
        containerColor = p.surface,
        contentColor = p.text
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .cohavoraSemanticsRoot()
                .windowInsetsPadding(WindowInsets.navigationBars.union(WindowInsets.ime))
                .padding(horizontal = 18.dp)
                .padding(bottom = 18.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            // In a short IME viewport the fixed toolbar would leave less than one input row.
            if (!compactEditor) Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp)
                ) {
                    if (mode != PollSheetMode.List) {
                        IconButton(
                            onClick = {
                                if (mode == PollSheetMode.Detail) onClearDetail()
                                mode = PollSheetMode.List
                            }
                        ) {
                            Icon(
                                Icons.AutoMirrored.Rounded.ArrowBack,
                                contentDescription = strings.backLabel,
                                tint = p.text
                            )
                        }
                    } else {
                        Icon(
                            Icons.Rounded.HowToVote,
                            contentDescription = null,
                            tint = p.accent,
                            modifier = Modifier.size(20.dp)
                        )
                    }
                    Text(
                        text = when (mode) {
                            PollSheetMode.List -> strings.sheetTitle
                            PollSheetMode.Create -> strings.createTitle
                            PollSheetMode.Detail -> strings.voterDetailTitle
                        },
                        fontWeight = FontWeight.Bold,
                        fontSize = 16.sp,
                        color = p.text
                    )
                }

                if (mode == PollSheetMode.List && pollState.localIsAuthority) {
                    CohavoraPrimaryButton(
                        text = strings.createPollBtn,
                        icon = Icons.Rounded.Add,
                        height = 36.dp,
                        onClick = { mode = PollSheetMode.Create }
                    )
                } else {
                    TextButton(onClick = onDismiss) {
                        Text(strings.closeLabel, color = p.textSub, fontSize = 13.sp)
                    }
                }
            }

            pollState.lastActionDetail?.takeIf { !compactEditor && it.isNotBlank() }?.let { detail ->
                StatusBadgePill(
                    text = detail,
                    tone = if (pollState.lastActionError) BadgeTone.Danger else BadgeTone.Success
                )
            }

            when (mode) {
                PollSheetMode.List -> {
                    val sortedPolls = remember(pollState.polls) {
                        pollState.polls.sortedWith(
                            compareBy<PollItemUi> { statusSortRank(it.status) }
                                .thenByDescending { it.createdAtMs }
                        )
                    }
                    if (sortedPolls.isEmpty()) {
                        CohavoraCard(
                            containerColor = p.surfaceAlt,
                            cornerRadius = 16.dp,
                            contentPadding = PaddingValues(18.dp)
                        ) {
                            Text(
                                text = strings.emptyTitle,
                                color = p.text,
                                fontWeight = FontWeight.Bold,
                                fontSize = 14.sp
                            )
                            Spacer(Modifier.height(4.dp))
                            Text(
                                text = strings.emptySubtitle,
                                color = p.textSub,
                                fontSize = 12.5.sp,
                                lineHeight = 18.sp
                            )
                        }
                    } else {
                        LazyColumn(
                            modifier = Modifier
                                .fillMaxWidth()
                                .heightIn(min = 140.dp, max = 440.dp),
                            verticalArrangement = Arrangement.spacedBy(10.dp)
                        ) {
                            items(sortedPolls, key = { it.pollId }) { poll ->
                                PollCardDelegate(
                                    poll = poll,
                                    isAuthority = pollState.localIsAuthority,
                                    isBusy = pollState.pendingActionPollId == poll.pollId,
                                    strings = strings,
                                    onCastVote = { indices -> onCastVote(poll.pollId, indices) },
                                    onManage = { action -> onManagePoll(poll.pollId, action) },
                                    onViewVoters = {
                                        detailPollId = poll.pollId
                                        onRequestDetail(poll.pollId)
                                        mode = PollSheetMode.Detail
                                    },
                                    onSaveJson = { triggerSafSave(poll, PollExportFormatUi.Json) },
                                    onSaveCsv = { triggerSafSave(poll, PollExportFormatUi.Csv) },
                                    onShareJson = { triggerShare(poll, PollExportFormatUi.Json) },
                                    onShareCsv = { triggerShare(poll, PollExportFormatUi.Csv) }
                                )
                            }
                        }
                    }
                }

                PollSheetMode.Create -> {
                    PollCreateForm(
                        strings = strings,
                        isSubmitting = pollState.pendingActionPollId == "__create__",
                        onSubmit = { input ->
                            onCreatePoll(input)
                            mode = PollSheetMode.List
                        }
                    )
                }

                PollSheetMode.Detail -> {
                    PollDetailPanel(
                        poll = detailPoll,
                        detail = pollState.activeDetail?.takeIf { it.pollId == detailPollId },
                        isLoading = pollState.loadingDetailPollId == detailPollId,
                        loadFailed = pollState.detailFailed,
                        strings = strings,
                        onLoadMore = { detailPoll?.let { onRequestDetail(it.pollId) } }
                    )
                }
            }
        }
    }
}

/**
 * Stateless MVD card delegate representing one poll item in `LazyColumn`.
 */
@Composable
fun PollCardDelegate(
    poll: PollItemUi,
    isAuthority: Boolean,
    isBusy: Boolean,
    strings: PollSheetStrings,
    onCastVote: (List<Int>) -> Unit,
    onManage: (PollManageActionUi) -> Unit,
    onViewVoters: () -> Unit,
    onSaveJson: () -> Unit,
    onSaveCsv: () -> Unit,
    onShareJson: () -> Unit,
    onShareCsv: () -> Unit,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val canVote = poll.status == PollStatusUi.Open && (!poll.hasVoted || poll.allowChangeVote)
    val isMultiple = poll.choiceMode == PollChoiceModeUi.MultipleChoice

    val selectedIndices = remember(poll.pollId, poll.myOptions, poll.revision) {
        mutableStateListOf<Int>().apply {
            addAll(poll.myOptions)
        }
    }

    val maxCount = remember(poll.options) {
        poll.options.maxOfOrNull { it.count }?.coerceAtLeast(1) ?: 1
    }

    CohavoraCard(
        modifier = modifier,
        containerColor = p.surfaceAlt,
        cornerRadius = 16.dp,
        contentPadding = PaddingValues(14.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Text(
                text = poll.title,
                color = p.text,
                fontWeight = FontWeight.Bold,
                fontSize = 14.sp,
                modifier = Modifier.weight(1f)
            )
            Spacer(Modifier.width(8.dp))
            StatusBadgePill(
                text = statusLabel(poll.status, strings),
                tone = statusTone(poll.status)
            )
        }

        Spacer(Modifier.height(6.dp))
        if (!poll.anonymous && poll.creatorIdentity.isNotBlank()) {
            Text(String.format(Locale.getDefault(), strings.creatorFormat, poll.creatorIdentity),
                color = p.textSub, fontSize = 11.sp)
            Spacer(Modifier.height(6.dp))
        }
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .horizontalScroll(rememberScrollState()),
            horizontalArrangement = Arrangement.spacedBy(6.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            StatusBadgePill(
                text = if (isMultiple) strings.multipleChoiceTag else strings.singleChoiceTag,
                tone = BadgeTone.Accent
            )
            StatusBadgePill(
                text = if (poll.anonymous) strings.anonymousTag else strings.namedTag,
                tone = if (poll.anonymous) BadgeTone.Warning else BadgeTone.Accent
            )
            Text(
                text = String.format(Locale.getDefault(), strings.votersCountFormat, poll.totalVoters),
                color = p.textSub,
                fontSize = 11.5.sp
            )
            if (poll.hasVoted) {
                StatusBadgePill(text = strings.votedBadge, tone = BadgeTone.Success)
            }
        }

        Spacer(Modifier.height(10.dp))
        Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
            poll.options.forEach { option ->
                val isSelected = selectedIndices.contains(option.index)
                val isMyVotedOption = poll.myOptions.contains(option.index)
                PollOptionRowDelegate(
                    option = option,
                    isSelected = if (canVote) isSelected else isMyVotedOption,
                    canInteract = canVote && !isBusy,
                    isMultipleChoice = isMultiple,
                    showCounts = poll.countsVisible,
                    isLeading = poll.countsVisible && option.count > 0 && option.count == maxCount,
                    anonymous = poll.anonymous,
                    onToggle = {
                        if (isMultiple) {
                            if (selectedIndices.contains(option.index)) {
                                selectedIndices.remove(option.index)
                            } else if (selectedIndices.size < poll.maxChoices) {
                                selectedIndices.add(option.index)
                            }
                        } else {
                            selectedIndices.clear()
                            selectedIndices.add(option.index)
                        }
                    }
                )
            }
        }

        if (!poll.countsVisible) {
            Spacer(Modifier.height(6.dp))
            Text(
                text = if (poll.visibility == PollVisibilityUi.AfterVote) {
                    strings.resultsHiddenAfterVote
                } else {
                    strings.resultsHiddenUntilPublished
                },
                color = p.textMuted,
                fontSize = 11.5.sp
            )
        }

        if (canVote) {
            val minReq = if (isMultiple) poll.minChoices.coerceAtLeast(1) else 1
            val selectionValid = selectedIndices.size >= minReq &&
                (!isMultiple || selectedIndices.size <= poll.maxChoices)
            Spacer(Modifier.height(10.dp))
            CohavoraPrimaryButton(
                text = if (poll.hasVoted) strings.updateVote else strings.submitVote,
                enabled = selectionValid && !isBusy,
                height = 38.dp,
                onClick = { onCastVote(selectedIndices.toList()) },
                modifier = Modifier.fillMaxWidth()
            )
        }

        if (isAuthority) {
            Spacer(Modifier.height(8.dp))
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .horizontalScroll(rememberScrollState()),
                horizontalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                when (poll.status) {
                    PollStatusUi.Open -> {
                        CohavoraOutlineButton(
                            text = strings.actionClose,
                            height = 34.dp,
                            onClick = { onManage(PollManageActionUi.Close) }
                        )
                        CohavoraOutlineButton(
                            text = strings.actionCancel,
                            height = 34.dp,
                            onClick = { onManage(PollManageActionUi.Cancel) }
                        )
                    }
                    PollStatusUi.Closed -> {
                        CohavoraOutlineButton(
                            text = strings.actionPublish,
                            height = 34.dp,
                            onClick = { onManage(PollManageActionUi.Publish) }
                        )
                        CohavoraOutlineButton(
                            text = strings.actionArchive,
                            height = 34.dp,
                            onClick = { onManage(PollManageActionUi.Archive) }
                        )
                    }
                    PollStatusUi.Published -> {
                        CohavoraOutlineButton(
                            text = strings.actionUnpublish,
                            height = 34.dp,
                            onClick = { onManage(PollManageActionUi.Unpublish) }
                        )
                        CohavoraOutlineButton(
                            text = strings.actionArchive,
                            height = 34.dp,
                            onClick = { onManage(PollManageActionUi.Archive) }
                        )
                    }
                    PollStatusUi.Cancelled -> {
                        CohavoraOutlineButton(
                            text = strings.actionArchive,
                            height = 34.dp,
                            onClick = { onManage(PollManageActionUi.Archive) }
                        )
                    }
                    PollStatusUi.Archived -> Unit
                }
            }
        }

        Spacer(Modifier.height(8.dp))
        HorizontalDivider(color = p.border)
        Spacer(Modifier.height(6.dp))
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .horizontalScroll(rememberScrollState()),
            horizontalArrangement = Arrangement.spacedBy(6.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            if (!poll.anonymous && poll.countsVisible) {
                CohavoraOutlineButton(
                    text = strings.viewVoters,
                    height = 32.dp,
                    onClick = onViewVoters
                )
            }
            CohavoraOutlineButton(
                text = strings.exportJson,
                icon = Icons.Rounded.Download,
                height = 32.dp,
                onClick = onSaveJson
            )
            CohavoraOutlineButton(
                text = strings.exportCsv,
                icon = Icons.Rounded.Download,
                height = 32.dp,
                onClick = onSaveCsv
            )
            CohavoraOutlineButton(
                text = strings.shareJson,
                icon = Icons.Rounded.Share,
                height = 32.dp,
                onClick = onShareJson
            )
            CohavoraOutlineButton(
                text = strings.shareCsv,
                icon = Icons.Rounded.Share,
                height = 32.dp,
                onClick = onShareCsv
            )
        }
    }
}

/**
 * Stateless row delegate for a single poll option.
 */
@Composable
fun PollOptionRowDelegate(
    option: PollOptionUi,
    isSelected: Boolean,
    canInteract: Boolean,
    isMultipleChoice: Boolean,
    showCounts: Boolean,
    isLeading: Boolean,
    anonymous: Boolean,
    onToggle: () -> Unit,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val targetFraction = if (showCounts) {
        (option.percentage.toFloat() / 100f).coerceIn(0f, 1f)
    } else {
        0f
    }
    val progressFraction by animateFloatAsState(targetValue = targetFraction, label = "pollOptPct")
    val shape = RoundedCornerShape(12.dp)
    val borderColor = when {
        isSelected -> p.accent
        isLeading -> p.accent2.copy(alpha = 0.65f)
        else -> p.border
    }

    val fillColor = if (isSelected) p.accentSoft else p.surfaceTonal

    Box(
        modifier = modifier
            .fillMaxWidth()
            .clip(shape)
            .background(p.surface)
            .drawBehind {
                if (showCounts && progressFraction > 0f) {
                    drawRect(
                        color = fillColor,
                        size = Size(size.width * progressFraction, size.height)
                    )
                }
            }
            .border(1.dp, borderColor, shape)
            .then(if (canInteract) Modifier.clickable(onClick = onToggle) else Modifier)
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 12.dp, vertical = 10.dp),
            verticalArrangement = Arrangement.spacedBy(3.dp)
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Row(
                    modifier = Modifier.weight(1f),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    val indicatorShape = if (isMultipleChoice) RoundedCornerShape(4.dp) else CircleShape
                    Box(
                        modifier = Modifier
                            .size(18.dp)
                            .clip(indicatorShape)
                            .background(if (isSelected) p.accent else Color.Transparent)
                            .border(1.5.dp, if (isSelected) p.accent else p.textMuted, indicatorShape),
                        contentAlignment = Alignment.Center
                    ) {
                        if (isSelected) {
                            Icon(
                                imageVector = Icons.Rounded.Check,
                                contentDescription = null,
                                tint = p.onAccent,
                                modifier = Modifier.size(12.dp)
                            )
                        }
                    }
                    Text(
                        text = option.text,
                        color = p.text,
                        fontSize = 13.sp,
                        fontWeight = if (isSelected) FontWeight.Bold else FontWeight.Medium
                    )
                }
                if (showCounts) {
                    Spacer(Modifier.width(8.dp))
                    Text(
                        text = String.format(Locale.getDefault(), "%d (%.1f%%)", option.count, option.percentage),
                        color = if (isLeading) p.accent else p.textSub,
                        fontSize = 11.5.sp,
                        fontWeight = FontWeight.SemiBold
                    )
                }
            }
            if (!anonymous && showCounts && option.voters.isNotEmpty()) {
                Text(
                    text = option.voters.joinToString(", "),
                    color = p.textMuted,
                    fontSize = 10.5.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.padding(start = 26.dp)
                )
            }
        }
    }
}

/**
 * Stateless row delegate for voter detail view (`LazyColumn`).
 */
@Composable
fun PollVoterRowDelegate(
    optionText: String,
    voters: List<String>,
    emptyLabel: String,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    CohavoraCard(
        modifier = modifier,
        containerColor = p.surfaceAlt,
        cornerRadius = 12.dp,
        contentPadding = PaddingValues(12.dp)
    ) {
        Text(
            text = "$optionText (${voters.size})",
            color = p.text,
            fontWeight = FontWeight.Bold,
            fontSize = 13.sp
        )
        Spacer(Modifier.height(4.dp))
        Text(
            text = if (voters.isEmpty()) emptyLabel else voters.joinToString(", "),
            color = if (voters.isEmpty()) p.textMuted else p.textSub,
            fontSize = 12.sp,
            lineHeight = 17.sp
        )
    }
}

/**
 * Stateless row delegate for dynamic poll option draft editor (`LazyColumn`).
 */
@Composable
fun PollDraftOptionRowDelegate(
    index: Int,
    value: String,
    canRemove: Boolean,
    placeholder: String,
    removeDesc: String,
    onValueChange: (String) -> Unit,
    onRemove: () -> Unit,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    Row(
        modifier = modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(6.dp)
    ) {
        OutlinedTextField(
            value = value,
            onValueChange = { if (it.length <= 100) onValueChange(it) },
            modifier = Modifier.weight(1f),
            placeholder = { Text(placeholder, fontSize = 12.5.sp) },
            singleLine = true,
            shape = RoundedCornerShape(12.dp)
        )
        if (canRemove) {
            IconButton(onClick = onRemove) {
                Icon(
                    imageVector = Icons.Rounded.Close,
                    contentDescription = removeDesc,
                    tint = p.textSub
                )
            }
        }
    }
}

@Composable
private fun PollCreateForm(
    strings: PollSheetStrings,
    isSubmitting: Boolean,
    onSubmit: (PollCreateInput) -> Unit
) {
    val p = CohavoraThemeTokens.palette
    var title by rememberSaveable { mutableStateOf("") }
    val options = remember { mutableStateListOf("", "") }
    var choiceMode by rememberSaveable { mutableStateOf(PollChoiceModeUi.SingleChoice) }
    var minChoices by rememberSaveable { mutableIntStateOf(1) }
    var maxChoices by rememberSaveable { mutableIntStateOf(2) }
    var anonymous by rememberSaveable { mutableStateOf(false) }
    var allowChangeVote by rememberSaveable { mutableStateOf(false) }
    var publishOnClose by rememberSaveable { mutableStateOf(false) }
    var visibility by rememberSaveable { mutableStateOf(PollVisibilityUi.LivePublic) }
    var durationSec by rememberSaveable { mutableIntStateOf(0) }
    var validationError by remember { mutableStateOf<String?>(null) }

    val cleanedOptions = options.map { it.trim() }.filter { it.isNotEmpty() }
    val valid = title.trim().isNotEmpty() && cleanedOptions.size >= 2

    LazyColumn(
        modifier = Modifier
            .fillMaxWidth()
            .heightIn(min = 200.dp, max = 460.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        item(key = "__title__") {
            OutlinedTextField(
                value = title,
                onValueChange = {
                    if (it.length <= 200) title = it
                    validationError = null
                },
                modifier = Modifier.fillMaxWidth(),
                placeholder = { Text(strings.titlePlaceholder, fontSize = 13.sp) },
                singleLine = true,
                shape = RoundedCornerShape(12.dp)
            )
        }

        itemsIndexed(options, key = { idx, _ -> "draft_opt_$idx" }) { index, optText ->
            PollDraftOptionRowDelegate(
                index = index,
                value = optText,
                canRemove = options.size > 2,
                placeholder = String.format(Locale.getDefault(), strings.optionPlaceholderFormat, index + 1),
                removeDesc = strings.removeOptionDesc,
                onValueChange = { next ->
                    options[index] = next
                    validationError = null
                },
                onRemove = {
                    if (options.size > 2) {
                        options.removeAt(index)
                        maxChoices = maxChoices.coerceAtMost(options.size).coerceAtLeast(1)
                        minChoices = minChoices.coerceAtMost(maxChoices).coerceAtLeast(1)
                    }
                }
            )
        }

        item(key = "__add_opt__") {
            if (options.size < 10) {
                CohavoraOutlineButton(
                    text = strings.addOption,
                    icon = Icons.Rounded.Add,
                    height = 36.dp,
                    onClick = { options.add("") },
                    modifier = Modifier.fillMaxWidth()
                )
            }
        }

        item(key = "__mode__") {
            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Text(strings.choiceModeLabel, color = p.text, fontWeight = FontWeight.Bold, fontSize = 12.5.sp)
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    listOf(
                        PollChoiceModeUi.SingleChoice to strings.singleChoiceTag,
                        PollChoiceModeUi.MultipleChoice to strings.multipleChoiceTag
                    ).forEach { (m, label) ->
                        val selected = choiceMode == m
                        Surface(
                            modifier = Modifier
                                .weight(1f)
                                .clip(RoundedCornerShape(10.dp))
                                .clickable {
                                    choiceMode = m
                                    if (m == PollChoiceModeUi.MultipleChoice) {
                                        maxChoices = options.size.coerceAtLeast(2)
                                        minChoices = 1
                                    }
                                },
                            shape = RoundedCornerShape(10.dp),
                            color = if (selected) p.accent else p.surfaceAlt,
                            border = BorderStroke(1.dp, if (selected) p.accent else p.border)
                        ) {
                            Text(
                                text = label,
                                color = if (selected) p.onAccent else p.text,
                                fontSize = 12.5.sp,
                                fontWeight = FontWeight.SemiBold,
                                modifier = Modifier.padding(horizontal = 12.dp, vertical = 8.dp)
                            )
                        }
                    }
                }
                if (choiceMode == PollChoiceModeUi.MultipleChoice) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween
                    ) {
                        Text(
                            text = String.format(Locale.getDefault(), strings.minMaxChoicesFormat, minChoices, maxChoices),
                            color = p.textSub,
                            fontSize = 12.sp
                        )
                        Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                            CohavoraOutlineButton(
                                text = "Max -",
                                height = 30.dp,
                                onClick = {
                                    if (maxChoices > minChoices) maxChoices--
                                }
                            )
                            CohavoraOutlineButton(
                                text = "Max +",
                                height = 30.dp,
                                onClick = {
                                    if (maxChoices < options.size) maxChoices++
                                }
                            )
                        }
                    }
                }
            }
        }

        item(key = "__visibility__") {
            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Text(strings.visibilityLabel, color = p.text, fontWeight = FontWeight.Bold, fontSize = 12.5.sp)
                CohavoraComboBox(
                    options = listOf(
                        PollVisibilityUi.LivePublic to strings.visLivePublic,
                        PollVisibilityUi.AfterVote to strings.visAfterVote,
                        PollVisibilityUi.HostOnlyUntilPublished to strings.visHostOnly
                    ),
                    selected = visibility,
                    onSelect = { visibility = it },
                )
            }
        }

        item(key = "__duration__") {
            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Text(strings.durationLabel, color = p.text, fontWeight = FontWeight.Bold, fontSize = 12.5.sp)
                CohavoraComboBox(
                    options = listOf(
                        0 to strings.durationManual,
                        60 to "1m",
                        180 to "3m",
                        300 to "5m",
                        600 to "10m",
                        1800 to "30m"
                    ),
                    selected = durationSec,
                    onSelect = { durationSec = it },
                )
            }
        }

        item(key = "__switches__") {
            CohavoraCard(
                containerColor = p.surfaceAlt,
                cornerRadius = 14.dp,
                contentPadding = PaddingValues(vertical = 2.dp)
            ) {
                CohavoraSwitchRow(
                    title = strings.anonymousSwitchTitle,
                    checked = anonymous,
                    onCheckedChange = { anonymous = it }
                )
                CohavoraSwitchRow(
                    title = strings.allowChangeSwitchTitle,
                    checked = allowChangeVote,
                    onCheckedChange = { allowChangeVote = it }
                )
                CohavoraSwitchRow(
                    title = strings.publishOnCloseSwitchTitle,
                    checked = publishOnClose,
                    onCheckedChange = { publishOnClose = it }
                )
            }
        }

        item(key = "__submit__") {
            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                validationError?.let { err ->
                    StatusBadgePill(text = err, tone = BadgeTone.Danger)
                }
                CohavoraPrimaryButton(
                    text = strings.createSubmit,
                    enabled = !isSubmitting,
                    onClick = {
                        if (!valid) {
                            validationError = strings.createInvalidHint
                            return@CohavoraPrimaryButton
                        }
                        val effectiveMax = if (choiceMode == PollChoiceModeUi.SingleChoice) {
                            1
                        } else {
                            maxChoices.coerceIn(1, cleanedOptions.size)
                        }
                        val effectiveMin = if (choiceMode == PollChoiceModeUi.SingleChoice) {
                            1
                        } else {
                            minChoices.coerceIn(1, effectiveMax)
                        }
                        onSubmit(
                            PollCreateInput(
                                title = title.trim(),
                                options = cleanedOptions,
                                choiceMode = choiceMode,
                                minChoices = effectiveMin,
                                maxChoices = effectiveMax,
                                anonymous = anonymous,
                                allowChangeVote = allowChangeVote,
                                visibility = visibility,
                                durationSec = durationSec,
                                publishOnClose = publishOnClose
                            )
                        )
                    },
                    modifier = Modifier.fillMaxWidth()
                )
            }
        }
    }
}

@Composable
private fun PollDetailPanel(
    poll: PollItemUi?,
    detail: PollDetailUi?,
    isLoading: Boolean,
    loadFailed: Boolean,
    strings: PollSheetStrings,
    onLoadMore: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    if (poll == null) {
        Text(strings.emptyTitle, color = p.textSub, fontSize = 13.sp)
        return
    }
    Text(poll.title, color = p.text, fontWeight = FontWeight.Bold, fontSize = 14.sp)
    val rows = remember(poll, detail) {
        if (detail == null) emptyList() else poll.options.mapIndexed { idx, opt ->
            val voters = detail.optionVoters.getOrNull(idx).orEmpty()
            opt.index to (opt.text to voters)
        }
    }

    if (detail != null) {
        LazyColumn(
            modifier = Modifier.fillMaxWidth().heightIn(min = 120.dp, max = 400.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            items(rows, key = { it.first }) { (_, pair) ->
                PollVoterRowDelegate(
                    optionText = pair.first,
                    voters = pair.second,
                    emptyLabel = strings.noVotersYet
                )
            }
        }
    }
    if (loadFailed) Text(strings.voterLoadFailed, color = p.danger, fontSize = 12.5.sp)
    if (isLoading) {
        Text(strings.loadingVoters, color = p.textSub, fontSize = 12.5.sp)
    } else if (loadFailed || detail == null || detail.hasMore) {
        TextButton(onClick = onLoadMore) {
            Text(if (loadFailed) strings.retryVoters else strings.loadMoreVoters)
        }
    }
}

private fun statusSortRank(status: PollStatusUi): Int = when (status) {
    PollStatusUi.Open -> 0
    PollStatusUi.Published -> 1
    PollStatusUi.Closed -> 2
    PollStatusUi.Cancelled -> 3
    PollStatusUi.Archived -> 4
}

private fun statusLabel(status: PollStatusUi, strings: PollSheetStrings): String = when (status) {
    PollStatusUi.Open -> strings.statusOpen
    PollStatusUi.Closed -> strings.statusClosed
    PollStatusUi.Published -> strings.statusPublished
    PollStatusUi.Cancelled -> strings.statusCancelled
    PollStatusUi.Archived -> strings.statusArchived
}

private fun statusTone(status: PollStatusUi): BadgeTone = when (status) {
    PollStatusUi.Open -> BadgeTone.Accent
    PollStatusUi.Closed -> BadgeTone.Warning
    PollStatusUi.Published -> BadgeTone.Success
    PollStatusUi.Cancelled -> BadgeTone.Danger
    PollStatusUi.Archived -> BadgeTone.Warning
}

private fun buildSafeExportFileName(poll: PollItemUi, format: PollExportFormatUi): String {
    val slug = poll.pollId.replace(Regex("""[^a-zA-Z0-9_-]"""), "_").ifBlank { "poll" }
    return "cohavora-poll-$slug.${format.fileExtension}"
}

private suspend fun writeTextToUri(
    context: Context,
    uri: android.net.Uri,
    content: String
): Boolean = withContext(Dispatchers.IO) {
    runCatching {
        val stream = checkNotNull(context.contentResolver.openOutputStream(uri))
        stream.bufferedWriter(Charsets.UTF_8).use { it.write(content) }
    }.isSuccess
}

private suspend fun shareSnapshotFallback(
    context: Context,
    fileName: String,
    mimeType: String,
    content: String
) {
    val sharedUri = withContext(Dispatchers.IO) {
        runCatching {
            val dir = File(context.cacheDir, "whiteboard_exports").apply { mkdirs() }
            val file = File(dir, fileName)
            file.writeText(content, Charsets.UTF_8)
            FileProvider.getUriForFile(context, "${context.packageName}.fileprovider", file)
        }.getOrNull()
    }

    val intent = if (sharedUri != null) {
        Intent(Intent.ACTION_SEND).apply {
            type = mimeType
            putExtra(Intent.EXTRA_STREAM, sharedUri)
            addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }
    } else {
        Intent(Intent.ACTION_SEND).apply {
            type = "text/plain"
            putExtra(Intent.EXTRA_SUBJECT, fileName)
            putExtra(Intent.EXTRA_TEXT, content)
        }
    }
    runCatching {
        context.startActivity(Intent.createChooser(intent, fileName))
    }
}
