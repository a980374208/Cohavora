// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.network

import com.cohavora.core.model.ActiveSessionInfo
import com.cohavora.core.model.CallAcceptedPayload
import com.cohavora.core.model.CallSessionUi
import com.cohavora.core.model.ChannelMessageDeletedEventUi
import com.cohavora.core.model.ChannelMessageUi
import com.cohavora.core.model.DmMessageCreatedEventUi
import com.cohavora.core.model.EventStreamConnectionState
import com.cohavora.core.model.GuildJoinedEventUi
import com.cohavora.core.model.GuildLeftEventUi
import com.cohavora.core.model.GuildMemberRoleUpdatedEventUi
import com.cohavora.core.model.GuildStructureUpdatedEventUi
import com.cohavora.core.model.PresenceStatus
import com.cohavora.core.model.UserPresenceItem
import com.cohavora.core.model.VoiceStateUpdatedEventUi
import java.net.Proxy
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicLong
import kotlin.random.Random
import com.cohavora.kernel.CohavoraLog
import com.cohavora.kernel.GuildPolicyNative
import com.cohavora.kernel.UserEventRetryNative
import com.cohavora.kernel.runCatchingLogged
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.delay
import kotlinx.coroutines.selects.select
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.Response
import okhttp3.WebSocket
import okhttp3.WebSocketListener
import org.json.JSONArray
import org.json.JSONObject

sealed class UserStreamEvent {
    data class Hello(
        val latestSeq: Long,
        val syncResetRequired: Boolean,
        val selfPresence: UserPresenceItem?,
        val activeIncomingCall: CallSessionUi?,
        val activeSessions: List<ActiveSessionInfo> = emptyList(),
        val hasActiveSessions: Boolean = false
    ) : UserStreamEvent()

    data class SyncSeqAdvanced(val seq: Long) : UserStreamEvent()
    data class SessionKicked(val reason: String) : UserStreamEvent()
    data class SessionAuthRejected(val reason: String) : UserStreamEvent()
    data class SessionDevicesChanged(val sessions: List<ActiveSessionInfo>) : UserStreamEvent()
    data object ContactRelationUpdated : UserStreamEvent()
    data object ContactRequestReceived : UserStreamEvent()
    data object ContactRequestHandled : UserStreamEvent()
    data class OrgTreeUpdated(val treeVersion: Long) : UserStreamEvent()
    data object MeetingInvited : UserStreamEvent()
    data class PresenceBatch(val items: List<UserPresenceItem>) : UserStreamEvent()
    data class CallIncoming(val session: CallSessionUi) : UserStreamEvent()
    data class CallAccepted(val payload: CallAcceptedPayload) : UserStreamEvent()
    data class CallRejected(val session: CallSessionUi) : UserStreamEvent()
    data class CallCancelled(val session: CallSessionUi) : UserStreamEvent()
    data class CallTimeout(val session: CallSessionUi) : UserStreamEvent()
    data class CallHandledElsewhere(
        val callId: String,
        val action: String,
        val handledSessionId: String
    ) : UserStreamEvent()

    data class GuildJoined(val event: GuildJoinedEventUi) : UserStreamEvent()
    data class GuildLeft(val event: GuildLeftEventUi) : UserStreamEvent()
    data class GuildStructureUpdated(val event: GuildStructureUpdatedEventUi) : UserStreamEvent()
    data class GuildMemberRoleUpdated(val event: GuildMemberRoleUpdatedEventUi) : UserStreamEvent()
    data class GuildVoiceStateUpdated(val event: VoiceStateUpdatedEventUi) : UserStreamEvent()
    data class ChannelMessageCreated(val message: ChannelMessageUi) : UserStreamEvent()
    data class ChannelMessageUpdated(val message: ChannelMessageUi) : UserStreamEvent()
    data class ChannelMessageDeleted(val event: ChannelMessageDeletedEventUi) : UserStreamEvent()
    data class DmMessageCreated(val event: DmMessageCreatedEventUi) : UserStreamEvent()
}

/**
 * Native Kotlin UserEventStream WebSocket client (built on OkHttp WebSocket + Coroutines).
 * 100% aligned with desktop src/net/user_event_stream_client.cpp:
 * - /ws/events?since_seq=<N> incremental resume
 * - Sends token and operationID exclusively via HTTP headers
 * - 20s heartbeat ping + manualStatus
 * - presence.watch subscription with automatic restore on reconnect
 * - Immediately terminates without reconnect on 4001 / session.kicked / 401 / 403; retries normal failures with 500ms..30000ms jittered exponential backoff
 */
class UserEventStreamClient internal constructor(
    baseClient: OkHttpClient?,
    private val heartbeatIntervalMs: Long = 20_000L,
    private val initialBackoffMs: Long = 0L,
    private val maxBackoffMs: Long = 0L,
    private val retryDelay: (Long, Long, Int, Int) -> Long = { initial, maximum, attempt, jitter ->
        UserEventRetryNative.delayMs(initial, maximum, attempt, jitter)
    },
    private val silenceTimeoutMs: Long = DEFAULT_SILENCE_TIMEOUT_MS,
    private val foregroundProbeTimeoutMs: Long = DEFAULT_FOREGROUND_PROBE_TIMEOUT_MS,
    private val foregroundIdleThresholdMs: Long = DEFAULT_FOREGROUND_IDLE_THRESHOLD_MS,
    private val monoClockMs: () -> Long = { System.nanoTime() / 1_000_000L }
) {
    constructor(
        heartbeatIntervalMs: Long = 20_000L,
        initialBackoffMs: Long = 0L,
        maxBackoffMs: Long = 0L
    ) : this(null, heartbeatIntervalMs, initialBackoffMs, maxBackoffMs)
    private val client: OkHttpClient = (baseClient?.newBuilder() ?: OkHttpClient.Builder())
        .followRedirects(false)
        .followSslRedirects(false)
        .proxy(Proxy.NO_PROXY)
        .connectTimeout(10, TimeUnit.SECONDS)
        .readTimeout(0, TimeUnit.MILLISECONDS)
        .build()

    private data class PendingDelivery(
        val serial: Long,
        val authGen: Long,
        val event: UserStreamEvent,
        val seq: Long,
        val advanceSeqTo: Long = 0L,
        val isTerminal: Boolean = false
    )

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val connectionSerial = AtomicLong(0L)
    private val deliveryChannel = Channel<PendingDelivery>(64)
    private val terminalChannel = Channel<PendingDelivery>(Channel.UNLIMITED)
    private val enqueueMonitor = Object()

    private val mutableState = MutableStateFlow(EventStreamConnectionState.Disconnected)
    val state: StateFlow<EventStreamConnectionState> = mutableState.asStateFlow()

    private val mutableLastSeq = MutableStateFlow(0L)
    val lastSeq: StateFlow<Long> = mutableLastSeq.asStateFlow()

    @Volatile var onSessionEvent: (suspend (Long, UserStreamEvent) -> Unit)? = null

    private val mutableEvents = MutableSharedFlow<UserStreamEvent>(extraBufferCapacity = 64)
    val events: SharedFlow<UserStreamEvent> = mutableEvents.asSharedFlow()

    init {
        scope.launch {
            suspend fun emitToSubscriber(authGen: Long, event: UserStreamEvent) {
                val consume = onSessionEvent
                if (consume != null) {
                    consume(authGen, event)
                } else {
                    mutableEvents.emit(event)
                }
            }

            while (true) {
                val item = terminalChannel.tryReceive().getOrNull() ?: select {
                    terminalChannel.onReceive { it }
                    deliveryChannel.onReceive {
                        wakeEnqueueWaiters()
                        it
                    }
                }
                val event = item.event
                val current = synchronized(this@UserEventStreamClient) {
                    if (item.serial != connectionSerial.get() || item.authGen != activeAuthGen) {
                        false
                    } else if (item.isTerminal) {
                        true
                    } else if ((item.seq > 0L && item.seq <= mutableLastSeq.value) ||
                        (event is UserStreamEvent.SyncSeqAdvanced && event.seq <= mutableLastSeq.value)) {
                        false
                    } else {
                        if (event is UserStreamEvent.Hello && event.syncResetRequired) mutableLastSeq.value = 0L
                        true
                    }
                }
                if (!current) continue
                try {
                    emitToSubscriber(item.authGen, event)
                    if (event is UserStreamEvent.SyncSeqAdvanced) synchronized(this@UserEventStreamClient) {
                        if (item.serial == connectionSerial.get() && item.authGen == activeAuthGen &&
                            event.seq > mutableLastSeq.value) {
                            mutableLastSeq.value = event.seq
                        }
                    }
                    if (!item.isTerminal && item.advanceSeqTo > 0L) {
                        val shouldAdvance = synchronized(this@UserEventStreamClient) {
                            item.serial == connectionSerial.get() && item.authGen == activeAuthGen &&
                                item.advanceSeqTo > mutableLastSeq.value
                        }
                        if (shouldAdvance) {
                            emitToSubscriber(item.authGen, UserStreamEvent.SyncSeqAdvanced(item.advanceSeqTo))
                            synchronized(this@UserEventStreamClient) {
                                if (item.serial == connectionSerial.get() && item.authGen == activeAuthGen &&
                                    item.advanceSeqTo > mutableLastSeq.value) {
                                    mutableLastSeq.value = item.advanceSeqTo
                                }
                            }
                        }
                    }
                } catch (failure: Exception) {
                    kotlinx.coroutines.currentCoroutineContext().ensureActive()
                    CohavoraLog.w(LOG_TAG, "eventDispatchFailure", failure)
                    synchronized(this@UserEventStreamClient) {
                        if (item.serial == connectionSerial.get() && item.authGen == activeAuthGen &&
                            mutableState.value != EventStreamConnectionState.Disconnected) {
                            val nextSerial = connectionSerial.incrementAndGet()
                            wakeEnqueueWaiters()
                            cancelBackgroundJobs()
                            val previous = activeWs
                            activeWs = null
                            previous?.cancel()
                            scheduleReconnect(nextSerial, item.authGen)
                        }
                    }
                }
            }
        }
    }

    @Volatile
    private var activeAuthGen: Long = 0L

    @Volatile
    private var activeBaseUrl: String = ""

    @Volatile
    private var activeToken: String = ""

    @Volatile
    private var manualStatusWire: String = PresenceStatus.Online.wire

    @Volatile
    private var activeWs: WebSocket? = null

    @Volatile
    private var heartbeatJob: Job? = null

    @Volatile
    private var reconnectJob: Job? = null

    @Volatile
    private var foregroundProbeJob: Job? = null

    @Volatile
    private var lastInboundAtMonoMs: Long = 0L

    @Volatile
    private var retryAttempt = 0

    @Volatile
    private var cachedFixedWatch: List<String>? = null

    @Volatile
    private var cachedViewportWatch: List<String>? = null

    @Volatile
    private var cachedGuildWatch: List<String>? = null

    @Volatile
    var onRecoverableAccessExpired: (suspend (failedToken: String) -> TokenRefreshOutcome)? = null

    @Synchronized
    fun updateToken(newToken: String) {
        if (newToken.isNotBlank()) {
            activeToken = newToken
        }
    }

    fun setInitialSinceSeq(seq: Long) {
        if (seq >= 0L) mutableLastSeq.value = seq
    }

    @Synchronized
    fun start(
        authGeneration: Long,
        httpBaseUrl: String,
        token: String,
        sinceSeq: Long = mutableLastSeq.value
    ) {
        val wsUrl = OpenMeetingEndpoints.buildUserEventsWebSocketUrl(httpBaseUrl, sinceSeq)
        if (wsUrl.isEmpty() || token.isBlank()) {
            stop()
            return
        }
        val serial = connectionSerial.incrementAndGet()
        wakeEnqueueWaiters()
        if (activeAuthGen != authGeneration || activeBaseUrl != httpBaseUrl || activeToken != token) {
            cachedFixedWatch = null
            cachedViewportWatch = null
            cachedGuildWatch = null
        }
        cancelBackgroundJobs()
        val prevWs = activeWs.also { activeWs = null }
        prevWs?.cancel()

        activeAuthGen = authGeneration
        activeBaseUrl = httpBaseUrl
        activeToken = token
        if (sinceSeq >= 0L) mutableLastSeq.value = sinceSeq
        retryAttempt = 0

        openConnection(serial, authGeneration, initial = true)
    }

    @Synchronized
    fun reconnectNow(forceProbeIfConnected: Boolean = true) {
        if (activeToken.isBlank() || activeBaseUrl.isBlank()) return
        if (mutableState.value == EventStreamConnectionState.Connected) {
            if (forceProbeIfConnected) {
                sendPingFrame()
            }
            return
        }
        val serial = connectionSerial.incrementAndGet()
        wakeEnqueueWaiters()
        cancelBackgroundJobs()
        val prevWs = activeWs.also { activeWs = null }
        prevWs?.cancel()
        retryAttempt = 0
        openConnection(serial, activeAuthGen, initial = false)
    }

    @Synchronized
    fun notifyAppForegrounded() {
        if (activeToken.isBlank() || activeBaseUrl.isBlank()) return
        if (mutableState.value != EventStreamConnectionState.Connected) {
            reconnectNow(forceProbeIfConnected = false)
            return
        }
        val nowMono = monoClockMs()
        val lastIn = lastInboundAtMonoMs
        val serial = connectionSerial.get()
        if (!sendPingFrame()) {
            triggerSilentReconnect(serial)
            return
        }
        if (lastIn > 0L && nowMono - lastIn < foregroundIdleThresholdMs) {
            return
        }
        foregroundProbeJob?.cancel()
        foregroundProbeJob = scope.launch {
            delay(foregroundProbeTimeoutMs)
            synchronized(this@UserEventStreamClient) {
                if (serial == connectionSerial.get() &&
                    mutableState.value == EventStreamConnectionState.Connected &&
                    lastInboundAtMonoMs < nowMono
                ) {
                    CohavoraLog.w(LOG_TAG, "foregroundProbeTimeout timeoutMs=$foregroundProbeTimeoutMs")
                    triggerSilentReconnect(serial)
                }
            }
        }
    }

    @Synchronized
    fun notifyNetworkChanged() {
        if (activeToken.isBlank() || activeBaseUrl.isBlank()) return
        runCatching { client.connectionPool.evictAll() }
        val serial = connectionSerial.incrementAndGet()
        wakeEnqueueWaiters()
        cancelBackgroundJobs()
        val prevWs = activeWs.also { activeWs = null }
        prevWs?.cancel()
        retryAttempt = 0
        openConnection(serial, activeAuthGen, initial = false)
    }

    @Synchronized
    fun stop() {
        connectionSerial.incrementAndGet()
        wakeEnqueueWaiters()
        cancelBackgroundJobs()
        val prevWs = activeWs.also { activeWs = null }
        prevWs?.close(1000, "client_stop")
        cachedFixedWatch = null
        cachedViewportWatch = null
        cachedGuildWatch = null
        activeToken = ""
        mutableState.value = EventStreamConnectionState.Disconnected
    }

    fun setManualPresenceStatus(status: PresenceStatus) {
        val normalized = if (status == PresenceStatus.Away) PresenceStatus.Away else PresenceStatus.Online
        manualStatusWire = normalized.wire
        if (mutableState.value == EventStreamConnectionState.Connected) {
            sendPingFrame()
        }
    }

    @Synchronized
    fun sendPresenceWatch(fixedUserIds: List<String>? = null, viewportUserIds: List<String>? = null) {
        if ((fixedUserIds == null || fixedUserIds == cachedFixedWatch) &&
            (viewportUserIds == null || viewportUserIds == cachedViewportWatch)) return
        if (fixedUserIds != null) cachedFixedWatch = fixedUserIds
        if (viewportUserIds != null) cachedViewportWatch = viewportUserIds
        if (mutableState.value != EventStreamConnectionState.Connected) return

        writePresenceWatch(activeWs, fixedUserIds, viewportUserIds)
    }

    @Synchronized
    fun sendGuildWatch(guildIds: List<String>) {
        val cleaned = guildIds.map { it.trim() }.filter { it.isNotEmpty() }.distinct()
        if (cleaned == cachedGuildWatch) return
        cachedGuildWatch = cleaned
        if (mutableState.value != EventStreamConnectionState.Connected) return
        writeGuildWatch(activeWs, cleaned)
    }

    private fun writeGuildWatch(socket: WebSocket?, guildIds: List<String>?) {
        val ids = guildIds ?: return
        val frameJson = GuildPolicyNative.buildGuildWatchFrameJson(ids.toTypedArray())
        if (frameJson.isNotBlank()) {
            socket?.send(frameJson)
        }
    }

    private fun sendCallAcceptedAck(serial: Long, authGen: Long, callId: String) {
        val socket = synchronized(this@UserEventStreamClient) {
            if (serial == connectionSerial.get() && authGen == activeAuthGen) activeWs else null
        } ?: return
        val ack = JSONObject()
            .put("type", "call.accepted.ack")
            .put("callID", callId)
        socket.send(ack.toString())
    }

    private fun writePresenceWatch(socket: WebSocket?, fixedUserIds: List<String>?, viewportUserIds: List<String>?) {
        val frame = JSONObject().put("type", "presence.watch")
        fixedUserIds?.let { ids ->
            frame.put("fixedUserIDs", JSONArray().apply { ids.forEach { put(it) } })
        }
        viewportUserIds?.let { ids ->
            frame.put("userIDs", JSONArray().apply { ids.forEach { put(it) } })
        }
        socket?.send(frame.toString())
    }

    fun ingestFrameForTesting(jsonText: String, expectedAuthGen: Long) {
        if (expectedAuthGen != activeAuthGen || activeToken.isEmpty()) return
        lastInboundAtMonoMs = monoClockMs()
        val obj = runCatchingLogged(LOG_TAG, "parseTestFrame") { JSONObject(jsonText) }.getOrNull() ?: return
        dispatchSingleFrame(obj, connectionSerial.get(), expectedAuthGen)
    }

    @Synchronized
    private fun openConnection(serial: Long, authGen: Long, initial: Boolean) {
        if (serial != connectionSerial.get()) return
        val wsUrl = OpenMeetingEndpoints.buildUserEventsWebSocketUrl(activeBaseUrl, mutableLastSeq.value)
        if (wsUrl.isEmpty() || activeToken.isBlank()) {
            mutableState.value = EventStreamConnectionState.Disconnected
            return
        }
        mutableState.value = if (initial) EventStreamConnectionState.Connecting else EventStreamConnectionState.Reconnecting

        val request = Request.Builder()
            .url(wsUrl)
            .header("token", activeToken)
            .header("operationID", "ws-${System.currentTimeMillis()}-$serial")
            .build()

        val ws = client.newWebSocket(request, object : WebSocketListener() {
            override fun onOpen(webSocket: WebSocket, response: Response) {
                synchronized(this@UserEventStreamClient) {
                    if (serial != connectionSerial.get() || activeWs !== webSocket) {
                        webSocket.cancel()
                        return
                    }
                    retryAttempt = 0
                    lastInboundAtMonoMs = monoClockMs()
                    if (cachedFixedWatch != null || cachedViewportWatch != null) {
                        writePresenceWatch(webSocket, cachedFixedWatch, cachedViewportWatch)
                    }
                    if (cachedGuildWatch != null) {
                        writeGuildWatch(webSocket, cachedGuildWatch)
                    }
                    mutableState.value = EventStreamConnectionState.Connected
                    startHeartbeat(serial)
                }
            }

            override fun onMessage(webSocket: WebSocket, text: String) {
                if (serial != connectionSerial.get() || authGen != activeAuthGen || activeWs !== webSocket) return
                lastInboundAtMonoMs = monoClockMs()
                val obj = runCatchingLogged(LOG_TAG, "parseWsFrame") { JSONObject(text) }.getOrNull() ?: return
                dispatchSingleFrame(obj, serial, authGen)
            }

            override fun onClosing(webSocket: WebSocket, code: Int, reason: String) {
                webSocket.close(code, reason)
            }

            override fun onClosed(webSocket: WebSocket, code: Int, reason: String) = synchronized(this@UserEventStreamClient) {
                if (serial != connectionSerial.get() || activeWs !== webSocket) return
                activeWs = null
                heartbeatJob?.cancel()
                if (code == WS_CLOSE_SESSION_KICKED) {
                    val terminalSerial = connectionSerial.incrementAndGet()
                    wakeEnqueueWaiters()
                    mutableState.value = EventStreamConnectionState.Disconnected
                    if (authGen == activeAuthGen) {
                        val kickReason = reason.trim().ifEmpty { "duplicated_login" }
                        deliverTerminal(terminalSerial, authGen, UserStreamEvent.SessionKicked(kickReason))
                    }
                    return
                }
                scheduleReconnect(serial, authGen)
            }

            override fun onFailure(webSocket: WebSocket, t: Throwable, response: Response?) = synchronized(this@UserEventStreamClient) {
                if (serial != connectionSerial.get() || activeWs !== webSocket) return
                activeWs = null
                heartbeatJob?.cancel()
                val httpStatus = response?.code ?: 0
                if (httpStatus == 401 || httpStatus == 403 ||
                    httpStatus == 502 || httpStatus == 503 || httpStatus == 504
                ) {
                    val detail = (response?.message.orEmpty() + " " +
                        runCatchingLogged(LOG_TAG, "readFailureBody") {
                            response?.peekBody(4096L)?.string().orEmpty()
                        }.getOrDefault(""))
                    val rejection = AuthRequestPolicy.classifyV2(httpStatus, 0, detail)
                    if (rejection == CredentialRejectionV2.TransientBackendUnavailable ||
                        (rejection == CredentialRejectionV2.None && httpStatus != 401 && httpStatus != 403)
                    ) {
                        scheduleReconnect(serial, authGen)
                        return
                    }
                    if (rejection == CredentialRejectionV2.RecoverableAccessExpired) {
                        val refreshHandler = onRecoverableAccessExpired
                        val usedToken = activeToken
                        if (refreshHandler != null) {
                            scope.launch {
                                val outcome = runCatchingLogged(LOG_TAG, "refreshAccessToken") {
                                    refreshHandler.invoke(usedToken)
                                }.getOrDefault(TokenRefreshOutcome.TransientFailure)
                                synchronized(this@UserEventStreamClient) {
                                    if (authGen != activeAuthGen || serial != connectionSerial.get()) return@synchronized
                                    when (outcome) {
                                        is TokenRefreshOutcome.Refreshed -> {
                                            if (outcome.newToken.isNotBlank()) {
                                                activeToken = outcome.newToken
                                                retryAttempt = 0
                                                val nextSerial = connectionSerial.incrementAndGet()
                                                openConnection(nextSerial, authGen, initial = false)
                                            }
                                        }
                                        TokenRefreshOutcome.TransientFailure -> scheduleReconnect(serial, authGen)
                                        TokenRefreshOutcome.TerminalFailure -> {
                                            mutableState.value = EventStreamConnectionState.Disconnected
                                        }
                                    }
                                }
                            }
                            return
                        }
                    }
                    val terminalSerial = connectionSerial.incrementAndGet()
                    wakeEnqueueWaiters()
                    mutableState.value = EventStreamConnectionState.Disconnected
                    if (authGen == activeAuthGen) {
                        when (rejection) {
                            CredentialRejectionV2.TerminalDuplicatedLogin ->
                                deliverTerminal(terminalSerial, authGen, UserStreamEvent.SessionKicked("duplicated_login"))
                            CredentialRejectionV2.TerminalPasswordChanged ->
                                deliverTerminal(terminalSerial, authGen, UserStreamEvent.SessionKicked("password_changed"))
                            CredentialRejectionV2.TerminalAccountDisabled ->
                                deliverTerminal(terminalSerial, authGen, UserStreamEvent.SessionKicked("account_disabled"))
                            CredentialRejectionV2.TerminalRefreshExpired ->
                                deliverTerminal(terminalSerial, authGen, UserStreamEvent.SessionKicked("refresh_expired"))
                            CredentialRejectionV2.RecoverableAccessExpired ->
                                deliverTerminal(terminalSerial, authGen, UserStreamEvent.SessionAuthRejected("token_expired"))
                            CredentialRejectionV2.None ->
                                deliverTerminal(terminalSerial, authGen, UserStreamEvent.SessionAuthRejected("token_invalid"))
                            else ->
                                deliverTerminal(terminalSerial, authGen, UserStreamEvent.SessionKicked("token_revoked"))
                        }
                    }
                    return
                }
                scheduleReconnect(serial, authGen)
            }
        })
        activeWs = ws
    }

    private fun startHeartbeat(serial: Long) {
        heartbeatJob?.cancel()
        heartbeatJob = scope.launch {
            while (serial == connectionSerial.get()) {
                delay(heartbeatIntervalMs)
                if (serial != connectionSerial.get()) break
                val nowMono = monoClockMs()
                val lastIn = lastInboundAtMonoMs
                if (silenceTimeoutMs > 0L && lastIn > 0L && nowMono - lastIn >= silenceTimeoutMs) {
                    CohavoraLog.w(LOG_TAG, "silenceWatchdogReconnect silentMs=${nowMono - lastIn}")
                    synchronized(this@UserEventStreamClient) {
                        triggerSilentReconnect(serial)
                    }
                    break
                }
                if (!sendPingFrame()) {
                    synchronized(this@UserEventStreamClient) {
                        triggerSilentReconnect(serial)
                    }
                    break
                }
            }
        }
    }

    private fun triggerSilentReconnect(expectedSerial: Long) {
        if (expectedSerial != connectionSerial.get() ||
            activeToken.isBlank() ||
            activeBaseUrl.isBlank() ||
            mutableState.value == EventStreamConnectionState.Disconnected
        ) {
            return
        }
        val nextSerial = connectionSerial.incrementAndGet()
        wakeEnqueueWaiters()
        cancelBackgroundJobs()
        val previous = activeWs.also { activeWs = null }
        previous?.cancel()
        scheduleReconnect(nextSerial, activeAuthGen)
    }

    private fun sendPingFrame(): Boolean {
        val ping = JSONObject()
            .put("type", "ping")
            .put("manualStatus", manualStatusWire)
        return activeWs?.send(ping.toString()) == true
    }

    private fun scheduleReconnect(serial: Long, authGen: Long) {
        if (serial != connectionSerial.get()) return
        mutableState.value = EventStreamConnectionState.Reconnecting
        val delayMs = retryDelay(initialBackoffMs, maxBackoffMs, retryAttempt, Random.nextInt(1000))
        if (retryAttempt < 63) ++retryAttempt

        reconnectJob?.cancel()
        reconnectJob = scope.launch {
            delay(delayMs)
            if (serial == connectionSerial.get() && authGen == activeAuthGen && activeToken.isNotBlank()) {
                openConnection(serial, authGen, initial = false)
            }
        }
    }

    private fun cancelBackgroundJobs() {
        heartbeatJob?.cancel()
        heartbeatJob = null
        reconnectJob?.cancel()
        reconnectJob = null
        foregroundProbeJob?.cancel()
        foregroundProbeJob = null
    }

    private fun wakeEnqueueWaiters() {
        synchronized(enqueueMonitor) {
            enqueueMonitor.notifyAll()
        }
    }

    private fun deliverTerminal(serial: Long, authGen: Long, event: UserStreamEvent) {
        terminalChannel.trySend(PendingDelivery(serial, authGen, event, 0L, isTerminal = true))
    }

    private fun deliver(
        serial: Long,
        authGen: Long,
        event: UserStreamEvent,
        seq: Long = 0L,
        advanceSeqTo: Long = 0L
    ) {
        val item = PendingDelivery(serial, authGen, event, seq, advanceSeqTo)
        while (true) {
            if (serial != connectionSerial.get() || authGen != activeAuthGen) return
            if (deliveryChannel.trySend(item).isSuccess) return
            synchronized(enqueueMonitor) {
                if (serial != connectionSerial.get() || authGen != activeAuthGen) return
                try {
                    enqueueMonitor.wait(5L)
                } catch (_: InterruptedException) {
                    Thread.currentThread().interrupt()
                    return
                }
            }
        }
    }

    private fun isSupportedSessionEventFrame(root: JSONObject): Boolean {
        if (root.has("major")) {
            val major = when (val raw = root.opt("major")) {
                is Int -> raw.toLong()
                is Long -> raw
                else -> return false
            }
            if (major != 1L) return false
        }
        if (root.has("minor")) {
            val minor = when (val raw = root.opt("minor")) {
                is Int -> raw.toLong()
                is Long -> raw
                else -> return false
            }
            if (minor !in 0L..0xffffffffL) return false
        }
        if (root.has("capabilities")) {
            val caps = root.opt("capabilities") as? JSONArray ?: return false
            for (i in 0 until caps.length()) {
                val cap = caps.opt(i) as? String ?: return false
                if (cap.isBlank()) return false
            }
        }
        if (root.has("requiredCapabilities")) {
            val req = root.opt("requiredCapabilities") as? JSONArray ?: return false
            for (i in 0 until req.length()) {
                val cap = req.opt(i) as? String ?: return false
                if (cap.isBlank()) return false
            }
            if (req.length() > 0) return false
        }
        return true
    }

    private fun dispatchSingleFrame(root: JSONObject, serial: Long, authGen: Long) {
        if (serial != connectionSerial.get() || authGen != activeAuthGen) return
        val type = root.safeString("type").trim()
        if (type.isEmpty()) return

        val seq = root.safeLong("seq", 0L)
        val payload = root.optJSONObject("payload") ?: JSONObject()
        var frameDelivered = false
        fun deliverFrame(event: UserStreamEvent) {
            frameDelivered = true
            deliver(serial, authGen, event, seq, advanceSeqTo = seq)
        }
        when (GuildPolicyNative.classifyEventStreamFrameType(type)) {
            GuildPolicyNative.EVENT_FRAME_HELLO_OK -> {
                val latestSeq = payload.safeLong("latestSeq", 0L)
                val syncReset = payload.optBoolean("syncResetRequired", false)
                val selfPresence = payload.optJSONObject("selfPresence")?.let { OpenMeetingJsonParsers.parseUserPresence(it) }
                val activeCall = payload.optJSONObject("activeIncomingCall")?.let { OpenMeetingJsonParsers.parseCallSession(it) }
                val hasActiveSessions = payload.has("activeSessions")
                val activeSessions = OpenMeetingJsonParsers.parseActiveSessionArray(payload.optJSONArray("activeSessions"))
                deliver(serial, authGen, UserStreamEvent.Hello(latestSeq, syncReset, selfPresence, activeCall, activeSessions, hasActiveSessions))
                selfPresence?.let { deliver(serial, authGen, UserStreamEvent.PresenceBatch(listOf(it))) }
                activeCall?.let { deliver(serial, authGen, UserStreamEvent.CallIncoming(it)) }

                val missed = if (syncReset) null else payload.optJSONArray("missedEvents")
                if (missed != null) {
                    for (i in 0 until missed.length()) {
                        val sub = missed.optJSONObject(i) ?: continue
                        val subFrameType = GuildPolicyNative.classifyEventStreamFrameType(sub.safeString("type").trim())
                        if (subFrameType != GuildPolicyNative.EVENT_FRAME_HELLO_OK) {
                            dispatchSingleFrame(sub, serial, authGen)
                        }
                    }
                }
                val baseline = if (syncReset) latestSeq else maxOf(seq, latestSeq)
                if (baseline > 0L) deliver(serial, authGen, UserStreamEvent.SyncSeqAdvanced(baseline))
                return
            }

            GuildPolicyNative.EVENT_FRAME_PONG -> {
                payload.optJSONObject("selfPresence")?.let {
                    deliverFrame(UserStreamEvent.PresenceBatch(listOf(OpenMeetingJsonParsers.parseUserPresence(it))))
                }
            }

            GuildPolicyNative.EVENT_FRAME_SESSION_KICKED -> {
                if (!isSupportedSessionEventFrame(root)) return
                val reason = payload.safeString("reason", "duplicated_login")
                synchronized(this@UserEventStreamClient) {
                    if (serial == connectionSerial.get() && authGen == activeAuthGen) {
                        val terminalSerial = connectionSerial.incrementAndGet()
                        wakeEnqueueWaiters()
                        cancelBackgroundJobs()
                        val ws = activeWs.also { activeWs = null }
                        ws?.close(WS_CLOSE_SESSION_KICKED, reason)
                        mutableState.value = EventStreamConnectionState.Disconnected
                        deliverTerminal(terminalSerial, authGen, UserStreamEvent.SessionKicked(reason))
                    }
                }
                return
            }

            GuildPolicyNative.EVENT_FRAME_SESSION_DEVICES_CHANGED -> {
                if (!isSupportedSessionEventFrame(root)) return
                val arr = payload.optJSONArray("activeSessions") ?: return
                deliverFrame(UserStreamEvent.SessionDevicesChanged(OpenMeetingJsonParsers.parseActiveSessionArray(arr)))
            }

            GuildPolicyNative.EVENT_FRAME_CONTACT_RELATION_UPDATED -> deliverFrame(UserStreamEvent.ContactRelationUpdated)
            GuildPolicyNative.EVENT_FRAME_CONTACT_REQUEST_RECEIVED -> deliverFrame(UserStreamEvent.ContactRequestReceived)
            GuildPolicyNative.EVENT_FRAME_CONTACT_REQUEST_HANDLED -> deliverFrame(UserStreamEvent.ContactRequestHandled)
            GuildPolicyNative.EVENT_FRAME_ORG_TREE_UPDATED -> deliverFrame(UserStreamEvent.OrgTreeUpdated(payload.safeLong("treeVersion", 0L)))
            GuildPolicyNative.EVENT_FRAME_MEETING_INVITED -> deliverFrame(UserStreamEvent.MeetingInvited)
            GuildPolicyNative.EVENT_FRAME_PRESENCE_CHANGED_BATCH -> {
                val arr = payload.optJSONArray("items") ?: return
                val list = ArrayList<UserPresenceItem>(arr.length())
                for (i in 0 until arr.length()) {
                    arr.optJSONObject(i)?.let { list.add(OpenMeetingJsonParsers.parseUserPresence(it)) }
                }
                if (list.isNotEmpty()) deliverFrame(UserStreamEvent.PresenceBatch(list))
            }

            GuildPolicyNative.EVENT_FRAME_CALL_INCOMING -> deliverFrame(UserStreamEvent.CallIncoming(OpenMeetingJsonParsers.parseCallSession(payload)))
            GuildPolicyNative.EVENT_FRAME_CALL_ACCEPTED -> {
                val accepted = OpenMeetingJsonParsers.parseAcceptCallResponse(payload)
                val callId = accepted.session.callId.ifBlank { payload.safeString("callID") }.trim()
                if (callId.isNotBlank()) {
                    sendCallAcceptedAck(serial, authGen, callId)
                }
                deliverFrame(UserStreamEvent.CallAccepted(accepted))
            }
            GuildPolicyNative.EVENT_FRAME_CALL_REJECTED -> deliverFrame(UserStreamEvent.CallRejected(OpenMeetingJsonParsers.parseCallSession(payload)))
            GuildPolicyNative.EVENT_FRAME_CALL_CANCELLED -> deliverFrame(UserStreamEvent.CallCancelled(OpenMeetingJsonParsers.parseCallSession(payload)))
            GuildPolicyNative.EVENT_FRAME_CALL_TIMEOUT -> deliverFrame(UserStreamEvent.CallTimeout(OpenMeetingJsonParsers.parseCallSession(payload)))
            GuildPolicyNative.EVENT_FRAME_CALL_HANDLED_ELSEWHERE -> deliverFrame(
                UserStreamEvent.CallHandledElsewhere(
                    callId = payload.safeString("callID"),
                    action = payload.safeString("action"),
                    handledSessionId = payload.safeString("handledSessionID")
                )
            )
            GuildPolicyNative.EVENT_FRAME_GUILD_JOINED -> deliverFrame(
                UserStreamEvent.GuildJoined(GuildJsonParsers.parseGuildJoinedEvent(payload))
            )
            GuildPolicyNative.EVENT_FRAME_GUILD_LEFT -> deliverFrame(
                UserStreamEvent.GuildLeft(GuildJsonParsers.parseGuildLeftEvent(payload))
            )
            GuildPolicyNative.EVENT_FRAME_GUILD_STRUCTURE_UPDATED -> deliverFrame(
                UserStreamEvent.GuildStructureUpdated(GuildJsonParsers.parseGuildStructureUpdatedEvent(payload))
            )
            GuildPolicyNative.EVENT_FRAME_GUILD_MEMBER_ROLE_UPDATED -> deliverFrame(
                UserStreamEvent.GuildMemberRoleUpdated(GuildJsonParsers.parseGuildMemberRoleUpdatedEvent(payload))
            )
            GuildPolicyNative.EVENT_FRAME_GUILD_VOICE_STATE_UPDATED -> deliverFrame(
                UserStreamEvent.GuildVoiceStateUpdated(GuildJsonParsers.parseVoiceStateUpdatedEvent(payload))
            )
            GuildPolicyNative.EVENT_FRAME_CHANNEL_MESSAGE_CREATED -> deliverFrame(
                UserStreamEvent.ChannelMessageCreated(GuildJsonParsers.parseChannelMessage(payload))
            )
            GuildPolicyNative.EVENT_FRAME_CHANNEL_MESSAGE_UPDATED -> deliverFrame(
                UserStreamEvent.ChannelMessageUpdated(GuildJsonParsers.parseChannelMessage(payload))
            )
            GuildPolicyNative.EVENT_FRAME_CHANNEL_MESSAGE_DELETED -> deliverFrame(
                UserStreamEvent.ChannelMessageDeleted(GuildJsonParsers.parseChannelMessageDeletedEvent(payload))
            )
            GuildPolicyNative.EVENT_FRAME_DM_MESSAGE_CREATED -> deliverFrame(
                UserStreamEvent.DmMessageCreated(GuildJsonParsers.parseDmMessageCreatedEvent(payload))
            )
        }
        if (!frameDelivered && serial == connectionSerial.get() && authGen == activeAuthGen && seq > 0L) {
            deliver(serial, authGen, UserStreamEvent.SyncSeqAdvanced(seq))
        }
    }

    companion object {
        private const val LOG_TAG = "UserEventStreamClient"
        const val WS_CLOSE_SESSION_KICKED = 4001
        const val DEFAULT_SILENCE_TIMEOUT_MS = 50_000L
        const val DEFAULT_FOREGROUND_PROBE_TIMEOUT_MS = 4_000L
        const val DEFAULT_FOREGROUND_IDLE_THRESHOLD_MS = 15_000L
    }
}
