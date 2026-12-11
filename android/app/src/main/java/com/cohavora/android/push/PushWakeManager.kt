// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android.push

import android.content.Context
import android.util.Log
import com.cohavora.android.AppSessionController
import com.cohavora.android.CohavoraApplication
import com.cohavora.core.storage.PushRegistrationStore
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

    private val stateLock = Any()
    private var initialized: Boolean = false
    private var activeProvider: PushProviderId? = null

    fun initialize(app: CohavoraApplication) {
        val rom = PushChannelRouter.detectRomSignals(app)
        val available = transports.filter { it.isAvailable(app) }.associateBy { it.providerId }
        val selectedId = PushChannelRouter.selectTransport(rom, available.keys)
        val transport = selectedId?.let { available[it] }
        val resolvedProvider = if (transport != null) selectedId else null
        val store = app.pushRegistrationStore
        val hasBufferedActiveToken = completeChannelSelection(store, resolvedProvider)
        if (resolvedProvider == null || transport == null) {
            Log.i(
                LOG_TAG,
                "[Push] No vendor/FCM push credentials configured for ROM=${rom.manufacturer}/${rom.brand} (gms=${rom.gmsAvailable}); WS-only mode active"
            )
            return
        }
        Log.i(LOG_TAG, "[Push] Registering transport=${resolvedProvider.wire}")
        transport.register(app) { token ->
            onTransportTokenReceived(app, resolvedProvider, token)
        }
        if (app.isStartupReady && (hasBufferedActiveToken || store.loadLocalToken(resolvedProvider.wire) != null)) {
            app.sessionController.syncPushTokenIfAuthenticated(resolvedProvider.wire)
        }
    }

    fun onSessionControllerReady(app: CohavoraApplication, controller: AppSessionController) {
        val store = app.pushRegistrationStore
        val providerToSync = synchronized(stateLock) {
            if (initialized) activeProvider else null
        } ?: return
        if (store.loadLocalToken(providerToSync.wire) != null) {
            controller.syncPushTokenIfAuthenticated(providerToSync.wire)
        }
    }

    fun onTransportTokenReceived(context: Context, provider: PushProviderId, token: String) {
        val clean = token.trim()
        if (clean.isEmpty()) return
        val app = context.applicationContext as? CohavoraApplication ?: return
        val shouldSync = recordIncomingToken(app.pushRegistrationStore, provider, clean)
        if (shouldSync && app.isStartupReady) {
            app.sessionController.syncPushTokenIfAuthenticated(provider.wire)
        }
    }

    internal fun recordIncomingToken(
        store: PushRegistrationStore,
        provider: PushProviderId,
        token: String
    ): Boolean {
        val clean = token.trim()
        if (clean.isEmpty()) return false
        synchronized(stateLock) {
            store.saveLocalToken(provider.wire, clean)
            return initialized && activeProvider == provider
        }
    }

    internal fun completeChannelSelection(
        store: PushRegistrationStore,
        selected: PushProviderId?
    ): Boolean = synchronized(stateLock) {
        activeProvider = selected
        initialized = true
        selected != null && store.loadLocalToken(selected.wire) != null
    }

    internal fun resetForTest() {
        synchronized(stateLock) {
            initialized = false
            activeProvider = null
        }
    }

    fun handleWakeSignalBlocking(
        context: Context,
        signal: PushWakeSignal,
        timeoutMs: Long = DEFAULT_WAKE_TIMEOUT_MS
    ): Boolean {
        val app = context.applicationContext as? CohavoraApplication ?: return false
        return runBlocking(Dispatchers.IO) {
            val result = withTimeoutOrNull(timeoutMs) {
                app.sessionController.handlePushWakeSignal(signal)
            }
            if (result == null) {
                Log.w(LOG_TAG, "[Push] wake signal timed out event=${signal.eventKind}")
                false
            } else {
                result
            }
        }
    }

    fun isInitialized(): Boolean = synchronized(stateLock) { initialized }

    fun activeProviderId(): PushProviderId? = synchronized(stateLock) { activeProvider }
}
