-keep class com.cohavora.kernel.CohavoraKernelBridge { *; }
-keep class com.cohavora.kernel.UpdateManifestNative { *; }
-keep class com.cohavora.kernel.AuthRequestPolicyNative { *; }
-keep class com.cohavora.kernel.AccountScopeNative { *; }
-keep class com.cohavora.kernel.CallInviteNative { *; }
-keep class com.cohavora.kernel.ChatAttachmentNative { *; }
-keep class com.cohavora.kernel.LocalMeetingRecorderNative { *; }
-keep class com.cohavora.kernel.DeviceCheckNative { *; }
-keep class com.cohavora.kernel.MeetingCatalogNative { *; }
-keep class com.cohavora.kernel.PresenceWatchNative { *; }
-keep class com.cohavora.kernel.UserEventRetryNative { *; }
-keep class com.cohavora.kernel.GuildPolicyNative { *; }
-keep interface com.cohavora.kernel.CohavoraKernelBridge$* { *; }
-keep class * implements com.cohavora.kernel.CohavoraKernelBridge$TlsVerifier {
    boolean verifyServerChain(java.lang.String, byte[][]);
}
-keep class * implements com.cohavora.kernel.CohavoraKernelBridge$CompletionCallback {
    void onComplete(int, java.lang.String);
}
-keep class * implements com.cohavora.kernel.CohavoraKernelBridge$RoomListener {
    void onConnectionStateChanged(int);
    void onConnected();
    void onDisconnected(int, java.lang.String);
    void onReconnecting();
    void onReconnected();
    void onError(int, java.lang.String);
}
-keep class * implements com.cohavora.kernel.CohavoraKernelBridge$WhiteboardListener {
    void onProjection(long, int, boolean, boolean, boolean, java.lang.String, java.lang.String, java.lang.String, java.lang.String, long, long, java.lang.String);
    void onCommandRejected(java.lang.String);
}

-keep class com.cohavora.kernel.KernelV1 { *; }
-keep class com.cohavora.kernel.RemoteControlNative { *; }
-keep interface com.cohavora.kernel.RemoteControlNative$Host { *; }
-keep class * implements com.cohavora.kernel.RemoteControlNative$Host {
    public <methods>;
}
-keep class com.cohavora.kernel.KernelV1$** { *; }
-keep interface com.cohavora.kernel.KernelV1$** { *; }
-keep class * implements com.cohavora.kernel.KernelV1$Events { *; }
-keep class * implements com.cohavora.kernel.KernelV1$Result {
    void onResult(int, int, java.lang.String, long, byte[], java.lang.String);
}
-keep class com.cohavora.kernel.AndroidTlsTrustBridge { *; }
-keep class com.cohavora.kernel.MediaIntentNative { *; }
-keep class com.cohavora.kernel.SessionLifecycleNative { *; }
-keep class com.cohavora.kernel.AutomationWsBridge { *; }
-keep interface com.cohavora.kernel.AutomationWsBridge$RequestCallback { *; }
-keep class * implements com.cohavora.kernel.AutomationWsBridge$RequestCallback {
    void onRequest(long, java.lang.String, java.lang.String);
}
