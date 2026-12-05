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
    public static native void tick(long handle, Host host, long now);
    public static native void stop(long handle, Host host);
}
