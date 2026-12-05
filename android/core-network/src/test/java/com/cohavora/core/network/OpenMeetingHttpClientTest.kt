// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.network

import com.cohavora.core.model.ApiResult
import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.CallMediaType
import com.cohavora.core.model.OpenMeetingErrorCodes
import com.cohavora.core.model.PresenceStatus
import java.util.concurrent.atomic.AtomicInteger
import kotlinx.coroutines.async
import kotlinx.coroutines.runBlocking
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class OpenMeetingHttpClientTest {
    @Test
    fun loginDoesNotReplayOnImmediateGatewayRetry() = runBlocking {
        MockWebServer().use { server ->
            server.start()
            server.enqueue(MockResponse().setResponseCode(503).setHeader("Retry-After", "0"))
            server.enqueue(MockResponse().setBody("""{"errCode":0,"data":{"token":"unused","userID":"unexpected"}}"""))

            val client = OpenMeetingHttpClient(retryDelayMs = 0L)
            client.configureEndpoint(server.url("/").toString(), allowInsecure = true)
            assertTrue(client.login("account", "password").let { it is ApiResult.Failure })
            assertEquals(1, server.requestCount)
        }
    }

    @Test
    fun logoutRetiresPendingLoginBeforeNewAccountSignsIn() = runBlocking {
        val releaseOldLogin = java.util.concurrent.CountDownLatch(1)
        val server = MockWebServer()
        server.dispatcher = object : okhttp3.mockwebserver.Dispatcher() {
            override fun dispatch(request: okhttp3.mockwebserver.RecordedRequest): MockResponse {
                val account = org.json.JSONObject(request.body.readUtf8()).getString("account")
                if (account == "old") releaseOldLogin.await(5, java.util.concurrent.TimeUnit.SECONDS)
                return MockResponse().setBody(
                    """{"errCode":0,"data":{"token":"token-$account","userID":"$account"}}"""
                )
            }
        }
        server.start()
        try {
            val client = OpenMeetingHttpClient()
            client.configureEndpoint(server.url("/").toString(), allowInsecure = true)
            val pending = async(start = kotlinx.coroutines.CoroutineStart.UNDISPATCHED) {
                client.login("old", "password")
            }
            assertEquals("/user/login", server.takeRequest(3, java.util.concurrent.TimeUnit.SECONDS)?.path)
            assertTrue(client.logout() is ApiResult.Success)
            releaseOldLogin.countDown()
            assertTrue(pending.await() is ApiResult.Failure)
            assertEquals(null, client.currentSession())
            assertTrue(client.login("new", "password") is ApiResult.Success)
            assertEquals("new", client.currentSession()?.userId)
        } finally {
            releaseOldLogin.countDown()
            server.shutdown()
        }
    }

    @Test
    fun discardsSuccessfulResponseAfterAccountReplacement() = runBlocking {
        val server = MockWebServer()
        val releaseResponse = java.util.concurrent.CountDownLatch(1)
        server.dispatcher = object : okhttp3.mockwebserver.Dispatcher() {
            override fun dispatch(request: okhttp3.mockwebserver.RecordedRequest): MockResponse {
                releaseResponse.await(5, java.util.concurrent.TimeUnit.SECONDS)
                return MockResponse().setBody("""{"errCode":0,"data":{"meetingDetails":[]}}""")
            }
        }
        server.start()
        try {
            val client = OpenMeetingHttpClient()
            val first = com.cohavora.core.model.AuthUserSession(
                "a", "a", "", "", "old", server.url("").toString().trimEnd('/'), allowInsecureHttp = true
            )
            client.setSession(first)
            val pending = async(start = kotlinx.coroutines.CoroutineStart.UNDISPATCHED) { client.getMeetings() }
            assertEquals("old", server.takeRequest(3, java.util.concurrent.TimeUnit.SECONDS)?.getHeader("token"))
            client.setSession(first.copy(userId = "b", token = "new"))
            releaseResponse.countDown()
            assertTrue(pending.await() is ApiResult.Failure)
            assertEquals("b", client.currentSession()?.userId)
        } finally {
            releaseResponse.countDown()
            server.shutdown()
        }
    }

    @Test
    fun loginInjectsHeadersParsesSessionAndRejectsHttpUnlessAllowed() = runBlocking {
        val server = MockWebServer()
        server.start()
        try {
            val baseUrl = server.url("/api").toString().trimEnd('/')

            // Block cleartext HTTP when insecure transport is not explicitly allowed
            val client = OpenMeetingHttpClient(retryDelayMs = 0L)
            client.configureEndpoint(baseUrl, allowInsecure = false)
            val blocked = client.login("lin@cohavora.io", "Pass1234!")
            assertTrue(blocked is ApiResult.Failure)
            assertEquals(OpenMeetingErrorCodes.INSECURE_TRANSPORT, (blocked as ApiResult.Failure).error.code)

            // Allow normal request and verify headers when insecure HTTP is enabled for debugging
            server.enqueue(
                MockResponse()
                    .setResponseCode(200)
                    .setBody("""{"errCode":0,"errMsg":"","data":{"token":"jwt-abc","userID":"u-lin","nickname":"林晨","faceURL":""}}""")
            )
            client.configureEndpoint(baseUrl, allowInsecure = true)
            val res = client.login("lin@cohavora.io", "Pass1234!")
            assertTrue(res is ApiResult.Success)
            val session = (res as ApiResult.Success).data
            assertEquals("u-lin", session.userId)
            assertEquals("jwt-abc", session.token)
            assertEquals("林晨", session.nickname)

            val recorded = server.takeRequest()
            assertEquals("POST", recorded.method)
            assertEquals("/api/user/login", recorded.path)
            assertFalse(recorded.getHeader("operationID").isNullOrBlank())

            // Subsequent authenticated requests automatically carry the token header (not Bearer)
            server.enqueue(
                MockResponse()
                    .setResponseCode(200)
                    .setBody("""{"errCode":0,"errMsg":"","data":{"meetingDetails":[{"info":{"systemGenerated":{"meetingID":"842910365","creatorUserID":"u-lin","creatorNickname":"林晨","status":"In-Progress","startTime":1760000000},"creatorDefinedMeeting":{"title":"Android 联调","scheduledTime":1760000000,"meetingDuration":3600,"hostUserID":"u-lin","coHostUSerID":["u-zhou"]}},"inviteeUserIDs":["u-zhou"]}]}}""")
            )
            val meetingsRes = client.getMeetings()
            assertTrue(meetingsRes is ApiResult.Success)
            val list = (meetingsRes as ApiResult.Success).data
            assertEquals(1, list.size)
            assertEquals("842910365", list[0].id)
            assertEquals("Android 联调", list[0].title)
            assertEquals("u-lin", list[0].creatorUserId)
            assertEquals("u-lin", list[0].hostUserId)

            val meetReq = server.takeRequest()
            assertEquals("jwt-abc", meetReq.getHeader("token"))

            // Verify getMeeting and host ending meeting for all via end_meeting (endType=1)
            server.enqueue(
                MockResponse()
                    .setResponseCode(200)
                    .setBody("""{"errCode":0,"errMsg":"","data":{"meetingDetail":{"info":{"systemGenerated":{"meetingID":"842910365","creatorUserID":"u-lin","creatorNickname":"林晨","status":"In-Progress","startTime":1760000000},"creatorDefinedMeeting":{"title":"Android 联调","scheduledTime":1760000000,"meetingDuration":3600,"hostUserID":"u-lin"}},"inviteeUserIDs":[]}}}""")
            )
            val detailRes = client.getMeeting("842910365")
            assertTrue(detailRes is ApiResult.Success)
            assertEquals("u-lin", (detailRes as ApiResult.Success).data.hostUserId)
            assertEquals("/api/meeting/get_meeting", server.takeRequest().path)

            server.enqueue(MockResponse().setResponseCode(200).setBody("""{"errCode":0,"errMsg":"","data":{}}"""))
            val endRes = client.cancelOrEndMeeting("842910365", endAll = true)
            assertTrue(endRes is ApiResult.Success)
            val endReq = server.takeRequest()
            assertEquals("/api/meeting/end_meeting", endReq.path)
            assertTrue(endReq.body.readUtf8().contains("\"endType\":1"))
        } finally {
            server.shutdown()
        }
    }

    @Test
    fun rejectsRedirectsAndTriggersTokenExpiredCallback() = runBlocking {
        val server = MockWebServer()
        server.start()
        try {
            val expiredCalls = AtomicInteger(0)
            val client = OpenMeetingHttpClient(
                retryDelayMs = 0L,
                onTokenExpired = { expiredCalls.incrementAndGet() }
            )
            val baseUrl = server.url("").toString().trimEnd('/')
            client.configureEndpoint(baseUrl, allowInsecure = true)

            server.enqueue(
                MockResponse()
                    .setResponseCode(200)
                    .setBody("""{"errCode":0,"errMsg":"","data":{"token":"jwt-1","userID":"u-1","nickname":"Lin","faceURL":""}}""")
            )
            assertTrue(client.login("u1", "Pass1234!") is ApiResult.Success)
            server.takeRequest()

            // 302 redirects must be rejected
            server.enqueue(MockResponse().setResponseCode(302).addHeader("Location", "https://evil.example.com"))
            val redirRes = client.getMeetings()
            assertTrue(redirRes is ApiResult.Failure)
            assertEquals(OpenMeetingErrorCodes.REDIRECT_REJECTED, (redirRes as ApiResult.Failure).error.code)
            server.takeRequest()

            // Business error code 1501 triggers the TokenExpired callback
            server.enqueue(
                MockResponse()
                    .setResponseCode(401)
                    .setBody("""{"errCode":1501,"errMsg":"token expired","data":{}}""")
            )
            val expRes = client.syncContactSnapshot()
            assertTrue(expRes is ApiResult.Failure)
            assertTrue((expRes as ApiResult.Failure).error.isTokenExpired)
            assertEquals(1, expiredCalls.get())
        } finally {
            server.shutdown()
        }
    }

    @Test
    fun parsesContactsOrgTreeAndCallFlow() = runBlocking {
        val server = MockWebServer()
        server.start()
        try {
            val client = OpenMeetingHttpClient(retryDelayMs = 0L)
            client.configureEndpoint(server.url("").toString().trimEnd('/'), allowInsecure = true)
            server.enqueue(MockResponse().setBody("""{"errCode":0,"data":{"token":"t1","userID":"u1","nickname":"林晨"}}"""))
            assertTrue(client.login("u1", "Pass1234!") is ApiResult.Success)
            server.takeRequest()

            server.enqueue(
                MockResponse().setBody(
                    """{"errCode":0,"data":{"serverTimeMs":1000,"pendingCount":1,"groups":[{"groupID":"g1","name":"核心组","sortOrder":1}],"contacts":[{"targetUserID":"u2","remark":"","isFavorite":true,"isBlocked":false,"groupIDs":["g1"],"profile":{"userID":"u2","account":"zhouming","nickname":"周明","jobTitle":"Tech Lead","departmentNames":["内核组"]}}]}}"""
                )
            )
            val snap = (client.syncContactSnapshot() as ApiResult.Success).data
            assertEquals(1, snap.groups.size)
            assertEquals(1, snap.contacts.size)
            assertEquals("周明", snap.contacts[0].name)
            assertTrue(snap.contacts[0].starred)

            server.enqueue(
                MockResponse().setBody(
                    """{"errCode":0,"data":{"session":{"callID":"call-9","mode":"direct","mediaType":"video","callerUserID":"u1","calleeUserID":"u2","calleeNickname":"周明","meetingID":"888999","state":"ringing"}}}"""
                )
            )
            val call = (client.startCall("u2", mediaType = CallMediaType.Video) as ApiResult.Success).data
            assertEquals("call-9", call.callId)
            assertEquals("888999", call.meetingId)
            assertEquals(PresenceStatus.Online, PresenceStatus.fromWire("online"))
        } finally {
            server.shutdown()
        }
    }

    @Test
    fun joinMeetingUsesDirectLiveKitCredentialsAndFallsBackToGetToken() = runBlocking {
        val server = MockWebServer()
        server.start()
        try {
            val client = OpenMeetingHttpClient(retryDelayMs = 0L)
            client.configureEndpoint(server.url("/api").toString().trimEnd('/'), allowInsecure = true)
            server.enqueue(MockResponse().setBody("""{"errCode":0,"data":{"token":"t1","userID":"u1","nickname":"林晨"}}"""))
            assertTrue(client.login("u1", "Pass1234!") is ApiResult.Success)
            server.takeRequest()

            // 1. When /meeting/join_meeting directly returns liveKit credentials, normalize the meeting ID without sending a second get_meeting_token request
            server.enqueue(
                MockResponse().setBody(
                    """{"errCode":0,"data":{"liveKit":{"url":"wss://lk.example.com","token":"lk-direct"}}}"""
                )
            )
            val direct = client.joinMeetingAndGetToken("842-910 365")
            assertTrue(direct is ApiResult.Success)
            val creds = (direct as ApiResult.Success).data
            assertEquals("wss://lk.example.com", creds.url)
            assertEquals("lk-direct", creds.token)
            assertEquals("842910365", creds.meetingId)
            val joinReq = server.takeRequest()
            assertEquals("/api/meeting/join_meeting", joinReq.path)
            assertTrue(joinReq.body.readUtf8().contains("\"meetingID\":\"842910365\""))

            // 2. Fall back to /meeting/get_meeting_token when /meeting/join_meeting omits liveKit
            server.enqueue(MockResponse().setBody("""{"errCode":0,"data":{}}"""))
            server.enqueue(
                MockResponse().setBody(
                    """{"errCode":0,"data":{"meetingID":"842910365","liveKit":{"url":"wss://lk.example.com","token":"lk-fallback"}}}"""
                )
            )
            val fallback = client.joinMeetingAndGetToken("842 910 365")
            assertTrue(fallback is ApiResult.Success)
            assertEquals("lk-fallback", (fallback as ApiResult.Success).data.token)
            assertEquals("/api/meeting/join_meeting", server.takeRequest().path)
            assertEquals("/api/meeting/get_meeting_token", server.takeRequest().path)

            // 3. Parse orgTree parentID/sortOrder and deptMembers restricted flag
            server.enqueue(
                MockResponse().setBody(
                    """{"errCode":0,"data":{"treeVersion":7,"notModified":false,"departments":[{"deptID":"d0","parentID":"","name":"总部","ancestorPath":"总部","sortOrder":0,"descendantMemberCount":5},{"deptID":"d1","parentID":"d0","name":"内核组","ancestorPath":"总部 / 内核组","sortOrder":3}]}}"""
                )
            )
            val tree = (client.getOrgTree() as ApiResult.Success).data
            assertEquals(2, tree.departments.size)
            assertEquals("d0", tree.departments[1].parentId)
            assertEquals(3, tree.departments[1].sortOrder)

            server.enqueue(MockResponse().setBody("""{"errCode":0,"data":{"restricted":true,"members":[]}}"""))
            val page = (client.getDeptMembersPage("d1") as ApiResult.Success).data
            assertTrue(page.restricted)
            assertTrue(page.members.isEmpty())
        } finally {
            server.shutdown()
        }
    }

    @Test
    fun scheduleEditCancelProfileAndContactManagementMatchDesktopWire() = runBlocking {
        val server = MockWebServer()
        server.start()
        try {
            val client = OpenMeetingHttpClient(retryDelayMs = 0L)
            client.configureEndpoint(server.url("/api").toString().trimEnd('/'), allowInsecure = true)
            server.enqueue(MockResponse().setBody("""{"errCode":0,"data":{"token":"t1","userID":"u1","nickname":"林晨"}}"""))
            assertTrue(client.login("u1", "Pass1234!") is ApiResult.Success)
            server.takeRequest()

            // 1. bookMeeting with repeatType & inviteeUserIds
            server.enqueue(
                MockResponse().setBody(
                    """{"errCode":0,"data":{"detail":{"info":{"systemGenerated":{"meetingID":"900100200","creatorUserID":"u1","creatorNickname":"林晨","status":"Scheduled"},"creatorDefinedMeeting":{"title":"周会","scheduledTime":1760000000,"meetingDuration":1800,"password":"123","timeZone":"Asia/Shanghai","hostUserID":"u1"}},"inviteeUserIDs":["u2"],"repeatInfo":{"repeatType":"Weekly"}}}}"""
                )
            )
            val booked = (client.bookMeeting("周会", 1760000000L, 1800L, "123", inviteeUserIds = listOf("u2"), repeatType = "Weekly") as ApiResult.Success).data
            assertEquals("Weekly", booked.repeatType)
            assertEquals("123", booked.password)
            assertEquals(listOf("u2"), booked.inviteeUserIds)
            val bookReq = server.takeRequest()
            assertEquals("/api/meeting/book_meeting", bookReq.path)
            assertEquals("false", bookReq.getHeader("X-Meeting-E2EE-Required"))
            val bookBody = bookReq.body.readUtf8()
            assertTrue(bookBody.contains("\"repeatType\":\"Weekly\""))
            assertTrue(bookBody.contains("\"inviteeUserIDs\":[\"u2\"]"))

            server.enqueue(
                MockResponse().setBody(
                    """{"errCode":0,"data":{"detail":{"info":{"systemGenerated":{"meetingID":"900100201","creatorUserID":"u1","creatorNickname":"林晨","status":"Scheduled"},"creatorDefinedMeeting":{"title":"加密周会","scheduledTime":1760000000,"meetingDuration":1800,"password":"","timeZone":"Asia/Shanghai","hostUserID":"u1"}},"inviteeUserIDs":[],"repeatInfo":{"repeatType":"None"}}}}"""
                )
            )
            assertTrue(client.bookMeeting("加密周会", 1760000000L, 1800L, e2eeRequired = true) is ApiResult.Success)
            val e2eeBookReq = server.takeRequest()
            assertEquals("/api/meeting/book_meeting", e2eeBookReq.path)
            assertEquals("true", e2eeBookReq.getHeader("X-Meeting-E2EE-Required"))

            // 2. updateMeeting & cancelMeeting (endType=0)
            server.enqueue(MockResponse().setBody("""{"errCode":0,"data":{}}"""))
            assertTrue(client.updateMeeting("900 100 200", title = "周会二期", repeatType = "Daily", inviteeUserIds = listOf("u2", "u3")) is ApiResult.Success)
            val updReq = server.takeRequest()
            assertEquals("/api/meeting/update_meeting", updReq.path)
            val updBody = updReq.body.readUtf8()
            assertTrue(updBody.contains("\"updatingUserID\":\"u1\""))
            assertTrue(updBody.contains("\"repeatType\":\"Daily\""))

            server.enqueue(MockResponse().setBody("""{"errCode":0,"data":{}}"""))
            assertTrue(client.cancelMeeting("900100200") is ApiResult.Success)
            val cancelReq = server.takeRequest()
            assertEquals("/api/meeting/end_meeting", cancelReq.path)
            assertTrue(cancelReq.body.readUtf8().contains("\"endType\":0"))

            // 3. getUserProfile & updateUserProfile
            server.enqueue(MockResponse().setBody("""{"errCode":0,"data":{"profile":{"userID":"u1","account":"u1@co.io","nickname":"林晨新版","signature":"Arch","email":"u1@co.io","phone":"13800138000"}}}"""))
            val prof = (client.updateUserProfile(nickname = "林晨新版", signature = "Arch", phone = "13800138000") as ApiResult.Success).data
            assertEquals("林晨新版", prof.nickname)
            assertEquals("13800138000", prof.phone)
            assertEquals("林晨新版", client.currentSession()?.nickname)
            assertEquals("/api/user/update_profile", server.takeRequest().path)

            // 4. upsertContactRelation, removeContactRelation & manageContactGroup
            server.enqueue(MockResponse().setBody("""{"errCode":0,"data":{}}"""))
            assertTrue(client.upsertContactRelation("u2", remark = "苏工", isFavorite = true, groupIds = listOf("g1", "g2")) is ApiResult.Success)
            val relReq = server.takeRequest()
            assertEquals("/api/contact/upsert_relation", relReq.path)
            val relBody = relReq.body.readUtf8()
            assertTrue(relBody.contains("\"hasGroupIDs\":true"))
            assertTrue(relBody.contains("\"remark\":\"苏工\""))

            server.enqueue(MockResponse().setBody("""{"errCode":0,"data":{}}"""))
            assertTrue(client.removeContactRelation("u2") is ApiResult.Success)
            assertEquals("/api/contact/remove_relation", server.takeRequest().path)

            server.enqueue(MockResponse().setBody("""{"errCode":0,"data":{"groups":[{"groupID":"g1","name":"核心研发","sortOrder":1}]}}"""))
            val groups = (client.manageContactGroup("create", name = "核心研发", sortOrder = 1) as ApiResult.Success).data
            assertEquals(1, groups.size)
            assertEquals("核心研发", groups[0].name)
            assertEquals("/api/contact/manage_group", server.takeRequest().path)

            // 5. syncContactSnapshot keeps ungrouped contacts empty without synthetic "core" groupId
            server.enqueue(
                MockResponse().setBody(
                    """{"errCode":0,"data":{"serverTimeMs":2000,"pendingCount":0,"groups":[],"contacts":[{"targetUserID":"u9","remark":"","isFavorite":false,"isBlocked":false,"groupIDs":null,"profile":{"userID":"u9","account":"10001","nickname":"1"}}]}}"""
                )
            )
            val ungroupedSnap = (client.syncContactSnapshot() as ApiResult.Success).data
            assertTrue(ungroupedSnap.groups.isEmpty())
            assertEquals(1, ungroupedSnap.contacts.size)
            assertEquals("", ungroupedSnap.contacts[0].groupId)
            assertTrue(ungroupedSnap.contacts[0].groupIds.isEmpty())
        } finally {
            server.shutdown()
        }
    }

    @Test
    fun emitsLocalizedEndpointErrorsClientValidationAndParserFallbacks() = runBlocking {
        MockWebServer().use { server ->
            server.start()
            val baseUrl = server.url("").toString().trimEnd('/')

            AppLocale.withLanguageForTest(AppLanguage.English) {
                assertEquals(
                    "OpenMeeting server URL is not configured",
                    ServiceEndpointPolicy.evaluate("", allowInsecureHttp = false).reason
                )
                assertEquals(
                    "Non-HTTPS URL blocked by security policy (enable debug override in Advanced Settings)",
                    ServiceEndpointPolicy.evaluate(baseUrl, allowInsecureHttp = false).reason
                )

                val client = OpenMeetingHttpClient(retryDelayMs = 0L)
                client.configureEndpoint(baseUrl, allowInsecure = true)

                val emptyCreds = client.login("", "") as ApiResult.Failure
                assertEquals("Please enter account and password", emptyCreds.error.message)

                server.enqueue(MockResponse().setResponseCode(302).addHeader("Location", "https://evil.example.com"))
                val redir = client.login("u1", "Pass1234!") as ApiResult.Failure
                assertEquals("Server returned a forbidden redirect (302)", redir.error.message)

                val detail = OpenMeetingJsonParsers.parseMeetingDetail(
                    org.json.JSONObject("""{"info":{"systemGenerated":{"meetingID":"9001","status":"In-Progress"},"creatorDefinedMeeting":{"meetingDuration":1800}}}""")
                )!!
                assertEquals("Video Meeting 9001", detail.title)
                assertEquals("Host", detail.hostName)
                assertEquals("Instant Meeting", detail.timeRange)
            }

            AppLocale.withLanguageForTest(AppLanguage.Chinese) {
                assertEquals(
                    "未配置 OpenMeeting 服务地址",
                    ServiceEndpointPolicy.evaluate("", allowInsecureHttp = false).reason
                )
                assertEquals(
                    "非 HTTPS 地址已被安全策略拦截（可在高级设置开启调试允许）",
                    ServiceEndpointPolicy.evaluate(baseUrl, allowInsecureHttp = false).reason
                )

                val client = OpenMeetingHttpClient(retryDelayMs = 0L)
                client.configureEndpoint(baseUrl, allowInsecure = true)

                val emptyCreds = client.login("", "") as ApiResult.Failure
                assertEquals("请输入账号和密码", emptyCreds.error.message)

                server.enqueue(MockResponse().setResponseCode(302).addHeader("Location", "https://evil.example.com"))
                val redir = client.login("u1", "Pass1234!") as ApiResult.Failure
                assertEquals("服务端返回了被禁止的重定向 (302)", redir.error.message)

                val detail = OpenMeetingJsonParsers.parseMeetingDetail(
                    org.json.JSONObject("""{"info":{"systemGenerated":{"meetingID":"9001","status":"In-Progress"},"creatorDefinedMeeting":{"meetingDuration":1800}}}""")
                )!!
                assertEquals("视频会议 9001", detail.title)
                assertEquals("主持人", detail.hostName)
                assertEquals("即时会议", detail.timeRange)
            }
        }
    }
}
