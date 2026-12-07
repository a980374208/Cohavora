// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android.push

import android.content.Context
import android.util.Log
import com.cohavora.android.BuildConfig
import com.google.firebase.FirebaseApp
import com.google.firebase.FirebaseOptions
import com.google.firebase.messaging.FirebaseMessaging

object FcmPushTransport : PushTransport {
    private const val LOG_TAG = "CohavoraPush"

    override val providerId: PushProviderId = PushProviderId.FCM

    override fun isAvailable(context: Context): Boolean = ensureFirebaseApp(context) != null

    override fun register(context: Context, onToken: (String) -> Unit) {
        val app = ensureFirebaseApp(context) ?: return
        runCatching {
            FirebaseMessaging.getInstance().token.addOnCompleteListener { task ->
                if (!task.isSuccessful) {
                    Log.w(LOG_TAG, "[Push] FCM token fetch failed: ${task.exception?.javaClass?.simpleName ?: "unknown"}")
                    return@addOnCompleteListener
                }
                val token = task.result?.trim().orEmpty()
                if (token.isNotEmpty()) {
                    onToken(token)
                }
            }
        }.onFailure { err ->
            Log.w(LOG_TAG, "[Push] FCM register failed: ${err.javaClass.simpleName} app=${app.name}")
        }
    }

    override fun unregister(context: Context) {
        if (ensureFirebaseApp(context) == null) return
        runCatching { FirebaseMessaging.getInstance().deleteToken() }
    }

    @Synchronized
    internal fun ensureFirebaseApp(context: Context): FirebaseApp? {
        val appCtx = context.applicationContext ?: context
        FirebaseApp.getApps(appCtx).firstOrNull()?.let { return it }

        val appId = BuildConfig.FCM_APP_ID.trim()
        val apiKey = BuildConfig.FCM_API_KEY.trim()
        val projectId = BuildConfig.FCM_PROJECT_ID.trim()
        if (appId.isEmpty() || apiKey.isEmpty() || projectId.isEmpty()) {
            return null
        }

        val builder = FirebaseOptions.Builder()
            .setApplicationId(appId)
            .setApiKey(apiKey)
            .setProjectId(projectId)
        val senderId = BuildConfig.FCM_SENDER_ID.trim()
        if (senderId.isNotEmpty()) {
            builder.setGcmSenderId(senderId)
        }
        return runCatching { FirebaseApp.initializeApp(appCtx, builder.build()) }.getOrNull()
    }
}
