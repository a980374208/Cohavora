// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.network

import com.cohavora.core.model.AppStrings
import java.net.URI

enum class ServiceEndpointStatus {
    Ok,
    Unconfigured,
    InvalidUrl,
    InsecureTransportBlocked
}

data class ServiceEndpointEvaluation(
    val status: ServiceEndpointStatus,
    val canonicalUrl: String,
    val scheme: String = "",
    val host: String = "",
    val port: Int = -1
) {
    val requestAllowed: Boolean
        get() = status == ServiceEndpointStatus.Ok

    val reason: String
        get() = when (status) {
            ServiceEndpointStatus.Ok -> ""
            ServiceEndpointStatus.Unconfigured -> AppStrings.get(S.net_endpoint_unconfigured)
            ServiceEndpointStatus.InvalidUrl -> AppStrings.get(S.net_endpoint_invalid_url)
            ServiceEndpointStatus.InsecureTransportBlocked -> AppStrings.get(S.net_endpoint_insecure_blocked)
        }
}

/**
 * Validates and normalizes OpenMeeting server URLs, enforcing same-origin and secure-transport boundaries.
 */
object ServiceEndpointPolicy {
    fun evaluate(rawUrl: String, allowInsecureHttp: Boolean): ServiceEndpointEvaluation {
        val trimmed = rawUrl.trim()
        if (trimmed.isEmpty()) {
            return ServiceEndpointEvaluation(ServiceEndpointStatus.Unconfigured, "")
        }
        val uri = runCatching { URI(trimmed) }.getOrNull()
            ?: return ServiceEndpointEvaluation(ServiceEndpointStatus.InvalidUrl, "")
        val scheme = uri.scheme?.lowercase().orEmpty()
        val host = uri.host.orEmpty()
        if ((scheme != "https" && scheme != "http") || host.isEmpty() || !uri.userInfo.isNullOrEmpty()) {
            return ServiceEndpointEvaluation(ServiceEndpointStatus.InvalidUrl, "")
        }
        if (scheme == "http" && !allowInsecureHttp) {
            return ServiceEndpointEvaluation(ServiceEndpointStatus.InsecureTransportBlocked, "")
        }
        val path = uri.rawPath.orEmpty().trimEnd('/')
        val portPart = if (uri.port > 0) ":${uri.port}" else ""
        val canonical = "$scheme://$host$portPart$path"
        val effectivePort = when {
            uri.port > 0 -> uri.port
            scheme == "https" -> 443
            else -> 80
        }
        return ServiceEndpointEvaluation(
            status = ServiceEndpointStatus.Ok,
            canonicalUrl = canonical,
            scheme = scheme,
            host = host.lowercase(),
            port = effectivePort
        )
    }

    fun isSameOrigin(base: ServiceEndpointEvaluation, target: ServiceEndpointEvaluation): Boolean =
        base.requestAllowed && target.requestAllowed &&
            base.scheme == target.scheme &&
            base.host == target.host &&
            base.port == target.port
}
