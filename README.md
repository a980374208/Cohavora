<div align="center">

# Cohavora

**A Native C++20 & WebRTC Cross-Platform Video Conferencing Client and Real-Time Communication Kernel**

Built for **LiveKit** media servers and **[cohavora-server](https://github.com/a980374208/cohavora-server)** business backends — zero Electron bloat, unified C++20 core, hardware-accelerated pipelines, and built-in AI collaboration.

[English](README.md) · [简体中文](docs/README_zh_CN.md)

[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![Platforms](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#client-platforms-built-on-the-kernel)

> **Prebuilt installers (Windows / Linux / Android) are coming soon.**  
> **Star** or **Watch → Releases** to get notified when the first binary release drops — or build from source in minutes using our [AI-assisted build guide](build/prompts/windows-build-assistant.txt).

<!-- TODO: Drop a 15-30s demo GIF or screenshot collage at assets/hero-demo.gif and uncomment below -->
<!-- ![Cohavora Preview](assets/hero-demo.gif) -->

</div>

---

## Why Cohavora?

Most open-source conferencing clients wrap a browser in Electron or leave desktop and mobile SDKs fragmented across unrelated codebases. **Cohavora** takes a native-first approach:

- **🚀 True Native Performance (Zero Electron)**: Powered by **C++20 + Qt 5.15** (DirectX 11 / OpenGL renderers and native DWM frameless windows on Desktop), **Jetpack Compose** (Android), and **ArkTS / ArkUI** (HarmonyOS NEXT), with **C11 ABI + Swift modulemap** skeletons reserved for Apple platforms.
- **🧠 Shared C++20 Core, Dual C11 ABI**: Media sessions, `Session Strand` concurrency, reconnect state machines, E2EE, whiteboard models, and business orchestration live in `cohavora_kernel` + `cohavora_business_core` — exposed via `cohavora_kernel_c`, `cohavora_business_c`, JNI, and HarmonyOS NAPI with **no duplicated platform state machines**.
- **🎥 Hardware-First Media & Zero-Copy Pipelines**: Uses custom [WebRTC hardware-encoder builds](https://github.com/a980374208/webrtc_hardEncoder) (NVENC / Intel QSV / AMD AMF / Android & HarmonyOS native codecs), D3D11 rotated-display zero-copy screen share with self-window exclusion, independent system-audio tracks, and an extensible A/V effects plugin pipeline with fault circuit-breaking.
- **🤖 AI-Native Meeting Collaboration**: Streaming ASR live floating captions & real-time translation (OpenAI Realtime, DashScope, Volcengine SAUC), multimodal AI Copilot with in-meeting tool calling, automated meeting minutes, multi-page vector whiteboard, shared annotation, remote control (with local-input priority arbitration), danmaku/polls, and pure-C++ 48 kHz WAV local recording.
- **🔌 Standalone LiveKit or Full Enterprise Suite**: Join any LiveKit room in 30 seconds via WebSocket URL + JWT (guest mode), or connect to [cohavora-server](https://github.com/a980374208/cohavora-server) for accounts, org-tree contacts, scheduled meetings, 1-on-1 push-wake calls, and enforced room-level E2EE.

---

## Shared Kernel Layer (Core Foundation)

Cohavora extracts all real-time communication and meeting business logic into a **UI-agnostic pure C++20 kernel** (`cohavora_kernel_rtc` + `cohavora_business_core`), exposing stable **dual C11 ABIs** (`cohavora_kernel_c` + `cohavora_business_c`) as well as JNI and HarmonyOS NAPI bridges. Platform clients only handle native UI rendering and OS media capture/presentation without duplicating protocol or session state machines.

- **What lives in the kernel**: WebRTC media transport, LiveKit signaling & region/reconnect state machines, `Session Strand` serialized callback dispatch, room-level E2EE & key handling, collaborative whiteboard & remote-control state, AI Copilot / streaming ASR / real-time translation / meeting minutes, 48 kHz pure-C++ WAV local recording, and business account/org-tree/1v1 call orchestration.
- **Standalone SDK build** — Set `-DCOHAVORA_BUILD_KERNEL_ONLY=ON` to build the C++ kernel and both C11 ABI libraries without Qt. This mode disables the CLI samples even if you request them.
- **CLI samples** — Configure with `-DCOHAVORA_BUILD_KERNEL_ONLY=OFF -DCOHAVORA_BUILD_SAMPLES=ON`, then explicitly build the `simple_room` and `simple_rpc` targets. The `windows-x64` configure preset enables both targets. Its build preset selects only `cohavora_app` by default.
- **Key entry points**: [C11 Kernel ABI](src/kernel_c/cohavora_kernel_c.h) · [C11 Business ABI](src/business_c/cohavora_business_c.h) · [Meeting Coordinator](src/core/meeting_coordinator.cpp) · [JNI Bridge](src/kernel_jni/) · [Kernel Build Presets](docs/guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios)

```mermaid
flowchart LR
    A["Network & WebRTC Callbacks"] --> B["Session Strand (Serialized)"]
    B --> C["C++20 Kernel (cohavora_kernel_rtc + core)"]
    C --> D["Direct C++ / Immutable Snapshots"]
    D --> E["Windows / Ubuntu Qt Clients"]
    C --> F["Dual C11 ABI / JNI / NAPI"]
    F --> G["Android / HarmonyOS / Host Skeletons"]
```

---

## Client Platforms Built on the Kernel

Every platform implementation sits directly on top of the Shared Kernel Layer above:

| Platform | Status | Kernel Binding & UI Stack | Media & Native Capabilities | Build Guide |
| --- | --- | --- | --- | --- |
| **Windows x64** | **Adapted (Full Desktop)** | Direct C++20 kernel + Qt 6.11.0 (QRhi/QSB shaders, DWM frameless, MVD) | DX11 / OpenGL renderers, NVENC/QSV/AMF, optional HEVC decode, D3D11 zero-copy screen share, system audio, remote control | [Windows](docs/guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) |
| **Ubuntu 24.04 x64** | **Adapted (Minimal / Dev UI)** | Direct C++20 kernel + Qt 5.15.18 (`ubuntu-meeting` / `ubuntu-x64`) | V4L2 camera, Wayland PipeWire ScreenCast, PulseAudio system audio monitor, Secret Service credential store | [Linux (Ubuntu)](docs/guides/BUILD.md#ubuntu-2404-x64-source-builds) |
| **Android (arm64-v8a)** | **Adapted (Full Mobile)** | `libcohavora_kernel_jni.so` JNI -> Dual C11 ABI + Jetpack Compose (API 24+, 16 KB page aligned) | Native H.264, PiP, system audio share, FCM/MiPush wake-up, whiteboard & AI Copilot | [Android](docs/guides/BUILD.md#android-client--jni-kernel-build) |
| **HarmonyOS NEXT** | **Adapted (Multi-Module)** | `libcohavora_ohos_napi.so` NAPI -> Dual C11 ABI + ArkTS / ArkUI (`API 20 / 6.0.0`) | `OHAudio`, `AVCodec`, `OH_NativeBuffer` zero-copy pipeline (`arm64-v8a` / `x86_64`) | [HarmonyOS NEXT](docs/guides/BUILD.md#harmonyos-next-client--napi-kernel-build) |
| **macOS / iOS (arm64)** | **Skeleton Only (Not Yet Adapted)** | Pure kernel presets + Dual C11 ABI (`CohavoraKernelC` / `CohavoraBusinessC`) & ObjC++ host skeleton (`samples/ios_kernel_host/`) | Only Swift modulemap & VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent` contract stubs exist — **no full client UI or device adaptation yet** | [Skeleton Notes](docs/guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) |

---

## Building & Quick Start

- **Build Instructions (All Platforms)**: [guides/BUILD.md](docs/guides/BUILD.md) — step-by-step guides using CMake presets or helper scripts ([build/configure.bat](build/configure.bat) / [build/configure.sh](build/configure.sh)) for [Shared Kernel](docs/guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) · [Windows](docs/guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) · [Linux (Ubuntu)](docs/guides/BUILD.md#ubuntu-2404-x64-source-builds) · [Android](docs/guides/BUILD.md#android-client--jni-kernel-build) · [HarmonyOS NEXT](docs/guides/BUILD.md#harmonyos-next-client--napi-kernel-build) *(macOS / iOS currently have kernel & host skeletons only)*
- **AI-Assisted Windows Setup**: Copy [build/prompts/windows-build-assistant.txt](build/prompts/windows-build-assistant.txt) to a coding agent with terminal access to inspect VS / CMake / vcpkg and walk through the build automatically
- **30-Second Test with LiveKit**: Launch the app → **Guest Access** → **Join Meeting** → expand **Advanced LiveKit Connection** → enter your `wss://...` URL and room JWT ([details](docs/guides/BUILD.md#joining-your-first-meeting))

---

## Documentation & Notices

- **[Packaging & Signed Update Manifests](docs/guides/PACKAGING.md)** — Windows portable ZIP, Authenticode-signed Inno Setup installer, Ubuntu DEB/tar.gz, Android APK/AAB, and Ed25519 update manifests
- **[Open Source Dependencies & Third-Party Notices](docs/THIRD_PARTY_NOTICES.md)** — Full list of third-party libraries (WebRTC, Qt 6.11.0 / 5.15.18, Desktop App Toolkit, Asio, OpenSSL, yyjson, FlatBuffers, mimalloc, Jetpack Compose, etc.) and binary distribution compliance notes
- **[License](LICENSE)** — Cohavora's own source code is licensed under the **Apache License 2.0**

---

## Contributing (PRs Welcome)

Found a rough edge, platform compatibility bug, or handy improvement? Feel free to [open a PR](https://github.com/a980374208/Cohavora/pulls) or [file an Issue](https://github.com/a980374208/Cohavora/issues)!

- **Small Fixes & UX Polish**: Fork and open a PR directly (aim for one focused change per PR); tested, AI-assisted PRs are equally welcome.
- **Larger Features or Cross-Platform / ABI Changes**: Please open an Issue first to align on direction and avoid rework (especially when touching the dual C11 ABIs or shared kernel contracts).
- **Before Merging**: Pass the relevant build and tests for your target platform (e.g. `ctest --preset windows-x64`, `ctest --preset ubuntu-x64`, or Android `verifyNoKotlinKernelFallbacks`); no manual version bump is needed, and original author attribution is preserved on merge.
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
