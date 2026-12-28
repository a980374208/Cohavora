# HarmonyOS NEXT (`ohos-arm64` / `ohos-x86_64`) Native Architecture & Build Contract

HarmonyOS NEXT / OpenHarmony (API 12+) shares the **pure C++20 kernel + dual C11 ABI** architecture (`cohavora_kernel_rtc` + `cohavora_kernel_c` + `cohavora_business_c`) without Qt or `tdesktop` (`COHAVORA_BUILD_KERNEL_ONLY=ON`). The future DevEco Studio ArkTS / ArkUI client binds through an ultra-thin NAPI glue layer calling the dual C11 ABIs directly.

## 1. Presets & Toolchain

- **HarmonyOS Device (`ohos-arm64`) — Pure Kernel + Dual C ABI**:
  - Configure preset: `kernel-ohos-arm64` (`OHOS_ARCH=arm64-v8a`, `OHOS_STL=c++_shared`, `VCPKG_TARGET_TRIPLET=arm64-ohos`)
  - Build preset: `kernel-ohos-arm64` (`cohavora_kernel_rtc`, `cohavora_business_c`, `cohavora_kernel_c`)
- **HarmonyOS Simulator (`ohos-x86_64`) — Pure Kernel + Dual C ABI**:
  - Configure preset: `kernel-ohos-x86_64` (`OHOS_ARCH=x86_64`, `OHOS_STL=c++_shared`, `VCPKG_TARGET_TRIPLET=x64-ohos`)
  - Build preset: `kernel-ohos-x86_64` (`cohavora_kernel_rtc`, `cohavora_business_c`, `cohavora_kernel_c`)

Both presets chainload `$env{OHOS_SDK_NATIVE}/build/cmake/ohos.toolchain.cmake` through vcpkg (`$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake`) and search `${DEPS_DIR}/webrtc-ohos-arm64` or `${DEPS_DIR}/webrtc-ohos-x86_64` when `WEBRTC_ROOT` is not overridden.

To fetch and verify the prebuilt HarmonyOS NEXT WebRTC SDKs from the pinned Release (`webrtc-m144-cohavora-bssl-dual-v5`, metadata in `webrtc-ohos-arm64-package.json` and `webrtc-ohos-x86_64-package.json`):

```powershell
python build/prepare/prepare.py --ohos-webrtc-only
# Or per-architecture:
python build/prepare/prepare.py --ohos-arm64-webrtc-only
python build/prepare/prepare.py --ohos-x86_64-webrtc-only
```

Qt desktop meeting app builds are explicitly unsupported and fail closed on HarmonyOS (`COHAVORA_BUILD_MEETING_APP=OFF` by default; forcing `ON` emits `FATAL_ERROR`).

The pinned `webrtc-m144-cohavora-bssl-dual-v5` archives are built with `enable_libaom=false` (plus `0004-ohos-gate-libaom-av1-encoder-adapter.patch` so `//BUILD.gn` gates `video_encoder_factory_template_libaom_av1_adapter` behind `enable_libaom`) to omit the CPU AV1 software encoder on mobile while keeping `dav1d` AV1 software decoding enabled (pass `--enable-libaom` when rebuilding locally to opt back in). CMake detects `enable_libaom = false` in `metadata/build/{Debug,Release}/args.gn` (failing closed on Debug/Release mismatch) and automatically defines `COHAVORA_DISABLE_LIBAOM_AV1_ENCODER=1` for `cohavora_kernel_rtc`.

## 2. Reviewed WebRTC SDK Profile Contract (`ohos-arm64` / `ohos-x86_64`)

Pass `-DCOHAVORA_WEBRTC_PACKAGE_PROFILE=<profile.json>` with musl libc + LLVM `libc++` (`cohavora_bssl` BoringSSL symbol prefix):

```json
{
  "schema_version": 1,
  "package_id": "webrtc-<rev>-ohos-arm64",
  "platform": "ohos-arm64",
  "boringssl_prefix": "cohavora_bssl",
  "compile_definitions": [
    "RTC_ENABLE_H265",
    "WEBRTC_OHOS_AVCODEC_BINDING=1"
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

For `ohos-x86_64` simulator builds, set `"platform": "ohos-x86_64"` and `"arch": "x86_64"`. `compile_definitions` may contain 0..2 entries (`"RTC_ENABLE_H265"` and/or `"WEBRTC_OHOS_AVCODEC_BINDING=1"`). Archives resolve to `${WEBRTC_ROOT}/lib/<Debug|Release>/libwebrtc.a`, with headers/generated files under `prefix/<Config>` and `generated/<Config>`.

## 3. Native Hook Registration & Video Frame Boundaries

When DevEco Studio NDK sources are added, the HarmonyOS native plugin registers platform implementations into `cohavora_kernel_rtc` without introducing OHOS SDK headers into shared core targets:
- **Audio Device & Routing (`OHAudio`)**: `RegisterPlatformAudioDeviceHooks(...)` (`src/rtc/webrtc_manager.h`, `os_managed_routing = true` by default when `__OHOS__` is defined so desktop PulseAudio/ALSA index-0 fallback is never executed).
- **Hardware Codecs (`AVCodec`)**: `RegisterPlatformVideoCodecHooks(...)` (`backend_name = "ohos_avcodec"`). C ABI queries `COHAVORA_CAP_HW_OHOS_AVCODEC` / `cohavora_video_encoder_capabilities::{ohos_avcodec_h264, ohos_avcodec_h265}`, and explicit `"ohos_avcodec"` fails closed if creation or retirement fails (`EvaluateHardwareEncoderFailurePolicy`).
- **Zero-Copy Video Upload & Rendering**: `RegisterNativeVideoBufferFactory(LK_NATIVE_FRAME_OHOS_NATIVEBUFFER, ...)` (`src/rtc/video_frame.h`) + `COHAVORA_PIXEL_FORMAT_NATIVE` (`src/kernel_c/cohavora_kernel_c.h`). Uses `OH_NativeBuffer*` / `OHNativeWindowBuffer*` (`LK_NATIVE_FRAME_OHOS_NATIVEBUFFER`) paired with `fenceFd` (`LK_NATIVE_SYNC_POSIX_SYNC_FD`) or `LK_NATIVE_SYNC_EGL_SYNC` / `LK_NATIVE_SYNC_NONE`, bounded by `NativeFrameBudgetForPath`.
- **NAPI -> Dual C11 ABI**: `ohos/` NAPI module links `cohavora_kernel_c` and `cohavora_business_c` (`cohavora_room_attach_recorder` attaches hot-path recording directly in C).

## 4. Per-Platform E2EE Admission

An E2EE overlay for `ohos-arm64` or `ohos-x86_64` requires matching `"platform"` AND `"admission_status": "verified"` in its reviewed profile after passing behavioral encrypt/decrypt, key-ratchet, and `media-guard` fail-closed verification on HarmonyOS NEXT (SHA-256 verification alone remains fail-closed while `"unverified"`).
