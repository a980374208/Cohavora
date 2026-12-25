// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel

import android.util.Log
import java.security.SecureRandom
import javax.crypto.Mac
import javax.crypto.spec.SecretKeySpec

/**
 * Unified redacting logger for Cohavora Android modules.
 * Dynamic details pass through [redact]. Only exception types are logged.
 */
object CohavoraLog {
    private const val DEFAULT_TAG = "Cohavora"
    private const val MAX_DETAIL_CHARS = 512

    @Volatile
    private var nativeRedactorUnavailable: Boolean = false

    @Volatile
    private var androidLogStubbed: Boolean = false

    // Process-local correlation only. No table of raw IDs and no persistent key.
    private val correlationMac by lazy {
        val key = ByteArray(32).also { SecureRandom().nextBytes(it) }
        Mac.getInstance("HmacSHA256").apply { init(SecretKeySpec(key, "HmacSHA256")) }
    }

    fun ref(value: String): String {
        if (value.isEmpty()) return "none"
        val mac = correlationMac
        val bytes = synchronized(mac) { mac.doFinal(value.toByteArray(Charsets.UTF_8)) }
        val digits = "0123456789abcdef"
        return buildString(17) {
            append('r')
            for (i in 0 until 8) {
                val n = bytes[i].toInt() and 255
                append(digits[n ushr 4])
                append(digits[n and 15])
            }
        }
    }

    fun redact(raw: String): String {
        if (raw.isEmpty()) return ""
        if (nativeRedactorUnavailable) {
            return "<redacted-native-unavailable>"
        }
        return try {
            ProtocolNative.redactLogText(raw) ?: ""
        } catch (t: Throwable) {
            nativeRedactorUnavailable = true
            "<redacted-ex:${t.javaClass.simpleName}>"
        }
    }

    fun d(tag: String, op: String, detail: String = "") {
        val msg = formatOperationDetail(op, detail)
        emit("D", tag, msg)
    }

    fun i(tag: String, op: String, detail: String = "") {
        val msg = formatOperationDetail(op, detail)
        emit("I", tag, msg)
    }

    fun warn(tag: String, op: String, detail: String) {
        emit("W", tag, formatOperationDetail(op, detail))
    }

    fun w(tag: String, op: String, throwable: Throwable? = null) {
        val msg = "[$op] ${formatSafeThrowable(throwable)}"
        emit("W", tag, msg)
    }

    fun e(tag: String, op: String, throwable: Throwable? = null) {
        val msg = "[$op] ${formatSafeThrowable(throwable)}"
        emit("E", tag, msg)
    }

    private fun formatOperationDetail(op: String, detail: String): String {
        if (detail.isEmpty()) return "[$op]"
        val safeDetail = redact(detail)
            .replace('\n', ' ')
            .replace('\r', ' ')
            .take(MAX_DETAIL_CHARS)
        return "[$op] $safeDetail"
    }

    private fun formatSafeThrowable(throwable: Throwable?): String {
        if (throwable == null) return "none"
        return throwable.javaClass.simpleName.ifEmpty { "Throwable" }
    }

    private fun emit(level: String, tag: String, msg: String) {
        val safeTag = tag.ifBlank { DEFAULT_TAG }
        if (androidLogStubbed) {
            System.err.println("$level/$safeTag: $msg")
            return
        }
        try {
            when (level) {
                "D" -> Log.d(safeTag, msg)
                "I" -> Log.i(safeTag, msg)
                "W" -> Log.w(safeTag, msg)
                else -> Log.e(safeTag, msg)
            }
        } catch (t: Throwable) {
            if (t is RuntimeException && t.message == "Stub!") {
                androidLogStubbed = true
            }
            System.err.println("$level/$safeTag: $msg")
        }
    }
}

inline fun <T> runCatchingLogged(tag: String, op: String, block: () -> T): Result<T> {
    return try {
        Result.success(block())
    } catch (t: Throwable) {
        if (t is java.util.concurrent.CancellationException) throw t
        if (t is Error) throw t
        CohavoraLog.w(tag, op, t)
        Result.failure(t)
    }
}
