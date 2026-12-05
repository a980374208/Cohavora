// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.meeting

import android.view.Surface
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.ChevronLeft
import androidx.compose.material.icons.rounded.ChevronRight
import androidx.compose.material.icons.rounded.Mic
import androidx.compose.material.icons.rounded.MicOff
import androidx.compose.material3.Icon
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.designsystem.AvatarCircle
import com.cohavora.core.designsystem.CohavoraTestTags
import com.cohavora.core.designsystem.DraggableFloatingContainer
import com.cohavora.core.designsystem.tr
import com.cohavora.core.media.NativeVideoSurfaceView
import com.cohavora.core.model.CameraPreviewGeometry
import com.cohavora.core.model.FloatingDockState
import com.cohavora.core.model.StageSafeInsets

/**
 * In-meeting speaker / screen-share thumbnail floating PiP (Type A):
 * - Supports free dragging and elastic snapping to left/right safe edges on release by centerline + horizontal velocity;
 * - Automatically collapses into a semicircular edge pill when dragged > 35% off-screen, or collapses via the top-right chevron button;
 * - Subscribes to StageSafeInsets to smoothly dodge top bar / bottom bar / subtitle expansion and collapse.
 */
@Composable
fun DraggableSpeakerPip(
    title: String,
    shortName: String,
    accentHex: Long,
    audioMuted: Boolean,
    speaking: Boolean,
    videoTrackKey: String?,
    attachSurface: Boolean,
    isLandscape: Boolean,
    dockState: FloatingDockState,
    stageSize: IntSize,
    safeInsets: StageSafeInsets,
    onDockStateChanged: (FloatingDockState) -> Unit,
    cameraPreviewAspectRatio: Float? = null,
    cameraPreviewGeometry: CameraPreviewGeometry? = null,
    mirrorHorizontal: Boolean = false,
    onDoubleTap: (() -> Unit)? = null,
    onAttachSurface: (trackKey: String, surface: Surface, width: Int, height: Int) -> Unit = { _, _, _, _ -> },
    onResizeSurface: (trackKey: String, width: Int, height: Int) -> Unit = { _, _, _ -> },
    onDetachSurface: (trackKey: String, surface: Surface?, onDetached: () -> Unit) -> Unit = { _, _, done -> done() },
    modifier: Modifier = Modifier
) {
    val cardW = if (isLandscape) 136.dp else 92.dp
    val cardH = if (isLandscape) 80.dp else 124.dp
    val latestDoubleTap by rememberUpdatedState(onDoubleTap)

    DraggableFloatingContainer(
        dockState = dockState,
        stageSize = stageSize,
        safeInsets = safeInsets,
        marginDp = 10.dp,
        allowEdgeCollapseByDrag = true,
        onDockStateChanged = onDockStateChanged,
        modifier = modifier,
        expandedContent = {
            val shape = RoundedCornerShape(16.dp)
            val accentCol = Color(accentHex)
            Box(
                modifier = Modifier
                    .size(width = cardW, height = cardH)
                    .testTag(CohavoraTestTags.MEETING_SPEAKER_PIP)
                    .clip(shape)
                    .background(
                        Brush.linearGradient(
                            if (attachSurface && videoTrackKey != null) {
                                listOf(accentCol.copy(alpha = 0.35f), Color(0xFF101722))
                            } else {
                                listOf(Color(0xFF1B222E), Color(0xFF11161F))
                            }
                        )
                    )
                    .border(
                        width = if (speaking) 2.dp else 1.2.dp,
                        color = if (speaking) Color(0xFF2DD4BF) else Color(0x38FFFFFF),
                        shape = shape
                    )
            ) {
                if (attachSurface && videoTrackKey != null) {
                    NativeVideoSurfaceView(
                        trackKey = videoTrackKey,
                        isZOrderMediaOverlay = true,
                        cameraPreviewAspectRatio = cameraPreviewAspectRatio,
                        cameraPreviewGeometry = cameraPreviewGeometry,
                        mirrorHorizontal = mirrorHorizontal,
                        onSurfaceAvailable = onAttachSurface,
                        onSurfaceResized = onResizeSurface,
                        onSurfaceDestroyed = onDetachSurface,
                        modifier = Modifier.fillMaxSize()
                    )
                } else {
                    AvatarCircle(
                        initials = shortName,
                        backgroundColor = accentCol,
                        size = 40.dp,
                        modifier = Modifier.align(Alignment.Center)
                    )
                }

                if (latestDoubleTap != null) {
                    Box(
                        modifier = Modifier
                            .fillMaxSize()
                            .pointerInput(videoTrackKey, title) {
                                detectTapGestures(onDoubleTap = { latestDoubleTap?.invoke() })
                            }
                    )
                }

                // Top-right collapse button (above the double-tap layer; collapses on single tap)
                Box(
                    modifier = Modifier
                        .align(Alignment.TopEnd)
                        .padding(5.dp)
                        .size(22.dp)
                        .clip(CircleShape)
                        .background(Color(0x88000000))
                        .clickable { onDockStateChanged(dockState.copy(collapsed = true)) },
                    contentAlignment = Alignment.Center
                ) {
                    Icon(
                        imageVector = if (dockState.dockRight) Icons.Rounded.ChevronRight else Icons.Rounded.ChevronLeft,
                        contentDescription = tr(S.meeting_pip_collapse_desc),
                        tint = Color.White,
                        modifier = Modifier.size(15.dp)
                    )
                }

                Row(
                    modifier = Modifier
                        .align(Alignment.BottomStart)
                        .padding(6.dp)
                        .clip(RoundedCornerShape(8.dp))
                        .background(Color(0xA6000000))
                        .padding(horizontal = 6.dp, vertical = 2.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(4.dp)
                ) {
                    Icon(
                        if (audioMuted) Icons.Rounded.MicOff else Icons.Rounded.Mic,
                        contentDescription = null,
                        tint = if (speaking) Color(0xFF2DD4BF) else if (audioMuted) Color(0xFFFF6B78) else Color.White,
                        modifier = Modifier.size(11.dp)
                    )
                    Text(
                        text = title,
                        color = Color.White,
                        fontSize = 10.sp,
                        fontWeight = FontWeight.SemiBold,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                }
            }
        },
        collapsedContent = {
            val pillShape = if (dockState.dockRight) {
                RoundedCornerShape(topStart = 18.dp, bottomStart = 18.dp)
            } else {
                RoundedCornerShape(topEnd = 18.dp, bottomEnd = 18.dp)
            }
            Surface(
                modifier = Modifier
                    .testTag(CohavoraTestTags.MEETING_SPEAKER_PIP_COLLAPSED)
                    .clickable { onDockStateChanged(dockState.copy(collapsed = false)) },
                shape = pillShape,
                color = Color(0xEB1A212D),
                border = BorderStroke(1.dp, Color(0x38FFFFFF)),
                shadowElevation = 8.dp
            ) {
                Column(
                    modifier = Modifier.padding(horizontal = 6.dp, vertical = 10.dp),
                    horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = Arrangement.spacedBy(6.dp)
                ) {
                    Box(
                        modifier = Modifier
                            .size(8.dp)
                            .clip(CircleShape)
                            .background(if (speaking) Color(0xFF2DD4BF) else Color(0xFF94A3B8))
                    )
                    Icon(
                        imageVector = if (dockState.dockRight) Icons.Rounded.ChevronLeft else Icons.Rounded.ChevronRight,
                        contentDescription = tr(S.meeting_pip_expand_desc),
                        tint = Color.White,
                        modifier = Modifier.size(16.dp)
                    )
                }
            }
        }
    )
}
