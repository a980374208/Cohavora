// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel

import android.util.Log

/**
 * Unified redacting logger for Cohavora Android modules.
 * All dynamic details and throwable messages pass through [redact] before hitting Logcat.
 */
object CohavoraLog {
    private const val DEFAULT_TAG = "Cohavora"
    private const val MAX_DETAIL_CHARS = 512

    @Volatile
    private var nativeRedactorUnavailable: Boolean = false

    @Volatile
    private var androidLogStubbed: Boolean = false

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
        val typeName = throwable.javaClass.simpleName.ifEmpty { throwable.javaClass.name }
        val rawMsg = throwable.message?.trim().orEmpty()
        if (rawMsg.isEmpty()) return typeName
        val safeMsg = redact(rawMsg)
            .replace('\n', ' ')
            .replace('\r', ' ')
            .take(MAX_DETAIL_CHARS)
        return "$typeName: $safeMsg"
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
        CohavoraLog.w(tag, op, t)
        Result.failure(t)
    }
}
