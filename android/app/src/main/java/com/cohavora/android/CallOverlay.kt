// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Call
import androidx.compose.material.icons.rounded.CallEnd
import androidx.compose.material.icons.rounded.Lock
import androidx.compose.material.icons.rounded.Videocam
import androidx.compose.material3.Icon
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.designsystem.AvatarCircle
import com.cohavora.core.designsystem.BadgeTone
import com.cohavora.core.designsystem.CohavoraCard
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.StatusBadgePill
import com.cohavora.core.designsystem.tr
import com.cohavora.core.model.CallMediaType
import com.cohavora.core.model.CallMode
import com.cohavora.core.model.CallSessionUi
import com.cohavora.core.model.PresenceStatus

@Composable
fun CallOverlay(
    incomingCall: CallSessionUi?,
    outgoingCall: CallSessionUi?,
    onAcceptIncoming: () -> Unit,
    onRejectIncoming: () -> Unit,
    onCancelOutgoing: () -> Unit,
    modifier: Modifier = Modifier
) {
    val active = incomingCall ?: outgoingCall ?: return
    val isIncoming = incomingCall != null
    val p = CohavoraThemeTokens.palette
    val context = LocalContext.current
    val ringtonePlayer = remember(context) { CallRingtonePlayer(context) }

    DisposableEffect(incomingCall?.callId, outgoingCall?.callId) {
        if (incomingCall != null) {
            ringtonePlayer.startIncoming()
        } else if (outgoingCall != null) {
            ringtonePlayer.startOutgoing()
        }
        onDispose {
            ringtonePlayer.stop()
        }
    }

    val peerName = if (isIncoming) {
        active.callerNickname.ifBlank { active.callerUserId }
    } else {
        active.calleeNickname.ifBlank { active.calleeUserId }
    }
    val initials = peerName.firstOrNull()?.uppercaseChar()?.toString() ?: "C"
    val callKindLabel = tr(
        when {
            active.mode == CallMode.MeetingInvite -> S.app_call_kind_meeting_invite
            active.mediaType == CallMediaType.Audio -> S.app_call_kind_audio
            else -> S.app_call_kind_video
        }
    )

    Box(
        modifier = modifier
            .fillMaxSize()
            .background(Color(0xB805080D))
            .padding(24.dp),
        contentAlignment = Alignment.Center
    ) {
        CohavoraCard(
            modifier = Modifier.fillMaxWidth(),
            containerColor = p.surface,
            borderColor = p.glassBorder,
            cornerRadius = 26.dp,
            contentPadding = PaddingValues(24.dp)
        ) {
            Column(
                modifier = Modifier.fillMaxWidth(),
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    StatusBadgePill(
                        text = callKindLabel,
                        tone = BadgeTone.Accent,
                        icon = if (active.mediaType == CallMediaType.Audio) Icons.Rounded.Call else Icons.Rounded.Videocam
                    )
                    if (active.e2eeRequired == true) {
                        StatusBadgePill(text = "E2EE", tone = BadgeTone.Success, icon = Icons.Rounded.Lock)
                    }
                }

                Spacer(Modifier.height(4.dp))
                AvatarCircle(
                    initials = initials,
                    backgroundColor = Color(0xFF0D7A67),
                    size = 76.dp,
                    status = PresenceStatus.Online
                )

                Text(
                    text = peerName,
                    color = p.text,
                    fontWeight = FontWeight.Bold,
                    fontSize = 21.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )

                Text(
                    text = tr(if (isIncoming) S.app_call_incoming_hint else S.app_call_outgoing_hint),
                    color = p.textSub,
                    fontSize = 13.sp
                )

                if (active.meetingTitle.isNotBlank()) {
                    Text(
                        text = active.meetingTitle,
                        color = p.accent,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.SemiBold,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                }

                Spacer(Modifier.height(10.dp))

                if (isIncoming) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceEvenly
                    ) {
                        Column(
                            horizontalAlignment = Alignment.CenterHorizontally,
                            verticalArrangement = Arrangement.spacedBy(6.dp)
                        ) {
                            Surface(
                                onClick = onRejectIncoming,
                                modifier = Modifier
                                    .size(62.dp)
                                    .clip(CircleShape),
                                shape = CircleShape,
                                color = p.danger
                            ) {
                                Box(contentAlignment = Alignment.Center) {
                                    Icon(
                                        Icons.Rounded.CallEnd,
                                        contentDescription = tr(S.app_call_hangup_desc),
                                        tint = Color.White,
                                        modifier = Modifier.size(28.dp)
                                    )
                                }
                            }
                            Text(tr(S.app_call_reject), color = p.textSub, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
                        }

                        Column(
                            horizontalAlignment = Alignment.CenterHorizontally,
                            verticalArrangement = Arrangement.spacedBy(6.dp)
                        ) {
                            Surface(
                                onClick = onAcceptIncoming,
                                modifier = Modifier
                                    .size(62.dp)
                                    .clip(CircleShape),
                                shape = CircleShape,
                                color = p.success
                            ) {
                                Box(contentAlignment = Alignment.Center) {
                                    Icon(
                                        if (active.mediaType == CallMediaType.Audio) Icons.Rounded.Call else Icons.Rounded.Videocam,
                                        contentDescription = tr(S.app_call_accept),
                                        tint = Color.White,
                                        modifier = Modifier.size(28.dp)
                                    )
                                }
                            }
                            Text(tr(S.app_call_accept), color = p.text, fontSize = 12.sp, fontWeight = FontWeight.Bold)
                        }
                    }
                } else {
                    Column(
                        horizontalAlignment = Alignment.CenterHorizontally,
                        verticalArrangement = Arrangement.spacedBy(6.dp)
                    ) {
                        Surface(
                            onClick = onCancelOutgoing,
                            modifier = Modifier
                                .size(62.dp)
                                .clip(CircleShape),
                            shape = CircleShape,
                            color = p.danger
                        ) {
                            Box(contentAlignment = Alignment.Center) {
                                Icon(
                                    Icons.Rounded.CallEnd,
                                    contentDescription = tr(S.app_call_cancel),
                                    tint = Color.White,
                                    modifier = Modifier.size(28.dp)
                                )
                            }
                        }
                        Text(tr(S.app_call_cancel), color = p.textSub, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
                    }
                }
            }
        }
    }
}
