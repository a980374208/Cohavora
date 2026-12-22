// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

/** No-op stub shipped in release/directRelease builds (AutomationWS disabled). */
internal class AutomationWsHost(
    @Suppress("UNUSED_PARAMETER") activity: MainActivity,
    @Suppress("UNUSED_PARAMETER") app: CohavoraApplication
) {
    fun start(
        @Suppress("UNUSED_PARAMETER") port: Int,
        @Suppress("UNUSED_PARAMETER") secret: String,
        @Suppress("UNUSED_PARAMETER") readyFilePath: String?
    ): Boolean = false

    fun stop() {}

    companion object {
        const val EXTRA_PORT = "cohavora.automation.ws.port"
        const val EXTRA_SECRET = "cohavora.automation.ws.secret"
        const val EXTRA_READY_FILE = "cohavora.automation.ws.ready_file"

        fun isOptInBuild(): Boolean = false

        internal fun isTrustedAutomationCaller(
            @Suppress("UNUSED_PARAMETER") sdkInt: Int,
            @Suppress("UNUSED_PARAMETER") myUid: Int,
            @Suppress("UNUSED_PARAMETER") myPackageName: String,
            @Suppress("UNUSED_PARAMETER") launchedFromUid: Int?,
            @Suppress("UNUSED_PARAMETER") launchedFromPackage: String?,
            @Suppress("UNUSED_PARAMETER") callingPackage: String?,
            @Suppress("UNUSED_PARAMETER") referrerHost: String?,
            @Suppress("UNUSED_PARAMETER") hasSpoofableReferrerExtra: Boolean
        ): Boolean = false
    }
}
