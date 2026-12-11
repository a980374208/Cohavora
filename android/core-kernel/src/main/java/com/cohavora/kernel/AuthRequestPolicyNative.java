// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

public final class AuthRequestPolicyNative {
    static { CohavoraKernelBridge.nativeAbiTag(); }
    private AuthRequestPolicyNative() {}

    public static native int classifyCredentialRejection(int businessCode);
    public static native boolean canRetryWithoutResponse(String path);
    public static native int classifyRejectionV2(int httpStatus, int businessCode, String reason);
    public static native boolean canReplayAfterRefresh(String path);
    public static native long nextProactiveRefreshDelayMs(
        long clientNowMs,
        long serverClockOffsetMs,
        long accessIssuedAtMs,
        long accessExpiresAtMs,
        int jitterPermille);
    public static final int BIO_LOGIN_PASSWORD_ONLY = 0;
    public static final int BIO_LOGIN_RESUME_UNPROTECTED = 1;
    public static final int BIO_LOGIN_BIOMETRIC_LOCKED = 2;

    public static final int BIO_LOGOUT_DIRECT_REVOKE = 0;
    public static final int BIO_LOGOUT_TWO_OPTION_SHEET = 1;

    public static final int BIO_CHOICE_LOCK_KEEP_BIOMETRIC = 0;
    public static final int BIO_CHOICE_WIPE_AND_REVOKE = 1;

    public static final class BiometricPolicyDecision {
        public final int loginMode;
        public final int logoutMode;
        public final boolean shouldAutoPromptBiometric;
        public final boolean shouldInvalidateBiometricBinding;
        public final boolean shouldShowEnrollPrompt;
        public final boolean showPasswordFormAndBiometricCardOnly;
        public final boolean shouldHideUnprotectedResume;

        public BiometricPolicyDecision(
                int loginMode,
                int logoutMode,
                boolean shouldAutoPromptBiometric,
                boolean shouldInvalidateBiometricBinding,
                boolean shouldShowEnrollPrompt,
                boolean showPasswordFormAndBiometricCardOnly,
                boolean shouldHideUnprotectedResume) {
            this.loginMode = loginMode;
            this.logoutMode = logoutMode;
            this.shouldAutoPromptBiometric = shouldAutoPromptBiometric;
            this.shouldInvalidateBiometricBinding = shouldInvalidateBiometricBinding;
            this.shouldShowEnrollPrompt = shouldShowEnrollPrompt;
            this.showPasswordFormAndBiometricCardOnly = showPasswordFormAndBiometricCardOnly;
            this.shouldHideUnprotectedResume = shouldHideUnprotectedResume;
        }
    }

    public static final class BiometricLogoutEffect {
        public final boolean shouldRevokeServerToken;
        public final boolean shouldClearSavedCredentials;
        public final boolean shouldClearBiometricBinding;
        public final boolean shouldSetLockedByUser;
        public final boolean shouldStopEventStream;
        public final boolean shouldUnbindPushToken;

        public BiometricLogoutEffect(
                boolean shouldRevokeServerToken,
                boolean shouldClearSavedCredentials,
                boolean shouldClearBiometricBinding,
                boolean shouldSetLockedByUser,
                boolean shouldStopEventStream,
                boolean shouldUnbindPushToken) {
            this.shouldRevokeServerToken = shouldRevokeServerToken;
            this.shouldClearSavedCredentials = shouldClearSavedCredentials;
            this.shouldClearBiometricBinding = shouldClearBiometricBinding;
            this.shouldSetLockedByUser = shouldSetLockedByUser;
            this.shouldStopEventStream = shouldStopEventStream;
            this.shouldUnbindPushToken = shouldUnbindPushToken;
        }
    }

    public static native int decideRecoveryAction(
        int rejectionV2,
        boolean refreshTransportFailed,
        boolean hasRefreshToken);

    public static native int[] evaluateBiometricPolicy(
        boolean hasSavedToken,
        boolean biometricProtected,
        boolean deviceBiometricReady,
        boolean lockedByUser,
        boolean exitedFromError,
        boolean rememberAccount,
        boolean enrollPromptDismissed,
        boolean isGuest,
        boolean isColdStart,
        boolean biometricPromptActive);

    public static native int[] onBiometricLogoutChoice(
        boolean biometricProtected,
        int choice);

    public static native int[] onBiometricServerRejection(
        int rejectionV2);

    public static BiometricPolicyDecision evaluateBiometric(
            boolean hasSavedToken,
            boolean biometricProtected,
            boolean deviceBiometricReady,
            boolean lockedByUser,
            boolean exitedFromError,
            boolean rememberAccount,
            boolean enrollPromptDismissed,
            boolean isGuest,
            boolean isColdStart,
            boolean biometricPromptActive) {
        final int[] raw = evaluateBiometricPolicy(
                hasSavedToken,
                biometricProtected,
                deviceBiometricReady,
                lockedByUser,
                exitedFromError,
                rememberAccount,
                enrollPromptDismissed,
                isGuest,
                isColdStart,
                biometricPromptActive);
        if (raw == null || raw.length < 7) {
            throw new IllegalStateException("cohavora_biometric_policy_evaluate returned invalid result");
        }
        return new BiometricPolicyDecision(
                raw[0],
                raw[1],
                raw[2] != 0,
                raw[3] != 0,
                raw[4] != 0,
                raw[5] != 0,
                raw[6] != 0);
    }

    public static BiometricLogoutEffect resolveLogoutChoice(
            boolean biometricProtected,
            int choice) {
        final int[] raw = onBiometricLogoutChoice(biometricProtected, choice);
        if (raw == null || raw.length < 6) {
            throw new IllegalStateException("cohavora_biometric_policy_on_logout_choice returned invalid result");
        }
        return new BiometricLogoutEffect(
                raw[0] != 0,
                raw[1] != 0,
                raw[2] != 0,
                raw[3] != 0,
                raw[4] != 0,
                raw[5] != 0);
    }

    public static BiometricLogoutEffect resolveServerRejection(int rejectionV2) {
        final int[] raw = onBiometricServerRejection(rejectionV2);
        if (raw == null || raw.length < 6) {
            throw new IllegalStateException("cohavora_biometric_policy_on_server_rejection returned invalid result");
        }
        return new BiometricLogoutEffect(
                raw[0] != 0,
                raw[1] != 0,
                raw[2] != 0,
                raw[3] != 0,
                raw[4] != 0,
                raw[5] != 0);
    }
}
