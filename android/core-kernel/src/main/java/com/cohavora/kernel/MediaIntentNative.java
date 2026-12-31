// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

/**
 * Pure C++ MeetingMediaIntentController JNI bridge backed by cohavora_business_core.
 * Existing methods retain the 11-long layout. V2 appends version, mic/camera
 * preparation states and each track's requested/applied revision pair.
 */
public final class MediaIntentNative {
    static {
        CohavoraKernelBridge.nativeAbiTag();
    }

    private MediaIntentNative() {}

    public static native long nativeCreate();
    public static native void nativeDestroy(long handle);
    public static native void nativeReset(long handle);
    public static native long[] nativeSnapshot(long handle);
    public static native long[] nativeSnapshotV2(long handle);
    public static native long[] nativeMarkPrepState(
        long handle, long sessionGeneration, boolean isVideo, int state);
    public static native long[] nativeOnMuteApplied(
        long handle, long sessionGeneration, boolean isVideo, long revision);
    public static native String nativeSelectedCameraId(long handle);
    public static native String nativePreferredCameraId(long handle);

    public static native long[] nativeBeginSession(
        long handle,
        long sessionGeneration,
        int reconnectPolicy,
        boolean initialMicDesired,
        boolean initialCamDesired,
        String preferredCameraId);

    public static native long[] nativeSetUserMicDesired(
        long handle,
        long sessionGeneration,
        boolean desired);

    public static native long[] nativeSetUserCamDesired(
        long handle,
        long sessionGeneration,
        boolean desired,
        boolean hasPreferredCamera,
        String preferredCameraId);

    public static native long[] nativeOnPermissionDenied(
        long handle,
        long sessionGeneration,
        boolean isVideo);

    public static native long[] nativeOnSystemInterrupt(
        long handle,
        long sessionGeneration,
        int reasons,
        boolean pauseShareOnInterrupt);

    public static native long[] nativeOnSystemResume(
        long handle,
        long sessionGeneration,
        int reasons);

    public static native long[] nativeOnCameraDevicesChanged(
        long handle,
        long sessionGeneration,
        String[] availableCameraIds,
        String activeCameraId);

    public static native long[] nativeOnShareStarted(
        long handle,
        long sessionGeneration,
        int initialQualityCode);

    public static native long[] nativeOnShareStopped(
        long handle,
        long sessionGeneration);

    public static native long[] nativeSetUserSharePaused(
        long handle,
        long sessionGeneration,
        boolean paused);

    public static native long[] nativeRequestShareQuality(
        long handle,
        long sessionGeneration,
        int qualityCode);

    public static native long[] nativeOnShareQualityResult(
        long handle,
        long sessionGeneration,
        long revision,
        int appliedQualityCode,
        int status);

    public static native long[] nativeOnReconnectStarted(
        long handle,
        long sessionGeneration);

    public static native long[] nativeOnReconnected(
        long handle,
        long sessionGeneration);

    public static native long[] nativeEndSession(
        long handle,
        long sessionGeneration);
}
