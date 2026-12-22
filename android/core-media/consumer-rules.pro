-keep class com.cohavora.core.media.NativeSurfaceRendererBridge {
    native <methods>;
    *;
}
-keep class com.cohavora.kernel.OfflineAsrNative {
    native <methods>;
    *;
}
-keep interface com.cohavora.kernel.OfflineAsrNative$CaptionListener { *; }
