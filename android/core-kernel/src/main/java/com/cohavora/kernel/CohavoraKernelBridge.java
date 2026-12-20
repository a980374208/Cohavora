// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

public final class CohavoraKernelBridge {
    static {
        System.loadLibrary("cohavora_kernel_jni");
    }

    public interface TlsVerifier {
        boolean verifyServerChain(String hostname, byte[][] certChainDer);
    }

    public interface CompletionCallback {
        void onComplete(int status, String safeDetail);
    }

    public interface RoomListener {
        void onConnectionStateChanged(int state);
        void onConnected();
        void onDisconnected(int reasonCode, String safeDetail);
        void onReconnecting();
        void onReconnected();
        void onError(int status, String safeDetail);
    }

    public interface WhiteboardListener {
        void onProjection(
            long sequence,
            int state,
            boolean canEdit,
            boolean canAdmin,
            boolean hasContent,
            String documentId,
            String localIdentity,
            String authorityIdentity,
            String activePageId,
            long activePageEpoch,
            long interactionEpoch,
            String snapshotJson);

        void onCommandRejected(String commandId);
    }

    private CohavoraKernelBridge() {}

    public static native String nativeAbiTag();
    public static native long nativeInit(String osVersion, String deviceModel, TlsVerifier tlsVerifier);
    public static native void nativeShutdown(long runtimeHandle);
    public static native long nativeCreateRoom(long runtimeHandle, RoomListener listener);
    public static native int nativeConnectAsync(
        long roomHandle,
        String url,
        String token,
        int timeoutMs,
        boolean allowInsecure,
        boolean signalingOnly,
        CompletionCallback completion);
    public static native int nativeDisconnectAsync(long roomHandle, CompletionCallback completion);
    public static native void nativeDestroyRoom(long roomHandle);
    public static native String nativeDeriveDocumentId(String meetingId, String roomSid);
    public static native int nativeConfigureWhiteboard(
        long roomHandle,
        String documentId,
        String localIdentity,
        String authorityIdentity,
        int tickMs,
        WhiteboardListener listener);
    public static native int nativeSubmitWhiteboardStroke(
        long roomHandle,
        String commandId,
        String objectId,
        String pageId,
        long pageEpoch,
        long interactionEpoch,
        int colorArgb,
        double width,
        double[] pointsXY);
    public static native int nativeSubmitWhiteboardCommand(
        long roomHandle,
        int commandKind,
        String commandId,
        String pageId,
        long pageEpoch,
        long interactionEpoch,
        String targetId,
        String objectId,
        int objectKind,
        int colorArgb,
        double width,
        double fontSize,
        String text,
        double[] pointsXY);
    public static native int nativeSetWhiteboardLocked(long roomHandle, boolean locked);
    public static native int nativeSetWhiteboardWritersOpen(long roomHandle, boolean open);
    public static native int nativeWhiteboardPolicyFlags(long roomHandle);
    public static native void nativeRetireWhiteboard(long roomHandle);
    public static native int nativeFillDirectTelemetryV4(long roomHandle, java.nio.ByteBuffer directBuf);
    public static native int nativeFillDirectAudioLevelsV4(long roomHandle, java.nio.ByteBuffer directBuf);
    public static native int nativeVerifyCompositeEventFbV4(
        java.nio.ByteBuffer directBuf,
        int length,
        long[] outSummary5);
}
