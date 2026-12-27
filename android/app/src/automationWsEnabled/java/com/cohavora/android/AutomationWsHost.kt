// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.os.Handler
import android.os.Looper
import android.os.Process
import android.util.Base64
import com.cohavora.core.designsystem.CustomThemeHost
import com.cohavora.core.kernel.KernelInfoProvider
import com.cohavora.core.media.AndroidDiagnosticsExporter
import com.cohavora.core.media.NativeSurfaceRendererBridge
import com.cohavora.core.media.DiagnosticEventRingBuffer
import com.cohavora.core.media.SurfaceVideoCodecEncoder
import com.cohavora.core.model.AppSettingsState
import com.cohavora.core.model.AppearanceMode
import com.cohavora.core.model.AudioRoute
import com.cohavora.core.model.MeetingLayoutMode
import com.cohavora.core.model.RoomConnectionBannerState
import com.cohavora.core.model.ShareQualityMode
import com.cohavora.core.model.StartupPhase
import com.cohavora.core.model.VideoCodecPreference
import com.cohavora.core.model.ViewportIntentUi
import com.cohavora.core.model.VisualEffectMode
import com.cohavora.kernel.AutomationWsBridge
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.lang.ref.WeakReference
import java.security.MessageDigest
import java.util.concurrent.atomic.AtomicBoolean

internal class AutomationWsHost(
    activity: MainActivity,
    private val app: CohavoraApplication
) {
    private val activityRef = WeakReference(activity)
    private val mainHandler = Handler(Looper.getMainLooper())
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)

    @Volatile
    private var serverHandle: Long = 0L

    private var lastViewportIntent = ViewportIntentUi()

    fun start(port: Int, secret: String, readyFilePath: String?): Boolean {
        if (!isOptInBuild() || !AutomationWsBridge.isSupported()) {
            return false
        }
        if (port !in 0..65535 || secret.isEmpty()) {
            return false
        }
        val safeReadyPath = sanitizeReadyFilePath(readyFilePath)
        if (readyFilePath != null && readyFilePath.isNotBlank() && safeReadyPath == null) {
            return false
        }

        val testCamFile = File(app.filesDir, "automation_test_camera.i420")
        runCatching {
            if (testCamFile.isFile && testCamFile.length() > 12L) {
                android.system.Os.setenv("COHAVORA_TEST_CAMERA_I420_PATH", testCamFile.absolutePath, true)
            } else {
                android.system.Os.unsetenv("COHAVORA_TEST_CAMERA_I420_PATH")
            }
        }

        val handle = AutomationWsBridge.create()
        if (handle == 0L) {
            return false
        }

        val callback = AutomationWsBridge.RequestCallback { requestHandle, requestType, requestDataJson ->
            val enqueuedNs = System.nanoTime()
            val dispatched = mainHandler.post {
                handleRequestOnMainThread(requestHandle, requestType, requestDataJson, enqueuedNs)
            }
            if (!dispatched) {
                AutomationWsBridge.completeRequest(
                    requestHandle,
                    false,
                    STATUS_SHUTTING_DOWN,
                    "Android main looper is shutting down.",
                    null
                )
            }
        }

        val st = AutomationWsBridge.start(handle, port, secret, safeReadyPath, callback)
        if (st != 0) {
            AutomationWsBridge.destroy(handle)
            return false
        }
        serverHandle = handle
        installStateObservers()
        return true
    }

    fun stop() {
        val handle = serverHandle
        serverHandle = 0L
        scope.cancel()
        if (handle != 0L) {
            if (AutomationWsBridge.isSupported()) {
                val payload = JSONObject().put("shuttingDown", true).toString()
                AutomationWsBridge.publishEvent(handle, SUB_GENERAL, "AppShuttingDown", payload)
            }
            AutomationWsBridge.stop(handle)
            AutomationWsBridge.destroy(handle)
        }
    }

    private fun sanitizeReadyFilePath(raw: String?): String? {
        val trimmed = raw?.trim().orEmpty()
        if (trimmed.isEmpty()) return null
        return runCatching {
            val candidate = File(trimmed).canonicalFile
            val filesRoot = app.filesDir.canonicalFile
            val cacheRoot = app.cacheDir.canonicalFile
            val inFiles = candidate.path.startsWith(filesRoot.path + File.separator)
            val inCache = candidate.path.startsWith(cacheRoot.path + File.separator)
            if (inFiles || inCache) candidate.path else null
        }.getOrNull()
    }

    private fun publishEvent(subscriptionBit: Int, eventType: String, payload: JSONObject) {
        val handle = serverHandle
        if (handle != 0L) {
            AutomationWsBridge.publishEvent(handle, subscriptionBit, eventType, payload.toString())
        }
    }

    private fun installStateObservers() {
        scope.launch {
            app.sessionController.uiState
                .map { Triple(it.isAuthenticated, it.currentUser?.userId.orEmpty(), it.currentUser?.nickname.orEmpty()) }
                .distinctUntilChanged()
                .collect { (authed, uid, nickname) ->
                    publishEvent(
                        SUB_AUTH,
                        "AuthStateChanged",
                        JSONObject()
                            .put("loggedIn", authed)
                            .put("userId", uid)
                            .put("nickname", nickname)
                    )
                }
        }

        scope.launch {
            app.meetingEngine.uiState
                .map {
                    listOf(
                        it.meetingId,
                        it.connectionState.name,
                        it.startupPhase.name,
                        it.startupOutcome.name,
                        it.operationalReady,
                        it.startupCommitted
                    )
                }
                .distinctUntilChanged()
                .collect {
                    val st = app.meetingEngine.uiState.value
                    publishEvent(
                        SUB_SESSION_LIFECYCLE,
                        "SessionLifecycleChanged",
                        JSONObject()
                            .put("meetingId", st.meetingId)
                            .put("stateName", st.connectionState.name)
                            .put("phase", st.startupPhase.name)
                            .put("startupOutcome", st.startupOutcome.name)
                            .put("isMeetingReady", st.operationalReady)
                            .put("startupCommitted", st.startupCommitted)
                    )
                }
        }

        scope.launch {
            app.meetingEngine.uiState
                .map { Triple(it.micEnabled, it.camEnabled, it.activeScreenShareTrackKey.orEmpty()) }
                .distinctUntilChanged()
                .collect { (mic, cam, shareKey) ->
                    publishEvent(
                        SUB_TRACKS,
                        "LocalTrackStateChanged",
                        JSONObject()
                            .put("micEnabled", mic)
                            .put("camEnabled", cam)
                            .put("activeScreenShareTrackKey", shareKey)
                    )
                }
        }

        scope.launch {
            app.meetingEngine.uiState
                .map { Pair(it.e2eeEnabled, it.canRecoverE2eeKey) }
                .distinctUntilChanged()
                .collect { (e2ee, canRecover) ->
                    publishEvent(
                        SUB_E2EE,
                        "E2eeStateChanged",
                        JSONObject()
                            .put("e2eeEnabled", e2ee)
                            .put("canRecoverKey", canRecover)
                    )
                }
        }

        scope.launch {
            app.meetingEngine.screenShareState
                .map {
                    listOf(
                        it.active,
                        it.starting,
                        it.paused,
                        it.width,
                        it.height,
                        it.statusMessage.orEmpty()
                    )
                }
                .distinctUntilChanged()
                .collect {
                    val sh = app.meetingEngine.screenShareState.value
                    publishEvent(
                        SUB_TRACKS,
                        "ScreenShareChanged",
                        JSONObject()
                            .put("active", sh.active)
                            .put("starting", sh.starting)
                            .put("paused", sh.paused)
                            .put("width", sh.width)
                            .put("height", sh.height)
                            .put("encodedFrames", sh.encodedFrames)
                            .put("uplinkFrames", sh.uplinkFrames)
                            .put("encoderName", sh.encoderName)
                            .put("statusMessage", sh.statusMessage.orEmpty())
                    )
                }
        }
    }

    private fun handleRequestOnMainThread(
        requestHandle: Long,
        requestType: String,
        requestDataJson: String,
        enqueuedNs: Long
    ) {
        val done = AtomicBoolean(false)
        fun completeOnce(
            ok: Boolean,
            statusCode: Int,
            comment: String? = null,
            data: JSONObject = JSONObject()
        ) {
            if (done.compareAndSet(false, true)) {
                AutomationWsBridge.completeRequest(
                    requestHandle,
                    ok,
                    statusCode,
                    comment,
                    data.toString()
                )
            }
        }

        try {
            val req = runCatching {
                if (requestDataJson.isBlank()) JSONObject() else JSONObject(requestDataJson)
            }.getOrElse {
                completeOnce(false, STATUS_INVALID_FIELD, "Invalid JSON requestData.")
                return
            }

            when (requestType) {
                "GetVersion" -> {
                    val ver = runCatching { BuildConfig.VERSION_NAME }.getOrDefault("1.0.0")
                    completeOnce(
                        true,
                        STATUS_OK,
                        data = JSONObject()
                            .put("appName", "Cohavora")
                            .put("appVersion", ver)
                            .put("rpcVersion", 1)
                            .put("platform", "android")
                            .put("buildType", BuildConfig.BUILD_TYPE)
                            .put("pid", Process.myPid())
                            .put("headless", false)
                    )
                }

                "PingUiThread" -> {
                    val latencyMs = (System.nanoTime() - enqueuedNs) / 1_000_000.0
                    completeOnce(
                        true,
                        STATUS_OK,
                        data = JSONObject()
                            .put("uiThreadAlive", true)
                            .put("queueLatencyMs", latencyMs)
                            .put("appInForeground", app.appInForeground.value)
                            .put("hasActiveMeeting", app.meetingEngine.uiState.value.hasActiveMeeting)
                    )
                }

                "GetProcessDiagnostics" -> {
                    val room = app.meetingEngine.uiState.value
                    val resources = NativeSurfaceRendererBridge.resourceCounts()?.let { counts ->
                        JSONObject().apply {
                            listOf("eglContext", "eglSurface", "eglImage", "javaSurface",
                                "javaMediaCodec", "javaInputSurface").forEachIndexed { i, key ->
                                put(key, JSONObject().put("live", counts[i * 2]).put("acquired", counts[i * 2 + 1]))
                            }
                        }
                    }
                    val openFdCount = runCatching {
                        java.io.File("/proc/self/fd").list()?.count { it.isNotEmpty() && it.all(Char::isDigit) }
                    }.getOrNull()
                    completeOnce(
                        true,
                        STATUS_OK,
                        data = JSONObject()
                            .put("platform", "android")
                            .put("appInForeground", app.appInForeground.value)
                            .put("isRealMeetingActive", room.isRealMeetingActive)
                            .put("startupPhase", room.startupPhase.name)
                            .put("startupOutcome", room.startupOutcome.name)
                            .put("startupCommitted", room.startupCommitted)
                            .put("operationalReady", room.operationalReady)
                            .put("openFdCount", openFdCount ?: JSONObject.NULL)
                            .put("androidRenderer", resources)
                    )
                }

                "ExportDiagnosticsBundle" -> {
                    val savedSettings = app.settingsStore.state.value
                    val savedRoom = app.meetingEngine.uiState.value
                    val savedLiveTicker = app.meetingEngine.liveTicker.value
                    val savedRendererMetrics = app.meetingEngine.rendererMetrics.value
                    val savedShare = app.meetingEngine.screenShareState.value
                    val appVersion = runCatching { BuildConfig.VERSION_NAME }.getOrDefault("1.0.0")

                    scope.launch {
                        try {
                            val result = withContext(Dispatchers.IO) {
                                runCatching {
                                    val kernel = KernelInfoProvider.probe()
                                    val hwAvc = SurfaceVideoCodecEncoder.probeHardwareAvcName()
                                    val report = AndroidDiagnosticsExporter.buildRedactedJsonReport(
                                        appVersion = appVersion,
                                        abiInfo = kernel.abiTag,
                                        kernelLoaded = kernel.loaded,
                                        e2eeAvailable = kernel.e2eeAvailable,
                                        encoderPreference = "${kernel.encoderPreference} ($hwAvc)",
                                        settings = savedSettings,
                                        roomState = savedRoom,
                                        shareState = savedShare,
                                        liveTicker = savedLiveTicker,
                                        rendererMetrics = savedRendererMetrics
                                    )
                                    val outFile = AndroidDiagnosticsExporter.exportToCache(app, report)
                                    val rawBytes = outFile.readBytes()
                                    val shaHex = MessageDigest.getInstance("SHA-256")
                                        .digest(rawBytes)
                                        .joinToString("") { "%02x".format(it) }
                                    Triple(outFile, rawBytes.size.toLong(), shaHex)
                                }
                            }
                            result.onSuccess { (outFile, sizeBytes, shaHex) ->
                                DiagnosticEventRingBuffer.record(
                                    "Diag",
                                    "INFO",
                                    "exported redacted report via automation ws"
                                )
                                completeOnce(
                                    true,
                                    STATUS_OK,
                                    data = JSONObject()
                                        .put("ok", true)
                                        .put("reportPath", outFile.absolutePath)
                                        .put("reportDirectory", outFile.parentFile?.absolutePath.orEmpty())
                                        .put("fileName", outFile.name)
                                        .put("sizeBytes", sizeBytes)
                                        .put("sha256", shaHex)
                                )
                            }.onFailure { err ->
                                completeOnce(
                                    false,
                                    STATUS_INTERNAL_ERROR,
                                    err.message ?: "Android diagnostics export failed."
                                )
                            }
                        } finally {
                            completeOnce(false, STATUS_SHUTTING_DOWN, "Cancelled during host shutdown.")
                        }
                    }
                }

                "GetAuthState" -> {
                    val st = app.sessionController.uiState.value
                    completeOnce(
                        true,
                        STATUS_OK,
                        data = JSONObject()
                            .put("loggedIn", st.isAuthenticated)
                            .put("userId", st.currentUser?.userId.orEmpty())
                            .put("nickname", st.currentUser?.nickname.orEmpty())
                            .put("authBusy", st.authBusy)
                    )
                }

                "Login" -> {
                    val account = req.optString("account", req.optString("username", "")).trim()
                    val password = req.optString("password", "")
                    if (account.isEmpty() || password.isEmpty()) {
                        completeOnce(false, STATUS_INVALID_FIELD, "account and password are required.")
                        return
                    }
                    val current = app.sessionController.uiState.value
                    if (current.isAuthenticated) {
                        completeOnce(false, STATUS_INVALID_STATE, "Client is already signed in.")
                        return
                    }
                    val serverUrl: String = req.optString("serviceUrl", req.optString("service_url", "")).trim()
                        .ifEmpty { current.savedMeta.serverUrl }
                    if (serverUrl.isEmpty()) {
                        completeOnce(false, STATUS_INVALID_FIELD, "serviceUrl is required.")
                        return
                    }
                    val regUrl = req.optString("regUrl", req.optString("reg_url", "")).trim()
                        .ifEmpty { serverUrl }
                    val allowInsecure = if (req.has("allowInsecureHttp")) {
                        req.optBoolean("allowInsecureHttp", false)
                    } else {
                        serverUrl.startsWith("http://", ignoreCase = true)
                    }
                    val remember = req.optBoolean("remember", false)
                    val autoLogin = req.optBoolean("autoLogin", req.optBoolean("auto_login", false))

                    app.sessionController.login(
                        account = account,
                        password = password,
                        serverUrl = serverUrl,
                        regUrl = regUrl,
                        allowInsecureHttp = allowInsecure,
                        remember = remember,
                        autoLogin = autoLogin
                    )

                    scope.launch {
                        try {
                            val settled = withTimeoutOrNull(20_000L) {
                                while (true) {
                                    val st = app.sessionController.uiState.value
                                    if (!st.authBusy && (st.isAuthenticated || !st.authError.isNullOrBlank())) {
                                        return@withTimeoutOrNull st
                                    }
                                    delay(50L)
                                }
                                @Suppress("UNREACHABLE_CODE")
                                app.sessionController.uiState.value
                            }
                            if (settled == null) {
                                completeOnce(false, STATUS_TIMEOUT, "Timed out waiting for Android login settlement.")
                            } else if (settled.isAuthenticated) {
                                completeOnce(
                                    true,
                                    STATUS_OK,
                                    data = JSONObject()
                                        .put("ok", true)
                                        .put("userId", settled.currentUser?.userId.orEmpty())
                                        .put("nickname", settled.currentUser?.nickname.orEmpty())
                                )
                            } else {
                                completeOnce(
                                    false,
                                    STATUS_INVALID_STATE,
                                    settled.authError ?: "Login failed."
                                )
                            }
                        } finally {
                            completeOnce(false, STATUS_SHUTTING_DOWN, "Cancelled during host shutdown.")
                        }
                    }
                }

                "Logout" -> {
                    val wasLoggedIn = app.sessionController.uiState.value.isAuthenticated
                    if (wasLoggedIn) {
                        app.sessionController.logout()
                    }
                    completeOnce(
                        true,
                        STATUS_OK,
                        data = JSONObject().put("ok", true).put("wasLoggedIn", wasLoggedIn)
                    )
                }

                "GetClientPreferences" -> {
                    completeOnce(true, STATUS_OK, data = serializePreferences())
                }

                "SetClientPreferences" -> {
                    val wantClearCustom = req.optBoolean("clearCustomTheme", false)
                    val zipB64 = req.optString("customThemeZipBase64", "").trim()
                    val shareCode = req.optString("customThemeShareCode", "").trim()
                    val applyPrefs = { forceCustomMode: Boolean ->
                        app.settingsStore.update { cur ->
                            var next = cur
                            if (req.has("enableMicrophoneOnJoin")) {
                                next = next.copy(autoMicOnJoin = req.optBoolean("enableMicrophoneOnJoin", next.autoMicOnJoin))
                            }
                            if (req.has("enableCameraOnJoin")) {
                                next = next.copy(autoCamOnJoin = req.optBoolean("enableCameraOnJoin", next.autoCamOnJoin))
                            }
                            if (req.has("preferFrontCamera")) {
                                next = next.copy(preferFrontCamera = req.optBoolean("preferFrontCamera", next.preferFrontCamera))
                            }
                            val e2eeFlag = when {
                                req.has("allMeetingsE2ee") -> req.optBoolean("allMeetingsE2ee", next.e2eeDefault)
                                req.has("e2eeDefault") -> req.optBoolean("e2eeDefault", next.e2eeDefault)
                                else -> null
                            }
                            if (e2eeFlag != null) {
                                next = next.copy(e2eeDefault = e2eeFlag)
                            }
                            if (req.has("theme")) {
                                next = next.copy(appearanceMode = AppearanceMode.fromKey(req.optString("theme")))
                            }
                            if (forceCustomMode) {
                                next = next.copy(visualEffectMode = VisualEffectMode.Custom)
                            } else if (wantClearCustom && next.visualEffectMode == VisualEffectMode.Custom) {
                                next = next.copy(visualEffectMode = VisualEffectMode.Simple)
                            }
                            if (req.has("visualEffectMode")) {
                                val rawFx = req.optString("visualEffectMode").trim().lowercase()
                                val normalizedFx = if (rawFx == "simple") "off" else rawFx
                                next = next.copy(visualEffectMode = VisualEffectMode.fromKey(normalizedFx))
                            }
                            if (req.has("panelOpacityPercent")) {
                                val pct = req.optInt("panelOpacityPercent", AppSettingsState.BASE_PANEL_OPACITY_PERCENT)
                                next = next.copy(panelOpacityDelta = AppSettingsState.panelOpacityDeltaFromPercent(pct))
                            } else if (req.has("panelOpacityDelta")) {
                                val delta = req.optInt("panelOpacityDelta", next.panelOpacityDelta)
                                next = next.copy(panelOpacityDelta = AppSettingsState.clampPanelOpacityDelta(delta))
                            }
                            if (req.has("cameraVideoCodec")) {
                                val codecName = req.optString("cameraVideoCodec")
                                VideoCodecPreference.entries.firstOrNull {
                                    it.name.equals(codecName, ignoreCase = true)
                                }?.let { next = next.copy(codecPreference = it) }
                            }
                            if (req.has("audioRoute")) {
                                val routeName = req.optString("audioRoute")
                                AudioRoute.entries.firstOrNull {
                                    it.name.equals(routeName, ignoreCase = true)
                                }?.let { next = next.copy(audioRoute = it) }
                            }
                            if (req.has("shareQualityMode")) {
                                val modeName = req.optString("shareQualityMode")
                                ShareQualityMode.entries.firstOrNull {
                                    it.name.equals(modeName, ignoreCase = true)
                                }?.let { next = next.copy(shareQualityMode = it) }
                            }
                            next
                        }
                        if (req.optBoolean("clearE2eeKey", req.optBoolean("clear_e2ee_key", false))) {
                            app.sessionController.clearMeetingKey()
                        }
                    }

                    if (wantClearCustom || zipB64.isNotEmpty() || shareCode.isNotEmpty()) {
                        scope.launch {
                            try {
                                var appliedCustom = false
                                if (wantClearCustom) {
                                    withContext(Dispatchers.IO) {
                                        CustomThemeHost.clear(app)
                                    }
                                }
                                if (zipB64.isNotEmpty()) {
                                    val decoded = runCatching { Base64.decode(zipB64, Base64.DEFAULT) }.getOrNull()
                                    if (decoded == null || decoded.isEmpty()) {
                                        completeOnce(false, STATUS_INVALID_FIELD, "Invalid customThemeZipBase64 payload.")
                                        return@launch
                                    }
                                    val res = withContext(Dispatchers.IO) {
                                        CustomThemeHost.applyZipBytes(app, decoded)
                                    }
                                    if (!res.ok) {
                                        completeOnce(false, STATUS_INVALID_FIELD, "Custom theme zip rejected: ${res.errorCode} ${res.errorMessage}")
                                        return@launch
                                    }
                                    appliedCustom = true
                                } else if (shareCode.isNotEmpty()) {
                                    val res = withContext(Dispatchers.IO) {
                                        CustomThemeHost.applyShareCode(app, shareCode)
                                    }
                                    if (!res.ok) {
                                        completeOnce(false, STATUS_INVALID_FIELD, "Custom theme share code rejected: ${res.errorCode} ${res.errorMessage}")
                                        return@launch
                                    }
                                    appliedCustom = true
                                }
                                applyPrefs(appliedCustom)
                                completeOnce(true, STATUS_OK, data = serializePreferences())
                            } finally {
                                completeOnce(false, STATUS_SHUTTING_DOWN, "Cancelled during host shutdown.")
                            }
                        }
                    } else {
                        applyPrefs(false)
                        completeOnce(true, STATUS_OK, data = serializePreferences())
                    }
                }

                "GetSessionState" -> {
                    val room = app.meetingEngine.uiState.value
                    val session = app.sessionController.uiState.value
                    val share = app.meetingEngine.screenShareState.value
                    val lifecycle = JSONObject()
                        .put("phase", room.startupPhase.name)
                        .put("startupOutcome", room.startupOutcome.name)
                        .put("audioState", room.audioStartupState.name)
                        .put("videoState", room.videoStartupState.name)
                        .put("encryptionRequired", room.e2eeEnabled)
                        .put("startupCommitted", room.startupCommitted)
                    val participantsArray = JSONArray()
                    for (p in room.participants) {
                        participantsArray.put(
                            JSONObject()
                                .put("identity", p.identity)
                                .put("displayName", p.displayName)
                                .put("isLocal", p.isLocal)
                                .put("audioMuted", p.audioMuted)
                                .put("videoEnabled", p.videoEnabled)
                                .put("screenShareActive", p.screenShareActive)
                        )
                    }
                    val shareObj = JSONObject()
                        .put("active", share.active)
                        .put("starting", share.starting)
                        .put("paused", share.paused)
                        .put("width", share.width)
                        .put("height", share.height)
                        .put("targetFps", share.targetFps)
                        .put("encodedFrames", share.encodedFrames)
                        .put("uplinkFrames", share.uplinkFrames)
                        .put("encoderName", share.encoderName)
                        .put("estimatedBitrateKbps", share.estimatedBitrateKbps)
                        .put("statusMessage", share.statusMessage.orEmpty())
                    completeOnce(
                        true,
                        STATUS_OK,
                        data = JSONObject()
                            .put("hasActiveRoom", room.hasActiveMeeting || room.connectionState == RoomConnectionBannerState.Leaving)
                            .put("stateName", room.connectionState.name)
                            .put("meetingId", room.meetingId)
                            .put("meetingCode", room.meetingCode)
                            .put("isMeetingReady", room.operationalReady)
                            .put("isHost", session.isActiveMeetingHost || room.localIsHost)
                            .put("localIsHost", room.localIsHost)
                            .put("allMutedByHost", room.allMutedByHost)
                            .put("spotlightParticipantId", room.spotlightParticipantId.orEmpty())
                            .put("participantCount", room.participants.size)
                            .put("remoteParticipantCount", room.participants.count { !it.isLocal })
                            .put("participants", participantsArray)
                            .put("chatCount", room.chatMessages.size)
                            .put("upcomingCount", session.meetings.size)
                            .put("friendCount", session.contacts.size)
                            .put("localAudioMuted", !room.micEnabled)
                            .put("localVideoEnabled", room.camEnabled)
                            .put("activeScreenShareTrackKey", room.activeScreenShareTrackKey.orEmpty())
                            .put("screenShare", shareObj)
                            .put("lifecycle", lifecycle)
                    )
                }

                "StartQuickMeeting" -> {
                    val session = app.sessionController.uiState.value
                    if (!session.isAuthenticated) {
                        completeOnce(false, STATUS_INVALID_STATE, "Client is not signed in.")
                        return
                    }
                    if (session.actionBusy || app.meetingEngine.uiState.value.hasActiveMeeting) {
                        completeOnce(false, STATUS_INVALID_STATE, "Another meeting operation is already active.")
                        return
                    }
                    app.sessionController.createImmediateMeeting()
                    scope.launch {
                        try {
                            val settled = withTimeoutOrNull(20_000L) {
                                delay(80L)
                                while (true) {
                                    val s = app.sessionController.uiState.value
                                    val r = app.meetingEngine.uiState.value
                                    if (!s.actionBusy && (r.hasActiveMeeting || s.activeMeetingId.isNotEmpty() || !s.statusMessage.isNullOrBlank())) {
                                        return@withTimeoutOrNull Pair(s, r)
                                    }
                                    delay(50L)
                                }
                                @Suppress("UNREACHABLE_CODE")
                                Pair(app.sessionController.uiState.value, app.meetingEngine.uiState.value)
                            }
                            if (settled == null) {
                                completeOnce(false, STATUS_TIMEOUT, "Timed out starting quick meeting.")
                            } else {
                                val (s, r) = settled
                                val mid = s.activeMeetingId.ifEmpty { r.meetingId }
                                if (mid.isNotEmpty()) {
                                    completeOnce(true, STATUS_OK, data = JSONObject().put("ok", true).put("meetingId", mid))
                                } else {
                                    completeOnce(false, STATUS_INVALID_STATE, s.statusMessage ?: "StartQuickMeeting failed.")
                                }
                            }
                        } finally {
                            completeOnce(false, STATUS_SHUTTING_DOWN, "Cancelled during host shutdown.")
                        }
                    }
                }

                "JoinMeeting" -> {
                    val meetingId = req.optString("meetingId", req.optString("meeting_id", "")).trim()
                    if (meetingId.isEmpty()) {
                        completeOnce(false, STATUS_INVALID_FIELD, "meetingId is required.")
                        return
                    }
                    val password = req.optString("password", "")
                    val e2eeKey = if (req.has("e2eeKey")) req.optString("e2eeKey", "") else null
                    val e2eeRequired = when {
                        req.has("e2eeRequired") -> req.optBoolean("e2eeRequired", true)
                        req.has("enableE2ee") -> req.optBoolean("enableE2ee", true)
                        else -> null
                    }
                    if (!e2eeKey.isNullOrEmpty() && e2eeRequired == false) {
                        completeOnce(false, STATUS_INVALID_FIELD, "e2eeKey requires e2eeRequired=true.")
                        return
                    }
                    val micOn = if (req.has("micOn")) req.optBoolean("micOn") else null
                    val camOn = if (req.has("camOn")) req.optBoolean("camOn") else null
                    lastViewportIntent = ViewportIntentUi()
                    app.sessionController.clearMeetingViewportCommand()

                    val admission = kotlinx.coroutines.CompletableDeferred<Pair<Boolean, String>>()
                    app.sessionController.executeJoinMeeting(
                        meetingId = meetingId,
                        password = password,
                        titleOverride = null,
                        micOn = micOn,
                        camOn = camOn,
                        enableE2ee = e2eeRequired,
                        e2eeKey = e2eeKey,
                        displayNameOverride = null,
                        onOutcome = { ok, message ->
                            admission.complete(ok to if (ok) app.sessionController.uiState.value.activeMeetingId else message)
                        }
                    )
                    scope.launch {
                        try {
                            val result = withTimeoutOrNull(20_000L) { admission.await() }
                            if (result == null) {
                                completeOnce(false, STATUS_TIMEOUT, "Timed out waiting for JoinMeeting admission.")
                            } else if (!result.first || result.second.isEmpty()) {
                                completeOnce(false, STATUS_INVALID_STATE, if (result.first) "JoinMeeting failed." else result.second)
                            } else {
                                completeOnce(true, STATUS_OK, data = JSONObject().put("ok", true).put("meetingId", result.second))
                            }
                        } finally {
                            completeOnce(false, STATUS_SHUTTING_DOWN, "Cancelled during host shutdown.")
                        }
                    }
                }

                "LeaveMeeting" -> {
                    lastViewportIntent = ViewportIntentUi()
                    app.sessionController.clearMeetingViewportCommand()
                    app.sessionController.leaveActiveMeeting()
                    app.sessionController.navigateOutOfMeeting()
                    completeOnce(true, STATUS_OK, data = JSONObject().put("ok", true).put("endedForAll", false))
                }

                "EndMeeting" -> {
                    val session = app.sessionController.uiState.value
                    if (!session.isActiveMeetingHost) {
                        completeOnce(false, STATUS_INVALID_STATE, "Only the host can end the meeting for everyone.")
                        return
                    }
                    lastViewportIntent = ViewportIntentUi()
                    app.sessionController.clearMeetingViewportCommand()
                    var finished = false
                    app.sessionController.endActiveMeetingForAll {
                        app.sessionController.navigateOutOfMeeting()
                        finished = true
                        completeOnce(true, STATUS_OK, data = JSONObject().put("ok", true).put("endedForAll", true))
                    }
                    scope.launch {
                        try {
                            val ok = withTimeoutOrNull(20_000L) {
                                while (!finished && app.sessionController.uiState.value.endingMeetingBusy) {
                                    delay(50L)
                                }
                                finished
                            } ?: false
                            if (!ok) {
                                completeOnce(false, STATUS_TIMEOUT, "EndMeeting did not finish cleanly.")
                            }
                        } finally {
                            completeOnce(false, STATUS_SHUTTING_DOWN, "Cancelled during host shutdown.")
                        }
                    }
                }

                "SetMicEnabled" -> {
                    if (!req.has("enabled")) {
                        completeOnce(false, STATUS_INVALID_FIELD, "Boolean 'enabled' is required.")
                        return
                    }
                    val enabled = req.optBoolean("enabled", false)
                    app.meetingEngine.setMicrophone(enabled)
                    completeOnce(
                        true,
                        STATUS_OK,
                        data = JSONObject().put("ok", true).put("enabled", enabled)
                    )
                }

                "SetCameraEnabled" -> {
                    if (!req.has("enabled")) {
                        completeOnce(false, STATUS_INVALID_FIELD, "Boolean 'enabled' is required.")
                        return
                    }
                    val enabled = req.optBoolean("enabled", false)
                    app.meetingEngine.setCamera(enabled)
                    completeOnce(
                        true,
                        STATUS_OK,
                        data = JSONObject().put("ok", true).put("enabled", enabled)
                    )
                }

                "StartScreenShare" -> {
                    completeOnce(
                        false,
                        STATUS_INVALID_STATE,
                        "Android screen sharing requires OS MediaProjection permission dialog via UIA/hybrid driver."
                    )
                }

                "StopScreenShare" -> {
                    app.meetingEngine.stopScreenShare()
                    completeOnce(true, STATUS_OK, data = JSONObject().put("ok", true))
                }

                "SetLayoutMode" -> {
                    val modeRaw = req.optString("mode", "grid").lowercase()
                    val mode = when (modeRaw) {
                        "grid" -> MeetingLayoutMode.Grid2x2
                        "speaker" -> MeetingLayoutMode.SpeakerFocus
                        "pip" -> MeetingLayoutMode.ImmersivePip
                        else -> {
                            completeOnce(false, STATUS_INVALID_FIELD, "Unsupported mode: $modeRaw")
                            return
                        }
                    }
                    val pageSize = req.optInt("pageSize", lastViewportIntent.pageSize).coerceIn(1, 49)
                    lastViewportIntent = lastViewportIntent.copy(layoutMode = mode, page = 0, pageSize = pageSize)
                    app.sessionController.dispatchMeetingViewportCommand(
                        layoutMode = mode,
                        page = 0,
                        clearPinned = true
                    )
                    completeOnce(
                        true,
                        STATUS_OK,
                        data = JSONObject().put("ok", true).put("mode", modeRaw).put("pageSize", pageSize)
                    )
                }

                "SetViewportPage" -> {
                    val page = if (req.has("page")) {
                        req.optInt("page", 0).coerceAtLeast(0)
                    } else if (req.has("delta")) {
                        (lastViewportIntent.page + req.optInt("delta", 0)).coerceAtLeast(0)
                    } else {
                        completeOnce(false, STATUS_INVALID_FIELD, "Provide 'page' or 'delta'.")
                        return
                    }
                    lastViewportIntent = lastViewportIntent.copy(page = page)
                    app.sessionController.dispatchMeetingViewportCommand(page = page)
                    completeOnce(true, STATUS_OK, data = JSONObject().put("ok", true).put("page", page))
                }

                "GetMediaPlanSnapshot" -> {
                    val mp = app.meetingEngine.uiState.value.remoteMediaPlan
                    completeOnce(
                        true,
                        STATUS_OK,
                        data = JSONObject()
                            .put("enabled", mp.enabled)
                            .put("roomGeneration", mp.roomGeneration)
                            .put("catalogRevision", mp.catalogRevision)
                            .put("policyRevision", mp.policyRevision)
                            .put("viewRevision", mp.viewRevision)
                            .put("page", mp.page)
                            .put("pageCount", mp.pageCount)
                            .put("effectiveMode", mp.effectiveMode)
                            .put("accepted", mp.accepted)
                            .put("selectedVideoCount", mp.selectedVideoTrackKeys.size)
                            .put("selectedAudioCount", mp.selectedAudioCount)
                    )
                }

                "GetTrackRenderStats" -> {
                    val rm = app.meetingEngine.rendererMetrics.value
                    val share = app.meetingEngine.screenShareState.value
                    val qos = app.meetingEngine.liveTicker.value.qosMetrics
                    completeOnce(
                        true,
                        STATUS_OK,
                        data = JSONObject()
                            .put(
                                "render",
                                JSONObject()
                                    .put("rendererModeLabel", rm.rendererModeLabel)
                                    .put("activeSurfaces", rm.activeSurfaces)
                                    .put("hwZeroCopyFrames", rm.hwZeroCopyFrames)
                                    .put("i420GpuFrames", rm.i420GpuFrames)
                                    .put("droppedFrames", rm.droppedFrames)
                                    .put("cpuSyncFallbacks", rm.cpuSyncFallbacks)
                            )
                            .put(
                                "screenShare",
                                JSONObject()
                                    .put("active", share.active)
                                    .put("starting", share.starting)
                                    .put("paused", share.paused)
                                    .put("width", share.width)
                                    .put("height", share.height)
                                    .put("encodedFrames", share.encodedFrames)
                                    .put("uplinkFrames", share.uplinkFrames)
                                    .put("encoderName", share.encoderName)
                                    .put("estimatedBitrateKbps", share.estimatedBitrateKbps)
                            )
                            .put(
                                "qos",
                                JSONObject()
                                    .put("available", qos.available)
                                    .put("rttMs", qos.rttMs)
                                    .put("videoSendResolution", qos.videoSendResolution)
                                    .put("videoSendFps", qos.videoSendFps)
                                    .put("videoSendCodec", qos.videoSendCodec)
                                    .put("videoRecvResolution", qos.videoRecvResolution)
                                    .put("videoRecvFps", qos.videoRecvFps)
                                    .put("videoRecvCodec", qos.videoRecvCodec)
                            )
                    )
                }

                "GetE2eeState" -> {
                    val session = app.sessionController.uiState.value
                    val room = app.meetingEngine.uiState.value
                    val secDefault = app.settingsStore.state.value.e2eeDefault
                    completeOnce(
                        true,
                        STATUS_OK,
                        data = JSONObject()
                            .put("hasGlobalKey", session.hasMeetingKey)
                            .put("requiresEncryption", room.e2eeEnabled)
                            .put("canRecoverKey", room.canRecoverE2eeKey)
                            .put("securityPreferences", JSONObject().put("allMeetingsE2ee", secDefault))
                    )
                }

                "SetE2eeKey" -> {
                    val key = req.optString("key", req.optString("e2eeKey", ""))
                    if (key.isEmpty()) {
                        completeOnce(false, STATUS_INVALID_FIELD, "Non-empty 'key' is required.")
                        return
                    }
                    val ok = app.sessionController.setMeetingKey(key)
                    if (!ok) {
                        completeOnce(false, STATUS_INVALID_FIELD, "Invalid E2EE key material.")
                    } else {
                        completeOnce(
                            true,
                            STATUS_OK,
                            data = JSONObject()
                                .put("ok", true)
                                .put("hasGlobalKey", app.sessionController.uiState.value.hasMeetingKey)
                        )
                    }
                }

                "RotateE2eeKey" -> {
                    val key = req.optString("key", req.optString("e2eeKey", ""))
                    if (key.isEmpty()) {
                        completeOnce(false, STATUS_INVALID_FIELD, "Non-empty 'key' is required.")
                        return
                    }
                    if (!app.meetingEngine.uiState.value.canRecoverE2eeKey) {
                        completeOnce(false, STATUS_INVALID_STATE, "E2EE key recovery is not available in current state.")
                        return
                    }
                    app.sessionController.recoverInMeetingEncryptionKey(key) { installed ->
                        if (installed) {
                            completeOnce(true, STATUS_OK, data = JSONObject().put("ok", true).put("installed", true))
                        } else {
                            completeOnce(false, STATUS_INVALID_STATE, "E2EE key recovery failed.")
                        }
                    }
                }

                "SendChatMessage" -> {
                    val text = req.optString("text", "")
                    if (text.isEmpty()) {
                        completeOnce(false, STATUS_INVALID_FIELD, "Non-empty 'text' is required.")
                        return
                    }
                    if (!app.meetingEngine.uiState.value.hasActiveMeeting) {
                        completeOnce(false, STATUS_INVALID_STATE, "No active meeting.")
                        return
                    }
                    val recipient = req.optString("recipientIdentity", "").trim()
                    app.meetingEngine.sendChatMessage(text, recipient)
                    completeOnce(true, STATUS_OK, data = JSONObject().put("ok", true))
                }

                "RecallChatMessage" -> {
                    val msgId = req.optString("messageId", "").trim()
                    if (msgId.isEmpty()) {
                        completeOnce(false, STATUS_INVALID_FIELD, "Non-empty 'messageId' is required.")
                        return
                    }
                    if (!app.meetingEngine.uiState.value.hasActiveMeeting) {
                        completeOnce(false, STATUS_INVALID_STATE, "No active meeting.")
                        return
                    }
                    app.meetingEngine.recallChatMessage(msgId)
                    completeOnce(true, STATUS_OK, data = JSONObject().put("ok", true))
                }

                "ModerateMeeting" -> {
                    if (!app.meetingEngine.uiState.value.hasActiveMeeting) {
                        completeOnce(false, STATUS_INVALID_STATE, "No active meeting.")
                        return
                    }
                    val action = req.optString("action", "").trim().lowercase()
                    val target = req.optString("targetIdentity", "").trim()
                    when (action) {
                        "mute_all" -> app.meetingEngine.setAllParticipantsMuted(true)
                        "unmute_all" -> app.meetingEngine.setAllParticipantsMuted(false)
                        "mute_participant" -> {
                            if (target.isEmpty()) {
                                completeOnce(false, STATUS_INVALID_FIELD, "targetIdentity is required.")
                                return
                            }
                            app.meetingEngine.muteParticipant(target)
                        }
                        "spotlight" -> app.meetingEngine.spotlightParticipant(target.ifEmpty { null })
                        "remove_participant" -> {
                            if (target.isEmpty()) {
                                completeOnce(false, STATUS_INVALID_FIELD, "targetIdentity is required.")
                                return
                            }
                            app.sessionController.removeMeetingParticipant(target)
                        }
                        else -> {
                            completeOnce(false, STATUS_INVALID_FIELD, "Unsupported moderation action: $action")
                            return
                        }
                    }
                    completeOnce(true, STATUS_OK, data = JSONObject().put("ok", true).put("action", action))
                }

                "GetChatMessages" -> {
                    val msgs = app.meetingEngine.uiState.value.chatMessages
                    val arr = JSONArray()
                    for (m in msgs) {
                        arr.put(
                            JSONObject()
                                .put("id", m.id)
                                .put("senderName", m.senderName)
                                .put("text", m.content)
                                .put("fileName", m.fileName)
                                .put("fileHashHex", m.fileHashHex)
                                .put("isMine", m.isMine)
                                .put("isPrivate", m.isPrivate)
                                .put("recipientIdentity", m.recipientIdentity)
                                .put("kind", m.kind.name)
                        )
                    }
                    completeOnce(true, STATUS_OK, data = JSONObject().put("ok", true).put("messages", arr))
                }

                "BookMeeting" -> {
                    val session = app.sessionController.uiState.value
                    if (!session.isAuthenticated) {
                        completeOnce(false, STATUS_INVALID_STATE, "Client is not signed in.")
                        return
                    }
                    if (session.actionBusy) {
                        completeOnce(false, STATUS_INVALID_STATE, "Another meeting operation is already active.")
                        return
                    }
                    val title = req.optString("title", "Cohavora Scheduled Meeting").trim()
                        .ifEmpty { "Cohavora Scheduled Meeting" }
                    val delayMinutes = req.optInt("delayMinutes", req.optInt("delay_minutes", 5)).coerceAtLeast(1)
                    val durationMinutes = req.optInt("durationMinutes", req.optInt("duration_minutes", 60)).coerceIn(15, 240)
                    val password = req.optString("password", "")
                    val e2eeRequired = if (req.has("e2eeRequired")) {
                        req.optBoolean("e2eeRequired", app.settingsStore.state.value.e2eeDefault)
                    } else {
                        app.settingsStore.state.value.e2eeDefault
                    }

                    app.sessionController.bookMeeting(
                        title = title,
                        delayMinutes = delayMinutes,
                        durationMinutes = durationMinutes,
                        password = password,
                        e2eeRequired = e2eeRequired
                    )

                    scope.launch {
                        try {
                            val settled = withTimeoutOrNull(20_000L) {
                                delay(100L)
                                while (true) {
                                    val s = app.sessionController.uiState.value
                                    if (!s.actionBusy && !s.meetingsLoading) {
                                        val match = s.meetings.firstOrNull { it.title == title }
                                        if (match != null) {
                                            return@withTimeoutOrNull Pair(s, match)
                                        }
                                        val msg = s.statusMessage.orEmpty()
                                        if (s.statusIsError || msg.contains("失败") || msg.contains("failed", ignoreCase = true)) {
                                            return@withTimeoutOrNull Pair(s, null)
                                        }
                                    }
                                    delay(80L)
                                }
                                @Suppress("UNREACHABLE_CODE")
                                Pair(app.sessionController.uiState.value, null)
                            }
                            if (settled == null) {
                                completeOnce(false, STATUS_TIMEOUT, "Timed out booking meeting on Android.")
                            } else if (settled.second != null) {
                                val item = settled.second!!
                                val cleanCode = item.meetingCode.replace(" ", "")
                                val mid = item.id.ifEmpty { cleanCode }
                                completeOnce(
                                    true,
                                    STATUS_OK,
                                    data = JSONObject()
                                        .put("ok", true)
                                        .put("meetingId", mid)
                                        .put("meetingCode", cleanCode)
                                        .put("title", item.title)
                                )
                            } else {
                                completeOnce(
                                    false,
                                    STATUS_INVALID_STATE,
                                    settled.first.statusMessage ?: "BookMeeting failed on Android."
                                )
                            }
                        } finally {
                            completeOnce(false, STATUS_SHUTTING_DOWN, "Cancelled during host shutdown.")
                        }
                    }
                }

                "GetMediaEffectsState" -> {
                    val fx = app.meetingEngine.mediaEffectsController
                    if (!fx.state.value.runtimeBound) {
                        app.meetingEngine.ensureMediaEffectsBound()
                    }
                    fx.refreshCatalog()
                    val videoDiagRaw = fx.getVideoEffectDiagnosticsJson()
                    val videoDiagObj = videoDiagRaw?.let { raw ->
                        runCatching { JSONObject(raw) }.getOrNull()
                    } ?: JSONObject.NULL
                    val st = fx.state.value
                    val catArr = JSONArray()
                    for (item in st.catalog) {
                        catArr.put(
                            JSONObject()
                                .put("pluginId", item.pluginId)
                                .put("version", item.version)
                                .put("isBuiltin", item.isBuiltin)
                                .put("isSignedVerified", item.isSignedVerified)
                                .put("active", item.active)
                                .put("e2eeBlocked", item.e2eeBlocked)
                                .put("supportsAudio", item.supportsAudio)
                                .put("supportsVideo", item.supportsVideo)
                        )
                    }
                    val diagObj = st.audioDiagnostics?.let { d ->
                        JSONObject()
                            .put("activeNsBackend", d.activeNsBackend)
                            .put("framesProcessed", d.framesProcessed)
                            .put("framesBypassed", d.framesBypassed)
                            .put("pluginErrors", d.pluginErrors)
                    } ?: JSONObject.NULL
                    completeOnce(
                        true,
                        STATUS_OK,
                        data = JSONObject()
                            .put("runtimeBound", st.runtimeBound)
                            .put("e2eeRequired", st.e2eeRequired)
                            .put("videoSourceAttached", st.videoSourceAttached)
                            .put("audioSourceBound", st.audioSourceBound)
                            .put("hasActiveVideoEffect", st.videoConfig.hasAnyActiveEffect)
                            .put("videoConfigJson", st.videoConfig.toJsonString())
                            .put("videoDiagnostics", videoDiagObj)
                            .put("audioDenoiseMode", st.audioDenoiseMode.name)
                            .put("activeAudioPluginId", st.activeAudioPluginId)
                            .put("e2eeBlockedPluginId", st.e2eeBlockedPluginId ?: JSONObject.NULL)
                            .put("lastActionStatus", st.lastActionStatus)
                            .put("lastActionError", st.lastActionError)
                            .put("lastActionMessage", st.lastActionMessage ?: JSONObject.NULL)
                            .put("audioDiagnostics", diagObj)
                            .put("catalog", catArr)
                    )
                }

                "SetVideoEffectConfig", "SetMediaEffects" -> {
                    val fx = app.meetingEngine.mediaEffectsController
                    if (!fx.state.value.runtimeBound) {
                        app.meetingEngine.ensureMediaEffectsBound()
                    }
                    val rawJsonCfg = req.optString("videoEffectConfigJson", "")
                        .ifBlank { req.optString("videoConfigJson", "") }
                        .trim()
                    val ok = if (rawJsonCfg.isNotEmpty()) {
                        fx.updateExternalPluginParamsJson(
                            com.cohavora.core.media.MediaEffectsController.BUILTIN_VIDEO_EFFECT_SCHEMA_ID,
                            rawJsonCfg
                        )
                    } else {
                        val cur = fx.state.value.videoConfig
                        val vbMode = req.optString("virtualBackgroundMode", "").trim().lowercase()
                        val nextVb = when (vbMode) {
                            "off" -> cur.virtualBackground.copy(mode = com.cohavora.core.media.VirtualBackgroundModeUi.Off)
                            "blur" -> cur.virtualBackground.copy(
                                mode = com.cohavora.core.media.VirtualBackgroundModeUi.Blur,
                                blurStrength = req.optDouble("blurStrength", 0.75).toFloat(),
                                edgeFeather = req.optDouble("edgeFeather", cur.virtualBackground.edgeFeather.toDouble()).toFloat()
                            )
                            "image" -> cur.virtualBackground.copy(
                                mode = com.cohavora.core.media.VirtualBackgroundModeUi.Image,
                                imagePath = req.optString("imagePath", cur.virtualBackground.imagePath),
                                edgeFeather = req.optDouble("edgeFeather", cur.virtualBackground.edgeFeather.toDouble()).toFloat()
                            )
                            "plugin" -> cur.virtualBackground.copy(mode = com.cohavora.core.media.VirtualBackgroundModeUi.Plugin)
                            else -> cur.virtualBackground
                        }
                        val nextBeauty = if (
                            req.has("beautyEnabled") || req.has("smooth") || req.has("whiten") ||
                            req.has("rosiness") || req.has("sharpen") || req.has("lutId") ||
                            req.has("lutStrength") || req.has("backlight") || req.has("underEye") ||
                            req.has("teethWhiten") || req.has("eyeBrighten") || req.has("nasolabial")
                        ) {
                            cur.beauty.copy(
                                enabled = req.optBoolean("beautyEnabled", true),
                                smooth = req.optDouble("smooth", cur.beauty.smooth.toDouble()).toFloat(),
                                whiten = req.optDouble("whiten", cur.beauty.whiten.toDouble()).toFloat(),
                                rosiness = req.optDouble("rosiness", cur.beauty.rosiness.toDouble()).toFloat(),
                                sharpen = req.optDouble("sharpen", cur.beauty.sharpen.toDouble()).toFloat(),
                                lutId = req.optString("lutId", cur.beauty.lutId),
                                lutStrength = req.optDouble("lutStrength", cur.beauty.lutStrength.toDouble()).toFloat(),
                                backlight = req.optDouble("backlight", cur.beauty.backlight.toDouble()).toFloat(),
                                underEye = req.optDouble("underEye", cur.beauty.underEye.toDouble()).toFloat(),
                                teethWhiten = req.optDouble("teethWhiten", cur.beauty.teethWhiten.toDouble()).toFloat(),
                                eyeBrighten = req.optDouble("eyeBrighten", cur.beauty.eyeBrighten.toDouble()).toFloat(),
                                nasolabial = req.optDouble("nasolabial", cur.beauty.nasolabial.toDouble()).toFloat()
                            )
                        } else {
                            cur.beauty
                        }
                        val nextReshape = if (req.has("reshapeEnabled") || req.has("slimFace") || req.has("eyeEnlarge")) {
                            cur.reshape.copy(
                                enabled = req.optBoolean("reshapeEnabled", true),
                                slimFace = req.optDouble("slimFace", cur.reshape.slimFace.toDouble()).toFloat(),
                                eyeEnlarge = req.optDouble("eyeEnlarge", cur.reshape.eyeEnlarge.toDouble()).toFloat()
                            )
                        } else {
                            cur.reshape
                        }
                        val nextExt = if (req.has("externalPluginId") || req.has("externalPluginActive")) {
                            cur.externalPlugin.copy(
                                activePluginId = req.optString("externalPluginId", cur.externalPlugin.activePluginId),
                                active = req.optBoolean("externalPluginActive", cur.externalPlugin.active)
                            )
                        } else {
                            cur.externalPlugin
                        }
                        fx.setVideoEffectConfig(
                            cur.copy(
                                virtualBackground = nextVb,
                                beauty = nextBeauty,
                                reshape = nextReshape,
                                externalPlugin = nextExt
                            )
                        )
                    }
                    val st = fx.state.value
                    completeOnce(
                        ok,
                        if (ok) STATUS_OK else STATUS_INVALID_STATE,
                        if (ok) "" else (st.lastActionMessage ?: "setVideoEffectConfig rejected (${st.lastActionStatus})"),
                        data = JSONObject()
                            .put("ok", ok)
                            .put("lastActionStatus", st.lastActionStatus)
                            .put("videoConfigJson", st.videoConfig.toJsonString())
                    )
                }

                "SetMediaPluginActive" -> {
                    val pluginId = req.optString("pluginId", "").trim()
                    val active = req.optBoolean("active", true)
                    if (pluginId.isEmpty()) {
                        completeOnce(false, STATUS_INVALID_FIELD, "pluginId is required.")
                        return
                    }
                    val rc = app.meetingEngine.mediaEffectsController.setPluginActive(pluginId, active)
                    val st = app.meetingEngine.mediaEffectsController.state.value
                    completeOnce(
                        rc == 0,
                        if (rc == 0) STATUS_OK else STATUS_INVALID_STATE,
                        if (rc == 0) "" else (st.lastActionMessage ?: "setPluginActive failed ($rc)"),
                        data = JSONObject()
                            .put("status", rc)
                            .put("e2eeBlockedPluginId", st.e2eeBlockedPluginId ?: JSONObject.NULL)
                    )
                }

                "SetAudioDenoiseMode" -> {
                    val modeStr = req.optString("mode", "Gtcrn").trim().lowercase()
                    val mode = when (modeStr) {
                        "off" -> com.cohavora.core.media.AudioDenoiseModeUi.Off
                        "rnnoise" -> com.cohavora.core.media.AudioDenoiseModeUi.Rnnoise
                        "plugin" -> com.cohavora.core.media.AudioDenoiseModeUi.Plugin
                        else -> com.cohavora.core.media.AudioDenoiseModeUi.Gtcrn
                    }
                    val pluginId = req.optString("pluginId", "").trim().ifEmpty { null }
                    val ok = app.meetingEngine.mediaEffectsController.setAudioDenoiseMode(mode, pluginId)
                    val st = app.meetingEngine.mediaEffectsController.state.value
                    completeOnce(
                        ok,
                        if (ok) STATUS_OK else STATUS_INVALID_STATE,
                        if (ok) "" else (st.lastActionMessage ?: "setAudioDenoiseMode failed (${st.lastActionStatus})"),
                        data = JSONObject()
                            .put("ok", ok)
                            .put("lastActionStatus", st.lastActionStatus)
                            .put("activeAudioPluginId", st.activeAudioPluginId)
                    )
                }

                "ImportChvpack" -> {
                    val path = req.optString("path", "").trim()
                    if (path.isEmpty()) {
                        completeOnce(false, STATUS_INVALID_FIELD, "path is required.")
                        return
                    }
                    val fx = app.meetingEngine.mediaEffectsController
                    if (!fx.state.value.runtimeBound) {
                        app.meetingEngine.ensureMediaEffectsBound()
                    }
                    val packId = fx.importChvpack(path)
                    val st = fx.state.value
                    completeOnce(
                        packId != null,
                        if (packId != null) STATUS_OK else STATUS_INVALID_STATE,
                        if (packId != null) "" else (st.lastActionMessage ?: "importChvpack failed (${st.lastActionStatus})"),
                        data = JSONObject()
                            .put("packId", packId ?: JSONObject.NULL)
                            .put("lastActionStatus", st.lastActionStatus)
                    )
                }

                "SetFrameTraceConfig" -> {
                    val modeRaw = req.opt("mode")
                    val mode = when (modeRaw) {
                        is Number -> modeRaw.toInt()
                        is String -> when (modeRaw.trim().lowercase()) {
                            "off", "0" -> 0
                            "normal", "1" -> 1
                            "diagnostic", "diag", "2" -> 2
                            else -> -1
                        }
                        null, JSONObject.NULL -> 0
                        else -> -1
                    }
                    if (mode !in 0..2) {
                        completeOnce(false, STATUS_INVALID_FIELD, "mode must be 0..2 or off/normal/diagnostic.")
                        return
                    }
                    val enablePacketTrailer = if (req.has("enablePacketTrailer")) {
                        req.optBoolean("enablePacketTrailer", mode != 0)
                    } else {
                        mode != 0
                    }
                    val sampleIntervalMs = req.optInt("sampleIntervalMs", 0)
                    val diagnosticDurationMs = req.optInt("diagnosticDurationMs", 0)
                    val maxBytesPerSec = req.optInt("maxBytesPerSec", 0)
                    val sfuTrailerStripVerified = req.optBoolean("sfuTrailerStripVerified", false)
                    val targetTrackSids = mutableListOf<String>()
                    val rawTrackSids = req.optJSONArray("targetTrackSids")
                    if (rawTrackSids != null) {
                        for (i in 0 until rawTrackSids.length()) {
                            val sid = rawTrackSids.optString(i, "").trim()
                            if (sid.isNotEmpty() && targetTrackSids.size < 2) {
                                targetTrackSids.add(sid)
                            }
                        }
                    }
                    if (sampleIntervalMs < 0 || diagnosticDurationMs < 0 || maxBytesPerSec < 0) {
                        completeOnce(false, STATUS_INVALID_FIELD, "FrameTrace intervals and budget must be non-negative.")
                        return
                    }
                    app.meetingEngine.setFrameTraceConfig(
                        mode = mode,
                        enablePacketTrailer = enablePacketTrailer,
                        sampleIntervalMs = sampleIntervalMs,
                        diagnosticDurationMs = diagnosticDurationMs,
                        maxBytesPerSec = maxBytesPerSec,
                        sfuTrailerStripVerified = sfuTrailerStripVerified,
                        targetTrackSids = targetTrackSids
                    ) { rc, applied ->
                        completeOnce(
                            rc == 0,
                            if (rc == 0) STATUS_OK else STATUS_INVALID_STATE,
                            if (rc == 0) null else "setFrameTraceConfig failed ($rc)",
                            data = JSONObject()
                                .put("ok", rc == 0)
                                .put("status", rc)
                                .put("mode", mode)
                                .put("enablePacketTrailer", enablePacketTrailer)
                                .put("targetTrackSids", JSONArray(targetTrackSids))
                                .put("applied", applied)
                        )
                    }
                }

                "GetFrameTraceSnapshot" -> {
                    app.meetingEngine.getFrameTraceSnapshotJson { json ->
                        if (json != null) {
                            val parsed = runCatching { JSONObject(json) }.getOrNull()
                            if (parsed != null) {
                                completeOnce(
                                    true,
                                    STATUS_OK,
                                    data = JSONObject().put("ok", true).put("snapshot", parsed)
                                )
                            } else {
                                completeOnce(
                                    false,
                                    STATUS_INTERNAL_ERROR,
                                    "Malformed FrameTrace snapshot JSON.",
                                    data = JSONObject().put("ok", false).put("snapshot", JSONObject.NULL)
                                )
                            }
                        } else {
                            completeOnce(
                                true,
                                STATUS_OK,
                                data = JSONObject().put("ok", false).put("snapshot", JSONObject.NULL)
                            )
                        }
                    }
                }

                "JoinLiveKitRoom" -> {
                    if (!isOptInBuild()) {
                        completeOnce(false, STATUS_INVALID_STATE, "JoinLiveKitRoom requires opt-in debug/dev build.")
                        return
                    }
                    val url = req.optString("url", "").trim()
                    val token = req.optString("token", "").trim()
                    if (url.isEmpty() || token.isEmpty()) {
                        completeOnce(false, STATUS_INVALID_FIELD, "url and token are required.")
                        return
                    }
                    val meetingId = req.optString("meetingId", "direct").trim().ifEmpty { "direct" }
                    val title = req.optString("title", "FrameTrace Direct").trim().ifEmpty { "FrameTrace Direct" }
                    val allowInsecure = req.optBoolean("allowInsecure", true)
                    val micOn = req.optBoolean("micOn", false)
                    val camOn = req.optBoolean("camOn", false)
                    val displayName = req.optString("displayName", "android").trim().ifEmpty { "android" }
                    app.sessionController.joinDirectLiveKitForAutomation(
                        url = url,
                        token = token,
                        meetingId = meetingId,
                        title = title,
                        allowInsecure = allowInsecure,
                        micOn = micOn,
                        camOn = camOn,
                        localDisplayName = displayName
                    )
                    completeOnce(true, STATUS_OK, data = JSONObject().put("ok", true).put("meetingId", meetingId))
                }

                "RequestAppQuit" -> {
                    completeOnce(true, STATUS_OK, data = JSONObject().put("ok", true).put("quitting", true))
                    mainHandler.post {
                        activityRef.get()?.finishAffinity()
                    }
                }

                else -> {
                    completeOnce(false, STATUS_UNSUPPORTED_REQUEST, "Unsupported requestType: $requestType")
                }
            }
        } catch (t: Throwable) {
            completeOnce(false, STATUS_INTERNAL_ERROR, t.message ?: "Unexpected Android host error.")
        }
    }

    private fun serializePreferences(): JSONObject {
        val st = app.settingsStore.state.value
        return JSONObject()
            .put("enableMicrophoneOnJoin", st.autoMicOnJoin)
            .put("enableCameraOnJoin", st.autoCamOnJoin)
            .put("preferFrontCamera", st.preferFrontCamera)
            .put("cameraVideoCodec", st.codecPreference.name)
            .put("audioRoute", st.audioRoute.name)
            .put("shareQualityMode", st.shareQualityMode.name)
            .put("allMeetingsE2ee", st.e2eeDefault)
            .put("e2eeDefault", st.e2eeDefault)
            .put("hasMeetingEncryptionKey", app.sessionController.uiState.value.hasMeetingKey)
            .put("theme", st.appearanceMode.key)
            .put("visualEffectMode", st.visualEffectMode.key)
            .put("panelOpacityDelta", st.panelOpacityDelta)
            .put("panelOpacityPercent", AppSettingsState.panelOpacityPercentFromDelta(st.panelOpacityDelta))
            .put("customThemeLoaded", CustomThemeHost.hasCustomThemeLoaded)
            .put("customThemeName", CustomThemeHost.loadedThemeName)
    }

    companion object {
        const val EXTRA_PORT = "cohavora.automation.ws.port"
        const val EXTRA_SECRET = "cohavora.automation.ws.secret"
        const val EXTRA_READY_FILE = "cohavora.automation.ws.ready_file"

        private const val SUB_GENERAL = 1 shl 0
        private const val SUB_AUTH = 1 shl 1
        private const val SUB_SESSION_LIFECYCLE = 1 shl 2
        private const val SUB_TRACKS = 1 shl 4
        private const val SUB_E2EE = 1 shl 6

        private const val STATUS_OK = 100
        private const val STATUS_UNSUPPORTED_REQUEST = 204
        private const val STATUS_INVALID_FIELD = 205
        private const val STATUS_INVALID_STATE = 206
        private const val STATUS_TIMEOUT = 408
        private const val STATUS_INTERNAL_ERROR = 500
        private const val STATUS_SHUTTING_DOWN = 503

        private const val SHELL_PACKAGE_NAME = "com.android.shell"
        private const val INVALID_UID = -1
        private const val ROOT_UID = 0
        private const val SHELL_UID = 2000

        fun isOptInBuild(): Boolean =
            BuildConfig.DEBUG || BuildConfig.BUILD_TYPE == "localRelease"

        internal fun isTrustedAutomationCaller(
            sdkInt: Int,
            myUid: Int,
            myPackageName: String,
            launchedFromUid: Int?,
            launchedFromPackage: String?,
            callingPackage: String?,
            referrerHost: String?,
            hasSpoofableReferrerExtra: Boolean
        ): Boolean {
            if (!isOptInBuild()) return false
            if (callingPackage != null && callingPackage != myPackageName) {
                return false
            }
            if (sdkInt >= 34 && launchedFromUid != null) {
                if (launchedFromUid != INVALID_UID) {
                    if (launchedFromUid != myUid && launchedFromUid != ROOT_UID && launchedFromUid != SHELL_UID) {
                        return false
                    }
                    return launchedFromPackage == null ||
                        launchedFromPackage == myPackageName ||
                        launchedFromPackage == SHELL_PACKAGE_NAME
                }
                // API 34+ caller did not opt into shareIdentity (e.g. `adb shell am start`):
                // require non-spoofable system referrer strictly matching self or com.android.shell.
                if (hasSpoofableReferrerExtra) {
                    return false
                }
                return referrerHost == myPackageName || referrerHost == SHELL_PACKAGE_NAME
            }
            if (hasSpoofableReferrerExtra) {
                return false
            }
            return referrerHost == null ||
                referrerHost == myPackageName ||
                referrerHost == SHELL_PACKAGE_NAME
        }
    }
}
