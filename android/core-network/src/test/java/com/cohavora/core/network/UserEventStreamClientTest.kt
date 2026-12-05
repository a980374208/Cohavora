// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.network

import com.cohavora.core.model.CallMediaType
import com.cohavora.core.model.CallSessionUi
import com.cohavora.core.model.EventStreamConnectionState
import com.cohavora.core.model.PresenceStatus
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import okhttp3.Response
import okhttp3.WebSocket
import okhttp3.WebSocketListener
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class UserEventStreamClientTest {
    private fun newStream() = UserEventStreamClient(
        baseClient = null,
        heartbeatIntervalMs = 60_000L,
        retryDelay = { _, _, _, _ -> 10L }
    )

    @Test
    fun connectsWithTokenHeaderReceivesHelloAndKicksOn4001() = runBlocking {
        val server = MockWebServer()
        server.start()
        try {
            val serverWsReady = CompletableDeferred<WebSocket>()
            server.enqueue(MockResponse().withWebSocketUpgrade(object : WebSocketListener() {
                override fun onOpen(webSocket: WebSocket, response: Response) {
                    serverWsReady.complete(webSocket)
                }
            }))

            val stream = newStream()
            val received = mutableListOf<UserStreamEvent>()
            val helloSignal = CompletableDeferred<Unit>()
            val callSignal = CompletableDeferred<CallSessionUi>()
            val kickedSignal = CompletableDeferred<String>()

            val collectJob = launch(start = CoroutineStart.UNDISPATCHED) {
                stream.events.collect { ev ->
                    received.add(ev)
                    when (ev) {
                        is UserStreamEvent.Hello -> if (!helloSignal.isCompleted) helloSignal.complete(Unit)
                        is UserStreamEvent.CallIncoming -> if (!callSignal.isCompleted) callSignal.complete(ev.session)
                        is UserStreamEvent.SessionKicked -> if (!kickedSignal.isCompleted) kickedSignal.complete(ev.reason)
                        else -> Unit
                    }
                }
            }

            val httpBase = server.url("").toString().trimEnd('/')
            stream.start(authGeneration = 1L, httpBaseUrl = httpBase, token = "ws-jwt-123", sinceSeq = 10L)

            val wsReq = server.takeRequest()
            assertEquals("/ws/events?since_seq=10", wsReq.path)
            assertEquals("ws-jwt-123", wsReq.getHeader("token"))

            val serverWs = withTimeout(3_000) { serverWsReady.await() }
            serverWs.send(
                """{"type":"hello_ok","seq":11,"payload":{"latestSeq":12,"syncResetRequired":false,"selfPresence":{"userID":"u1","status":"online"},"missedEvents":[{"type":"call.incoming","seq":12,"payload":{"callID":"c-77","mode":"direct","mediaType":"audio","callerUserID":"u2","callerNickname":"周明","meetingID":"700111","state":"ringing"}}]}}"""
            )

            withTimeout(3_000) { helloSignal.await() }
            val missedCall = withTimeout(3_000) { callSignal.await() }
            assertEquals(12L, withTimeout(3_000) { stream.lastSeq.first { it == 12L } })
            assertEquals("c-77", missedCall.callId)
            assertEquals(CallMediaType.Audio, missedCall.mediaType)

            // Receive 4001 session-kicked close code and stop reconnecting
            serverWs.close(UserEventStreamClient.WS_CLOSE_SESSION_KICKED, "duplicated_login")
            val kickedReason = withTimeout(3_000) { kickedSignal.await() }
            assertEquals("duplicated_login", kickedReason)
            assertEquals(EventStreamConnectionState.Disconnected, stream.state.value)

            collectJob.cancel()
            stream.stop()
        } finally {
            server.shutdown()
        }
    }

    @Test
    fun deliversEntireBacklogBeforeConfirmingHelloCursor() = runBlocking {
        val server = MockWebServer()
        server.start()
        val stream = newStream()
        try {
            val ready = CompletableDeferred<WebSocket>()
            server.enqueue(MockResponse().withWebSocketUpgrade(object : WebSocketListener() {
                override fun onOpen(webSocket: WebSocket, response: Response) { ready.complete(webSocket) }
                override fun onClosing(webSocket: WebSocket, code: Int, reason: String) { webSocket.close(code, reason) }
            }))
            val confirmed = CompletableDeferred<Int>()
            var received = 0
            stream.onSessionEvent = { _, event ->
                when (event) {
                    UserStreamEvent.ContactRelationUpdated -> {
                        kotlinx.coroutines.delay(1)
                        received++
                    }
                    is UserStreamEvent.SyncSeqAdvanced -> if (event.seq == 130L) confirmed.complete(received)
                    else -> Unit
                }
            }
            stream.start(1, server.url("").toString(), "token")
            val missed = (1..129).joinToString(",") {
                val frame = """{"type":"contact.relation_updated","seq":$it}"""
                "$frame,$frame"
            }
            withTimeout(3000) { ready.await() }.send(
                """{"type":"hello_ok","payload":{"latestSeq":130,"missedEvents":[$missed]}}"""
            )
            assertEquals(129, withTimeout(5000) { confirmed.await() })
        } finally {
            stream.stop()
            server.shutdown()
        }
    }

    @Test
    fun reconnectUsesTheServerBaselineAfterSyncReset() = runBlocking {
        val server = MockWebServer()
        val opened = kotlinx.coroutines.channels.Channel<WebSocket>(2)
        val listener = object : WebSocketListener() {
            override fun onOpen(webSocket: WebSocket, response: Response) { opened.trySend(webSocket) }
            override fun onClosing(webSocket: WebSocket, code: Int, reason: String) { webSocket.close(code, reason) }
        }
        server.enqueue(MockResponse().withWebSocketUpgrade(listener))
        server.enqueue(MockResponse().withWebSocketUpgrade(listener))
        server.start()
        val stream = newStream()
        try {
            val resetSeen = CompletableDeferred<Long>()
            stream.onSessionEvent = { _, event ->
                if (event is UserStreamEvent.Hello && event.syncResetRequired) {
                    resetSeen.complete(stream.lastSeq.value)
                }
            }
            stream.start(1, server.url("").toString(), "token", sinceSeq = 99L)
            assertEquals("/ws/events?since_seq=99", server.takeRequest(3, java.util.concurrent.TimeUnit.SECONDS)?.path)
            val socket = withTimeout(3000) { opened.receive() }
            socket.send("""{"type":"hello_ok","seq":3,"payload":{"latestSeq":3,"syncResetRequired":true}}""")
            assertEquals(0L, withTimeout(3000) { resetSeen.await() })
            assertEquals(3L, withTimeout(3000) { stream.lastSeq.first { it == 3L } })

            socket.close(1011, "test reconnect")
            assertEquals("/ws/events?since_seq=3", server.takeRequest(5, java.util.concurrent.TimeUnit.SECONDS)?.path)
        } finally {
            stream.stop()
            server.shutdown()
        }
    }

    @Test
    fun reconnectReplaysWatchButAccountReplacementDoesNot() = runBlocking {
        val server = MockWebServer()
        val opened = kotlinx.coroutines.channels.Channel<WebSocket>(3)
        val watches = kotlinx.coroutines.channels.Channel<org.json.JSONObject>(3)
        val listener = object : WebSocketListener() {
            override fun onOpen(webSocket: WebSocket, response: Response) { opened.trySend(webSocket) }
            override fun onMessage(webSocket: WebSocket, text: String) {
                val frame = org.json.JSONObject(text)
                if (frame.optString("type") == "presence.watch") watches.trySend(frame)
            }
            override fun onClosing(webSocket: WebSocket, code: Int, reason: String) { webSocket.close(code, reason) }
        }
        repeat(3) { server.enqueue(MockResponse().withWebSocketUpgrade(listener)) }
        server.start()
        val stream = newStream()
        try {
            val baseUrl = server.url("").toString()
            stream.start(1L, baseUrl, "first-token")
            val firstSocket = withTimeout(3_000) { opened.receive() }
            withTimeout(3_000) { stream.state.first { it == EventStreamConnectionState.Connected } }
            stream.sendPresenceWatch(fixedUserIds = listOf("first-contact"), viewportUserIds = emptyList())
            val first = withTimeout(3_000) { watches.receive() }
            assertEquals("first-contact", first.getJSONArray("fixedUserIDs").getString(0))
            assertEquals(0, first.getJSONArray("userIDs").length())

            firstSocket.close(1011, "test reconnect")
            withTimeout(5_000) { opened.receive() }
            val replay = withTimeout(3_000) { watches.receive() }
            assertEquals("first-contact", replay.getJSONArray("fixedUserIDs").getString(0))
            assertEquals(0, replay.getJSONArray("userIDs").length())

            stream.start(2L, baseUrl, "second-token")
            withTimeout(3_000) { opened.receive() }
            withTimeout(3_000) { stream.state.first { it == EventStreamConnectionState.Connected } }
            stream.sendPresenceWatch(fixedUserIds = listOf("second-contact"))
            val second = withTimeout(3_000) { watches.receive() }
            assertEquals("second-contact", second.getJSONArray("fixedUserIDs").getString(0))
            assertTrue(!second.has("userIDs"))
            assertEquals(3, server.requestCount)
        } finally {
            stream.stop()
            server.shutdown()
        }
    }

    @Test
    fun ignoresStaleGenerationFramesInTestingHook() = runBlocking {
        val stream = newStream()
        // Do not emit events when there is no active connection or generation mismatches
        val events = mutableListOf<UserStreamEvent>()
        val job = launch(start = CoroutineStart.UNDISPATCHED) { stream.events.collect { events.add(it) } }
        stream.ingestFrameForTesting("""{"type":"presence.changed_batch","payload":{"items":[{"userID":"u2","status":"in_meeting"}]}}""", 99L)
        assertEquals(0, events.size)
        assertEquals(PresenceStatus.InMeeting, PresenceStatus.fromWire("in_meeting"))
        job.cancel()
    }

    @Test
    fun rapidGenerationSwitchDropsInFlightStaleConnectionEvents() = runBlocking {
        val server = MockWebServer()
        server.start()
        val stream = newStream()
        try {
            val ws1Ready = CompletableDeferred<WebSocket>()
            val ws2Ready = CompletableDeferred<WebSocket>()
            server.enqueue(MockResponse().withWebSocketUpgrade(object : WebSocketListener() {
                override fun onOpen(webSocket: WebSocket, response: Response) { ws1Ready.complete(webSocket) }
                override fun onClosing(webSocket: WebSocket, code: Int, reason: String) { webSocket.close(code, reason) }
            }))
            server.enqueue(MockResponse().withWebSocketUpgrade(object : WebSocketListener() {
                override fun onOpen(webSocket: WebSocket, response: Response) { ws2Ready.complete(webSocket) }
                override fun onClosing(webSocket: WebSocket, code: Int, reason: String) { webSocket.close(code, reason) }
            }))

            val delivered = mutableListOf<Pair<Long, UserStreamEvent>>()
            val gate1 = CompletableDeferred<Unit>()
            val secondGenSeen = CompletableDeferred<Unit>()
            stream.onSessionEvent = { gen, ev ->
                if (gen == 1L) gate1.await()
                delivered.add(gen to ev)
                if (gen == 2L && ev is UserStreamEvent.MeetingInvited) {
                    secondGenSeen.complete(Unit)
                }
            }

            val base = server.url("").toString().trimEnd('/')
            stream.start(authGeneration = 1L, httpBaseUrl = base, token = "tok-1", sinceSeq = 10L)
            val ws1 = withTimeout(3_000) { ws1Ready.await() }
            // Enqueue one message and cursor ack before gen=1 unblocks, then quickly switch to gen=2
            ws1.send("""{"type":"hello_ok","seq":10,"payload":{"latestSeq":500}}""")
            ws1.send("""{"type":"org.tree_updated","seq":501,"payload":{"treeVersion":9}}""")

            stream.setInitialSinceSeq(1L)
            stream.start(authGeneration = 2L, httpBaseUrl = base, token = "tok-2", sinceSeq = 1L)
            val ws2 = withTimeout(3_000) { ws2Ready.await() }
            gate1.complete(Unit)

            ws2.send("""{"type":"meeting.invited","seq":2}""")
            withTimeout(3_000) { secondGenSeen.await() }

            assertTrue(delivered.none { it.first == 1L })
            assertTrue(delivered.any { it.first == 2L && it.second is UserStreamEvent.MeetingInvited })
            assertEquals(2L, stream.lastSeq.first { it == 2L })
        } finally {
            stream.stop()
            server.shutdown()
        }
    }
}
