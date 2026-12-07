// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.app.NotificationManager
import android.content.Context
import android.content.Intent
import android.os.Build
import android.provider.Settings

internal interface DndPolicyBackend {
    fun isGranted(): Boolean
    fun currentFilter(): Int
    fun setFilter(filter: Int): Boolean
}

internal class ScreenShareDndController(
    private val backend: DndPolicyBackend,
) {
    private var applied = false
    private var savedFilter: Int = NotificationManager.INTERRUPTION_FILTER_ALL

    constructor(context: Context) : this(AndroidDndPolicyBackend(context.applicationContext))

    fun sync(shareActive: Boolean, dndEnabled: Boolean) {
        if (shareActive && dndEnabled) {
            if (!applied && backend.isGranted()) {
                val current = backend.currentFilter()
                if (current == NotificationManager.INTERRUPTION_FILTER_ALL) {
                    if (backend.setFilter(NotificationManager.INTERRUPTION_FILTER_PRIORITY)) {
                        savedFilter = current
                        applied = true
                    }
                }
            }
        } else {
            restoreIfNeeded()
        }
    }

    fun restoreIfNeeded() {
        if (!applied) return
        val filterToRestore = savedFilter
        applied = false
        savedFilter = NotificationManager.INTERRUPTION_FILTER_ALL
        if (backend.isGranted()) {
            backend.setFilter(filterToRestore)
        }
    }

    private class AndroidDndPolicyBackend(
        private val appContext: Context,
    ) : DndPolicyBackend {
        private val manager: NotificationManager? =
            appContext.getSystemService(Context.NOTIFICATION_SERVICE) as? NotificationManager

        override fun isGranted(): Boolean = isPolicyAccessGranted(appContext)

        override fun currentFilter(): Int {
            val mgr = manager ?: return NotificationManager.INTERRUPTION_FILTER_UNKNOWN
            return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
                runCatching { mgr.currentInterruptionFilter }
                    .getOrDefault(NotificationManager.INTERRUPTION_FILTER_UNKNOWN)
            } else {
                NotificationManager.INTERRUPTION_FILTER_UNKNOWN
            }
        }

        override fun setFilter(filter: Int): Boolean {
            val mgr = manager ?: return false
            return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
                runCatching {
                    mgr.setInterruptionFilter(filter)
                    true
                }.getOrDefault(false)
            } else {
                false
            }
        }
    }

    companion object {
        fun isPolicyAccessGranted(context: Context): Boolean {
            if (Build.VERSION.SDK_INT < Build.VERSION_CODES.M) return false
            val mgr = context.applicationContext.getSystemService(Context.NOTIFICATION_SERVICE) as? NotificationManager
                ?: return false
            return runCatching { mgr.isNotificationPolicyAccessGranted }.getOrDefault(false)
        }

        fun createPolicyAccessIntent(): Intent =
            Intent(Settings.ACTION_NOTIFICATION_POLICY_ACCESS_SETTINGS).apply {
                addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            }
    }
}
