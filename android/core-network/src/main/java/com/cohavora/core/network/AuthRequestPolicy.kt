package com.cohavora.core.network

import com.cohavora.kernel.AuthRequestPolicyNative

enum class CredentialRejection { None, Expired, Invalid, Replaced }

internal object AuthRequestPolicy {
    fun rejection(code: Int): CredentialRejection =
        CredentialRejection.entries[AuthRequestPolicyNative.classifyCredentialRejection(code)]

    fun canRetry(path: String): Boolean =
        AuthRequestPolicyNative.canRetryWithoutResponse(path)
}
