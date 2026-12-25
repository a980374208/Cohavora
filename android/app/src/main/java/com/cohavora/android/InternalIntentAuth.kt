// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.Build
import androidx.core.content.ContextCompat
import java.security.MessageDigest
import java.security.SecureRandom

/**
 * Single-process 128-bit capability token and non-exported dynamic BroadcastReceiver helper.
 *
 * Prevents untrusted local apps from spoofing sensitive internal actions on the exported
 * MainActivity (such as CALL_ACCEPT) or reaching dynamic PiP / call notification receivers.
 */
internal object InternalIntentAuth {
    const val EXTRA_CAPABILITY_TOKEN = "com.cohavora.android.extra.INTERNAL_CAPABILITY_TOKEN"

    private val processTokenHex: String
    private val expectedTokenUtf8: ByteArray

    init {
        val randomBytes = ByteArray(16)
        SecureRandom().nextBytes(randomBytes)
        val hexChars = "0123456789abcdef"
        val sb = StringBuilder(32)
        for (b in randomBytes) {
            val v = b.toInt() and 0xFF
            sb.append(hexChars[v ushr 4])
            sb.append(hexChars[v and 0x0F])
        }
        processTokenHex = sb.toString()
        expectedTokenUtf8 = processTokenHex.toByteArray(Charsets.UTF_8)
    }

    fun attach(intent: Intent): Intent {
        intent.putExtra(EXTRA_CAPABILITY_TOKEN, processTokenHex)
        return intent
    }

    fun verifyToken(supplied: String?): Boolean {
        if (supplied == null) return false
        val suppliedBytes = supplied.toByteArray(Charsets.UTF_8)
        return MessageDigest.isEqual(expectedTokenUtf8, suppliedBytes)
    }

    fun verify(intent: Intent?): Boolean {
        if (intent == null) return false
        val supplied = try {
            intent.getStringExtra(EXTRA_CAPABILITY_TOKEN)
        } catch (_: RuntimeException) {
            null
        }
        return verifyToken(supplied)
    }

    fun verifyAndConsume(intent: Intent?): Boolean {
        if (intent == null) return false
        val supplied = try {
            intent.getStringExtra(EXTRA_CAPABILITY_TOKEN)
        } catch (_: RuntimeException) {
            null
        }
        try {
            intent.removeExtra(EXTRA_CAPABILITY_TOKEN)
        } catch (_: RuntimeException) {
        }
        return verifyToken(supplied)
    }

    fun registerNotExportedReceiver(
        context: Context,
        receiver: BroadcastReceiver,
        filter: IntentFilter
    ) {
        if (Build.VERSION.SDK_INT > 0) {
            ContextCompat.registerReceiver(
                context,
                receiver,
                filter,
                ContextCompat.RECEIVER_NOT_EXPORTED
            )
        } else {
            // Pure-JVM mocked android.jar fallback (SDK_INT == 0 under returnDefaultValues = true).
            context.registerReceiver(receiver, filter, Context.RECEIVER_NOT_EXPORTED)
        }
    }
}
