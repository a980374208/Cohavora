// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

public final class DanmakuPollNative {
    public interface DanmakuListener {
        void onItemLaunched(
            int trackIndex,
            long startTimeMs,
            int durationMs,
            float speedPxPerSec,
            float estimatedWidthPx,
            int colorIndex,
            int sizeTier,
            int style,
            boolean isLocal,
            String id,
            String senderIdentity,
            String senderName,
            String text);

        void onPolicyChanged(
            boolean enabled,
            boolean hostOnly,
            long epoch,
            long revision);
    }

    public interface PollListener {
        void onStateJson(String stateJson, long revision);
        void onAuthorityChanged(String hostIdentity, boolean localIsAuthority);
    }

    public interface PollActionCallback {
        void onComplete(int status, String pollId, String safeDetail);
    }

    public interface PollDetailCallback {
        void onComplete(int status, String pollId, String detailJson, String safeDetail);
    }

    public static final class DanmakuSendResult {
        public final int status;
        public final int retryAfterMs;

        public DanmakuSendResult(int status, int retryAfterMs) {
            this.status = status;
            this.retryAfterMs = retryAfterMs;
        }
    }

    public static final int DANMAKU_STYLE_SCROLL = 0;
    public static final int DANMAKU_STYLE_TOP_PINNED = 1;
    public static final int DANMAKU_SIZE_NORMAL = 0;
    public static final int DANMAKU_SIZE_LARGE = 1;

    public static final int POLL_EXPORT_JSON = 0;
    public static final int POLL_EXPORT_CSV = 1;

    public static final int POLL_ACTION_CLOSE = 0;
    public static final int POLL_ACTION_PUBLISH = 1;
    public static final int POLL_ACTION_UNPUBLISH = 2;
    public static final int POLL_ACTION_CANCEL = 3;
    public static final int POLL_ACTION_ARCHIVE = 4;

    static { CohavoraKernelBridge.nativeAbiTag(); }
    private DanmakuPollNative() {}

    public static DanmakuSendResult sendDanmaku(
            long roomHandle,
            int style,
            int colorIndex,
            int sizeTier,
            String text) {
        final int[] raw = nativeSendDanmaku(roomHandle, style, colorIndex, sizeTier, text);
        if (raw == null || raw.length < 2) {
            return new DanmakuSendResult(9 /* COHAVORA_STATUS_INTERNAL_ERROR */, 0);
        }
        return new DanmakuSendResult(raw[0], raw[1]);
    }

    public static native int nativeConfigureDanmaku(
        long roomHandle,
        boolean localIsHost,
        boolean localIsCohost,
        boolean localVisible,
        String localIdentity,
        String localDisplayName,
        String hostIdentity,
        DanmakuListener listener);

    public static native int nativeUpdateDanmakuViewport(
        long roomHandle,
        int widthPx,
        int heightPx,
        int trackCount,
        int safeTopInsetPx,
        int durationMs);

    public static native int[] nativeSendDanmaku(
        long roomHandle,
        int style,
        int colorIndex,
        int sizeTier,
        String text);

    public static native int nativeSetDanmakuPolicy(
        long roomHandle,
        boolean enabled,
        boolean hostOnly);

    public static native int nativeSetDanmakuLocalVisible(
        long roomHandle,
        boolean visible);

    public static native int nativeOnLocalPublicChat(
        long roomHandle,
        String messageId,
        String text);

    public static native int nativeSetDanmakuAuthority(
        long roomHandle,
        String hostIdentity,
        boolean localIsCohost);

    public static native void nativeRetireDanmaku(long roomHandle);

    public static native int nativeConfigurePoll(
        long roomHandle,
        boolean localIsHost,
        boolean localIsCohost,
        String roomSid,
        String localIdentity,
        String hostIdentity,
        PollListener listener);

    public static native int nativeSetPollAuthority(
        long roomHandle,
        String hostIdentity,
        boolean localIsCohost);

    public static native int nativeCreatePollAsync(
        long roomHandle,
        String createJson,
        PollActionCallback callback);

    public static native int nativeCastPollVoteAsync(
        long roomHandle,
        String pollId,
        int[] optionIndices,
        PollActionCallback callback);

    public static native int nativeManagePollAsync(
        long roomHandle,
        String pollId,
        int actionKind,
        PollActionCallback callback);

    public static native int nativeRequestPollDetailAsync(
        long roomHandle,
        String pollId,
        long offset,
        PollDetailCallback callback);

    public static native String nativeExportPollSnapshot(
        long roomHandle,
        String pollId,
        int format);

    public static native void nativeRetirePoll(long roomHandle);
}
