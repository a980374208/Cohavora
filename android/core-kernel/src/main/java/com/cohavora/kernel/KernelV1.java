// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

import java.nio.ByteBuffer;

/** v1. Serialize operations with destruction on the host queue. */
public final class KernelV1 {
    public static native int[] extractMeetingMinutes(String[] speakers, String[] texts, int[] kinds);
    public static native boolean validateRemoteControlPacket(String packet);
    public static native int classifyRemoteControlSequence(long previous, long incoming);
    public static native int classifyRemoteControlInputAdmission(long focus, long incomingFocus,
        long epoch, long incomingEpoch);
    public static native boolean shouldProjectShareAnnotation(String selectedOwner, String selectedTrack,
        String sender, String owner, String track, long previous, long revision, boolean inVideo);
    public static final int PIXEL_FORMAT_NATIVE = 5;
    public static final int SYNC_POSIX_FD = 3;
    public static final long CAP_E2EE_CONTROLLED_RECOVERY = 1L << 0;
    public static final long CAP_VIEWPORT_MEDIA_PLAN = 1L << 1;
    public static final long CAP_WHITEBOARD_V1 = 1L << 2;
    public static final long CAP_CHAT_ATTACHMENTS = 1L << 3;

    public static final int STATUS_E2EE_UNAVAILABLE = 10;
    public static final int STATUS_E2EE_FAILED = 11;

    public static final int VIDEO_LAYOUT_AUTO = 0;
    public static final int VIDEO_LAYOUT_GRID = 1;
    public static final int VIDEO_LAYOUT_SPEAKER = 2;
    public static final int VIDEO_LAYOUT_PIP = 3;

    public static final int SPEAKER_LAYOUT_RIGHT = 0;
    public static final int SPEAKER_LAYOUT_TOP = 1;
    public static final int SPEAKER_LAYOUT_TOP_LEFT = 2;
    public static final int SPEAKER_LAYOUT_BOTTOM_LEFT = 3;
    public static final int SPEAKER_LAYOUT_FLOATING = 4;

    public static final int STAGE_CONTENT_VIDEO = 0;
    public static final int STAGE_CONTENT_WHITEBOARD = 1;

    public static final int LOCAL_VIDEO_NONE = 0;
    public static final int LOCAL_VIDEO_CAMERA = 1;
    public static final int LOCAL_VIDEO_SCREEN_SHARE = 2;

    public static final int ICE_TRANSPORT_ALL = 0;
    public static final int ICE_TRANSPORT_RELAY = 1;
    public static final int ICE_TRANSPORT_NO_HOST = 2;
    public static final int GATHER_ONCE = 0;
    public static final int GATHER_CONTINUALLY = 1;

    public static final int FRAME_META_USER_TIMESTAMP = 1;
    public static final int FRAME_META_FRAME_ID = 2;
    public static final int FRAME_META_USER_DATA = 4;
    public static final int VIDEO_ENCODER_BACKEND_DEFAULT = 0;
    public static final int VIDEO_ENCODER_BACKEND_PRE_ENCODED = 1;
    static {
        if (!"v4".equals(CohavoraKernelBridge.nativeAbiTag())) {
            throw new UnsatisfiedLinkError("Kernel ABI v4 required");
        }
    }
    private KernelV1() {}

    public interface Events extends CohavoraKernelBridge.RoomListener {
        void onSubscribed(String participant, String sid, int kind, int source);
        void onUnsubscribed(String participant, String sid, int kind);
        /** Takes ownership of one frame reference. Release it after the last consumer finishes. */
        void onVideo(String participant, String sid, long frame);
        void onAudio(String participant, String sid, short[] pcm, int sampleRate, int channels);
        default void onRemoteVoiceActivity(String participant, String sid, boolean speaking) {}
        int SENDER_UNKNOWN = 0, SENDER_SERVER = 1, SENDER_REMOTE = 2, SENDER_LOCAL = 3, SENDER_UNRESOLVED = 4;
        void onPacket(int origin, String participant, String topic, byte[] payload);

        // Native dispatch always selects these overloads. Listeners compiled
        // against the identity-only contract still receive exactly one event.
        default void onSubscribed(String participant, String participantSid, String sid, int kind, int source) {
            onSubscribed(participant, sid, kind, source);
        }
        default void onUnsubscribed(String participant, String participantSid, String sid, int kind) {
            onUnsubscribed(participant, sid, kind);
        }
        /** Transfers one frame reference, including when the receiver discards a stale instance. */
        default void onVideo(String participant, String participantSid, String sid, long frame) {
            onVideo(participant, sid, frame);
        }
        default void onAudio(String participant, String participantSid, String sid,
                             short[] pcm, int sampleRate, int channels) {
            onAudio(participant, sid, pcm, sampleRate, channels);
        }
        default void onRemoteVoiceActivity(String participant, String participantSid, String sid, boolean speaking) {
            onRemoteVoiceActivity(participant, sid, speaking);
        }
        default void onPacket(int origin, String participant, String participantSid, String topic, byte[] payload) {
            onPacket(origin, participant, topic, payload);
        }
        void onText(String participant, String topic, String streamId, byte[] utf8);
        default void onText(String participant, String participantSid, String topic, String streamId, byte[] utf8) {
            onText(participant, topic, streamId, utf8);
        }
        default void onTranscription(String speaker, String segmentId, String text, String sourceText,
                                     String language, long timestampMs, boolean isFinal, boolean translated) {}
        /** speakerSid identifies the transcribed participant, never the caption agent. */
        default void onTranscription(String speaker, String speakerSid, String segmentId, String text,
                                     String sourceText, String language, long timestampMs,
                                     boolean isFinal, boolean translated) {
            onTranscription(speaker, segmentId, text, sourceText, language, timestampMs, isFinal, translated);
        }
        default void onSipDtmf(String participant, int code, String digit) {}
        void onDataTrack(String participant, String sid, String name, boolean encrypted);
        void onDataTrackRemoved(String participant, String sid);
        default void onDataTrack(String participant, String participantSid, String sid, String name, boolean encrypted) {
            onDataTrack(participant, sid, name, encrypted);
        }
        default void onDataTrackRemoved(String participant, String participantSid, String sid) {
            onDataTrackRemoved(participant, sid);
        }
        default void onDataTrackFrame(String participant, String sid, byte[] payload,
                                      boolean hasTimestamp, long timestamp) {}
        default void onDataTrackClosed(String sid, int status, String detail) {}
        default void onDataTrackFrame(String participant, String participantSid, String sid, long subscriptionId,
                                      byte[] payload, boolean hasTimestamp, long timestamp) {
            onDataTrackFrame(participant, sid, payload, hasTimestamp, timestamp);
        }
        default void onDataTrackClosed(String participant, String participantSid, String sid, long subscriptionId,
                                       int status, String detail) {
            onDataTrackClosed(sid, status, detail);
        }
        void onEncryption(String participant, String sid, int state);
        RpcReply onRpc(String requestId, String caller, String method, byte[] payload, long timeoutMs);
        default void onRemoteCatalogChanged(
            long roomGeneration,
            long catalogRevision,
            RemotePublication[] publications) {}
        default void onRemoteMediaPlanApplied(RemoteMediaPlanResult result) {}
    }

    public static final class RemotePublication {
        /** Null only for the legacy identity-only constructor. */
        public final String participantSid;
        public final String participantIdentity;
        public final String participantName;
        public final String publicationSid;
        public final int kind;
        public final int source;
        public final boolean muted;
        public final boolean subscriptionAllowed;
        public final boolean mediaAvailable;
        public final int sourceWidth;
        public final int sourceHeight;

        public RemotePublication(
            String participantIdentity,
            String participantName,
            String publicationSid,
            int kind,
            int source,
            boolean muted,
            boolean subscriptionAllowed,
            boolean mediaAvailable,
            int sourceWidth,
            int sourceHeight) {
            this(participantIdentity, null, participantName, publicationSid, kind, source, muted,
                subscriptionAllowed, mediaAvailable, sourceWidth, sourceHeight);
        }

        public RemotePublication(
            String participantIdentity,
            String participantSid,
            String participantName,
            String publicationSid,
            int kind,
            int source,
            boolean muted,
            boolean subscriptionAllowed,
            boolean mediaAvailable,
            int sourceWidth,
            int sourceHeight) {
            this.participantSid = participantSid;
            this.participantIdentity = participantIdentity;
            this.participantName = participantName;
            this.publicationSid = publicationSid;
            this.kind = kind;
            this.source = source;
            this.muted = muted;
            this.subscriptionAllowed = subscriptionAllowed;
            this.mediaAvailable = mediaAvailable;
            this.sourceWidth = sourceWidth;
            this.sourceHeight = sourceHeight;
        }
    }

    public static final class PlannedVideoTrack {
        public final String participantIdentity;
        public final String publicationSid;
        public final int source;
        public final int role;
        public final int width;
        public final int height;
        public final int quality;
        public final int maxFps;
        public final int priority;

        public PlannedVideoTrack(
            String participantIdentity,
            String publicationSid,
            int source,
            int role,
            int width,
            int height,
            int quality,
            int maxFps,
            int priority) {
            this.participantIdentity = participantIdentity;
            this.publicationSid = publicationSid;
            this.source = source;
            this.role = role;
            this.width = width;
            this.height = height;
            this.quality = quality;
            this.maxFps = maxFps;
            this.priority = priority;
        }
    }

    public static final class RemoteMediaPlanResult {
        public final long nativeRoomGeneration;
        public final long catalogRevision;
        public final long policyRevision;
        public final long viewRevision;
        public final int page;
        public final int pageCount;
        public final int effectiveMode;
        public final boolean accepted;
        public final boolean pendingReconnect;
        public final boolean pendingSend;
        public final int rejectionReason;
        public final PlannedVideoTrack[] selectedVideo;
        public final int selectedAudioCount;

        public RemoteMediaPlanResult(
            long nativeRoomGeneration,
            long catalogRevision,
            long policyRevision,
            long viewRevision,
            int page,
            int pageCount,
            int effectiveMode,
            boolean accepted,
            boolean pendingReconnect,
            boolean pendingSend,
            int rejectionReason,
            PlannedVideoTrack[] selectedVideo,
            int selectedAudioCount) {
            this.nativeRoomGeneration = nativeRoomGeneration;
            this.catalogRevision = catalogRevision;
            this.policyRevision = policyRevision;
            this.viewRevision = viewRevision;
            this.page = page;
            this.pageCount = pageCount;
            this.effectiveMode = effectiveMode;
            this.accepted = accepted;
            this.pendingReconnect = pendingReconnect;
            this.pendingSend = pendingSend;
            this.rejectionReason = rejectionReason;
            this.selectedVideo = selectedVideo;
            this.selectedAudioCount = selectedAudioCount;
        }
    }
    public static final class IceServer {
        public final String[] urls;
        public final String username;
        public final String credential;

        public IceServer(String[] urls, String username, String credential) {
            this.urls = urls;
            this.username = username;
            this.credential = credential;
        }
    }

    public static final class RtcConfig {
        public final IceServer[] iceServers;
        public final int iceTransportType;
        public final int continualGatheringPolicy;
        public final boolean forceRelay;

        public RtcConfig(IceServer[] iceServers, int iceTransportType,
                         int continualGatheringPolicy, boolean forceRelay) {
            this.iceServers = iceServers;
            this.iceTransportType = iceTransportType;
            this.continualGatheringPolicy = continualGatheringPolicy;
            this.forceRelay = forceRelay;
        }
    }

    public static final class RpcReply {
        public final int errorCode;
        public final String errorMessage;
        public final byte[] payload;
        public final byte[] errorData;

        private RpcReply(int code, String message, byte[] data, byte[] errData) {
            errorCode = code;
            errorMessage = message;
            payload = data;
            errorData = errData;
        }
        public static RpcReply success(byte[] payload) {
            return new RpcReply(0, null, payload, null);
        }
        public static RpcReply failure(int code, String message) {
            return failure(code, message, null);
        }
        public static RpcReply failure(int code, String message, byte[] errorData) {
            if (code == 0) throw new IllegalArgumentException("RPC error code must be nonzero");
            return new RpcReply(code, message, null, errorData);
        }
    }

    public static final class VideoFrameMetadata {
        public final boolean hasUserTimestampUs;
        public final long userTimestampUs;
        public final boolean hasFrameId;
        public final int frameId;
        public final byte[] userData;

        public VideoFrameMetadata(boolean hasUserTimestampUs, long userTimestampUs,
                                  boolean hasFrameId, int frameId, byte[] userData) {
            this.hasUserTimestampUs = hasUserTimestampUs;
            this.userTimestampUs = userTimestampUs;
            this.hasFrameId = hasFrameId;
            this.frameId = frameId;
            this.userData = userData;
        }
    }

    public static final class EncodedVideoFeedback {
        public final boolean requestKeyFrame;
        public final boolean hasTargetBitrateBps;
        public final int targetBitrateBps;
        public final boolean hasTargetFps;
        public final double targetFps;

        public EncodedVideoFeedback(boolean requestKeyFrame, boolean hasTargetBitrateBps,
                                    int targetBitrateBps, boolean hasTargetFps, double targetFps) {
            this.requestKeyFrame = requestKeyFrame;
            this.hasTargetBitrateBps = hasTargetBitrateBps;
            this.targetBitrateBps = targetBitrateBps;
            this.hasTargetFps = hasTargetFps;
            this.targetFps = targetFps;
        }
    }

    public interface TokenFetchResult {
        void onTokenResult(int status, int httpStatus, String serverUrl, String participantToken,
                           String participantName, String roomName, String detail);
    }
    /** track is owned by the receiver on successful DataTrack publication. */
    public interface Result {
        void onResult(int status, int rpcError, String sid, long track, byte[] payload, String detail);
    }
    public interface RpcResult {
        void onRpcResult(int status, int rpcError, byte[] payload, byte[] errorData, String detail);
    }
    public static long createRoom(long runtime, Events events) {
        if (events == null) throw new IllegalArgumentException("events");
        long room = CohavoraKernelBridge.nativeCreateRoom(runtime, events);
        if (room != 0 && installEvents(room, events) != 0) {
            CohavoraKernelBridge.nativeDestroyRoom(room);
            return 0;
        }
        return room;
    }
    private static native int installEvents(long room, Events events);
    public static native int connectionState(long room);
    public static final class RoomParticipant {
        public final String identity;
        public final String name;
        public final boolean isLocal;
        public final int kind;

        public RoomParticipant(String identity, String name, boolean isLocal) {
            this(identity, name, isLocal, 0);
        }

        public final String sid;

        public RoomParticipant(String identity, String name, boolean isLocal, int kind) {
            this(identity, name, isLocal, kind, "");
        }

        public RoomParticipant(String identity, String name, boolean isLocal, int kind, String sid) {
            this.sid = sid;
            this.identity = identity;
            this.name = name;
            this.isLocal = isLocal;
            this.kind = kind;
        }
    }
    /** Snapshot includes participants who have no subscribed tracks. */
    public static native RoomParticipant[] roomParticipants(long room);
    public static native boolean hasRemoteParticipant(long room, String identity, String participantSid);
    public static native String roomSid(long room);
    public static native long createInviteKey(long room, byte[] localKey);
    public static native void destroyInviteKey(long exchange);
    public static native String inviteKeyRoomSid(long exchange);
    public static native byte[] inviteKeyMessage(long exchange);
    public static native byte[] inviteKeyRespond(long exchange, String[] fields, byte[] peer, byte[] peerProof);
    public static native boolean inviteKeyVerify(long exchange, String[] fields, byte[] confirmation);
    public static native String roomMetadata(long room);
    public static native long roomSessionGeneration(long room);
    public static native String resolveLocalTrackSid(long room, String sid);
    public static native long reliableBufferedAmount(long room);
    public static native String roomStatsJson(long room);
    public static native void videoFrameNotifyRendered(long frame, long drawUs);
    public static native int setFrameTraceConfig(
        long room, int mode, int sampleIntervalMs, int diagnosticDurationMs,
        int maxBytesPerSec, boolean sfuTrailerStripVerified, String[] targetTrackSids);
    public static native String frameTraceSnapshotJson(long room);
    public static native long videoFrameTraceId(long frame);
    public static native int reportFramePresentation(
        long room, long frameId, int status, int source, long presentId,
        int presentRefreshCount, int syncRefreshCount, long presentedAtSteadyUs, String trackSid);
    public static native int setEncoder(String preference);
    public static native String getEncoder();
    public static native boolean hasE2ee();
    public static native int enableE2ee(long room, int type, byte[] key, int index, int ringSize, boolean shared);
    public static native int setKey(long room, byte[] key, int index);
    public static native int recoverSharedKey(long room, byte[] key, long expectedGeneration);
    public static native int ratchetKey(long room, int index, byte[] output32);
    /** Backend, enabled, encryption type, policy revision, install epoch, active and protected track counts. */
    public static native long[] encryptionStatus(long room);
    public static native long createVideo(long runtime, int width, int height);
    public static native long createAudio(long runtime, int rate, int channels, int queueMs);
    public static native void muteAudioOnReconnect(long source);
    public static native int setLocalAudioMuted(long room, long source, boolean muted, Result result);
    public static native void muteVideoOnReconnect(long source);
    public static native int setLocalVideoMuted(long room, long source, boolean muted, Result result);
    public static native int setAudioOutputMuted(long room, boolean muted);
    public static native boolean isAudioOutputMuted(long room);
    public static native int setRemoteAudioPcmEnabled(long room, boolean enabled);
    public static native int setParticipantVolume(long room, String identity, double volume);
    public static native int setParticipantMuted(long room, String identity, boolean muted);
    public static native void destroyVideo(long source);
    public static native void destroyAudio(long source);
    /** Each plane must be a direct buffer sliced at its first pixel. Strides are in bytes. */
    public static native int pushVideo(long source, int format, int width, int height, int rotation,
                                       long timestampUs, ByteBuffer[] planes, int[] strides);
    public static native int pushVideoWithMetadata(
        long source, int format, int width, int height, int rotation,
        long timestampUs, ByteBuffer[] planes, int[] strides,
        boolean hasUserTimestampUs, long userTimestampUs, boolean hasFrameId, int frameId, byte[] userData);
    public static native long createEncodedVideo(long runtime, int width, int height, String codec);
    public static native int pushEncodedVideo(
        long source, byte[] data, long timestampUs, int rtpTimestamp, boolean isKeyFrame,
        int encodedWidth, int encodedHeight, int rotation,
        boolean hasUserTimestampUs, long userTimestampUs, boolean hasFrameId, int frameId, byte[] userData);
    public static native EncodedVideoFeedback takeEncodedVideoFeedback(long source);
    public static native int pushAudio(long source, short[] samples, int rate, int channels, int timeoutMs);
    public static native int publishVideo(long room, long source, int kind, String name, String codec,
                                          boolean simulcast, Result result);
    public static native int publishVideoEx(long room, long source, int kind, String name, String codec,
                                            boolean simulcast, int frameMetadataFlags, int encoderBackend,
                                            Result result);
    public static native int publishAudio(long room, long source, int kind, String name, String codec,
                                          int bitrate, boolean dtx, boolean red, Result result);
    public static native int unpublish(long room, String sid, Result result);
    public static native int setLocalTrackMuted(long room, String sid, boolean muted, Result result);
    public static native long copyAsI420(long frame);
    public static native long retainFrame(long frame);
    /** Release one reference. Pass a borrowed sync fd for GPU work, or 0 sync kind for completed work. */
    public static native void releaseFrame(long frame, int syncKind, long value, long handle, int fd);
    /** Format, width, height, rotation, matrix, range, timestampUs, plane count, then per-plane strides. */
    public static native long[] frameInfo(long frame);
    /** Frame kind, path, handle, allocation ID, ready sync kind, value, handle and fd; null for CPU frames.
     * The hardware buffer and ready fd are borrowed while a frame reference is held. */
    public static native long[] nativeFrameInfo(long frame);
    /** Copies a CPU plane including stride padding while its frame is held. */
    public static native byte[] copyPlane(long frame, int index);
    /** Copies a CPU plane directly into a caller-provided direct ByteBuffer; returns byte count or -1. */
    public static native int copyPlaneInto(long frame, int index, ByteBuffer destination);
    public static native VideoFrameMetadata frameMetadata(long frame);
    public static native int sendPacket(long room, String topic, byte[] payload, boolean reliable, String[] destinations);
    public static native int sendText(long room, String topic, byte[] utf8);
    public static native int publishDtmf(long room, int code, String digit, String[] destinations);
    public static native int prepareCaptionAgent(long room);
    public static native int publishTranslatedAgentCaption(long room, String speaker, String track,
        String segment, String text, String language, boolean isFinal,
        boolean translated, String sourceText, String sourceLanguage);
    public static native int publishDataTrack(long room, String name, Result result);
    public static native int pushDataTrack(long track, byte[] data, boolean hasTimestamp, long timestamp);
    public static native String dataTrackSid(long track);
    public static native void unpublishDataTrack(long track);
    public static native void destroyDataTrack(long track);
    public static native int subscribeDataTrack(long room, String sid, int bufferSize,
                                              boolean hasTargetFps, double targetFps,
                                              int maxPartialFrames, Result result);
    /** Compare this ID to queued events while owning the stream. Never query a destroyed handle. */
    public static native long remoteDataTrackSubscriptionId(long stream);
    /** Requires a live stream handle and caller serialization with destroyRemoteDataTrack. */
    public static native boolean isRemoteDataTrackCurrent(long stream);
    public static native int setRemoteDataTrackPipelineOptions(long stream, int maxPartialFrames);
    public static native void closeRemoteDataTrack(long stream);
    public static native void destroyRemoteDataTrack(long stream);
    public static native int registerRpc(long room, String method);
    public static native int unregisterRpc(long room, String method);
    public static native int performRpcV2(long room, String destination, String method, byte[] payload, int timeoutMs, RpcResult result);
    public static native long capabilities();
    public static native int connectAsync(
        long room,
        String url,
        String token,
        int timeoutMs,
        boolean autoSubscribe,
        boolean allowInsecure,
        boolean signalingOnly,
        CohavoraKernelBridge.CompletionCallback completion);
    public static native int connectAsyncWithConfig(
        long room,
        String url,
        String token,
        int timeoutMs,
        boolean autoSubscribe,
        boolean allowInsecure,
        boolean signalingOnly,
        boolean adaptiveStream,
        boolean autoSubscribeDataTrack,
        RtcConfig rtcConfig,
        CohavoraKernelBridge.CompletionCallback completion);
    public static native int connectAsyncV2(
        long room,
        String url,
        String token,
        int timeoutMs,
        boolean autoSubscribe,
        boolean allowInsecure,
        boolean signalingOnly,
        boolean adaptiveStream,
        boolean autoSubscribeDataTrack,
        boolean enablePacketTrailer,
        RtcConfig rtcConfig,
        CohavoraKernelBridge.CompletionCallback completion);
    public static native long createEndpointTokenSource(
        long runtime,
        String url,
        String method,
        String headersJson,
        int timeoutMs,
        int cacheRefreshMarginS,
        boolean allowInsecureTransport);
    public static native int fetchTokenAsync(
        long tokenSource,
        String requestOptionsJson,
        TokenFetchResult callback);
    public static native int invalidateTokenSource(long tokenSource);
    public static native void destroyTokenSource(long tokenSource);
    public static native int configureRemoteMediaPlan(
        long room,
        int videoBudget,
        int defaultGridPageSize,
        int sidebarLimit,
        int coalesceWindowMs);
    public static native int updateRemoteMediaPlanBudget(
        long room,
        int videoBudget,
        int defaultGridPageSize,
        int sidebarLimit);
    public static native int submitViewportIntent(
        long room,
        long viewRevision,
        int layoutMode,
        int speakerLayout,
        int stageContent,
        int page,
        int pageSize,
        int stageWidth,
        int stageHeight,
        double devicePixelRatio,
        boolean remoteVideoEnabled,
        boolean windowVisible,
        boolean minimized,
        boolean speakingOnly,
        boolean localParticipantPresent,
        boolean localScreenSharePresent,
        int pinnedLocalTarget,
        String pinnedIdentity,
        String pinnedSid,
        int pinnedSource,
        String shareIdentity,
        String shareSid,
        boolean detachedShareActive,
        boolean detachedShareVisible,
        int detachedShareWidth,
        int detachedShareHeight,
        String detachedShareIdentity,
        String detachedShareSid);
}
