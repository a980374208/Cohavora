// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.app.Application
import android.content.res.Configuration
import android.os.Process
import com.cohavora.core.media.CrashEvidenceStore
import com.cohavora.core.media.MeetingRoomEngine
import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.FloatingDockState
import com.cohavora.core.model.MeetingRoomUiState
import com.cohavora.core.model.RoomSessionKey
import com.cohavora.core.model.WorkspaceMode
import com.cohavora.core.storage.AppSettingsStore
import com.cohavora.core.storage.PushRegistrationStore
import com.cohavora.android.push.PushWakeManager
import java.util.concurrent.atomic.AtomicBoolean
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.launch

private data class MeetingServiceDemand(
    val session: RoomSessionKey?,
    val title: String,
    val micEnabled: Boolean,
    val camEnabled: Boolean,
)

// Activity collection stops at onStop. Keep observing terminal states even
// when no window is started, and retry permitted starts on foreground entry.
internal suspend fun observeMeetingService(
    rooms: StateFlow<MeetingRoomUiState>,
    foreground: StateFlow<Boolean>,
    languages: Flow<AppLanguage>,
    sync: (active: Boolean, title: String) -> Unit,
) {
    val demand = rooms.map { room ->
        if (room.isRealMeetingActive) {
            MeetingServiceDemand(room.sessionKey, room.meetingTitle, room.micEnabled, room.camEnabled)
        } else null
    }.distinctUntilChanged()
    combine(demand, foreground, languages.distinctUntilChanged()) { _, _, _ -> Unit }.collect {
        // A later join may already have replaced the event waiting on Main.
        val current = rooms.value
        sync(current.isRealMeetingActive, if (current.isRealMeetingActive) current.meetingTitle else "")
    }
}

class CohavoraApplication : Application() {
    lateinit var settingsStore: AppSettingsStore
        private set

    @Volatile
    var activeWorkspaceMode: WorkspaceMode = WorkspaceMode.MEETING
        private set

    val pushRegistrationStore: PushRegistrationStore by lazy(LazyThreadSafetyMode.SYNCHRONIZED) {
        PushRegistrationStore(this)
    }

    private val mutableStartupReady = MutableStateFlow(false)
    val startupReady: StateFlow<Boolean> = mutableStartupReady.asStateFlow()
    val isStartupReady: Boolean
        get() = mutableStartupReady.value

    private val appScope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)
    private val sessionObserversInstalled = AtomicBoolean(false)

    @Volatile
    private var callNotificationController: CallNotificationController? = null

    val meetingEngine: MeetingRoomEngine by lazy(LazyThreadSafetyMode.SYNCHRONIZED) {
        MeetingRoomEngine(this)
    }

    val sessionController: AppSessionController by lazy(LazyThreadSafetyMode.SYNCHRONIZED) {
        AppSessionController(
            context = this,
            settingsStore = settingsStore,
            meetingEngine = meetingEngine,
            pushRegistrationStore = pushRegistrationStore
        ).also { controller ->
            installSessionObservers(controller)
            markStartupReady()
            PushWakeManager.onSessionControllerReady(this, controller)
        }
    }

    private val startedActivityTokens = LinkedHashSet<Int>()
    private val mutableAppInForeground = MutableStateFlow(false)
    val appInForeground: StateFlow<Boolean> = mutableAppInForeground.asStateFlow()

    private val mutableShareFloatingDockState = MutableStateFlow(
        FloatingDockState(collapsed = false, dockRight = false, yRatio = 0.06f)
    )
    val shareFloatingDockState: StateFlow<FloatingDockState> = mutableShareFloatingDockState.asStateFlow()

    fun onActivityStarted(activityToken: Int) {
        val wasBackground = startedActivityTokens.isEmpty()
        startedActivityTokens.add(activityToken)
        mutableAppInForeground.value = startedActivityTokens.isNotEmpty()
        if (wasBackground && isStartupReady) {
            sessionController.onAppReturnedToForeground()
        }
    }

    fun onActivityStopped(activityToken: Int) {
        startedActivityTokens.remove(activityToken)
        mutableAppInForeground.value = startedActivityTokens.isNotEmpty()
    }

    fun updateShareFloatingDockState(next: FloatingDockState) {
        mutableShareFloatingDockState.value = next
    }

    @Volatile
    var lastSyncedPlatformLanguage: AppLanguage? = null
        private set

    fun markSyncedPlatformLanguage(language: AppLanguage) {
        lastSyncedPlatformLanguage = language
    }

    override fun onCreate() {
        super.onCreate()
        if (WorkspaceRestartActivity.isRestartHelperProcess(WorkspaceRestartActivity.currentProcessName())) {
            return
        }
        val appVersion = runCatching { BuildConfig.VERSION_NAME }.getOrNull().orEmpty().ifBlank { "1.0.0" }
        CrashEvidenceStore.installAndCollect(this, appVersion)
        settingsStore = AppSettingsStore(this)
        activeWorkspaceMode = settingsStore.state.value.configuredWorkspaceMode
        if (!settingsStore.hasStoredAppLanguage()) {
            val platformLang = AppLocale.readPlatformPerAppLocale(this)?.let { AppLanguage.coerceSupported(it) }
            if (platformLang != null && platformLang != AppLanguage.System) {
                settingsStore.setAppLanguage(platformLang)
            }
        }
        val initialLang = AppLanguage.coerceSupported(settingsStore.state.value.appLanguage)
        AppLocale.init(this, initialLang)
        AppLocale.syncPlatformPerAppLocale(this, initialLang)
        lastSyncedPlatformLanguage = initialLang
        Thread(
            {
                Process.setThreadPriority(Process.THREAD_PRIORITY_DISPLAY)
                Class.forName("com.cohavora.kernel.CohavoraKernelBridge")
                sessionController
                markStartupReady()
                PushWakeManager.initialize(this)
            },
            "cohavora-cold-warmup"
        ).apply {
            priority = Thread.MAX_PRIORITY - 1
            start()
        }
    }

    private fun markStartupReady() {
        mutableStartupReady.value = true
    }

    fun dismissIncomingCallNotification() {
        callNotificationController?.cancel()
    }

    private fun installSessionObservers(controller: AppSessionController) {
        if (!sessionObserversInstalled.compareAndSet(false, true)) return
        appScope.launch {
            observeMeetingService(meetingEngine.uiState, appInForeground, settingsStore.state.map { it.appLanguage }) { active, title ->
                MeetingForegroundService.sync(this@CohavoraApplication, active, title)
            }
        }
        appScope.launch {
            val notifController = CallNotificationController(
                context = this@CohavoraApplication,
                onAcceptCall = { controller.acceptIncomingCall() },
                onDeclineCall = { controller.rejectIncomingCall() }
            ).also {
                it.register()
                callNotificationController = it
            }
            combine(
                controller.uiState.map { it.incomingCall }.distinctUntilChanged(),
                appInForeground
            ) { incomingCall, inForeground ->
                incomingCall to inForeground
            }.collect { (incomingCall, inForeground) ->
                if (incomingCall != null && !inForeground) {
                    notifController.showIncomingCall(incomingCall)
                } else {
                    notifController.cancel()
                }
            }
        }
    }

    fun syncExternalPlatformLocale() {
        AppLocale.refreshSystemLocale()
        val platformLang = AppLocale.readPlatformPerAppLocale(this)?.let { AppLanguage.coerceSupported(it) }
        if (platformLang != null &&
            platformLang != lastSyncedPlatformLanguage &&
            platformLang != settingsStore.state.value.appLanguage
        ) {
            settingsStore.setAppLanguage(platformLang)
            AppLocale.setSelectedLanguage(platformLang)
            markSyncedPlatformLanguage(platformLang)
        }
        if (isStartupReady) {
            sessionController.refreshLocalizedDefaults()
            val incoming = sessionController.uiState.value.incomingCall
            if (incoming != null && !appInForeground.value) {
                callNotificationController?.showIncomingCall(incoming)
            }
        }
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        syncExternalPlatformLocale()
    }
}
