<div align="center">

# Cohavora

**A Native C++20 & WebRTC Cross-Platform Video Conferencing Client and Real-Time Communication Kernel**

Built for **LiveKit** self-hosted media servers and **[cohavora-server](https://github.com/a980374208/cohavora-server)** business backends — zero Electron bloat, unified C++20 core, hardware-accelerated pipelines, and a built-in AI collaboration assistant.

> **Why Cohavora instead of web clients, Jitsi, or Zoom?**  
> Get **native C++ desktop responsiveness & low memory footprint**, **full self-hosted LiveKit ownership (privacy-first, E2EE)**, and **built-in meeting assistant & collaboration tools** — without shipping a whole Chromium browser.

[English](README.md) · [简体中文](docs/README_zh_CN.md)

[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![Platforms](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#client-platforms-built-on-the-kernel)

</div>

---

### Demo Video & Multi-Platform Previews

https://github.com/user-attachments/assets/6aff8962-56ee-42f7-82fc-5b1481c3d747

![Cohavora multi-platform workspace with glass themes, AI Copilot, and live ASR captions](docs/assets/preview-workspace.jpg)
*Multi-platform workspace preview: Android dark glass theme, Windows desktop starlight glass theme with AI Copilot & live speech transcription, and HarmonyOS NEXT home screen.*

![Cohavora 100+ stream gallery view with live telemetry across Android, Windows, and HarmonyOS NEXT](docs/assets/preview-meeting-telemetry.jpg)
*Live multi-platform meeting & telemetry preview: Android, Windows (103-participant gallery + Meeting Telemetry Live), and HarmonyOS NEXT.*

---

## 3-Step Self-Hosted / LiveKit Quick Start

1. **Install or build the client**: Download prebuilt packages from **[Releases](https://github.com/a980374208/Cohavora/releases)** (Windows x64 `.exe`, Ubuntu 22.04+ / 24.04 `.deb` & `.tar.xz`, Android arm64 `.apk`, HarmonyOS NEXT arm64 `.hap`, each with its own `<artifact>-sha256sums.txt`) *(or build from source via [docs/guides/BUILD.md](docs/guides/BUILD.md))*.
2. **Prepare a LiveKit server** *(self-hosted or cloud)*: deploy LiveKit and the optional business backend with Docker Compose via [cohavora-server](https://github.com/a980374208/cohavora-server) ([`deployments/docker-compose.yml`](https://github.com/a980374208/cohavora-server/blob/main/deployments/docker-compose.yml)).
3. **Join in 30 seconds**: Open Cohavora → **Guest Access** → **Join Meeting** → expand **Advanced LiveKit Connection** → paste your `wss://...` URL and room JWT ([details](docs/guides/BUILD.md#joining-your-first-meeting)).

---

## Cohavora vs. Web / Electron / Commercial Clients

| Dimension | **Cohavora** | **Browser / Electron Clients** (e.g. Jitsi Web / wrapped apps) | **Commercial SaaS** (e.g. Zoom / Teams) |
| --- | --- | --- | --- |
| **Runtime & Memory** | Native **C++20 + Qt** (no Chromium) · ~87 MiB idle/settled private memory on Win11 (~815 MiB & ~1.8% CPU in 100+ stream gallery) | Bundles or runs inside full browser engine (typically higher RAM & CPU overhead) | Proprietary client; resource usage varies by platform |
| **Installer / Binary Size** | ~21.5 MiB Windows x64 Inno Setup installer (`lzma2/ultra64`; ~68 MiB single-file static `Cohavora.exe`) | Often large Electron bundles when shipped as desktop apps | Varies |
| **Self-Hosting & Privacy** | **Self-hosted LiveKit & Cohavora Server**, fail-closed E2EE (`FrameCryptor`), no forced vendor cloud | Depends on product (Jitsi supports self-hosting) | Mostly cloud-hosted, vendor-locked |
| **Built-in Assistant & Collaboration** | Streaming ASR captions, AI Copilot, whiteboard, remote control, local WAV recording | Usually plugins or external bots | Often paid add-ons / enterprise tiers |
| **Cross-Platform Shared Core** | Single C++20 core across **Windows / Linux / Android / HarmonyOS** (Apple skeletons reserved) | Shared via Web UI | Separate native/web codebases |

> **Current known limits**: **Windows** currently ships unsigned community installers (`Cohavora-<version>-windows-x64-unsigned-Setup.exe`, built on public GitHub Actions; verify its `-sha256sums.txt` before running) while **SignPath Foundation** Authenticode approval is pending (in-app auto-updates enforce `WinVerifyTrust` and activate once public signing is enabled); **Ubuntu 22.04+ / 24.04** full-UI `.deb` / `.tar.xz` packages are now built via CI, while Linux long-soak tuning and a few platform gaps (raw X11 screen capture, controlled-side remote input injection, Linux E2EE Required) remain in progress; **macOS and iOS** currently contain only pure C++20 kernel / dual C11 ABI and host skeletons (no full client UI or device adaptation yet).

---

## Why Cohavora?

Most open-source conferencing clients wrap a browser in Electron or leave desktop and mobile SDKs fragmented across unrelated codebases. **Cohavora** takes a native-first approach:

- **🚀 True Native Performance (Zero Electron)**: Desktop runs on **C++20 + Qt 6.11** on Windows and optional Linux (Qt6 QRhi/QSB full-window dynamic glass themes, 40%–100% adjustable panel opacity, statically linked DX11 / OpenGL renderers keeping the C ABI boundary, native DWM frameless windows, non-blocking `WindowModal` dialogs, modeless single-instance settings, and native language endonyms across all language selectors) with pinned **Qt 5.15** on Ubuntu 22.04+ / 24.04; mobile runs on **Jetpack Compose** (Android) and **ArkTS / ArkUI** (HarmonyOS NEXT), with **C11 ABI + Swift modulemap** skeletons reserved for Apple platforms.
- **🧠 Shared C++20 Core & Dual C11 ABI (v4 / v1)**: `cohavora_kernel_rtc` + `cohavora_business_core` own WebRTC/LiveKit sessions, `Session Strand` serialized dispatch, reconnect state machines, E2EE, whiteboard/remote-control state, unified moderation authority matrix, Copilot/ASR, and update verification — exposed via **Dual C11 ABIs** (`cohavora_kernel_c` **v4** with `#pragma pack(push, 8)` zero-copy Direct-Buffer hot views and FlatBuffers `CHV4` events, `cohavora_business_c` **v1**), JNI, and HarmonyOS NAPI, backed by Protobuf `LITE_RUNTIME` + Arena, `yyjson`, `PFFFT`, and optional `mimalloc`, with **no duplicated platform state machines** (enforced by static contract gates).
- **🎥 Hardware-First Media, Zero-Copy & AI A/V Effects**: Uses custom [WebRTC hardware-encoder builds](https://github.com/a980374208/webrtc_hardEncoder) (NVENC / Intel QSV / AMD AMF / Android & HarmonyOS native codecs), a unified 4D video publish policy (`Codec / Encoding / Layering / Backup`) with SVC and concurrent hardware-encoder budget governance, a Windows shared D3D11 zero-copy pipeline (WGC/MF camera, D3D11VA H.264/H.265/VP9/AV1 hardware decode with automatic multi-spatial SVC fallback, and rotated-display self-excluding screen share), cross-platform static-frame screen-share throttling (`Active → 3 fps → 1 fps`), independent system-audio tracks, built-in quantized INT8 **GTCRN** neural audio denoising, and a fault-circuit-breaking GPU video effects pipeline (MediaPipe V2 478-point dual-face semantic beauty/reshaping, halo-free blur, **fail-closed Virtual Background Privacy Shield**, and Ed25519-signed on-demand `mmap` model packs).
- **🤖 AI-Native Collaboration & Custom Glass Themes**: Supports streaming ASR live floating captions & real-time translation (OpenAI Realtime, DashScope, Volcengine SAUC, plus optional offline **Sherpa-ONNX** / **Vosk**), multimodal AI Copilot with in-meeting tool calling and a shared C++ follow-up suggestion engine, automated meeting minutes, multi-page vector whiteboard (STR R-Tree spatial index), shared annotation, remote control (local-input priority arbitration + Windows privileged system-key filtering), danmaku/polls, pure-C++ 48 kHz WAV local recording, and unified full-window glass themes with an offline [Web Theme Designer](web/theme_designer/README.md) (`.cohatheme` / `cohatheme1:`).
- **🛡️ Fail-Closed Security & Verified Multi-Platform Updates**: Enforces fail-closed room-level E2EE (`FrameCryptor`), HTTPS-only endpoints by default (with an opt-in login HTTP debug toggle defaulting to off, and `Release` builds forcibly stripping debug options and `LIVEKIT_UIA_*` overrides), `COHARCH2` (`AES-256-GCM` + OS Keystore) local archive encryption with opt-in encrypted meeting history (default off), a unified cross-platform moderation authority matrix, explicit session authorization for Copilot account-read tools, plugin signature verification (Windows Authenticode / macOS Team ID / fail-closed on non-macOS POSIX), Android `InternalIntentAuth` & HarmonyOS external-Want auto-join guards, dangerous attachment direct-open blocking, compile-time log redaction, default binary hardening (`CFG` / `CET` / `ASLR` / `NX` / `RELRO` / `FORTIFY_SOURCE`), and shared-core Ed25519 signed update manifests with anti-rollback watermarks (`UpdateService`), Windows `WinVerifyTrust` + `"SignPath Foundation"` publisher pinning, Ubuntu 22.04 / 24.04 DEB, Android APK, and HarmonyOS strict pre-CD HAP verification.
- **🔌 Standalone LiveKit or Full Enterprise Suite**: Join any LiveKit room in 30 seconds via WebSocket URL + JWT (guest mode), or connect to [cohavora-server](https://github.com/a980374208/cohavora-server) for accounts, org-tree contacts, scheduled meetings (with meeting password support), 1-on-1 push-wake calls (FCM / MiPush), and enforced room-level E2EE.

---

## Shared Kernel Layer (Core Foundation)

Cohavora extracts all real-time communication and meeting business logic into a **UI-agnostic pure C++20 kernel** (`cohavora_kernel_rtc` + `cohavora_business_core`), exposing stable **dual C11 ABIs** (`cohavora_kernel_c` v4 + `cohavora_business_c` v1, plus `cohavora_media_effect_c`) as well as `cohavora_kernel_jni` and `cohavora_ohos_napi` bridges. Platform clients only handle native UI rendering and OS media capture/presentation without duplicating protocol or session state machines.

- **What lives in the kernel**: WebRTC media transport, LiveKit signaling & region/reconnect state machines, `Session Strand` serialized callback dispatch, fail-closed room-level E2EE & key handling, unified moderation authority matrix, collaborative whiteboard & remote-control state, AI Copilot / follow-up suggestions / streaming ASR / real-time translation / meeting minutes, 48 kHz pure-C++ WAV local recording, Ed25519 update manifest verification, and business account/org-tree/1v1 call orchestration.
- **Standalone SDK build** — Set `-DCOHAVORA_BUILD_KERNEL_ONLY=ON` to build the pure C++20 kernel and dual C11 ABI libraries (plus JNI / OHOS NAPI / iOS host targets in their respective Dev & Release `kernel-*` presets) without Qt. This mode disables the CLI samples even if you request them.
- **CLI samples** — Configure with `-DCOHAVORA_BUILD_KERNEL_ONLY=OFF -DCOHAVORA_BUILD_SAMPLES=ON`, then explicitly build `simple_room` / `simple_rpc` (and `cohavora_media_broadcaster` on Windows). The `windows-x64` configure preset enables samples by default, while its build preset targets `cohavora_app` only.
- **Key entry points**: [C11 Kernel ABI v4](src/kernel_c/cohavora_kernel_c.h) · [C11 Business ABI v1](src/business_c/cohavora_business_c.h) · [Media Effects C ABI](src/kernel_c/cohavora_media_effect_c.h) · [Meeting Coordinator](src/core/meeting_coordinator.cpp) · [JNI Bridge](src/kernel_jni/) · [HarmonyOS NAPI Bridge](src/kernel_ohos_napi/) · [Kernel Build Presets](docs/guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios)

```mermaid
flowchart LR
    A["Network & WebRTC Callbacks"] --> B["Session Strand (Serialized)"]
    B --> C["C++20 Kernel (cohavora_kernel_rtc + business_core)"]
    C --> D["Direct C++ / Immutable Snapshots"]
    D --> E["Windows / Ubuntu Qt Clients"]
    C --> F["Dual C11 ABI (v4 / v1) / JNI / NAPI"]
    F --> G["Android / HarmonyOS / Host Skeletons"]
```

---

## Client Platforms Built on the Kernel

Every platform implementation sits directly on top of the Shared Kernel Layer above:

| Platform | Status | Kernel Binding & UI Stack | Media & Native Capabilities | Build Guide |
| --- | --- | --- | --- | --- |
| **Windows x64** | **Adapted (Full Desktop)** | Direct C++20 kernel + Qt 6.11.0 (QRhi/QSB glass themes, DWM frameless, MVD) | Builtin DX11 / OpenGL renderers, D3D11VA zero-copy decode (H.264/H.265/VP9/AV1), NVENC/QSV/AMF, WGC/D3D11 zero-copy screen share (static-frame throttling), system audio, remote control, ONNX Runtime & GTCRN effects | [Windows](docs/guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) |
| **Ubuntu 22.04+ / 24.04 x64** | **Adapted (Full Desktop)** | Direct C++20 kernel + Qt 5.15.18 (pinned) / Qt 6.11.0 (optional, conditional Wayland) (`ubuntu-meeting` / `ubuntu-x64`) | V4L2 camera, Wayland PipeWire ScreenCast (static-frame throttling), PulseAudio system audio monitor, Secret Service credential store, optional VAAPI/NVENC/QSV | [Linux (Ubuntu)](docs/guides/BUILD.md#ubuntu-2404-x64-source-builds) |
| **Android (arm64-v8a)** | **Adapted (Full Mobile)** | `libcohavora_kernel_jni.so` (JNI → Dual C11 ABI v4/v1) + Jetpack Compose (API 24–35, 16 KB page aligned) + optional `:plugin-ai-litert` / `:plugin-ai-qnn` / `:plugin-asr` | AAudio low-latency audio, native H.264 & zero-copy Surface screen share, PiP, system audio share, FCM/MiPush wake-up, full-window glass theme, MediaPipe V2 effects, whiteboard & AI Copilot | [Android](docs/guides/BUILD.md#android-client--jni-kernel-build) |
| **HarmonyOS NEXT** | **Adapted (Multi-Module)** | `libcohavora_ohos_napi.so` (NAPI → Dual C11 ABI v4/v1) + ArkTS / ArkUI (`API 20 / 6.0.0(20)`, static STL release preset) | `OHAudio`, `AVCodec`, `OH_NativeBuffer` / `native_vsync` zero-copy pipeline (`arm64-v8a` / `x86_64`), MindSpore Lite effects, full-window glass theme, annotation/whiteboard, bounded HAP updater | [HarmonyOS NEXT](docs/guides/BUILD.md#harmonyos-next-client--napi-kernel-build) |
| **macOS / iOS (arm64)** | **Skeleton Only (Not Yet Adapted)** | Pure kernel presets (Dev & Release) + Dual C11 ABI (`CohavoraKernelC` / `CohavoraBusinessC`) & ObjC++ host skeleton (`samples/ios_kernel_host/`) | Swift modulemaps, VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent` contract stubs, Metal & CoreML+Vision inference hooks — **no full client UI or device adaptation yet** | [Skeleton Notes](docs/guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) |

### Prebuilt Releases & Checksums

- **Windows x64** ([`windows-release-signpath.yml`](.github/workflows/windows-release-signpath.yml)): `Cohavora-<version>-windows-x64-Setup.exe` (SignPath two-pass Authenticode) or `Cohavora-<version>-windows-x64-unsigned-Setup.exe` (unsigned community release) + per-artifact `*-sha256sums.txt` *(portable ZIP remains available locally via `cpack`)*.
- **Ubuntu 22.04+ / 24.04 amd64** ([`linux-release.yml`](.github/workflows/linux-release.yml)): `Cohavora-<version>-Ubuntu22.04-amd64.deb` and stripped `Cohavora-<version>-Ubuntu22.04-amd64.tar.xz` (built in an `ubuntu:22.04` baseline container for `GLIBC <= 2.35` / `GLIBCXX <= 3.4.30`, with separated `.ddeb` debug symbols & optional LGPL VAAPI companion archive) + `*-sha256sums.txt`.
- **Android arm64-v8a** ([`android-release.yml`](.github/workflows/android-release.yml)): signed `Cohavora-<version>-android-arm64-release.apk` / `directRelease.apk` + `*-sha256sums.txt` *(Google Play `.aab` bundle is preserved in workflow Actions artifacts)*.
- **HarmonyOS NEXT arm64-v8a** ([`harmony-release.yml`](.github/workflows/harmony-release.yml)): signed `Cohavora-<version>-ohos-arm64-release.hap` (`com.cohavora.app`) + `*-sha256sums.txt` *(signed AppGallery `.app` package is preserved in workflow Actions artifacts)*.

---

## Building & Quick Start

- **Build Instructions (All Platforms)**: [guides/BUILD.md](docs/guides/BUILD.md) — requires **CMake >= 3.28** and uses [CMakePresets.json](CMakePresets.json) (including Windows MSVC PGO workflows `windows-x64-pgo-gen` / `windows-x64-pgo-use` and cross-platform Dev & Release `kernel-*` presets) or helper scripts ([build/configure.bat](build/configure.bat) / [build/configure.sh](build/configure.sh)) that fetch SHA-256 verified prebuilt WebRTC / Qt / optional `h265-runtime` archives from public **[cohavora-archive Releases](https://github.com/a980374208/cohavora-archive/releases)** for [Shared Kernel](docs/guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) · [Windows](docs/guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) · [Linux (Ubuntu)](docs/guides/BUILD.md#ubuntu-2404-x64-source-builds) · [Android](docs/guides/BUILD.md#android-client--jni-kernel-build) · [HarmonyOS NEXT](docs/guides/BUILD.md#harmonyos-next-client--napi-kernel-build) *(macOS / iOS currently have kernel & host skeletons only)*
- **AI-Assisted Windows Setup**: Copy [build/prompts/windows-build-assistant.txt](build/prompts/windows-build-assistant.txt) to a coding agent with terminal access to inspect VS / CMake / vcpkg and walk through the build automatically
- **30-Second Test with LiveKit**: Launch the app → **Guest Access** → **Join Meeting** → expand **Advanced LiveKit Connection** → enter your `wss://...` URL and room JWT ([details](docs/guides/BUILD.md#joining-your-first-meeting))

---

## Documentation & Notices

- **[Packaging & Signed Update Manifests](docs/guides/PACKAGING.md)** — 4-platform GitHub Actions Draft-Release workflows (SemVer / tag-to-SHA / Draft-only guardrails and per-artifact `*-sha256sums.txt`), Windows SignPath two-pass & unsigned community installer modes (plus local `cpack` portable ZIP), Ubuntu 22.04+ / 24.04 DEB & `.tar.xz`, Android APK / AAB & optional plugin APKs, HarmonyOS NEXT signed Release HAP / `.app`, and Ed25519 signed update manifests across Windows / Linux / Android / HarmonyOS
- **[Code Signing Policy](docs/CODE_SIGNING_POLICY.md)** — Free code signing provided by [SignPath.io](https://signpath.io/), certificate by [SignPath Foundation](https://signpath.org/)
- **[Web Theme Designer](web/theme_designer/README.md)** — Standalone offline WebGL 1/2 dynamic theme studio and `.cohatheme` / `cohatheme1:` packager (with optional Emscripten WASM validation)
- **[Open Source Dependencies & Third-Party Notices](docs/THIRD_PARTY_NOTICES.md)** — Full list of third-party libraries (WebRTC, Qt 6.11.0 / 5.15.18, Desktop App Toolkit, Asio, OpenSSL, Protobuf Lite, `yyjson`, FlatBuffers, `PFFFT`, `mimalloc`, optional ONNX Runtime / LiteRT / Sherpa-ONNX / Vosk, Jetpack Compose, etc.) and binary distribution compliance notes
- **[License](LICENSE)** — Cohavora's own source code is licensed under the **Apache License 2.0**

---

## Contributing (PRs Welcome)

Found a rough edge, platform compatibility bug, or handy improvement? Feel free to [open a PR](https://github.com/a980374208/Cohavora/pulls) or [file an Issue](https://github.com/a980374208/Cohavora/issues)!

- **Small Fixes & UX Polish**: Fork and open a PR directly (aim for one focused change per PR); tested, AI-assisted PRs are equally welcome.
- **Larger Features or Cross-Platform / ABI Changes**: Please open an Issue first to align on direction and avoid rework (especially when touching the dual C11 ABIs or shared kernel contracts).
- **Before Merging**: Pass the relevant build and tests for your target platform (e.g. `ctest --preset windows-x64`, `ctest --preset ubuntu-x64`, Android `verifyNoKotlinKernelFallbacks`, and `python build/checks/verify_client_contracts.py` for cross-platform ABI / i18n / version-sync / OHOS / Android contract checks); no manual version bump is needed, and original author attribution is preserved on merge.
- **Detailed Guidelines & Project Boundaries** (single-source-of-truth core, E2EE/security redlines, MVD UI & ABI rules) are documented in [CONTRIBUTING.md](docs/CONTRIBUTING.md).

---

## Star History

<a href="https://www.star-history.com/#a980374208/Cohavora&Date">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date&theme=dark" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
   <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
 </picture>
</a>
