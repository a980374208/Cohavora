// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.util.Base64
import com.cohavora.android.push.PushWakeEventKind
import com.cohavora.android.push.PushWakeSignal
import com.cohavora.core.media.MeetingRoomEngine
import com.cohavora.core.model.ApiError
import com.cohavora.core.model.ApiResult
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.CallAcceptedPayload
import com.cohavora.core.model.CallMediaType
import com.cohavora.core.model.CallMode
import com.cohavora.core.model.CallSessionUi
import com.cohavora.core.model.LiveKitAuthCredentials
import com.cohavora.core.network.CallInviteCoordinatorBridge
import com.cohavora.core.network.MeetingCatalogCoordinatorBridge
import com.cohavora.core.network.OpenMeetingHttpClient
import com.cohavora.core.network.UserEventStreamClient
import com.cohavora.core.storage.AppSettingsStore
import com.cohavora.kernel.CallInviteNative
import com.cohavora.kernel.CohavoraLog
import com.cohavora.kernel.KernelV1
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONObject

internal fun resolveCallJoinMediaDefaults(
    mode: CallMode?,
    mediaType: CallMediaType?,
    defaultMicOn: Boolean,
    defaultCamOn: Boolean,
): Pair<Boolean, Boolean> = when (mode) {
    CallMode.MeetingInvite -> defaultMicOn to defaultCamOn
    CallMode.Unknown -> false to false
    CallMode.Direct -> true to (mediaType == null || mediaType == CallMediaType.Video)
    null -> defaultMicOn to (if (mediaType == CallMediaType.Audio) false else defaultCamOn)
}

/**
 * Domain coordinator for 1v1 call invitation signaling, ringing timeouts,
 * accepted-call LiveKit room handoff, and push wake call signals.
 */
internal class CallSignalingCoordinator(
    private val sessionScopeProvider: () -> CoroutineScope,
    private val mainDispatcher: CoroutineDispatcher,
    private val httpClient: OpenMeetingHttpClient,
    private val eventStream: UserEventStreamClient,
    private val settingsStore: AppSettingsStore,
    private val meetingEngine: MeetingRoomEngine,
    private val catalogCoordinator: MeetingCatalogCoordinatorBridge,
    private val uiStateProvider: () -> AppSessionUiState,
    private val updateUiState: ((AppSessionUiState) -> AppSessionUiState) -> Unit,
    private val formatApiError: (String, ApiError) -> String,
    private val formatMeetingCode: (String) -> String,
    private val copyMeetingKey: () -> ByteArray?,
    private val startRealMeetingWithCredentials: (
        credentials: LiveKitAuthCredentials,
        title: String,
        code: String,
        mediaType: CallMediaType?,
        encryptionRequired: Boolean?,
        confirmedKey: ByteArray?,
        callMode: CallMode?,
    ) -> String?,
    private val canAutoResumeForPush: () -> Boolean,
    private val resumeSavedSessionAutomatic: () -> Unit,
) {
    private val callCoordinator = CallInviteCoordinatorBridge()
    private val earlyAcceptedPayloads = HashMap<String, CallAcceptedPayload>()
    private var callTimeoutJob: Job? = null

    private inline fun <T> runSuspendLogged(op: String, block: () -> T): Result<T> = try {
        Result.success(block())
    } catch (e: CancellationException) {
        throw e
    } catch (t: Throwable) {
        CohavoraLog.w(TAG, op, t)
        Result.failure(t)
    }

    fun resetForAuthGeneration(authRev: Long) {
        callTimeoutJob?.cancel()
        callTimeoutJob = null
        earlyAcceptedPayloads.clear()
        callCoordinator.setAuthGeneration(authRev)
    }

    fun startDirectCall(
        calleeUserId: String,
        mediaType: CallMediaType,
        displayNameOverride: String? = null,
        onOutcome: ((Boolean, String) -> Unit)? = null,
    ) {
        if (mediaType == CallMediaType.Unknown) {
            val message = AppStrings.get(S.app_unsupported_call)
            updateUiState { it.copy(statusMessage = message, statusIsError = true) }
            onOutcome?.invoke(false, message)
            return
        }
        val cleanCalleeId = calleeUserId.trim()
        val st = uiStateProvider()
        val callee = st.contacts.firstOrNull { it.userId == cleanCalleeId }
            ?: st.directoryResults.firstOrNull { it.userId == cleanCalleeId }
        val calleeName = displayNameOverride?.trim()?.takeIf { it.isNotEmpty() }
            ?: callee?.name
            ?: cleanCalleeId

        val authRev = httpClient.currentAuthRevision()
        val localInMeeting = st.activeMeetingId.isNotEmpty() || meetingEngine.uiState.value.hasActiveMeeting
        val callerId = st.currentUser?.userId
        if (callerId == null) {
            onOutcome?.invoke(false, AppStrings.get(S.app_assistant_session_stale))
            return
        }
        val beginPlan = callCoordinator.beginOutgoing(authRev, callerId, cleanCalleeId, localInMeeting)
        if (!beginPlan.accepted) {
            val blockedMsg = AppStrings.get(
                if (localInMeeting) S.app_call_blocked_in_meeting else S.app_call_blocked_busy
            )
            updateUiState {
                it.copy(
                    statusMessage = blockedMsg,
                    statusIsError = true,
                )
            }
            onOutcome?.invoke(false, blockedMsg)
            return
        }

        val callGen = beginPlan.callGeneration
        sessionScopeProvider().launch {
            val res = httpClient.startCall(
                cleanCalleeId,
                CallMode.Direct,
                mediaType,
                e2eeRequired = settingsStore.state.value.e2eeDefault,
            )
            if (authRev != httpClient.currentAuthRevision()) {
                onOutcome?.invoke(false, AppStrings.get(S.app_assistant_session_stale))
                return@launch
            }
            when (res) {
                is ApiResult.Success -> {
                    val session = res.data.let { raw ->
                        if (raw.calleeNickname.isBlank()) raw.copy(calleeNickname = calleeName) else raw
                    }
                    if (session.mode == CallMode.Unknown || session.mediaType == CallMediaType.Unknown) {
                        val failed = callCoordinator.onOutgoingStarted(authRev, callGen, false, null, System.currentTimeMillis())
                        if (!failed.ignoredStale) {
                            updateUiState { it.copy(outgoingCall = null) }
                            unsupportedCall(session)
                            onOutcome?.invoke(false, AppStrings.get(S.app_unsupported_call))
                        }
                        return@launch
                    }
                    val startedPlan = callCoordinator.onOutgoingStarted(
                        authGen = authRev,
                        callGen = callGen,
                        ok = true,
                        session = session,
                        nowMs = System.currentTimeMillis(),
                    )
                    if (startedPlan.ignoredStale) {
                        onOutcome?.invoke(false, AppStrings.get(S.app_assistant_session_stale))
                        return@launch
                    }
                    if (startedPlan.sendCancelCallId.isNotEmpty()) {
                        updateUiState {
                            it.copy(
                                outgoingCall = null,
                                statusMessage = AppStrings.get(S.app_call_cancelling),
                                statusIsError = false,
                            )
                        }
                        val cancelRes = httpClient.cancelCall(startedPlan.sendCancelCallId)
                        if (authRev == httpClient.currentAuthRevision()) {
                            callCoordinator.onCancelOutgoingFinished(authRev, startedPlan.callGeneration, cancelRes is ApiResult.Success)
                            updateUiState {
                                it.copy(
                                    outgoingCall = null,
                                    statusMessage = AppStrings.get(S.app_call_cancelled),
                                    statusIsError = false,
                                )
                            }
                        }
                        onOutcome?.invoke(false, AppStrings.get(S.app_call_cancelled))
                        return@launch
                    }
                    if (startedPlan.emitAcceptedHandoff) {
                        val payload = earlyAcceptedPayloads.remove(startedPlan.sessionCallId)
                        if (payload != null) {
                            completeAcceptedCallHandoff(authRev, startedPlan.callGeneration, payload, matchedOutgoing = true)
                            onOutcome?.invoke(true, AppStrings.get(S.app_assistant_direct_call_started, calleeName))
                        } else {
                            callCoordinator.completeMeetingHandoff(authRev, startedPlan.callGeneration)
                            val err = AppStrings.get(S.app_call_answered_missing_media)
                            updateUiState {
                                it.copy(
                                    outgoingCall = null,
                                    statusMessage = err,
                                    statusIsError = true,
                                )
                            }
                            onOutcome?.invoke(false, err)
                        }
                        return@launch
                    }
                    if (startedPlan.emitEnded) {
                        earlyAcceptedPayloads.remove(startedPlan.sessionCallId)
                        val err = terminalReasonMessage(startedPlan.terminalReason)
                        updateUiState {
                            it.copy(
                                outgoingCall = null,
                                statusMessage = err,
                                statusIsError = startedPlan.terminalReason != CallInviteNative.REASON_CANCELLED,
                            )
                        }
                        onOutcome?.invoke(false, err)
                        return@launch
                    }
                    updateUiState { it.copy(outgoingCall = session) }
                    if (startedPlan.armTimeout && startedPlan.timeoutMs > 0L) {
                        scheduleCallTimeout(authRev, startedPlan.callGeneration, startedPlan.timeoutMs, outgoing = true)
                    }
                    onOutcome?.invoke(true, AppStrings.get(S.app_assistant_direct_call_started, calleeName))
                }
                is ApiResult.Failure -> {
                    callCoordinator.onOutgoingStarted(
                        authGen = authRev,
                        callGen = callGen,
                        ok = false,
                        session = null,
                        nowMs = System.currentTimeMillis(),
                        errorCode = res.error.code.toString(),
                    )
                    val err = formatApiError(AppStrings.get(S.app_err_prefix_start_call), res.error)
                    updateUiState {
                        it.copy(
                            outgoingCall = null,
                            statusMessage = err,
                            statusIsError = true,
                        )
                    }
                    onOutcome?.invoke(false, err)
                }
            }
        }
    }

    fun acceptIncomingCall() {
        val call = uiStateProvider().incomingCall ?: return
        val needsConfirmation = call.mode == CallMode.MeetingInvite && call.e2eeRequired == true
        val key = if (needsConfirmation) copyMeetingKey() else null
        if (needsConfirmation && (key == null || key.isEmpty())) {
            rejectIncomingCall()
            updateUiState { it.copy(statusMessage = AppStrings.get(S.app_meeting_e2ee_key_missing_join), statusIsError = true) }
            return
        }
        val authRev = httpClient.currentAuthRevision()
        val acceptPlan = callCoordinator.beginAcceptIncoming(authRev)
        if (!acceptPlan.accepted) {
            key?.fill(0)
            return
        }
        callTimeoutJob?.cancel()
        val callGen = acceptPlan.callGeneration
        CohavoraLog.i(TAG, "call_accepting", "callId=${call.callId}")
        sessionScopeProvider().launch(start = kotlinx.coroutines.CoroutineStart.UNDISPATCHED) {
            try {
                if (key != null && !confirmIncomingKey(call, key, authRev)) {
                    if (authRev != httpClient.currentAuthRevision()) return@launch
                    val done = callCoordinator.onIncomingAccepted(authRev, callGen, false, null)
                    if (done.ignoredStale) return@launch
                    updateUiState { it.copy(incomingCall = null, statusMessage = AppStrings.get(S.app_invite_key_confirmation_failed), statusIsError = true) }
                    httpClient.rejectCall(call.callId)
                    return@launch
                }
                val res = httpClient.acceptCall(call.callId)
                if (authRev != httpClient.currentAuthRevision()) return@launch
                when (res) {
                    is ApiResult.Success -> {
                        val accepted = res.data
                        if (accepted.session.mode == CallMode.Unknown || accepted.session.mediaType == CallMediaType.Unknown) {
                            if (!callCoordinator.onIncomingAccepted(authRev, callGen, false, null).ignoredStale) {
                                updateUiState { it.copy(incomingCall = null) }
                                unsupportedCall(accepted.session)
                            }
                            return@launch
                        }
                        val donePlan = callCoordinator.onIncomingAccepted(authRev, callGen, true, accepted)
                        if (donePlan.ignoredStale || !donePlan.emitAcceptedHandoff) {
                            CohavoraLog.i(TAG, "call_accept_stale", "callId=${call.callId}")
                            return@launch
                        }
                        completeAcceptedCallHandoff(authRev, callGen, accepted, matchedOutgoing = false,
                            fallbackIncoming = call, confirmedKey = key)
                    }
                    is ApiResult.Failure -> {
                        val donePlan = callCoordinator.onIncomingAccepted(authRev, callGen, false, null, res.error.code.toString())
                        if (donePlan.ignoredStale) return@launch
                        CohavoraLog.w(TAG, "call_accept_failed_${call.callId}_${res.error.code}", null)
                        updateUiState {
                            it.copy(
                                incomingCall = null,
                                statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_accept_call), res.error),
                                statusIsError = true,
                            )
                        }
                    }
                }
            } finally {
                key?.fill(0)
            }
        }
    }

    private fun CallSessionUi.inviteFields() = arrayOf(callId, meetingId, keyRoomSid, callerUserId, calleeUserId)

    private fun encodeInvite(bytes: ByteArray) = Base64.encodeToString(bytes, Base64.NO_WRAP)

    private fun decodeInvite(text: String): ByteArray? {
        if (text.length != 44) return null
        val bytes = try { Base64.decode(text, Base64.NO_WRAP) } catch (_: IllegalArgumentException) { return null }
        return bytes.takeIf { it.size == 32 && encodeInvite(it) == text }
    }

    private suspend fun confirmIncomingKey(call: CallSessionUi, key: ByteArray, authRev: Long): Boolean {
        val offer = decodeInvite(call.keyOffer) ?: return false
        val exchange = KernelV1.createInviteKey(0L, key)
        if (exchange == 0L) return false
        try {
            val fields = call.inviteFields()
            val local = KernelV1.inviteKeyMessage(exchange) ?: return false
            val proof = KernelV1.inviteKeyRespond(exchange, fields, offer, null) ?: return false
            if (httpClient.advanceInviteKey(call.callId, "prove", encodeInvite(local), encodeInvite(proof)) !is ApiResult.Success) return false
            while (authRev == httpClient.currentAuthRevision() && System.currentTimeMillis() < call.expiresAtMs &&
                uiStateProvider().incomingCall?.callId == call.callId) {
                val state = (httpClient.advanceInviteKey(call.callId, "status") as? ApiResult.Success)?.data ?: return false
                when (state.step) {
                    "confirmed" -> {
                        val confirmation = decodeInvite(state.proof) ?: return false
                        return authRev == httpClient.currentAuthRevision() && uiStateProvider().incomingCall?.callId == call.callId &&
                            KernelV1.inviteKeyVerify(exchange, fields, confirmation)
                    }
                    "proved" -> delay(400)
                    else -> return false
                }
            }
            return false
        } finally {
            KernelV1.destroyInviteKey(exchange)
        }
    }

    fun rejectIncomingCall() {
        val call = uiStateProvider().incomingCall ?: return
        val authRev = httpClient.currentAuthRevision()
        val plan = callCoordinator.rejectIncoming(authRev)
        if (!plan.accepted) return
        callTimeoutJob?.cancel()
        val targetCallId = plan.sendRejectCallId.ifEmpty { call.callId }
        CohavoraLog.i(TAG, "call_rejecting", "callId=$targetCallId")
        updateUiState { it.copy(incomingCall = null) }
        sessionScopeProvider().launch {
            runSuspendLogged("reject_call") {
                httpClient.rejectCall(targetCallId, plan.sendRejectReason.ifEmpty { "declined" })
            }
        }
    }

    fun cancelOutgoingCall() {
        val authRev = httpClient.currentAuthRevision()
        val plan = callCoordinator.beginCancelOutgoing(authRev)
        if (!plan.accepted) return
        callTimeoutJob?.cancel()
        val targetCallId = plan.sendCancelCallId
        CohavoraLog.i(TAG, "call_cancelling", "callId=$targetCallId phase=${plan.phase}")
        updateUiState { it.copy(outgoingCall = null) }
        if (targetCallId.isNotEmpty()) {
            val callGen = plan.callGeneration
            sessionScopeProvider().launch {
                val res = runSuspendLogged("cancel_call") { httpClient.cancelCall(targetCallId) }.getOrNull()
                if (authRev == httpClient.currentAuthRevision()) {
                    callCoordinator.onCancelOutgoingFinished(authRev, callGen, res is ApiResult.Success)
                }
            }
        }
    }

    fun handleHelloIncomingCall(
        authRev: Long,
        incoming: CallSessionUi?,
        nowMs: Long,
        localInMeeting: Boolean,
    ) {
        incoming ?: return
        if (unsupportedCall(incoming)) return
        val plan = callCoordinator.applyStreamEvent(
            authGen = authRev,
            kind = CallInviteNative.EVENT_INCOMING,
            session = incoming,
            nowMs = nowMs,
            localInMeeting = localInMeeting,
        )
        if (plan.emitIncoming) {
            updateUiState { it.copy(incomingCall = incoming) }
            if (plan.armTimeout && plan.timeoutMs > 0L) {
                scheduleCallTimeout(authRev, plan.callGeneration, plan.timeoutMs, outgoing = false)
            }
        } else if (plan.sendRejectCallId.isNotEmpty()) {
            sessionScopeProvider().launch {
                runSuspendLogged("reject_hello_busy_call") {
                    httpClient.rejectCall(plan.sendRejectCallId, plan.sendRejectReason.ifEmpty { "busy" })
                }
            }
        }
    }

    private fun unsupportedCall(session: CallSessionUi): Boolean {
        if (session.mode != CallMode.Unknown && session.mediaType != CallMediaType.Unknown) return false
        updateUiState { it.copy(statusMessage = AppStrings.get(S.app_unsupported_call), statusIsError = true) }
        return true
    }

    fun handleCallIncoming(
        authRev: Long,
        session: CallSessionUi,
        nowMs: Long,
        localInMeeting: Boolean,
    ) {
        if (unsupportedCall(session)) return
        CohavoraLog.i(TAG, "call_incoming", "callId=${session.callId} from=${session.callerUserId} state=${session.state}")
        val plan = callCoordinator.applyStreamEvent(
            authGen = authRev,
            kind = CallInviteNative.EVENT_INCOMING,
            session = session,
            nowMs = nowMs,
            localInMeeting = localInMeeting,
        )
        if (plan.emitIncoming) {
            updateUiState { it.copy(incomingCall = session) }
            if (plan.armTimeout && plan.timeoutMs > 0L) {
                scheduleCallTimeout(authRev, plan.callGeneration, plan.timeoutMs, outgoing = false)
            }
        } else if (plan.sendRejectCallId.isNotEmpty()) {
            sessionScopeProvider().launch {
                runSuspendLogged("reject_incoming_busy_call") {
                    httpClient.rejectCall(plan.sendRejectCallId, plan.sendRejectReason.ifEmpty { "busy" })
                }
            }
        }
    }

    fun handleCallAccepted(
        authRev: Long,
        payload: CallAcceptedPayload,
        nowMs: Long,
        localInMeeting: Boolean,
    ) {
        if (unsupportedCall(payload.session)) {
            val curOutgoing = uiStateProvider().outgoingCall
            val acceptedCallId = payload.session.callId
            if (curOutgoing != null && (acceptedCallId.isBlank() || curOutgoing.callId == acceptedCallId)) {
                callTimeoutJob?.cancel()
                callTimeoutJob = null
                earlyAcceptedPayloads.remove(curOutgoing.callId)
                if (acceptedCallId.isNotBlank()) {
                    earlyAcceptedPayloads.remove(acceptedCallId)
                }
                callCoordinator.setAuthGeneration(authRev)
                updateUiState {
                    it.copy(
                        outgoingCall = null,
                        statusMessage = AppStrings.get(S.app_unsupported_call),
                        statusIsError = true,
                    )
                }
            }
            return
        }
        CohavoraLog.i(
            TAG,
            "call_accepted",
            "callId=${payload.session.callId} meetingId=${payload.liveKit?.meetingId ?: payload.session.meetingId}",
        )
        val plan = callCoordinator.applyStreamEvent(
            authGen = authRev,
            kind = CallInviteNative.EVENT_ACCEPTED,
            session = payload.session,
            liveKit = payload.liveKit,
            nowMs = nowMs,
            localInMeeting = localInMeeting,
        )
        if (plan.buffered) {
            if (earlyAcceptedPayloads.size >= 32) earlyAcceptedPayloads.clear()
            earlyAcceptedPayloads[payload.session.callId] = payload
            return
        }
        if (plan.emitAcceptedHandoff) {
            callTimeoutJob?.cancel()
            completeAcceptedCallHandoff(authRev, plan.callGeneration, payload, matchedOutgoing = plan.matchedOutgoing)
        }
    }

    fun handleTerminalCallStreamEvent(
        authRev: Long,
        kind: Int,
        session: CallSessionUi,
        notice: String,
        nowMs: Long,
        localInMeeting: Boolean,
    ) {
        val plan = callCoordinator.applyStreamEvent(authRev, kind, session, nowMs = nowMs, localInMeeting = localInMeeting)
        if (plan.buffered || !plan.emitEnded) return
        callTimeoutJob?.cancel()
        earlyAcceptedPayloads.remove(session.callId)
        updateUiState { state ->
            val clearOut = state.outgoingCall?.callId == session.callId
            val clearIn = state.incomingCall?.callId == session.callId
            state.copy(
                outgoingCall = if (clearOut) null else state.outgoingCall,
                incomingCall = if (clearIn) null else state.incomingCall,
                statusMessage = notice,
                statusIsError = kind != CallInviteNative.EVENT_CANCELLED,
            )
        }
    }

    fun handleCallHandledElsewhere(
        authRev: Long,
        callId: String,
        handledSessionId: String,
        action: String,
        nowMs: Long,
        localInMeeting: Boolean,
    ) {
        val curSessionId = httpClient.currentSession()?.sessionId.orEmpty()
        if (handledSessionId.isNotBlank() && handledSessionId == curSessionId) {
            return
        }
        val currentIncoming = uiStateProvider().incomingCall
        if (currentIncoming != null && (callId.isBlank() || currentIncoming.callId == callId)) {
            CohavoraLog.i(TAG, "call_handled_elsewhere", "callId=$callId action=$action")
            callTimeoutJob?.cancel()
            earlyAcceptedPayloads.remove(callId)
            callCoordinator.applyStreamEvent(
                authRev,
                CallInviteNative.EVENT_CANCELLED,
                currentIncoming,
                nowMs = nowMs,
                localInMeeting = localInMeeting,
            )
            updateUiState { state ->
                if (state.incomingCall?.callId == currentIncoming.callId) {
                    state.copy(incomingCall = null)
                } else {
                    state
                }
            }
        }
    }

    suspend fun handlePushWakeSignal(signal: PushWakeSignal): Boolean {
        val nowMs = System.currentTimeMillis()
        val eventKind = signal.eventKind
        val expired = signal.isExpired(nowMs)
        if (signal.callId.isBlank() || eventKind == PushWakeEventKind.UNKNOWN || expired) {
            CohavoraLog.i(
                TAG,
                "push_wake_ignored",
                "event=$eventKind validId=${signal.callId.isNotBlank()} expired=$expired",
            )
            return false
        }
        val authReady = withContext(mainDispatcher) {
            if (canAutoResumeForPush()) {
                resumeSavedSessionAutomatic()
            }
            uiStateProvider().isAuthenticated
        }
        if (!authReady) {
            CohavoraLog.i(TAG, "push_wake_unauthenticated", "event=$eventKind")
            return false
        }

        val authRev = httpClient.currentAuthRevision()
        return when (eventKind) {
            PushWakeEventKind.INCOMING -> {
                httpClient.evictIdleConnections()
                eventStream.reconnectNow(forceProbeIfConnected = true)
                val activeRes = runSuspendLogged("push_get_active_incoming") { httpClient.getActiveIncomingCall() }.getOrNull()
                if (activeRes !is ApiResult.Success) {
                    CohavoraLog.w(TAG, "push_wake_active_call_fetch_failed_$eventKind", null)
                    return false
                }
                val activeSession = activeRes.data
                val handled = withContext(mainDispatcher) {
                    val st = uiStateProvider()
                    if (authRev != httpClient.currentAuthRevision() || !st.isAuthenticated) {
                        return@withContext false
                    }
                    val localInMeeting = st.activeMeetingId.isNotEmpty() || meetingEngine.uiState.value.hasActiveMeeting
                    if (activeSession != null) {
                        if (unsupportedCall(activeSession)) return@withContext false
                        val plan = callCoordinator.applyStreamEvent(
                            authGen = authRev,
                            kind = CallInviteNative.EVENT_INCOMING,
                            session = activeSession,
                            nowMs = System.currentTimeMillis(),
                            localInMeeting = localInMeeting,
                        )
                        if (plan.emitIncoming) {
                            updateUiState { it.copy(incomingCall = activeSession) }
                            if (plan.armTimeout && plan.timeoutMs > 0L) {
                                scheduleCallTimeout(authRev, plan.callGeneration, plan.timeoutMs, outgoing = false)
                            }
                        } else if (plan.sendRejectCallId.isNotEmpty()) {
                            sessionScopeProvider().launch {
                                runSuspendLogged("push_reject_busy_call") {
                                    httpClient.rejectCall(plan.sendRejectCallId, plan.sendRejectReason.ifEmpty { "busy" })
                                }
                            }
                        }
                        return@withContext true
                    }
                    val currentIncoming = st.incomingCall
                    if (currentIncoming != null && currentIncoming.callId == signal.callId) {
                        handleTerminalCallStreamEvent(
                            authRev = authRev,
                            kind = CallInviteNative.EVENT_CANCELLED,
                            session = currentIncoming,
                            notice = AppStrings.get(S.app_call_cancelled),
                            nowMs = System.currentTimeMillis(),
                            localInMeeting = localInMeeting,
                        )
                    }
                    false
                }
                CohavoraLog.i(
                    TAG,
                    "push_wake_processed",
                    "event=$eventKind activeSession=${activeSession != null} handled=$handled",
                )
                handled
            }
            PushWakeEventKind.CANCELLED,
            PushWakeEventKind.TIMEOUT,
            PushWakeEventKind.ENDED -> {
                val handled = withContext(mainDispatcher) {
                    val st = uiStateProvider()
                    if (authRev != httpClient.currentAuthRevision() || !st.isAuthenticated) {
                        return@withContext false
                    }
                    val currentIncoming = st.incomingCall ?: return@withContext false
                    if (currentIncoming.callId != signal.callId) {
                        return@withContext false
                    }
                    val localInMeeting = st.activeMeetingId.isNotEmpty() || meetingEngine.uiState.value.hasActiveMeeting
                    val isTimeout = eventKind == PushWakeEventKind.TIMEOUT
                    handleTerminalCallStreamEvent(
                        authRev = authRev,
                        kind = if (isTimeout) CallInviteNative.EVENT_TIMEOUT else CallInviteNative.EVENT_CANCELLED,
                        session = currentIncoming,
                        notice = AppStrings.get(if (isTimeout) S.app_call_timeout_no_answer else S.app_call_cancelled),
                        nowMs = System.currentTimeMillis(),
                        localInMeeting = localInMeeting,
                    )
                    true
                }
                CohavoraLog.i(TAG, "push_wake_terminal", "event=$eventKind handled=$handled")
                handled
            }
            PushWakeEventKind.UNKNOWN -> false
        }
    }

    fun resolveDisplayNameFromCalls(userId: String, state: AppSessionUiState): String? {
        state.incomingCall?.takeIf { it.callerUserId == userId }?.callerNickname?.takeIf { it.isNotBlank() }?.let { return it }
        state.outgoingCall?.takeIf { it.calleeUserId == userId }?.calleeNickname?.takeIf { it.isNotBlank() }?.let { return it }
        return null
    }

    suspend fun executeAssistantCallContact(
        authRev: Long,
        inMeeting: Boolean,
        args: JSONObject,
        isCurrent: () -> Boolean,
        complete: (Boolean, String) -> Unit,
    ) {
        val targetId = args.optString("target_user_id").trim()
        val displayName = args.optString("display_name").ifBlank { targetId }
        val mediaType = CallMediaType.fromWire(args.optString("media_type", "video"))
        if (mediaType == CallMediaType.Unknown) {
            complete(false, AppStrings.get(S.app_unsupported_call))
            return
        }
        if (!inMeeting) {
            if (targetId.isEmpty()) {
                complete(false, AppStrings.get(S.app_assistant_user_not_found))
                return
            }
            startDirectCall(
                calleeUserId = targetId,
                mediaType = mediaType,
                displayNameOverride = displayName,
            ) { ok, msg ->
                if (isCurrent()) complete(ok, msg)
            }
            return
        }
        inviteActiveMeeting(authRev, targetId, displayName, mediaType, isCurrent, complete)
    }

    suspend fun inviteActiveMeeting(authRev: Long, targetId: String, displayName: String, mediaType: CallMediaType,
                                    isCurrent: () -> Boolean, complete: (Boolean, String) -> Unit) {
        val activeMeetingId = uiStateProvider().activeMeetingId
        if (activeMeetingId.isBlank()) {
            complete(false, AppStrings.get(S.app_assistant_no_active_meeting_to_invite))
            return
        }
        val encrypted = meetingEngine.uiState.value.e2eeEnabled
        val exchange = if (encrypted) meetingEngine.createInviteKeyForActiveRoom() else 0L
        try {
            if (authRev != httpClient.currentAuthRevision() || uiStateProvider().activeMeetingId != activeMeetingId || !isCurrent()) return
            val roomSid = if (exchange != 0L) KernelV1.inviteKeyRoomSid(exchange) else null
            val offer = if (exchange != 0L) KernelV1.inviteKeyMessage(exchange) else null
            if (encrypted && (roomSid.isNullOrEmpty() || offer == null)) {
                complete(false, AppStrings.get(S.app_invite_key_confirmation_failed))
                return
            }
            val res = httpClient.startCall(targetId, CallMode.MeetingInvite, mediaType, activeMeetingId,
                encrypted, offer?.let(::encodeInvite).orEmpty(), roomSid.orEmpty())
            if (authRev != httpClient.currentAuthRevision() || !isCurrent()) return
            when (res) {
                is ApiResult.Success -> {
                    if (unsupportedCall(res.data)) {
                        complete(false, AppStrings.get(S.app_unsupported_call))
                        return
                    }
                    complete(true, AppStrings.get(S.app_assistant_meeting_invite_sent, displayName))
                    if (exchange != 0L) confirmOutgoingKey(res.data, exchange, authRev)
                }
                is ApiResult.Failure -> complete(false, formatApiError(AppStrings.get(S.app_err_prefix_send_meeting_invite), res.error))
            }
        } finally {
            if (exchange != 0L) KernelV1.destroyInviteKey(exchange)
        }
    }

    private suspend fun confirmOutgoingKey(call: CallSessionUi, exchange: Long, authRev: Long) {
        while (authRev == httpClient.currentAuthRevision() && System.currentTimeMillis() < call.expiresAtMs &&
            uiStateProvider().activeMeetingId == call.meetingId && KernelV1.inviteKeyRoomSid(exchange) == call.keyRoomSid) {
            val state = (httpClient.advanceInviteKey(call.callId, "status") as? ApiResult.Success)?.data ?: return
            if (authRev != httpClient.currentAuthRevision() || uiStateProvider().activeMeetingId != call.meetingId ||
                KernelV1.inviteKeyRoomSid(exchange) != call.keyRoomSid) return
            when (state.step) {
                "offered" -> delay(400)
                "proved" -> {
                    val peer = decodeInvite(state.message)
                    val proof = decodeInvite(state.proof)
                    val confirmation = if (peer != null && proof != null) {
                        KernelV1.inviteKeyRespond(exchange, call.inviteFields(), peer, proof)
                    } else null
                    if (confirmation != null) httpClient.advanceInviteKey(call.callId, "confirm", proof = encodeInvite(confirmation))
                    else httpClient.advanceInviteKey(call.callId, "deny")
                    return
                }
                else -> return
            }
        }
    }

    private fun completeAcceptedCallHandoff(
        authRev: Long,
        callGen: Long,
        payload: CallAcceptedPayload,
        matchedOutgoing: Boolean,
        fallbackIncoming: CallSessionUi? = null,
        confirmedKey: ByteArray? = null,
    ) {
        val lk = payload.liveKit
        val roomId = lk?.meetingId ?: payload.session.meetingId
        val peerName = if (matchedOutgoing) {
            payload.session.calleeNickname.ifBlank { payload.session.calleeUserId }
        } else {
            val callerNick = payload.session.callerNickname.ifBlank { fallbackIncoming?.callerNickname.orEmpty() }
            val callerId = payload.session.callerUserId.ifBlank { fallbackIncoming?.callerUserId.orEmpty() }
            callerNick.ifBlank { callerId }
        }
        val title = payload.session.meetingTitle.ifBlank { AppStrings.get(S.app_call_title_direct, peerName) }
        val code = formatMeetingCode(roomId)
        catalogCoordinator.setActiveMeeting(authRev, roomId, code)
        updateUiState {
            it.copy(
                outgoingCall = if (matchedOutgoing) null else it.outgoingCall,
                incomingCall = if (!matchedOutgoing) null else it.incomingCall,
                activeLiveKit = lk,
                activeMeetingId = roomId,
                activeMeetingTitle = title,
                activeMeetingCode = code,
            )
        }
        callCoordinator.completeMeetingHandoff(authRev, callGen)
        if (lk != null) {
            val effectiveMode = if (
                payload.session.mode == CallMode.MeetingInvite ||
                fallbackIncoming?.mode == CallMode.MeetingInvite
            ) {
                CallMode.MeetingInvite
            } else {
                CallMode.Direct
            }
            startRealMeetingWithCredentials(
                lk,
                title,
                code,
                payload.session.mediaType,
                payload.session.e2eeRequired,
                confirmedKey?.copyOf(),
                effectiveMode,
            )
        } else {
            updateUiState {
                it.copy(statusMessage = AppStrings.get(S.app_call_accepted_missing_media), statusIsError = true)
            }
        }
    }

    private fun scheduleCallTimeout(authRev: Long, callGen: Long, timeoutMs: Long, outgoing: Boolean) {
        callTimeoutJob?.cancel()
        callTimeoutJob = sessionScopeProvider().launch {
            delay(timeoutMs)
            if (authRev != httpClient.currentAuthRevision()) return@launch
            val plan = if (outgoing) {
                callCoordinator.onOutgoingTimeout(authRev, callGen)
            } else {
                callCoordinator.onIncomingTimeout(authRev, callGen)
            }
            if (plan.ignoredStale || !plan.accepted) return@launch
            if (outgoing) {
                updateUiState {
                    it.copy(outgoingCall = null, statusMessage = AppStrings.get(S.app_call_timeout_no_answer), statusIsError = true)
                }
                if (plan.sendCancelCallId.isNotEmpty()) {
                    val cancelRes = runSuspendLogged("cancel_timeout_call") {
                        httpClient.cancelCall(plan.sendCancelCallId, "timeout")
                    }.getOrNull()
                    if (authRev == httpClient.currentAuthRevision()) {
                        callCoordinator.onCancelOutgoingFinished(authRev, callGen, cancelRes is ApiResult.Success)
                    }
                }
            } else {
                updateUiState {
                    it.copy(incomingCall = null, statusMessage = AppStrings.get(S.app_call_incoming_timeout), statusIsError = true)
                }
            }
        }
    }

    private fun terminalReasonMessage(reason: Int): String = AppStrings.get(
        when (reason) {
            CallInviteNative.REASON_REJECTED -> S.app_call_rejected
            CallInviteNative.REASON_TIMEOUT -> S.app_call_timeout_no_answer
            CallInviteNative.REASON_CANCELLED -> S.app_call_cancelled
            else -> S.app_call_ended
        }
    )

    companion object {
        private const val TAG = "CallSignaling"
    }
}
