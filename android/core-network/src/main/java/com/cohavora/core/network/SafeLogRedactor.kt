// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.network

import com.cohavora.kernel.ProtocolNative

/**
 * Safe log and diagnostics redactor: ensures URL query parameters, tokens, passwords, and E2EE keys never enter log streams.
 */
object SafeLogRedactor {
    fun redactUrl(rawUrl: String): String = ProtocolNative.redactUrl(rawUrl)

    fun redactText(raw: String): String = ProtocolNative.redactLogText(raw)
}
