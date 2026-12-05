// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

/**
 * Pure C++ PresenceWatchCoordinator JNI bridge backed by cohavora_business_core.
 */
public final class PresenceWatchNative {
    static {
        CohavoraKernelBridge.nativeAbiTag();
    }

    public static final int SOURCE_PAGE = 0;
    public static final int SOURCE_PICKER = 1;

    private PresenceWatchNative() {}

    public static native long nativeCreate();
    public static native void nativeDestroy(long handle);
    public static native void nativeReset(long handle, long authGen);

    public static native Object[] nativeSetFixedIds(
        long handle,
        long authGen,
        String[] ids,
        boolean streamConnected);

    public static native long nativeSetViewportIds(
        long handle,
        long authGen,
        int source,
        String[] ids,
        long nowMs);

    public static native long nativeClearViewportSource(
        long handle,
        long authGen,
        int source,
        long nowMs);

    public static native Object[] nativeFlushIfDue(
        long handle,
        long authGen,
        long nowMs,
        boolean streamConnected,
        boolean force);

    public static native Object[] nativeOnStreamConnected(long handle, long authGen);
    public static native void nativeOnStreamDisconnected(long handle, long authGen);
}
