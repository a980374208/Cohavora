package com.cohavora.kernel;

import java.nio.ByteBuffer;

/** v1-rc. Serialize operations with destruction on the host queue. */
public final class KernelV1 {
    static {
        if (!"v1-rc".equals(CohavoraKernelBridge.nativeAbiTag())) {
            throw new UnsatisfiedLinkError("Kernel ABI v1-rc required");
        }
    }
    private KernelV1() {}

    public interface Events extends CohavoraKernelBridge.RoomListener {
        void onSubscribed(String participant, String sid, int kind, int source);
        void onUnsubscribed(String participant, String sid, int kind);
        /** Takes ownership of one frame reference. Release it after the last consumer finishes. */
        void onVideo(String participant, String sid, long frame);
        void onAudio(String participant, String sid, short[] pcm, int sampleRate, int channels);
        void onPacket(String participant, String topic, byte[] payload);
        void onText(String participant, String topic, String streamId, byte[] utf8);
        void onDataTrack(String participant, String sid, String name, boolean encrypted);
        void onDataTrackRemoved(String participant, String sid);
        void onEncryption(String participant, String sid, int state);
        RpcReply onRpc(String requestId, String caller, String method, byte[] payload, long timeoutMs);
    }
    public static final class RpcReply {
        public final int errorCode;
        public final String errorMessage;
        public final byte[] payload;

        private RpcReply(int code, String message, byte[] data) {
            errorCode = code;
            errorMessage = message;
            payload = data;
        }
        public static RpcReply success(byte[] payload) {
            return new RpcReply(0, null, payload);
        }
        public static RpcReply failure(int code, String message) {
            if (code == 0) throw new IllegalArgumentException("RPC error code must be nonzero");
            return new RpcReply(code, message, null);
        }
    }
    /** track is owned by the receiver on successful DataTrack publication. */
    public interface Result {
        void onResult(int status, int rpcError, String sid, long track, byte[] payload, String detail);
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
    public static native int setEncoder(String preference);
    public static native String getEncoder();
    public static native boolean hasE2ee();
    public static native int enableE2ee(long room, int type, byte[] key, int index, int ringSize, boolean shared);
    public static native int setKey(long room, byte[] key, int index);
    public static native int ratchetKey(long room, int index, byte[] output32);
    /** Backend, enabled, encryption type, policy revision, install epoch, active and protected track counts. */
    public static native long[] encryptionStatus(long room);
    public static native long createVideo(long runtime, int width, int height);
    public static native long createAudio(long runtime, int rate, int channels, int queueMs);
    public static native void destroyVideo(long source);
    public static native void destroyAudio(long source);
    /** Each plane must be a direct buffer sliced at its first pixel. Strides are in bytes. */
    public static native int pushVideo(long source, int format, int width, int height, int rotation,
                                       long timestampUs, ByteBuffer[] planes, int[] strides);
    public static native int pushAudio(long source, short[] samples, int rate, int channels, int timeoutMs);
    public static native int publishVideo(long room, long source, int kind, String name, String codec,
                                          boolean simulcast, Result result);
    public static native int publishAudio(long room, long source, int kind, String name, String codec,
                                          int bitrate, boolean dtx, boolean red, Result result);
    public static native int unpublish(long room, String sid, Result result);
    public static native long retainFrame(long frame);
    /** Release one retained reference. Use syncKind 0 for immediate retirement. */
    public static native void releaseFrame(long frame, int syncKind, long value, long handle, int fd);
    /** Format, width, height, rotation, matrix, range, timestampUs, plane count, then per-plane strides. */
    public static native long[] frameInfo(long frame);
    /** Frame kind, path, handle, allocation ID, ready sync kind, value, handle and fd; null for CPU frames. */
    public static native long[] nativeFrameInfo(long frame);
    /** Copies a CPU plane including stride padding while its frame is held. */
    public static native byte[] copyPlane(long frame, int index);
    public static native int sendPacket(long room, String topic, byte[] payload, boolean reliable, String[] destinations);
    public static native int sendText(long room, String topic, byte[] utf8);
    public static native int publishDataTrack(long room, String name, Result result);
    public static native int pushDataTrack(long track, byte[] data, boolean hasTimestamp, long timestamp);
    public static native String dataTrackSid(long track);
    public static native void unpublishDataTrack(long track);
    public static native void destroyDataTrack(long track);
    public static native int registerRpc(long room, String method);
    public static native int unregisterRpc(long room, String method);
    public static native int performRpc(long room, String destination, String method, byte[] payload, int timeoutMs, Result result);
}
