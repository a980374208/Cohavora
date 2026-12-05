package com.cohavora.kernel;

public final class AuthRequestPolicyNative {
    static { CohavoraKernelBridge.nativeAbiTag(); }
    private AuthRequestPolicyNative() {}

    public static native int classifyCredentialRejection(int businessCode);
    public static native boolean canRetryWithoutResponse(String path);
}
