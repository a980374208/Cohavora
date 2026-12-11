// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android.push

import android.content.Context
import java.util.Locale
import org.json.JSONObject

enum class PushProviderId(val wire: String) {
    MIPUSH("mipush"),
    FCM("fcm"),
    HMS("hms"),
    OPPO("oppo"),
    VIVO("vivo"),
    HONOR("honor"),
    WEBHOOK("webhook");

    companion object {
        fun fromWire(value: String?): PushProviderId? {
            val norm = value?.trim()?.lowercase(Locale.ROOT).orEmpty()
            return entries.firstOrNull { it.wire == norm }
        }
    }
}

enum class PushWakeEventKind {
    INCOMING,
    CANCELLED,
    TIMEOUT,
    ENDED,
    UNKNOWN;

    companion object {
        fun fromWireType(type: String?): PushWakeEventKind = when (type?.trim()) {
            PushWakeSignal.TYPE_CALL_INCOMING -> INCOMING
            PushWakeSignal.TYPE_CALL_CANCELLED -> CANCELLED
            PushWakeSignal.TYPE_CALL_TIMEOUT -> TIMEOUT
            PushWakeSignal.TYPE_CALL_ENDED -> ENDED
            else -> UNKNOWN
        }
    }
}

/**
 * Strictly minimal wake signal sent over vendor/FCM push channels.
 * Contains only type, callId, and optional expiresAtMs — caller details are fetched over HTTPS.
 */
data class PushWakeSignal(
    val type: String,
    val callId: String,
    val expiresAtMs: Long = 0L
) {
    val eventKind: PushWakeEventKind
        get() = PushWakeEventKind.fromWireType(type)

    fun isExpired(nowMs: Long = System.currentTimeMillis()): Boolean =
        eventKind == PushWakeEventKind.INCOMING && expiresAtMs > 0L && nowMs >= expiresAtMs

    override fun toString(): String =
        "PushWakeSignal(event=$eventKind, hasCallId=${callId.isNotBlank()}, hasExpiry=${expiresAtMs > 0L})"

    companion object {
        const val TYPE_CALL_INCOMING = "call.incoming"
        const val TYPE_CALL_CANCELLED = "call.cancelled"
        const val TYPE_CALL_TIMEOUT = "call.timeout"
        const val TYPE_CALL_ENDED = "call.ended"

        fun parse(data: Map<String, String>): PushWakeSignal? {
            val type = data["type"]?.trim().orEmpty()
            val callId = data["callID"]?.trim().orEmpty().ifEmpty {
                data["callId"]?.trim().orEmpty()
            }
            if (type.isEmpty() || callId.isEmpty()) return null
            val expiresAtMs = data["expiresAtMs"]?.trim()?.toLongOrNull() ?: 0L
            return PushWakeSignal(type = type, callId = callId, expiresAtMs = expiresAtMs)
        }

        fun parseJson(raw: String?): PushWakeSignal? {
            val trimmed = raw?.trim().orEmpty()
            if (trimmed.isEmpty()) return null
            val obj = runCatching { JSONObject(trimmed) }.getOrNull() ?: return null
            val type = safeString(obj, "type")
            val callId = safeString(obj, "callID").ifEmpty { safeString(obj, "callId") }
            if (type.isEmpty() || callId.isEmpty()) return null
            val expiresAtMs = if (obj.isNull("expiresAtMs")) 0L else obj.optLong("expiresAtMs", 0L)
            return PushWakeSignal(type = type, callId = callId, expiresAtMs = expiresAtMs)
        }

        private fun safeString(obj: JSONObject, key: String): String =
            if (obj.isNull(key)) "" else obj.optString(key, "").trim()
    }
}

interface PushTransport {
    val providerId: PushProviderId
    fun isAvailable(context: Context): Boolean
    fun register(context: Context, onToken: (String) -> Unit)
    fun unregister(context: Context)
}
