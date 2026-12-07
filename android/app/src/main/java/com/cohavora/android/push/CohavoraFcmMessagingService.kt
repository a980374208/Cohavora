// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android.push

import android.util.Log
import com.google.firebase.messaging.FirebaseMessagingService
import com.google.firebase.messaging.RemoteMessage

class CohavoraFcmMessagingService : FirebaseMessagingService() {

    override fun onNewToken(token: String) {
        super.onNewToken(token)
        val trimmed = token.trim()
        if (trimmed.isEmpty()) return
        Log.i(LOG_TAG, "[Push] FCM onNewToken received (redacted)")
        PushWakeManager.onTransportTokenReceived(applicationContext, PushProviderId.FCM, trimmed)
    }

    override fun onMessageReceived(remoteMessage: RemoteMessage) {
        super.onMessageReceived(remoteMessage)
        val signal = PushWakeSignal.parse(remoteMessage.data) ?: return
        Log.i(LOG_TAG, "[Push] FCM wake signal type=${signal.type} callId=${signal.callId}")
        PushWakeManager.handleWakeSignalBlocking(applicationContext, signal)
    }

    private companion object {
        const val LOG_TAG = "CohavoraPush"
    }
}
