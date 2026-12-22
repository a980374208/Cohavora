// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import java.io.File
import java.security.MessageDigest

/**
 * Resolves read-only nativeLibraryDir paths from the host (including Play DFM splits)
 * and verified same-signer companion plugin APKs.
 * Never returns writable paths under filesDir/cacheDir to satisfy Android targetSdk 35 W^X.
 */
object NativePluginLocator {
    const val SUFFIX_AI_LITERT = ".plugin.ai.litert"
    const val SUFFIX_AI_QNN = ".plugin.ai.qnn"
    const val SUFFIX_ASR = ".plugin.asr"

    fun pluginPackageName(context: Context, suffix: String): String {
        val pkg = context.packageName
        return if (pkg.endsWith(".local")) {
            pkg.removeSuffix(".local") + suffix + ".local"
        } else {
            pkg + suffix
        }
    }

    fun isPluginInstalled(context: Context, suffix: String): Boolean =
        resolveVerifiedPluginNativeDir(context, pluginPackageName(context, suffix)) != null

    fun resolveInferenceRuntimeDirs(context: Context): String {
        val dirs = LinkedHashSet<String>()
        appendIfReadableDir(dirs, context.applicationInfo?.nativeLibraryDir)
        resolveVerifiedPluginNativeDir(context, pluginPackageName(context, SUFFIX_AI_QNN))
            ?.let { appendIfReadableDir(dirs, it) }
        resolveVerifiedPluginNativeDir(context, pluginPackageName(context, SUFFIX_AI_LITERT))
            ?.let { appendIfReadableDir(dirs, it) }
        return dirs.joinToString(":")
    }

    fun resolveAsrRuntimeDirs(context: Context): String {
        val dirs = LinkedHashSet<String>()
        appendIfReadableDir(dirs, context.applicationInfo?.nativeLibraryDir)
        resolveVerifiedPluginNativeDir(context, pluginPackageName(context, SUFFIX_ASR))
            ?.let { appendIfReadableDir(dirs, it) }
        return dirs.joinToString(":")
    }

    private fun appendIfReadableDir(target: MutableSet<String>, path: String?) {
        val p = path?.trim().orEmpty()
        if (p.isEmpty()) return
        val dir = File(p)
        if (dir.isAbsolute && dir.isDirectory) {
            target.add(dir.absolutePath)
        }
    }

    private fun resolveVerifiedPluginNativeDir(context: Context, pluginPkg: String): String? {
        val pm = context.packageManager ?: return null
        val hostDigests = signerSha256Set(pm, context.packageName)
        if (hostDigests.isEmpty()) return null
        val pluginDigests = signerSha256Set(pm, pluginPkg)
        if (pluginDigests.isEmpty() || pluginDigests != hostDigests) return null
        val appInfo = runCatching {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                pm.getApplicationInfo(pluginPkg, PackageManager.ApplicationInfoFlags.of(0))
            } else {
                @Suppress("DEPRECATION")
                pm.getApplicationInfo(pluginPkg, 0)
            }
        }.getOrNull() ?: return null
        val dir = appInfo.nativeLibraryDir ?: return null
        return dir.takeIf { File(it).isAbsolute && File(it).isDirectory }
    }

    private fun signerSha256Set(pm: PackageManager, pkg: String): Set<String> {
        val info = runCatching {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
                pm.getPackageInfo(pkg, PackageManager.GET_SIGNING_CERTIFICATES)
            } else {
                @Suppress("DEPRECATION")
                pm.getPackageInfo(pkg, PackageManager.GET_SIGNATURES)
            }
        }.getOrNull() ?: return emptySet()

        val sigs = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            val signingInfo = info.signingInfo ?: return emptySet()
            if (signingInfo.hasMultipleSigners()) {
                signingInfo.apkContentsSigners
            } else {
                signingInfo.signingCertificateHistory
            }
        } else {
            @Suppress("DEPRECATION")
            info.signatures
        } ?: return emptySet()

        val out = HashSet<String>()
        for (sig in sigs) {
            val digest = MessageDigest.getInstance("SHA-256").digest(sig.toByteArray())
            out.add(digest.joinToString("") { "%02x".format(it) })
        }
        return out
    }
}
