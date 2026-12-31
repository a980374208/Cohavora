// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

/**
 * Pure C++ ChatAttachmentCore JNI bridge backed by cohavora_business_core (OpenSSL SHA-256 + nlohmann_json).
 */
public final class ChatAttachmentNative {
    static {
        CohavoraKernelBridge.nativeAbiTag();
    }

    public static final long MAX_FILE_BYTES = 15L * 1024L * 1024L;
    public static final long BACKPRESSURE_WATERLINE_BYTES = 64L * 1024L;

    public static final int PKT_PLAIN_TEXT = 0;
    public static final int PKT_CHAT_TEXT = 1;
    public static final int PKT_CHAT_RECALL = 2;
    public static final int PKT_MEDIA_START = 3;
    public static final int PKT_MEDIA_CHUNK = 4;
    public static final int PKT_MEDIA_RESUME = 5;
    public static final int PKT_MEDIA_UNAVAILABLE = 6;
    public static final int PKT_IGNORE = 7;

    public static final int INBOUND_IGNORED = 0;
    public static final int INBOUND_STARTED = 1;
    public static final int INBOUND_PROGRESS = 2;
    public static final int INBOUND_COMPLETED = 3;
    public static final int INBOUND_FAILED = 4;

    public static final int FAILURE_NONE = 0;
    public static final int FAILURE_INVALID_PACKET = 1;
    public static final int FAILURE_MISSING_OR_INVALID_HASH = 2;
    public static final int FAILURE_HASH_MISMATCH = 3;
    public static final int FAILURE_SIZE_MISMATCH = 4;
    public static final int FAILURE_UNAVAILABLE = 5;
    public static final int FAILURE_TIMEOUT = 6;
    public static final int FAILURE_SENDER_LEFT = 7;
    public static final int FAILURE_CANCELLED = 8;
    public static final int FAILURE_ENCRYPTION_CHANGED = 9;
    public static final int FAILURE_DECODE_ERROR = 10;

    public static final int OUTBOUND_IDLE = 0;
    public static final int OUTBOUND_WAIT_BACKPRESSURE = 1;
    public static final int OUTBOUND_SEND_REPLAY = 2;
    public static final int OUTBOUND_SEND_PRIMARY = 3;

    private ChatAttachmentNative() {}

    public static native long nativeCreate();
    public static native void nativeDestroy(long handle);

    public static native String nativeSha256Hex(byte[] data);

    public static native String nativeBuildChatTextJson(
        String messageId,
        String text,
        long seq,
        boolean isPrivate,
        String toIdentity);

    public static native String nativeBuildChatRecallJson(
        String messageId,
        boolean isPrivate,
        String toIdentity);

    public static native Object[] nativeParsePacket(byte[] rawBytes, String localIdentity);

    public static native String[] nativeEnqueueOutgoing(
        long handle,
        String messageId,
        String mediaType,
        String fileName,
        byte[] payloadBytes,
        long seq,
        String recipientIdentity,
        String[] authorizedRecipients,
        long nowMs);

    public static native Object[] nativePollNextOutbound(
        long handle,
        long nowMs,
        long sctpBufferedBytes,
        String[] activePeerIdentities);

    public static native void nativeMarkCurrentPacketSent(long handle, long nowMs);

    public static native String[] nativeHandleMediaResume(
        long handle,
        String senderIdentity,
        byte[] rawBytes,
        String localIdentity,
        long nowMs);

    public static native String[] nativeCancelOutboundById(long handle, String id);
    public static native String[] nativeRecallOutboundByTransferId(long handle, String transferId);

    public static native Object[] nativeOnInboundPacket(
        long handle,
        long coordinatorSession,
        long encryptionRevision,
        long senderRoomGen,
        long senderIncarnation,
        String senderSid,
        String senderIdentity,
        String senderName,
        String localIdentity,
        byte[] rawBytes,
        long nowMs);

    public static native Object[] nativeCancelInboundTransfer(long handle, String uiTransferId, long nowMs);

    public static native String[] nativeCancelInboundParticipant(
        long handle,
        long senderRoomGen,
        long senderIncarnation,
        String senderSid,
        String senderIdentity,
        long nowMs);

    public static native String[] nativeRestoreParticipant(
        long handle,
        long oldRoomGen,
        long oldIncarnation,
        String oldSid,
        String identity,
        long newRoomGen,
        long newIncarnation,
        String newSid,
        long nowMs);

    public static native String[] nativeResetOnLeave(long handle);

    public static native String[] nativeOnEncryptionChanged(long handle);

    public static native Object[] nativeTickInboundRecovery(
        long handle,
        long nowMs,
        boolean force,
        String[] activePeerIdentitySidPairs,
        String[] validSenderIdentities);

    public static native long nativeTextDedupCreate();
    public static native void nativeTextDedupDestroy(long handle);
    public static native void nativeTextDedupClear(long handle);
    public static native boolean nativeTextDedupTryAdmit(
        long handle,
        long coordinatorSession,
        long nativeRoomGeneration,
        long participantIncarnation,
        long encryptionRevision,
        String roomSid,
        String senderIdentity,
        String wireMsgId,
        long nowMs);
    public static native String nativeFormatRemoteUiId(
        String senderIdentity,
        String wireMsgId,
        long seq,
        long localCounter);
    public static native boolean nativeCanRemoteRecall(
        String actorIdentity,
        boolean entryIsMine,
        String entrySenderIdentity);
    public static native String nativeBuildAttachmentCacheFileName(
        String scopeId,
        String rawFileName);
}
