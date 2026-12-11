// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.network

import com.cohavora.kernel.AuthRequestPolicyNative

enum class CredentialRejection { None, Expired, Invalid, Replaced }

enum class CredentialRejectionV2 {
    None,
    RecoverableAccessExpired,
    TerminalDuplicatedLogin,
    TerminalPasswordChanged,
    TerminalAccountDisabled,
    TerminalSessionRevoked,
    TerminalRefreshExpired,
    TransientBackendUnavailable;

    companion object {
        fun fromOrdinal(ordinal: Int): CredentialRejectionV2 =
            entries.getOrElse(ordinal) { None }
    }
}

enum class SessionRecoveryAction {
    Ignore,
    SilentRefreshAndReplay,
    KeepSessionBackoff,
    ForceLogoutWithReason;

    companion object {
        fun fromOrdinal(ordinal: Int): SessionRecoveryAction =
            entries.getOrElse(ordinal) { KeepSessionBackoff }
    }
}

object AuthRequestPolicy {
    fun rejection(code: Int): CredentialRejection =
        CredentialRejection.entries[AuthRequestPolicyNative.classifyCredentialRejection(code)]

    fun canRetry(path: String): Boolean =
        AuthRequestPolicyNative.canRetryWithoutResponse(path)

    fun classifyV2(httpStatus: Int, businessCode: Int, reason: String = ""): CredentialRejectionV2 =
        CredentialRejectionV2.fromOrdinal(
            AuthRequestPolicyNative.classifyRejectionV2(httpStatus, businessCode, reason)
        )

    fun canReplayAfterRefresh(path: String): Boolean =
        AuthRequestPolicyNative.canReplayAfterRefresh(path)

    fun nextProactiveRefreshDelayMs(
        clientNowMs: Long,
        serverClockOffsetMs: Long,
        accessIssuedAtMs: Long,
        accessExpiresAtMs: Long,
        jitterPermille: Int
    ): Long = AuthRequestPolicyNative.nextProactiveRefreshDelayMs(
        clientNowMs,
        serverClockOffsetMs,
        accessIssuedAtMs,
        accessExpiresAtMs,
        jitterPermille
    )

    fun decideRecoveryAction(
        rejection: CredentialRejectionV2,
        refreshTransportFailed: Boolean,
        hasRefreshToken: Boolean
    ): SessionRecoveryAction = SessionRecoveryAction.fromOrdinal(
        AuthRequestPolicyNative.decideRecoveryAction(
            rejection.ordinal,
            refreshTransportFailed,
            hasRefreshToken
        )
    )
}
