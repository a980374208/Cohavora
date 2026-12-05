// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

public final class UpdateManifestNative {
    static { CohavoraKernelBridge.nativeAbiTag(); }
    private UpdateManifestNative() {}

    /** Returns the authenticated UTF-8 payload, or null for a rejected manifest. */
    public static native byte[] authenticate(byte[] envelope, byte[] publicKey);
}
