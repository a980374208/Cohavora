// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.RemoteControlPhase
import com.cohavora.core.model.RemoteControlUiState
import com.cohavora.kernel.KernelV1
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test

class RemoteControlControllerTest {

    @Test
    fun wireCodecMatchesWindowsRemoteControlV2SchemaAndValidation() {
        val inputMsg = RemoteControlWireTestCodec.RemoteControlMessage(
            kind = RemoteControlWireTestCodec.Kind.Input,
            request = "req-1",
            grant = "grant-1",
            track = "TR_screen",
            share = "share-1",
            epoch = 7L,
            sequence = 12L,
            challenge = 3L,
            width = 1920,
            height = 1080,
            inputEpoch = 2L,
            paused = false,
            input = RemoteControlWireTestCodec.RemoteControlInput(
                kind = RemoteControlWireTestCodec.InputKind.Button,
                x = 32768,
                y = 16384,
                code = 1,
                down = true,
                extended = false
            )
        )
        val wire = RemoteControlWireTestCodec.encode(inputMsg)
        val json = JSONObject(wire)
        assertEquals(2, json.getInt("v"))
        assertEquals(3, json.getInt("k"))
        assertEquals("req-1", json.getString("r"))
        assertEquals("grant-1", json.getString("g"))
        assertEquals("TR_screen", json.getString("t"))
        assertEquals("share-1", json.getString("s"))
        assertEquals(7L, json.getLong("e"))
        assertEquals(12L, json.getLong("q"))
        assertEquals(3L, json.getLong("c"))
        assertEquals(1920, json.getInt("w"))
        assertEquals(1080, json.getInt("h"))
        assertEquals(2L, json.getLong("a"))
        assertEquals(false, json.getBoolean("p"))
        val arr = json.getJSONArray("i")
        assertEquals(6, arr.length())
        assertEquals(1, arr.getInt(0))
        assertEquals(32768, arr.getInt(1))
        assertEquals(16384, arr.getInt(2))
        assertEquals(1, arr.getInt(3))
        assertEquals(true, arr.getBoolean(4))
        assertEquals(false, arr.getBoolean(5))

        // Real C++ Kernel validator via host JNI
        assertTrue(KernelV1.validateRemoteControlPacket(wire))
        val decoded = RemoteControlWireTestCodec.decode(wire)
        assertEquals(inputMsg, decoded)

        // Boundary invalid packets must be strictly rejected by C++ src/core/remote_control/remote_control.cpp
        assertFalse(KernelV1.validateRemoteControlPacket("""{"v":1,"k":0,"r":"a","g":"","t":"t","s":"","e":0,"q":0,"c":0,"w":0,"h":0,"a":0,"p":true}"""))
        assertFalse(KernelV1.validateRemoteControlPacket("""{"v":2,"k":0,"r":"","g":"","t":"t","s":"","e":0,"q":0,"c":0,"w":0,"h":0,"a":0,"p":true}"""))
        assertFalse(KernelV1.validateRemoteControlPacket("""{"v":2,"k":3,"r":"a","g":"g","t":"t","s":"s","e":1,"q":1,"c":0,"w":1920,"h":1080,"a":1,"p":false,"i":[1,100,100,4,true,false]}"""))
        assertFalse(KernelV1.validateRemoteControlPacket("""{"v":2,"k":3,"r":"a","g":"g","t":"t","s":"s","e":1,"q":1,"c":0,"w":1920,"h":1080,"a":1,"p":false,"i":[2,100,100,0,false,false]}"""))
        assertFalse(KernelV1.validateRemoteControlPacket("""{"v":2,"k":3,"r":"a","g":"g","t":"t","s":"s","e":1,"q":1,"c":0,"w":1920,"h":1080,"a":1,"p":false,"i":[0,100,100,0,true,false]}"""))
    }

    @Test
    fun incomingRequestAsAndroidHostAlwaysDeniesWithCooldown() {
        var nowMs = 10_000L
        val sent = mutableListOf<Pair<String, String>>()
        val states = mutableListOf<RemoteControlUiState>()
        val session = NativeRemoteControlSession(
            sendPacket = { peer, wire -> sent.add(peer to wire.toString(Charsets.UTF_8)); true },
            peerStamp = { 1L to 1L },
            displayName = { "王宁" },
            isViewVisible = { true },
            onStateChanged = { states.add(it) },
            clockMs = { nowMs },
            idGenerator = { "req-host" }
        )
        try {
            val peerReq = RemoteControlWireTestCodec.encode(
                RemoteControlWireTestCodec.RemoteControlMessage(
                    kind = RemoteControlWireTestCodec.Kind.Request,
                    request = "peer-req-1",
                    grant = "",
                    track = "TR_android_share",
                    share = "",
                    epoch = 0L,
                    sequence = 0L
                )
            ).toByteArray(Charsets.UTF_8)

            AppLocale.withLanguageForTest(AppLanguage.Chinese) {
                session.receive("win-host", "王宁", peerReq)
                assertEquals(1, sent.size)
                val denyMsg = RemoteControlWireTestCodec.decode(sent[0].second)
                assertNotNull(denyMsg)
                assertEquals(RemoteControlWireTestCodec.Kind.Deny, denyMsg!!.kind)
                assertEquals("peer-req-1", denyMsg.request)
                assertEquals("TR_android_share", denyMsg.track)
                assertEquals(RemoteControlPhase.Idle, states.last().phase)
                assertTrue(states.last().statusNotice?.contains("不支持被控注入") == true)
            }

            // Flood-ignore duplicate Requests within 2000ms
            nowMs += 500L
            session.receive("win-host", "王宁", peerReq)
            assertEquals(1, sent.size)

            // Allow subsequent rejections after cooldown expires
            nowMs += 2_000L
            AppLocale.withLanguageForTest(AppLanguage.English) {
                session.receive("win-host", "王宁", peerReq)
                assertEquals(2, sent.size)
                assertTrue(states.last().statusNotice?.contains("does not support remote input injection") == true)
            }
        } finally {
            session.resetSilently()
        }
    }

    @Test
    fun controllerLifecycleGrantReadyInputStateClickScrollHeartbeatAndStop() {
        var nowMs = 50_000L
        val sent = mutableListOf<Pair<String, RemoteControlWireTestCodec.RemoteControlMessage>>()
        var latestState = RemoteControlUiState()
        val session = NativeRemoteControlSession(
            sendPacket = { peer, wire ->
                val decoded = RemoteControlWireTestCodec.decode(wire.toString(Charsets.UTF_8))!!
                sent.add(peer to decoded)
                true
            },
            peerStamp = { 1L to 1L },
            displayName = { "王宁" },
            isViewVisible = { true },
            onStateChanged = { latestState = it },
            clockMs = { nowMs },
            idGenerator = { "req-android-1" }
        )
        try {
            session.onRemoteShareTrackChanged("win-u1", "TR_win_share")
            assertTrue(session.requestControl("win-u1", "王宁", "TR_win_share"))
            assertEquals(RemoteControlPhase.Requesting, latestState.phase)
            assertEquals(1, sent.size)
            assertEquals(RemoteControlWireTestCodec.Kind.Request, sent[0].second.kind)
            assertEquals(0L, sent[0].second.sequence)

            // Receive Windows Host Grant with visible viewport -> NativeRemoteControlSession auto-activates and sends Ready (q=1); input remains blocked until InputState arrives
            val grantWire = RemoteControlWireTestCodec.encode(
                RemoteControlWireTestCodec.RemoteControlMessage(
                    kind = RemoteControlWireTestCodec.Kind.Grant,
                    request = "req-android-1",
                    grant = "grant-99",
                    track = "TR_win_share",
                    share = "share-sess-7",
                    epoch = 3L,
                    sequence = 0L,
                    width = 1920,
                    height = 1080
                )
            ).toByteArray(Charsets.UTF_8)
            session.receive("win-u1", "王宁", grantWire)
            assertEquals(RemoteControlPhase.Controlling, latestState.phase)
            assertFalse(latestState.canSendInput)
            assertFalse(session.sendClick(0.5f, 0.5f))
            assertEquals(2, sent.size)
            assertEquals(RemoteControlWireTestCodec.Kind.Ready, sent[1].second.kind)
            assertEquals(1L, sent[1].second.sequence)

            // Host reports InputState (q=1, a=2, p=false) to unlock input
            val inputStateWire = RemoteControlWireTestCodec.encode(
                RemoteControlWireTestCodec.RemoteControlMessage(
                    kind = RemoteControlWireTestCodec.Kind.InputState,
                    request = "req-android-1",
                    grant = "grant-99",
                    track = "TR_win_share",
                    share = "share-sess-7",
                    epoch = 3L,
                    sequence = 1L,
                    challenge = 0L,
                    width = 1920,
                    height = 1080,
                    inputEpoch = 2L,
                    paused = false
                )
            ).toByteArray(Charsets.UTF_8)
            session.receive("win-u1", "王宁", inputStateWire)
            assertTrue(latestState.canSendInput)

            // Send left click and scroll wheel
            assertTrue(session.sendClick(0.5f, 0.25f, button = 1))
            assertEquals(5, sent.size) // Req, Ready, Move, Down, Up
            assertEquals(RemoteControlWireTestCodec.InputKind.Move, sent[2].second.input.kind)
            assertEquals(32768, sent[2].second.input.x)
            assertEquals(16384, sent[2].second.input.y)
            assertEquals(RemoteControlWireTestCodec.InputKind.Button, sent[3].second.input.kind)
            assertTrue(sent[3].second.input.down)
            assertEquals(RemoteControlWireTestCodec.InputKind.Button, sent[4].second.input.kind)
            assertFalse(sent[4].second.input.down)
            assertEquals(4L, sent[4].second.sequence)
            assertEquals(2L, sent[4].second.inputEpoch)

            assertTrue(session.sendScroll(0.5f, 0.5f, 120))
            assertEquals(7, sent.size)
            assertEquals(RemoteControlWireTestCodec.InputKind.Wheel, sent[6].second.input.kind)
            assertEquals(120, sent[6].second.input.code)

            // 500ms heartbeat triggers Ping -> reply with Pong to renew lease
            nowMs += 600L
            session.tick()
            assertEquals(8, sent.size)
            assertEquals(RemoteControlWireTestCodec.Kind.Ping, sent[7].second.kind)
            assertEquals(1L, sent[7].second.challenge)

            nowMs += 80L
            val pongWire = RemoteControlWireTestCodec.encode(
                RemoteControlWireTestCodec.RemoteControlMessage(
                    kind = RemoteControlWireTestCodec.Kind.Pong,
                    request = "req-android-1",
                    grant = "grant-99",
                    track = "TR_win_share",
                    share = "share-sess-7",
                    epoch = 3L,
                    sequence = 2L,
                    challenge = 1L,
                    width = 1920,
                    height = 1080,
                    inputEpoch = 2L,
                    paused = false
                )
            ).toByteArray(Charsets.UTF_8)
            session.receive("win-u1", "王宁", pongWire)

            // Stay Controlling within lease after 2800ms, then call stop explicitly to send End
            nowMs += 2_800L
            session.tick()
            assertEquals(RemoteControlPhase.Controlling, latestState.phase)

            session.stop()
            assertEquals(RemoteControlPhase.Idle, latestState.phase)
            assertEquals(RemoteControlWireTestCodec.Kind.End, sent.last().second.kind)
        } finally {
            session.resetSilently()
        }
    }

    @Test
    fun denyLeaseTimeoutAndShareStopCleanlyResetController() {
        var nowMs = 1_000L
        val sent = mutableListOf<RemoteControlWireTestCodec.RemoteControlMessage>()
        var state = RemoteControlUiState()
        val session = NativeRemoteControlSession(
            sendPacket = { _, wire ->
                sent.add(RemoteControlWireTestCodec.decode(wire.toString(Charsets.UTF_8))!!)
                true
            },
            peerStamp = { 1L to 1L },
            displayName = { "王宁" },
            isViewVisible = { true },
            onStateChanged = { state = it },
            clockMs = { nowMs },
            idGenerator = { "req-timeout" }
        )
        try {
            // Case A: Peer responds with Deny -> C++ Runtime enters Reason::Unavailable and clears session
            session.onRemoteShareTrackChanged("win-u1", "TR_share")
            assertTrue(session.requestControl("win-u1", "王宁", "TR_share"))
            val denyWire = RemoteControlWireTestCodec.encode(
                RemoteControlWireTestCodec.RemoteControlMessage(
                    kind = RemoteControlWireTestCodec.Kind.Deny,
                    request = "req-timeout",
                    grant = "",
                    track = "TR_share"
                )
            ).toByteArray(Charsets.UTF_8)
            AppLocale.withLanguageForTest(AppLanguage.Chinese) {
                session.receive("win-u1", "王宁", denyWire)
                assertEquals(RemoteControlPhase.Idle, state.phase)
                assertEquals("对方不支持远端控制", state.statusNotice)
            }
            AppLocale.withLanguageForTest(AppLanguage.English) {
                assertTrue(session.requestControl("win-u1", "王宁", "TR_share"))
                val denyWireEn = RemoteControlWireTestCodec.encode(
                    RemoteControlWireTestCodec.RemoteControlMessage(
                        kind = RemoteControlWireTestCodec.Kind.Deny,
                        request = sent.last().request,
                        grant = "",
                        track = "TR_share"
                    )
                ).toByteArray(Charsets.UTF_8)
                session.receive("win-u1", "王宁", denyWireEn)
                assertEquals(RemoteControlPhase.Idle, state.phase)
                assertEquals("Remote control is not supported by the peer", state.statusNotice)
            }

            // Case B: Remote share track disappears after sending request -> auto-send End to exit
            assertTrue(session.requestControl("win-u1", "王宁", "TR_share"))
            session.onRemoteShareTrackChanged(null, null)
            assertEquals(RemoteControlPhase.Idle, state.phase)
            assertEquals(RemoteControlWireTestCodec.Kind.End, sent.last().kind)

            // Case C: Request timeout automatically sends End
            session.onRemoteShareTrackChanged("win-u1", "TR_share")
            assertTrue(session.requestControl("win-u1", "王宁", "TR_share"))
            nowMs += RemoteControlWireTestCodec.REQUEST_MS + 10L
            session.tick()
            assertEquals(RemoteControlPhase.Idle, state.phase)
            assertEquals(RemoteControlWireTestCodec.Kind.End, sent.last().kind)
        } finally {
            session.resetSilently()
        }
    }
}
