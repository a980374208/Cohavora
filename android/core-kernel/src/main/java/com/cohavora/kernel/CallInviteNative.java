// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

/**
 * Pure C++ CallInviteCoordinator JNI bridge backed by cohavora_business_core.
 */
public final class CallInviteNative {
    static {
        CohavoraKernelBridge.nativeAbiTag();
    }

    public static final int PHASE_IDLE = 0;
    public static final int PHASE_OUTGOING_STARTING = 1;
    public static final int PHASE_OUTGOING_RINGING = 2;
    public static final int PHASE_CANCELLING = 3;
    public static final int PHASE_INCOMING_RINGING = 4;
    public static final int PHASE_ACCEPTING = 5;
    public static final int PHASE_HANDING_OFF_TO_MEETING = 6;

    public static final int EVENT_INCOMING = 0;
    public static final int EVENT_ACCEPTED = 1;
    public static final int EVENT_REJECTED = 2;
    public static final int EVENT_CANCELLED = 3;
    public static final int EVENT_TIMEOUT = 4;

    public static final int REASON_NONE = 0;
    public static final int REASON_REJECTED = 1;
    public static final int REASON_CANCELLED = 2;
    public static final int REASON_TIMEOUT = 3;
    public static final int REASON_FAILED = 4;

    public static final long FLAG_ACCEPTED = 1L << 0;
    public static final long FLAG_IGNORED_STALE = 1L << 1;
    public static final long FLAG_BUFFERED = 1L << 2;
    public static final long FLAG_STATE_CHANGED = 1L << 3;
    public static final long FLAG_START_RINGTONE = 1L << 4;
    public static final long FLAG_STOP_RINGTONE = 1L << 5;
    public static final long FLAG_START_RINGBACK = 1L << 6;
    public static final long FLAG_STOP_RINGBACK = 1L << 7;
    public static final long FLAG_ARM_TIMEOUT = 1L << 8;
    public static final long FLAG_DISARM_TIMEOUT = 1L << 9;
    public static final long FLAG_EMIT_INCOMING = 1L << 10;
    public static final long FLAG_EMIT_SILENT_MISSED = 1L << 11;
    public static final long FLAG_EMIT_ACCEPTED_HANDOFF = 1L << 12;
    public static final long FLAG_MATCHED_OUTGOING = 1L << 13;
    public static final long FLAG_MATCHED_INCOMING = 1L << 14;
    public static final long FLAG_EMIT_ENDED = 1L << 15;
    public static final long FLAG_ACQUIRE_ENTRY_RESERVATION = 1L << 16;
    public static final long FLAG_RELEASE_ENTRY_RESERVATION = 1L << 17;

    private CallInviteNative() {}

    public static native long nativeCreate();
    public static native void nativeDestroy(long handle);

    public static native Object[] nativeSetAuthGeneration(long handle, long authGen);

    public static native Object[] nativeBeginOutgoing(
        long handle,
        long authGen,
        String callerId,
        String calleeId,
        boolean localInMeeting);

    public static native Object[] nativeOnOutgoingStarted(
        long handle,
        long authGen,
        long callGen,
        boolean ok,
        String callId,
        String meetingId,
        String callerId,
        String calleeId,
        String mediaType,
        boolean e2eeRequired,
        long expiresAtMs,
        int timeoutSec,
        long nowMs,
        String errorCode);

    public static native Object[] nativeBeginCancelOutgoing(long handle, long authGen);

    public static native Object[] nativeOnCancelOutgoingFinished(
        long handle,
        long authGen,
        long callGen,
        boolean ok,
        String errorCode);

    public static native Object[] nativeOnOutgoingTimeout(long handle, long authGen, long callGen);

    public static native Object[] nativeBeginAcceptIncoming(long handle, long authGen);

    public static native Object[] nativeOnIncomingAccepted(
        long handle,
        long authGen,
        long callGen,
        boolean ok,
        String callId,
        String meetingId,
        String callerId,
        String calleeId,
        String lkUrl,
        String lkToken,
        String errorCode);

    public static native Object[] nativeRejectIncoming(long handle, long authGen);

    public static native Object[] nativeOnIncomingTimeout(long handle, long authGen, long callGen);

    public static native Object[] nativeApplyStreamEvent(
        long handle,
        long authGen,
        int kind,
        String callId,
        String meetingId,
        String callerId,
        String calleeId,
        String stateStr,
        long expiresAtMs,
        int timeoutSec,
        String lkUrl,
        String lkToken,
        long nowMs,
        boolean localInMeeting);

    public static native Object[] nativeCompleteMeetingHandoff(long handle, long authGen, long callGen);
}
