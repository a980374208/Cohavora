// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

/** Fail-fast JNI bridge for C11 media plugins, video effects, and AI denoise diagnostics. */
public final class MediaEffectPluginNative {
    static { CohavoraKernelBridge.nativeAbiTag(); }
    private MediaEffectPluginNative() {}

    public static final int AUDIO_NS_OFF = 0;
    public static final int AUDIO_NS_STANDARD = 1;
    public static final int AUDIO_NS_AI_ENHANCED = 2;

    public static final int AUDIO_NS_BACKEND_DISABLED = 0;
    public static final int AUDIO_NS_BACKEND_WEBRTC_HIGH = 1;
    public static final int AUDIO_NS_BACKEND_WEBRTC_FALLBACK = 2;
    public static final int AUDIO_NS_BACKEND_AI_PLUGIN = 3;

    public static final class Platform3aDirective {
        public final boolean keepPlatformAec;
        public final boolean disablePlatformNs;
        public final boolean keepPlatformAgc;

        public Platform3aDirective(
                boolean keepPlatformAec,
                boolean disablePlatformNs,
                boolean keepPlatformAgc) {
            this.keepPlatformAec = keepPlatformAec;
            this.disablePlatformNs = disablePlatformNs;
            this.keepPlatformAgc = keepPlatformAgc;
        }
    }

    public static final class AudioUplinkDiagnostics {
        public final int activeNsBackend;
        public final long framesProcessed;
        public final long framesFailed;
        public final long framesBypassed;
        public final long lockWaitP50Us;
        public final long lockWaitP99Us;
        public final long lockWaitMaxUs;
        public final long frameTimeP50Us;
        public final long frameTimeP99Us;
        public final long frameTimeMaxUs;
        public final long auxSinkP50Us;
        public final long auxSinkP99Us;
        public final long auxSinkMaxUs;
        public final long pluginErrors;
        public final boolean pluginFaulted;

        public AudioUplinkDiagnostics(
                int activeNsBackend,
                long framesProcessed,
                long framesFailed,
                long framesBypassed,
                long lockWaitP50Us,
                long lockWaitP99Us,
                long lockWaitMaxUs,
                long frameTimeP50Us,
                long frameTimeP99Us,
                long frameTimeMaxUs,
                long auxSinkP50Us,
                long auxSinkP99Us,
                long auxSinkMaxUs,
                long pluginErrors,
                boolean pluginFaulted) {
            this.activeNsBackend = activeNsBackend;
            this.framesProcessed = framesProcessed;
            this.framesFailed = framesFailed;
            this.framesBypassed = framesBypassed;
            this.lockWaitP50Us = lockWaitP50Us;
            this.lockWaitP99Us = lockWaitP99Us;
            this.lockWaitMaxUs = lockWaitMaxUs;
            this.frameTimeP50Us = frameTimeP50Us;
            this.frameTimeP99Us = frameTimeP99Us;
            this.frameTimeMaxUs = frameTimeMaxUs;
            this.auxSinkP50Us = auxSinkP50Us;
            this.auxSinkP99Us = auxSinkP99Us;
            this.auxSinkMaxUs = auxSinkMaxUs;
            this.pluginErrors = pluginErrors;
            this.pluginFaulted = pluginFaulted;
        }
    }

    public static native int registerPackDir(long runtimeHandle, String dirPath);
    public static native String importChvpack(
        long runtimeHandle,
        String chvpackPath,
        boolean requireE2eeSignature);
    public static native String listCatalogJson(long runtimeHandle);
    public static native String getSchemaJson(long runtimeHandle, String pluginId);
    public static native int setPluginActive(
        long runtimeHandle,
        String pluginId,
        boolean active,
        boolean e2eeRequired);
    public static native int setE2eeRequired(
        long runtimeHandle,
        boolean e2eeRequired);

    public static native int setInferenceRuntimeDirs(long runtimeHandle, String searchDirs);
    public static native int setVideoEffectConfigJson(long runtimeHandle, String configJson);
    public static native String getVideoEffectConfigJson(long runtimeHandle);
    public static native int attachVideoEffectSource(long runtimeHandle, long videoSourceHandle);
    public static native int detachVideoEffectSource(long runtimeHandle, long videoSourceHandle);
    public static native int configurePackDownload(
        long runtimeHandle,
        String packId,
        String downloadUrl,
        String destChvpackPath);
    public static native int triggerPackDownload(long runtimeHandle, String packId);
    public interface PackDownloadHandler {
        /** Returns null/empty on success, or a short safe error code on failure/cancel. */
        String download(String downloadUrl, String destPath, long cancelToken);
    }
    public static native int setPackDownloadHandler(PackDownloadHandler handler);
    public static native boolean isPackDownloadCancelled(long cancelToken);
    public static native int setVideoEffectBackgroundRgba(
        long runtimeHandle,
        byte[] rgba,
        int width,
        int height,
        int strideBytes,
        String sourceKey);
    public static native int setVideoEffectLutRgba(
        long runtimeHandle,
        byte[] rgba,
        int width,
        int height,
        int strideBytes);
    public static native String getVideoEffectDiagnosticsJson(long runtimeHandle);

    public static native int setAudioDenoiseMode(
        long audioSourceHandle,
        int mode,
        String pluginId,
        String optionsJson);
    public static native int[] getAudio3aDirectiveRaw(long audioSourceHandle);
    public static native long[] getAudioDiagnosticsRaw(long audioSourceHandle);

    public static Platform3aDirective getAudio3aDirective(long audioSourceHandle) {
        final int[] raw = getAudio3aDirectiveRaw(audioSourceHandle);
        if (raw == null || raw.length < 3) {
            return null;
        }
        return new Platform3aDirective(raw[0] != 0, raw[1] != 0, raw[2] != 0);
    }

    public static AudioUplinkDiagnostics getAudioDiagnostics(long audioSourceHandle) {
        final long[] raw = getAudioDiagnosticsRaw(audioSourceHandle);
        if (raw == null || raw.length < 15) {
            return null;
        }
        return new AudioUplinkDiagnostics(
            (int) raw[0],
            raw[1],
            raw[2],
            raw[3],
            raw[4],
            raw[5],
            raw[6],
            raw[7],
            raw[8],
            raw[9],
            raw[10],
            raw[11],
            raw[12],
            raw[13],
            raw[14] != 0L);
    }
}
