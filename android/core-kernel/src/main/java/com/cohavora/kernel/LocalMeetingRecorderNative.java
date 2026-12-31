// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

/**
 * Pure C++ LocalMeetingRecorder JNI bridge backed by cohavora_business_core.
 */
public final class LocalMeetingRecorderNative {
    static {
        CohavoraKernelBridge.nativeAbiTag();
    }

    public static final int STATE_IDLE = 0;
    public static final int STATE_RECORDING = 1;
    public static final int STATE_PAUSED = 2;
    public static final int STATE_COMPLETED = 3;
    public static final int STATE_ERROR = 4;

    private LocalMeetingRecorderNative() {}

    public static native long nativeCreate();
    public static native void nativeDestroy(long handle);

    /** True only after native start succeeds. On failure nativeSnapshot may contain details. */
    public static native boolean nativeTryStart(
        long handle,
        String filePath,
        boolean enableBackgroundThread,
        int frameMs);

    public static native boolean nativePause(long handle);
    public static native boolean nativeResume(long handle);

    public static native void nativeFeedLocalPcm(
        long handle,
        short[] pcm,
        int length,
        int sampleRate,
        int channels);

    public static native void nativeFeedRemotePcm(
        long handle,
        String sourceKey,
        short[] pcm,
        int length,
        int sampleRate,
        int channels);

    public static native int nativeFlushPendingFrames(long handle, int maxFrames);

    /**
     * Returns Object[2]:
     * [0] = long[4] { state, durationMs, dataBytesWritten, droppedSamples }
     * [1] = String lastError
     */
    public static native Object[] nativeSnapshot(long handle);

    /** Stops recording, finalizes the 44-byte WAV header, and returns the final snapshot. */
    public static native Object[] nativeStop(long handle);
}
