// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android.push

import android.content.Context

/**
 * Compile-time stub used when no proprietary Xiaomi MiPush AAR/JAR is present under app/libs/.
 * Drop MiPush_SDK_Client_*.aar into android/app/libs/ to activate mipushEnabled automatically.
 */
object MiPushTransport : PushTransport {
    override val providerId: PushProviderId = PushProviderId.MIPUSH

    override fun isAvailable(context: Context): Boolean = false

    override fun register(context: Context, onToken: (String) -> Unit) = Unit

    override fun unregister(context: Context) = Unit
}
