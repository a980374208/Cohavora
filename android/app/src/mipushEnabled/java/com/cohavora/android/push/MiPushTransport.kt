// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android.push

import android.content.Context
import com.cohavora.android.BuildConfig
import com.xiaomi.mipush.sdk.MiPushClient

object MiPushTransport : PushTransport {
    override val providerId: PushProviderId = PushProviderId.MIPUSH

    @Volatile
    private var pendingCallback: ((String) -> Unit)? = null

    override fun isAvailable(context: Context): Boolean =
        BuildConfig.MIPUSH_APP_ID.isNotBlank() && BuildConfig.MIPUSH_APP_KEY.isNotBlank()

    override fun register(context: Context, onToken: (String) -> Unit) {
        if (!isAvailable(context)) return
        pendingCallback = onToken
        val appCtx = context.applicationContext ?: context
        MiPushClient.registerPush(appCtx, BuildConfig.MIPUSH_APP_ID.trim(), BuildConfig.MIPUSH_APP_KEY.trim())
        val existingRegId = MiPushClient.getRegId(appCtx)?.trim().orEmpty()
        if (existingRegId.isNotEmpty()) {
            onToken(existingRegId)
        }
    }

    override fun unregister(context: Context) {
        pendingCallback = null
        val appCtx = context.applicationContext ?: context
        runCatching { MiPushClient.unregisterPush(appCtx) }
    }

    internal fun dispatchRegId(regId: String) {
        val clean = regId.trim()
        if (clean.isEmpty()) return
        pendingCallback?.invoke(clean)
    }
}
