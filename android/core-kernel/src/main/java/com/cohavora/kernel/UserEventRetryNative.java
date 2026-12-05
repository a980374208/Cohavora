// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

public final class UserEventRetryNative {
    static {
        CohavoraKernelBridge.nativeAbiTag();
    }

    private UserEventRetryNative() {}

    public static native long delayMs(long initialMs, long maximumMs, int attempt, int jitterPermille);
}
