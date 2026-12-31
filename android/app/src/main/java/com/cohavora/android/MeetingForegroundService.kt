// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.Manifest
import android.app.AppOpsManager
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
import android.os.Process
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.AppStrings

/**
 * In-meeting background keep-alive and A/V capture foreground service:
 * Complies with Android 14+ foreground service type permission gates by dynamically combining service types based on currently granted RECORD_AUDIO / CAMERA permissions.
 */
class MeetingForegroundService : Service() {

    private var foregroundActive = false
    private var rawMeetingTitle: String? = null

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onCreate() {
        super.onCreate()
        isRunning = true
        ensureChannel()
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        (application as? CohavoraApplication)?.syncExternalPlatformLocale() ?: AppLocale.refreshSystemLocale()
        ensureChannel()
        if (foregroundActive) {
            val activeTitle = rawMeetingTitle ?: AppStrings.get(S.app_fgs_meeting_default_title)
            val mgr = getSystemService(Context.NOTIFICATION_SERVICE) as? NotificationManager
            runCatching { mgr?.notify(NOTIFICATION_ID, buildNotification(activeTitle)) }
        }
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        ensureChannel()
        // A queued start may outlive its room or be delivered to a cold process.
        val app = application as? CohavoraApplication
        val room = app?.takeIf { it.isStartupReady }?.meetingEngine?.uiState?.value
        val active = room?.isRealMeetingActive == true
        val extraTitle = if (active) room?.meetingTitle?.trim().orEmpty() else ""
        val isDefaultTitle = extraTitle.isEmpty() ||
            extraTitle == "Cohavora Meeting" ||
            extraTitle == "Cohavora 会议" ||
            extraTitle == "Cohavora Meeting in Progress" ||
            extraTitle == "Cohavora 会议进行中"
        rawMeetingTitle = if (isDefaultTitle) null else extraTitle
        val title = rawMeetingTitle ?: AppStrings.get(S.app_fgs_meeting_default_title)
        val notification = buildNotification(title)
        val wasForeground = foregroundActive

        if (intent?.action != ACTION_START || !active) {
            ensureForegroundBeforeStop(notification)
            stopSelfCleanly()
            return START_NOT_STICKY
        }

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
            val typeMask = resolveGrantedServiceTypeMask(this)
            if (typeMask == 0) {
                ensureForegroundBeforeStop(notification)
                stopSelfCleanly()
                return START_NOT_STICKY
            }
            val started = runCatching {
                startForeground(NOTIFICATION_ID, notification, typeMask)
                true
            }.getOrDefault(false)
            if (!started) {
                ensureForegroundBeforeStop(notification)
                stopSelfCleanly()
                return START_NOT_STICKY
            }
            foregroundActive = true
        } else if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            val typeMask = resolveGrantedServiceTypeMask(this)
            val started = runCatching {
                if (typeMask != 0) {
                    startForeground(NOTIFICATION_ID, notification, typeMask)
                } else {
                    startForeground(NOTIFICATION_ID, notification)
                }
                true
            }.getOrDefault(false)
            if (started) {
                foregroundActive = true
            } else {
                ensureForegroundBeforeStop(notification)
                stopSelfCleanly()
                return START_NOT_STICKY
            }
        } else {
            val started = runCatching {
                startForeground(NOTIFICATION_ID, notification)
                true
            }.getOrDefault(false)
            if (started) {
                foregroundActive = true
            } else {
                stopSelfCleanly()
                return START_NOT_STICKY
            }
        }

        if (wasForeground && foregroundActive) {
            // Re-post explicitly so Android 15 / HyperOS updates ongoing notification text immediately on locale switches.
            val mgr = getSystemService(Context.NOTIFICATION_SERVICE) as? NotificationManager
            runCatching { mgr?.notify(NOTIFICATION_ID, notification) }
        }

        return START_NOT_STICKY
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
        rawMeetingTitle = null
        isRunning = false
        super.onDestroy()
    }

    private fun ensureChannel() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val mgr = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
            val channel = NotificationChannel(
                CHANNEL_ID,
                AppStrings.get(S.app_fgs_meeting_channel_name),
                NotificationManager.IMPORTANCE_LOW
            ).apply {
                description = AppStrings.get(S.app_fgs_meeting_channel_desc)
            }
            mgr.createNotificationChannel(channel)
        }
    }

    private fun buildNotification(title: String): Notification {
        val launchIntent = Intent(this, MainActivity::class.java).apply {
            flags = Intent.FLAG_ACTIVITY_SINGLE_TOP or Intent.FLAG_ACTIVITY_CLEAR_TOP
        }
        val piFlags = PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        val pendingIntent = PendingIntent.getActivity(this, 0, launchIntent, piFlags)
        val bodyText = AppStrings.get(S.app_fgs_meeting_notif_text)

        fun createBuilder(): Notification.Builder = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            Notification.Builder(this, CHANNEL_ID)
        } else {
            @Suppress("DEPRECATION")
            Notification.Builder(this)
        }

        // Provide a localized public representation so Android 15 projection/lockscreen redaction does not fall back to generic text,
        // and assign an explicit group key so GroupHelper does not merge with ScreenShareForegroundService into ranker_group.
        val publicVersion = createBuilder()
            .setContentTitle(AppStrings.get(S.app_fgs_meeting_default_title))
            .setContentText(bodyText)
            .setSmallIcon(android.R.drawable.ic_btn_speak_now)
            .setOngoing(true)
            .setGroup("cohavora_fg_meeting")
            .setVisibility(Notification.VISIBILITY_PUBLIC)
            .setContentIntent(pendingIntent)
            .build()

        return createBuilder()
            .setContentTitle(title)
            .setContentText(bodyText)
            .setSmallIcon(android.R.drawable.ic_btn_speak_now)
            .setOngoing(true)
            .setGroup("cohavora_fg_meeting")
            .setPublicVersion(publicVersion)
            .setContentIntent(pendingIntent)
            .build()
    }

    companion object {
        private const val CHANNEL_ID = "cohavora_meeting_ongoing"
        private const val NOTIFICATION_ID = 4201
        private const val ACTION_START = "com.cohavora.android.action.START_MEETING_FGS"
        private const val EXTRA_MEETING_TITLE = "meeting_title"

        @Volatile
        private var isRunning = false

        internal fun combineServiceTypeMask(sdkInt: Int, micGranted: Boolean, cameraGranted: Boolean): Int {
            if (sdkInt < Build.VERSION_CODES.R) return 0
            var mask = 0
            if (micGranted) {
                mask = mask or ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE
            }
            if (cameraGranted) {
                mask = mask or ServiceInfo.FOREGROUND_SERVICE_TYPE_CAMERA
            }
            return mask
        }

        internal fun shouldStartMeetingForegroundService(
            sdkInt: Int,
            active: Boolean,
            typeMask: Int,
            isRunning: Boolean,
            inForeground: Boolean
        ): Boolean {
            if (!active) return false
            if (sdkInt >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE && typeMask == 0) {
                return false
            }
            if (sdkInt >= Build.VERSION_CODES.S && !isRunning && !inForeground) {
                return false
            }
            return true
        }

        fun sync(context: Context, active: Boolean, title: String) {
            val appCtx = context.applicationContext
            val typeMask = if (active) resolveGrantedServiceTypeMask(appCtx) else 0
            val inForeground = (appCtx as? CohavoraApplication)?.appInForeground?.value ?: true
            if (!shouldStartMeetingForegroundService(Build.VERSION.SDK_INT, active, typeMask, isRunning, inForeground)) {
                // A running service can lose its last permitted capture type.
                if (!active || isRunning) {
                    runCatching { appCtx.stopService(Intent(appCtx, MeetingForegroundService::class.java)) }
                }
                return
            }

            val intent = Intent(appCtx, MeetingForegroundService::class.java).apply {
                action = ACTION_START
                putExtra(EXTRA_MEETING_TITLE, title)
            }
            runCatching {
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                    appCtx.startForegroundService(intent)
                } else {
                    appCtx.startService(intent)
                }
            }
        }

        private fun hasGrantedAppOp(context: Context, permission: String, opStr: String): Boolean {
            if (context.checkSelfPermission(permission) != PackageManager.PERMISSION_GRANTED) {
                return false
            }
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                val appOps = context.getSystemService(Context.APP_OPS_SERVICE) as? AppOpsManager ?: return true
                val mode = runCatching {
                    appOps.unsafeCheckOpNoThrow(opStr, Process.myUid(), context.packageName)
                }.getOrDefault(AppOpsManager.MODE_ALLOWED)
                return mode == AppOpsManager.MODE_ALLOWED
            }
            return true
        }

        private fun resolveGrantedServiceTypeMask(context: Context): Int =
            combineServiceTypeMask(
                sdkInt = Build.VERSION.SDK_INT,
                micGranted = hasGrantedAppOp(context, Manifest.permission.RECORD_AUDIO, AppOpsManager.OPSTR_RECORD_AUDIO),
                cameraGranted = hasGrantedAppOp(context, Manifest.permission.CAMERA, AppOpsManager.OPSTR_CAMERA)
            )
    }
}
