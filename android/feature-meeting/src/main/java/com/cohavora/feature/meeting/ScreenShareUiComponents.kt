// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.meeting

import android.os.Build
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ScreenShare
import androidx.compose.material.icons.automirrored.rounded.StopScreenShare
import androidx.compose.material.icons.automirrored.rounded.VolumeOff
import androidx.compose.material.icons.rounded.ChevronLeft
import androidx.compose.material.icons.rounded.ChevronRight
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.GraphicEq
import androidx.compose.material.icons.rounded.OpenInFull
import androidx.compose.material.icons.rounded.Pause
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.Shield
import androidx.compose.material.icons.rounded.TouchApp
import androidx.compose.material.icons.rounded.Warning
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Checkbox
import androidx.compose.material3.CheckboxDefaults
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.material3.TextButton
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.designsystem.BadgeTone
import com.cohavora.core.designsystem.CohavoraCard
import com.cohavora.core.designsystem.CohavoraOutlineButton
import com.cohavora.core.designsystem.CohavoraSwitchRow
import com.cohavora.core.designsystem.CohavoraTestTags
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.DraggableFloatingContainer
import com.cohavora.core.designsystem.StatusBadgePill
import com.cohavora.core.designsystem.tr
import com.cohavora.core.media.AnnotationSyncBus
import com.cohavora.core.model.FloatingDockState
import com.cohavora.core.model.ScreenShareSessionState
import com.cohavora.core.model.ShareQualityMode
import com.cohavora.core.model.StageSafeInsets

/**
 * Styled after Tencent Meeting mobile's top-left screen-share floating bar (screenshot 2):
 * - Expanded state: red circle "Stop Share" | vertical divider | emerald/slate circle "Share Audio: On / Off" | edge collapse chevron;
 * - Collapsed state: compact pill docked to left/right edge, tap to expand;
 * - Supports free dragging within stage bounds and automatically snaps to edges on release.
 */
@Composable
fun ScreenShareFloatingControlBar(
    shareState: ScreenShareSessionState,
    stageSize: IntSize,
    onStopShare: () -> Unit,
    onToggleShareAudio: (Boolean) -> Unit,
    onToggleAnnotation: () -> Unit,
    annotationRunning: Boolean,
    dockState: FloatingDockState? = null,
    safeInsets: StageSafeInsets = StageSafeInsets(),
    onDockStateChanged: ((FloatingDockState) -> Unit)? = null,
    modifier: Modifier = Modifier
) {
    val vectorOnlyShare by AnnotationSyncBus.vectorOnlyShare.collectAsState()
    var localCollapsed by rememberSaveable { mutableStateOf(false) }
    var localDockRight by rememberSaveable { mutableStateOf(false) }
    var localYRatio by rememberSaveable { mutableFloatStateOf(0.04f) }

    val effectiveDock = dockState ?: FloatingDockState(
        collapsed = localCollapsed,
        dockRight = localDockRight,
        yRatio = localYRatio
    )
    val updateDock: (FloatingDockState) -> Unit = { next ->
        if (onDockStateChanged != null) {
            onDockStateChanged(next)
        } else {
            localCollapsed = next.collapsed
            localDockRight = next.dockRight
            localYRatio = next.yRatio
        }
    }

    val audioOn = shareState.shareSystemAudio
    val audioCircleColor = if (audioOn) Color(0xFF07C160) else Color(0xFF3E444D)
    val audioLabel = tr(if (audioOn) S.meeting_share_audio_on else S.meeting_share_audio_off)
    val dockRight = effectiveDock.dockRight

    DraggableFloatingContainer(
        dockState = effectiveDock,
        stageSize = stageSize,
        safeInsets = safeInsets,
        marginDp = 10.dp,
        allowEdgeCollapseByDrag = false,
        onDockStateChanged = updateDock,
        modifier = modifier,
        collapsedContent = {
            val pillShape = if (dockRight) {
                RoundedCornerShape(topStart = 20.dp, bottomStart = 20.dp)
            } else {
                RoundedCornerShape(topEnd = 20.dp, bottomEnd = 20.dp)
            }
            Surface(
                modifier = Modifier
                    .testTag(CohavoraTestTags.SHARE_BAR_COLLAPSED)
                    .semantics { stateDescription = if (shareState.paused) "paused" else "active" }
                    .clickable { updateDock(effectiveDock.copy(collapsed = false)) },
                shape = pillShape,
                color = Color(0xEB22252B),
                border = BorderStroke(1.dp, Color(0x2EFFFFFF)),
                shadowElevation = 8.dp
            ) {
                Row(
                    modifier = Modifier.padding(horizontal = 10.dp, vertical = 10.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(5.dp)
                ) {
                    if (dockRight) {
                        Icon(
                            Icons.Rounded.ChevronLeft,
                            contentDescription = tr(S.meeting_share_bar_expand_desc),
                            tint = Color(0xFFE5E7EB),
                            modifier = Modifier.size(18.dp)
                        )
                    }
                    Box(
                        modifier = Modifier
                            .size(8.dp)
                            .clip(CircleShape)
                            .background(if (shareState.paused) Color(0xFFFBBF24) else Color(0xFF07C160))
                    )
                    Icon(
                        Icons.AutoMirrored.Rounded.ScreenShare,
                        contentDescription = null,
                        tint = Color.White,
                        modifier = Modifier.size(16.dp)
                    )
                    if (!dockRight) {
                        Icon(
                            Icons.Rounded.ChevronRight,
                            contentDescription = tr(S.meeting_share_bar_expand_desc),
                            tint = Color(0xFFE5E7EB),
                            modifier = Modifier.size(18.dp)
                        )
                    }
                }
            }
        },
        expandedContent = {
            Surface(
                modifier = Modifier.testTag(CohavoraTestTags.SHARE_BAR_EXPANDED),
                shape = RoundedCornerShape(14.dp),
                color = Color(0xEB22252B),
                border = BorderStroke(1.dp, Color(0x26FFFFFF)),
                shadowElevation = 10.dp
            ) {
                Row(
                    modifier = Modifier.padding(horizontal = 10.dp, vertical = 10.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp)
                ) {
                    if (dockRight) {
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(10.dp))
                                .testTag(CohavoraTestTags.SHARE_BAR_COLLAPSE_BTN)
                                .clickable { updateDock(effectiveDock.copy(collapsed = true)) }
                                .padding(horizontal = 4.dp, vertical = 12.dp),
                            contentAlignment = Alignment.Center
                        ) {
                            Icon(
                                Icons.Rounded.ChevronRight,
                                contentDescription = tr(S.meeting_share_bar_collapse_desc),
                                tint = Color(0xFF9CA3AF),
                                modifier = Modifier.size(18.dp)
                            )
                        }
                    }

                    Column(
                        modifier = Modifier
                            .clip(RoundedCornerShape(10.dp))
                            .testTag(CohavoraTestTags.SHARE_BAR_STOP_BTN)
                            .clickable(onClick = onStopShare)
                            .padding(horizontal = 8.dp, vertical = 2.dp),
                        horizontalAlignment = Alignment.CenterHorizontally,
                        verticalArrangement = Arrangement.spacedBy(6.dp)
                    ) {
                        Box(
                            modifier = Modifier
                                .size(42.dp)
                                .clip(CircleShape)
                                .background(Color(0xFFF2555A)),
                            contentAlignment = Alignment.Center
                        ) {
                            Icon(
                                Icons.AutoMirrored.Rounded.StopScreenShare,
                                contentDescription = tr(S.meeting_share_stop),
                                tint = Color.White,
                                modifier = Modifier.size(21.dp)
                            )
                        }
                        Text(
                            text = tr(S.meeting_share_stop),
                            color = Color(0xFFE5E7EB),
                            fontSize = 11.sp,
                            fontWeight = FontWeight.Medium,
                            maxLines = 1
                        )
                    }

                    Box(
                        modifier = Modifier
                            .width(1.dp)
                            .height(34.dp)
                            .background(Color(0x26FFFFFF))
                    )

                    Column(
                        modifier = Modifier
                            .clip(RoundedCornerShape(10.dp))
                            .testTag(CohavoraTestTags.SHARE_BAR_AUDIO_BTN)
                            .semantics {
                                selected = audioOn
                                stateDescription = if (audioOn) "on" else "off"
                            }
                            .clickable { onToggleShareAudio(!audioOn) }
                            .padding(horizontal = 8.dp, vertical = 2.dp),
                        horizontalAlignment = Alignment.CenterHorizontally,
                        verticalArrangement = Arrangement.spacedBy(6.dp)
                    ) {
                        Box(
                            modifier = Modifier
                                .size(42.dp)
                                .clip(CircleShape)
                                .background(audioCircleColor),
                            contentAlignment = Alignment.Center
                        ) {
                            Icon(
                                if (audioOn) Icons.Rounded.GraphicEq else Icons.AutoMirrored.Rounded.VolumeOff,
                                contentDescription = audioLabel,
                                tint = Color.White,
                                modifier = Modifier.size(21.dp)
                            )
                        }
                        Text(
                            text = audioLabel,
                            color = Color(0xFFE5E7EB),
                            fontSize = 11.sp,
                            fontWeight = FontWeight.Medium,
                            maxLines = 1
                        )
                    }

                    androidx.compose.material3.TextButton(onClick = onToggleAnnotation) {
                        Column(horizontalAlignment = Alignment.CenterHorizontally) {
                            Text(
                                tr(if (annotationRunning) S.meeting_share_annotation_close else S.meeting_more_annotation),
                                color = if (annotationRunning) Color(0xFF2DD4BF) else Color.White,
                                maxLines = 1,
                            )
                            if (vectorOnlyShare) {
                                Text(tr(S.meeting_share_annotation_viewers_only), color = Color.White, fontSize = 11.sp)
                            }
                        }
                    }

                    if (!dockRight) {
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(10.dp))
                                .testTag(CohavoraTestTags.SHARE_BAR_COLLAPSE_BTN)
                                .clickable { updateDock(effectiveDock.copy(collapsed = true)) }
                                .padding(horizontal = 4.dp, vertical = 12.dp),
                            contentAlignment = Alignment.Center
                        ) {
                            Icon(
                                Icons.Rounded.ChevronLeft,
                                contentDescription = tr(S.meeting_share_bar_collapse_desc),
                                tint = Color(0xFF9CA3AF),
                                modifier = Modifier.size(18.dp)
                            )
                        }
                    }
                }
            }
        }
    )
}

/**
 * Styled after Tencent Meeting mobile's "Screen Share Protection" bottom sheet (screenshot 1):
 * Every toggle maps to a real active capability, while OS-level isolation limits are explained candidly without fake placeholder switches.
 */
@Composable
fun ScreenShareProtectionSheetContent(
    shareSystemAudio: Boolean,
    systemAudioSupported: Boolean,
    sharePrivacyShield: Boolean,
    shareCallProtection: Boolean,
    shareFloatingBar: Boolean,
    overlayPermissionGranted: Boolean,
    qualityMode: ShareQualityMode,
    initialSkipPrompt: Boolean,
    onToggleSystemAudio: (Boolean) -> Unit,
    onTogglePrivacyShield: (Boolean) -> Unit,
    onToggleCallProtection: (Boolean) -> Unit,
    onToggleFloatingBar: (Boolean) -> Unit,
    onRequestOverlayPermission: () -> Unit,
    onChangeQualityMode: (ShareQualityMode) -> Unit,
    onDismiss: () -> Unit,
    onStartShare: (dontShowAgain: Boolean) -> Unit,
    shareDndProtection: Boolean = false,
    dndPermissionGranted: Boolean = false,
    shareStatusBarMask: Boolean = false,
    onToggleDndProtection: (Boolean) -> Unit = {},
    onRequestDndPermission: () -> Unit = {},
    onToggleStatusBarMask: (Boolean) -> Unit = {}
) {
    val p = CohavoraThemeTokens.palette
    var dontShowAgain by rememberSaveable { mutableStateOf(initialSkipPrompt) }
    val cardBg = if (p.isDark) p.surfaceAlt else p.surface

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .testTag(CohavoraTestTags.SHARE_PROTECT_SHEET)
            .heightIn(max = 740.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp)
    ) {
        Box(modifier = Modifier.fillMaxWidth()) {
            Text(
                text = tr(S.meeting_share_protect_title),
                color = p.text,
                fontSize = 17.sp,
                fontWeight = FontWeight.Bold,
                modifier = Modifier.align(Alignment.Center)
            )
            IconButton(
                onClick = onDismiss,
                modifier = Modifier
                    .align(Alignment.CenterEnd)
                    .size(34.dp)
                    .testTag(CohavoraTestTags.SHARE_PROTECT_CLOSE_BTN)
            ) {
                Icon(Icons.Rounded.Close, contentDescription = tr(S.meeting_close), tint = p.text)
            }
        }

        Column(
            modifier = Modifier
                .fillMaxWidth()
                .weight(1f, fill = false)
                .verticalScroll(rememberScrollState()),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
        Text(
            text = tr(S.meeting_share_protect_desc),
            color = p.textSub,
            fontSize = 12.5.sp,
            lineHeight = 18.sp
        )

        CohavoraCard(
            containerColor = cardBg,
            borderColor = p.border,
            cornerRadius = 16.dp,
            contentPadding = PaddingValues(0.dp)
        ) {
            ProtectionSwitchRow(
                title = tr(S.meeting_share_protect_audio_title),
                subtitle = if (systemAudioSupported) {
                    tr(S.meeting_share_protect_audio_sub_supported)
                } else {
                    tr(S.meeting_share_protect_audio_sub_unsupported)
                },
                checked = shareSystemAudio && systemAudioSupported,
                enabled = systemAudioSupported,
                switchTag = CohavoraTestTags.SHARE_PROTECT_AUDIO_SWITCH,
                onCheckedChange = onToggleSystemAudio
            )
            HorizontalDivider(color = p.border)
            ProtectionSwitchRow(
                title = tr(S.meeting_share_protect_privacy_title),
                subtitle = tr(S.meeting_share_protect_privacy_sub),
                checked = sharePrivacyShield,
                switchTag = CohavoraTestTags.SHARE_PROTECT_PRIVACY_SWITCH,
                onCheckedChange = onTogglePrivacyShield
            )
            HorizontalDivider(color = p.border)
            ProtectionSwitchRow(
                title = tr(S.meeting_share_protect_call_title),
                subtitle = tr(S.meeting_share_protect_call_sub),
                checked = shareCallProtection,
                switchTag = CohavoraTestTags.SHARE_PROTECT_CALL_SWITCH,
                onCheckedChange = onToggleCallProtection
            )
            HorizontalDivider(color = p.border)
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clickable { onToggleFloatingBar(!shareFloatingBar) }
                    .padding(horizontal = 14.dp, vertical = 11.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    Text(tr(S.meeting_share_protect_floating_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                    Spacer(Modifier.height(2.dp))
                    Text(
                        text = if (shareFloatingBar && !overlayPermissionGranted) {
                            tr(S.meeting_share_protect_floating_sub_perm)
                        } else {
                            tr(S.meeting_share_protect_floating_sub)
                        },
                        color = p.textSub,
                        fontSize = 11.5.sp
                    )
                }
                if (shareFloatingBar && !overlayPermissionGranted) {
                    Spacer(Modifier.width(8.dp))
                    Box(
                        modifier = Modifier
                            .clip(RoundedCornerShape(999.dp))
                            .testTag(CohavoraTestTags.SHARE_PROTECT_OVERLAY_PERM_BTN)
                            .background(p.accentSoft)
                            .clickable(onClick = onRequestOverlayPermission)
                            .padding(horizontal = 9.dp, vertical = 5.dp)
                    ) {
                        Text(tr(S.meeting_share_grant_permission), color = p.accent, fontSize = 11.sp, fontWeight = FontWeight.Bold)
                    }
                }
                Spacer(Modifier.width(8.dp))
                Switch(
                    checked = shareFloatingBar,
                    onCheckedChange = onToggleFloatingBar,
                    modifier = Modifier.testTag(CohavoraTestTags.SHARE_PROTECT_FLOATING_SWITCH),
                    colors = SwitchDefaults.colors(
                        checkedThumbColor = Color.White,
                        checkedTrackColor = p.accent,
                        uncheckedThumbColor = Color.White,
                        uncheckedTrackColor = p.border
                    )
                )
            }
            HorizontalDivider(color = p.border)
            ProtectionSwitchRow(
                title = tr(S.meeting_share_protect_dnd_title),
                subtitle = if (shareDndProtection && !dndPermissionGranted) {
                    tr(S.meeting_share_protect_dnd_sub_perm)
                } else {
                    tr(S.meeting_share_protect_dnd_sub)
                },
                checked = shareDndProtection,
                switchTag = CohavoraTestTags.SHARE_PROTECT_DND_SWITCH,
                actionLabel = if (shareDndProtection && !dndPermissionGranted) {
                    tr(S.meeting_share_grant_permission)
                } else {
                    null
                },
                actionTag = if (shareDndProtection && !dndPermissionGranted) {
                    CohavoraTestTags.SHARE_PROTECT_DND_PERM_BTN
                } else {
                    null
                },
                onActionClick = if (shareDndProtection && !dndPermissionGranted) {
                    onRequestDndPermission
                } else {
                    null
                },
                onCheckedChange = onToggleDndProtection
            )
            HorizontalDivider(color = p.border)
            ProtectionSwitchRow(
                title = tr(S.meeting_share_protect_status_bar_title),
                subtitle = tr(S.meeting_share_protect_status_bar_sub),
                checked = shareStatusBarMask,
                switchTag = CohavoraTestTags.SHARE_PROTECT_STATUS_BAR_SWITCH,
                onCheckedChange = onToggleStatusBarMask
            )
            HorizontalDivider(color = p.border)
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 14.dp, vertical = 12.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    Text(tr(S.meeting_share_quality_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                    Spacer(Modifier.height(2.dp))
                    Text(qualityMode.label, color = p.textSub, fontSize = 11.5.sp)
                }
                Spacer(Modifier.width(8.dp))
                Row(
                    modifier = Modifier
                        .clip(RoundedCornerShape(999.dp))
                        .background(if (p.isDark) p.surface else p.surfaceAlt)
                        .border(1.dp, p.border, RoundedCornerShape(999.dp))
                        .padding(3.dp),
                    horizontalArrangement = Arrangement.spacedBy(2.dp)
                ) {
                    listOf(
                        ShareQualityMode.Smooth to tr(S.meeting_share_quality_smooth),
                        ShareQualityMode.Clarity to tr(S.meeting_share_quality_clarity)
                    ).forEach { (mode, label) ->
                        val isSelected = qualityMode == mode
                        val qTag = if (mode == ShareQualityMode.Smooth) {
                            CohavoraTestTags.SHARE_PROTECT_QUALITY_SMOOTH_BTN
                        } else {
                            CohavoraTestTags.SHARE_PROTECT_QUALITY_CLARITY_BTN
                        }
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(999.dp))
                                .testTag(qTag)
                                .semantics { selected = isSelected }
                                .background(if (isSelected) p.accent else Color.Transparent)
                                .clickable { onChangeQualityMode(mode) }
                                .padding(horizontal = 11.dp, vertical = 5.dp)
                        ) {
                            Text(
                                text = label,
                                color = if (isSelected) p.onAccent else p.textSub,
                                fontSize = 11.5.sp,
                                fontWeight = FontWeight.Bold
                            )
                        }
                    }
                }
            }
        }

        Row(
            modifier = Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(12.dp))
                .background(p.accentSoft.copy(alpha = 0.65f))
                .padding(horizontal = 12.dp, vertical = 9.dp),
            verticalAlignment = Alignment.Top,
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Icon(
                Icons.Rounded.Shield,
                contentDescription = null,
                tint = p.accent,
                modifier = Modifier
                    .padding(top = 1.dp)
                    .size(15.dp)
            )
            Text(
                text = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
                    tr(S.meeting_share_protect_hint_api34)
                } else {
                    tr(S.meeting_share_protect_hint_legacy)
                },
                color = p.textSub,
                fontSize = 11.5.sp,
                lineHeight = 16.sp
            )
        }
        }

        Row(
            modifier = Modifier
                .clip(RoundedCornerShape(10.dp))
                .clickable { dontShowAgain = !dontShowAgain }
                .padding(vertical = 2.dp, horizontal = 2.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Checkbox(
                checked = dontShowAgain,
                onCheckedChange = { dontShowAgain = it },
                modifier = Modifier.testTag(CohavoraTestTags.SHARE_PROTECT_SKIP_CHECKBOX),
                colors = CheckboxDefaults.colors(checkedColor = p.accent)
            )
            Text(tr(S.meeting_share_dont_show_again), color = p.text, fontSize = 13.sp, fontWeight = FontWeight.Medium)
        }

        HorizontalDivider(color = p.border)

        TextButton(
            onClick = { onStartShare(dontShowAgain) },
            modifier = Modifier
                .fillMaxWidth()
                .height(48.dp)
                .testTag(CohavoraTestTags.SHARE_PROTECT_START_BTN),
            shape = RoundedCornerShape(12.dp)
        ) {
            Text(
                text = tr(S.meeting_share_start),
                color = p.accent,
                fontSize = 16.sp,
                fontWeight = FontWeight.Bold
            )
        }
    }
}

@Composable
private fun ProtectionSwitchRow(
    title: String,
    subtitle: String,
    checked: Boolean,
    enabled: Boolean = true,
    switchTag: String? = null,
    actionLabel: String? = null,
    actionTag: String? = null,
    onActionClick: (() -> Unit)? = null,
    onCheckedChange: (Boolean) -> Unit
) {
    val p = CohavoraThemeTokens.palette
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .then(if (enabled) Modifier.clickable { onCheckedChange(!checked) } else Modifier)
            .padding(horizontal = 14.dp, vertical = 11.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween
    ) {
        Column(modifier = Modifier.weight(1f)) {
            Text(
                text = title,
                color = if (enabled) p.text else p.textMuted,
                fontWeight = FontWeight.Bold,
                fontSize = 13.5.sp
            )
            Spacer(Modifier.height(2.dp))
            Text(
                text = subtitle,
                color = if (enabled) p.textSub else p.textMuted,
                fontSize = 11.5.sp
            )
        }
        if (!actionLabel.isNullOrBlank() && onActionClick != null) {
            Spacer(Modifier.width(8.dp))
            Box(
                modifier = Modifier
                    .clip(RoundedCornerShape(999.dp))
                    .then(if (!actionTag.isNullOrBlank()) Modifier.testTag(actionTag) else Modifier)
                    .background(p.accentSoft)
                    .clickable(onClick = onActionClick)
                    .padding(horizontal = 9.dp, vertical = 5.dp)
            ) {
                Text(actionLabel, color = p.accent, fontSize = 11.sp, fontWeight = FontWeight.Bold)
            }
        }
        Spacer(Modifier.width(10.dp))
        Switch(
            checked = checked,
            onCheckedChange = if (enabled) onCheckedChange else null,
            enabled = enabled,
            modifier = if (!switchTag.isNullOrBlank()) Modifier.testTag(switchTag) else Modifier,
            colors = SwitchDefaults.colors(
                checkedThumbColor = Color.White,
                checkedTrackColor = p.accent,
                uncheckedThumbColor = Color.White,
                uncheckedTrackColor = p.border
            )
        )
    }
}

/**
 * Control and protection settings sheet opened by tapping the top "Sharing" status pill while sharing is active.
 */
@Composable
fun ActiveShareSettingsSheetContent(
    shareState: ScreenShareSessionState,
    sharePrivacyShield: Boolean,
    shareCallProtection: Boolean,
    shareFloatingBar: Boolean,
    overlayPermissionGranted: Boolean,
    annotationOverlayRunning: Boolean,
    onTogglePause: () -> Unit,
    onToggleShareAudio: (Boolean) -> Unit,
    onChangeQualityMode: (ShareQualityMode) -> Unit,
    onTogglePrivacyShield: (Boolean) -> Unit,
    onToggleCallProtection: (Boolean) -> Unit,
    onToggleFloatingBar: (Boolean) -> Unit,
    onRequestOverlayPermission: () -> Unit,
    onToggleCrossAppAnnotation: () -> Unit,
    onStopShare: () -> Unit,
    shareDndProtection: Boolean = false,
    dndPermissionGranted: Boolean = false,
    shareStatusBarMask: Boolean = false,
    onToggleDndProtection: (Boolean) -> Unit = {},
    onRequestDndPermission: () -> Unit = {},
    onToggleStatusBarMask: (Boolean) -> Unit = {}
) {
    val p = CohavoraThemeTokens.palette
    val vectorOnlyShare by AnnotationSyncBus.vectorOnlyShare.collectAsState()
    val duration = "%02d:%02d".format(shareState.elapsedSeconds / 60L, shareState.elapsedSeconds % 60L)
    val contentHidden = !shareState.capturedContentVisible && !shareState.paused
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .testTag(CohavoraTestTags.SHARE_ACTIVE_SHEET)
            .heightIn(max = 680.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text(tr(S.meeting_share_active_title), color = p.text, fontSize = 16.sp, fontWeight = FontWeight.Bold)
                Text(
                    text = "${shareState.width}x${shareState.height}@${shareState.targetFps}fps · ${shareState.encoderName} · $duration",
                    color = p.textSub,
                    fontSize = 11.5.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
            }
            StatusBadgePill(
                text = when {
                    shareState.pausedBySystemCall -> tr(S.meeting_share_status_paused_call)
                    shareState.paused -> tr(S.meeting_share_status_paused)
                    contentHidden -> tr(S.meeting_share_status_content_hidden)
                    else -> tr(S.meeting_share_status_sharing)
                },
                tone = if (shareState.paused || contentHidden) BadgeTone.Warning else BadgeTone.Success
            )
        }

        Column(
            modifier = Modifier
                .fillMaxWidth()
                .weight(1f, fill = false)
                .verticalScroll(rememberScrollState()),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
        if (contentHidden) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(12.dp))
                    .background(p.warningSoft)
                    .border(1.dp, p.warning.copy(alpha = 0.45f), RoundedCornerShape(12.dp))
                    .padding(horizontal = 12.dp, vertical = 9.dp),
                verticalAlignment = Alignment.Top,
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                Icon(
                    Icons.Rounded.Warning,
                    contentDescription = null,
                    tint = p.warning,
                    modifier = Modifier
                        .padding(top = 1.dp)
                        .size(15.dp)
                )
                Text(
                    text = tr(S.meeting_share_content_hidden_banner),
                    color = p.text,
                    fontSize = 11.5.sp,
                    lineHeight = 16.sp
                )
            }
        }
        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            CohavoraOutlineButton(
                text = tr(if (shareState.paused) S.meeting_share_resume else S.meeting_share_pause),
                icon = if (shareState.paused) Icons.Rounded.PlayArrow else Icons.Rounded.Pause,
                onClick = onTogglePause,
                modifier = Modifier
                    .weight(1f)
                    .testTag(CohavoraTestTags.SHARE_ACTIVE_PAUSE_BTN)
            )
            CohavoraOutlineButton(
                text = tr(if (annotationOverlayRunning) S.meeting_share_annotation_close else S.meeting_share_annotation_open),
                icon = Icons.Rounded.TouchApp,
                onClick = onToggleCrossAppAnnotation,
                modifier = Modifier
                    .weight(1f)
                    .testTag(CohavoraTestTags.SHARE_ACTIVE_ANNOTATION_BTN)
            )
        }
        if (vectorOnlyShare) {
            Text(tr(S.meeting_share_annotation_viewers_only_hint), color = p.textSub, fontSize = 12.sp)
        }

        CohavoraCard(
            containerColor = if (p.isDark) p.surfaceAlt else p.surface,
            borderColor = p.border,
            cornerRadius = 16.dp,
            contentPadding = PaddingValues(0.dp)
        ) {
            ProtectionSwitchRow(
                title = tr(S.meeting_share_active_audio_title),
                subtitle = if (shareState.systemAudioSupported) {
                    tr(if (shareState.shareSystemAudio) S.meeting_share_active_audio_sub_on else S.meeting_share_active_audio_sub_off)
                } else {
                    tr(S.meeting_share_protect_audio_sub_unsupported)
                },
                checked = shareState.shareSystemAudio,
                enabled = shareState.systemAudioSupported,
                switchTag = CohavoraTestTags.SHARE_ACTIVE_AUDIO_SWITCH,
                onCheckedChange = onToggleShareAudio
            )
            HorizontalDivider(color = p.border)
            CohavoraSwitchRow(
                title = tr(S.meeting_share_protect_privacy_title),
                subtitle = tr(S.meeting_share_active_privacy_sub),
                checked = sharePrivacyShield,
                switchTag = CohavoraTestTags.SHARE_ACTIVE_PRIVACY_SWITCH,
                onCheckedChange = onTogglePrivacyShield
            )
            HorizontalDivider(color = p.border)
            CohavoraSwitchRow(
                title = tr(S.meeting_share_protect_call_title),
                subtitle = tr(S.meeting_share_active_call_sub),
                checked = shareCallProtection,
                switchTag = CohavoraTestTags.SHARE_ACTIVE_CALL_SWITCH,
                onCheckedChange = onToggleCallProtection
            )
            HorizontalDivider(color = p.border)
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clickable { onToggleFloatingBar(!shareFloatingBar) }
                    .padding(horizontal = 14.dp, vertical = 11.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    Text(tr(S.meeting_share_protect_floating_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                    Text(
                        text = tr(if (shareFloatingBar && !overlayPermissionGranted) S.meeting_share_active_floating_sub_perm else S.meeting_share_active_floating_sub),
                        color = p.textSub,
                        fontSize = 11.5.sp
                    )
                }
                if (shareFloatingBar && !overlayPermissionGranted) {
                    Box(
                        modifier = Modifier
                            .clip(RoundedCornerShape(999.dp))
                            .background(p.accentSoft)
                            .clickable(onClick = onRequestOverlayPermission)
                            .padding(horizontal = 9.dp, vertical = 5.dp)
                    ) {
                        Text(tr(S.meeting_share_grant_permission), color = p.accent, fontSize = 11.sp, fontWeight = FontWeight.Bold)
                    }
                    Spacer(Modifier.width(8.dp))
                }
                Switch(
                    checked = shareFloatingBar,
                    onCheckedChange = onToggleFloatingBar,
                    modifier = Modifier.testTag(CohavoraTestTags.SHARE_ACTIVE_FLOATING_SWITCH),
                    colors = SwitchDefaults.colors(
                        checkedThumbColor = Color.White,
                        checkedTrackColor = p.accent,
                        uncheckedThumbColor = Color.White,
                        uncheckedTrackColor = p.border
                    )
                )
            }
            HorizontalDivider(color = p.border)
            ProtectionSwitchRow(
                title = tr(S.meeting_share_protect_dnd_title),
                subtitle = tr(
                    if (shareDndProtection && !dndPermissionGranted) {
                        S.meeting_share_active_dnd_sub_perm
                    } else {
                        S.meeting_share_active_dnd_sub
                    }
                ),
                checked = shareDndProtection,
                switchTag = CohavoraTestTags.SHARE_ACTIVE_DND_SWITCH,
                actionLabel = if (shareDndProtection && !dndPermissionGranted) {
                    tr(S.meeting_share_grant_permission)
                } else {
                    null
                },
                onActionClick = if (shareDndProtection && !dndPermissionGranted) {
                    onRequestDndPermission
                } else {
                    null
                },
                onCheckedChange = onToggleDndProtection
            )
            HorizontalDivider(color = p.border)
            ProtectionSwitchRow(
                title = tr(S.meeting_share_protect_status_bar_title),
                subtitle = tr(
                    if (shareState.statusBarCropActive) {
                        S.meeting_share_active_status_bar_sub_cropping
                    } else {
                        S.meeting_share_active_status_bar_sub
                    }
                ),
                checked = shareStatusBarMask,
                switchTag = CohavoraTestTags.SHARE_ACTIVE_STATUS_BAR_SWITCH,
                onCheckedChange = onToggleStatusBarMask
            )
            HorizontalDivider(color = p.border)
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 14.dp, vertical = 11.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Column {
                    Text(tr(S.meeting_share_quality_policy_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                    Text(shareState.qualityMode.label, color = p.textSub, fontSize = 11.5.sp)
                }
                Row(
                    modifier = Modifier
                        .clip(RoundedCornerShape(999.dp))
                        .background(if (p.isDark) p.surface else p.surfaceAlt)
                        .border(1.dp, p.border, RoundedCornerShape(999.dp))
                        .padding(3.dp),
                    horizontalArrangement = Arrangement.spacedBy(2.dp)
                ) {
                    listOf(
                        ShareQualityMode.Smooth to tr(S.meeting_share_quality_smooth),
                        ShareQualityMode.Clarity to tr(S.meeting_share_quality_clarity)
                    ).forEach { (mode, label) ->
                        val selected = shareState.qualityMode == mode
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(999.dp))
                                .background(if (selected) p.accent else Color.Transparent)
                                .clickable { onChangeQualityMode(mode) }
                                .padding(horizontal = 11.dp, vertical = 5.dp)
                        ) {
                            Text(
                                text = label,
                                color = if (selected) p.onAccent else p.textSub,
                                fontSize = 11.5.sp,
                                fontWeight = FontWeight.Bold
                            )
                        }
                    }
                }
            }
        }
        }

        Button(
            onClick = onStopShare,
            modifier = Modifier
                .fillMaxWidth()
                .height(46.dp)
                .testTag(CohavoraTestTags.SHARE_ACTIVE_STOP_BTN),
            shape = RoundedCornerShape(14.dp),
            colors = ButtonDefaults.buttonColors(
                containerColor = Color(0xFFDC2626),
                contentColor = Color.White
            )
        ) {
            Icon(Icons.AutoMirrored.Rounded.StopScreenShare, contentDescription = null, modifier = Modifier.size(18.dp))
            Spacer(Modifier.width(6.dp))
            Text(tr(S.meeting_share_stop_full), fontWeight = FontWeight.Bold, fontSize = 14.sp)
        }
    }
}
