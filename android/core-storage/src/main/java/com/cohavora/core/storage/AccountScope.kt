// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.storage

import com.cohavora.kernel.AccountScopeNative
import java.net.URI
import java.net.URISyntaxException

internal fun accountScope(serverUrl: String, userId: String): String? {
    val endpoint = try {
        URI(serverUrl.trim())
    } catch (_: URISyntaxException) {
        return null
    }
    if (endpoint.host.isNullOrEmpty() || endpoint.rawUserInfo != null ||
        endpoint.rawQuery != null || endpoint.rawFragment != null) return null
    return AccountScopeNative.derive(endpoint.toASCIIString().toByteArray(), userId.trim().toByteArray())
}
