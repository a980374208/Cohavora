<div align="center">

# Cohavora

**Native C++20 & WebRTC Cross-Platform Video Conferencing Client and Real-Time Communication Kernel**

Built for self-hosted **LiveKit** and **[cohavora-server](https://github.com/a980374208/cohavora-server)** — zero Electron bloat, a unified pure C++20 core, end-to-end hardware acceleration, fail-closed E2EE by default, and a built-in AI collaboration assistant.

[English](README.md) · [简体中文](docs/README_zh_CN.md) · [繁體中文](docs/i18n/README_zh_TW.md) · [日本語](docs/i18n/README_ja_JP.md) · [Deutsch](docs/i18n/README_de_DE.md) · [Español](docs/i18n/README_es_ES.md) · [Français](docs/i18n/README_fr_FR.md) · [Italiano](docs/i18n/README_it_IT.md) · [한국어](docs/i18n/README_ko_KR.md)<br/>
[Português (Brasil)](docs/i18n/README_pt_BR.md) · [Русский](docs/i18n/README_ru_RU.md) · [Türkçe](docs/i18n/README_tr_TR.md) · [Polski](docs/i18n/README_pl_PL.md) · [Čeština](docs/i18n/README_cs_CZ.md) · [العربية](docs/i18n/README_ar_SA.md) · [Tiếng Việt](docs/i18n/README_vi_VN.md) · [Bahasa Indonesia](docs/i18n/README_id_ID.md)

[![Releases](https://img.shields.io/github/v/release/a980374208/Cohavora?include_prereleases&label=Release&color=0969da)](https://github.com/a980374208/Cohavora/releases)
[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![Platforms](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#platforms--prebuilt-releases)

[Quick Start](#3-step-quick-start) · [Comparison](#cohavora-vs-web--electron--commercial-clients) · [Highlights](#key-highlights) · [Architecture](#shared-kernel-architecture) · [Platforms & Releases](#platforms--prebuilt-releases) · [Build](#building-from-source) · [Docs & Tools](#documentation-tools--license) · [Contributing](#contributing)

</div>

---

## Demo & Multi-Platform Previews

https://github.com/user-attachments/assets/6aff8962-56ee-42f7-82fc-5b1481c3d747

![Cohavora multi-platform workspace with glass themes, AI Copilot, and live ASR captions](docs/assets/preview-workspace.jpg)
*Multi-platform workspace preview: Android dark glass theme, Windows desktop starlight glass theme with AI Copilot & live speech transcription, and HarmonyOS NEXT home screen.*

![Cohavora 100+ stream gallery view with live telemetry across Android, Windows, and HarmonyOS NEXT](docs/assets/preview-meeting-telemetry.jpg)
*Live multi-platform meeting & telemetry preview: Android, Windows (103-participant gallery + Meeting Telemetry Live), and HarmonyOS NEXT.*

---

## 3-Step Quick Start

1. **Download prebuilt packages** from **[Releases](https://github.com/a980374208/Cohavora/releases)** (Windows x64 `.exe`, Ubuntu 22.04+ / 24.04 `.deb` & `.tar.xz`, Android arm64 `.apk`, HarmonyOS NEXT arm64 `.hap`, each paired with `<artifact>-sha256sums.txt`), or [build from source](#building-from-source).
2. **Prepare LiveKit (self-hosted or cloud)**: optionally deploy LiveKit + the business backend with Docker Compose via [cohavora-server](https://github.com/a980374208/cohavora-server) ([`deployments/docker-compose.yml`](https://github.com/a980374208/cohavora-server/blob/main/deployments/docker-compose.yml)).
3. **Join in 30 seconds**: Launch Cohavora → **Guest Access** → **Join Meeting** → expand **Advanced LiveKit Connection** → paste your `wss://...` URL and room JWT ([guide](docs/guides/BUILD.md#joining-your-first-meeting)); or sign in to `cohavora-server` for enterprise accounts, org-tree contacts, scheduled meetings (with password), 1-on-1 push calls, and enforced room E2EE.

---

## Cohavora vs. Web / Electron / Commercial Clients

| Dimension | **Cohavora** | **Browser / Electron Clients** (e.g. Jitsi Web / wrapped apps) | **Commercial SaaS** (e.g. Zoom / Teams) |
| --- | --- | --- | --- |
| **Runtime & Memory** | Native **C++20 + Qt** (no Chromium) · ~87 MiB idle/settled private memory on Win11 (~815 MiB & ~1.8% CPU in 100+ stream gallery) | Bundles or runs inside full browser engine (typically higher RAM & CPU overhead) | Proprietary client; resource usage varies by platform |
| **Installer / Binary Size** | ~21.5 MiB Windows x64 Inno Setup installer (`lzma2/ultra64`; ~68 MiB single-file static `Cohavora.exe`) | Often large Electron bundles when shipped as desktop apps | Varies |
| **Self-Hosting & Privacy** | **Self-hosted LiveKit & Cohavora Server**, fail-closed E2EE (`FrameCryptor`), no forced vendor cloud | Depends on product (Jitsi supports self-hosting) | Mostly cloud-hosted, vendor-locked |
| **Built-in Assistant & Collaboration** | Streaming ASR captions, AI Copilot, whiteboard, remote control, local WAV recording | Usually plugins or external bots | Often paid add-ons / enterprise tiers |
| **Cross-Platform Shared Core** | Single C++20 core across **Windows / Linux / Android / HarmonyOS** (Apple skeletons reserved) | Shared via Web UI | Separate native/web codebases |

> [!NOTE]
> **Current known limits**
> - **Windows**: Currently ships unsigned community installers (`Cohavora-<version>-windows-x64-unsigned-Setup.exe`, built on public GitHub Actions; verify its `-sha256sums.txt` before running) while **SignPath Foundation** Authenticode approval is pending; in-app auto-updates enforce `WinVerifyTrust` and activate once public signing is enabled.
> - **Ubuntu 22.04+ / 24.04**: Full-UI `.deb` / `.tar.xz` packages are built via CI with static Qt 6.11.0; Linux long-soak tuning, controlled-side remote input injection (fail-closed) & XCB controller keyboard mapping, and Linux `E2EE Required` remain in progress.
> - **macOS & iOS**: Currently contain only pure C++20 kernel / dual C11 ABI and host skeletons (`samples/ios_kernel_host/`); no full client UI or device adaptation yet.

---

## Key Highlights

- **🚀 Native Performance (Zero Electron)**: C++20 + static **Qt 6.11** on Windows and Ubuntu 22.04+/24.04 (QRhi/QSB full-window dynamic glass themes, 40%–100% panel opacity, statically linked DX11 / OpenGL renderers, DWM frameless windows on Windows, optional Qt 5.15 fallback on Linux), **Jetpack Compose** on Android, and **ArkTS / ArkUI** on HarmonyOS NEXT.
- **🧠 Single C++20 Core & Dual C11 ABI (v4 / v1)**: `cohavora_kernel_rtc` + `cohavora_business_core` own WebRTC/LiveKit sessions, `Session Strand` dispatch, reconnect/disconnect classification, E2EE, whiteboard/remote-control state, moderation authority, Copilot/ASR, and update verification — exposed via **Dual C11 ABIs** (`cohavora_kernel_c` v4 + `cohavora_business_c` v1), JNI, and HarmonyOS NAPI with zero duplicated platform state machines.
- **🎥 Hardware-First Media, Zero-Copy & AI A/V Effects**: Custom [WebRTC hardware-encoder builds](https://github.com/a980374208/webrtc_hardEncoder) (NVENC / Intel QSV / AMD AMF / Android & HarmonyOS native codecs), unified 4D video publish & concurrent hardware-encode budget governance, Windows shared D3D11 zero-copy pipeline (WGC/MF, D3D11VA H.264/H.265/VP9/AV1 with SVC fallback), cross-platform static-frame screen-share throttling (`Active → 3 fps → 1 fps`), quantized INT8 **GTCRN** denoising, and fault-circuit-breaking GPU video effects (upgraded portrait segmentation, MediaPipe V2 beauty/reshaping, fail-closed Virtual Background Privacy Shield, mobile split-screen live preview).
- **🤖 AI-Native Collaboration & Custom Themes**: Streaming ASR floating captions & live translation (OpenAI Realtime, DashScope, Volcengine SAUC, optional offline **Sherpa-ONNX** / **Vosk**), multimodal AI Copilot with in-meeting tool calling & shared follow-up suggestions, automated meeting minutes, multi-page vector whiteboard, shared annotation, remote control, danmaku/polls, 48 kHz pure-C++ WAV local recording, and unified dynamic glass themes with an offline [Web Theme Designer](web/theme_designer/README.md).
- **🛡️ Fail-Closed Security & Verified Updates**: Default fail-closed room E2EE (`FrameCryptor`), HTTPS-only endpoints by default, `COHARCH2` (`AES-256-GCM` + OS Keystore) local archive encryption, unified cross-platform moderation authority, signed plugin enforcement, default binary hardening, and shared-core Ed25519 signed update manifests with anti-rollback watermarks across all 4 release platforms.
- **🔌 Standalone LiveKit or Full Enterprise Suite**: Connect directly to any LiveKit room in 30 seconds via guest mode, or pair with [cohavora-server](https://github.com/a980374208/cohavora-server) for accounts, org-tree contacts, scheduled meetings (with meeting passwords), 1-on-1 push-wake calls (FCM / MiPush), and enforced E2EE.

<details>
<summary><strong>Architecture, Media & Security Deep Dive</strong></summary>

- **Kernel & ABI Contracts**: `#pragma pack(push, 8)` zero-copy Direct-Buffer hot views, FlatBuffers `CHV4` events, Protobuf `LITE_RUNTIME` + Arena, `yyjson`, `PFFFT`, optional `mimalloc`, static contract gates (`verifyNoKotlinKernelFallbacks`, `verify_client_contracts.py`), and shared `ClassifyRoomDisconnect`.
- **Desktop UI & Media Pipeline**: Non-blocking `WindowModal` dialogs, modeless single-instance settings, native language endonyms across language selectors, rotated-display self-excluding screen share on Windows, independent system-audio tracks, MediaPipe V2 478-point dual-face semantics, halo-free blur, Ed25519-signed on-demand `mmap` model packs, STR R-Tree whiteboard spatial index, remote-control local-input priority arbitration & Windows privileged system-key filtering, and `.cohatheme` / `cohatheme1:` format.
- **Security Redlines**: Opt-in login HTTP debug toggle (default off; forcibly stripped along with `LIVEKIT_UIA_*` overrides in `Release`), opt-in encrypted meeting history (default off), explicit session authorization for Copilot account-read tools, plugin signature checks (Windows Authenticode / macOS Team ID / fail-closed on non-macOS POSIX), Android `InternalIntentAuth` & HarmonyOS external-Want auto-join guards, dangerous attachment direct-open blocking, compile-time & JSON secret log redaction, and default binary hardening (`CFG` / `CET` / `ASLR` / `NX` / `RELRO` / `FORTIFY_SOURCE`).
- **Update Verification**: `UpdateService` Ed25519 manifest signatures + anti-rollback watermarks, Windows `WinVerifyTrust` + `"SignPath Foundation"` publisher pinning, Ubuntu 22.04 / 24.04 DEB, Android APK, and HarmonyOS strict pre-CD HAP verification.

</details>

---

## Shared Kernel Architecture

Cohavora isolates all real-time communication and meeting business logic into a **UI-agnostic pure C++20 kernel** (`cohavora_kernel_rtc` + `cohavora_business_core`), exposing stable **dual C11 ABIs** (`cohavora_kernel_c` v4 + `cohavora_business_c` v1, plus `cohavora_media_effect_c`) along with `cohavora_kernel_jni` and `cohavora_ohos_napi` bridges. Platform clients only handle native UI rendering and OS media capture/presentation without duplicating protocol or session state machines.

```mermaid
flowchart LR
    A["Network & WebRTC Callbacks"] --> B["Session Strand (Serialized)"]
    B --> C["C++20 Kernel (cohavora_kernel_rtc + business_core)"]
    C --> D["Direct C++ / Immutable Snapshots"]
    D --> E["Windows / Ubuntu Qt Clients"]
    C --> F["Dual C11 ABI (v4 / v1) / JNI / NAPI"]
    F --> G["Android / HarmonyOS / Host Skeletons"]
```

- **Standalone pure-kernel SDK build**: Pass `-DCOHAVORA_BUILD_KERNEL_ONLY=ON` (via Dev & Release `kernel-*` presets) to build the pure C++20 kernel and dual C11 ABI libraries without Qt; this mode disables CLI samples even if requested.
- **CLI samples**: Configure with `-DCOHAVORA_BUILD_KERNEL_ONLY=OFF -DCOHAVORA_BUILD_SAMPLES=ON`, then build `simple_room` / `simple_rpc` (and `cohavora_media_broadcaster` on Windows). The `windows-x64` configure preset enables samples by default while its build preset targets `cohavora_app` only.
- **Key entry points**: [C11 Kernel ABI v4](src/kernel_c/cohavora_kernel_c.h) · [C11 Business ABI v1](src/business_c/cohavora_business_c.h) · [Media Effects C ABI](src/kernel_c/cohavora_media_effect_c.h) · [Meeting Coordinator](src/core/meeting_coordinator.cpp) · [JNI Bridge](src/kernel_jni/) · [HarmonyOS NAPI Bridge](src/kernel_ohos_napi/) · [Kernel Build Presets](docs/guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios)

---

## Platforms & Prebuilt Releases

| Platform | Status | Kernel Binding & UI Stack | Media & Native Capabilities | Build Guide |
| --- | --- | --- | --- | --- |
| **Windows x64** | **Adapted (Full Desktop)** | Direct C++20 + static Qt 6.11.0 (QRhi/QSB glass themes, DWM frameless, MVD) | Builtin DX11 / OpenGL renderers, D3D11VA zero-copy decode (H.264/H.265/VP9/AV1), NVENC/QSV/AMF, WGC/D3D11 zero-copy screen share (static-frame throttling), system audio, remote control, ONNX Runtime & GTCRN effects | [Windows](docs/guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) |
| **Ubuntu 22.04+ / 24.04 x64** | **Adapted (Full Desktop)** | Direct C++20 + static Qt 6.11.0 (default prebuilt, Wayland + XCB; optional legacy Qt 5.15.18) (`ubuntu-x64` / `ubuntu-meeting`) | V4L2 camera, Wayland PipeWire ScreenCast + native X11 capture fallback (`XShm`/`XComposite`/`XRandR`, static-frame throttling), PulseAudio system audio monitor, Secret Service credential store, optional VAAPI/NVENC/QSV | [Linux (Ubuntu)](docs/guides/BUILD.md#ubuntu-2404-x64-source-builds) |
| **Android (`arm64-v8a`)** | **Adapted (Full Mobile)** | `libcohavora_kernel_jni.so` (JNI → Dual C11 ABI v4/v1) + Jetpack Compose (API 24–35, 16 KB page aligned) + optional `:plugin-ai-litert` / `:plugin-ai-qnn` / `:plugin-asr` | AAudio low-latency audio, native H.264 & zero-copy Surface screen share, PiP, system audio share, FCM/MiPush wake-up, full-window glass theme, MediaPipe V2 & split-screen live effects, whiteboard & AI Copilot | [Android](docs/guides/BUILD.md#android-client--jni-kernel-build) |
| **HarmonyOS NEXT** | **Adapted (Multi-Module)** | `libcohavora_ohos_napi.so` (NAPI → Dual C11 ABI v4/v1) + ArkTS / ArkUI (`API 20 / 6.0.0(20)`, static STL release preset) | `OHAudio`, `AVCodec`, `OH_NativeBuffer` / `native_vsync` zero-copy pipeline (`arm64-v8a` / `x86_64`), PiP (`typeNode XComponent`), MindSpore Lite & split-screen live effects, full-window glass theme, annotation/whiteboard, bounded HAP updater | [HarmonyOS NEXT](docs/guides/BUILD.md#harmonyos-next-client--napi-kernel-build) |
| **macOS / iOS (`arm64`)** | **Skeleton Only (Not Yet Adapted)** | Pure kernel presets (Dev & Release) + Dual C11 ABI (`CohavoraKernelC` / `CohavoraBusinessC`) & ObjC++ host skeleton (`samples/ios_kernel_host/`) | Swift modulemaps, VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent` contract stubs, Metal & CoreML+Vision hooks — **no full client UI or device adaptation yet** | [Skeleton Notes](docs/guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) |

### Prebuilt Release Artifacts & Checksums

| Platform | Release Assets | Verification & Notes | Workflow |
| --- | --- | --- | --- |
| **Windows x64** | `Cohavora-<version>-windows-x64-Setup.exe` (SignPath two-pass) or `Cohavora-<version>-windows-x64-unsigned-Setup.exe` | Per-artifact `*-sha256sums.txt`; portable ZIP available locally via `cpack` | [`windows-release-signpath.yml`](.github/workflows/windows-release-signpath.yml) |
| **Ubuntu 22.04+ / 24.04 amd64** | `Cohavora-<version>-Ubuntu22.04-amd64.deb` & stripped `.tar.xz` | Built in `ubuntu:22.04` baseline (`GLIBC <= 2.35` / `GLIBCXX <= 3.4.30`), separated `.ddeb` debug symbols, optional LGPL VAAPI archive + `*-sha256sums.txt` | [`linux-release.yml`](.github/workflows/linux-release.yml) |
| **Android `arm64-v8a`** | Signed `Cohavora-<version>-android-arm64-release.apk` / `directRelease.apk` | `*-sha256sums.txt`; Google Play `.aab` preserved in workflow Actions artifacts | [`android-release.yml`](.github/workflows/android-release.yml) |
| **HarmonyOS NEXT `arm64-v8a`** | Signed `Cohavora-<version>-ohos-arm64-release.hap` (`com.cohavora.app`) | `*-sha256sums.txt`; signed AppGallery `.app` preserved in workflow Actions artifacts | [`harmony-release.yml`](.github/workflows/harmony-release.yml) |

---

## Building from Source

- **Full Build Guide**: [docs/guides/BUILD.md](docs/guides/BUILD.md) — requires **CMake >= 3.28**; uses [CMakePresets.json](CMakePresets.json) (including Windows MSVC PGO `windows-x64-pgo-gen` / `windows-x64-pgo-use` and cross-platform Dev & Release `kernel-*` presets) or helper scripts ([build/configure.bat](build/configure.bat) / [build/configure.sh](build/configure.sh)) that fetch SHA-256 verified WebRTC / static Qt 6.11.0 / optional `h265-runtime` archives from **[cohavora-archive Releases](https://github.com/a980374208/cohavora-archive/releases)**.
- **Platform Shortcuts**: [Shared Kernel](docs/guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) · [Windows](docs/guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) · [Linux (Ubuntu)](docs/guides/BUILD.md#ubuntu-2404-x64-source-builds) · [Android](docs/guides/BUILD.md#android-client--jni-kernel-build) · [HarmonyOS NEXT](docs/guides/BUILD.md#harmonyos-next-client--napi-kernel-build)
- **AI-Assisted Windows Setup**: Copy [build/prompts/windows-build-assistant.txt](build/prompts/windows-build-assistant.txt) to a coding agent with terminal access to inspect VS / CMake / vcpkg and walk through the build automatically.

---

## Documentation, Tools & License

- **[Packaging & Signed Update Manifests](docs/guides/PACKAGING.md)** — 4-platform GitHub Actions Draft-Release guardrails, SignPath two-pass & unsigned community modes, DEB / `.tar.xz` / APK / AAB / HAP packaging, and Ed25519 signed update manifests.
- **[Code Signing Policy](docs/CODE_SIGNING_POLICY.md)** — Free code signing provided by [SignPath.io](https://signpath.io/), certificate by [SignPath Foundation](https://signpath.org/).
- **[Web Theme Designer](web/theme_designer/README.md)** — Standalone offline WebGL 1/2 dynamic theme studio and `.cohatheme` / `cohatheme1:` packager (optional Emscripten WASM validation).
- **[Perf Score Dashboard](web/perf_score_dashboard/README.md)** — Standalone zero-dependency loopback PassMark dual-anchor performance dashboard for Cohavora desktop clients (controls default-off whitebox perf probes, 8-role CPU attribution, offline replay & A/B diff).
- **[Open Source Dependencies & Third-Party Notices](docs/THIRD_PARTY_NOTICES.md)** — Full third-party component list and binary distribution compliance notes.
- **[License](LICENSE)** — Cohavora's own source code is licensed under the **Apache License 2.0**.

---

## Contributing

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
