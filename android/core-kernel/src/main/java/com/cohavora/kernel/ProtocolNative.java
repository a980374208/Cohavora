// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

public final class ProtocolNative {
    static { CohavoraKernelBridge.nativeAbiTag(); }
    private ProtocolNative() {}

    public static native String evaluateEndpointJson(String rawUrl, boolean allowInsecureHttp);
    public static native boolean isSameOrigin(String baseUrl, String targetUrl);
    public static native String buildUserEventsWebSocketUrl(String baseUrl, long sinceSeq);
    public static native String redactUrl(String rawUrl);
    public static native String redactLogText(String rawText);
    public static final int PASSWORD_UPDATE_OK = 0;
    public static final int PASSWORD_UPDATE_CURRENT_REQUIRED = 1;
    public static final int PASSWORD_UPDATE_NEW_LENGTH = 2;
    public static final int PASSWORD_UPDATE_CONFIRM_MISMATCH = 3;
    public static final int PASSWORD_UPDATE_SAME_AS_CURRENT = 4;

    public static native int validatePasswordUpdate(
        String currentPassword,
        String newPassword,
        String confirmPassword);

    public static native int classifyOpenMeetingError(
        int failureLayer,
        int clientCode,
        int businessCode,
        String rawMessage,
        boolean forceTokenExpired);

    public static native String annotationEncodeJson(
        int action,
        String shareOwner,
        String shareTrackSid,
        long revision,
        boolean inVideo,
        String authorId,
        boolean hasStroke,
        String strokeId,
        int tool,
        long colorArgb,
        double width,
        float[] pointsXy,
        boolean hasStart,
        float startX,
        float startY,
        boolean hasEnd,
        float endX,
        float endY,
        String text,
        boolean hasLaser,
        float laserX,
        float laserY);

    public static native String annotationDecodeJson(String senderIdentity, byte[] payload);

    public static native byte[] moderationEncodeStreamOperate(
        String operatorUserId,
        String[] targetUserIds,
        boolean hasCamera,
        boolean cameraOn,
        boolean hasMic,
        boolean micOn);

    public static native String moderationEncodeLocalHand(String identity, boolean raised, long nowMs);
    public static native String moderationDecodeHandCommand(byte[] payload, long nowMs);
    public static native String moderationDecodeStreamOperateLocalJson(byte[] payload, String localUserId);

    public static final int MOD_ACTION_KICK_OFF_NOTIFY = 0;
    public static final int MOD_ACTION_MEETING_HOST_NOTIFY = 1;
    public static final int MOD_ACTION_STREAM_OPERATE = 2;
    public static final int MOD_ACTION_MUTE_PARTICIPANT = 3;
    public static final int MOD_ACTION_MUTE_ALL = 4;
    public static final int MOD_ACTION_UNMUTE_ALL = 5;
    public static final int MOD_ACTION_LOWER_HAND = 6;
    public static final int MOD_ACTION_REMOVE_PARTICIPANT = 7;
    public static final int MOD_ACTION_END_MEETING_FOR_ALL = 8;
    public static final int MOD_ACTION_SPOTLIGHT = 9;

    public static native String moderationParseRoomAuthorityJson(String rawMetadataJson);
    public static native boolean moderationAuthorizeAction(
        boolean originIsServer,
        String senderIdentity,
        String claimedOperatorId,
        String targetIdentity,
        String effectiveHostId,
        String[] coHostIds,
        int actionKind);
    public static native String moderationDecodeNotifyJson(byte[] payload, String localUserId);
    public static native String moderationClassifyDisconnectJson(int rawReasonCode, String rawMessage);

    public static native long transcriptCreate(int maxEntries);
    public static native void transcriptDestroy(long handle);
    public static native void transcriptClear(long handle);

    public static native boolean transcriptIngestNative(
        long handle,
        String speakerIdentity,
        String segmentId,
        String text,
        String sourceText,
        String sourceLanguage,
        String language,
        String trackSid,
        long timestampMs,
        long endTimeMs,
        boolean isFinal,
        boolean isTranslated,
        boolean isLocalSpeaker,
        boolean isAgentGenerated,
        String resolvedSpeakerName);

    public static native boolean transcriptIngestRaw(
        long handle,
        String participantIdentity,
        String defaultSegmentId,
        byte[] payload,
        boolean isLocalSpeaker,
        long nowMs,
        String resolvedSpeakerName);

    public static native String transcriptEntriesJson(long handle);

    public static final int UI_PLATFORM_DESKTOP = 0;
    public static final int UI_PLATFORM_ANDROID = 1;
    public static final int UI_PLATFORM_HARMONYOS = 2;

    public static native String buildUiNavigationGuide(
        int platform,
        String labelsJson,
        boolean showConsoleButton);

    public static native String buildClientPreferencesUiDetails(
        int platform,
        String rawPrefsJson,
        String labelsJson);

    public static native String followupBuildSystemPrompt();
    public static native long followupFilterCreate();
    public static native void followupFilterDestroy(long handle);
    public static native void followupFilterReset(long handle);
    public static native String followupFilterFeed(long handle, String utf8Delta);
    public static native String followupFilterFlushJson(long handle);

    public static native long followupEngineCreate();
    public static native void followupEngineDestroy(long handle);
    public static native void followupEngineClear(long handle);
    public static native void followupEngineRecordTool(
        long handle,
        long turnGen,
        String toolId,
        String argsJson,
        String resultJson);
    public static native String followupEngineEvaluateJson(
        long handle,
        String evalReqJson,
        int platform,
        boolean inMeeting,
        boolean allowInMeetingTools,
        boolean writesEnabled,
        boolean isHost,
        boolean accountDirAllowed,
        boolean clientPrefsAllowed,
        boolean encryptedMeeting,
        boolean e2eeAuthorized);
    public static native void followupEngineRecordEvent(
        long handle,
        String itemId,
        int eventKind);
    public static native boolean followupEngineValidateClick(
        long handle,
        String clickReqJson,
        int platform,
        boolean inMeeting,
        boolean allowInMeetingTools,
        boolean writesEnabled,
        boolean isHost,
        boolean accountDirAllowed,
        boolean clientPrefsAllowed,
        boolean encryptedMeeting,
        boolean e2eeAuthorized);
}
