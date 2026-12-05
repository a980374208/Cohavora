// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class MeetingScheduleCatalogTest {
    private fun seed() = listOf(
        MeetingScheduleItem(
            id = "m1",
            title = "Android Kernel v1 联调评审",
            meetingCode = "842 910 365",
            timeRange = "15:30 - 16:30",
            hostName = "周明",
            participantCount = 6,
            status = ScheduleStatus.Live,
            e2eeEnabled = true
        ),
        MeetingScheduleItem(
            id = "m2",
            title = "跨平台白板协议 & 批注坐标对齐",
            meetingCode = "519 204 881",
            timeRange = "16:45 - 17:30",
            hostName = "苏瑶",
            participantCount = 4,
            status = ScheduleStatus.Upcoming,
            e2eeEnabled = true
        )
    )

    @Test
    fun `removeEndedMeetingFromList keeps unrelated meetings intact`() {
        val list = seed()
        assertEquals(listOf("m1", "m2"), removeEndedMeetingFromList(list, "999999999").map { it.id })
    }

    @Test
    fun `removeEndedMeetingFromList matches by id or formatted meeting code`() {
        val list = seed()
        assertEquals(listOf("m2"), removeEndedMeetingFromList(list, "m1").map { it.id })
        assertEquals(listOf("m1"), removeEndedMeetingFromList(list, "519204881").map { it.id })
        assertEquals(listOf("m1", "m2"), removeEndedMeetingFromList(list, "").map { it.id })
    }
}
