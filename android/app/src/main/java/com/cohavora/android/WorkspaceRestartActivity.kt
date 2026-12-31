// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.app.Activity
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.Process
import java.io.File

/**
 * Dedicated `:restart` process trampoline for clean cold restarts after switching workspace mode.
 *
 * Launching this activity in a separate process while the host activity is still foreground
 * avoids Android 12+/14+/MIUI background activity launch (BAL) suppression, and terminating the
 * old main process afterward guarantees AMS cold-spawns a fresh main process with the persisted
 * workspace mode.
 */
class WorkspaceRestartActivity : Activity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val mainPid = intent?.getIntExtra(EXTRA_MAIN_PID, -1) ?: -1
        if (mainPid > 0 && mainPid != Process.myPid()) {
            Process.killProcess(mainPid)
        }
        startActivity(defaultRestartIntent(this))
        finish()
        Handler(Looper.getMainLooper()).post {
            Runtime.getRuntime().exit(0)
        }
    }

    companion object {
        internal const val RESTART_PROCESS_SUFFIX = ":restart"
        internal const val EXTRA_MAIN_PID = "com.cohavora.android.extra.MAIN_PID"

        internal fun isRestartHelperProcess(processName: String?): Boolean =
            !processName.isNullOrEmpty() && processName.endsWith(RESTART_PROCESS_SUFFIX)

        internal fun currentProcessName(): String {
            if (android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.P) {
                return android.app.Application.getProcessName().orEmpty()
            }
            return runCatching {
                File("/proc/self/cmdline").readText().trim('\u0000', ' ', '\n', '\r')
            }.getOrNull().orEmpty()
        }

        internal fun defaultRestartIntent(context: Context): Intent {
            val launchComponent = context.packageManager
                ?.getLaunchIntentForPackage(context.packageName)
                ?.component
                ?: ComponentName(context, MainActivity::class.java)
            return Intent.makeRestartActivityTask(launchComponent)
        }

        internal fun createTrampolineIntent(
            context: Context,
            mainPid: Int = Process.myPid()
        ): Intent = Intent(context, WorkspaceRestartActivity::class.java).apply {
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            putExtra(EXTRA_MAIN_PID, mainPid)
        }

        fun triggerRestart(
            hostContext: Context,
            mainPid: Int = Process.myPid(),
            startActivityAction: (Intent) -> Unit = { hostContext.startActivity(it) },
            finishHostAction: () -> Unit = { (hostContext as? Activity)?.finishAffinity() },
            exitProcessAction: () -> Unit = {
                val mainLooper = Looper.getMainLooper()
                if (mainLooper != null) {
                    // Keep foreground process alive long enough for AMS/Zygote to spawn `:restart`
                    // (which kills mainPid in onCreate); fallback exit fires after 650ms if needed.
                    Handler(mainLooper).postDelayed({ Runtime.getRuntime().exit(0) }, 650L)
                } else {
                    Runtime.getRuntime().exit(0)
                }
            }
        ) {
            val trampoline = createTrampolineIntent(hostContext, mainPid)
            // Start the `:restart` trampoline while the host Activity is still in the foreground,
            // then finish the old task and exit the old main process.
            startActivityAction(trampoline)
            finishHostAction()
            exitProcessAction()
        }
    }
}
