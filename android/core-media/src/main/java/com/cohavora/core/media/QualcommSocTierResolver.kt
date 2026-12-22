// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.os.Build

/** Maps Qualcomm Snapdragon SoCs to the matching QNN HTP skel/stub tier. */
object QualcommSocTierResolver {
    enum class HtpArchTier(val flavorName: String?) {
        V79("v79"),
        V75("v75"),
        V73("v73"),
        V69("v69"),
        V68("v68"),
        UNSUPPORTED(null),
    }

    fun resolveCurrentTier(): HtpArchTier {
        val manufacturer = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            Build.SOC_MANUFACTURER.orEmpty()
        } else {
            Build.HARDWARE.orEmpty()
        }
        val model = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            Build.SOC_MODEL.orEmpty()
        } else {
            Build.BOARD.orEmpty()
        }
        return resolve(manufacturer, model)
    }

    fun resolve(manufacturer: String, socModel: String): HtpArchTier {
        val m = manufacturer.trim().uppercase()
        val s = socModel.trim().uppercase()
        if (!m.contains("QUALCOMM") && !m.contains("QTI") && !s.startsWith("SM") && !s.startsWith("QCM")) {
            return HtpArchTier.UNSUPPORTED
        }
        return when {
            s.startsWith("SM8750") || s.startsWith("SM8735") -> HtpArchTier.V79
            s.startsWith("SM8650") || s.startsWith("SM8635") || s.startsWith("SM7675") -> HtpArchTier.V75
            s.startsWith("SM8550") || s.startsWith("SM7550") || s.startsWith("SM7475") -> HtpArchTier.V73
            s.startsWith("SM8450") || s.startsWith("SM8475") || s.startsWith("SM7450") -> HtpArchTier.V69
            s.startsWith("SM8350") || s.startsWith("SM7325") || s.startsWith("SM7350") -> HtpArchTier.V68
            else -> HtpArchTier.UNSUPPORTED
        }
    }
}
