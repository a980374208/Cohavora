// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.Manifest
import android.annotation.SuppressLint
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Person
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.os.Build
import androidx.annotation.RequiresApi
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.CallMediaType
import com.cohavora.core.model.CallMode
import com.cohavora.core.model.CallSessionUi

/**
 * Background and lockscreen incoming call notification and ringtone controller:
 * - Posts a high-importance CATEGORY_CALL notification when an incoming call arrives while the app is not in foreground;
 * - Uses native Person + Notification.CallStyle.forIncomingCall on API 31+ when full-screen intent is permitted, and gracefully falls back to Heads-Up action buttons when API 34+ full-screen intent permission is unavailable;
 * - Coordinates CallRingtonePlayer so background and foreground UI never double-play ringtones.
 */
internal class CallNotificationController(
    context: Context,
    private val onAcceptCall: () -> Unit,
    private val onDeclineCall: () -> Unit,
    private val enforceIntentAuth: Boolean = Build.VERSION.SDK_INT > 0
) {
    private val appContext = context.applicationContext
    private val ringtonePlayer = CallRingtonePlayer(appContext)
    private var activeCallId: String? = null
    private var receiverRegistered = false

    private val callActionReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context?, intent: Intent?) {
            val action = intent?.action ?: return
            if (action != ACTION_CALL_ACCEPT && action != ACTION_CALL_DECLINE) {
                return
            }
            if (enforceIntentAuth && !InternalIntentAuth.verifyAndConsume(intent)) {
                intent.action = null
                return
            }
            when (action) {
                ACTION_CALL_ACCEPT -> {
                    intent.action = null
                    cancel()
                    onAcceptCall()
                    runCatching {
                        appContext.startActivity(buildActivityIntent(ACTION_OPEN_INCOMING_CALL))
                    }
                }
                ACTION_CALL_DECLINE -> {
                    intent.action = null
                    cancel()
                    onDeclineCall()
                }
            }
        }
    }

    fun register() {
        if (receiverRegistered) return
        ensureChannel()
        val filter = IntentFilter().apply {
            addAction(ACTION_CALL_ACCEPT)
            addAction(ACTION_CALL_DECLINE)
        }
        InternalIntentAuth.registerNotExportedReceiver(appContext, callActionReceiver, filter)
        receiverRegistered = true
    }

    fun unregister() {
        cancel()
        if (!receiverRegistered) return
        receiverRegistered = false
        runCatching { appContext.unregisterReceiver(callActionReceiver) }
    }

    fun showIncomingCall(call: CallSessionUi) {
        val isNewCall = activeCallId != call.callId
        activeCallId = call.callId
        if (isNewCall) {
            ringtonePlayer.startIncoming()
        }
        ensureChannel()
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
            appContext.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
        ) {
            return
        }
        val mgr = appContext.getSystemService(Context.NOTIFICATION_SERVICE) as? NotificationManager ?: return
        val notification = buildNotification(call, mgr)
        runCatching { mgr.notify(NOTIFICATION_ID, notification) }
    }

    fun cancel() {
        val hadActive = activeCallId != null
        activeCallId = null
        ringtonePlayer.stop()
        if (hadActive) {
            val mgr = appContext.getSystemService(Context.NOTIFICATION_SERVICE) as? NotificationManager
            runCatching { mgr?.cancel(NOTIFICATION_ID) }
        }
    }

    private fun ensureChannel() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val mgr = appContext.getSystemService(Context.NOTIFICATION_SERVICE) as? NotificationManager ?: return
            val channel = NotificationChannel(
                CHANNEL_ID,
                AppStrings.get(S.app_call_notif_channel_name),
                NotificationManager.IMPORTANCE_HIGH
            ).apply {
                description = AppStrings.get(S.app_call_notif_channel_desc)
                lockscreenVisibility = Notification.VISIBILITY_PUBLIC
                setSound(null, null)
                enableVibration(true)
            }
            mgr.createNotificationChannel(channel)
        }
    }

    private fun buildActivityIntent(action: String): Intent =
        InternalIntentAuth.attach(
            Intent(appContext, MainActivity::class.java).apply {
                this.action = action
                flags = Intent.FLAG_ACTIVITY_NEW_TASK or
                    Intent.FLAG_ACTIVITY_SINGLE_TOP or
                    Intent.FLAG_ACTIVITY_CLEAR_TOP
            }
        )

    private fun buildNotification(call: CallSessionUi, mgr: NotificationManager): Notification {
        val piFlags = PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        val openCallPendingIntent = PendingIntent.getActivity(
            appContext,
            3201,
            buildActivityIntent(ACTION_OPEN_INCOMING_CALL),
            piFlags
        )
        val acceptPendingIntent = PendingIntent.getActivity(
            appContext,
            3202,
            buildActivityIntent(ACTION_CALL_ACCEPT),
            piFlags
        )
        val declineIntent = InternalIntentAuth.attach(
            Intent(ACTION_CALL_DECLINE).setPackage(appContext.packageName)
        )
        val declinePendingIntent = PendingIntent.getBroadcast(
            appContext,
            3203,
            declineIntent,
            piFlags
        )

        val callerName = call.callerNickname
            .ifBlank { call.callerUserId }
            .ifBlank { AppStrings.get(S.app_call_notif_unknown_caller) }
        val callKindLabel = AppStrings.get(
            when {
                call.mode == CallMode.MeetingInvite -> S.app_call_kind_meeting_invite
                call.mediaType == CallMediaType.Audio -> S.app_call_kind_audio
                else -> S.app_call_kind_video
            }
        )
        val bodyText = if (call.meetingTitle.isNotBlank()) {
            AppStrings.get(S.app_call_notif_body_with_title, callKindLabel, call.meetingTitle)
        } else {
            AppStrings.get(
                S.app_call_notif_body_with_title,
                callKindLabel,
                AppStrings.get(S.app_call_incoming_hint)
            )
        }

        val builder = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            Notification.Builder(appContext, CHANNEL_ID)
        } else {
            @Suppress("DEPRECATION")
            Notification.Builder(appContext).setPriority(Notification.PRIORITY_MAX)
        }

        val canFullScreen = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
            Api34FullScreenHelper.canUseFullScreenIntent(mgr)
        } else {
            true
        }

        builder
            .setSmallIcon(android.R.drawable.sym_action_call)
            .setContentTitle(callerName)
            .setContentText(bodyText)
            .setCategory(Notification.CATEGORY_CALL)
            .setVisibility(Notification.VISIBILITY_PUBLIC)
            .setGroup("cohavora_incoming_call")
            .setOngoing(true)
            .setAutoCancel(false)
            .setOnlyAlertOnce(true)
            .setContentIntent(openCallPendingIntent)

        if (canFullScreen) {
            builder.setFullScreenIntent(openCallPendingIntent, true)
        }

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && canFullScreen) {
            Api31CallStyleHelper.applyIncomingCallStyle(
                builder = builder,
                callerName = callerName,
                isVideo = call.mediaType == CallMediaType.Video,
                declinePendingIntent = declinePendingIntent,
                acceptPendingIntent = acceptPendingIntent
            )
        } else {
            builder
                .addAction(
                    Notification.Action.Builder(
                        null,
                        AppStrings.get(S.app_call_reject),
                        declinePendingIntent
                    ).build()
                )
                .addAction(
                    Notification.Action.Builder(
                        null,
                        AppStrings.get(S.app_call_accept),
                        acceptPendingIntent
                    ).build()
                )
        }

        return builder.build()
    }

    @RequiresApi(Build.VERSION_CODES.S)
    private object Api31CallStyleHelper {
        fun applyIncomingCallStyle(
            builder: Notification.Builder,
            callerName: String,
            isVideo: Boolean,
            declinePendingIntent: PendingIntent,
            acceptPendingIntent: PendingIntent
        ) {
            val caller = Person.Builder()
                .setName(callerName)
                .setImportant(true)
                .build()
            val style = Notification.CallStyle.forIncomingCall(
                caller,
                declinePendingIntent,
                acceptPendingIntent
            ).setIsVideo(isVideo)
            builder.style = style
        }
    }

    @RequiresApi(Build.VERSION_CODES.UPSIDE_DOWN_CAKE)
    private object Api34FullScreenHelper {
        fun canUseFullScreenIntent(mgr: NotificationManager): Boolean =
            mgr.canUseFullScreenIntent()
    }

    companion object {
        const val ACTION_CALL_ACCEPT = "com.cohavora.android.action.CALL_ACCEPT"
        const val ACTION_CALL_DECLINE = "com.cohavora.android.action.CALL_DECLINE"
        const val ACTION_OPEN_INCOMING_CALL = "com.cohavora.android.action.OPEN_INCOMING_CALL"
        private const val CHANNEL_ID = "cohavora_incoming_calls"
        private const val NOTIFICATION_ID = 4203
    }
}
