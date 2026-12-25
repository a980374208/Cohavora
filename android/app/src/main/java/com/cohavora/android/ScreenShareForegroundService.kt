// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.Manifest
import android.app.Activity
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.content.pm.ServiceInfo
import android.content.res.Configuration
import android.os.Build
import android.os.IBinder
import android.provider.Settings
import com.cohavora.core.media.AnnotationSyncBus
import com.cohavora.feature.annotation.OverlayAnnotationService
import com.cohavora.core.media.MediaOperationCapabilities
import com.cohavora.core.media.MediaOperationCapability
import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.FloatingDockState
import com.cohavora.core.model.ScreenShareSessionState
import com.cohavora.core.model.ShareQualityMode
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.launch

/**
 * Screen-sharing MediaProjection foreground keep-alive and cross-app control service:
 * 1. Strictly follows Android 14+ requirements by calling startForeground with FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION
 *    before obtaining the MediaProjection token and passing it to MeetingRoomEngine to start screen sharing.
 * 2. Reactively observes share state, foreground/background transitions, and user preferences:
 *    - Shows the Tencent-Meeting-styled cross-app floating control bar when switching out of Cohavora with overlay permission granted;
 *    - Automatically hides the system overlay when returning to Cohavora to avoid overlapping the in-meeting control bar;
 *    - Updates the live status-bar timer notification and "Stop Share / Toggle Audio" quick actions in real time.
 */
class ScreenShareForegroundService : Service() {

    private data class ShareOverlayInput(
        val shareState: ScreenShareSessionState,
        val inForeground: Boolean,
        val floatingBarEnabled: Boolean,
        val dndEnabled: Boolean,
        val dockState: FloatingDockState,
        val appLanguage: AppLanguage
    )

    private val serviceScope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)
    private lateinit var floatingOverlay: ScreenShareFloatingOverlay
    private lateinit var dndController: ScreenShareDndController
    private var foregroundActive = false
    private var sawActiveSession = false
    private var sessionStartWallMs = System.currentTimeMillis()
    private var lastNotificationState: ScreenShareSessionState? = null
    private var lastNotificationLocaleTag: String? = null

    private fun samePresentation(a: ScreenShareSessionState, b: ScreenShareSessionState): Boolean =
        a.active == b.active && a.starting == b.starting && a.paused == b.paused &&
            a.pausedBySystemCall == b.pausedBySystemCall &&
            a.capturedContentVisible == b.capturedContentVisible &&
            a.shareSystemAudio == b.shareSystemAudio && a.systemAudioSupported == b.systemAudioSupported

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onCreate() {
        super.onCreate()
        ensureChannel()
        val app = application as CohavoraApplication
        dndController = ScreenShareDndController(this)
        floatingOverlay = ScreenShareFloatingOverlay(
            context = this,
            onStopShare = {
                app.meetingEngine.stopScreenShare()
                stopSelfCleanly()
            },
            onToggleAudio = { enable -> toggleSystemAudioFromOverlayOrNotif(enable) },
            onToggleAnnotation = {
                if (app.meetingEngine.screenShareState.value.active) {
                    if (AnnotationSyncBus.overlayRunning.value) {
                        OverlayAnnotationService.stop(this)
                    } else if (Settings.canDrawOverlays(this)) {
                        OverlayAnnotationService.start(this, drawImmediately = true)
                    }
                }
            },
            onReturnToMeeting = { openMeetingActivity() },
            onDockStateChanged = { next -> app.updateShareFloatingDockState(next) }
        )

        serviceScope.launch {
            AnnotationSyncBus.overlayRunning.collect { active -> floatingOverlay.setAnnotationActive(active) }
        }
        serviceScope.launch {
            combine(
                app.meetingEngine.screenShareState.distinctUntilChanged(::samePresentation),
                app.appInForeground,
                app.settingsStore.state,
                app.shareFloatingDockState
            ) { shareState, inForeground, settings, dockState ->
                ShareOverlayInput(
                    shareState = shareState,
                    inForeground = inForeground,
                    floatingBarEnabled = settings.shareFloatingBar,
                    dndEnabled = settings.shareDndProtection,
                    dockState = dockState,
                    appLanguage = settings.appLanguage
                )
            }.collect { input ->
                AppLocale.setSelectedLanguage(input.appLanguage)
                val shareState = input.shareState
                dndController.sync(shareState.active, input.dndEnabled)
                if (shareState.active) {
                    sawActiveSession = true
                    updateOngoingNotification(shareState)
                } else if (sawActiveSession) {
                    OverlayAnnotationService.stop(this@ScreenShareForegroundService)
                    dndController.restoreIfNeeded()
                    floatingOverlay.hide()
                    stopSelfCleanly()
                    return@collect
                }

                val showOverlay = shouldShowFloatingOverlay(
                    shareActive = shareState.active,
                    inForeground = input.inForeground,
                    floatingBarEnabled = input.floatingBarEnabled,
                    canDrawOverlays = Settings.canDrawOverlays(this@ScreenShareForegroundService)
                )
                if (showOverlay) {
                    floatingOverlay.showOrUpdate(shareState, input.dockState)
                } else {
                    floatingOverlay.hide()
                }
            }
        }
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        (application as? CohavoraApplication)?.syncExternalPlatformLocale() ?: AppLocale.refreshSystemLocale()
        ensureChannel()
        lastNotificationState?.let { notifState ->
            if (notifState.active || notifState.starting) {
                updateOngoingNotification(notifState, force = true)
            }
        }
        if (::floatingOverlay.isInitialized) {
            floatingOverlay.onDisplayGeometryChanged()
            floatingOverlay.onLocaleChanged()
        }
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val shareSysAudio = intent?.getBooleanExtra(EXTRA_SHARE_SYS_AUDIO, true) ?: true
        val fallbackNotifState = ScreenShareSessionState(
            starting = false,
            shareSystemAudio = shareSysAudio
        )
        if (intent == null) {
            ensureForegroundBeforeStop(buildNotification(fallbackNotifState))
            floatingOverlay.hide()
            stopSelfCleanly()
            return START_NOT_STICKY
        }
        when (intent.action) {
            ACTION_STOP -> {
                runCatching { (application as CohavoraApplication).meetingEngine.stopScreenShare() }
                ensureForegroundBeforeStop(buildNotification(fallbackNotifState))
                floatingOverlay.hide()
                stopSelfCleanly()
                return START_NOT_STICKY
            }
            ACTION_TOGGLE_AUDIO -> {
                val app = application as CohavoraApplication
                val currentlyOn = app.meetingEngine.screenShareState.value.shareSystemAudio
                toggleSystemAudioFromOverlayOrNotif(!currentlyOn)
                return START_NOT_STICKY
            }
        }

        val resultCode = intent.getIntExtra(EXTRA_RESULT_CODE, Activity.RESULT_CANCELED)
        val projectionData: Intent? = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            intent.getParcelableExtra(EXTRA_PROJECTION_DATA, Intent::class.java)
        } else {
            @Suppress("DEPRECATION")
            intent.getParcelableExtra(EXTRA_PROJECTION_DATA)
        }

        val engine = (application as CohavoraApplication).meetingEngine
        val mgr = MediaOperationCapabilities.projectionManager(this)
        val capability = MediaOperationCapabilities.screenCapture(
            serviceAvailable = mgr != null,
            consentGranted = resultCode == Activity.RESULT_OK && projectionData != null
        )
        if (capability != MediaOperationCapability.Available || mgr == null || projectionData == null) {
            engine.showBanner(
                AppStrings.get(
                    when (capability) {
                        MediaOperationCapability.ProjectionServiceUnavailable -> S.app_share_service_unsupported
                        else -> S.app_share_permission_required
                    }
                )
            )
            ensureForegroundBeforeStop(buildNotification(fallbackNotifState))
            stopSelfCleanly()
            return START_NOT_STICKY
        }

        sawActiveSession = false
        sessionStartWallMs = System.currentTimeMillis()
        ensureChannel()

        val initialNotifState = ScreenShareSessionState(
            starting = true,
            shareSystemAudio = shareSysAudio
        )
        val notif = buildNotification(initialNotifState)
        val fgsStarted = runCatching {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                startForeground(
                    NOTIFICATION_ID,
                    notif,
                    ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION
                )
            } else {
                startForeground(NOTIFICATION_ID, notif)
            }
            true
        }.getOrDefault(false)

        if (!fgsStarted) {
            engine.showBanner(AppStrings.get(S.app_share_service_start_failed))
            ensureForegroundBeforeStop(notif)
            stopSelfCleanly()
            return START_NOT_STICKY
        }
        foregroundActive = true

        lastNotificationState = initialNotifState
        lastNotificationLocaleTag = AppLocale.localeFor().toLanguageTag()
        val qualityKey = intent?.getStringExtra(EXTRA_QUALITY_MODE)
        val qualityMode = if (qualityKey == ShareQualityMode.Clarity.name) {
            ShareQualityMode.Clarity
        } else {
            ShareQualityMode.Smooth
        }

        val projection = runCatching { mgr.getMediaProjection(resultCode, projectionData) }.getOrNull()
        if (projection == null) {
            engine.showBanner(AppStrings.get(S.app_share_permission_expired))
            stopSelfCleanly()
            return START_NOT_STICKY
        }

        engine.startScreenShare(
            projection = projection,
            shareSystemAudio = shareSysAudio,
            qualityMode = qualityMode
        ) { started ->
            if (!started) serviceScope.launch { stopSelfResult(startId) }
        }

        return START_NOT_STICKY
    }

    private fun toggleSystemAudioFromOverlayOrNotif(enable: Boolean) {
        val app = application as CohavoraApplication
        if (enable && Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q &&
            checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED
        ) {
            openMeetingActivity()
            app.meetingEngine.showBanner(AppStrings.get(S.app_share_grant_audio_in_meeting))
            return
        }
        app.meetingEngine.setScreenShareAudioEnabled(enable)
    }

    private fun openMeetingActivity() {
        val launchIntent = InternalIntentAuth.attach(
            Intent(this, MainActivity::class.java).apply {
                action = ACTION_OPEN_MEETING
                flags = Intent.FLAG_ACTIVITY_NEW_TASK or
                    Intent.FLAG_ACTIVITY_SINGLE_TOP or
                    Intent.FLAG_ACTIVITY_CLEAR_TOP
            }
        )
        runCatching { startActivity(launchIntent) }
    }

    private fun updateOngoingNotification(shareState: ScreenShareSessionState, force: Boolean = false) {
        val currentLocaleTag = AppLocale.localeFor().toLanguageTag()
        if (!force &&
            lastNotificationLocaleTag == currentLocaleTag &&
            lastNotificationState?.let { samePresentation(it, shareState) } == true
        ) {
            return
        }
        ensureChannel()
        val mgr = getSystemService(Context.NOTIFICATION_SERVICE) as? NotificationManager ?: return
        runCatching { mgr.notify(NOTIFICATION_ID, buildNotification(shareState)) }
            .onSuccess {
                lastNotificationState = shareState
                lastNotificationLocaleTag = currentLocaleTag
            }
    }

    private fun ensureForegroundBeforeStop(notification: Notification) {
        if (foregroundActive) return
        runCatching {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
                startForeground(
                    NOTIFICATION_ID,
                    notification,
                    ServiceInfo.FOREGROUND_SERVICE_TYPE_SHORT_SERVICE
                )
            } else {
                startForeground(NOTIFICATION_ID, notification)
            }
            foregroundActive = true
        }
    }

    private fun stopSelfCleanly() {
        foregroundActive = false
        if (::dndController.isInitialized) {
            dndController.restoreIfNeeded()
        }
        if (::floatingOverlay.isInitialized) {
            floatingOverlay.hide()
        }
        runCatching {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N) {
                stopForeground(STOP_FOREGROUND_REMOVE)
            } else {
                @Suppress("DEPRECATION")
                stopForeground(true)
            }
        }
        stopSelf()
    }

    override fun onDestroy() {
        foregroundActive = false
        if (::dndController.isInitialized) {
            dndController.restoreIfNeeded()
        }
        if (::floatingOverlay.isInitialized) {
            floatingOverlay.hide()
        }
        serviceScope.cancel()
        super.onDestroy()
    }

    private fun ensureChannel() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val mgr = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
            val channel = NotificationChannel(
                CHANNEL_ID,
                AppStrings.get(S.app_fgs_share_channel_name),
                NotificationManager.IMPORTANCE_LOW
            ).apply {
                description = AppStrings.get(S.app_fgs_share_channel_desc)
            }
            mgr.createNotificationChannel(channel)
        }
    }

    private fun buildNotification(shareState: ScreenShareSessionState): Notification {
        val launchIntent = InternalIntentAuth.attach(
            Intent(this, MainActivity::class.java).apply {
                action = ACTION_OPEN_MEETING
                flags = Intent.FLAG_ACTIVITY_SINGLE_TOP or Intent.FLAG_ACTIVITY_CLEAR_TOP
            }
        )
        val piFlags = PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        val openPending = PendingIntent.getActivity(this, 10, launchIntent, piFlags)

        val stopIntent = Intent(this, ScreenShareForegroundService::class.java).apply {
            action = ACTION_STOP
        }
        val stopPending = PendingIntent.getService(this, 11, stopIntent, piFlags)

        val toggleAudioIntent = Intent(this, ScreenShareForegroundService::class.java).apply {
            action = ACTION_TOGGLE_AUDIO
        }
        val toggleAudioPending = PendingIntent.getService(this, 12, toggleAudioIntent, piFlags)

        val title = AppStrings.get(
            when {
                shareState.starting -> S.app_fgs_share_title_starting
                shareState.pausedBySystemCall -> S.app_fgs_share_title_paused_call
                shareState.paused -> S.app_fgs_share_title_paused
                !shareState.capturedContentVisible -> S.app_fgs_share_title_content_hidden
                else -> S.app_fgs_share_title_active
            }
        )
        val audioStatusText = AppStrings.get(
            if (shareState.shareSystemAudio) S.app_overlay_audio_on else S.app_overlay_audio_off
        )
        val toggleAudioActionTitle = AppStrings.get(
            if (shareState.shareSystemAudio) S.app_fgs_share_action_mute_audio else S.app_fgs_share_action_unmute_audio
        )

        val builder = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            Notification.Builder(this, CHANNEL_ID)
        } else {
            @Suppress("DEPRECATION")
            Notification.Builder(this)
        }
        builder
            .setContentTitle(title)
            .setContentText(AppStrings.get(S.app_fgs_share_notif_text, audioStatusText))
            .setSmallIcon(R.drawable.ic_stat_screen_share)
            .setCategory(Notification.CATEGORY_SERVICE)
            .setGroup("cohavora_fg_share")
            .setVisibility(Notification.VISIBILITY_PUBLIC)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setUsesChronometer(shareState.active && !shareState.paused)
            .setWhen(sessionStartWallMs)
            .setContentIntent(openPending)
            .addAction(Notification.Action.Builder(null, AppStrings.get(S.app_overlay_stop_share), stopPending).build())
        if (shareState.active && shareState.systemAudioSupported) {
            builder.addAction(Notification.Action.Builder(null, toggleAudioActionTitle, toggleAudioPending).build())
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            builder.setForegroundServiceBehavior(Notification.FOREGROUND_SERVICE_IMMEDIATE)
        }
        return builder.build()
    }

    companion object {
        const val ACTION_OPEN_MEETING = "com.cohavora.android.action.OPEN_MEETING_FROM_SHARE"
        private const val CHANNEL_ID = "cohavora_screen_share"
        private const val NOTIFICATION_ID = 4202
        private const val ACTION_START = "com.cohavora.android.action.START_SCREEN_SHARE"
        private const val ACTION_STOP = "com.cohavora.android.action.STOP_SCREEN_SHARE"
        private const val ACTION_TOGGLE_AUDIO = "com.cohavora.android.action.TOGGLE_SCREEN_SHARE_AUDIO"
        private const val EXTRA_RESULT_CODE = "result_code"
        private const val EXTRA_PROJECTION_DATA = "projection_data"
        private const val EXTRA_SHARE_SYS_AUDIO = "share_sys_audio"
        private const val EXTRA_QUALITY_MODE = "quality_mode"

        internal fun canStartFromBackgroundGuard(sdkInt: Int, inForeground: Boolean): Boolean =
            sdkInt < Build.VERSION_CODES.S || inForeground

        internal fun shouldShowFloatingOverlay(
            shareActive: Boolean,
            inForeground: Boolean,
            floatingBarEnabled: Boolean,
            canDrawOverlays: Boolean
        ): Boolean = shareActive && !inForeground && floatingBarEnabled && canDrawOverlays

        fun start(
            context: Context,
            resultCode: Int,
            data: Intent,
            shareSystemAudio: Boolean,
            qualityMode: ShareQualityMode
        ) {
            val appCtx = context.applicationContext
            val inForeground = (appCtx as? CohavoraApplication)?.appInForeground?.value ?: true
            if (!canStartFromBackgroundGuard(Build.VERSION.SDK_INT, inForeground)) return
            val intent = Intent(appCtx, ScreenShareForegroundService::class.java).apply {
                action = ACTION_START
                putExtra(EXTRA_RESULT_CODE, resultCode)
                putExtra(EXTRA_PROJECTION_DATA, data)
                putExtra(EXTRA_SHARE_SYS_AUDIO, shareSystemAudio)
                putExtra(EXTRA_QUALITY_MODE, qualityMode.name)
            }
            runCatching {
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                    appCtx.startForegroundService(intent)
                } else {
                    appCtx.startService(intent)
                }
            }
        }

        fun stop(context: Context) {
            runCatching {
                context.applicationContext.stopService(
                    Intent(context.applicationContext, ScreenShareForegroundService::class.java)
                )
            }
        }
    }
}
