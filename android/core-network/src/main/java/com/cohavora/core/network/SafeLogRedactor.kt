// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.network

/**
 * Safe log and diagnostics redactor: ensures URL query parameters, tokens, passwords, and E2EE keys never enter log streams.
 */
object SafeLogRedactor {
    private val SENSITIVE_JSON_REGEX =
        Regex("""("(?:password|token|accessToken|access_token|refreshToken|refresh_token|roomToken|secret|clientSecret|apiKey|sharedKey|meetingKey|passcode)"\s*:\s*")(?:\\.|[^"\\])*(")""", RegexOption.IGNORE_CASE)
    private val BEARER_REGEX =
        Regex("(Bearer\\s+)[A-Za-z0-9._\\-+=/]+", RegexOption.IGNORE_CASE)
    private val AUTH_HEADER_REGEX =
        Regex("((?:Authorization|Cookie|Set-Cookie)\\s*:\\s*)[^\\r\\n]+", RegexOption.IGNORE_CASE)
    private val JWT_REGEX =
        Regex("\\beyJ[A-Za-z0-9_-]{4,}\\.eyJ[A-Za-z0-9_-]{4,}\\.[A-Za-z0-9_-]{4,}\\b")
    private val INLINE_URL_QUERY_REGEX =
        Regex("((?:https?|wss?)://[^\\s\"'<>?#]+)([?#](?!<redacted>)[^\\s\"'<>]+)")
    private val SIGNALING_PAYLOAD_REGEX = Regex(
        """\ba=(?:candidate|ice-pwd|ice-ufrag|fingerprint|rtpmap|ssrc):|\bcandidate:\s*\S+\s+\d+\s+|"(?:sdp|candidate)"\s*:|\bv=0\b|\bo=\S+\s+\d+\s+\d+\s+IN\b|\bc=IN\s+IP[46]\b|\bm=(?:audio|video|application)\s+\d+""",
        RegexOption.IGNORE_CASE
    )
    private val SECRET_ASSIGNMENT_REGEX = Regex(
        """(\b(?:access_token|refresh_token|token|password|credential|secret|api_key|meetingKey|sharedKey)\s*=\s*)(?:"(?:\\.|[^"\\])*"|'[^']*'|[^\s,;&<>{}]+)""",
        RegexOption.IGNORE_CASE
    )

    fun redactUrl(rawUrl: String): String {
        val trimmed = rawUrl.trim()
        val queryIdx = trimmed.indexOf('?')
        val fragIdx = trimmed.indexOf('#')
        val cutIdx = listOf(queryIdx, fragIdx).filter { it >= 0 }.minOrNull() ?: -1
        return if (cutIdx >= 0) trimmed.substring(0, cutIdx) + "?<redacted>" else trimmed
    }

    fun redactText(raw: String): String {
        if (SIGNALING_PAYLOAD_REGEX.containsMatchIn(raw)) return "<signaling-redacted>"
        var out = SENSITIVE_JSON_REGEX.replace(raw) { m -> "${m.groupValues[1]}***${m.groupValues[2]}" }
        out = BEARER_REGEX.replace(out) { m -> "${m.groupValues[1]}***" }
        out = AUTH_HEADER_REGEX.replace(out) { m -> "${m.groupValues[1]}<redacted>" }
        out = JWT_REGEX.replace(out) { "<jwt-redacted>" }
        out = INLINE_URL_QUERY_REGEX.replace(out) { m -> "${m.groupValues[1]}?<redacted>" }
        out = SECRET_ASSIGNMENT_REGEX.replace(out) { m -> "${m.groupValues[1]}***" }
        return out
    }
}
