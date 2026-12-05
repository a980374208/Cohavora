// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.NormalizedPoint
import com.cohavora.core.model.WhiteboardStrokeUi
import com.cohavora.core.model.WhiteboardTool
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class WhiteboardSnapshotParserTest {

    @Test
    fun parsesCppDocumentJsonV2AllObjectKindsAndNormalizesCoords() {
        val json = """
            {
              "version": 2,
              "id": "doc-842",
              "owner": "u1",
              "active": "page-2",
              "interactionEpoch": "4",
              "pages": [
                {
                  "id": "page-1",
                  "epoch": "2",
                  "width": 1920.0,
                  "height": 1080.0,
                  "backgroundAssetId": "",
                  "objects": [
                    {
                      "id": "o1", "author": "u1", "kind": 0, "color": 16711680, "width": 4.0, "fontSize": 28.0,
                      "points": [[192.0, 108.0], [960.0, 540.0]], "text": ""
                    },
                    {
                      "id": "o2", "author": "u1", "kind": 1, "color": 65280, "width": 8.0, "fontSize": 28.0,
                      "points": [[0.0, 0.0], [1920.0, 1080.0]], "text": ""
                    },
                    {
                      "id": "o3", "author": "u2", "kind": 2, "color": 255, "width": 3.0, "fontSize": 28.0,
                      "points": [[480.0, 270.0], [1440.0, 810.0]], "text": ""
                    },
                    {
                      "id": "o4", "author": "u2", "kind": 3, "color": 61680, "width": 3.0, "fontSize": 28.0,
                      "points": [[192.0, 216.0], [768.0, 648.0]], "text": ""
                    },
                    {
                      "id": "o5", "author": "u2", "kind": 4, "color": 16776960, "width": 3.0, "fontSize": 28.0,
                      "points": [[384.0, 324.0], [1152.0, 864.0]], "text": ""
                    },
                    {
                      "id": "o6", "author": "u1", "kind": 5, "color": 8913151, "width": 4.0, "fontSize": 28.0,
                      "points": [[960.0, 108.0], [960.0, 972.0]], "text": ""
                    },
                    {
                      "id": "o7", "author": "u1", "kind": 6, "color": 2040617, "width": 2.0, "fontSize": 28.0,
                      "points": [[576.0, 540.0]], "text": "Hello Board"
                    }
                  ]
                },
                {
                  "id": "page-2",
                  "epoch": "1",
                  "width": 1920.0,
                  "height": 1080.0,
                  "backgroundAssetId": "",
                  "objects": []
                }
              ]
            }
        """.trimIndent()

        val proj = WhiteboardSnapshotParser.parseProjection(
            sequence = 9L,
            stateInt = 1,
            canEdit = true,
            canAdmin = true,
            documentId = "doc-842",
            activePageId = "page-2",
            activePageEpoch = 1L,
            interactionEpoch = 4L,
            snapshotJson = json
        )

        assertTrue(proj.connectedToKernel)
        assertEquals("page-2", proj.activePageId)
        assertEquals(2, proj.pages.size)

        val p1 = proj.pages[0]
        assertEquals(7, p1.strokes.size)
        assertEquals(WhiteboardTool.Pen, p1.strokes[0].tool)
        assertEquals(0xFFFF0000L, p1.strokes[0].colorArgb)
        assertEquals(0.1f, p1.strokes[0].points[0].x, 0.001f)
        assertEquals(0.5f, p1.strokes[0].points[1].y, 0.001f)

        assertEquals(WhiteboardTool.Highlighter, p1.strokes[1].tool)
        assertEquals(WhiteboardTool.Line, p1.strokes[2].tool)
        assertEquals(0.25f, p1.strokes[2].start!!.x, 0.001f)
        assertEquals(0.75f, p1.strokes[2].end!!.x, 0.001f)
        assertEquals(WhiteboardTool.Rectangle, p1.strokes[3].tool)
        assertEquals(WhiteboardTool.Ellipse, p1.strokes[4].tool)
        assertEquals(WhiteboardTool.Arrow, p1.strokes[5].tool)
        assertEquals(WhiteboardTool.Text, p1.strokes[6].tool)
        assertEquals("Hello Board", p1.strokes[6].text)
    }

    @Test
    fun encodesStrokePointsIntoPageSpaceAndRejectsMalformedJsonGracefully() {
        val freehand = WhiteboardStrokeUi(
            id = "s1",
            tool = WhiteboardTool.Pen,
            colorArgb = 0xFF0969DA,
            strokeWidthDp = 3f,
            points = listOf(NormalizedPoint(0.25f, 0.5f), NormalizedPoint(0.75f, 1.0f))
        )
        val encoded = WhiteboardSnapshotParser.encodeStrokePointsToPageCoords(freehand, 1920.0, 1080.0)
        assertEquals(4, encoded.size)
        assertEquals(480.0, encoded[0], 0.01)
        assertEquals(540.0, encoded[1], 0.01)
        assertEquals(1440.0, encoded[2], 0.01)
        assertEquals(1080.0, encoded[3], 0.01)

        val shape = WhiteboardStrokeUi(
            id = "s2",
            tool = WhiteboardTool.Rectangle,
            colorArgb = 0xFFE11D48,
            strokeWidthDp = 3f,
            start = NormalizedPoint(0.1f, 0.2f),
            end = NormalizedPoint(0.5f, 0.8f)
        )
        val shapeEncoded = WhiteboardSnapshotParser.encodeStrokePointsToPageCoords(shape, 1000.0, 1000.0)
        assertEquals(4, shapeEncoded.size)
        assertEquals(100.0, shapeEncoded[0], 0.1)
        assertEquals(800.0, shapeEncoded[3], 0.1)

        val textStroke = WhiteboardStrokeUi(
            id = "t1",
            tool = WhiteboardTool.Text,
            colorArgb = 0xFF0969DA,
            strokeWidthDp = 3f,
            start = NormalizedPoint(0.98f, 0.98f),
            text = "Boundary Text"
        )
        val textCoords = WhiteboardSnapshotParser.encodeStrokePointsToPageCoords(textStroke, 1920.0, 1080.0)
        assertEquals(4, textCoords.size)
        assertTrue(textCoords[2] > textCoords[0] && textCoords[2] <= 1920.0)
        assertTrue(textCoords[3] > textCoords[1] && textCoords[3] <= 1080.0)
        assertEquals(6, WhiteboardSnapshotParser.objectKindForTool(WhiteboardTool.Text))
        assertEquals(5, WhiteboardSnapshotParser.objectKindForTool(WhiteboardTool.Arrow))

        val frozenProj = WhiteboardSnapshotParser.parseProjection(
            sequence = 10L,
            stateInt = 3,
            canEdit = true,
            canAdmin = false,
            documentId = "doc-842",
            activePageId = "page-1",
            activePageEpoch = 1L,
            interactionEpoch = 5L,
            snapshotJson = null
        )
        assertTrue(frozenProj.isLocked)

        assertTrue(WhiteboardSnapshotParser.parseDocumentPages("{truncated").isEmpty())
    }
}
