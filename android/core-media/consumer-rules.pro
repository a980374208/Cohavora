-keep class com.cohavora.core.media.NativeSurfaceRendererBridge {
    native <methods>;
    *;
}
-keep class org.vosk.LibVosk { *; }
-keep class com.sun.jna.* { *; }
-keepclassmembers class * extends com.sun.jna.* { public *; }
-dontwarn java.awt.**
