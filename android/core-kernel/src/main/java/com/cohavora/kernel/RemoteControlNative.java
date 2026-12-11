// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

/** Owner-queue-only bridge. Callbacks run synchronously during a native call. */
public final class RemoteControlNative {
    public interface Host {
        boolean send(String peer, byte[] wire);
        boolean peerCurrent(String peer, long generation, long incarnation);
        String newId();
        void project(int state, int reason, String peer, String grant, String track,
                     int width, int height, long inputEpoch, boolean paused, boolean hosting);
    }

    public static final int INPUT_MOVE = 0;
    public static final int INPUT_BUTTON = 1;
    public static final int INPUT_WHEEL = 2;
    public static final int INPUT_KEY = 3;

    public static final int KEYS_UNAVAILABLE = 0;
    public static final int KEYS_WINDOWS_SET1 = 1;
    public static final int KEYS_LINUX_EVDEV_OFFSET8 = 2;
    public static final int KEYS_POINTER_ONLY = 3;
    public static final int KEYS_USB_HID = 4;

    public static final int SHAPER_ITEM_STRIDE = 7;

    static { CohavoraKernelBridge.nativeAbiTag(); }
    private RemoteControlNative() {}

    public static native long create(Host host);
    public static native void destroy(long handle);
    public static native void request(long handle, Host host, String peer, long generation, long incarnation,
                                      String track, long now);
    public static native void receive(long handle, Host host, String peer, long generation, long incarnation,
                                      byte[] wire, long now);
    public static native void activate(long handle, Host host, String grant, long now);
    public static native void pause(long handle, Host host, String grant, boolean paused, long now);
    public static native void click(long handle, Host host, String grant, long inputEpoch,
                                    int x, int y, int button, long now);
    public static native void scroll(long handle, Host host, String grant, long inputEpoch,
                                     int x, int y, int delta, long now);
    public static native void input(long handle, Host host, String grant, long inputEpoch,
                                    int kind, int x, int y, int code,
                                    boolean down, boolean extended, int keyEncoding, long now);
    public static native void tick(long handle, Host host, long now);
    public static native void stop(long handle, Host host);

    public static native long shaperCreate();
    public static native void shaperDestroy(long shaperHandle);
    public static native void shaperReset(long shaperHandle);
    public static native int[] shaperOffer(long shaperHandle,
                                           int kind, int x, int y, int code,
                                           boolean down, boolean extended, int keyEncoding,
                                           long nowMs, boolean softBackpressure);
    public static native int[] shaperFlush(long shaperHandle, long nowMs, boolean softBackpressure);
}
