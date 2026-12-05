// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

/** Evaluates the same pre-join verification window as the desktop host. */
public final class DeviceCheckNative {
    static {
        CohavoraKernelBridge.nativeAbiTag();
    }

    private DeviceCheckNative() {}

    public static native int evaluate(int observation, long ageMs, boolean sameDevice, boolean available);
}
