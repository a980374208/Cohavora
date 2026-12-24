// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

/** Fail-fast JNI bridge for the shared C++ offline ASR engine (cohavora_business_c). */
public final class OfflineAsrNative {
    static { CohavoraKernelBridge.nativeAbiTag(); }
    private OfflineAsrNative() {}

    public interface CaptionListener {
        void onCaption(
            String speaker,
            String track,
            String segmentId,
            String text,
            String language,
            boolean isFinal);
    }

    public static native void nativeSetRuntimeSearchDir(String dir);
    public static native boolean nativeIsBackendAvailable();
    public static native boolean nativeIsSherpaAvailable();
    public static native long nativeCreate(
        String modelPath,
        String language,
        long partialThrottleMs,
        CaptionListener listener);
    public static native boolean nativeWaitUntilReady(long handle);
    public static native boolean nativeOfferPcm(
        long handle,
        String speaker,
        String track,
        short[] pcm,
        int sampleRate,
        int channels);
    public static native void nativeStop(long handle);
    public static native void nativeDestroy(long handle);
}
