// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

/**
 * Pure C++ MeetingSessionLifecycle JNI bridge backed by cohavora_business_core.
 * Each native transition returns a packed 10-element long array to avoid per-call
 * Java object allocation or GlobalRef retention.
 */
public final class SessionLifecycleNative {
    public static native int observeOsNetworkPath(int previous, int current, boolean differentPath);
    static {
        CohavoraKernelBridge.nativeAbiTag();
    }

    private SessionLifecycleNative() {}

    public static native long nativeCreate();
    public static native void nativeDestroy(long handle);
    public static native void nativeReset(long handle);
    public static native long[] nativeSnapshot(long handle);

    public static native long[] nativeBeginSession(
        long handle,
        long sessionGeneration,
        int startupMode,
        int reconnectPolicy,
        boolean encryptionRequired,
        int audioRequirement,
        int videoRequirement);

    public static native long[] nativeOnConnectFailed(long handle, long sessionGeneration);
    public static native long[] nativeOnRoomConnected(long handle, long sessionGeneration, long nativeRoomGeneration);
    public static native long[] nativeOnBatchMediaPublished(long handle, long sessionGeneration);
    public static native long[] nativeOnBatchMediaFailed(long handle, long sessionGeneration);
    public static native long[] nativeOnTrackStartupResult(
        long handle,
        long sessionGeneration,
        int trackKind,
        int trackResult,
        boolean fatalEncryptionError);
    public static native long[] nativeOnReconnecting(long handle, long sessionGeneration);
    public static native long[] nativeOnReconnected(long handle, long sessionGeneration, long nativeRoomGeneration);
    public static native long[] nativeOnCancelOrLeave(long handle, long sessionGeneration);
    public static native long[] nativeOnDisconnected(long handle, long sessionGeneration);
    public static native long[] nativeCompleteTeardown(long handle, long sessionGeneration);
}
