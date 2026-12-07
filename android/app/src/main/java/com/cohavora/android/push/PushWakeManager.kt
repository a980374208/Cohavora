// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android.push

import android.content.Context
import android.util.Log
import com.cohavora.android.CohavoraApplication
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeoutOrNull

object PushWakeManager {
    private const val LOG_TAG = "CohavoraPush"
    private const val DEFAULT_WAKE_TIMEOUT_MS = 8_000L

    private val transports: List<PushTransport> = listOf(
        MiPushTransport,
        FcmPushTransport
    )

    @Volatile
    private var activeProvider: PushProviderId? = null

    fun initialize(app: CohavoraApplication) {
        val rom = PushChannelRouter.detectRomSignals(app)
        val available = transports.filter { it.isAvailable(app) }.associateBy { it.providerId }
        val selectedId = PushChannelRouter.selectTransport(rom, available.keys)
        activeProvider = selectedId
        if (selectedId == null) {
            Log.i(
                LOG_TAG,
                "[Push] No vendor/FCM push credentials configured for ROM=${rom.manufacturer}/${rom.brand} (gms=${rom.gmsAvailable}); WS-only mode active"
            )
            return
        }
        val transport = available[selectedId] ?: return
        Log.i(LOG_TAG, "[Push] Registering transport=${selectedId.wire}")
        transport.register(app) { token ->
            onTransportTokenReceived(app, selectedId, token)
        }
    }

    fun onTransportTokenReceived(context: Context, provider: PushProviderId, token: String) {
        val clean = token.trim()
        if (clean.isEmpty()) return
        val app = context.applicationContext as? CohavoraApplication ?: return
        app.pushRegistrationStore.saveLocalToken(provider.wire, clean)
        if (app.isStartupReady) {
            app.sessionController.syncPushTokenIfAuthenticated()
        }
    }

    fun handleWakeSignalBlocking(
        context: Context,
        signal: PushWakeSignal,
        timeoutMs: Long = DEFAULT_WAKE_TIMEOUT_MS
    ): Boolean {
        val app = context.applicationContext as? CohavoraApplication ?: return false
        return runBlocking(Dispatchers.IO) {
            withTimeoutOrNull(timeoutMs) {
                app.sessionController.handlePushWakeSignal(signal)
            } ?: false
        }
    }

    fun activeProviderId(): PushProviderId? = activeProvider
}
