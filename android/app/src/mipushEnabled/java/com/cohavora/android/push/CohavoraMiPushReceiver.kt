// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android.push

import android.content.Context
import android.util.Log
import com.xiaomi.mipush.sdk.ErrorCode
import com.xiaomi.mipush.sdk.MiPushClient
import com.xiaomi.mipush.sdk.MiPushCommandMessage
import com.xiaomi.mipush.sdk.MiPushMessage
import com.xiaomi.mipush.sdk.PushMessageReceiver

class CohavoraMiPushReceiver : PushMessageReceiver() {

    override fun onReceivePassThroughMessage(context: Context, message: MiPushMessage) {
        val signal = PushWakeSignal.parseJson(message.content) ?: return
        val handled = PushWakeManager.handleWakeSignalBlocking(context, signal)
        Log.i(LOG_TAG, "[Push] MiPush wake signal event=${signal.eventKind} handled=$handled")
    }

    override fun onReceiveRegisterResult(context: Context, message: MiPushCommandMessage) {
        if (message.command == MiPushClient.COMMAND_REGISTER && message.resultCode == ErrorCode.SUCCESS.toLong()) {
            val regId = message.commandArguments?.firstOrNull()?.trim().orEmpty()
            if (regId.isNotEmpty()) {
                Log.i(LOG_TAG, "[Push] MiPush registration succeeded (redacted)")
                MiPushTransport.dispatchRegId(regId)
                PushWakeManager.onTransportTokenReceived(context, PushProviderId.MIPUSH, regId)
            }
        }
    }

    private companion object {
        const val LOG_TAG = "CohavoraPush"
    }
}
