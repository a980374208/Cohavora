// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.annotation

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.provider.Settings

/**
 * Cross-app screen-sharing overlay annotation contract (SYSTEM_ALERT_WINDOW).
 * When the user switches to a third-party app during screen sharing:
 * 1. Attaches a transparent annotation canvas layer via WindowManager TYPE_APPLICATION_OVERLAY;
 * 2. In annotation mode, intercepts touch events to draw normalized vector strokes and syncs them via the KernelV1 data channel;
 * 3. In passthrough mode, dynamically adds FLAG_NOT_TOUCHABLE | FLAG_NOT_FOCUSABLE so only the floating annotation orb remains clickable.
 */
object OverlayAnnotationContract {
    fun canDrawOverlays(context: Context): Boolean = Settings.canDrawOverlays(context)

    fun createOverlayPermissionIntent(context: Context): Intent =
        Intent(
            Settings.ACTION_MANAGE_OVERLAY_PERMISSION,
            Uri.parse("package:${context.packageName}")
        ).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
}
