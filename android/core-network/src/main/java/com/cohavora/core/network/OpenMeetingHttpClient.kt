// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.network

import com.cohavora.core.model.ActiveSessionInfo
import com.cohavora.core.model.ApiError
import com.cohavora.core.model.ApiFailureLayer
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.mergeEncryptionRequirement
import com.cohavora.core.model.ApiResult
import com.cohavora.core.model.AuthUserSession
import com.cohavora.core.model.RefreshTokenResult
import com.cohavora.core.model.CallAcceptedPayload
import com.cohavora.core.model.CallMediaType
import com.cohavora.core.model.CallMode
import com.cohavora.core.model.CallSessionUi
import com.cohavora.core.model.InviteKeySignal
import com.cohavora.core.model.ContactGroupUi
import com.cohavora.core.model.ContactRequestUi
import com.cohavora.core.model.ContactSnapshotData
import com.cohavora.core.model.ContactUi
import com.cohavora.core.model.DeptMembersPage
import com.cohavora.core.model.E2eePolicyState
import com.cohavora.core.model.LiveKitAuthCredentials
import com.cohavora.core.model.MeetingScheduleItem
import com.cohavora.core.model.OpenMeetingErrorCodes
import com.cohavora.core.model.OrgTreeData
import com.cohavora.core.model.UserProfileDetail
import com.cohavora.core.model.normalizeMeetingId
import com.cohavora.kernel.CohavoraLog
import com.cohavora.kernel.ProtocolNative
import com.cohavora.kernel.runCatchingLogged
import java.io.EOFException
import java.io.IOException
import java.net.ConnectException
import java.net.NoRouteToHostException
import java.net.SocketException
import java.net.SocketTimeoutException
import java.net.Proxy
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicLong
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody
import okhttp3.RequestBody.Companion.toRequestBody
import okio.BufferedSink
import org.json.JSONArray
import org.json.JSONObject

sealed class TokenRefreshOutcome {
    data class Refreshed(val newToken: String) : TokenRefreshOutcome()
    data object TransientFailure : TokenRefreshOutcome()
    data object TerminalFailure : TokenRefreshOutcome()
}

/**
 * Native Kotlin business REST client (built on OkHttp + Coroutines).
 * 100% aligned with desktop src/net/openmeeting_http_client.cpp protocol:
 * - POST + application/json + operationID + token header
 * - Explicitly disables 3xx redirects
 * - Auth generation counter (authRevision) isolates concurrent stale responses
 * - Automatic single retry on idempotent routes and token expiration notification
 */
class OpenMeetingHttpClient internal constructor(
    baseClient: OkHttpClient?,
    private val retryDelayMs: Long = 120L,
    private val onTokenExpired: ((authRevision: Long) -> Unit)? = null,
    private val onCredentialRejected: ((Long, CredentialRejection) -> Unit)? = null,
    readTimeoutMs: Long = 15_000L,
) {
    constructor(
        retryDelayMs: Long = 120L,
        onTokenExpired: ((authRevision: Long) -> Unit)? = null,
        onCredentialRejected: ((Long, CredentialRejection) -> Unit)? = null,
        readTimeoutMs: Long = 15_000L,
    ) : this(null, retryDelayMs, onTokenExpired, onCredentialRejected, readTimeoutMs)
    private val client: OkHttpClient = (baseClient?.newBuilder() ?: OkHttpClient.Builder())
        .followRedirects(false)
        .followSslRedirects(false)
        .retryOnConnectionFailure(false)
        .proxy(Proxy.NO_PROXY)
        .connectTimeout(10, TimeUnit.SECONDS)
        .readTimeout(readTimeoutMs.coerceAtLeast(50L), TimeUnit.MILLISECONDS)
        .writeTimeout(15, TimeUnit.SECONDS)
        .build()

    private val authRevisionCounter = AtomicLong(0L)
    private val standaloneDeviceId by lazy { java.util.UUID.randomUUID().toString() }
    private var credentialRejectedRevision = -1L

    @Volatile
    private var baseUrl: String = ""

    @Volatile
    private var allowInsecureHttp: Boolean = false

    @Volatile
    private var currentSession: AuthUserSession? = null

    @Volatile
    private var configuredEndpointEval: ServiceEndpointEvaluation =
        ServiceEndpointEvaluation(ServiceEndpointStatus.Unconfigured, "")

    @Volatile
    var onTokenRefreshNeeded: (suspend (failedToken: String) -> TokenRefreshOutcome)? = null

    @Volatile
    var onCredentialRejectedV2: ((Long, CredentialRejectionV2) -> Unit)? = null

    fun currentAuthRevision(): Long = authRevisionCounter.get()
    fun currentBaseUrl(): String = baseUrl
    fun currentSession(): AuthUserSession? = currentSession

    fun evictIdleConnections() {
        client.connectionPool.evictAll()
    }

    @Synchronized
    fun configureEndpoint(url: String, allowInsecure: Boolean): ServiceEndpointEvaluation {
        val eval = ServiceEndpointPolicy.evaluate(url, allowInsecure)
        configuredEndpointEval = eval
        val canonical = if (eval.requestAllowed) eval.canonicalUrl else ""
        if (canonical != baseUrl || allowInsecure != allowInsecureHttp) {
            baseUrl = canonical
            allowInsecureHttp = allowInsecure
            currentSession = null
            authRevisionCounter.incrementAndGet()
        }
        return eval
    }

    @Synchronized
    fun setSession(session: AuthUserSession?) {
        authRevisionCounter.incrementAndGet()
        if (session != null) {
            val eval = ServiceEndpointPolicy.evaluate(session.serverBaseUrl, session.allowInsecureHttp)
            configuredEndpointEval = eval
            baseUrl = if (eval.requestAllowed) eval.canonicalUrl else session.serverBaseUrl.trimEnd('/')
            allowInsecureHttp = session.allowInsecureHttp
        }
        currentSession = session
    }

    @Synchronized
    fun updateRefreshedSession(session: AuthUserSession) {
        currentSession = session
        credentialRejectedRevision = -1L
    }

    suspend fun login(
        account: String,
        password: String,
        registrationBaseUrl: String = "",
        deviceId: String = "",
        deviceName: String = "",
        appVersion: String = ""
    ): ApiResult<AuthUserSession> {
        val trimmedAccount = account.trim()
        if (trimmedAccount.isEmpty() || password.isEmpty()) {
            return ApiResult.Failure(
                ApiError(
                    code = OpenMeetingErrorCodes.INVALID_CREDENTIALS,
                    message = AppStrings.get(S.net_err_missing_credentials),
                    layer = ApiFailureLayer.Policy
                )
            )
        }
        val (rev, endpoint, insecure) = synchronized(this) {
            Triple(authRevisionCounter.incrementAndGet(), baseUrl, allowInsecureHttp)
        }
        val body = JSONObject()
            .put("account", trimmedAccount)
            .put("password", password)
            .put("platform", "android")
            .put("deviceID", deviceId.ifBlank { standaloneDeviceId })
        if (deviceName.isNotBlank()) body.put("deviceName", deviceName)
        if (appVersion.isNotBlank()) body.put("appVersion", appVersion)

        return when (val res = sendPost(endpoint, OpenMeetingEndpoints.LOGIN, body, authenticated = false, capturedRev = rev)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> {
                if (authRevisionCounter.get() != rev) return supersededFailure()
                val parsed = OpenMeetingJsonParsers.parseLoginSession(
                    data = res.data,
                    accountInput = trimmedAccount,
                    serverBaseUrl = endpoint,
                    registrationBaseUrl = registrationBaseUrl.ifBlank { endpoint },
                    allowInsecureHttp = insecure
                ) ?: return ApiResult.Failure(
                    ApiError(code = OpenMeetingErrorCodes.PARSE_ERROR, message = AppStrings.get(S.net_err_login_missing_credentials), layer = ApiFailureLayer.Parse)
                )
                synchronized(this) {
                    if (authRevisionCounter.get() != rev) return supersededFailure()
                    setSession(parsed)
                }
                ApiResult.Success(parsed)
            }
        }
    }

    suspend fun guestLogin(
        nickname: String,
        deviceId: String = "",
        deviceName: String = "",
        appVersion: String = ""
    ): ApiResult<AuthUserSession> {
        val trimmedNick = nickname.trim().ifBlank { "Guest" }
        val (rev, endpoint, insecure) = synchronized(this) {
            Triple(authRevisionCounter.incrementAndGet(), baseUrl, allowInsecureHttp)
        }
        val body = JSONObject()
            .put("nickname", trimmedNick)
            .put("platform", "android")
            .put("deviceID", deviceId.ifBlank { standaloneDeviceId })
        if (deviceName.isNotBlank()) body.put("deviceName", deviceName)
        if (appVersion.isNotBlank()) body.put("appVersion", appVersion)

        return when (val res = sendPost(endpoint, OpenMeetingEndpoints.GUEST_LOGIN, body, authenticated = false, capturedRev = rev)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> {
                if (authRevisionCounter.get() != rev) return supersededFailure()
                val parsed = OpenMeetingJsonParsers.parseLoginSession(
                    data = res.data,
                    accountInput = "",
                    serverBaseUrl = endpoint,
                    registrationBaseUrl = endpoint,
                    allowInsecureHttp = insecure
                )?.copy(isGuest = true, isLocalOnlyGuest = false) ?: return ApiResult.Failure(
                    ApiError(
                        code = OpenMeetingErrorCodes.PARSE_ERROR,
                        message = AppStrings.get(S.net_err_login_missing_credentials),
                        layer = ApiFailureLayer.Parse
                    )
                )
                synchronized(this) {
                    if (authRevisionCounter.get() != rev) return supersededFailure()
                    setSession(parsed)
                }
                ApiResult.Success(parsed)
            }
        }
    }

    suspend fun refreshToken(
        refreshToken: String,
        deviceId: String,
        platform: String = "android"
    ): ApiResult<RefreshTokenResult> {
        val (rev, endpoint) = synchronized(this) {
            authRevisionCounter.get() to baseUrl
        }
        val body = JSONObject()
            .put("refreshToken", refreshToken)
            .put("deviceID", deviceId)
            .put("platform", platform)
        return when (val res = sendPost(
            endpointBaseUrl = endpoint,
            path = OpenMeetingEndpoints.REFRESH_TOKEN,
            body = body,
            authenticated = false,
            capturedRev = rev
        )) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> {
                val parsed = OpenMeetingJsonParsers.parseRefreshTokenResult(res.data)
                    ?: return ApiResult.Failure(
                        ApiError(
                            code = OpenMeetingErrorCodes.PARSE_ERROR,
                            message = AppStrings.get(S.net_err_parse_json_response),
                            layer = ApiFailureLayer.Parse
                        )
                    )
                ApiResult.Success(parsed)
            }
        }
    }

    suspend fun listUserSessions(): ApiResult<List<ActiveSessionInfo>> {
        val session = currentSession ?: return unauthenticatedFailure()
        return when (val res = sendPost(
            session.serverBaseUrl,
            OpenMeetingEndpoints.USER_SESSIONS,
            JSONObject(),
            sessionSnapshot = session
        )) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(
                OpenMeetingJsonParsers.parseActiveSessionArray(res.data.optJSONArray("sessions"))
            )
        }
    }

    suspend fun revokeSession(sessionId: String): ApiResult<Boolean> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject().put("sessionID", sessionId)
        return when (val res = sendPost(
            session.serverBaseUrl,
            OpenMeetingEndpoints.USER_REVOKE_SESSION,
            body,
            sessionSnapshot = session
        )) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(res.data.optBoolean("revoked", true))
        }
    }

    suspend fun registerUser(
        account: String,
        password: String,
        nickname: String,
        registrationBaseUrl: String = ""
    ): ApiResult<Unit> {
        val trimmedAccount = account.trim()
        if (trimmedAccount.isEmpty() || password.length < 6) {
            return ApiResult.Failure(
                ApiError(
                    code = OpenMeetingErrorCodes.INVALID_CREDENTIALS,
                    message = AppStrings.get(S.net_err_register_invalid_credentials),
                    layer = ApiFailureLayer.Policy
                )
            )
        }
        val endpoint = registrationBaseUrl.trim().ifBlank { baseUrl }
        val body = JSONObject()
            .put("account", trimmedAccount)
            .put("password", password)
            .put("nickname", nickname.trim().ifEmpty { trimmedAccount })
        return when (val res = sendPost(endpoint, OpenMeetingEndpoints.REGISTER, body, authenticated = false)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(Unit)
        }
    }

    suspend fun logout(expectedSession: AuthUserSession? = currentSession): ApiResult<Boolean> {
        val (rev, session) = synchronized(this) {
            if (currentSession !== expectedSession) return supersededFailure()
            authRevisionCounter.incrementAndGet() to (currentSession ?: return ApiResult.Success(true))
        }
        val body = JSONObject().put("userID", session.userId)
        val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.LOGOUT, body,
            capturedRev = rev, sessionSnapshot = session)
        synchronized(this) {
            if (authRevisionCounter.get() == rev && currentSession === session) setSession(null)
        }
        return when (res) {
            is ApiResult.Success -> ApiResult.Success(true)
            is ApiResult.Failure -> res
        }
    }

    suspend fun revokeDetachedSession(session: AuthUserSession): ApiResult<Boolean> {
        val body = JSONObject().put("userID", session.userId)
        val res = sendPost(
            endpointBaseUrl = session.serverBaseUrl,
            path = OpenMeetingEndpoints.LOGOUT,
            body = body,
            authenticated = true,
            sessionSnapshot = session,
            detachedTokenRevocation = true
        )
        return when (res) {
            is ApiResult.Success -> ApiResult.Success(true)
            is ApiResult.Failure -> res
        }
    }

    suspend fun createImmediateMeeting(
        title: String,
        durationSeconds: Long = 3600L,
        e2eeRequired: Boolean = false
    ): ApiResult<LiveKitAuthCredentials> {
        val session = currentSession ?: return unauthenticatedFailure()
        val nowSec = System.currentTimeMillis() / 1000L
        val definedInfo = JSONObject()
            .put("title", title.ifBlank { AppStrings.get(S.net_instant_meeting_title_format, session.displayName) })
            .put("scheduledTime", nowSec)
            .put("meetingDuration", durationSeconds)
            .put("password", "")
        val setting = JSONObject()
            .put("canParticipantsEnableCamera", true)
            .put("canParticipantsShareScreen", true)
            .put("canParticipantsUnmuteMicrophone", true)
            .put("disableCameraOnJoin", false)
            .put("disableMicrophoneOnJoin", false)
        val body = JSONObject()
            .put("creatorUserID", session.userId)
            .put("creatorDefinedMeetingInfo", definedInfo)
            .put("setting", setting)

        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.CREATE_IMMEDIATE_MEETING, body, sessionSnapshot = session, creationEncryption = e2eeRequired)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> {
                val creds = OpenMeetingJsonParsers.parseLiveKitCredentials(res.data)
                if (creds.meetingId.isBlank() || creds.url.isBlank() || creds.token.isBlank()) {
                    ApiResult.Failure(ApiError(OpenMeetingErrorCodes.PARSE_ERROR, AppStrings.get(S.net_err_instant_meeting_missing_livekit), layer = ApiFailureLayer.Parse))
                } else {
                    ApiResult.Success(creds)
                }
            }
        }
    }

    suspend fun joinMeetingAndGetToken(meetingId: String, password: String = ""): ApiResult<LiveKitAuthCredentials> {
        val (revision, session) = synchronized(this) {
            authRevisionCounter.get() to (currentSession ?: return unauthenticatedFailure())
        }
        val cleanId = normalizeMeetingId(meetingId)
        if (cleanId.isEmpty()) {
            return ApiResult.Failure(ApiError(OpenMeetingErrorCodes.INVALID_CREDENTIALS, AppStrings.get(S.net_err_invalid_meeting_id), layer = ApiFailureLayer.Policy))
        }
        val joinBody = JSONObject()
            .put("userID", session.userId)
            .put("meetingID", cleanId)
        if (password.isNotEmpty()) joinBody.put("password", password)

        val joinedPolicy = when (val joinRes = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.JOIN_MEETING,
            joinBody, capturedRev = revision, sessionSnapshot = session)) {
            is ApiResult.Failure -> return joinRes
            is ApiResult.Success -> {
                val joinCreds = OpenMeetingJsonParsers.parseLiveKitCredentials(joinRes.data, cleanId)
                if (joinCreds.url.isNotEmpty() && joinCreds.token.isNotEmpty()) {
                    return ApiResult.Success(joinCreds)
                }
                joinCreds.e2eeRequired
            }
        }

        val tokenBody = JSONObject()
            .put("meetingID", cleanId)
            .put("userID", session.userId)
        return when (val tokRes = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.GET_MEETING_TOKEN,
            tokenBody, capturedRev = revision, sessionSnapshot = session)) {
            is ApiResult.Failure -> tokRes
            is ApiResult.Success -> {
                val creds = OpenMeetingJsonParsers.parseLiveKitCredentials(tokRes.data, cleanId)
                if (creds.meetingId.isBlank() || creds.url.isBlank() || creds.token.isBlank()) {
                    ApiResult.Failure(ApiError(OpenMeetingErrorCodes.PARSE_ERROR, AppStrings.get(S.net_err_parse_room_credentials), layer = ApiFailureLayer.Parse))
                } else {
                    ApiResult.Success(creds.copy(e2eeRequired = mergeEncryptionRequirement(joinedPolicy, creds.e2eeRequired)))
                }
            }
        }
    }

    suspend fun requestRoomCaptionAgent(
        meetingId: String,
        forceTakeover: Boolean,
        targetLanguage: String = ""
    ): ApiResult<LiveKitAuthCredentials> {
        val session = currentSession ?: return unauthenticatedFailure()
        val cleanTarget = targetLanguage.trim()
        val translating = cleanTarget.isNotEmpty()
        val body = JSONObject().put("meetingID", meetingId).put("userID", session.userId)
            .put("role", if (translating) "translator" else "transcriber")
            .put("displayName", AppStrings.get(if (translating) S.net_agent_translator_name else S.net_agent_transcriber_name))
            .put("forceTakeover", forceTakeover)
        if (translating) {
            body.put("sourceLanguage", "auto").put("targetLanguage", cleanTarget)
        }
        return when (val result = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.REQUEST_AGENT_TOKEN,
            body, sessionSnapshot = session)) {
            is ApiResult.Failure -> result
            is ApiResult.Success -> {
                val data = result.data
                if (data.optBoolean("conflict")) {
                    return ApiResult.Failure(ApiError(200005, businessCode = 200005))
                }
                val liveKit = data.optJSONObject("liveKit")
                val url = liveKit?.optString("url").orEmpty()
                val token = liveKit?.optString("token").orEmpty()
                if (data.optString("meetingID", meetingId) != meetingId || url.isBlank() || token.isBlank()) {
                    return ApiResult.Failure(ApiError(OpenMeetingErrorCodes.PARSE_ERROR, layer = ApiFailureLayer.Parse))
                }
                ApiResult.Success(LiveKitAuthCredentials(url, token, meetingId))
            }
        }
    }

    suspend fun getMeetings(
        statuses: List<String> = listOf("In-Progress", "Scheduled")
    ): ApiResult<List<MeetingScheduleItem>> {
        val session = currentSession ?: return unauthenticatedFailure()
        val arr = JSONArray()
        statuses.forEach { arr.put(it) }
        val body = JSONObject()
            .put("userID", session.userId)
            .put("status", arr)

        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.GET_MEETINGS, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(OpenMeetingJsonParsers.parseMeetingList(res.data))
        }
    }

    suspend fun getMeeting(meetingId: String): ApiResult<MeetingScheduleItem> {
        val session = currentSession ?: return unauthenticatedFailure()
        val cleanId = normalizeMeetingId(meetingId)
        if (cleanId.isEmpty()) {
            return ApiResult.Failure(ApiError(OpenMeetingErrorCodes.INVALID_CREDENTIALS, AppStrings.get(S.net_err_invalid_meeting_id), layer = ApiFailureLayer.Policy))
        }
        val body = JSONObject()
            .put("meetingID", cleanId)
            .put("userID", session.userId)
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.GET_MEETING, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> {
                val detailObj = res.data.optJSONObject("meetingDetail") ?: JSONObject()
                val parsed = OpenMeetingJsonParsers.parseMeetingDetail(detailObj)
                    ?: return ApiResult.Failure(ApiError(OpenMeetingErrorCodes.PARSE_ERROR, AppStrings.get(S.net_err_parse_meeting_detail), layer = ApiFailureLayer.Parse))
                val resolvedState = if (parsed.e2eeState != E2eePolicyState.UNKNOWN) {
                    parsed.e2eeState
                } else {
                    OpenMeetingJsonParsers.parseExplicitE2eePolicyState(res.data)
                }
                ApiResult.Success(parsed.withE2eeState(resolvedState))
            }
        }
    }

    suspend fun bookMeeting(
        title: String,
        scheduledTimeSeconds: Long,
        durationSeconds: Long,
        password: String = "",
        timeZone: String = "Asia/Shanghai",
        inviteeUserIds: List<String> = emptyList(),
        repeatType: String = "None",
        e2eeRequired: Boolean = false,
        disableCameraOnJoin: Boolean? = null,
        disableMicrophoneOnJoin: Boolean? = null,
        allowEarlyJoin: Boolean? = null,
        repeatEndDateSeconds: Long = 0L,
        repeatTimes: Int = 0,
        repeatUnit: String = "",
        repeatInterval: Int = 0,
        repeatDaysOfWeek: List<Int> = emptyList()
    ): ApiResult<MeetingScheduleItem> {
        val session = currentSession ?: return unauthenticatedFailure()
        val cleanRepeat = repeatType.trim().ifBlank { "None" }
        val creatorInfo = JSONObject()
            .put("title", title.trim())
            .put("scheduledTime", scheduledTimeSeconds)
            .put("meetingDuration", durationSeconds)
            .put("password", password)
            .put("timeZone", timeZone)
        val setting = JSONObject()
            .put("canParticipantsEnableCamera", true)
            .put("canParticipantsUnmuteMicrophone", true)
            .put("canParticipantsShareScreen", true)
        disableCameraOnJoin?.let { setting.put("disableCameraOnJoin", it) }
        disableMicrophoneOnJoin?.let { setting.put("disableMicrophoneOnJoin", it) }
        allowEarlyJoin?.let { setting.put("canParticipantJoinMeetingEarly", it) }
        val daysArr = JSONArray().apply { repeatDaysOfWeek.forEach { put(it) } }
        val effectiveInterval = if (cleanRepeat.equals("None", ignoreCase = true)) 0 else repeatInterval.coerceAtLeast(1)
        val repeatInfo = JSONObject()
            .put("endDate", repeatEndDateSeconds.coerceAtLeast(0L))
            .put("repeatTimes", repeatTimes.coerceAtLeast(0))
            .put("repeatType", cleanRepeat)
            .put("uintType", repeatUnit.trim())
            .put("interval", effectiveInterval)
            .put("repeatDaysOfWeek", daysArr)

        val body = JSONObject()
            .put("creatorUserID", session.userId)
            .put("creatorDefinedMeetingInfo", creatorInfo)
            .put("setting", setting)
            .put("repeatInfo", repeatInfo)
        if (inviteeUserIds.isNotEmpty()) {
            val arr = JSONArray()
            inviteeUserIds.forEach { if (it.isNotBlank()) arr.put(it.trim()) }
            body.put("inviteeUserIDs", arr)
        }

        return when (val res = sendPost(
            session.serverBaseUrl,
            OpenMeetingEndpoints.BOOK_MEETING,
            body,
            sessionSnapshot = session,
            creationEncryption = e2eeRequired
        )) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> {
                val detailObj = res.data.optJSONObject("detail") ?: JSONObject()
                val parsed = OpenMeetingJsonParsers.parseMeetingDetail(detailObj)
                    ?: return ApiResult.Failure(ApiError(OpenMeetingErrorCodes.PARSE_ERROR, AppStrings.get(S.net_err_parse_booking_response), layer = ApiFailureLayer.Parse))
                val resolvedState = if (parsed.e2eeState != E2eePolicyState.UNKNOWN) {
                    parsed.e2eeState
                } else {
                    OpenMeetingJsonParsers.parseExplicitE2eePolicyState(res.data)
                }
                ApiResult.Success(parsed.withE2eeState(resolvedState))
            }
        }
    }

    suspend fun updateMeeting(
        meetingId: String,
        title: String? = null,
        scheduledTimeSeconds: Long? = null,
        durationSeconds: Long? = null,
        password: String? = null,
        timeZone: String? = null,
        repeatType: String? = null,
        inviteeUserIds: List<String>? = null,
        disableCameraOnJoin: Boolean? = null,
        disableMicrophoneOnJoin: Boolean? = null,
        allowEarlyJoin: Boolean? = null,
        repeatEndDateSeconds: Long = 0L,
        repeatTimes: Int = 0,
        repeatUnit: String = "",
        repeatInterval: Int = 0,
        repeatDaysOfWeek: List<Int> = emptyList()
    ): ApiResult<Boolean> {
        val session = currentSession ?: return unauthenticatedFailure()
        val cleanId = normalizeMeetingId(meetingId)
        if (cleanId.isEmpty()) {
            return ApiResult.Failure(ApiError(OpenMeetingErrorCodes.INVALID_CREDENTIALS, AppStrings.get(S.net_err_invalid_meeting_id), layer = ApiFailureLayer.Policy))
        }
        val body = JSONObject()
            .put("meetingID", cleanId)
            .put("updatingUserID", session.userId)
        title?.let { body.put("title", it.trim()) }
        scheduledTimeSeconds?.let { body.put("scheduledTime", it) }
        durationSeconds?.let { body.put("meetingDuration", it) }
        password?.let { body.put("password", it) }
        timeZone?.let { body.put("timeZone", it) }
        disableCameraOnJoin?.let { body.put("disableCameraOnJoin", it) }
        disableMicrophoneOnJoin?.let { body.put("disableMicrophoneOnJoin", it) }
        allowEarlyJoin?.let { body.put("canParticipantJoinMeetingEarly", it) }
        repeatType?.let { raw ->
            val cleanRepeat = raw.trim().ifBlank { "None" }
            val daysArr = JSONArray().apply { repeatDaysOfWeek.forEach { put(it) } }
            val effectiveInterval = if (cleanRepeat.equals("None", ignoreCase = true)) 0 else repeatInterval.coerceAtLeast(1)
            body.put(
                "repeatInfo",
                JSONObject()
                    .put("endDate", repeatEndDateSeconds.coerceAtLeast(0L))
                    .put("repeatTimes", repeatTimes.coerceAtLeast(0))
                    .put("repeatType", cleanRepeat)
                    .put("uintType", repeatUnit.trim())
                    .put("interval", effectiveInterval)
                    .put("repeatDaysOfWeek", daysArr)
            )
        }
        inviteeUserIds?.let { list ->
            val arr = JSONArray()
            list.forEach { if (it.isNotBlank()) arr.put(it.trim()) }
            body.put("inviteeUserIDs", arr)
        }
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.UPDATE_MEETING, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(true)
        }
    }

    suspend fun cancelMeeting(meetingId: String): ApiResult<Boolean> =
        cancelOrEndMeeting(meetingId, endAll = false)

    suspend fun cancelOrEndMeeting(meetingId: String, endAll: Boolean): ApiResult<Boolean> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject()
            .put("meetingID", meetingId)
            .put("userID", session.userId)
            .put("endType", if (endAll) 1 else 0)
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.END_MEETING, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(true)
        }
    }

    suspend fun leaveMeeting(meetingId: String): ApiResult<Boolean> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject()
            .put("meetingID", meetingId)
            .put("userID", session.userId)
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.LEAVE_MEETING, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(true)
        }
    }

    suspend fun setMeetingHost(meetingId: String, hostUserId: String): ApiResult<Boolean> {
        val session = currentSession ?: return unauthenticatedFailure()
        val cleanMeeting = normalizeMeetingId(meetingId)
        val cleanHost = hostUserId.trim()
        if (cleanMeeting.isEmpty() || cleanHost.isEmpty()) {
            return ApiResult.Failure(ApiError(OpenMeetingErrorCodes.INVALID_CREDENTIALS, AppStrings.get(S.net_err_invalid_meeting_or_host), layer = ApiFailureLayer.Policy))
        }
        val body = JSONObject()
            .put("meetingID", cleanMeeting)
            .put("userID", session.userId)
            .put("hostUserID", cleanHost)
            .put("coHostUserIDs", JSONArray())
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.SET_MEETING_HOST, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(true)
        }
    }

    suspend fun removeParticipants(meetingId: String, participantUserIds: List<String>): ApiResult<Boolean> {
        val session = currentSession ?: return unauthenticatedFailure()
        val cleanMeeting = normalizeMeetingId(meetingId)
        val targets = participantUserIds.map { it.trim() }.filter { it.isNotEmpty() }.distinct()
        if (cleanMeeting.isEmpty() || targets.isEmpty()) {
            return ApiResult.Failure(ApiError(OpenMeetingErrorCodes.INVALID_CREDENTIALS, AppStrings.get(S.net_err_missing_remove_targets), layer = ApiFailureLayer.Policy))
        }
        val body = JSONObject()
            .put("meetingID", cleanMeeting)
            .put("userID", session.userId)
            .put("participantUserIDs", JSONArray(targets))
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.REMOVE_PARTICIPANTS, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> {
                val failed = res.data.optJSONArray("failedUserIDList")
                if (failed != null && failed.length() > 0) {
                    ApiResult.Failure(ApiError(OpenMeetingErrorCodes.NETWORK_ERROR, AppStrings.get(S.net_err_server_remove_participants_failed), layer = ApiFailureLayer.Business))
                } else {
                    ApiResult.Success(true)
                }
            }
        }
    }

    suspend fun syncContactSnapshot(updatedAfterMs: Long = 0L): ApiResult<ContactSnapshotData> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject()
        if (updatedAfterMs > 0L) body.put("updatedAfterMs", updatedAfterMs)
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.CONTACT_SYNC_SNAPSHOT, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(OpenMeetingJsonParsers.parseContactSnapshot(res.data))
        }
    }

    suspend fun listContactRequests(limit: Int = 50): ApiResult<List<ContactRequestUi>> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject().put("limit", limit)
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.CONTACT_LIST_REQUESTS, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(OpenMeetingJsonParsers.parseContactRequests(res.data))
        }
    }

    suspend fun sendContactRequest(toUserId: String, greeting: String = ""): ApiResult<Boolean> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject().put("toUserID", toUserId)
        if (greeting.isNotBlank()) body.put("greeting", greeting)
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.CONTACT_SEND_REQUEST, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(true)
        }
    }

    suspend fun handleContactRequest(requestId: String, accept: Boolean): ApiResult<Boolean> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject()
            .put("requestID", requestId)
            .put("accept", accept)
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.CONTACT_HANDLE_REQUEST, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(true)
        }
    }

    suspend fun getUserProfile(targetUserId: String = ""): ApiResult<UserProfileDetail> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject().put("targetUserID", targetUserId.trim().ifBlank { session.userId })
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.USER_GET_PROFILE, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(OpenMeetingJsonParsers.parseUserProfileDetail(res.data))
        }
    }

    suspend fun updateUserProfile(
        nickname: String? = null,
        signature: String? = null,
        email: String? = null,
        phone: String? = null
    ): ApiResult<UserProfileDetail> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject()
        nickname?.let { body.put("nickname", it) }
        signature?.let { body.put("signature", it) }
        email?.let { body.put("email", it) }
        phone?.let { body.put("phone", it) }
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.USER_UPDATE_PROFILE, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> {
                val detail = OpenMeetingJsonParsers.parseUserProfileDetail(res.data)
                if (detail.nickname.isNotBlank() && currentSession?.userId == detail.userId) {
                    currentSession = currentSession?.copy(nickname = detail.nickname)
                }
                ApiResult.Success(detail)
            }
        }
    }

    suspend fun updateUserPassword(
        currentPassword: String,
        newPassword: String
    ): ApiResult<Boolean> {
        val session = currentSession ?: return unauthenticatedFailure()
        val validation = ProtocolNative.validatePasswordUpdate(currentPassword, newPassword, newPassword)
        if (validation != ProtocolNative.PASSWORD_UPDATE_OK) {
            val msg = when (validation) {
                ProtocolNative.PASSWORD_UPDATE_CURRENT_REQUIRED -> AppStrings.get(S.net_pwd_err_current_required)
                ProtocolNative.PASSWORD_UPDATE_NEW_LENGTH -> AppStrings.get(S.net_pwd_err_length)
                ProtocolNative.PASSWORD_UPDATE_CONFIRM_MISMATCH -> AppStrings.get(S.net_pwd_err_mismatch)
                else -> AppStrings.get(S.net_pwd_err_same_as_current)
            }
            return ApiResult.Failure(
                ApiError(OpenMeetingErrorCodes.INVALID_CREDENTIALS, msg, layer = ApiFailureLayer.Policy)
            )
        }
        val body = JSONObject()
            .put("userID", session.userId)
            .put("currentPassword", currentPassword)
            .put("password", newPassword)
        return when (val res = sendPost(
            session.serverBaseUrl,
            OpenMeetingEndpoints.USER_UPDATE_PASSWORD,
            body,
            sessionSnapshot = session
        )) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(true)
        }
    }

    suspend fun upsertContactRelation(
        targetUserId: String,
        remark: String? = null,
        isFavorite: Boolean? = null,
        isBlocked: Boolean? = null,
        groupIds: List<String>? = null
    ): ApiResult<Boolean> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject().put("targetUserID", targetUserId.trim())
        remark?.let { body.put("remark", it) }
        isFavorite?.let { body.put("isFavorite", it) }
        isBlocked?.let { body.put("isBlocked", it) }
        groupIds?.let { list ->
            val arr = JSONArray()
            list.forEach { if (it.isNotBlank()) arr.put(it.trim()) }
            body.put("groupIDs", arr)
            body.put("hasGroupIDs", true)
        }
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.CONTACT_UPSERT_RELATION, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(true)
        }
    }

    suspend fun upsertContactFavorite(targetUserId: String, isFavorite: Boolean): ApiResult<Boolean> =
        upsertContactRelation(targetUserId = targetUserId, isFavorite = isFavorite)

    suspend fun removeContactRelation(targetUserId: String): ApiResult<Boolean> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject().put("targetUserID", targetUserId.trim())
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.CONTACT_REMOVE_RELATION, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(true)
        }
    }

    suspend fun manageContactGroup(
        action: String,
        groupId: String = "",
        name: String = "",
        sortOrder: Int = 0
    ): ApiResult<List<ContactGroupUi>> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject()
            .put("action", action)
            .put("sortOrder", sortOrder)
        if (groupId.isNotBlank()) body.put("groupID", groupId.trim())
        if (name.isNotBlank()) body.put("name", name.trim())
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.CONTACT_MANAGE_GROUP, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(OpenMeetingJsonParsers.parseManageContactGroupResponse(res.data))
        }
    }

    suspend fun getOrgTree(clientVersion: Long = 0L): ApiResult<OrgTreeData> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject()
        if (clientVersion > 0L) body.put("clientVersion", clientVersion)
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.DIRECTORY_GET_ORG_TREE, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(OpenMeetingJsonParsers.parseOrgTree(res.data))
        }
    }

    suspend fun getDeptMembersPage(deptId: String, offset: Long = 0L, limit: Long = 100L): ApiResult<DeptMembersPage> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject()
            .put("deptID", deptId)
            .put("offset", offset)
            .put("limit", limit)
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.DIRECTORY_GET_DEPT_MEMBERS, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(OpenMeetingJsonParsers.parseDeptMembersPage(res.data))
        }
    }

    suspend fun getDeptMembers(deptId: String, offset: Long = 0L, limit: Long = 100L): ApiResult<List<ContactUi>> =
        when (val res = getDeptMembersPage(deptId, offset, limit)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(res.data.members)
        }

    suspend fun searchDirectory(
        keyword: String,
        deptId: String = "",
        offset: Long = 0L,
        limit: Long = 30L
    ): ApiResult<List<ContactUi>> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject()
            .put("keyword", keyword)
            .put("offset", offset)
            .put("limit", limit)
        if (deptId.isNotBlank()) body.put("deptID", deptId)
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.DIRECTORY_SEARCH, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(OpenMeetingJsonParsers.parseDirectoryUsers(res.data))
        }
    }

    suspend fun startCall(
        calleeUserId: String,
        mode: CallMode = CallMode.Direct,
        mediaType: CallMediaType = CallMediaType.Video,
        meetingId: String = "",
        e2eeRequired: Boolean = false,
        keyOffer: String = "",
        keyRoomSid: String = "",
    ): ApiResult<CallSessionUi> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject()
            .put("calleeUserID", calleeUserId)
            .put("mode", mode.wire)
            .put("mediaType", mediaType.wire)
        if (meetingId.isNotBlank()) body.put("meetingID", meetingId)
        if (e2eeRequired) body.put("e2eeRequired", true)
        if (keyOffer.isNotEmpty()) body.put("keyOffer", keyOffer).put("keyRoomSID", keyRoomSid)

        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.CALL_START, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> {
                val sessObj = res.data.optJSONObject("session") ?: JSONObject()
                ApiResult.Success(OpenMeetingJsonParsers.parseCallSession(sessObj))
            }
        }
    }

    suspend fun acceptCall(callId: String): ApiResult<CallAcceptedPayload> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject().put("callID", callId)
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.CALL_ACCEPT, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(OpenMeetingJsonParsers.parseAcceptCallResponse(res.data))
        }
    }

    suspend fun advanceInviteKey(callId: String, step: String, message: String? = null, proof: String? = null): ApiResult<InviteKeySignal> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject().put("callID", callId).put("keyStep", step)
        if (message != null) body.put("keyMessage", message)
        if (proof != null) body.put("keyProof", proof)
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.CALL_ACCEPT, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> {
                val state = res.data.optJSONObject("keyState")
                ApiResult.Success(InviteKeySignal(state?.optString("step").orEmpty(),
                    state?.optString("message").orEmpty(), state?.optString("proof").orEmpty()))
            }
        }
    }

    suspend fun rejectCall(callId: String, reason: String = "declined"): ApiResult<Boolean> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject().put("callID", callId)
        if (reason.isNotBlank()) body.put("reason", reason)
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.CALL_REJECT, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(true)
        }
    }

    suspend fun cancelCall(callId: String, reason: String = "cancelled"): ApiResult<Boolean> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject().put("callID", callId)
        if (reason.isNotBlank()) body.put("reason", reason)
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.CALL_CANCEL, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(true)
        }
    }

    suspend fun getActiveIncomingCall(): ApiResult<CallSessionUi?> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject()
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.CALL_ACTIVE, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> {
                val sessObj = res.data.optJSONObject("session")
                if (sessObj == null || sessObj.safeString("callID").isBlank()) {
                    ApiResult.Success(null)
                } else {
                    ApiResult.Success(OpenMeetingJsonParsers.parseCallSession(sessObj))
                }
            }
        }
    }

    suspend fun registerPushToken(
        deviceId: String,
        provider: String,
        token: String,
        appId: String,
        platform: String = "android",
        sandbox: Boolean = false
    ): ApiResult<Boolean> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject()
            .put("userID", session.userId)
            .put("deviceID", deviceId)
            .put("platform", platform)
            .put("provider", provider)
            .put("token", token)
        if (appId.isNotBlank()) body.put("appID", appId)
        if (sandbox) body.put("sandbox", true)
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.USER_REGISTER_PUSH_TOKEN, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(true)
        }
    }

    suspend fun unregisterPushToken(deviceId: String, provider: String = ""): ApiResult<Boolean> {
        val session = currentSession ?: return unauthenticatedFailure()
        val body = JSONObject()
            .put("userID", session.userId)
            .put("deviceID", deviceId)
        if (provider.isNotBlank()) body.put("provider", provider)
        return when (val res = sendPost(session.serverBaseUrl, OpenMeetingEndpoints.USER_UNREGISTER_PUSH_TOKEN, body, sessionSnapshot = session)) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(true)
        }
    }

    suspend fun unregisterDetachedPushToken(
        session: AuthUserSession,
        deviceId: String,
        provider: String = ""
    ): ApiResult<Boolean> {
        val body = JSONObject()
            .put("userID", session.userId)
            .put("deviceID", deviceId)
        if (provider.isNotBlank()) body.put("provider", provider)
        return when (val res = sendPost(
            endpointBaseUrl = session.serverBaseUrl,
            path = OpenMeetingEndpoints.USER_UNREGISTER_PUSH_TOKEN,
            body = body,
            authenticated = true,
            sessionSnapshot = session,
            detachedTokenRevocation = true
        )) {
            is ApiResult.Failure -> res
            is ApiResult.Success -> ApiResult.Success(true)
        }
    }

    private fun unauthenticatedFailure(): ApiResult.Failure =
        ApiResult.Failure(ApiError(code = 1502, message = AppStrings.get(S.net_err_not_logged_in), layer = ApiFailureLayer.Policy))

    private fun supersededFailure() = ApiResult.Failure(
        ApiError(OpenMeetingErrorCodes.REQUEST_SUPERSEDED, AppStrings.get(S.net_err_request_superseded), layer = ApiFailureLayer.Policy)
    )

    @Synchronized
    private fun requestIsCurrent(revision: Long, authenticated: Boolean, session: AuthUserSession?): Boolean =
        revision == authRevisionCounter.get() && (!authenticated || currentSession === session)

    @Synchronized
    private fun claimCredentialRejection(revision: Long, session: AuthUserSession?): Boolean {
        if (!requestIsCurrent(revision, true, session) || credentialRejectedRevision == revision) return false
        credentialRejectedRevision = revision
        return true
    }

    private suspend fun sendPost(
        endpointBaseUrl: String,
        path: String,
        body: JSONObject,
        authenticated: Boolean = true,
        capturedRev: Long = authRevisionCounter.get(),
        sessionSnapshot: AuthUserSession? = currentSession,
        creationEncryption: Boolean? = null,
        detachedTokenRevocation: Boolean = false
    ): ApiResult<JSONObject> = withContext(Dispatchers.IO) {
        if (!detachedTokenRevocation && !requestIsCurrent(capturedRev, authenticated, sessionSnapshot)) {
            return@withContext supersededFailure()
        }
        if (authenticated && (sessionSnapshot?.token.isNullOrEmpty() ||
            sessionSnapshot?.serverBaseUrl?.trimEnd('/') != endpointBaseUrl.trimEnd('/'))
        ) return@withContext unauthenticatedFailure()
        val effectiveAllowInsecure = if (detachedTokenRevocation) {
            sessionSnapshot?.allowInsecureHttp == true
        } else {
            allowInsecureHttp
        }
        val baseEval = if (endpointBaseUrl.isEmpty() &&
            !detachedTokenRevocation &&
            configuredEndpointEval.status == ServiceEndpointStatus.InsecureTransportBlocked
        ) {
            configuredEndpointEval
        } else {
            ServiceEndpointPolicy.evaluate(endpointBaseUrl, effectiveAllowInsecure)
        }
        val internalPath = path.startsWith('/') && !path.startsWith("//") && !path.contains('?') && !path.contains('#')
        val fullUrl = if (internalPath && baseEval.requestAllowed) baseEval.canonicalUrl + path else ""
        val targetEval = ServiceEndpointPolicy.evaluate(fullUrl, effectiveAllowInsecure)

        if (!ServiceEndpointPolicy.isSameOrigin(baseEval, targetEval)) {
            val code = if (baseEval.status == ServiceEndpointStatus.InsecureTransportBlocked ||
                targetEval.status == ServiceEndpointStatus.InsecureTransportBlocked
            ) {
                OpenMeetingErrorCodes.INSECURE_TRANSPORT
            } else {
                OpenMeetingErrorCodes.INVALID_SERVICE_URL
            }
            val msg = if (code == OpenMeetingErrorCodes.INSECURE_TRANSPORT) {
                AppStrings.get(S.net_endpoint_insecure_blocked)
            } else {
                AppStrings.get(S.net_err_invalid_server_url)
            }
            return@withContext ApiResult.Failure(ApiError(code = code, message = msg, layer = ApiFailureLayer.Policy))
        }

        var opId = System.currentTimeMillis().toString()
        var effectiveSession = sessionSnapshot
        var currentAuthToken = if (authenticated) effectiveSession?.token.orEmpty() else ""
        val bodyBytes = body.toString().toRequestBody(JSON_MEDIA_TYPE)
        // The application loop owns replay. Prevent OkHttp follow-ups from
        // sending a POST again even when a gateway requests an immediate retry.
        fun buildOneShotPayload(): RequestBody = object : RequestBody() {
            override fun contentType() = bodyBytes.contentType()
            override fun contentLength() = bodyBytes.contentLength()
            override fun isOneShot() = true
            override fun writeTo(sink: BufferedSink) = bodyBytes.writeTo(sink)
        }
        val retryable = AuthRequestPolicy.canRetry(path)
        val maxAttempts = if (retryable) 2 else 1
        var attempt = 1
        var replayedAfterRefresh = false

        var lastError: ApiError? = null
        while (attempt <= maxAttempts) {
            if (!detachedTokenRevocation && !requestIsCurrent(capturedRev, authenticated, effectiveSession))
                return@withContext supersededFailure()
            var responseStarted = false
            val reqBuilder = Request.Builder()
                .url(targetEval.canonicalUrl)
                .post(buildOneShotPayload())
                .header("Content-Type", "application/json")
                .header("operationID", opId)
            creationEncryption?.let { reqBuilder.header("X-Meeting-E2EE-Required", it.toString()) }
            if (authenticated && currentAuthToken.isNotEmpty()) {
                reqBuilder.header("token", currentAuthToken)
            }

            var refreshAndReplayErr: ApiError? = null
            try {
                client.newCall(reqBuilder.build()).execute().use { resp ->
                    responseStarted = true
                    val httpCode = resp.code
                    if (!detachedTokenRevocation && !requestIsCurrent(capturedRev, authenticated, effectiveSession))
                        return@withContext supersededFailure()

                    if (httpCode in 300..399) {
                        return@withContext ApiResult.Failure(
                            ApiError(
                                code = OpenMeetingErrorCodes.REDIRECT_REJECTED,
                                message = AppStrings.get(S.net_err_redirect_rejected, httpCode),
                                httpStatus = httpCode,
                                layer = ApiFailureLayer.Http,
                                operationId = opId
                            )
                        )
                    }

                    val respBody = resp.body
                    if (respBody != null && respBody.source().request(4L * 1024 * 1024 + 1)) {
                        return@withContext ApiResult.Failure(ApiError(
                            OpenMeetingErrorCodes.RESPONSE_TOO_LARGE, AppStrings.get(S.net_err_response_too_large),
                            httpStatus = httpCode, layer = ApiFailureLayer.Http, operationId = opId
                        ))
                    }
                    val rawBody = respBody?.string().orEmpty()
                    if (!detachedTokenRevocation && !requestIsCurrent(capturedRev, authenticated, effectiveSession))
                        return@withContext supersededFailure()

                    val parsedRoot = runCatchingLogged(LOG_TAG, "parseHttpResponseJson") { JSONObject(rawBody) }.getOrNull()
                    if (parsedRoot != null) {
                        val errCode = if (parsedRoot.has("errCode") && !parsedRoot.isNull("errCode")) {
                            parsedRoot.optInt("errCode", -1)
                        } else {
                            -1
                        }
                        val errMsg = parsedRoot.safeString("errMsg")
                        val dataObj = parsedRoot.optJSONObject("data") ?: JSONObject()

                        if (errCode == 0 && resp.isSuccessful) {
                            return@withContext ApiResult.Success(dataObj)
                        }
                        if (errMsg.isNotEmpty() || errCode != -1) {
                            val effectiveCode = if (errCode != -1) errCode else OpenMeetingErrorCodes.NETWORK_ERROR
                            val apiErr = ApiError(
                                code = effectiveCode,
                                message = errMsg.ifBlank { AppStrings.get(S.net_err_request_failed_code, effectiveCode) },
                                httpStatus = httpCode,
                                businessCode = errCode,
                                layer = if (errCode != -1) ApiFailureLayer.Business else ApiFailureLayer.Network,
                                operationId = opId
                            )
                            val rejV2 = AuthRequestPolicy.classifyV2(httpCode, effectiveCode, "")
                            val canReplay = !detachedTokenRevocation && authenticated && !replayedAfterRefresh &&
                                onTokenRefreshNeeded != null && AuthRequestPolicy.canReplayAfterRefresh(path)
                            val recoveryAction = AuthRequestPolicy.decideRecoveryAction(rejV2, false, canReplay)
                            if (recoveryAction == SessionRecoveryAction.SilentRefreshAndReplay) {
                                refreshAndReplayErr = apiErr
                            } else {
                                val legacyRejection = AuthRequestPolicy.rejection(errCode)
                                if (!detachedTokenRevocation && authenticated &&
                                    effectiveSession?.effectiveIsLocalOnlyGuest != true &&
                                    rejV2 != CredentialRejectionV2.None &&
                                    rejV2 != CredentialRejectionV2.TransientBackendUnavailable &&
                                    currentAuthToken.isNotEmpty() &&
                                    claimCredentialRejection(capturedRev, effectiveSession)
                                ) {
                                    onCredentialRejectedV2?.invoke(capturedRev, rejV2)
                                    if (legacyRejection != CredentialRejection.None) {
                                        onCredentialRejected?.invoke(capturedRev, legacyRejection)
                                    }
                                    onTokenExpired?.invoke(capturedRev)
                                }
                                return@withContext ApiResult.Failure(apiErr)
                            }
                        }
                    }

                    if (refreshAndReplayErr == null && !resp.isSuccessful) {
                        val apiErr = ApiError(
                            code = OpenMeetingErrorCodes.NETWORK_ERROR,
                            message = AppStrings.get(S.net_err_http_service_error, httpCode),
                            httpStatus = httpCode,
                            layer = ApiFailureLayer.Http,
                            operationId = opId
                        )
                        val rejV2 = AuthRequestPolicy.classifyV2(httpCode, 0, "")
                        val canReplay = !detachedTokenRevocation && authenticated && !replayedAfterRefresh &&
                            onTokenRefreshNeeded != null && AuthRequestPolicy.canReplayAfterRefresh(path)
                        if (AuthRequestPolicy.decideRecoveryAction(rejV2, false, canReplay) == SessionRecoveryAction.SilentRefreshAndReplay) {
                            refreshAndReplayErr = apiErr
                        } else {
                            return@withContext ApiResult.Failure(apiErr)
                        }
                    }

                    if (refreshAndReplayErr == null) {
                        return@withContext ApiResult.Failure(
                            ApiError(
                                code = OpenMeetingErrorCodes.PARSE_ERROR,
                                message = AppStrings.get(S.net_err_parse_json_response),
                                httpStatus = httpCode,
                                layer = ApiFailureLayer.Parse,
                                operationId = opId
                            )
                        )
                    }
                }
            } catch (ioe: IOException) {
                CohavoraLog.w(LOG_TAG, "sendPostIo:$path", ioe)
                if (!detachedTokenRevocation && !requestIsCurrent(capturedRev, authenticated, effectiveSession))
                    return@withContext supersededFailure()
                lastError = ApiError(
                    code = OpenMeetingErrorCodes.NETWORK_ERROR,
                    message = ioe.message ?: AppStrings.get(S.net_err_network_connect_failed),
                    layer = ApiFailureLayer.Network,
                    operationId = opId
                )
                val transient = isTransientBeforeResponse(ioe)
                if (!responseStarted && transient) {
                    client.connectionPool.evictAll()
                }
                if (attempt < maxAttempts && !responseStarted && transient) {
                    if (retryDelayMs > 0L) kotlinx.coroutines.delay(retryDelayMs)
                    attempt++
                    continue
                }
                break
            }

            val replayErr = refreshAndReplayErr
            if (replayErr != null) {
                val handler = onTokenRefreshNeeded
                if (handler != null) {
                    when (val outcome = handler.invoke(currentAuthToken)) {
                        is TokenRefreshOutcome.Refreshed -> {
                            val updatedSession = synchronized(this@OpenMeetingHttpClient) {
                                if (authRevisionCounter.get() != capturedRev) null else currentSession
                            }
                            if (updatedSession != null && outcome.newToken.isNotEmpty()) {
                                replayedAfterRefresh = true
                                effectiveSession = updatedSession
                                currentAuthToken = outcome.newToken
                                opId = System.currentTimeMillis().toString()
                                attempt = 1
                                continue
                            }
                            return@withContext supersededFailure()
                        }
                        TokenRefreshOutcome.TransientFailure,
                        TokenRefreshOutcome.TerminalFailure -> return@withContext ApiResult.Failure(replayErr)
                    }
                }
                return@withContext ApiResult.Failure(replayErr)
            }
            attempt++
        }

        ApiResult.Failure(lastError ?: ApiError(OpenMeetingErrorCodes.NETWORK_ERROR, AppStrings.get(S.net_err_network_request_failed), layer = ApiFailureLayer.Network))
    }

    private fun isTransientBeforeResponse(ioe: IOException): Boolean {
        var cur: Throwable? = ioe
        var depth = 0
        while (cur != null && depth < 4) {
            when (cur) {
                is ConnectException, is NoRouteToHostException -> return false
                is SocketTimeoutException, is SocketException, is EOFException -> return true
            }
            cur = cur.cause
            depth++
        }
        return ioe.message?.contains("unexpected end of stream", ignoreCase = true) == true
    }

    private companion object {
        const val LOG_TAG = "OpenMeetingHttpClient"
        val JSON_MEDIA_TYPE = "application/json; charset=utf-8".toMediaType()

    }
}
