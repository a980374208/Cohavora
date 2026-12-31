// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.channel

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
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ExitToApp
import androidx.compose.material.icons.automirrored.rounded.VolumeUp
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.AlternateEmail
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.ContentCopy
import androidx.compose.material.icons.rounded.DeleteOutline
import androidx.compose.material.icons.rounded.DoneAll
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material.icons.rounded.Link
import androidx.compose.material.icons.rounded.NotificationsActive
import androidx.compose.material.icons.rounded.NotificationsOff
import androidx.compose.material.icons.rounded.PersonRemove
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material.icons.rounded.Star
import androidx.compose.material.icons.rounded.Tag
import androidx.compose.material3.Checkbox
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Slider
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import com.cohavora.core.designsystem.AvatarCircle
import com.cohavora.core.designsystem.CohavoraOutlineButton
import com.cohavora.core.designsystem.CohavoraPrimaryButton
import com.cohavora.core.designsystem.CohavoraSwitchRow
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.LocalAppLanguage
import com.cohavora.core.designsystem.tr
import com.cohavora.core.model.AudioRoute
import com.cohavora.core.model.ContactUi
import com.cohavora.core.model.DmThreadUi
import com.cohavora.core.model.DndDurationOption
import com.cohavora.core.model.GuildChannelUi
import com.cohavora.core.model.GuildMemberUi
import com.cohavora.core.model.GuildPermissions
import com.cohavora.core.model.GuildSnapshotUi
import com.cohavora.core.model.GuildTemplatesCatalogUi
import com.cohavora.core.model.ParticipantLocalAudioPref
import com.cohavora.core.model.ResolvedAppLanguage
import com.cohavora.kernel.GuildPolicyNative
import kotlin.math.roundToInt

private val SERVER_ICON_SWATCHES = listOf(
    "#6366F1",
    "#10B981",
    "#EF4444",
    "#0EA5E9",
    "#EC4899",
    "#8B5CF6",
    "#F59E0B",
)

private val REGION_OPTIONS = listOf("cn-east", "cn-north", "cn-south", "ap-east", "us-west")

/**
 * Server Menu Bottom Sheet (`≡`) including 5-tier DND cascade selector (`15m / 1h / 8h / 24h / Until turned off`),
 * mark-all-read, generate invite code, create channel, privacy toggles, copy ID, and leave server.
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun GuildServerMenuSheet(
    guild: GuildSnapshotUi,
    currentUserId: String,
    onDismiss: () -> Unit,
    onSelectDnd: (DndDurationOption) -> Unit,
    onClearDnd: () -> Unit,
    onMarkAllRead: () -> Unit,
    onGenerateInvite: () -> Unit,
    onCreateChannel: (kind: String) -> Unit,
    onToggleAllowDm: (Boolean) -> Unit,
    onToggleSuppressEveryone: (Boolean) -> Unit,
    onCopyServerId: () -> Unit,
    onLeaveServer: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val nowMs = rememberDndClockMs(remember(guild.muteUntilMs) { listOf(guild.muteUntilMs) })
    val isDndActive = GuildPolicyNative.isDndMutedAt(guild.muteUntilMs, nowMs)
    var dndExpanded by remember { mutableStateOf(false) }

    val canCreateInvite = guild.hasPermission(GuildPermissions.CREATE_INVITE, currentUserId)
    val canManageText = guild.hasPermission(GuildPermissions.MANAGE_TEXT_CH, currentUserId)
    val canManageVoice = guild.hasPermission(GuildPermissions.MANAGE_VOICE_CH, currentUserId)
    val isOwner = guild.ownerUserId == currentUserId

    ModalBottomSheet(
        onDismissRequest = onDismiss,
        containerColor = p.surface,
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .padding(horizontal = 16.dp, vertical = 8.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                Box(
                    modifier = Modifier
                        .size(40.dp)
                        .clip(RoundedCornerShape(12.dp))
                        .background(parseGuildHexColor(guild.iconColor)),
                    contentAlignment = Alignment.Center,
                ) {
                    Text(guild.displayIconText.take(2), color = Color.White, fontWeight = FontWeight.ExtraBold)
                }
                Column(modifier = Modifier.weight(1f)) {
                    Text(guild.name, color = p.text, fontWeight = FontWeight.ExtraBold, fontSize = 16.sp)
                    Text("ID: ${guild.guildId} · ${guild.regionTag.uppercase()}", color = p.textSub, fontSize = 11.5.sp, fontFamily = FontFamily.Monospace)
                }
            }

            HorizontalDivider(color = p.border)

            // 5-tier DND Cascade Selector
            MenuActionRow(
                icon = if (isDndActive) Icons.Rounded.NotificationsActive else Icons.Rounded.NotificationsOff,
                title = if (isDndActive) {
                    tr(S.ch_menu_dnd_active)
                } else {
                    tr(S.ch_menu_dnd_server)
                },
                trailingIcon = Icons.Rounded.ExpandMore,
                onClick = { dndExpanded = !dndExpanded },
            )
            if (dndExpanded) {
                DndFiveTierCascadeList(
                    isCurrentlyMuted = isDndActive,
                    onSelectOption = { opt ->
                        onSelectDnd(opt)
                        onDismiss()
                    },
                    onTurnOff = {
                        onClearDnd()
                        onDismiss()
                    },
                )
            }

            MenuActionRow(
                icon = Icons.Rounded.DoneAll,
                title = tr(S.ch_menu_mark_server_read),
                onClick = {
                    onMarkAllRead()
                    onDismiss()
                },
            )

            if (canCreateInvite) {
                MenuActionRow(
                    icon = Icons.Rounded.Link,
                    title = tr(S.ch_menu_create_invite),
                    onClick = {
                        onGenerateInvite()
                        onDismiss()
                    },
                )
            }

            if (canManageText) {
                MenuActionRow(
                    icon = Icons.Rounded.Add,
                    title = tr(S.ch_menu_create_text_ch),
                    onClick = {
                        onDismiss()
                        onCreateChannel("text")
                    },
                )
            }
            if (canManageVoice) {
                MenuActionRow(
                    icon = Icons.AutoMirrored.Rounded.VolumeUp,
                    title = tr(S.ch_menu_create_voice_ch),
                    onClick = {
                        onDismiss()
                        onCreateChannel("voice")
                    },
                )
            }

            HorizontalDivider(color = p.border)

            CohavoraSwitchRow(
                title = tr(S.ch_menu_allow_dm),
                checked = guild.allowDirectMessages,
                onCheckedChange = onToggleAllowDm,
            )
            CohavoraSwitchRow(
                title = tr(S.ch_menu_suppress_everyone),
                checked = guild.suppressEveryone,
                onCheckedChange = onToggleSuppressEveryone,
            )

            HorizontalDivider(color = p.border)

            MenuActionRow(
                icon = Icons.Rounded.ContentCopy,
                title = tr(S.ch_menu_copy_server_id),
                onClick = {
                    onCopyServerId()
                    onDismiss()
                },
            )

            if (!isOwner) {
                MenuActionRow(
                    icon = Icons.AutoMirrored.Rounded.ExitToApp,
                    title = tr(S.ch_menu_leave_server),
                    tint = p.danger,
                    onClick = {
                        onLeaveServer()
                        onDismiss()
                    },
                )
            }
            Spacer(Modifier.height(14.dp))
        }
    }
}

/**
 * Channel Menu Bottom Sheet (`⋯`) including 5-tier DND cascade selector, follow channel,
 * mark as read, copy channel ID, and delete channel.
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun GuildChannelMenuSheet(
    guild: GuildSnapshotUi,
    channel: GuildChannelUi,
    currentUserId: String,
    onDismiss: () -> Unit,
    onSelectDnd: (DndDurationOption) -> Unit,
    onClearDnd: () -> Unit,
    onToggleFollowed: (Boolean) -> Unit,
    onMarkRead: () -> Unit,
    onCopyChannelId: () -> Unit,
    onDeleteChannel: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val nowMs = rememberDndClockMs(remember(channel.muteUntilMs) { listOf(channel.muteUntilMs) })
    val isDndActive = GuildPolicyNative.isDndMutedAt(channel.muteUntilMs, nowMs)
    var dndExpanded by remember { mutableStateOf(true) }

    val canDelete = if (channel.isVoice) {
        guild.hasPermission(GuildPermissions.MANAGE_VOICE_CH, currentUserId)
    } else {
        guild.hasPermission(GuildPermissions.MANAGE_TEXT_CH, currentUserId)
    }

    ModalBottomSheet(
        onDismissRequest = onDismiss,
        containerColor = p.surface,
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .padding(horizontal = 16.dp, vertical = 8.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                Icon(
                    imageVector = if (channel.isVoice) Icons.AutoMirrored.Rounded.VolumeUp else Icons.Rounded.Tag,
                    contentDescription = null,
                    tint = p.accent,
                )
                Text(channel.name, color = p.text, fontWeight = FontWeight.ExtraBold, fontSize = 16.sp)
            }
            HorizontalDivider(color = p.border)

            if (channel.isText) {
                MenuActionRow(
                    icon = Icons.Rounded.DoneAll,
                    title = tr(S.ch_menu_mark_ch_read),
                    onClick = {
                        onMarkRead()
                        onDismiss()
                    },
                )
                MenuActionRow(
                    icon = Icons.Rounded.Star,
                    title = if (channel.followed) {
                        tr(S.ch_menu_unfollow_ch)
                    } else {
                        tr(S.ch_menu_follow_ch)
                    },
                    onClick = {
                        onToggleFollowed(!channel.followed)
                        onDismiss()
                    },
                )
            }

            MenuActionRow(
                icon = Icons.Rounded.NotificationsOff,
                title = tr(S.ch_menu_ch_dnd_presets),
                trailingIcon = Icons.Rounded.ExpandMore,
                onClick = { dndExpanded = !dndExpanded },
            )
            if (dndExpanded) {
                DndFiveTierCascadeList(
                    isCurrentlyMuted = isDndActive,
                    onSelectOption = { opt ->
                        onSelectDnd(opt)
                        onDismiss()
                    },
                    onTurnOff = {
                        onClearDnd()
                        onDismiss()
                    },
                )
            }

            MenuActionRow(
                icon = Icons.Rounded.ContentCopy,
                title = tr(S.ch_menu_copy_ch_id),
                onClick = {
                    onCopyChannelId()
                    onDismiss()
                },
            )

            if (canDelete) {
                MenuActionRow(
                    icon = Icons.Rounded.DeleteOutline,
                    title = tr(S.ch_menu_delete_ch),
                    tint = p.danger,
                    onClick = {
                        onDeleteChannel()
                        onDismiss()
                    },
                )
            }
            Spacer(Modifier.height(14.dp))
        }
    }
}

@Composable
private fun DndFiveTierCascadeList(
    isCurrentlyMuted: Boolean,
    onSelectOption: (DndDurationOption) -> Unit,
    onTurnOff: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(12.dp))
            .background(p.surfaceAlt)
            .padding(8.dp),
        verticalArrangement = Arrangement.spacedBy(4.dp),
    ) {
        if (isCurrentlyMuted) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(8.dp))
                    .background(p.accentSoft)
                    .clickable(onClick = onTurnOff)
                    .padding(horizontal = 12.dp, vertical = 8.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Text(
                    text = tr(S.ch_dnd_turn_off),
                    color = p.accent,
                    fontWeight = FontWeight.Bold,
                    fontSize = 13.sp,
                )
                Icon(Icons.Rounded.Check, contentDescription = null, tint = p.accent, modifier = Modifier.size(16.dp))
            }
        }
        DndDurationOption.entries.forEach { option ->
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(8.dp))
                    .clickable { onSelectOption(option) }
                    .padding(horizontal = 12.dp, vertical = 8.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Text(
                    text = tr(option.labelRef),
                    color = p.text,
                    fontSize = 13.sp,
                    fontWeight = FontWeight.Medium,
                )
            }
        }
    }
}

/**
 * Member Long-Press / Context Sheet:
 * - Member profile summary (avatar, nickname, ID, signature);
 * - `@提及` and `发私信` actions;
 * - 0%–200% per-user local volume slider (`GuildPolicyNative.clampParticipantVolumePercent` & `participantVolumeToLinearGain`) + Local Mute toggle;
 * - Role management checkboxes (`全权管理员 / 文字频道管理员 / 语音频道管理员`);
 * - `移出语音频道` moderation action.
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun GuildMemberContextSheet(
    guild: GuildSnapshotUi,
    targetUserId: String,
    targetNickname: String,
    targetSignature: String,
    targetAvatarColor: String,
    targetRoleIds: List<String>,
    activeVoiceChannelId: String,
    currentUserId: String,
    initialAudioPref: ParticipantLocalAudioPref,
    onDismiss: () -> Unit,
    onMention: (String) -> Unit,
    onSendDm: (String) -> Unit,
    onUpdateLocalAudioPref: (volumePercent: Int, locallyMuted: Boolean, persist: Boolean) -> Unit,
    onUpdateMemberRoles: (List<String>) -> Unit,
    onKickFromVoice: (channelId: String) -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val isSelf = targetUserId == currentUserId
    val canManageRoles = !isSelf && guild.hasPermission(GuildPermissions.MANAGE_ROLES, currentUserId) &&
        targetUserId != guild.ownerUserId
    val canKickVoice = !isSelf && activeVoiceChannelId.isNotBlank() &&
        guild.hasPermission(GuildPermissions.KICK_VOICE, currentUserId) &&
        targetUserId != guild.ownerUserId

    var sliderVolume by remember(targetUserId, initialAudioPref.volumePercent) {
        mutableFloatStateOf(initialAudioPref.volumePercent.toFloat())
    }
    var locallyMuted by remember(targetUserId, initialAudioPref.locallyMuted) {
        mutableStateOf(initialAudioPref.locallyMuted)
    }
    var selectedRoles by remember(targetUserId, targetRoleIds) {
        mutableStateOf(targetRoleIds.toSet())
    }

    val clampedPercent = GuildPolicyNative.clampParticipantVolumePercent(sliderVolume.roundToInt())
    val linearGain = GuildPolicyNative.participantVolumeToLinearGain(clampedPercent)

    val manageableRoles = remember(guild.roles) {
        guild.roles.filter { it.key in setOf("admin", "text_admin", "voice_admin") || !it.isSystem }
    }

    ModalBottomSheet(
        onDismissRequest = onDismiss,
        containerColor = p.surface,
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .padding(horizontal = 16.dp, vertical = 8.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            // Profile Header
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                AvatarCircle(
                    initials = targetNickname.ifBlank { targetUserId }.take(1).uppercase(),
                    backgroundColor = parseGuildHexColor(targetAvatarColor, p.accent),
                    size = 46.dp,
                )
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = targetNickname.ifBlank { targetUserId },
                        color = p.text,
                        fontWeight = FontWeight.ExtraBold,
                        fontSize = 16.sp,
                    )
                    Text(
                        text = "UID: $targetUserId",
                        color = p.textMuted,
                        fontSize = 11.sp,
                        fontFamily = FontFamily.Monospace,
                    )
                    if (targetSignature.isNotBlank()) {
                        Text(targetSignature, color = p.textSub, fontSize = 12.sp, maxLines = 2)
                    }
                }
            }

            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                CohavoraOutlineButton(
                    text = tr(S.ch_member_mention_btn),
                    icon = Icons.Rounded.AlternateEmail,
                    height = 36.dp,
                    modifier = Modifier.weight(1f),
                    onClick = {
                        onMention(targetNickname.ifBlank { targetUserId })
                        onDismiss()
                    },
                )
                if (!isSelf) {
                    CohavoraPrimaryButton(
                        text = tr(S.ch_member_dm_btn),
                        height = 36.dp,
                        modifier = Modifier.weight(1f),
                        onClick = {
                            onSendDm(targetUserId)
                            onDismiss()
                        },
                    )
                }
            }

            if (!isSelf) {
                HorizontalDivider(color = p.border)

                // 0% - 200% Per-User Local Volume Slider & Local Mute
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(14.dp))
                        .background(p.surfaceAlt)
                        .padding(12.dp),
                    verticalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween,
                    ) {
                        Text(
                            text = tr(S.ch_member_local_volume),
                            color = p.text,
                            fontWeight = FontWeight.Bold,
                            fontSize = 13.5.sp,
                        )
                        Row(
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(8.dp),
                        ) {
                            Text(
                                text = "$clampedPercent% (${String.format(java.util.Locale.US, "%.2fx", linearGain)})",
                                color = p.accent,
                                fontWeight = FontWeight.Bold,
                                fontSize = 12.5.sp,
                                fontFamily = FontFamily.Monospace,
                            )
                            if (clampedPercent != 100) {
                                Text(
                                    text = tr(S.ch_reset_btn),
                                    color = p.textSub,
                                    fontSize = 11.sp,
                                    modifier = Modifier
                                        .clip(RoundedCornerShape(6.dp))
                                        .background(p.surface)
                                        .clickable {
                                            sliderVolume = 100f
                                            onUpdateLocalAudioPref(100, locallyMuted, true)
                                        }
                                        .padding(horizontal = 6.dp, vertical = 2.dp),
                                )
                            }
                        }
                    }

                    Slider(
                        value = sliderVolume,
                        onValueChange = { next ->
                            sliderVolume = next
                            onUpdateLocalAudioPref(next.roundToInt(), locallyMuted, false)
                        },
                        onValueChangeFinished = {
                            onUpdateLocalAudioPref(sliderVolume.roundToInt(), locallyMuted, true)
                        },
                        valueRange = 0f..200f,
                    )

                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween,
                    ) {
                        Text(
                            text = tr(S.ch_member_local_mute),
                            color = p.text,
                            fontWeight = FontWeight.SemiBold,
                            fontSize = 13.sp,
                        )
                        Switch(
                            checked = locallyMuted,
                            onCheckedChange = { muted ->
                                locallyMuted = muted
                                onUpdateLocalAudioPref(clampedPercent, muted, true)
                            },
                        )
                    }
                }
            }

            // Role Management (Admin / Text Channel Moderator / Voice Channel Moderator)
            if (canManageRoles && manageableRoles.isNotEmpty()) {
                HorizontalDivider(color = p.border)
                Text(
                    text = tr(S.ch_member_manage_roles),
                    color = p.text,
                    fontWeight = FontWeight.Bold,
                    fontSize = 13.5.sp,
                )
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(14.dp))
                        .background(p.surfaceAlt)
                        .padding(8.dp),
                ) {
                    manageableRoles.forEach { role ->
                        val checked = role.roleId in selectedRoles
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .clip(RoundedCornerShape(8.dp))
                                .clickable {
                                    val next = if (checked) selectedRoles - role.roleId else selectedRoles + role.roleId
                                    selectedRoles = next
                                    onUpdateMemberRoles(next.toList())
                                }
                                .padding(horizontal = 8.dp, vertical = 4.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.SpaceBetween,
                        ) {
                            Row(
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(8.dp),
                            ) {
                                Box(
                                    modifier = Modifier
                                        .size(10.dp)
                                        .clip(CircleShape)
                                        .background(parseGuildHexColor(role.colorHex, p.accent)),
                                )
                                Text(role.name, color = p.text, fontSize = 13.sp, fontWeight = FontWeight.Medium)
                            }
                            Checkbox(
                                checked = checked,
                                onCheckedChange = { isChecked ->
                                    val next = if (isChecked) selectedRoles + role.roleId else selectedRoles - role.roleId
                                    selectedRoles = next
                                    onUpdateMemberRoles(next.toList())
                                },
                            )
                        }
                    }
                }
            }

            // Kick from Voice Channel
            if (canKickVoice) {
                HorizontalDivider(color = p.border)
                MenuActionRow(
                    icon = Icons.Rounded.PersonRemove,
                    title = tr(S.ch_member_kick_voice),
                    tint = p.danger,
                    onClick = {
                        onKickFromVoice(activeVoiceChannelId)
                        onDismiss()
                    },
                )
            }
            Spacer(Modifier.height(14.dp))
        }
    }
}

/**
 * Two-Column / Step-by-Step "选择服务器模板" Create & Join Server Dialog:
 * - Reads `GuildPolicyNative.buildGuildTemplatesCatalogJson` (`free` + 5 preset templates);
 * - Left pane (or top row on compact phones): `我要自由创建` + 5 preset templates;
 * - Right pane: live preview of Text Channels, Voice Channels (capacity & bitrate), and 3 Management Roles,
 *   plus Server Name, Icon Text, Color Swatch, and Region Node selector;
 * - Second tab: Join existing server by Invite Code or 8-digit Server ID (`/guild/join_by_invite`).
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun CreateOrJoinGuildDialog(
    catalog: GuildTemplatesCatalogUi,
    defaultUserName: String,
    isExpandedLayout: Boolean,
    busy: Boolean,
    onDismiss: () -> Unit,
    onCreateGuild: (name: String, iconText: String, iconColor: String, templateKey: String, regionTag: String) -> Unit,
    onJoinByInvite: (codeOrGuildId: String) -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val templates = catalog.templates

    var modeTab by remember { mutableStateOf(0) } // 0 = Create from Template, 1 = Join by Invite / ID
    var selectedTemplateKey by remember(templates) {
        mutableStateOf(templates.firstOrNull()?.key ?: "free")
    }
    val activeTemplate = templates.firstOrNull { it.key == selectedTemplateKey } ?: templates.firstOrNull()

    val defaultServerName = tr(S.ch_default_server_name, defaultUserName)
    var serverName by remember(selectedTemplateKey, defaultServerName) {
        val tplName = activeTemplate?.name.orEmpty()
        mutableStateOf(
            if (selectedTemplateKey == "free" || tplName.isEmpty()) {
                defaultServerName
            } else {
                "$defaultUserName · $tplName"
            }
        )
    }
    var iconText by remember(selectedTemplateKey) {
        mutableStateOf(activeTemplate?.iconText?.ifBlank { "G" } ?: "G")
    }
    var iconColor by remember(selectedTemplateKey) {
        mutableStateOf(activeTemplate?.iconColor?.ifBlank { "#6366F1" } ?: "#6366F1")
    }
    var regionTag by remember { mutableStateOf("cn-east") }
    var inviteInput by remember { mutableStateOf("") }

    Dialog(
        onDismissRequest = onDismiss,
        properties = DialogProperties(usePlatformDefaultWidth = false),
    ) {
        Surface(
            modifier = Modifier
                .fillMaxWidth(if (isExpandedLayout) 0.86f else 0.94f)
                .heightIn(max = 620.dp),
            shape = RoundedCornerShape(22.dp),
            color = p.surface,
            border = BorderStroke(1.dp, p.border),
        ) {
            Column(modifier = Modifier.padding(16.dp)) {
                // Header + Mode Tabs
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween,
                ) {
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        DialogTabPill(
                            text = tr(S.ch_tab_choose_template),
                            selected = modeTab == 0,
                            onClick = { modeTab = 0 },
                        )
                        DialogTabPill(
                            text = tr(S.ch_tab_join_existing),
                            selected = modeTab == 1,
                            onClick = { modeTab = 1 },
                        )
                    }
                    IconButton(onClick = onDismiss, modifier = Modifier.size(30.dp)) {
                        Icon(Icons.Rounded.Close, contentDescription = null, tint = p.textSub)
                    }
                }

                Spacer(Modifier.height(10.dp))
                HorizontalDivider(color = p.border)
                Spacer(Modifier.height(10.dp))

                if (modeTab == 1) {
                    // Join by Invite Code or 8-digit Server ID
                    Column(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(vertical = 8.dp),
                        verticalArrangement = Arrangement.spacedBy(12.dp),
                    ) {
                        Text(
                            text = tr(S.ch_join_server_desc),
                            color = p.textSub,
                            fontSize = 13.sp,
                        )
                        OutlinedTextField(
                            value = inviteInput,
                            onValueChange = { inviteInput = it },
                            modifier = Modifier.fillMaxWidth(),
                            placeholder = {
                                Text(tr(S.ch_join_server_placeholder))
                            },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp),
                        )
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.End,
                        ) {
                            CohavoraPrimaryButton(
                                text = tr(S.ch_join_server_btn),
                                enabled = inviteInput.isNotBlank() && !busy,
                                onClick = { onJoinByInvite(inviteInput.trim()) },
                            )
                        }
                    }
                } else {
                    // Create Server from Template (Two-Column on Expanded, Stacked on Compact)
                    if (isExpandedLayout) {
                        Row(
                            modifier = Modifier
                                .weight(1f, fill = false)
                                .fillMaxWidth(),
                            horizontalArrangement = Arrangement.spacedBy(14.dp),
                        ) {
                            // Left Column: `我要自由创建` + 5 Preset Templates
                            LazyColumn(
                                modifier = Modifier
                                    .width(220.dp)
                                    .fillMaxHeight(),
                                verticalArrangement = Arrangement.spacedBy(6.dp),
                            ) {
                                items(items = templates, key = { "tpl_${it.key}" }) { tpl ->
                                    val isFree = tpl.key == "free"
                                    val selected = tpl.key == selectedTemplateKey
                                    Surface(
                                        modifier = Modifier
                                            .fillMaxWidth()
                                            .clip(RoundedCornerShape(13.dp))
                                            .clickable { selectedTemplateKey = tpl.key },
                                        shape = RoundedCornerShape(13.dp),
                                        color = if (selected) p.accentSoft else p.surfaceAlt,
                                        border = BorderStroke(
                                            1.dp,
                                            if (selected) p.accent else p.border
                                        ),
                                    ) {
                                        Row(
                                            modifier = Modifier.padding(10.dp),
                                            verticalAlignment = Alignment.CenterVertically,
                                            horizontalArrangement = Arrangement.spacedBy(9.dp),
                                        ) {
                                            Box(
                                                modifier = Modifier
                                                    .size(34.dp)
                                                    .clip(RoundedCornerShape(10.dp))
                                                    .background(parseGuildHexColor(tpl.iconColor)),
                                                contentAlignment = Alignment.Center,
                                            ) {
                                                Text(tpl.iconText.take(2), color = Color.White, fontWeight = FontWeight.Bold, fontSize = 12.sp)
                                            }
                                            Column(modifier = Modifier.weight(1f)) {
                                                Text(
                                                    text = if (isFree) {
                                                        tr(S.ch_template_free_full)
                                                    } else {
                                                        tpl.name
                                                    },
                                                    color = p.text,
                                                    fontWeight = FontWeight.Bold,
                                                    fontSize = 13.sp,
                                                    maxLines = 1,
                                                    overflow = TextOverflow.Ellipsis,
                                                )
                                                Text(
                                                    text = "${tpl.textChannels.size} # · ${tpl.voiceChannels.size} 🔊",
                                                    color = p.textMuted,
                                                    fontSize = 10.5.sp,
                                                )
                                            }
                                        }
                                    }
                                }
                            }

                            // Right Column: Live Structure & Roles Preview + Server Name Config
                            TemplatePreviewAndFormColumn(
                                activeTemplate = activeTemplate,
                                serverName = serverName,
                                onServerNameChange = { serverName = it },
                                iconText = iconText,
                                onIconTextChange = { iconText = it.take(2) },
                                iconColor = iconColor,
                                onIconColorChange = { iconColor = it },
                                regionTag = regionTag,
                                onRegionTagChange = { regionTag = it },
                                busy = busy,
                                onCreate = {
                                    onCreateGuild(serverName, iconText, iconColor, selectedTemplateKey, regionTag)
                                },
                                modifier = Modifier.weight(1f),
                            )
                        }
                    } else {
                        // Compact Phone Step / Stacked View
                        Column(
                            modifier = Modifier
                                .fillMaxWidth()
                                .verticalScroll(rememberScrollState()),
                            verticalArrangement = Arrangement.spacedBy(10.dp),
                        ) {
                            LazyRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                items(items = templates, key = { "tpl_chip_${it.key}" }) { tpl ->
                                    val selected = tpl.key == selectedTemplateKey
                                    val label = if (tpl.key == "free") {
                                        tr(S.ch_template_free_short)
                                    } else tpl.name
                                    Row(
                                        modifier = Modifier
                                            .clip(RoundedCornerShape(12.dp))
                                            .background(if (selected) p.accentSoft else p.surfaceAlt)
                                            .border(1.dp, if (selected) p.accent else p.border, RoundedCornerShape(12.dp))
                                            .clickable { selectedTemplateKey = tpl.key }
                                            .padding(horizontal = 12.dp, vertical = 8.dp),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                                    ) {
                                        Box(
                                            modifier = Modifier
                                                .size(10.dp)
                                                .clip(CircleShape)
                                                .background(parseGuildHexColor(tpl.iconColor)),
                                        )
                                        Text(label, color = p.text, fontWeight = FontWeight.Bold, fontSize = 12.5.sp)
                                    }
                                }
                            }

                            TemplatePreviewAndFormColumn(
                                activeTemplate = activeTemplate,
                                serverName = serverName,
                                onServerNameChange = { serverName = it },
                                iconText = iconText,
                                onIconTextChange = { iconText = it.take(2) },
                                iconColor = iconColor,
                                onIconColorChange = { iconColor = it },
                                regionTag = regionTag,
                                onRegionTagChange = { regionTag = it },
                                busy = busy,
                                onCreate = {
                                    onCreateGuild(serverName, iconText, iconColor, selectedTemplateKey, regionTag)
                                },
                                scrollable = false,
                                modifier = Modifier.fillMaxWidth(),
                            )
                        }
                    }
                }
            }
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun TemplatePreviewAndFormColumn(
    activeTemplate: com.cohavora.core.model.GuildTemplateSpecUi?,
    serverName: String,
    onServerNameChange: (String) -> Unit,
    iconText: String,
    onIconTextChange: (String) -> Unit,
    iconColor: String,
    onIconColorChange: (String) -> Unit,
    regionTag: String,
    onRegionTagChange: (String) -> Unit,
    busy: Boolean,
    onCreate: () -> Unit,
    scrollable: Boolean = true,
    modifier: Modifier = Modifier,
) {
    val p = CohavoraThemeTokens.palette

    Column(
        modifier = if (scrollable) {
            modifier.verticalScroll(rememberScrollState())
        } else {
            modifier
        },
        verticalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        if (activeTemplate != null) {
            Text(activeTemplate.description, color = p.textSub, fontSize = 12.sp)

            // Live Channel & Role Structure Preview Card
            Surface(
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(14.dp),
                color = p.surfaceAlt,
                border = BorderStroke(1.dp, p.border),
            ) {
                Column(
                    modifier = Modifier.padding(12.dp),
                    verticalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    Text(
                        text = tr(S.ch_template_preview_title),
                        color = p.text,
                        fontWeight = FontWeight.Bold,
                        fontSize = 12.5.sp,
                    )
                    FlowRow(
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                        verticalArrangement = Arrangement.spacedBy(5.dp),
                    ) {
                        activeTemplate.textChannels.forEach { ch ->
                            PreviewTag("# ${ch.name}", p.accent)
                        }
                        activeTemplate.voiceChannels.forEach { ch ->
                            val cap = if (ch.userLimit > 0) " (${ch.userLimit}P)" else ""
                            PreviewTag("🔊 ${ch.name}$cap", OopzNeonGreenStrong)
                        }
                    }
                    if (activeTemplate.managementRoles.isNotEmpty()) {
                        FlowRow(
                            horizontalArrangement = Arrangement.spacedBy(6.dp),
                            verticalArrangement = Arrangement.spacedBy(4.dp),
                        ) {
                            activeTemplate.managementRoles.forEach { role ->
                                PreviewTag("★ ${role.name}", parseGuildHexColor(role.colorHex, p.warning))
                            }
                        }
                    }
                }
            }
        }

        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            OutlinedTextField(
                value = serverName,
                onValueChange = onServerNameChange,
                modifier = Modifier.weight(1f),
                label = { Text(tr(S.ch_server_name_label), fontSize = 11.5.sp) },
                singleLine = true,
                shape = RoundedCornerShape(12.dp),
            )
            OutlinedTextField(
                value = iconText,
                onValueChange = onIconTextChange,
                modifier = Modifier.width(78.dp),
                label = { Text(tr(S.ch_server_icon_label), fontSize = 11.5.sp) },
                singleLine = true,
                shape = RoundedCornerShape(12.dp),
            )
        }

        // Swatch & Region Picker
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                SERVER_ICON_SWATCHES.forEach { hex ->
                    val selected = hex.equals(iconColor, ignoreCase = true)
                    Box(
                        modifier = Modifier
                            .size(24.dp)
                            .clip(CircleShape)
                            .background(parseGuildHexColor(hex))
                            .then(if (selected) Modifier.border(2.dp, p.text, CircleShape) else Modifier)
                            .clickable { onIconColorChange(hex) },
                    )
                }
            }
        }

        FlowRow(
            horizontalArrangement = Arrangement.spacedBy(6.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            REGION_OPTIONS.forEach { reg ->
                val selected = reg == regionTag
                Box(
                    modifier = Modifier
                        .clip(RoundedCornerShape(8.dp))
                        .background(if (selected) p.accentSoft else p.surfaceAlt)
                        .border(1.dp, if (selected) p.accent else p.border, RoundedCornerShape(8.dp))
                        .clickable { onRegionTagChange(reg) }
                        .padding(horizontal = 9.dp, vertical = 4.dp),
                ) {
                    Text(
                        text = reg.uppercase(),
                        color = if (selected) p.accent else p.textSub,
                        fontSize = 11.sp,
                        fontWeight = FontWeight.Bold,
                    )
                }
            }
        }

        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.End,
        ) {
            CohavoraPrimaryButton(
                text = tr(S.ch_create_server_btn),
                enabled = serverName.isNotBlank() && !busy,
                onClick = onCreate,
            )
        }
    }
}

@Composable
fun CreateChannelDialog(
    initialKind: String,
    onDismiss: () -> Unit,
    onConfirm: (kind: String, name: String, topic: String, userLimit: Int, bitrateKbps: Int) -> Unit = { _, _, _, _, _ -> },
    initialExposeVoicePresence: Boolean = false,
    onConfirmWithOptions: (
        (
            kind: String,
            name: String,
            topic: String,
            userLimit: Int,
            bitrateKbps: Int,
            exposeVoicePresence: Boolean,
        ) -> Unit
    )? = null,
) {
    val p = CohavoraThemeTokens.palette
    val lang = LocalAppLanguage.current
    val isZh = lang == ResolvedAppLanguage.Chinese || lang == ResolvedAppLanguage.TraditionalChinese
    var kind by remember { mutableStateOf(initialKind.ifBlank { "text" }) }
    var name by remember { mutableStateOf("") }
    var topic by remember { mutableStateOf("") }
    var userLimit by remember { mutableFloatStateOf(0f) }
    var bitrateKbps by remember { mutableStateOf(96) }
    var exposeVoicePresence by remember(initialExposeVoicePresence) {
        mutableStateOf(initialExposeVoicePresence)
    }

    Dialog(onDismissRequest = onDismiss) {
        Surface(
            shape = RoundedCornerShape(20.dp),
            color = p.surface,
            border = BorderStroke(1.dp, p.border),
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .verticalScroll(rememberScrollState())
                    .padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                Text(
                    text = tr(S.ch_create_channel_title),
                    color = p.text,
                    fontWeight = FontWeight.ExtraBold,
                    fontSize = 16.sp,
                )
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    DialogTabPill(
                        text = tr(S.ch_tab_text_channel),
                        selected = kind == "text",
                        onClick = { kind = "text" },
                    )
                    DialogTabPill(
                        text = tr(S.ch_tab_voice_channel),
                        selected = kind == "voice",
                        onClick = { kind = "voice" },
                    )
                }
                OutlinedTextField(
                    value = name,
                    onValueChange = { name = it },
                    modifier = Modifier.fillMaxWidth(),
                    label = { Text(tr(S.ch_channel_name_label)) },
                    singleLine = true,
                    shape = RoundedCornerShape(12.dp),
                )
                OutlinedTextField(
                    value = topic,
                    onValueChange = { topic = it },
                    modifier = Modifier.fillMaxWidth(),
                    label = { Text(tr(S.ch_channel_topic_label)) },
                    singleLine = true,
                    shape = RoundedCornerShape(12.dp),
                )
                if (kind == "voice") {
                    val limitInt = userLimit.roundToInt()
                    Text(
                        text = if (limitInt == 0) {
                            tr(S.ch_user_limit_unlimited)
                        } else {
                            tr(S.ch_user_limit_value, limitInt)
                        },
                        color = p.textSub,
                        fontSize = 12.sp,
                    )
                    Slider(
                        value = userLimit,
                        onValueChange = { userLimit = it },
                        valueRange = 0f..50f,
                    )
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        listOf(64, 96, 128).forEach { kbps ->
                            DialogTabPill(
                                text = "${kbps}kbps",
                                selected = bitrateKbps == kbps,
                                onClick = { bitrateKbps = kbps },
                            )
                        }
                    }
                    CohavoraSwitchRow(
                        title = if (isZh) "允许非权限成员查看在麦列表" else "Show voice roster without access",
                        subtitle = if (isZh) {
                            "开启后，即使频道受限或加密，其他成员仍可查看当前在麦人员"
                        } else {
                            "Allow members to see who is in voice even when the channel is locked or restricted"
                        },
                        checked = exposeVoicePresence,
                        onCheckedChange = { exposeVoicePresence = it },
                        modifier = Modifier
                            .clip(RoundedCornerShape(12.dp))
                            .background(p.surfaceAlt),
                    )
                }
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.End),
                ) {
                    CohavoraOutlineButton(
                        text = tr(S.ch_cancel_btn),
                        height = 36.dp,
                        onClick = onDismiss,
                    )
                    CohavoraPrimaryButton(
                        text = tr(S.ch_create_btn),
                        height = 36.dp,
                        enabled = name.isNotBlank(),
                        onClick = {
                            val cleanName = name.trim()
                            val cleanTopic = topic.trim()
                            val limitVal = userLimit.roundToInt()
                            val effectiveExpose = kind == "voice" && exposeVoicePresence
                            if (onConfirmWithOptions != null) {
                                onConfirmWithOptions(
                                    kind,
                                    cleanName,
                                    cleanTopic,
                                    limitVal,
                                    bitrateKbps,
                                    effectiveExpose,
                                )
                            } else {
                                onConfirm(kind, cleanName, cleanTopic, limitVal, bitrateKbps)
                            }
                            onDismiss()
                        },
                    )
                }
            }
        }
    }
}

@Composable
fun QuickSwitcherSearchDialog(
    guilds: List<GuildSnapshotUi>,
    contacts: List<ContactUi>,
    dmThreads: List<DmThreadUi>,
    onDismiss: () -> Unit,
    onJumpToTextChannel: (guildId: String, channelId: String) -> Unit,
    onJumpToVoiceChannel: (guildId: String, channelId: String) -> Unit,
    onJumpToDmPeer: (peerUserId: String) -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    var query by remember { mutableStateOf("") }
    val q = query.trim().lowercase()

    Dialog(onDismissRequest = onDismiss) {
        Surface(
            modifier = Modifier
                .fillMaxWidth()
                .heightIn(max = 480.dp),
            shape = RoundedCornerShape(20.dp),
            color = p.surface,
            border = BorderStroke(1.dp, p.border),
        ) {
            Column(
                modifier = Modifier.padding(14.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                OutlinedTextField(
                    value = query,
                    onValueChange = { query = it },
                    modifier = Modifier.fillMaxWidth(),
                    placeholder = {
                        Text(
                            tr(S.ch_quick_switcher_placeholder),
                            fontSize = 12.5.sp,
                        )
                    },
                    leadingIcon = { Icon(Icons.Rounded.Search, contentDescription = null, tint = p.textSub) },
                    singleLine = true,
                    shape = RoundedCornerShape(14.dp),
                )

                LazyColumn(
                    modifier = Modifier
                        .fillMaxWidth()
                        .heightIn(max = 360.dp),
                    verticalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    guilds.forEach { g ->
                        g.channels.filter { !it.isCategory }.forEach { ch ->
                            val matches = q.isEmpty() ||
                                ch.name.lowercase().contains(q) ||
                                g.name.lowercase().contains(q)
                            if (matches) {
                                item(key = "qs_ch_${g.guildId}_${ch.channelId}") {
                                    Row(
                                        modifier = Modifier
                                            .fillMaxWidth()
                                            .clip(RoundedCornerShape(10.dp))
                                            .clickable {
                                                if (ch.isVoice) {
                                                    onJumpToVoiceChannel(g.guildId, ch.channelId)
                                                } else {
                                                    onJumpToTextChannel(g.guildId, ch.channelId)
                                                }
                                                onDismiss()
                                            }
                                            .padding(horizontal = 10.dp, vertical = 8.dp),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.SpaceBetween,
                                    ) {
                                        Text(
                                            text = if (ch.isVoice) "🔊 ${ch.name}" else "# ${ch.name}",
                                            color = p.text,
                                            fontWeight = FontWeight.SemiBold,
                                            fontSize = 13.sp,
                                        )
                                        Text(g.name, color = p.textMuted, fontSize = 11.sp)
                                    }
                                }
                            }
                        }
                    }

                    contacts.filter { !it.isBlocked && (q.isEmpty() || it.name.lowercase().contains(q) || it.userId.lowercase().contains(q)) }
                        .forEach { c ->
                            item(key = "qs_friend_${c.userId}") {
                                Row(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .clip(RoundedCornerShape(10.dp))
                                        .clickable {
                                            onJumpToDmPeer(c.userId)
                                            onDismiss()
                                        }
                                        .padding(horizontal = 10.dp, vertical = 8.dp),
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.SpaceBetween,
                                ) {
                                    Text("@ ${c.name}", color = p.text, fontWeight = FontWeight.SemiBold, fontSize = 13.sp)
                                    Text(tr(S.ch_quick_switcher_dm_tag), color = p.accent, fontSize = 11.sp)
                                }
                            }
                        }

                    dmThreads.filter { t ->
                        contacts.none { it.userId == t.peerUserId } &&
                            (q.isEmpty() || t.displayName.lowercase().contains(q))
                    }.forEach { t ->
                        item(key = "qs_dm_${t.threadId}") {
                            Row(
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .clip(RoundedCornerShape(10.dp))
                                    .clickable {
                                        onJumpToDmPeer(t.peerUserId)
                                        onDismiss()
                                    }
                                    .padding(horizontal = 10.dp, vertical = 8.dp),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.SpaceBetween,
                            ) {
                                Text("@ ${t.displayName}", color = p.text, fontWeight = FontWeight.SemiBold, fontSize = 13.sp)
                                Text(tr(S.ch_quick_switcher_thread_tag), color = p.textMuted, fontSize = 11.sp)
                            }
                        }
                    }
                }
            }
        }
    }
}

@Composable
fun AddFriendDirectoryDialog(
    directoryResults: List<ContactUi>,
    onDismiss: () -> Unit,
    onSearchDirectory: (String) -> Unit,
    onSendFriendRequest: (userId: String, greeting: String) -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val defaultGreeting = tr(S.ch_add_friend_default_greeting)
    var keyword by remember { mutableStateOf("") }
    var greeting by remember { mutableStateOf(defaultGreeting) }

    Dialog(onDismissRequest = onDismiss) {
        Surface(
            modifier = Modifier
                .fillMaxWidth()
                .heightIn(max = 500.dp),
            shape = RoundedCornerShape(20.dp),
            color = p.surface,
            border = BorderStroke(1.dp, p.border),
        ) {
            Column(
                modifier = Modifier.padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                Text(
                    text = tr(S.ch_add_friend),
                    color = p.text,
                    fontWeight = FontWeight.ExtraBold,
                    fontSize = 16.sp,
                )
                OutlinedTextField(
                    value = keyword,
                    onValueChange = {
                        keyword = it
                        onSearchDirectory(it)
                    },
                    modifier = Modifier.fillMaxWidth(),
                    placeholder = { Text(tr(S.ch_add_friend_search_placeholder), fontSize = 12.5.sp) },
                    singleLine = true,
                    shape = RoundedCornerShape(12.dp),
                )
                OutlinedTextField(
                    value = greeting,
                    onValueChange = { greeting = it },
                    modifier = Modifier.fillMaxWidth(),
                    label = { Text(tr(S.ch_add_friend_greeting_label), fontSize = 11.5.sp) },
                    singleLine = true,
                    shape = RoundedCornerShape(12.dp),
                )

                if (keyword.isNotBlank() && directoryResults.isEmpty()) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Text(
                            text = tr(S.ch_add_friend_direct_id_hint, keyword.trim()),
                            color = p.textSub,
                            fontSize = 12.sp,
                            modifier = Modifier.weight(1f),
                        )
                        CohavoraPrimaryButton(
                            text = tr(S.ch_send_request_btn),
                            height = 34.dp,
                            onClick = {
                                onSendFriendRequest(keyword.trim(), greeting.trim())
                                onDismiss()
                            },
                        )
                    }
                }

                LazyColumn(
                    modifier = Modifier
                        .fillMaxWidth()
                        .heightIn(max = 240.dp),
                    verticalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    items(items = directoryResults, key = { "dir_${it.userId}" }) { user ->
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .clip(RoundedCornerShape(12.dp))
                                .background(p.surfaceAlt)
                                .padding(10.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.SpaceBetween,
                        ) {
                            Column(modifier = Modifier.weight(1f)) {
                                Text(user.name, color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                                Text("ID: ${user.userId}", color = p.textMuted, fontSize = 11.sp, fontFamily = FontFamily.Monospace)
                            }
                            CohavoraPrimaryButton(
                                text = tr(S.ch_add_btn),
                                height = 32.dp,
                                onClick = {
                                    onSendFriendRequest(user.userId, greeting.trim())
                                    onDismiss()
                                },
                            )
                        }
                    }
                }
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun ChannelAudioRoutePickerSheet(
    currentRoute: AudioRoute,
    onDismiss: () -> Unit,
    onSelectRoute: (AudioRoute) -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    ModalBottomSheet(
        onDismissRequest = onDismiss,
        containerColor = p.surface,
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 16.dp, vertical = 10.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            Text(
                text = tr(S.ch_audio_route_picker_title),
                color = p.text,
                fontWeight = FontWeight.ExtraBold,
                fontSize = 16.sp,
            )
            AudioRoute.entries.forEach { route ->
                val selected = route == currentRoute
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(12.dp))
                        .background(if (selected) p.accentSoft else p.surfaceAlt)
                        .clickable {
                            onSelectRoute(route)
                            onDismiss()
                        }
                        .padding(horizontal = 14.dp, vertical = 11.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween,
                ) {
                    Text(tr(route.labelRef), color = p.text, fontWeight = FontWeight.SemiBold, fontSize = 14.sp)
                    if (selected) {
                        Icon(Icons.Rounded.Check, contentDescription = null, tint = p.accent, modifier = Modifier.size(18.dp))
                    }
                }
            }
            Spacer(Modifier.height(14.dp))
        }
    }
}

@Composable
private fun MenuActionRow(
    icon: ImageVector,
    title: String,
    tint: Color? = null,
    trailingIcon: ImageVector? = null,
    onClick: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val resolvedTint = tint ?: p.text
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(12.dp))
            .clickable(onClick = onClick)
            .padding(horizontal = 10.dp, vertical = 10.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        Icon(icon, contentDescription = null, tint = resolvedTint, modifier = Modifier.size(19.dp))
        Text(
            text = title,
            color = resolvedTint,
            fontWeight = FontWeight.SemiBold,
            fontSize = 14.sp,
            modifier = Modifier.weight(1f),
        )
        if (trailingIcon != null) {
            Icon(trailingIcon, contentDescription = null, tint = p.textMuted, modifier = Modifier.size(17.dp))
        }
    }
}

@Composable
private fun DialogTabPill(
    text: String,
    selected: Boolean,
    onClick: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    Box(
        modifier = Modifier
            .clip(RoundedCornerShape(10.dp))
            .background(if (selected) p.accentSoft else p.surfaceAlt)
            .border(1.dp, if (selected) p.accent else p.border, RoundedCornerShape(10.dp))
            .clickable(onClick = onClick)
            .padding(horizontal = 12.dp, vertical = 6.dp),
    ) {
        Text(
            text = text,
            color = if (selected) p.accent else p.textSub,
            fontWeight = FontWeight.Bold,
            fontSize = 12.5.sp,
        )
    }
}

@Composable
private fun PreviewTag(
    text: String,
    color: Color,
) {
    Box(
        modifier = Modifier
            .clip(RoundedCornerShape(7.dp))
            .background(color.copy(alpha = 0.15f))
            .padding(horizontal = 8.dp, vertical = 3.dp),
    ) {
        Text(
            text = text,
            color = color,
            fontSize = 11.sp,
            fontWeight = FontWeight.Bold,
        )
    }
}
