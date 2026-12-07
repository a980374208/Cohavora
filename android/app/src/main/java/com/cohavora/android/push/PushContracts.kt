// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android.push

import android.content.Context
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
            val norm = value?.trim()?.lowercase().orEmpty()
            return entries.firstOrNull { it.wire == norm }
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
    fun isExpired(nowMs: Long = System.currentTimeMillis()): Boolean =
        type == TYPE_CALL_INCOMING && expiresAtMs > 0L && nowMs >= expiresAtMs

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
