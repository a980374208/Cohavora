// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

/**
 * Pure C++ MeetingCatalogCoordinator JNI bridge backed by cohavora_business_core.
 */
public final class MeetingCatalogNative {
    static {
        CohavoraKernelBridge.nativeAbiTag();
    }

    private MeetingCatalogNative() {}

    public static native long nativeCreate();
    public static native void nativeDestroy(long handle);
    public static native void nativeResetForAuthGeneration(long handle, long authGen);

    public static native long[] nativeBeginUpcomingRefresh(long handle, long authGen);
    public static native long[] nativeCompleteUpcomingRefresh(long handle, long authGen, long listGen, boolean ok);

    public static native long[] nativeBeginHistoryRefresh(long handle, long authGen);
    public static native long[] nativeCompleteHistoryRefresh(long handle, long authGen, long listGen, boolean ok);

    public static native long[] nativeBeginDetailRefresh(long handle, long authGen, String meetingId);
    public static native long[] nativeCompleteDetailRefresh(long handle, long authGen, String meetingId, long detailGen, boolean ok);

    public static native long[] nativeBeginWriteOperation(long handle, long authGen);
    public static native long[] nativeCompleteWriteOperation(
        long handle,
        long authGen,
        long writeId,
        boolean ok,
        boolean alsoRefreshHistory);

    public static native boolean nativeSetActiveMeeting(
        long handle,
        long authGen,
        String meetingId,
        String meetingCode);

    public static native boolean nativeMatchesActiveMeeting(
        String sessionActiveId,
        String sessionActiveCode,
        String engineActiveId,
        String engineActiveCode,
        String candidateId,
        String candidateCode);
}
