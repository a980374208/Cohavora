// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.app.Service
import android.content.Intent
import android.os.IBinder
import android.util.Log
import com.cohavora.android.push.PushProviderId
import com.cohavora.android.push.PushWakeManager
import com.cohavora.android.push.PushWakeSignal
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.launch

/**
 * Debug-only Service mirroring FirebaseMessagingService / MiPush MessageHandleService
 * wakeup lifecycle so local adb E2E can thaw a HyperOS-frozen process without
 * bringing MainActivity to foreground. Never included in release builds.
 */
class DebugPushWakeService : Service() {

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (!BuildConfig.DEBUG || intent == null) {
            stopSelf(startId)
            return START_NOT_STICKY
        }
        val appCtx = applicationContext
        when (intent.action) {
            DebugPushWakeReceiver.ACTION_REGISTER_TEST_TOKEN -> {
                val providerWire = intent.getStringExtra("provider")?.trim().orEmpty().ifEmpty { "mipush" }
                val provider = PushProviderId.fromWire(providerWire) ?: PushProviderId.MIPUSH
                val token = intent.getStringExtra("token")?.trim().orEmpty().ifEmpty { "debug_test_token" }
                scope.launch {
                    try {
                        PushWakeManager.onTransportTokenReceived(appCtx, provider, token)
                        Log.i(LOG_TAG, "[DebugPushService] registered local test token provider=${provider.wire}")
                    } finally {
                        stopSelf(startId)
                    }
                }
            }
            DebugPushWakeReceiver.ACTION_PUSH_WAKE -> {
                val type = intent.getStringExtra("type")?.trim().orEmpty().ifEmpty {
                    PushWakeSignal.TYPE_CALL_INCOMING
                }
                val callId = intent.getStringExtra("callID")?.trim().orEmpty()
                if (callId.isEmpty()) {
                    stopSelf(startId)
                    return START_NOT_STICKY
                }
                val expiresAtMs = intent.getLongExtra("expiresAtMs", -1L).takeIf { it > 0L }
                    ?: intent.getStringExtra("expiresAtMs")?.trim()?.toLongOrNull()
                    ?: 0L
                val signal = PushWakeSignal(type = type, callId = callId, expiresAtMs = expiresAtMs)
                scope.launch {
                    try {
                        val handled = PushWakeManager.handleWakeSignalBlocking(appCtx, signal)
                        Log.i(LOG_TAG, "[DebugPushService] wake type=${signal.type} callId=${signal.callId} handled=$handled")
                    } finally {
                        stopSelf(startId)
                    }
                }
            }
            else -> stopSelf(startId)
        }
        return START_NOT_STICKY
    }

    private companion object {
        const val LOG_TAG = "CohavoraPush"
        val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    }
}
