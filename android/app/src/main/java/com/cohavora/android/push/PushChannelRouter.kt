// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android.push

import android.annotation.SuppressLint
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build

data class DeviceRomSignals(
    val manufacturer: String,
    val brand: String,
    val miuiVersion: String = "",
    val hyperOsVersion: String = "",
    val gmsAvailable: Boolean = false
) {
    private val normManufacturer = manufacturer.trim().lowercase()
    private val normBrand = brand.trim().lowercase()

    val isXiaomiFamily: Boolean
        get() = normManufacturer in XIAOMI_BRANDS ||
            normBrand in XIAOMI_BRANDS ||
            miuiVersion.isNotBlank() ||
            hyperOsVersion.isNotBlank()

    val isHonorFamily: Boolean
        get() = normManufacturer == "honor" || normBrand == "honor"

    val isHuaweiFamily: Boolean
        get() = normManufacturer in HUAWEI_BRANDS || normBrand in HUAWEI_BRANDS

    val isOppoFamily: Boolean
        get() = normManufacturer in OPPO_BRANDS || normBrand in OPPO_BRANDS

    val isVivoFamily: Boolean
        get() = normManufacturer in VIVO_BRANDS || normBrand in VIVO_BRANDS

    private companion object {
        val XIAOMI_BRANDS = setOf("xiaomi", "redmi", "poco", "blackshark")
        val HUAWEI_BRANDS = setOf("huawei")
        val OPPO_BRANDS = setOf("oppo", "realme", "oneplus")
        val VIVO_BRANDS = setOf("vivo", "iqoo")
    }
}

object PushChannelRouter {

    fun detectRomSignals(context: Context): DeviceRomSignals {
        val appContext = context.applicationContext
        val miuiVer = readSystemProperty("ro.miui.ui.version.name")
        val hyperOsVer = readSystemProperty("ro.mi.os.version.name")
        val hasGms = isPackageInstalled(appContext.packageManager, "com.google.android.gms")
        return DeviceRomSignals(
            manufacturer = Build.MANUFACTURER.orEmpty(),
            brand = Build.BRAND.orEmpty(),
            miuiVersion = miuiVer,
            hyperOsVersion = hyperOsVer,
            gmsAvailable = hasGms
        )
    }

    /**
     * Selects the primary push transport matching ROM rules without falling back across incompatible vendor channels.
     */
    fun selectTransport(
        rom: DeviceRomSignals,
        available: Set<PushProviderId>
    ): PushProviderId? {
        val candidates = ArrayList<PushProviderId>(2)
        when {
            rom.isXiaomiFamily -> candidates += PushProviderId.MIPUSH
            rom.isHonorFamily -> candidates += PushProviderId.HONOR
            rom.isHuaweiFamily -> candidates += PushProviderId.HMS
            rom.isOppoFamily -> candidates += PushProviderId.OPPO
            rom.isVivoFamily -> candidates += PushProviderId.VIVO
        }
        if (rom.gmsAvailable) {
            candidates += PushProviderId.FCM
        }
        return candidates.firstOrNull { it in available }
    }

    @SuppressLint("PrivateApi")
    private fun readSystemProperty(key: String): String = runCatching {
        val spClass = Class.forName("android.os.SystemProperties")
        val getMethod = spClass.getMethod("get", String::class.java, String::class.java)
        (getMethod.invoke(null, key, "") as? String).orEmpty().trim()
    }.getOrDefault("")

    @Suppress("DEPRECATION")
    private fun isPackageInstalled(pm: PackageManager, pkg: String): Boolean = runCatching {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            pm.getPackageInfo(pkg, PackageManager.PackageInfoFlags.of(0L))
        } else {
            pm.getPackageInfo(pkg, 0)
        }
        true
    }.getOrDefault(false)
}
