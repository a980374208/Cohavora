// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.network

import com.cohavora.kernel.ProtocolNative
import java.net.InetAddress
import java.net.URI
import java.util.Locale

/**
 * REST and WS endpoints strictly aligned with desktop src/net/openmeeting_http_client.cpp and src/net/user_event_stream_client.cpp.
 */
object OpenMeetingEndpoints {
    const val LOGIN = "/user/login"
    const val GUEST_LOGIN = "/user/guest_login"
    const val LOGOUT = "/user/logout"
    const val REFRESH_TOKEN = "/user/refresh_token"
    const val USER_SESSIONS = "/user/sessions"
    const val USER_REVOKE_SESSION = "/user/revoke_session"
    const val REGISTER = "/admin/user/register"
    const val USER_GET_PROFILE = "/user/get_profile"
    const val USER_UPDATE_PROFILE = "/user/update_profile"
    const val USER_UPDATE_PASSWORD = "/user/update_user_password"
    const val USER_REGISTER_PUSH_TOKEN = "/user/register_push_token"
    const val USER_UNREGISTER_PUSH_TOKEN = "/user/unregister_push_token"

    const val CREATE_IMMEDIATE_MEETING = "/meeting/create_immediate_meeting"
    const val JOIN_MEETING = "/meeting/join_meeting"
    const val GET_MEETING_TOKEN = "/meeting/get_meeting_token"
    const val GET_MEETINGS = "/meeting/get_meetings"
    const val GET_MEETING = "/meeting/get_meeting"
    const val BOOK_MEETING = "/meeting/book_meeting"
    const val UPDATE_MEETING = "/meeting/update_meeting"
    const val END_MEETING = "/meeting/end_meeting"
    const val LEAVE_MEETING = "/meeting/leave_meeting"
    const val SET_MEETING_HOST = "/meeting/set_meeting_host_info"
    const val REMOVE_PARTICIPANTS = "/meeting/remove_participants"
    const val REQUEST_AGENT_TOKEN = "/meeting/request_agent_token"
    const val GET_AGENT_STATUS = "/meeting/get_agent_status"

    const val DIRECTORY_SEARCH = "/directory/search"
    const val DIRECTORY_GET_ORG_TREE = "/directory/get_org_tree"
    const val DIRECTORY_GET_DEPT_MEMBERS = "/directory/get_dept_members"

    const val CONTACT_SYNC_SNAPSHOT = "/contact/sync_snapshot"
    const val CONTACT_UPSERT_RELATION = "/contact/upsert_relation"
    const val CONTACT_REMOVE_RELATION = "/contact/remove_relation"
    const val CONTACT_MANAGE_GROUP = "/contact/manage_group"
    const val CONTACT_SEND_REQUEST = "/contact/send_request"
    const val CONTACT_HANDLE_REQUEST = "/contact/handle_request"
    const val CONTACT_LIST_REQUESTS = "/contact/list_requests"

    const val CALL_START = "/call/start"
    const val CALL_ACCEPT = "/call/accept"
    const val CALL_REJECT = "/call/reject"
    const val CALL_CANCEL = "/call/cancel"
    const val CALL_ACTIVE = "/call/active"

    const val GUILD_LIST_JOINED = "/guild/list_joined"
    const val GUILD_CREATE = "/guild/create"
    const val GUILD_JOIN_BY_INVITE = "/guild/join_by_invite"
    const val GUILD_LEAVE = "/guild/leave"
    const val GUILD_UPDATE = "/guild/update"
    const val GUILD_DELETE = "/guild/delete"
    const val GUILD_KICK_MEMBER = "/guild/kick_member"
    const val GUILD_CREATE_INVITE = "/guild/create_invite"
    const val GUILD_LIST_MEMBERS = "/guild/list_members"
    const val GUILD_UPDATE_MEMBER_ROLES = "/guild/update_member_roles"
    const val GUILD_UPSERT_ROLE = "/guild/upsert_role"
    const val GUILD_DELETE_ROLE = "/guild/delete_role"
    const val GUILD_LIST_BANS = "/guild/list_bans"
    const val GUILD_BAN_MEMBER = "/guild/ban_member"
    const val GUILD_UNBAN_MEMBER = "/guild/unban_member"
    const val GUILD_KICK_VOICE_MEMBER = "/guild/kick_voice_member"
    const val GUILD_CREATE_CHANNEL = "/guild/create_channel"
    const val GUILD_UPDATE_CHANNEL = "/guild/update_channel"
    const val GUILD_DELETE_CHANNEL = "/guild/delete_channel"
    const val GUILD_SET_PREF = "/guild/set_pref"
    const val GUILD_JOIN_VOICE = "/guild/join_voice"
    const val GUILD_UPDATE_VOICE_STATE = "/guild/update_voice_state"
    const val GUILD_LEAVE_VOICE = "/guild/leave_voice"

    const val MEDIA_UPLOAD = "/media/upload"

    const val CHANNEL_MSG_HISTORY = "/channel_msg/history"
    const val CHANNEL_MSG_SEND = "/channel_msg/send"
    const val CHANNEL_MSG_REACT = "/channel_msg/react"
    const val CHANNEL_MSG_PIN = "/channel_msg/pin"
    const val CHANNEL_MSG_DELETE = "/channel_msg/delete"
    const val CHANNEL_MSG_SEARCH = "/channel_msg/search"

    const val DM_LIST_THREADS = "/dm/list_threads"
    const val DM_OPEN_THREAD = "/dm/open_thread"
    const val DM_HISTORY = "/dm/history"
    const val DM_SEND = "/dm/send"

    private val MEDIA_ID_REGEX = Regex("^m_[A-Za-z0-9_]{1,62}$")

    @Volatile
    private var activeServerBaseUrl: String = ""

    fun updateActiveMediaBaseUrl(url: String) {
        activeServerBaseUrl = url.trim().trimEnd('/')
    }

    fun currentActiveMediaBaseUrl(): String = activeServerBaseUrl

    fun resolveMediaUrl(rawUrl: String, overrideBaseUrl: String = ""): String {
        val trimmed = rawUrl.trim()
        if (trimmed.isEmpty()) return ""
        if (trimmed.startsWith("data:image/", ignoreCase = true)) return trimmed

        val effectiveBase = overrideBaseUrl.trim().ifBlank { activeServerBaseUrl }.trimEnd('/')

        if (trimmed.startsWith("/media/")) {
            val mediaId = trimmed.removePrefix("/media/")
            if (!MEDIA_ID_REGEX.matches(mediaId) || effectiveBase.isEmpty()) return ""
            val baseUri = runCatching { URI(effectiveBase) }.getOrNull() ?: return ""
            val baseScheme = baseUri.scheme?.lowercase(Locale.ROOT).orEmpty()
            if ((baseScheme != "http" && baseScheme != "https") ||
                baseUri.host.isNullOrBlank() ||
                baseUri.rawUserInfo != null ||
                baseUri.userInfo != null
            ) {
                return ""
            }
            return "$effectiveBase$trimmed"
        }

        if (trimmed.startsWith("http://", ignoreCase = true) ||
            trimmed.startsWith("https://", ignoreCase = true)
        ) {
            val uri = runCatching { URI(trimmed) }.getOrNull() ?: return ""
            val scheme = uri.scheme?.lowercase(Locale.ROOT).orEmpty()
            if (scheme != "http" && scheme != "https") return ""
            if (uri.rawUserInfo != null || uri.userInfo != null) return ""
            val rawHost = uri.host?.trim()?.lowercase(Locale.ROOT).orEmpty()
            if (rawHost.isEmpty()) return ""

            if (effectiveBase.isNotEmpty()) {
                val baseUri = runCatching { URI(effectiveBase) }.getOrNull()
                if (baseUri != null && isSameOriginUri(uri, baseUri)) {
                    return trimmed
                }
            }

            val host = rawHost.removePrefix("[").removeSuffix("]")
            val normalizedHost = host.trimEnd('.')
            if (normalizedHost.isEmpty() || isBlockedDomainName(normalizedHost)) {
                return ""
            }

            if (':' in host) {
                if ('%' in host) return ""
                val ipv6Bytes = parseIpv6LiteralBytes(host) ?: return ""
                val addr = runCatching { InetAddress.getByAddress(ipv6Bytes) }.getOrNull() ?: return ""
                if (isBlockedIpAddress(addr)) return ""
                return trimmed
            }

            val labels = normalizedHost.split('.')
            if (labels.all { isNumericIpLabel(it) }) {
                val ipv4Bytes = parseCanonicalIpv4Bytes(labels) ?: return ""
                val addr = runCatching { InetAddress.getByAddress(ipv4Bytes) }.getOrNull() ?: return ""
                if (isBlockedIpAddress(addr)) return ""
            } else if (isNumericIpLabel(labels.last())) {
                return ""
            }
            return trimmed
        }

        return ""
    }

    private fun effectivePort(uri: URI): Int = when {
        uri.port > 0 -> uri.port
        uri.scheme.equals("https", ignoreCase = true) -> 443
        uri.scheme.equals("http", ignoreCase = true) -> 80
        else -> -1
    }

    private fun isSameOriginUri(a: URI, b: URI): Boolean {
        val sa = a.scheme?.lowercase(Locale.ROOT).orEmpty()
        val sb = b.scheme?.lowercase(Locale.ROOT).orEmpty()
        val ha = a.host?.lowercase(Locale.ROOT).orEmpty()
        val hb = b.host?.lowercase(Locale.ROOT).orEmpty()
        if (sa.isEmpty() || ha.isEmpty() || sa != sb || ha != hb) return false
        return effectivePort(a) == effectivePort(b)
    }

    private fun isNumericIpLabel(label: String): Boolean {
        if (label.isEmpty()) return false
        if (label.all { it in '0'..'9' }) return true
        return label.length > 2 &&
            (label.startsWith("0x") || label.startsWith("0X")) &&
            label.substring(2).all { it in '0'..'9' || it in 'a'..'f' || it in 'A'..'F' }
    }

    private fun parseCanonicalIpv4Bytes(labels: List<String>): ByteArray? {
        if (labels.size != 4) return null
        val out = ByteArray(4)
        for (i in 0 until 4) {
            val part = labels[i]
            if (part.isEmpty() || part.length > 3 || !part.all { it in '0'..'9' }) return null
            if (part.length > 1 && part[0] == '0') return null
            val v = part.toIntOrNull() ?: return null
            if (v !in 0..255) return null
            out[i] = v.toByte()
        }
        return out
    }

    private fun parseIpv6LiteralBytes(literal: String): ByteArray? {
        if (literal.isEmpty()) return null
        val doubleColonIdx = literal.indexOf("::")
        if (doubleColonIdx >= 0 && literal.indexOf("::", doubleColonIdx + 2) >= 0) return null

        val leftRaw = if (doubleColonIdx >= 0) literal.substring(0, doubleColonIdx) else literal
        val rightRaw = if (doubleColonIdx >= 0) literal.substring(doubleColonIdx + 2) else ""

        val leftGroups = parseIpv6HalfGroups(leftRaw, allowIpv4Tail = doubleColonIdx < 0) ?: return null
        val rightGroups = if (doubleColonIdx >= 0) {
            parseIpv6HalfGroups(rightRaw, allowIpv4Tail = true) ?: return null
        } else {
            emptyList()
        }

        val total = leftGroups.size + rightGroups.size
        val zeroFill = if (doubleColonIdx >= 0) {
            if (total >= 8) return null
            8 - total
        } else {
            if (total != 8) return null
            0
        }

        val out = ByteArray(16)
        var offset = 0
        for (g in leftGroups) {
            out[offset++] = ((g ushr 8) and 0xFF).toByte()
            out[offset++] = (g and 0xFF).toByte()
        }
        offset += zeroFill * 2
        for (g in rightGroups) {
            out[offset++] = ((g ushr 8) and 0xFF).toByte()
            out[offset++] = (g and 0xFF).toByte()
        }
        return out
    }

    private fun parseIpv6HalfGroups(raw: String, allowIpv4Tail: Boolean): List<Int>? {
        if (raw.isEmpty()) return emptyList()
        val parts = raw.split(':')
        val groups = ArrayList<Int>(parts.size + 1)
        for (i in parts.indices) {
            val part = parts[i]
            if (part.isEmpty()) return null
            if ('.' in part) {
                if (!allowIpv4Tail || i != parts.lastIndex) return null
                val ipv4 = parseCanonicalIpv4Bytes(part.split('.')) ?: return null
                groups.add(((ipv4[0].toInt() and 0xFF) shl 8) or (ipv4[1].toInt() and 0xFF))
                groups.add(((ipv4[2].toInt() and 0xFF) shl 8) or (ipv4[3].toInt() and 0xFF))
            } else {
                if (part.length > 4 || !part.all { it in '0'..'9' || it in 'a'..'f' || it in 'A'..'F' }) {
                    return null
                }
                val v = part.toIntOrNull(16) ?: return null
                groups.add(v)
            }
        }
        return groups
    }

    private val BLOCKED_DOMAIN_SUFFIXES = listOf(
        ".localhost",
        ".local",
        ".internal",
        ".corp",
        ".home.arpa",
        ".lan",
        ".nip.io",
        ".sslip.io",
        ".xip.io",
    )

    private fun isBlockedDomainName(normalizedHost: String): Boolean {
        if (normalizedHost == "localhost") return true
        return BLOCKED_DOMAIN_SUFFIXES.any { suf ->
            normalizedHost == suf.removePrefix(".") || normalizedHost.endsWith(suf)
        }
    }

    private fun isBlockedIpAddress(addr: InetAddress): Boolean {
        if (addr.isLoopbackAddress ||
            addr.isSiteLocalAddress ||
            addr.isLinkLocalAddress ||
            addr.isAnyLocalAddress ||
            addr.isMulticastAddress
        ) {
            return true
        }
        val bytes = addr.address
        if (bytes.size == 4) {
            val b0 = bytes[0].toInt() and 0xFF
            val b1 = bytes[1].toInt() and 0xFF
            if (b0 == 0 || b0 >= 240 || (b0 == 100 && (b1 and 0xC0) == 64)) return true
        } else if (bytes.size == 16) {
            val b0 = bytes[0].toInt() and 0xFF
            val b1 = bytes[1].toInt() and 0xFF
            if ((b0 and 0xFE) == 0xFC) return true
            // NAT64 64:ff9b::/96 embedding private/loopback/CGNAT IPv4
            if (b0 == 0x00 && b1 == 0x64 &&
                (bytes[2].toInt() and 0xFF) == 0xFF &&
                (bytes[3].toInt() and 0xFF) == 0x9B
            ) {
                val embedded = runCatching {
                    InetAddress.getByAddress(bytes.copyOfRange(12, 16))
                }.getOrNull()
                if (embedded == null || isBlockedIpAddress(embedded)) return true
            }
        }
        return false
    }

    fun isSafeResolvedExternalMediaTarget(resolvedUrl: String): Boolean {
        val uri = runCatching { URI(resolvedUrl.trim()) }.getOrNull() ?: return false
        val scheme = uri.scheme?.lowercase(Locale.ROOT).orEmpty()
        if (scheme != "http" && scheme != "https") return false
        val effectiveBase = activeServerBaseUrl.trim().trimEnd('/')
        if (effectiveBase.isNotEmpty()) {
            val baseUri = runCatching { URI(effectiveBase) }.getOrNull()
            if (baseUri != null && isSameOriginUri(uri, baseUri)) {
                return true
            }
        }
        val host = uri.host?.trim()?.removePrefix("[")?.removeSuffix("]")?.trimEnd('.').orEmpty()
        if (host.isEmpty() || isBlockedDomainName(host.lowercase(Locale.ROOT))) return false
        val resolved = runCatching { InetAddress.getAllByName(host) }.getOrNull() ?: return false
        if (resolved.isEmpty()) return false
        return resolved.none { isBlockedIpAddress(it) }
    }

    fun buildUserEventsWebSocketUrl(httpBaseUrl: String, sinceSeq: Long): String =
        ProtocolNative.buildUserEventsWebSocketUrl(httpBaseUrl, sinceSeq)
}
