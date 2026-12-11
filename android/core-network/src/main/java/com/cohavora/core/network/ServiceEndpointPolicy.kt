// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.network

import com.cohavora.core.model.AppStrings
import com.cohavora.kernel.ProtocolNative
import com.cohavora.kernel.runCatchingLogged
import java.net.URI
import org.json.JSONObject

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
    private const val LOG_TAG = "ServiceEndpointPolicy"

    fun evaluate(rawUrl: String, allowInsecureHttp: Boolean): ServiceEndpointEvaluation {
        val obj = runCatchingLogged(LOG_TAG, "evaluateEndpointJson") {
            JSONObject(ProtocolNative.evaluateEndpointJson(rawUrl, allowInsecureHttp))
        }.getOrNull() ?: return ServiceEndpointEvaluation(ServiceEndpointStatus.InvalidUrl, "")
        val statusCode = obj.optInt("status", 1)
        val canonical = obj.optString("canonicalUrl", "")
        return when (statusCode) {
            0 -> ServiceEndpointEvaluation(ServiceEndpointStatus.Unconfigured, "")
            4 -> ServiceEndpointEvaluation(ServiceEndpointStatus.InsecureTransportBlocked, "")
            2, 3 -> {
                val uri = runCatchingLogged(LOG_TAG, "parseCanonicalUri") { URI(canonical) }.getOrNull()
                    ?: return ServiceEndpointEvaluation(ServiceEndpointStatus.InvalidUrl, "")
                val scheme = uri.scheme?.lowercase().orEmpty()
                val host = uri.host.orEmpty().lowercase()
                if (scheme.isEmpty() || host.isEmpty()) {
                    return ServiceEndpointEvaluation(ServiceEndpointStatus.InvalidUrl, "")
                }
                val effectivePort = when {
                    uri.port > 0 -> uri.port
                    scheme == "https" -> 443
                    else -> 80
                }
                ServiceEndpointEvaluation(
                    status = ServiceEndpointStatus.Ok,
                    canonicalUrl = canonical,
                    scheme = scheme,
                    host = host,
                    port = effectivePort
                )
            }
            else -> ServiceEndpointEvaluation(ServiceEndpointStatus.InvalidUrl, "")
        }
    }

    fun isSameOrigin(base: ServiceEndpointEvaluation, target: ServiceEndpointEvaluation): Boolean =
        base.requestAllowed && target.requestAllowed &&
            ProtocolNative.isSameOrigin(base.canonicalUrl, target.canonicalUrl)
}
