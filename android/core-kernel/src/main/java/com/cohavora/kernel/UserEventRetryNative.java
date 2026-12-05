package com.cohavora.kernel;

public final class UserEventRetryNative {
    static {
        CohavoraKernelBridge.nativeAbiTag();
    }

    private UserEventRetryNative() {}

    public static native long delayMs(long initialMs, long maximumMs, int attempt, int jitterPermille);
}
