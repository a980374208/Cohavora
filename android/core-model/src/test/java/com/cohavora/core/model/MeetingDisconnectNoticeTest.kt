// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Test

class MeetingDisconnectNoticeTest {

    @Test
    fun formatsRoomDeletedAndClosedIntoLocalizedHostEndedNotices() {
        AppLocale.withLanguageForTest(AppLanguage.English) {
            val deleted = MeetingDisconnectNoticeFormatter.fromDisconnectReason("ROOM_DELETED")
            assertNotNull(deleted)
            assertEquals("Meeting Ended", deleted?.title)
            assertEquals("The host ended the meeting. You have returned to the home screen.", deleted?.message)

            val closed = MeetingDisconnectNoticeFormatter.fromDisconnectReason("room_closed")
            assertNotNull(closed)
            assertEquals("Meeting Ended", closed?.title)
            assertEquals("This meeting has closed. You have returned to the home screen.", closed?.message)
        }

        AppLocale.withLanguageForTest(AppLanguage.Chinese) {
            val deleted = MeetingDisconnectNoticeFormatter.fromDisconnectReason("ROOM_DELETED")
            assertNotNull(deleted)
            assertEquals("会议已结束", deleted?.title)
            assertEquals("主持人已结束本次会议，您已自动返回主界面。", deleted?.message)

            val closed = MeetingDisconnectNoticeFormatter.fromDisconnectReason("room_closed")
            assertNotNull(closed)
            assertEquals("会议已结束", closed?.title)
            assertEquals("本次会议已关闭，您已自动返回主界面。", closed?.message)
        }
    }

    @Test
    fun formatsRemovedDuplicateIdentityAndServerShutdownNotices() {
        AppLocale.withLanguageForTest(AppLanguage.English) {
            val removed = MeetingDisconnectNoticeFormatter.fromDisconnectReason("PARTICIPANT_REMOVED")
            assertEquals("Removed from Meeting", removed?.title)
            assertEquals("You have been removed from this meeting by the host.", removed?.message)

            val duplicate = MeetingDisconnectNoticeFormatter.fromDisconnectReason("DUPLICATE_IDENTITY")
            assertEquals("Signed In Elsewhere", duplicate?.title)

            val shutdown = MeetingDisconnectNoticeFormatter.fromDisconnectReason("SERVER_SHUTDOWN")
            assertEquals("Server Disconnected", shutdown?.title)
        }

        AppLocale.withLanguageForTest(AppLanguage.Chinese) {
            val removed = MeetingDisconnectNoticeFormatter.fromDisconnectReason("PARTICIPANT_REMOVED")
            assertEquals("已被移出会议", removed?.title)
            assertEquals("您已被主持人移出当前会议。", removed?.message)

            val duplicate = MeetingDisconnectNoticeFormatter.fromDisconnectReason("DUPLICATE_IDENTITY")
            assertEquals("账号已在其他端入会", duplicate?.title)

            val shutdown = MeetingDisconnectNoticeFormatter.fromDisconnectReason("SERVER_SHUTDOWN")
            assertEquals("服务器已断开", shutdown?.title)
        }
    }

    @Test
    fun formatsNetworkInterruptionsIntoReconnectNotice() {
        AppLocale.withLanguageForTest(AppLanguage.English) {
            listOf("NETWORK_ERROR", "SIGNAL_CLOSE", "CONNECTION_TIMEOUT", "MEDIA_FAILURE").forEach { code ->
                val notice = MeetingDisconnectNoticeFormatter.fromDisconnectReason(code)
                assertNotNull(notice)
                assertEquals("Connection Lost", notice?.title)
            }
        }

        AppLocale.withLanguageForTest(AppLanguage.Chinese) {
            listOf("NETWORK_ERROR", "SIGNAL_CLOSE", "CONNECTION_TIMEOUT", "MEDIA_FAILURE").forEach { code ->
                val notice = MeetingDisconnectNoticeFormatter.fromDisconnectReason(code)
                assertNotNull(notice)
                assertEquals("会议连接已断开", notice?.title)
            }
        }
    }

    @Test
    fun suppressesLocalLeaveAndEmptyReasonsWhileFallingBackCleanlyOnUnknown() {
        assertNull(MeetingDisconnectNoticeFormatter.fromDisconnectReason(null))
        assertNull(MeetingDisconnectNoticeFormatter.fromDisconnectReason("   "))
        assertNull(MeetingDisconnectNoticeFormatter.fromDisconnectReason("USER_LEAVE"))
        assertNull(MeetingDisconnectNoticeFormatter.fromDisconnectReason("client-initiated"))

        AppLocale.withLanguageForTest(AppLanguage.English) {
            val fallback = MeetingDisconnectNoticeFormatter.fromDisconnectReason("AGENT_ERROR")
            assertNotNull(fallback)
            assertEquals("Left Meeting", fallback?.title)
            assertFalse(fallback!!.message.contains("AGENT_ERROR"))
        }

        AppLocale.withLanguageForTest(AppLanguage.Chinese) {
            val fallback = MeetingDisconnectNoticeFormatter.fromDisconnectReason("AGENT_ERROR")
            assertNotNull(fallback)
            assertEquals("已离开会议", fallback?.title)
            assertFalse(fallback!!.message.contains("AGENT_ERROR"))
        }
    }
}
