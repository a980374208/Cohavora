// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.auth

import android.app.Activity
import android.content.Context
import android.content.ContextWrapper
import android.content.pm.PackageManager
import android.hardware.biometrics.BiometricManager
import android.hardware.biometrics.BiometricPrompt
import android.os.Build
import android.os.CancellationSignal
import java.util.concurrent.atomic.AtomicBoolean
import javax.crypto.Cipher

enum class BiometricAvailability {
    Ready,
    NotEnrolled,
    Unavailable
}

enum class BiometricStrength {
    STRONG_CRYPTO,
    WEAK_GATE,
    NONE
}

/**
 * Android Framework biometric hardware availability probe and OS BiometricPrompt executor:
 * - Supports Android 9 (API 28) through Android 15 (API 35) without requiring external biometric dependencies;
 * - Never triggers success unless the OS BiometricPrompt delivers AuthenticationCallback.onAuthenticationSucceeded.
 */
object AndroidBiometricAuth {

    fun checkAvailability(context: Context): BiometricAvailability {
        val appCtx = context.applicationContext
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            val bm = appCtx.getSystemService(BiometricManager::class.java) ?: return BiometricAvailability.Unavailable
            return when (
                bm.canAuthenticate(
                    BiometricManager.Authenticators.BIOMETRIC_STRONG or
                        BiometricManager.Authenticators.BIOMETRIC_WEAK
                )
            ) {
                BiometricManager.BIOMETRIC_SUCCESS -> BiometricAvailability.Ready
                BiometricManager.BIOMETRIC_ERROR_NONE_ENROLLED -> BiometricAvailability.NotEnrolled
                else -> BiometricAvailability.Unavailable
            }
        }
        if (Build.VERSION.SDK_INT == Build.VERSION_CODES.Q) {
            val bm = appCtx.getSystemService(BiometricManager::class.java) ?: return BiometricAvailability.Unavailable
            @Suppress("DEPRECATION")
            return when (bm.canAuthenticate()) {
                BiometricManager.BIOMETRIC_SUCCESS -> BiometricAvailability.Ready
                BiometricManager.BIOMETRIC_ERROR_NONE_ENROLLED -> BiometricAvailability.NotEnrolled
                else -> BiometricAvailability.Unavailable
            }
        }
        if (Build.VERSION.SDK_INT == Build.VERSION_CODES.P) {
            val pm = appCtx.packageManager
            val hasFpFeature = pm.hasSystemFeature(PackageManager.FEATURE_FINGERPRINT)
            if (!hasFpFeature) {
                return BiometricAvailability.Unavailable
            }
            @Suppress("DEPRECATION")
            val fm = appCtx.getSystemService(android.hardware.fingerprint.FingerprintManager::class.java)
                ?: return BiometricAvailability.Unavailable
            @Suppress("DEPRECATION")
            if (!fm.isHardwareDetected) {
                return BiometricAvailability.Unavailable
            }
            @Suppress("DEPRECATION")
            return if (fm.hasEnrolledFingerprints()) {
                BiometricAvailability.Ready
            } else {
                BiometricAvailability.NotEnrolled
            }
        }
        return BiometricAvailability.Unavailable
    }

    fun checkStrength(context: Context): BiometricStrength {
        val appCtx = context.applicationContext
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            val bm = appCtx.getSystemService(BiometricManager::class.java) ?: return BiometricStrength.NONE
            if (bm.canAuthenticate(BiometricManager.Authenticators.BIOMETRIC_STRONG) ==
                BiometricManager.BIOMETRIC_SUCCESS
            ) {
                return BiometricStrength.STRONG_CRYPTO
            }
            if (bm.canAuthenticate(
                    BiometricManager.Authenticators.BIOMETRIC_STRONG or
                        BiometricManager.Authenticators.BIOMETRIC_WEAK
                ) == BiometricManager.BIOMETRIC_SUCCESS
            ) {
                return BiometricStrength.WEAK_GATE
            }
            return BiometricStrength.NONE
        }
        if (Build.VERSION.SDK_INT == Build.VERSION_CODES.Q) {
            val bm = appCtx.getSystemService(BiometricManager::class.java) ?: return BiometricStrength.NONE
            @Suppress("DEPRECATION")
            if (bm.canAuthenticate() != BiometricManager.BIOMETRIC_SUCCESS) {
                return BiometricStrength.NONE
            }
            val hasFp = appCtx.packageManager.hasSystemFeature(PackageManager.FEATURE_FINGERPRINT)
            return if (hasFp) BiometricStrength.STRONG_CRYPTO else BiometricStrength.WEAK_GATE
        }
        if (Build.VERSION.SDK_INT == Build.VERSION_CODES.P) {
            return if (checkAvailability(appCtx) == BiometricAvailability.Ready) {
                BiometricStrength.STRONG_CRYPTO
            } else {
                BiometricStrength.NONE
            }
        }
        return BiometricStrength.NONE
    }

    fun authenticate(
        activity: Activity,
        title: String,
        subtitle: String,
        negativeButtonText: String,
        notEnrolledMessage: String,
        unavailableMessage: String,
        fallbackErrorMessage: String,
        onSuccess: () -> Unit,
        onCanceled: () -> Unit,
        onError: (String) -> Unit
    ): CancellationSignal? = authenticateInternal(
        activity = activity,
        cryptoCipher = null,
        title = title,
        subtitle = subtitle,
        negativeButtonText = negativeButtonText,
        notEnrolledMessage = notEnrolledMessage,
        unavailableMessage = unavailableMessage,
        fallbackErrorMessage = fallbackErrorMessage,
        onSuccess = { _ -> onSuccess() },
        onCanceled = onCanceled,
        onError = onError
    )

    fun authenticateWithCrypto(
        activity: Activity,
        cipher: Cipher,
        title: String,
        subtitle: String,
        negativeButtonText: String,
        notEnrolledMessage: String,
        unavailableMessage: String,
        fallbackErrorMessage: String,
        onSuccess: (Cipher?) -> Unit,
        onCanceled: () -> Unit,
        onError: (String) -> Unit
    ): CancellationSignal? = authenticateInternal(
        activity = activity,
        cryptoCipher = cipher,
        title = title,
        subtitle = subtitle,
        negativeButtonText = negativeButtonText,
        notEnrolledMessage = notEnrolledMessage,
        unavailableMessage = unavailableMessage,
        fallbackErrorMessage = fallbackErrorMessage,
        onSuccess = onSuccess,
        onCanceled = onCanceled,
        onError = onError
    )

    private fun authenticateInternal(
        activity: Activity,
        cryptoCipher: Cipher?,
        title: String,
        subtitle: String,
        negativeButtonText: String,
        notEnrolledMessage: String,
        unavailableMessage: String,
        fallbackErrorMessage: String,
        onSuccess: (Cipher?) -> Unit,
        onCanceled: () -> Unit,
        onError: (String) -> Unit
    ): CancellationSignal? {
        when (checkAvailability(activity)) {
            BiometricAvailability.NotEnrolled -> {
                onError(notEnrolledMessage)
                return null
            }
            BiometricAvailability.Unavailable -> {
                onError(unavailableMessage)
                return null
            }
            BiometricAvailability.Ready -> Unit
        }
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.P) {
            onError(unavailableMessage)
            return null
        }
        if (cryptoCipher != null && checkStrength(activity) != BiometricStrength.STRONG_CRYPTO) {
            onError(unavailableMessage)
            return null
        }

        val cancelSignal = CancellationSignal()
        val finished = AtomicBoolean(false)
        fun finishOnce(block: () -> Unit) {
            if (finished.compareAndSet(false, true)) {
                block()
            }
        }

        return try {
            val executor = activity.mainExecutor
            val builder = BiometricPrompt.Builder(activity)
                .setTitle(title)
                .setSubtitle(subtitle)
                .setNegativeButton(negativeButtonText, executor) { _, _ ->
                    finishOnce(onCanceled)
                }
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                builder.setConfirmationRequired(true)
            }
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                val allowed = if (cryptoCipher != null) {
                    BiometricManager.Authenticators.BIOMETRIC_STRONG
                } else {
                    BiometricManager.Authenticators.BIOMETRIC_STRONG or
                        BiometricManager.Authenticators.BIOMETRIC_WEAK
                }
                builder.setAllowedAuthenticators(allowed)
            }
            val callback = object : BiometricPrompt.AuthenticationCallback() {
                override fun onAuthenticationSucceeded(result: BiometricPrompt.AuthenticationResult?) {
                    val authedCipher = result?.cryptoObject?.cipher ?: cryptoCipher
                    finishOnce { onSuccess(authedCipher) }
                }

                override fun onAuthenticationError(errorCode: Int, errString: CharSequence?) {
                    val canceledByUser = errorCode == BiometricPrompt.BIOMETRIC_ERROR_CANCELED ||
                        errorCode == BiometricPrompt.BIOMETRIC_ERROR_USER_CANCELED
                    if (canceledByUser) {
                        finishOnce(onCanceled)
                    } else {
                        val msg = errString?.toString()?.trim().orEmpty().ifBlank { fallbackErrorMessage }
                        finishOnce { onError(msg) }
                    }
                }
            }
            val prompt = builder.build()
            if (cryptoCipher != null) {
                prompt.authenticate(BiometricPrompt.CryptoObject(cryptoCipher), cancelSignal, executor, callback)
            } else {
                prompt.authenticate(cancelSignal, executor, callback)
            }
            cancelSignal
        } catch (_t: Throwable) {
            finishOnce { onError(fallbackErrorMessage) }
            null
        }
    }
}

internal tailrec fun Context.findActivity(): Activity? = when (this) {
    is Activity -> this
    is ContextWrapper -> baseContext.findActivity()
    else -> null
}
