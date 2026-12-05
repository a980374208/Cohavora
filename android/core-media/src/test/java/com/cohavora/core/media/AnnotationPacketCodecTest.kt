// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AnnotationSyncAction
import com.cohavora.core.model.AnnotationSyncMessage
import com.cohavora.core.model.NormalizedPoint
import com.cohavora.core.model.WhiteboardStrokeUi
import com.cohavora.core.model.WhiteboardTool
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Test

class AnnotationPacketCodecTest {
    @Test fun rejectsUnboundedAndIncompletePackets() {
        val tooManyPoints = List(513) { "[0,0]" }.joinToString(",")
        val packet = """{"action":"add","stroke":{"id":"stroke","points":[$tooManyPoints]}}"""
        assertNull(AnnotationPacketCodec.decode("peer", packet.toByteArray()))
        assertNull(AnnotationPacketCodec.decode("peer", """{"action":"add"}""".toByteArray()))
        assertNull(AnnotationPacketCodec.decode("peer", ByteArray(65_537)))
    }

    @Test
    fun roundTripsAddUndoClearAndLaserPackets() {
        val addMsg = AnnotationSyncMessage(
            action = AnnotationSyncAction.Add,
            stroke = WhiteboardStrokeUi(
                id = "st-1",
                tool = WhiteboardTool.Arrow,
                colorArgb = 0xFFE11D48L,
                strokeWidthDp = 4f,
                start = NormalizedPoint(0.15f, 0.25f),
                end = NormalizedPoint(0.85f, 0.75f)
            )
        )
        val decodedAdd = AnnotationPacketCodec.decode("peer-a", AnnotationPacketCodec.encode(addMsg))
        assertNotNull(decodedAdd)
        assertEquals(AnnotationSyncAction.Add, decodedAdd!!.action)
        assertEquals("peer-a", decodedAdd.senderIdentity)
        assertEquals(WhiteboardTool.Arrow, decodedAdd.stroke!!.tool)
        assertEquals(0xFFE11D48L, decodedAdd.stroke!!.colorArgb)
        assertEquals(0.15f, decodedAdd.stroke!!.start!!.x, 0.001f)
        assertEquals(0.75f, decodedAdd.stroke!!.end!!.y, 0.001f)

        val undoMsg = AnnotationSyncMessage(action = AnnotationSyncAction.Undo)
        val decodedUndo = AnnotationPacketCodec.decode("peer-b", AnnotationPacketCodec.encode(undoMsg))
        assertEquals(AnnotationSyncAction.Undo, decodedUndo!!.action)

        val clearMsg = AnnotationSyncMessage(action = AnnotationSyncAction.Clear)
        val decodedClear = AnnotationPacketCodec.decode("peer-b", AnnotationPacketCodec.encode(clearMsg))
        assertEquals(AnnotationSyncAction.Clear, decodedClear!!.action)

        val laserMsg = AnnotationSyncMessage(
            action = AnnotationSyncAction.Laser,
            laserPoint = NormalizedPoint(0.42f, 0.68f)
        )
        val decodedLaser = AnnotationPacketCodec.decode("peer-c", AnnotationPacketCodec.encode(laserMsg))
        assertEquals(AnnotationSyncAction.Laser, decodedLaser!!.action)
        assertEquals(0.42f, decodedLaser.laserPoint!!.x, 0.001f)
        assertEquals(0.68f, decodedLaser.laserPoint!!.y, 0.001f)

        assertNull(AnnotationPacketCodec.decode("x", "invalid".toByteArray()))
    }
}
