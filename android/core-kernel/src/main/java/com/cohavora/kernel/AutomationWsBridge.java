// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

public final class AutomationWsBridge {
    static {
        CohavoraKernelBridge.nativeAbiTag();
    }

    public interface RequestCallback {
        void onRequest(long requestHandle, String requestType, String requestDataJson);
    }

    private AutomationWsBridge() {}

    public static native boolean nativeIsSupported();

    public static native long nativeCreate();

    public static native int nativeStart(
        long handle,
        int port,
        String secret,
        String readyFilePath,
        RequestCallback callback);

    public static native int nativeCompleteRequest(
        long requestHandle,
        boolean ok,
        int statusCode,
        String comment,
        String responseDataJson);

    public static native int nativeBoundPort(long handle);

    public static native int nativePublishEvent(
        long handle,
        int subscriptionBit,
        String eventType,
        String eventDataJson);

    public static native void nativeStop(long handle);

    public static native void nativeDestroy(long handle);

    public static boolean isSupported() {
        return nativeIsSupported();
    }

    public static long create() {
        return nativeCreate();
    }

    public static int start(
        long handle,
        int port,
        String secret,
        String readyFilePath,
        RequestCallback callback) {
        return nativeStart(handle, port, secret, readyFilePath, callback);
    }

    public static int completeRequest(
        long requestHandle,
        boolean ok,
        int statusCode,
        String comment,
        String responseDataJson) {
        return nativeCompleteRequest(requestHandle, ok, statusCode, comment, responseDataJson);
    }

    public static int boundPort(long handle) {
        return nativeBoundPort(handle);
    }

    public static int publishEvent(
        long handle,
        int subscriptionBit,
        String eventType,
        String eventDataJson) {
        return nativePublishEvent(handle, subscriptionBit, eventType, eventDataJson);
    }

    public static void stop(long handle) {
        nativeStop(handle);
    }

    public static void destroy(long handle) {
        nativeDestroy(handle);
    }
}
