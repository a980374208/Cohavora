// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

enum class ApiFailureLayer {
    None,
    Policy,
    Http,
    Network,
    Business,
    Parse
}

object OpenMeetingErrorCodes {
    const val NETWORK_ERROR = -1
    const val PARSE_ERROR = -2
    const val INVALID_SERVICE_URL = -3
    const val INSECURE_TRANSPORT = -4
    const val REDIRECT_REJECTED = -5
    const val INVALID_CREDENTIALS = -6
    const val REQUEST_SUPERSEDED = -7
    const val RESPONSE_TOO_LARGE = -8

    val TOKEN_EXPIRED_SET = setOf(
        1501, 1502, 1503, 1504, 1505, 1506, 1507,
        100004, 100010, 100011, 100012, 100013, 100014, 100015, 100016
    )
}

data class ApiError(
    val code: Int = 0,
    val message: String = "",
    val httpStatus: Int = 0,
    val businessCode: Int = 0,
    val layer: ApiFailureLayer = ApiFailureLayer.None,
    val operationId: String = ""
) {
    val isTokenExpired: Boolean
        get() = code in OpenMeetingErrorCodes.TOKEN_EXPIRED_SET ||
            businessCode in OpenMeetingErrorCodes.TOKEN_EXPIRED_SET
}

sealed class ApiResult<out T> {
    data class Success<T>(val data: T) : ApiResult<T>()
    data class Failure(val error: ApiError) : ApiResult<Nothing>()
}

data class ActiveSessionInfo(
    val sessionId: String,
    val deviceId: String,
    val deviceName: String = "",
    val appVersion: String = "",
    val platform: String = "",
    val platformGroup: String = "",
    val createdAtMs: Long = 0L,
    val lastActiveAtMs: Long = 0L,
    val isCurrent: Boolean = false,
    val online: Boolean = true
)

data class RefreshTokenResult(
    val accessToken: String,
    val refreshToken: String,
    val sessionId: String,
    val tokenVersion: Long = 0L,
    val accessTokenExpiresAtMs: Long = 0L,
    val refreshTokenExpiresAtMs: Long = 0L,
    val serverTimeMs: Long = 0L
)

data class AuthUserSession(
    val userId: String,
    val account: String,
    val nickname: String,
    val faceUrl: String,
    val token: String,
    val serverBaseUrl: String,
    val registrationBaseUrl: String = serverBaseUrl,
    val allowInsecureHttp: Boolean = false,
    val refreshToken: String = "",
    val sessionId: String = "",
    val tokenVersion: Long = 0L,
    val accessIssuedAtMs: Long = 0L,
    val accessTokenExpiresAtMs: Long = 0L,
    val refreshTokenExpiresAtMs: Long = 0L,
    val serverClockOffsetMs: Long = 0L,
    val initialActiveSessions: List<ActiveSessionInfo> = emptyList(),
    val isGuest: Boolean = false,
    val isLocalOnlyGuest: Boolean = false
) {
    val effectiveIsGuest: Boolean
        get() = isGuest || isLocalOnlyGuest || userId.startsWith("guest_") ||
            token.isEmpty() || token.startsWith("guest_token_")

    val effectiveIsLocalOnlyGuest: Boolean
        get() = isLocalOnlyGuest || token.isEmpty() || token.startsWith("guest_token_")

    val displayName: String
        get() = nickname.trim().ifEmpty { account.trim().ifEmpty { userId } }

    val initials: String
        get() = displayName.firstOrNull()?.uppercaseChar()?.toString() ?: "C"
}

data class LiveKitAuthCredentials(
    val url: String,
    val token: String,
    val meetingId: String,
    val e2eeRequired: Boolean? = null
)

enum class EncryptionAdmission { Plaintext, Encrypted, MissingKey, UnknownPolicy }

fun mergeEncryptionRequirement(first: Boolean?, second: Boolean?): Boolean? = when {
    first == true || second == true -> true
    first == false || second == false -> false
    else -> null
}

fun decideEncryptionAdmission(
    encryptionRequired: Boolean?,
    override: Boolean?,
    defaultEnabled: Boolean,
    hasKey: Boolean
): EncryptionAdmission = when {
    encryptionRequired == false && !(override ?: defaultEnabled) -> EncryptionAdmission.Plaintext
    encryptionRequired == null && !(override ?: defaultEnabled) -> EncryptionAdmission.UnknownPolicy
    hasKey -> EncryptionAdmission.Encrypted
    else -> EncryptionAdmission.MissingKey
}
