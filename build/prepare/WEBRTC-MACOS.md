# Apple (`macos-arm64` / `ios-arm64` / `ios-arm64-simulator`) Native Architecture & Build Contract

Apple platforms (**macOS** and **iOS**) share a **pure C++ kernel + dual C11 ABI** architecture (`cohavora_kernel_rtc` + `cohavora_kernel_c` + `cohavora_business_c`). Both platforms build **without Qt or `tdesktop`** (`COHAVORA_BUILD_KERNEL_ONLY=ON`) and host native **Swift / AppKit / UIKit / Metal** UIs.

## 1. Presets & Toolchain

- **macOS (`macos-arm64`) — Pure Kernel + Dual C ABI**:
  - Configure preset: `kernel-macos-arm64-relwithdebinfo`
  - Build preset: `kernel-macos-arm64-relwithdebinfo` (`cohavora_kernel_rtc`, `cohavora_business_c`, `cohavora_kernel_c`)
  - vcpkg triplet: `arm64-osx`
- **iOS Device (`ios-arm64`) — Pure Kernel + Dual C ABI + ObjC++ Host**:
  - Configure preset: `kernel-ios-arm64`
  - Build preset: `kernel-ios-arm64` (`cohavora_kernel_rtc`, `cohavora_business_c`, `cohavora_kernel_c`, `cohavora_ios_host`)
  - vcpkg triplet: `arm64-ios` (`CMAKE_OSX_SYSROOT=iphoneos`)
- **iOS Simulator (`ios-arm64-simulator`) — Pure Kernel + Dual C ABI + ObjC++ Host**:
  - Configure preset: `kernel-ios-arm64-simulator`
  - Build preset: `kernel-ios-arm64-simulator` (`cohavora_kernel_rtc`, `cohavora_business_c`, `cohavora_kernel_c`, `cohavora_ios_host`)
  - vcpkg triplet: `arm64-ios-simulator` (`CMAKE_OSX_SYSROOT=iphonesimulator`)

Qt desktop meeting app builds are explicitly unsupported and fail-closed on Apple platforms.

## 2. Reviewed WebRTC SDK Profile Contract (`macos-arm64` / `ios-arm64` / `ios-arm64-simulator`)

Pass `-DCOHAVORA_WEBRTC_PACKAGE_PROFILE=<profile.json>` with:

```json
{
  "schema_version": 1,
  "package_id": "webrtc-<rev>-macos-arm64",
  "platform": "macos-arm64",
  "boringssl_prefix": "cohavora_bssl",
  "compile_definitions": [
    "RTC_ENABLE_H265",
    "WEBRTC_MAC_VIDEOTOOLBOX_BINDING=1"
  ],
  "configurations": {
    "Debug": {
      "library_sha256": "<64-hex>",
      "abi": { "stdlib": "libc++", "arch": "arm64", "rtti": true, "pic": true },
      "external_static_libraries": {}
    },
    "Release": {
      "library_sha256": "<64-hex>",
      "abi": { "stdlib": "libc++", "arch": "arm64", "rtti": true, "pic": true },
      "external_static_libraries": {}
    }
  }
}
```

For iOS (`ios-arm64` / `ios-arm64-simulator`), `compile_definitions` may be empty or contain `"RTC_ENABLE_H265"` and/or `"WEBRTC_IOS_VIDEOTOOLBOX_BINDING=1"`. Archives are resolved at `${WEBRTC_ROOT}/lib/<Debug|Release>/libwebrtc.a`.

## 3. Native Hook Registration & Video Frame Boundaries

Apple native Objective-C++ / Swift host glue registers platform implementations into `cohavora_kernel_rtc` at startup without pulling Objective-C / Metal / AppKit / UIKit headers into the shared core:
- **Audio Device & Routing**: `RegisterPlatformAudioDeviceHooks(...)` (`src/rtc/webrtc_manager.h`)
  - iOS uses `os_managed_routing = true` (`AVAudioSession` + `AudioDeviceIOS` / CallKit).
  - macOS uses CoreAudio HAL / AudioUnit via `select_default_device` or custom ADM.
- **Hardware Codecs (VideoToolbox)**: `RegisterPlatformVideoCodecHooks(...)` (`src/rtc/webrtc_manager.h`, `backend_name = "videotoolbox"`)
  - Explicit `"videotoolbox"` encoder preference fails closed if hardware creation or retirement fails (`EvaluateHardwareEncoderFailurePolicy`).
- **Zero-Copy Video Upload & Rendering**: `RegisterNativeVideoBufferFactory(LK_NATIVE_FRAME_METAL_CVPIXELBUFFER, ...)` (`src/rtc/video_frame.h`) + `COHAVORA_PIXEL_FORMAT_NATIVE` (`src/kernel_c/cohavora_kernel_c.h`)
  - Uses `CVPixelBuffer` (`LK_NATIVE_FRAME_METAL_CVPIXELBUFFER`) paired with `MTLSharedEvent` (`LK_NATIVE_SYNC_METAL_SHARED_EVENT`), bounded by `NativeFrameBudgetForPath`.
  - Apple presentation uses Metal (`CAMetalLayer`) natively in Swift/ObjC++.
- **Business Logic**: Swift imports `CohavoraKernelC` (`src/kernel_c/module.modulemap`) and `CohavoraBusinessC` (`src/business_c/module.modulemap`). Hot-path remote audio recording attaches directly in C via `cohavora_room_attach_recorder`.

## 4. Per-Platform E2EE Admission

An E2EE overlay for `macos-arm64`, `ios-arm64`, or `ios-arm64-simulator` requires matching `"platform"` AND `"admission_status": "verified"` in its reviewed profile after passing behavioral encrypt/decrypt, key-ratchet, and `media-guard` fail-closed verification on Apple Silicon / iOS hardware (SHA-256 fingerprint pass alone does not admit the platform).
