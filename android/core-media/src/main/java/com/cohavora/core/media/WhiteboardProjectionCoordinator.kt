// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.WhiteboardPageProjection
import com.cohavora.core.model.WhiteboardPageTarget
import com.cohavora.core.model.WhiteboardProjectionState
import com.cohavora.core.model.WhiteboardStrokeUi
import com.cohavora.kernel.CohavoraKernelBridge
import com.cohavora.kernel.CohavoraLog
import com.cohavora.kernel.runCatchingLogged
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.update

/**
 * Single-owner coordinator for whiteboard lifecycle, authority validation,
 * snapshot JSON deduplication, and stroke/command dispatch.
 * All methods must be invoked from the MeetingRoomEngine owner thread.
 */
internal class WhiteboardProjectionCoordinator(
    private val api: KernelRoomApi,
    private val mutableWhiteboardState: MutableStateFlow<WhiteboardProjectionState>,
    private val forEpoch: (Long, () -> Unit) -> Unit,
    private val roomHandleProvider: () -> Long,
    private val generationProvider: () -> Long,
    private val meetingIdProvider: () -> String,
    private val isConnectedProvider: () -> Boolean,
    private val localIdentityProvider: () -> String,
    private val activeRoomSidProvider: () -> String,
    private val activeRoomSidUpdater: (String) -> Unit,
    private val onWantSessionChanged: (Boolean) -> Unit,
) {
    var whiteboardConfigured: Boolean = false
        private set
    var whiteboardSessionWanted: Boolean = false
        private set
    var trustedWhiteboardAuthority: String = ""
        private set
    var configuredWhiteboardDocId: String = ""
        private set
    var configuredWhiteboardAuthority: String = ""
        private set

    private var activeListener: CohavoraKernelBridge.WhiteboardListener? = null
    private var wbSeq: Long = 0L
    private var lastWhiteboardStateCode: Int? = null
    private var lastParsedWbSnapshotJson: String? = null
    private var lastParsedWbPages: List<WhiteboardPageProjection>? = null

    fun isTrustedModerationSender(participant: String): Boolean =
        trustedWhiteboardAuthority.isNotEmpty() && participant == trustedWhiteboardAuthority

    fun seedTrustedAuthorityIfBlank(metaJson: String?) {
        if (trustedWhiteboardAuthority.isBlank()) {
            val metaHost = WhiteboardSnapshotParser.parseHostUserIdFromRoomMetadata(metaJson)
            if (metaHost.isNotEmpty()) {
                trustedWhiteboardAuthority = metaHost
            }
        }
    }

    fun clearStateCode() {
        lastWhiteboardStateCode = null
    }

    fun onHostUpdated(host: String) {
        val room = roomHandleProvider()
        trustedWhiteboardAuthority = host
        if (configuredWhiteboardAuthority != host) {
            if (host.isBlank() || !isConnectedProvider()) {
                if (whiteboardConfigured && room != 0L) {
                    runCatchingLogged(TAG, "retire_wb_host_change") { api.retireWhiteboard(room) }
                    whiteboardConfigured = false
                    activeListener = null
                    configuredWhiteboardAuthority = ""
                }
                lastWhiteboardStateCode = null
                lastParsedWbSnapshotJson = null
                lastParsedWbPages = null
                mutableWhiteboardState.value = WhiteboardProjectionState(canEdit = false, canAdmin = false)
            } else {
                configureRequested()
            }
        }
    }

    fun openSession() {
        whiteboardSessionWanted = true
        onWantSessionChanged(true)
        configureRequested()
    }

    fun closeSession() {
        whiteboardSessionWanted = false
        onWantSessionChanged(false)
        CohavoraLog.i(TAG, "wb_close_panel", "session kept alive")
    }

    fun configureRequested() {
        val room = roomHandleProvider()
        if (room == 0L || !isConnectedProvider()) {
            lastWhiteboardStateCode = null
            lastParsedWbSnapshotJson = null
            lastParsedWbPages = null
            mutableWhiteboardState.value = WhiteboardProjectionState(
                connectedToKernel = false,
                stateLabel = AppStrings.get(S.media_wb_waiting_connection),
                canAdmin = false,
                canEdit = false,
            )
            return
        }

        val meetingId = meetingIdProvider()
        val localId = localIdentityProvider().ifBlank {
            runCatchingLogged(TAG, "wb_local_participant") {
                api.roomParticipants(room)?.firstOrNull { it.isLocal }?.identity?.takeIf { it.isNotBlank() }
            }.getOrNull() ?: return
        }
        val currentRoomSid = activeRoomSidProvider().ifBlank {
            runCatchingLogged(TAG, "wb_room_sid") { api.roomSid(room)?.trim().orEmpty() }
                .getOrDefault("")
                .also { if (it.isNotEmpty()) activeRoomSidUpdater(it) }
        }
        if (currentRoomSid.isBlank() || meetingId.isBlank()) return
        val authId = trustedWhiteboardAuthority
        if (authId.isBlank()) {
            lastWhiteboardStateCode = null
            lastParsedWbSnapshotJson = null
            lastParsedWbPages = null
            mutableWhiteboardState.value = WhiteboardProjectionState(
                canEdit = false,
                canAdmin = false,
                stateLabel = AppStrings.get(S.media_wb_confirming_host),
            )
            return
        }
        val docId = api.deriveWhiteboardDocumentId(meetingId, currentRoomSid) ?: return
        configureLocked(room, docId, localId, authId)
    }

    private fun configureLocked(
        room: Long,
        docId: String,
        localId: String,
        authId: String,
    ) {
        if (room == 0L || docId.isBlank() || localId.isBlank() || authId.isBlank()) return
        if (whiteboardConfigured && configuredWhiteboardDocId == docId && configuredWhiteboardAuthority == authId) {
            return
        }
        lastParsedWbSnapshotJson = null
        lastParsedWbPages = null
        val epoch = generationProvider()
        val listener = object : CohavoraKernelBridge.WhiteboardListener {
            override fun onProjection(
                sequence: Long,
                state: Int,
                canEdit: Boolean,
                canAdmin: Boolean,
                hasContent: Boolean,
                documentId: String?,
                localIdentity: String?,
                authorityIdentity: String?,
                activePageId: String?,
                activePageEpoch: Long,
                interactionEpoch: Long,
                snapshotJson: String?,
            ) = forEpoch(epoch) {
                if (activeListener !== this || !isConnectedProvider()) return@forEpoch
                handleProjectionLocked(
                    room = room,
                    docId = docId,
                    authId = authId,
                    sequence = sequence,
                    state = state,
                    canEdit = canEdit,
                    canAdmin = canAdmin,
                    documentId = documentId,
                    authorityIdentity = authorityIdentity,
                    activePageId = activePageId,
                    activePageEpoch = activePageEpoch,
                    interactionEpoch = interactionEpoch,
                    snapshotJson = snapshotJson,
                )
            }

            override fun onCommandRejected(commandId: String?) = forEpoch(epoch) {
                if (activeListener !== this || !whiteboardConfigured) return@forEpoch
                CohavoraLog.w(TAG, "wb_command_rejected", null)
                mutableWhiteboardState.update { cur ->
                    cur.copy(lastRejectedCommandId = commandId)
                }
            }
        }
        val status = api.configureWhiteboard(
            roomHandle = room,
            documentId = docId,
            localIdentity = localId,
            authorityIdentity = authId,
            tickMs = 200,
            listener = listener,
        )
        activeListener = listener.takeIf { status == 0 }
        CohavoraLog.i(TAG, "wb_configure", "status=$status doc=$docId localRef=${CohavoraLog.ref(localId)} authRef=${CohavoraLog.ref(authId)}")
        if (status == 0) {
            whiteboardConfigured = true
            configuredWhiteboardDocId = docId
            configuredWhiteboardAuthority = authId
            DiagnosticEventRingBuffer.record("Whiteboard", "INFO", "configured doc=$docId authRef=${CohavoraLog.ref(authId)}")
            lastWhiteboardStateCode = null
            mutableWhiteboardState.update {
                WhiteboardProjectionState(
                    connectedToKernel = true,
                    canEdit = false,
                    canAdmin = false,
                    documentId = docId,
                    stateLabel = AppStrings.get(S.media_wb_syncing),
                )
            }
        } else {
            if (whiteboardConfigured) {
                runCatchingLogged(TAG, "retire_wb_cfg_fail") { api.retireWhiteboard(room) }
            }
            whiteboardConfigured = false
            configuredWhiteboardAuthority = ""
            lastWhiteboardStateCode = null
            lastParsedWbSnapshotJson = null
            lastParsedWbPages = null
            mutableWhiteboardState.value = WhiteboardProjectionState(
                canEdit = false,
                canAdmin = false,
                stateLabel = AppStrings.get(S.media_wb_connect_failed),
            )
        }
    }

    private fun handleProjectionLocked(
        room: Long,
        docId: String,
        authId: String,
        sequence: Long,
        state: Int,
        canEdit: Boolean,
        canAdmin: Boolean,
        documentId: String?,
        authorityIdentity: String?,
        activePageId: String?,
        activePageEpoch: Long,
        interactionEpoch: Long,
        snapshotJson: String?,
    ) {
        if (!whiteboardConfigured ||
            trustedWhiteboardAuthority != authId ||
            configuredWhiteboardAuthority != authId ||
            configuredWhiteboardDocId != docId
        ) {
            return
        }
        val flags = runCatchingLogged(TAG, "wb_policy_flags") { api.whiteboardPolicyFlags(room) }.getOrDefault(-1)
        val locked = flags >= 0 && (flags and 1) != 0
        val writersOpen = flags < 0 || (flags and 2) != 0
        val effectiveDocId = documentId.orEmpty().ifBlank { docId }
        val effectiveActivePageId = activePageId.orEmpty()
        val effectiveAuthority = authorityIdentity.orEmpty()

        val cachedPages = lastParsedWbPages
        if (cachedPages != null && lastParsedWbSnapshotJson == snapshotJson) {
            val cur = mutableWhiteboardState.value
            val resolvedPageId = effectiveActivePageId.ifBlank { cachedPages.firstOrNull()?.pageId ?: "page-1" }
            val resolvedPageEpoch = if (activePageEpoch > 0L) activePageEpoch else (cachedPages.firstOrNull()?.pageEpoch ?: 1L)
            val resolvedInteractionEpoch = maxOf(1L, interactionEpoch)
            val frozen = state == 3
            if (cur.connectedToKernel &&
                lastWhiteboardStateCode == state &&
                cur.canEdit == canEdit &&
                cur.canAdmin == canAdmin &&
                cur.isLocked == locked &&
                cur.writersOpen == writersOpen &&
                cur.isFrozen == frozen &&
                cur.documentId == effectiveDocId &&
                cur.activePageId == resolvedPageId &&
                cur.activePageEpoch == resolvedPageEpoch &&
                cur.interactionEpoch == resolvedInteractionEpoch &&
                cur.authorityIdentity == effectiveAuthority
            ) {
                return
            }
            val updated = WhiteboardProjectionState(
                connectedToKernel = true,
                stateLabel = WhiteboardSnapshotParser.stateLabelFor(state, locked),
                documentId = effectiveDocId,
                activePageId = resolvedPageId,
                activePageEpoch = resolvedPageEpoch,
                interactionEpoch = resolvedInteractionEpoch,
                canEdit = canEdit,
                canAdmin = canAdmin,
                isLocked = locked,
                writersOpen = writersOpen,
                isFrozen = frozen,
                sequence = sequence,
                authorityIdentity = effectiveAuthority,
                pages = cachedPages,
            )
            lastWhiteboardStateCode = state
            publishProjection(updated)
            return
        }

        val parsed = WhiteboardSnapshotParser.parseProjection(
            sequence = sequence,
            stateInt = state,
            canEdit = canEdit,
            canAdmin = canAdmin,
            documentId = effectiveDocId,
            activePageId = effectiveActivePageId,
            activePageEpoch = activePageEpoch,
            interactionEpoch = interactionEpoch,
            snapshotJson = snapshotJson,
            locked = locked,
            writersOpen = writersOpen,
            authorityIdentity = effectiveAuthority,
        )
        lastParsedWbSnapshotJson = snapshotJson
        lastParsedWbPages = parsed.pages
        lastWhiteboardStateCode = state
        publishProjection(parsed)
        val totalStrokes = parsed.pages.sumOf { it.strokes.size }
        CohavoraLog.i(
            TAG,
            "wb_projection",
            "seq=$sequence state=$state doc=${parsed.documentId} authRef=${CohavoraLog.ref(authorityIdentity.orEmpty())} canEdit=$canEdit locked=$locked pages=${parsed.pages.size} strokes=$totalStrokes",
        )
    }

    private fun publishProjection(next: WhiteboardProjectionState) {
        val current = mutableWhiteboardState.value
        val page = next.pages.firstOrNull { it.pageId == next.activePageId }
        val validPage = next.pages.isEmpty() || page?.pageEpoch == next.activePageEpoch
        val target = when {
            !validPage -> null
            current.pageTarget != null && current.documentId == next.documentId &&
                current.isFrozen == next.isFrozen && current.canEdit == next.canEdit &&
                current.activePageId == next.activePageId && current.activePageEpoch == next.activePageEpoch &&
                current.interactionEpoch == next.interactionEpoch && current.authorityIdentity == next.authorityIdentity &&
                current.isLocked == next.isLocked && current.writersOpen == next.writersOpen -> current.pageTarget
            else -> WhiteboardPageTarget()
        }
        mutableWhiteboardState.value = next.copy(pageTarget = target)
    }

    private fun currentContext(): Triple<String, Long, Long> {
        val wb = mutableWhiteboardState.value
        val page = wb.pages.firstOrNull { it.pageId == wb.activePageId } ?: wb.pages.firstOrNull()
        val pageId = page?.pageId ?: wb.activePageId.ifBlank { "page-1" }
        val pageEpoch = maxOf(1L, page?.pageEpoch ?: wb.activePageEpoch)
        val interactionEpoch = maxOf(1L, wb.interactionEpoch)
        return Triple(pageId, pageEpoch, interactionEpoch)
    }

    fun submitStroke(stroke: WhiteboardStrokeUi, target: WhiteboardPageTarget?) {
        if (target == null || target !== mutableWhiteboardState.value.editTarget) return
        val room = roomHandleProvider()
        val wb = mutableWhiteboardState.value
        if (room == 0L || !wb.connectedToKernel || !wb.canEdit) {
            return
        }
        val (pageId, pageEpoch, interactionEpoch) = currentContext()
        val pts = WhiteboardSnapshotParser.encodeStrokePointsToPageCoords(
            stroke = stroke,
            pageWidth = wb.pages.firstOrNull { it.pageId == pageId }?.width ?: WhiteboardSnapshotParser.DEFAULT_PAGE_WIDTH,
            pageHeight = wb.pages.firstOrNull { it.pageId == pageId }?.height ?: WhiteboardSnapshotParser.DEFAULT_PAGE_HEIGHT,
        )
        if (pts.isEmpty()) return

        val cmdId = "cmd-${++wbSeq}"
        val objId = stroke.id.ifBlank { "obj-$wbSeq" }
        val objKind = WhiteboardSnapshotParser.objectKindForTool(stroke.tool)
        val colorRgb = (stroke.colorArgb and 0x00FFFFFFL).toInt()
        val strokeW = maxOf(1.0, stroke.strokeWidthDp.toDouble())

        var status = api.submitWhiteboardCommand(
            roomHandle = room,
            commandKind = WB_CMD_ADD,
            commandId = cmdId,
            pageId = pageId,
            pageEpoch = pageEpoch,
            interactionEpoch = interactionEpoch,
            targetId = null,
            objectId = objId,
            objectKind = objKind,
            colorArgb = colorRgb,
            width = strokeW,
            fontSize = 28.0,
            text = stroke.text,
            pointsXY = pts,
        )
        if (status == -1) {
            status = api.submitWhiteboardStroke(
                roomHandle = room,
                commandId = cmdId,
                objectId = objId,
                pageId = pageId,
                pageEpoch = pageEpoch,
                interactionEpoch = interactionEpoch,
                colorArgb = colorRgb,
                width = strokeW,
                pointsXY = pts,
            )
        }
        CohavoraLog.i(
            TAG,
            "wb_submit_stroke",
            "status=$status cmd=$cmdId kind=$objKind doc=${wb.documentId} page=$pageId pts=${pts.size / 2}",
        )
    }

    fun undo() {
        val room = roomHandleProvider()
        val wb = mutableWhiteboardState.value
        if (room == 0L || !wb.connectedToKernel || !wb.canEdit) return
        val (pageId, pageEpoch, interactionEpoch) = currentContext()
        api.submitWhiteboardCommand(
            roomHandle = room,
            commandKind = WB_CMD_UNDO,
            commandId = "cmd-${++wbSeq}",
            pageId = pageId,
            pageEpoch = pageEpoch,
            interactionEpoch = interactionEpoch,
            targetId = null,
            objectId = null,
            objectKind = 0,
            colorArgb = 0,
            width = 0.0,
            fontSize = 28.0,
            text = null,
            pointsXY = null,
        )
    }

    fun redo() {
        val room = roomHandleProvider()
        val wb = mutableWhiteboardState.value
        if (room == 0L || !wb.connectedToKernel || !wb.canEdit) return
        val (pageId, pageEpoch, interactionEpoch) = currentContext()
        val seq = ++wbSeq
        api.submitWhiteboardCommand(
            roomHandle = room,
            commandKind = WB_CMD_REDO,
            commandId = "cmd-$seq",
            pageId = pageId,
            pageEpoch = pageEpoch,
            interactionEpoch = interactionEpoch,
            targetId = "redo-$seq",
            objectId = null,
            objectKind = 0,
            colorArgb = 0,
            width = 0.0,
            fontSize = 28.0,
            text = null,
            pointsXY = null,
        )
    }

    fun eraseObject(objectId: String, target: WhiteboardPageTarget?) {
        if (target == null || target !== mutableWhiteboardState.value.editTarget) return
        val room = roomHandleProvider()
        val wb = mutableWhiteboardState.value
        if (room == 0L || !wb.connectedToKernel || !wb.canEdit || objectId.isBlank()) return
        val (pageId, pageEpoch, interactionEpoch) = currentContext()
        api.submitWhiteboardCommand(
            roomHandle = room,
            commandKind = WB_CMD_ERASE,
            commandId = "cmd-${++wbSeq}",
            pageId = pageId,
            pageEpoch = pageEpoch,
            interactionEpoch = interactionEpoch,
            targetId = objectId,
            objectId = null,
            objectKind = 0,
            colorArgb = 0,
            width = 0.0,
            fontSize = 28.0,
            text = null,
            pointsXY = null,
        )
    }

    fun clearPage() {
        val room = roomHandleProvider()
        val wb = mutableWhiteboardState.value
        if (room == 0L || !wb.connectedToKernel || !wb.canAdmin) return
        val (pageId, pageEpoch, interactionEpoch) = currentContext()
        api.submitWhiteboardCommand(
            roomHandle = room,
            commandKind = WB_CMD_CLEAR,
            commandId = "cmd-${++wbSeq}",
            pageId = pageId,
            pageEpoch = pageEpoch,
            interactionEpoch = interactionEpoch,
            targetId = null,
            objectId = null,
            objectKind = 0,
            colorArgb = 0,
            width = 0.0,
            fontSize = 28.0,
            text = null,
            pointsXY = null,
        )
    }

    fun addPage() {
        val room = roomHandleProvider()
        val wb = mutableWhiteboardState.value
        if (room == 0L || !wb.connectedToKernel || !wb.canAdmin) return
        val (pageId, pageEpoch, interactionEpoch) = currentContext()
        val existingIds = wb.pages.map { it.pageId }.toSet()
        var idx = wb.pages.size + 1
        while ("page-$idx" in existingIds) idx++
        val newPageId = "page-$idx"
        api.submitWhiteboardCommand(
            roomHandle = room,
            commandKind = WB_CMD_ADD_PAGE,
            commandId = "cmd-${++wbSeq}",
            pageId = pageId,
            pageEpoch = pageEpoch,
            interactionEpoch = interactionEpoch,
            targetId = newPageId,
            objectId = null,
            objectKind = 0,
            colorArgb = 0,
            width = 0.0,
            fontSize = 28.0,
            text = null,
            pointsXY = null,
        )
    }

    fun selectPage(targetPageId: String) {
        val room = roomHandleProvider()
        val wb = mutableWhiteboardState.value
        if (room == 0L || !wb.connectedToKernel || !wb.canAdmin || targetPageId.isBlank()) return
        val (pageId, pageEpoch, interactionEpoch) = currentContext()
        api.submitWhiteboardCommand(
            roomHandle = room,
            commandKind = WB_CMD_SELECT_PAGE,
            commandId = "cmd-${++wbSeq}",
            pageId = pageId,
            pageEpoch = pageEpoch,
            interactionEpoch = interactionEpoch,
            targetId = targetPageId,
            objectId = null,
            objectKind = 0,
            colorArgb = 0,
            width = 0.0,
            fontSize = 28.0,
            text = null,
            pointsXY = null,
        )
    }

    fun setLocked(locked: Boolean) {
        val room = roomHandleProvider()
        val wb = mutableWhiteboardState.value
        if (room == 0L || !wb.connectedToKernel || !wb.canAdmin) return
        api.setWhiteboardLocked(room, locked)
    }

    fun applyModerationAccess(
        hasLocked: Boolean,
        locked: Boolean,
        hasWritersOpen: Boolean,
        writersOpen: Boolean,
    ): Boolean {
        val room = roomHandleProvider()
        val board = mutableWhiteboardState.value
        var ok = board.connectedToKernel && board.canAdmin
        if (ok && hasLocked) {
            ok = api.setWhiteboardLocked(room, locked) == 0
        }
        if (ok && hasWritersOpen) {
            ok = api.setWhiteboardWritersOpen(room, writersOpen) == 0
        }
        return ok
    }

    fun refreshLocaleLabel() {
        mutableWhiteboardState.update { wb ->
            val code = lastWhiteboardStateCode
            val nextLabel = when {
                wb.connectedToKernel && code != null -> WhiteboardSnapshotParser.stateLabelFor(code)
                !wb.connectedToKernel -> WhiteboardProjectionState().stateLabel
                else -> wb.stateLabel
            }
            if (nextLabel == wb.stateLabel) wb else wb.copy(stateLabel = nextLabel)
        }
    }

    fun retireOnRoomDestroy(room: Long) {
        activeListener = null
        if (room != 0L && whiteboardConfigured) {
            runCatchingLogged(TAG, "retire_wb_cleanup") { api.retireWhiteboard(room) }
            whiteboardConfigured = false
        }
    }

    fun resetState() {
        activeListener = null
        whiteboardConfigured = false
        whiteboardSessionWanted = false
        trustedWhiteboardAuthority = ""
        configuredWhiteboardDocId = ""
        configuredWhiteboardAuthority = ""
        lastWhiteboardStateCode = null
        lastParsedWbSnapshotJson = null
        lastParsedWbPages = null
        mutableWhiteboardState.value = WhiteboardProjectionState(canEdit = false, canAdmin = false)
    }

    companion object {
        private const val TAG = "WhiteboardProjection"

        private const val WB_CMD_ADD = 0
        private const val WB_CMD_ERASE = 1
        private const val WB_CMD_UNDO = 2
        private const val WB_CMD_REDO = 3
        private const val WB_CMD_CLEAR = 4
        private const val WB_CMD_ADD_PAGE = 5
        private const val WB_CMD_SELECT_PAGE = 6
    }
}
