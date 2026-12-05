package com.cohavora.kernel;

public final class UpdateManifestNative {
    static { CohavoraKernelBridge.nativeAbiTag(); }
    private UpdateManifestNative() {}

    /** Returns the authenticated UTF-8 payload, or null for a rejected manifest. */
    public static native byte[] authenticate(byte[] envelope, byte[] publicKey);
}
