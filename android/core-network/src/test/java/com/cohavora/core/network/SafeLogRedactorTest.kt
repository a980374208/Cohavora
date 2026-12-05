// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.network

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Test

class SafeLogRedactorTest {

    @Test
    fun redactsQueryParamsFromUrl() {
        val redacted = SafeLogRedactor.redactUrl("https://meet.cohavora.io/ws?token=secret123&room=842")
        assertEquals("https://meet.cohavora.io/ws?<redacted>", redacted)
        assertFalse(redacted.contains("secret123"))
        assertEquals(redacted, SafeLogRedactor.redactText(redacted))
    }

    @Test
    fun redactsSensitiveJsonAndBearerTokens() {
        val logLine = """Authorization: Bearer abc.def.ghi body={"password":"MySecretPassword","user":"lin"}"""
        val redacted = SafeLogRedactor.redactText(logLine)
        assertFalse(redacted.contains("abc.def.ghi"))
        assertFalse(redacted.contains("MySecretPassword"))
    }

    @Test
    fun redactsJwtInlineUrlsSdpSecretsAndCookieHeaders() {
        val raw = """
            wss://lk.example.com/rtc?token=secret999#frag
            Authorization: Bearer tok.part.one
            Cookie: session=abc12345
            jwt=eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiJ1MSJ9.SflKxwRJSMeKKF2QT4fwpMeJf36POk6yJV_adQssw5c
            {"meetingKey":"k-999","passcode":"123456"}
        """.trimIndent()
        val out = SafeLogRedactor.redactText(raw)
        assertFalse(out.contains("secret999"))
        assertFalse(out.contains("abc12345"))
        assertFalse(out.contains("eyJhbGciOiJIUzI1NiJ9"))
        assertFalse(out.contains("k-999"))
        assertFalse(out.contains("123456"))
    }

    @Test
    fun removesWholeSignalingPayloadAndEscapedCredentialValues() {
        val candidate = "candidate:1 1 udp 123 192.0.2.10 54400 typ host"
        assertEquals("<signaling-redacted>", SafeLogRedactor.redactText(candidate))
        assertEquals("<signaling-redacted>", SafeLogRedactor.redactText("offer v=0\r\ns=sensitive session\r\nt=0 0"))
        assertEquals("<signaling-redacted>", SafeLogRedactor.redactText("""{"sdp":"a=ice-pwd:secret"}"""))
        assertEquals(
            """{"password":"***","safe":"done"}""",
            SafeLogRedactor.redactText("""{"password":"before\"hidden","safe":"done"}""")
        )
        assertEquals("request access_token=*** done", SafeLogRedactor.redactText("request access_token=placeholder done"))
    }

    @Test
    fun buildsUserEventsWebSocketUrlCorrectly() {
        assertEquals(
            "wss://meet.cohavora.io/ws/events?since_seq=42",
            OpenMeetingEndpoints.buildUserEventsWebSocketUrl("https://meet.cohavora.io/", 42L)
        )
        assertEquals(
            "ws://127.0.0.1:8080/api/ws/events",
            OpenMeetingEndpoints.buildUserEventsWebSocketUrl("http://127.0.0.1:8080/api/", 0L)
        )
    }
}
