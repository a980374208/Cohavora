// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.util.Log
import com.cohavora.android.push.PushProviderId
import com.cohavora.android.push.PushWakeManager
import com.cohavora.android.push.PushWakeSignal
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.launch

/**
 * Debug-only BroadcastReceiver enabling adb E2E verification of push token registration
 * and frozen-background push wakeup without external FCM/MiPush credentials.
 */
class DebugPushWakeReceiver : BroadcastReceiver() {

    override fun onReceive(context: Context?, intent: Intent?) {
        val appCtx = context?.applicationContext ?: return
        if (!BuildConfig.DEBUG || intent == null) return

        when (intent.action) {
            ACTION_REGISTER_TEST_TOKEN -> {
                val providerWire = intent.getStringExtra(EXTRA_PROVIDER)?.trim().orEmpty().ifEmpty { "mipush" }
                val provider = PushProviderId.fromWire(providerWire) ?: PushProviderId.MIPUSH
                val token = intent.getStringExtra(EXTRA_TOKEN)?.trim().orEmpty().ifEmpty { "debug_test_token" }
                val pending = goAsync()
                scope.launch {
                    try {
                        PushWakeManager.onTransportTokenReceived(appCtx, provider, token)
                        Log.i(LOG_TAG, "[DebugPush] registered local test token provider=${provider.wire}")
                    } finally {
                        pending.finish()
                    }
                }
            }
            ACTION_PUSH_WAKE -> {
                val type = intent.getStringExtra(EXTRA_TYPE)?.trim().orEmpty().ifEmpty {
                    PushWakeSignal.TYPE_CALL_INCOMING
                }
                val callId = intent.getStringExtra(EXTRA_CALL_ID)?.trim().orEmpty()
                if (callId.isEmpty()) return
                val expiresAtMs = intent.getLongExtra(EXTRA_EXPIRES_AT_MS, -1L).takeIf { it > 0L }
                    ?: intent.getStringExtra(EXTRA_EXPIRES_AT_MS)?.trim()?.toLongOrNull()
                    ?: 0L
                val signal = PushWakeSignal(type = type, callId = callId, expiresAtMs = expiresAtMs)
                val pending = goAsync()
                scope.launch {
                    try {
                        val handled = PushWakeManager.handleWakeSignalBlocking(appCtx, signal)
                        Log.i(LOG_TAG, "[DebugPush] wake type=${signal.type} callId=${signal.callId} handled=$handled")
                    } finally {
                        pending.finish()
                    }
                }
            }
        }
    }

    companion object {
        const val ACTION_PUSH_WAKE = "com.cohavora.android.debug.PUSH_WAKE"
        const val ACTION_REGISTER_TEST_TOKEN = "com.cohavora.android.debug.PUSH_REGISTER_TEST_TOKEN"
        private const val EXTRA_PROVIDER = "provider"
        private const val EXTRA_TOKEN = "token"
        private const val EXTRA_TYPE = "type"
        private const val EXTRA_CALL_ID = "callID"
        private const val EXTRA_EXPIRES_AT_MS = "expiresAtMs"
        private const val LOG_TAG = "CohavoraPush"
        private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    }
}
