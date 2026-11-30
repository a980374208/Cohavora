# macOS Desktop (`macos-arm64`) Independent Build & Acceptance Milestone

`macos-arm64` is tracked as an **independent desktop milestone** separate from `ios-arm64` and `linux-x86_64`.

## 1. Presets & Toolchain

- **Headless Kernel + C ABI**:
  - Configure preset: `kernel-macos-arm64-relwithdebinfo`
  - Build preset: `kernel-macos-arm64-relwithdebinfo` (`cohavora_kernel`, `cohavora_kernel_c`)
  - vcpkg triplet: `arm64-osx`
- **Full Desktop Meeting App (`Qt + tdesktop`)**:
  - Configure preset: `macos-arm64-desktop-relwithdebinfo`
  - Build preset: `macos-arm64-desktop-relwithdebinfo` (`cohavora_app`)
  - Requires `QT_ROOT` pointing to the macOS arm64 Qt installation and a reviewed `macos-arm64` WebRTC package profile.

## 2. Reviewed WebRTC SDK Profile Contract (`macos-arm64`)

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

Archives are resolved at `${WEBRTC_ROOT}/lib/<Debug|Release>/libwebrtc.a`.

## 3. Native Media & Video Adapter Boundaries

macOS desktop capture and GPU frame paths implement the interfaces declared in:
- [`src/media/macos/macos_media_adapter.h`](../../src/media/macos/macos_media_adapter.h)
- [`src/render/api/render_native_frame_contract.h`](../../src/render/api/render_native_frame_contract.h)

Platform mapping:
- Audio: CoreAudio HAL / AudioUnit (`IMacOsAudioAdapter`)
- Camera / Screen Capture: AVFoundation / ScreenCaptureKit -> `CVPixelBuffer` (`LK_NATIVE_FRAME_METAL_CVPIXELBUFFER` + `LK_NATIVE_SYNC_METAL_SHARED_EVENT`, bounded by `NativeFrameBudgetForPath`)
- Hardware Codecs: VideoToolbox (`videotoolbox` explicit preference must never silently fall back when explicit hardware fails or retirement fails)
- Presentation: Metal surface zero-copy import with bounded worker `I420` fallback

## 4. Per-Platform E2EE Admission

An E2EE overlay for `macos-arm64` requires `"platform": "macos-arm64"` AND `"admission_status": "verified"` in its reviewed profile after passing behavioral encrypt/decrypt, key-ratchet, and `media-guard` fail-closed verification on an Apple Silicon host (SHA-256 fingerprint pass alone does not admit the platform).

## 5. Current Host Verification Status

| Gate | Status | Notes |
|---|---|---|
| CMake preset & profile validation contract | Verified (Windows host + `cmake --list-presets` / `e2ee_platform_admission_gate_test`) | Syntax and fail-closed admission rules verified |
| Darwin arm64 Qt import module | PASS on Windows with a CMake package fixture | Configure and generate requested Qt 5.15.18 Core, Gui, Widgets, Svg and Network and created the application runtime targets. The fixture supplied package metadata only. Configure against an actual macOS Qt installation and launch with Cocoa on Apple Silicon remain pending. |
| `kernel-macos-arm64-relwithdebinfo` build & CTest | `NOT_RUN` | Requires macOS host, `arm64-osx` vcpkg deps, and Apple Silicon `libwebrtc.a` |
| `macos-arm64-desktop-relwithdebinfo` app link & VideoToolbox/Metal/E2EE runtime | `NOT_RUN` | Requires macOS host, Qt, and Apple Silicon hardware |
