// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.kernel

import com.cohavora.kernel.CohavoraKernelBridge
import com.cohavora.kernel.KernelV1

data class KernelDiagnosticSnapshot(
    val loaded: Boolean,
    val abiTag: String,
    val e2eeAvailable: Boolean,
    val encoderPreference: String,
    val summary: String,
)

/**
 * Safe kernel probe wrapper. Degrades gracefully without crashing in pure-JVM unit tests or non-arm64 preview environments.
 */
object KernelInfoProvider {
    fun probe(): KernelDiagnosticSnapshot {
        return try {
            val tag = CohavoraKernelBridge.nativeAbiTag()
            val e2ee = KernelV1.hasE2ee()
            val encoder = runCatching { KernelV1.getEncoder() }
                .onFailure { if (it is Error) throw it }
                .getOrNull()
                .orEmpty()
                .ifBlank { "auto" }
            KernelDiagnosticSnapshot(
                loaded = true,
                abiTag = tag,
                e2eeAvailable = e2ee,
                encoderPreference = encoder,
                summary = "Kernel ABI $tag · E2EE=${if (e2ee) "Ready" else "Off"} · Encoder=$encoder"
            )
        } catch (_: LinkageError) {
            KernelDiagnosticSnapshot(
                loaded = false,
                abiTag = "unavailable",
                e2eeAvailable = false,
                encoderPreference = "MediaCodec H.264",
                summary = "Native JNI unavailable (preview or non-arm64)"
            )
        } catch (err: Throwable) {
            val safeReason = err.javaClass.simpleName.ifBlank { "Throwable" }
            KernelDiagnosticSnapshot(
                loaded = false,
                abiTag = "error",
                e2eeAvailable = false,
                encoderPreference = "probe_error",
                summary = "Kernel probe failed ($safeReason)"
            )
        }
    }
}
