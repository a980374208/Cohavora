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

<!-- ====================================================================== -->
<!-- [TODO-REPLACE #1] Download & Releases CTA                              -->
<!-- Update the link below once your first GitHub Release (.exe / .deb /    -->
<!-- .apk) is published.                                                    -->
<!-- ====================================================================== -->
**[⬇️ Download Latest Release (Releases) — TODO-REPLACE: add direct installer link / version, e.g. `v0.1.0`](https://github.com/a980374208/Cohavora/releases)**  
*(Windows `.exe` · Linux `.deb` · Android `.apk` — **prebuilts coming soon**; **Star** or **Watch → Releases** to get notified, or build from source in minutes with the [AI-assisted build guide](build/prompts/windows-build-assistant.txt).)*

<!-- ====================================================================== -->
<!-- [TODO-REPLACE #2] Hero Demo GIF / Screenshot                           -->
<!-- Put a 10-30s GIF (join -> screen share -> annotate -> AI assistant) or -->
<!-- high-res screenshot at assets/hero-demo.gif, remove this notice block, -->
<!-- and uncomment the image line below.                                    -->
<!-- ====================================================================== -->
> **[TODO-REPLACE #2: Drop a 10–30s demo GIF or crisp screenshot here (`assets/hero-demo.gif`)]**  
> Recommended shots: **Joining a meeting + Screen sharing + Annotation + Built-in AI assistant**.
<!-- ![Cohavora Preview](assets/hero-demo.gif) -->

<!-- ====================================================================== -->
<!-- [TODO-REPLACE #3] Optional 1-min Demo Video & Deep-Dive Article Links  -->
<!-- ====================================================================== -->
> **[TODO-REPLACE #3: Demo Video & Technical Write-ups]**  
> - **1-min Demo Video**: `TODO-REPLACE: YouTube / Bilibili URL`  
> - **Architecture Deep-Dive**: `TODO-REPLACE: blog / dev.to / Medium URL (e.g. C++20 + Boost.Asio + LiveKit desktop architecture)`

</div>

---

## 3-Step Self-Hosted / LiveKit Quick Start

1. **Install or build the client**: Download the installer from **[Releases](https://github.com/a980374208/Cohavora/releases)** *(or build from source via [docs/guides/BUILD.md](docs/guides/BUILD.md))*.
2. **Prepare a LiveKit server** *(self-hosted or cloud)*: Run your own LiveKit instance (e.g. via Docker / NAS) — **[TODO-REPLACE #4: link to your recommended `docker-compose.yml` or LiveKit self-host one-liner if you want to provide one]**.
3. **Join in 30 seconds**: Open Cohavora → **Guest Access** → **Join Meeting** → expand **Advanced LiveKit Connection** → paste your `wss://...` URL and room JWT ([details](docs/guides/BUILD.md#joining-your-first-meeting)).

---

## Cohavora vs. Web / Electron / Commercial Clients

| Dimension | **Cohavora** | **Browser / Electron Clients** (e.g. Jitsi Web / wrapped apps) | **Commercial SaaS** (e.g. Zoom / Teams) |
| --- | --- | --- | --- |
| **Runtime & Memory** | Native **C++20 + Qt** (no Chromium) · **[TODO-REPLACE #5: idle/meeting RAM MB, e.g. measured on Win11]** | Bundles or runs inside full browser engine (typically higher RAM & CPU overhead) | Proprietary client; resource usage varies by platform |
| **Installer / Binary Size** | **[TODO-REPLACE #6: Windows installer/portable size MB]** | Often large Electron bundles when shipped as desktop apps | Varies |
| **Self-Hosting & Privacy** | **Self-hosted LiveKit & Cohavora Server**, fail-closed E2EE (`FrameCryptor`), no forced vendor cloud | Depends on product (Jitsi supports self-hosting) | Mostly cloud-hosted, vendor-locked |
| **Built-in Assistant & Collaboration** | Streaming ASR captions, AI Copilot, whiteboard, remote control, local WAV recording | Usually plugins or external bots | Often paid add-ons / enterprise tiers |
| **Cross-Platform Shared Core** | Single C++20 core across **Windows / Linux / Android / HarmonyOS** (Apple skeletons reserved) | Shared via Web UI | Separate native/web codebases |

> **Honest current limits (for early adopters & HN/Reddit readers)**: **[TODO-REPLACE #7: briefly note 2–3 real known limitations right now, e.g. macOS/iOS are kernel skeletons only, prebuilt installers pending / Windows-first testing]**.

---

## Why Cohavora?

Most open-source conferencing clients wrap a browser in Electron or leave desktop and mobile SDKs fragmented across unrelated codebases. **Cohavora** takes a native-first approach:

- **🚀 True Native Performance (Zero Electron)**: Desktop runs on **C++20 + Qt 6.11** on Windows and optional Linux (Qt6 QRhi/QSB full-window dynamic glass themes, 40%–100% adjustable panel opacity, statically linked DX11 / OpenGL renderers keeping the C ABI boundary, and native DWM frameless windows) with pinned **Qt 5.15** on Ubuntu; mobile runs on **Jetpack Compose** (Android) and **ArkTS / ArkUI** (HarmonyOS NEXT), with **C11 ABI + Swift modulemap** skeletons reserved for Apple platforms.
- **🧠 Shared C++20 Core & Dual C11 ABI (v4 / v1)**: `cohavora_kernel_rtc` + `cohavora_business_core` own WebRTC/LiveKit sessions, `Session Strand` serialized dispatch, reconnect state machines, E2EE, whiteboard/remote-control state, unified moderation authority matrix, Copilot/ASR, and update verification — exposed via **Dual C11 ABIs** (`cohavora_kernel_c` **v4** with `#pragma pack(push, 8)` zero-copy Direct-Buffer hot views and FlatBuffers `CHV4` events, `cohavora_business_c` **v1**), JNI, and HarmonyOS NAPI, backed by Protobuf `LITE_RUNTIME` + Arena, `yyjson`, `PFFFT`, and optional `mimalloc`, with **no duplicated platform state machines** (enforced by static contract gates).
- **🎥 Hardware-First Media, Zero-Copy & AI A/V Effects**: Uses custom [WebRTC hardware-encoder builds](https://github.com/a980374208/webrtc_hardEncoder) (NVENC / Intel QSV / AMD AMF / Android & HarmonyOS native codecs), a unified 4D video publish policy (`Codec / Encoding / Layering / Backup`) with SVC and concurrent hardware-encoder budget governance, a Windows shared D3D11 zero-copy pipeline (WGC/MF camera, D3D11VA H.264/H.265/VP9/AV1 hardware decode with automatic multi-spatial SVC fallback, and rotated-display self-excluding screen share), cross-platform static-frame screen-share throttling (`Active → 3 fps → 1 fps`), independent system-audio tracks, built-in quantized INT8 **GTCRN** neural audio denoising, and a fault-circuit-breaking GPU video effects pipeline (MediaPipe V2 478-point dual-face semantic beauty/reshaping, halo-free blur, **fail-closed Virtual Background Privacy Shield**, and Ed25519-signed on-demand `mmap` model packs).
- **🤖 AI-Native Collaboration & Custom Glass Themes**: Supports streaming ASR live floating captions & real-time translation (OpenAI Realtime, DashScope, Volcengine SAUC, plus optional offline **Sherpa-ONNX** / **Vosk**), multimodal AI Copilot with in-meeting tool calling and a shared C++ follow-up suggestion engine, automated meeting minutes, multi-page vector whiteboard (STR R-Tree spatial index), shared annotation, remote control (local-input priority arbitration + Windows privileged system-key filtering), danmaku/polls, pure-C++ 48 kHz WAV local recording, and unified full-window glass themes with an offline [Web Theme Designer](web/theme_designer/README.md) (`.cohatheme` / `cohatheme1:`).
- **🛡️ Fail-Closed Security & Verified Multi-Platform Updates**: Enforces fail-closed room-level E2EE (`FrameCryptor`), `COHARCH2` (`AES-256-GCM` + OS Keystore) local archive encryption with opt-in encrypted meeting history (default off), a unified cross-platform moderation authority matrix, explicit session authorization for Copilot account-read tools, dangerous attachment direct-open blocking, compile-time log redaction, default binary hardening (`CFG` / `CET` / `ASLR` / `NX` / `RELRO` / `FORTIFY_SOURCE`), and shared-core Ed25519 signed update manifests (Windows default HTTPS + `WinVerifyTrust` Authenticode, Linux DEB, Android APK, and HarmonyOS bounded HAP verification).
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
| **Ubuntu 24.04 x64** | **Adapted (Minimal / Full UI Dev)** | Direct C++20 kernel + Qt 5.15.18 (pinned) / Qt 6.11.0 (optional, conditional Wayland) (`ubuntu-meeting` / `ubuntu-x64`) | V4L2 camera, Wayland PipeWire ScreenCast (static-frame throttling), PulseAudio system audio monitor, Secret Service credential store, optional VAAPI/NVENC/QSV | [Linux (Ubuntu)](docs/guides/BUILD.md#ubuntu-2404-x64-source-builds) |
| **Android (arm64-v8a)** | **Adapted (Full Mobile)** | `libcohavora_kernel_jni.so` (JNI → Dual C11 ABI v4/v1) + Jetpack Compose (API 24–35, 16 KB page aligned) + optional `:plugin-ai-litert` / `:plugin-ai-qnn` / `:plugin-asr` | AAudio low-latency audio, native H.264 & zero-copy Surface screen share, PiP, system audio share, FCM/MiPush wake-up, full-window glass theme, MediaPipe V2 effects, whiteboard & AI Copilot | [Android](docs/guides/BUILD.md#android-client--jni-kernel-build) |
| **HarmonyOS NEXT** | **Adapted (Multi-Module)** | `libcohavora_ohos_napi.so` (NAPI → Dual C11 ABI v4/v1) + ArkTS / ArkUI (`API 20 / 6.0.0(20)`, static STL release preset) | `OHAudio`, `AVCodec`, `OH_NativeBuffer` / `native_vsync` zero-copy pipeline (`arm64-v8a` / `x86_64`), MindSpore Lite effects, full-window glass theme, annotation/whiteboard, bounded HAP updater | [HarmonyOS NEXT](docs/guides/BUILD.md#harmonyos-next-client--napi-kernel-build) |
| **macOS / iOS (arm64)** | **Skeleton Only (Not Yet Adapted)** | Pure kernel presets (Dev & Release) + Dual C11 ABI (`CohavoraKernelC` / `CohavoraBusinessC`) & ObjC++ host skeleton (`samples/ios_kernel_host/`) | Swift modulemaps, VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent` contract stubs, Metal & CoreML+Vision inference hooks — **no full client UI or device adaptation yet** | [Skeleton Notes](docs/guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) |

---

## Building & Quick Start

- **Build Instructions (All Platforms)**: [guides/BUILD.md](docs/guides/BUILD.md) — step-by-step guides using [CMakePresets.json](CMakePresets.json) (including Windows MSVC PGO workflows `windows-x64-pgo-gen` / `windows-x64-pgo-use` and cross-platform Dev & Release `kernel-*` presets) or helper scripts ([build/configure.bat](build/configure.bat) / [build/configure.sh](build/configure.sh)) for [Shared Kernel](docs/guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) · [Windows](docs/guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) · [Linux (Ubuntu)](docs/guides/BUILD.md#ubuntu-2404-x64-source-builds) · [Android](docs/guides/BUILD.md#android-client--jni-kernel-build) · [HarmonyOS NEXT](docs/guides/BUILD.md#harmonyos-next-client--napi-kernel-build) *(macOS / iOS currently have kernel & host skeletons only)*
- **AI-Assisted Windows Setup**: Copy [build/prompts/windows-build-assistant.txt](build/prompts/windows-build-assistant.txt) to a coding agent with terminal access to inspect VS / CMake / vcpkg and walk through the build automatically
- **30-Second Test with LiveKit**: Launch the app → **Guest Access** → **Join Meeting** → expand **Advanced LiveKit Connection** → enter your `wss://...` URL and room JWT ([details](docs/guides/BUILD.md#joining-your-first-meeting))

---

## Documentation & Notices

- **[Packaging & Signed Update Manifests](docs/guides/PACKAGING.md)** — Windows portable ZIP, Authenticode-signed Inno Setup installer, Ubuntu DEB / `.tar.xz`, Android APK / AAB & optional plugin APKs, and Ed25519 signed update manifests across Windows / Linux / Android / HarmonyOS
- **[Web Theme Designer](web/theme_designer/README.md)** — Standalone offline WebGL 1/2 dynamic theme studio and `.cohatheme` / `cohatheme1:` packager (with optional Emscripten WASM validation)
- **[Open Source Dependencies & Third-Party Notices](docs/THIRD_PARTY_NOTICES.md)** — Full list of third-party libraries (WebRTC, Qt 6.11.0 / 5.15.18, Desktop App Toolkit, Asio, OpenSSL, Protobuf Lite, `yyjson`, FlatBuffers, `PFFFT`, `mimalloc`, optional ONNX Runtime / LiteRT / Sherpa-ONNX / Vosk, Jetpack Compose, etc.) and binary distribution compliance notes
- **[License](LICENSE)** — Cohavora's own source code is licensed under the **Apache License 2.0**

---

## Contributing (PRs Welcome)

Found a rough edge, platform compatibility bug, or handy improvement? Feel free to [open a PR](https://github.com/a980374208/Cohavora/pulls) or [file an Issue](https://github.com/a980374208/Cohavora/issues)!

- **Small Fixes & UX Polish**: Fork and open a PR directly (aim for one focused change per PR); tested, AI-assisted PRs are equally welcome.
- **Larger Features or Cross-Platform / ABI Changes**: Please open an Issue first to align on direction and avoid rework (especially when touching the dual C11 ABIs or shared kernel contracts).
- **Before Merging**: Pass the relevant build and tests for your target platform (e.g. `ctest --preset windows-x64`, `ctest --preset ubuntu-x64`, Android `verifyNoKotlinKernelFallbacks`, and `python build/checks/verify_client_contracts.py` for cross-platform ABI / i18n / OHOS / Android contract checks); no manual version bump is needed, and original author attribution is preserved on merge.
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
