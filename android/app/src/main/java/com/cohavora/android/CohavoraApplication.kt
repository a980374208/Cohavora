// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.app.Application
import android.content.res.Configuration
import com.cohavora.core.media.CrashEvidenceStore
import com.cohavora.core.media.MeetingRoomEngine
import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.FloatingDockState
import com.cohavora.core.storage.AppSettingsStore
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow

class CohavoraApplication : Application() {
    lateinit var settingsStore: AppSettingsStore
        private set

    lateinit var meetingEngine: MeetingRoomEngine
        private set

    lateinit var sessionController: AppSessionController
        private set

    private val startedActivityTokens = LinkedHashSet<Int>()
    private val mutableAppInForeground = MutableStateFlow(false)
    val appInForeground: StateFlow<Boolean> = mutableAppInForeground.asStateFlow()

    private val mutableShareFloatingDockState = MutableStateFlow(
        FloatingDockState(collapsed = false, dockRight = false, yRatio = 0.06f)
    )
    val shareFloatingDockState: StateFlow<FloatingDockState> = mutableShareFloatingDockState.asStateFlow()

    fun onActivityStarted(activityToken: Int) {
        startedActivityTokens.add(activityToken)
        mutableAppInForeground.value = startedActivityTokens.isNotEmpty()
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
        val appVersion = runCatching { BuildConfig.VERSION_NAME }.getOrNull().orEmpty().ifBlank { "1.0.0" }
        CrashEvidenceStore.installAndCollect(this, appVersion)
        settingsStore = AppSettingsStore(this)
        if (!settingsStore.hasStoredAppLanguage()) {
            val platformLang = AppLocale.readPlatformPerAppLocale(this)
            if (platformLang != null && platformLang != AppLanguage.System) {
                settingsStore.setAppLanguage(platformLang)
            }
        }
        val initialLang = settingsStore.state.value.appLanguage
        AppLocale.init(this, initialLang)
        AppLocale.syncPlatformPerAppLocale(this, initialLang)
        lastSyncedPlatformLanguage = initialLang
        meetingEngine = MeetingRoomEngine(this)
        sessionController = AppSessionController(this, settingsStore, meetingEngine)
    }

    fun syncExternalPlatformLocale() {
        AppLocale.refreshSystemLocale()
        val platformLang = AppLocale.readPlatformPerAppLocale(this)
        if (platformLang != null &&
            platformLang != lastSyncedPlatformLanguage &&
            platformLang != settingsStore.state.value.appLanguage
        ) {
            settingsStore.setAppLanguage(platformLang)
            AppLocale.setSelectedLanguage(platformLang)
            markSyncedPlatformLanguage(platformLang)
        }
        if (::sessionController.isInitialized) {
            sessionController.refreshLocalizedDefaults()
        }
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        syncExternalPlatformLocale()
    }
}
