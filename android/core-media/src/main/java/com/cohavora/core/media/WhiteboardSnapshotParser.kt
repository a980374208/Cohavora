// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.NormalizedPoint
import com.cohavora.core.model.WhiteboardPageProjection
import com.cohavora.core.model.WhiteboardProjectionState
import com.cohavora.core.model.WhiteboardStrokeUi
import com.cohavora.core.model.WhiteboardTool
import org.json.JSONArray
import org.json.JSONObject

/**
 * Parses and deserializes `livekit::whiteboard::Document::toJson()` v1/v2 snapshots and stroke point coordinates from the C++ kernel.
 */
object WhiteboardSnapshotParser {

    fun stateLabelFor(stateInt: Int, locked: Boolean = false): String = AppStrings.get(
        when {
            stateInt == 1 && locked -> S.media_wb_state_locked
            stateInt == 0 -> S.media_wb_state_syncing
            stateInt == 1 -> S.media_wb_state_online
            stateInt == 2 -> S.media_wb_state_readonly
            stateInt == 3 -> S.media_wb_state_locked
            stateInt == 4 -> S.media_wb_state_ended
            else -> S.media_wb_state_default
        }
    )

    fun parseHostUserIdFromRoomMetadata(metadataJson: String?): String {
        val raw = metadataJson?.trim().orEmpty()
        if (raw.isEmpty()) return ""
        val root = runCatching { JSONObject(raw) }.getOrNull() ?: return ""
        val detail = root.optJSONObject("detail") ?: return ""
        val info = detail.optJSONObject("info") ?: return ""
        val creatorDef = info.optJSONObject("creatorDefinedMeeting")
        val sysGen = info.optJSONObject("systemGenerated")
        val hostFromCreatorDef = creatorDef?.optString("hostUserID", "")?.trim().orEmpty()
        if (hostFromCreatorDef.isNotEmpty()) return hostFromCreatorDef
        val hostFromInfo = info.optString("hostUserID", "").trim()
        if (hostFromInfo.isNotEmpty()) return hostFromInfo
        val creatorFromSysGen = sysGen?.optString("creatorUserID", "")?.trim().orEmpty()
        if (creatorFromSysGen.isNotEmpty()) return creatorFromSysGen
        return info.optString("creatorUserID", "").trim()
    }

    fun parseProjection(
        sequence: Long,
        stateInt: Int,
        canEdit: Boolean,
        canAdmin: Boolean,
        documentId: String,
        activePageId: String,
        activePageEpoch: Long,
        interactionEpoch: Long,
        snapshotJson: String?,
        locked: Boolean = false,
        writersOpen: Boolean = true,
        authorityIdentity: String = ""
    ): WhiteboardProjectionState {
        val stateLabel = stateLabelFor(stateInt, locked)

        val parsedPages = if (!snapshotJson.isNullOrBlank()) {
            parseDocumentPages(snapshotJson)
        } else {
            emptyList()
        }

        return WhiteboardProjectionState(
            connectedToKernel = true,
            stateLabel = stateLabel,
            documentId = documentId,
            activePageId = activePageId.ifBlank { parsedPages.firstOrNull()?.pageId ?: "page-1" },
            activePageEpoch = if (activePageEpoch > 0L) activePageEpoch else (parsedPages.firstOrNull()?.pageEpoch ?: 1L),
            interactionEpoch = maxOf(1L, interactionEpoch),
            canEdit = canEdit,
            canAdmin = canAdmin,
            isLocked = locked,
            writersOpen = writersOpen,
            isFrozen = stateInt == 3,
            sequence = sequence,
            authorityIdentity = authorityIdentity,
            pages = parsedPages
        )
    }

    fun parseDocumentPages(snapshotJson: String): List<WhiteboardPageProjection> {
        val root = runCatching { JSONObject(snapshotJson) }.getOrNull() ?: return emptyList()
        val pagesArr = root.optJSONArray("pages") ?: return emptyList()
        val pages = ArrayList<WhiteboardPageProjection>(pagesArr.length())

        for (i in 0 until pagesArr.length()) {
            val pObj = pagesArr.optJSONObject(i) ?: continue
            val pageId = pObj.optString("id", "page-${i + 1}")
            val pageEpoch = pObj.optString("epoch", "1").toLongOrNull() ?: pObj.optLong("epoch", 1L)
            val width = pObj.optDouble("width", DEFAULT_PAGE_WIDTH).let { if (it > 0.0) it else DEFAULT_PAGE_WIDTH }
            val height = pObj.optDouble("height", DEFAULT_PAGE_HEIGHT).let { if (it > 0.0) it else DEFAULT_PAGE_HEIGHT }
            val objArr = pObj.optJSONArray("objects") ?: JSONArray()
            val strokes = ArrayList<WhiteboardStrokeUi>(objArr.length())

            for (j in 0 until objArr.length()) {
                val o = objArr.optJSONObject(j) ?: continue
                val id = o.optString("id", "obj-$i-$j")
                val kindInt = o.optInt("kind", 0)
                val tool = mapObjectKind(kindInt)
                val rgb = o.optLong("color", 0x1F2329L) and 0x00FFFFFFL
                val argb = 0xFF000000L or rgb
                val strokeWidth = o.optDouble("width", 4.0).toFloat().coerceAtLeast(1f)
                val text = o.optString("text", "").takeIf { it.isNotEmpty() }

                val ptsArr = o.optJSONArray("points")
                val normPoints = if (ptsArr != null) {
                    val list = ArrayList<NormalizedPoint>(ptsArr.length())
                    for (k in 0 until ptsArr.length()) {
                        val pt = ptsArr.optJSONArray(k) ?: continue
                        if (pt.length() >= 2) {
                            val nx = (pt.optDouble(0, 0.0) / width).toFloat().coerceIn(0f, 1f)
                            val ny = (pt.optDouble(1, 0.0) / height).toFloat().coerceIn(0f, 1f)
                            list.add(NormalizedPoint(nx, ny))
                        }
                    }
                    list
                } else {
                    emptyList()
                }

                val isShape = tool == WhiteboardTool.Line ||
                    tool == WhiteboardTool.Rectangle ||
                    tool == WhiteboardTool.Ellipse ||
                    tool == WhiteboardTool.Arrow ||
                    tool == WhiteboardTool.Text

                strokes.add(
                    WhiteboardStrokeUi(
                        id = id,
                        tool = tool,
                        colorArgb = argb,
                        strokeWidthDp = strokeWidth,
                        points = if (isShape) emptyList() else normPoints,
                        start = if (isShape) normPoints.firstOrNull() else null,
                        end = if (isShape && tool != WhiteboardTool.Text) normPoints.lastOrNull() else null,
                        text = text
                    )
                )
            }

            pages.add(
                WhiteboardPageProjection(
                    pageId = pageId,
                    pageEpoch = maxOf(1L, pageEpoch),
                    width = width,
                    height = height,
                    strokes = strokes
                )
            )
        }
        return pages
    }

    fun encodeStrokePointsToPageCoords(
        stroke: WhiteboardStrokeUi,
        pageWidth: Double = DEFAULT_PAGE_WIDTH,
        pageHeight: Double = DEFAULT_PAGE_HEIGHT
    ): DoubleArray {
        val w = if (pageWidth > 0.0) pageWidth else DEFAULT_PAGE_WIDTH
        val h = if (pageHeight > 0.0) pageHeight else DEFAULT_PAGE_HEIGHT

        if (stroke.tool == WhiteboardTool.Text) {
            val anchor = stroke.start ?: stroke.points.firstOrNull() ?: return DoubleArray(0)
            val boxW = maxOf(140.0, (stroke.text?.length ?: 4) * 20.0).coerceAtMost(w * 0.45)
            val boxH = 44.0.coerceAtMost(h * 0.25)
            val x0 = (anchor.x.coerceIn(0f, 1f) * w).coerceAtMost((w - boxW).coerceAtLeast(0.0))
            val y0 = (anchor.y.coerceIn(0f, 1f) * h).coerceAtMost((h - boxH).coerceAtLeast(0.0))
            val x1 = (x0 + boxW).coerceAtMost(w)
            val y1 = (y0 + boxH).coerceAtMost(h)
            return doubleArrayOf(x0, y0, x1, y1)
        }

        val rawPoints: List<NormalizedPoint> = when {
            stroke.points.isNotEmpty() -> stroke.points.take(MAX_STROKE_POINTS)
            stroke.start != null -> listOfNotNull(stroke.start, stroke.end ?: stroke.start)
            else -> emptyList()
        }
        if (rawPoints.isEmpty()) return DoubleArray(0)

        val out = DoubleArray(rawPoints.size * 2)
        for (i in rawPoints.indices) {
            val pt = rawPoints[i]
            out[i * 2] = pt.x.coerceIn(0f, 1f) * w
            out[i * 2 + 1] = pt.y.coerceIn(0f, 1f) * h
        }
        return out
    }

    fun objectKindForTool(tool: WhiteboardTool): Int = when (tool) {
        WhiteboardTool.Pen -> 0
        WhiteboardTool.Highlighter -> 1
        WhiteboardTool.Line -> 2
        WhiteboardTool.Rectangle -> 3
        WhiteboardTool.Ellipse -> 4
        WhiteboardTool.Arrow -> 5
        WhiteboardTool.Text -> 6
        else -> 0
    }

    private fun mapObjectKind(kind: Int): WhiteboardTool = when (kind) {
        0 -> WhiteboardTool.Pen
        1 -> WhiteboardTool.Highlighter
        2 -> WhiteboardTool.Line
        3 -> WhiteboardTool.Rectangle
        4 -> WhiteboardTool.Ellipse
        5 -> WhiteboardTool.Arrow
        6 -> WhiteboardTool.Text
        else -> WhiteboardTool.Pen
    }

    const val DEFAULT_PAGE_WIDTH = 1920.0
    const val DEFAULT_PAGE_HEIGHT = 1080.0
    private const val MAX_STROKE_POINTS = 4096
}
