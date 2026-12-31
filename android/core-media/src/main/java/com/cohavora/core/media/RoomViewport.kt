// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.MeetingLayoutMode
import com.cohavora.core.model.MeetingStageSelector
import com.cohavora.core.model.RoomSessionKey
import com.cohavora.core.model.ViewportIntentUi
import com.cohavora.kernel.CohavoraLog
import com.cohavora.kernel.KernelV1
import com.cohavora.kernel.runCatchingLogged

internal fun parseTrackKey(trackKey: String?): Pair<String?, String?> {
    val raw = trackKey?.trim().orEmpty()
    val sep = raw.indexOf(':')
    if (sep <= 0 || sep >= raw.length - 1) return null to null
    return raw.substring(0, sep) to raw.substring(sep + 1)
}

/**
 * Called only on the room owner. Projects host visibility and layout into
 * native demand. Only the kernel's plan callback reports applied selections.
 */
internal class RoomViewport(
    private val api: KernelRoomApi,
    private val logTag: String,
    private val cameraSource: Int,
) {
    private data class Budget(val video: Int, val grid: Int, val sidebar: Int)

    // Compare only the normalized values sent to the kernel. The revision
    // advances on actual submissions, including attempts rejected at the boundary.
    private data class Payload(
        val layoutMode: Int,
        val stageContent: Int,
        val page: Int,
        val pageSize: Int,
        val stageWidth: Int,
        val stageHeight: Int,
        val devicePixelRatio: Double,
        val remoteVideoEnabled: Boolean,
        val windowVisible: Boolean,
        val localParticipantPresent: Boolean,
        val localScreenSharePresent: Boolean,
        val pinnedLocalTarget: Int,
        val pinnedIdentity: String?,
        val shareIdentity: String?,
        val shareSid: String?,
        val detachedShareActive: Boolean,
        val detachedShareWidth: Int,
        val detachedShareHeight: Int,
        val detachedShareIdentity: String?,
        val detachedShareSid: String?,
    )

    private var intent = ViewportIntentUi()
    private var measured = false
    private val shortestDp get() = minOf(intent.stageWidthDp, intent.stageHeightDp)

    // Navigation and measurements are properties of the host window. Channel
    // visibility grants downlink demand only for the matching voice session.
    var meetingVisible = true
        private set
    private var channelStage: RoomSessionKey? = null
    private var configured: Budget? = null
    private var submitted: Payload? = null
    private var revision = 0L
    val enabled get() = configured != null

    fun update(next: ViewportIntentUi) {
        intent = next
        if (shortestDp > 0) measured = true
    }

    fun setRoute(visible: Boolean, stage: RoomSessionKey?): Boolean {
        if (meetingVisible == visible && channelStage === stage) return false
        meetingVisible = visible
        channelStage = stage
        return true
    }

    fun retireRoom() {
        configured = null
        submitted = null
        revision = 0L
        intent = ViewportIntentUi(
            pageSize = MeetingStageSelector.resolveGridPageSize(shortestDp),
            stageWidthDp = intent.stageWidthDp,
            stageHeightDp = intent.stageHeightDp,
            devicePixelRatio = intent.devicePixelRatio,
        )
    }

    private fun budgetFor(shortest: Int, pageSize: Int = 0) = Budget(
        video = maxOf(MeetingStageSelector.resolveVideoBudget(shortest), pageSize).coerceAtMost(49),
        grid = MeetingStageSelector.resolveGridPageSize(shortest),
        sidebar = MeetingStageSelector.resolveSidebarLimit(shortest),
    )

    fun configure(room: Long, capabilities: Long, deviceWidthDp: () -> Int) {
        if ((capabilities and KernelV1.CAP_VIEWPORT_MEDIA_PLAN) == 0L) return
        val shortest = shortestDp.takeIf { measured && it > 0 }
            ?: deviceWidthDp().takeIf { it > 0 } ?: shortestDp.takeIf { it > 0 } ?: 360
        val initial = budgetFor(shortest)
        if (api.configureRemoteMediaPlan(room, initial.video, initial.grid, initial.sidebar, 15) == 0) {
            configured = initial
        }
    }

    private fun quantize32Dp(dp: Int): Int = ((dp + 15) / 32).coerceAtLeast(1) * 32

    private fun project(visible: Boolean, whiteboard: Boolean, localIdentity: String): Payload {
        val remote = intent.remoteVideoEnabled && visible && !whiteboard
        val pin = intent.pinnedParticipantId?.trim()?.takeIf { it.isNotEmpty() }
        val pinnedLocal = pin == "local" || pin == localIdentity
        val (shareId, shareSid) = parseTrackKey(intent.shareTrackKey)
        val (detachedId, detachedSid) = parseTrackKey(intent.detachedShareTrackKey)
        val detached = intent.detachedShareActive && remote && detachedId != null && detachedSid != null
        val dpr = intent.devicePixelRatio.coerceIn(1.0, 4.0)
        return Payload(
            layoutMode = when (intent.layoutMode) {
                MeetingLayoutMode.Grid2x2 -> KernelV1.VIDEO_LAYOUT_GRID
                MeetingLayoutMode.SpeakerFocus -> KernelV1.VIDEO_LAYOUT_SPEAKER
                MeetingLayoutMode.ImmersivePip -> KernelV1.VIDEO_LAYOUT_PIP
            },
            stageContent = if (whiteboard) KernelV1.STAGE_CONTENT_WHITEBOARD else KernelV1.STAGE_CONTENT_VIDEO,
            page = intent.page.coerceAtLeast(0),
            pageSize = intent.pageSize.coerceIn(1, 16),
            stageWidth = quantize32Dp(intent.stageWidthDp.coerceAtLeast(1)),
            stageHeight = quantize32Dp(intent.stageHeightDp.coerceAtLeast(1)),
            devicePixelRatio = ((dpr * 4.0) + 0.5).toInt() / 4.0,
            remoteVideoEnabled = remote,
            windowVisible = visible,
            localParticipantPresent = intent.localParticipantPresent,
            localScreenSharePresent = intent.localScreenSharePresent,
            pinnedLocalTarget = if (pinnedLocal) KernelV1.LOCAL_VIDEO_CAMERA else KernelV1.LOCAL_VIDEO_NONE,
            pinnedIdentity = if (pinnedLocal) null else pin,
            shareIdentity = shareId,
            shareSid = shareSid,
            detachedShareActive = detached,
            detachedShareWidth = if (detached) quantize32Dp(intent.detachedShareWidthDp.coerceAtLeast(160)) else 0,
            detachedShareHeight = if (detached) quantize32Dp(intent.detachedShareHeightDp.coerceAtLeast(90)) else 0,
            detachedShareIdentity = if (detached) detachedId else null,
            detachedShareSid = if (detached) detachedSid else null,
        )
    }

    private fun updateBudget(room: Long, desired: Budget) {
        val status = runCatchingLogged(logTag, "update_remote_media_plan_budget") {
            api.updateRemoteMediaPlanBudget(room, desired.video, desired.grid, desired.sidebar)
        }.getOrDefault(-1)
        if (status == 0) {
            configured = desired
            submitted = null
            CohavoraLog.i(logTag, "Room",
                "media plan budget updated video=${desired.video} defaultPageSize=${desired.grid} sidebar=${desired.sidebar}")
        } else {
            CohavoraLog.warn(logTag, "Room", "media plan budget update failed rc=$status video=${desired.video}")
        }
    }

    fun submit(
        room: Long, session: RoomSessionKey?, localIdentity: String,
        windowVisible: Boolean, whiteboard: Boolean, force: Boolean,
    ) {
        val current = configured ?: return
        if (room == 0L) return
        val visible = windowVisible && (meetingVisible || (session != null && session === channelStage) || whiteboard)
        val payload = project(visible, whiteboard, localIdentity)
        val desired = when {
            measured && shortestDp > 0 -> budgetFor(shortestDp, payload.pageSize)
            payload.pageSize > current.video -> current.copy(video = payload.pageSize)
            else -> current
        }
        // A prior receipt cannot deduplicate a retry after a failed forced
        // resubmission on reconnect or after a successful budget change.
        if (force) submitted = null
        if (desired != current) updateBudget(room, desired)
        else if (submitted == payload) return

        val nextRev = ++revision
        val rc = runCatchingLogged(logTag, "submit_viewport_intent") {
            api.submitViewportIntent(
                roomHandle = room,
                viewRevision = nextRev,
                layoutMode = payload.layoutMode,
                speakerLayout = KernelV1.SPEAKER_LAYOUT_RIGHT,
                stageContent = payload.stageContent,
                page = payload.page,
                pageSize = payload.pageSize,
                stageWidth = payload.stageWidth,
                stageHeight = payload.stageHeight,
                devicePixelRatio = payload.devicePixelRatio,
                remoteVideoEnabled = payload.remoteVideoEnabled,
                windowVisible = payload.windowVisible,
                minimized = false,
                speakingOnly = false,
                localParticipantPresent = payload.localParticipantPresent,
                localScreenSharePresent = payload.localScreenSharePresent,
                pinnedLocalTarget = payload.pinnedLocalTarget,
                pinnedIdentity = payload.pinnedIdentity,
                pinnedSid = null,
                pinnedSource = if (payload.pinnedIdentity != null) cameraSource else 0,
                shareIdentity = payload.shareIdentity,
                shareSid = payload.shareSid,
                detachedShareActive = payload.detachedShareActive,
                detachedShareVisible = payload.detachedShareActive,
                detachedShareWidth = payload.detachedShareWidth,
                detachedShareHeight = payload.detachedShareHeight,
                detachedShareIdentity = payload.detachedShareIdentity,
                detachedShareSid = payload.detachedShareSid,
            )
        }.getOrDefault(-1)
        if (rc == 0) {
            submitted = payload
            CohavoraLog.i(logTag, "Room",
                "viewport submit rev=$nextRev mode=${payload.layoutMode} stage=${payload.stageContent} page=${payload.page} visible=${payload.windowVisible} remoteVideo=${payload.remoteVideoEnabled} detached=${payload.detachedShareActive}")
        } else {
            CohavoraLog.warn(logTag, "Room", "viewport submit failed rev=$nextRev rc=$rc")
        }
    }
}
