// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.widthIn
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
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.designsystem.AvatarCircle
import com.cohavora.core.designsystem.BadgeTone
import com.cohavora.core.designsystem.CohavoraCard
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.StatusBadgePill
import com.cohavora.core.designsystem.rememberReduceMotionEnabled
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
    inForeground: Boolean = true,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val context = LocalContext.current
    val haptic = LocalHapticFeedback.current
    val reduceMotion = rememberReduceMotionEnabled()
    val ringtonePlayer = remember(context) { CallRingtonePlayer(context) }

    DisposableEffect(incomingCall?.callId, outgoingCall?.callId, inForeground) {
        if (inForeground) {
            if (incomingCall != null) {
                ringtonePlayer.startIncoming()
            } else if (outgoingCall != null) {
                ringtonePlayer.startOutgoing()
            }
        } else {
            ringtonePlayer.stop()
        }
        onDispose {
            ringtonePlayer.stop()
        }
    }

    val liveActive = incomingCall ?: outgoingCall
    var cachedCall by remember { mutableStateOf<CallSessionUi?>(null) }
    var cachedIsIncoming by remember { mutableStateOf(false) }
    if (liveActive != null) {
        cachedCall = liveActive
        cachedIsIncoming = incomingCall != null
    }
    val active = liveActive ?: cachedCall
    val isIncoming = if (liveActive != null) incomingCall != null else cachedIsIncoming

    AnimatedVisibility(
        visible = liveActive != null,
        enter = fadeIn(tween(if (reduceMotion) 0 else 180, easing = FastOutSlowInEasing)) +
            slideInVertically(tween(if (reduceMotion) 0 else 200, easing = FastOutSlowInEasing)) { -it },
        exit = fadeOut(tween(if (reduceMotion) 0 else 140)) +
            slideOutVertically(tween(if (reduceMotion) 0 else 140)) { -it },
        modifier = modifier
    ) {
        val currentCall = active ?: return@AnimatedVisibility
        val peerName = if (isIncoming) {
            currentCall.callerNickname.ifBlank { currentCall.callerUserId }
        } else {
            currentCall.calleeNickname.ifBlank { currentCall.calleeUserId }
        }
        val initials = peerName.firstOrNull()?.uppercaseChar()?.toString() ?: "C"
        val callKindLabel = tr(
            when {
                currentCall.mode == CallMode.MeetingInvite -> S.app_call_kind_meeting_invite
                currentCall.mediaType == CallMediaType.Audio -> S.app_call_kind_audio
                else -> S.app_call_kind_video
            }
        )

        Box(
            modifier = Modifier
                .fillMaxWidth()
                .statusBarsPadding()
                .padding(horizontal = 12.dp, vertical = 8.dp),
            contentAlignment = Alignment.TopCenter
        ) {
            CohavoraCard(
                modifier = Modifier
                    .widthIn(max = 520.dp)
                    .fillMaxWidth(),
                containerColor = p.surface,
                borderColor = p.glassBorder,
                cornerRadius = 20.dp,
                contentPadding = PaddingValues(horizontal = 14.dp, vertical = 12.dp)
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(12.dp)
                ) {
                    Box(
                        modifier = Modifier.size(52.dp),
                        contentAlignment = Alignment.Center
                    ) {
                        if (!reduceMotion && liveActive != null) {
                            CallPulseRingsCanvas(ringColor = p.accent)
                        }
                        AvatarCircle(
                            initials = initials,
                            backgroundColor = Color(0xFF0D7A67),
                            size = 44.dp,
                            status = PresenceStatus.Online
                        )
                    }

                    Column(
                        modifier = Modifier.weight(1f),
                        verticalArrangement = Arrangement.spacedBy(3.dp)
                    ) {
                        Row(
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(6.dp)
                        ) {
                            StatusBadgePill(
                                text = callKindLabel,
                                tone = BadgeTone.Accent,
                                icon = if (currentCall.mediaType == CallMediaType.Audio) Icons.Rounded.Call else Icons.Rounded.Videocam
                            )
                            if (currentCall.e2eeRequired == true) {
                                StatusBadgePill(text = "E2EE", tone = BadgeTone.Success, icon = Icons.Rounded.Lock)
                            }
                        }
                        Text(
                            text = peerName,
                            color = p.text,
                            fontWeight = FontWeight.Bold,
                            fontSize = 15.5.sp,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                        Text(
                            text = currentCall.meetingTitle.ifBlank {
                                tr(if (isIncoming) S.app_call_incoming_hint else S.app_call_outgoing_hint)
                            },
                            color = p.textSub,
                            fontSize = 12.sp,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    }

                    if (isIncoming) {
                        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                            Surface(
                                onClick = {
                                    haptic.performHapticFeedback(HapticFeedbackType.LongPress)
                                    onRejectIncoming()
                                },
                                modifier = Modifier
                                    .size(44.dp)
                                    .clip(CircleShape),
                                shape = CircleShape,
                                color = p.danger
                            ) {
                                Box(contentAlignment = Alignment.Center) {
                                    Icon(
                                        Icons.Rounded.CallEnd,
                                        contentDescription = tr(S.app_call_reject),
                                        tint = Color.White,
                                        modifier = Modifier.size(21.dp)
                                    )
                                }
                            }
                            Surface(
                                onClick = {
                                    haptic.performHapticFeedback(HapticFeedbackType.LongPress)
                                    onAcceptIncoming()
                                },
                                modifier = Modifier
                                    .size(44.dp)
                                    .clip(CircleShape),
                                shape = CircleShape,
                                color = p.success
                            ) {
                                Box(contentAlignment = Alignment.Center) {
                                    Icon(
                                        if (currentCall.mediaType == CallMediaType.Audio) Icons.Rounded.Call else Icons.Rounded.Videocam,
                                        contentDescription = tr(S.app_call_accept),
                                        tint = Color.White,
                                        modifier = Modifier.size(21.dp)
                                    )
                                }
                            }
                        }
                    } else {
                        Surface(
                            onClick = {
                                haptic.performHapticFeedback(HapticFeedbackType.LongPress)
                                onCancelOutgoing()
                            },
                            modifier = Modifier
                                .size(44.dp)
                                .clip(CircleShape),
                            shape = CircleShape,
                            color = p.danger
                        ) {
                            Box(contentAlignment = Alignment.Center) {
                                Icon(
                                    Icons.Rounded.CallEnd,
                                    contentDescription = tr(S.app_call_cancel),
                                    tint = Color.White,
                                    modifier = Modifier.size(21.dp)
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
private fun CallPulseRingsCanvas(ringColor: Color) {
    val transition = rememberInfiniteTransition(label = "callPulseRings")
    val phase by transition.animateFloat(
        initialValue = 0f,
        targetValue = 1f,
        animationSpec = infiniteRepeatable(
            animation = tween(1500, easing = LinearEasing),
            repeatMode = RepeatMode.Restart
        ),
        label = "pulsePhase"
    )
    Canvas(modifier = Modifier.fillMaxSize()) {
        val baseRadius = 21.dp.toPx()
        val maxRadius = size.minDimension * 0.5f - 1.dp.toPx()
        val strokePx = 1.6.dp.toPx()
        val p1 = phase
        val p2 = (phase + 0.48f) % 1f
        val r1 = baseRadius + (maxRadius - baseRadius) * p1
        val r2 = baseRadius + (maxRadius - baseRadius) * p2
        drawCircle(
            color = ringColor.copy(alpha = (1f - p1) * 0.45f),
            radius = r1,
            style = Stroke(width = strokePx)
        )
        drawCircle(
            color = ringColor.copy(alpha = (1f - p2) * 0.36f),
            radius = r2,
            style = Stroke(width = strokePx)
        )
    }
}
