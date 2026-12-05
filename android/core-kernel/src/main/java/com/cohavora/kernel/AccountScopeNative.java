// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

public final class AccountScopeNative {
    public static final int SAVED_SESSION_INVALID = 0;
    public static final int SAVED_SESSION_MANUAL_ONLY = 1;
    public static final int SAVED_SESSION_RESTORE = 2;

    static {
        CohavoraKernelBridge.nativeAbiTag();
    }

    private AccountScopeNative() {}

    public static native String derive(byte[] endpoint, byte[] account);

    public static native int evaluateSavedSession(
            boolean bindingMatches, boolean hasToken, boolean automatic, boolean autoLoginAllowed);
}
