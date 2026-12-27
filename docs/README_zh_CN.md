<div align="center">

# Cohavora

**基于 C++20 与 WebRTC 的跨平台原生音视频会议客户端及实时通信内核**

原生对接自托管 **LiveKit** 实时音视频服务与 **[cohavora-server](https://github.com/a980374208/cohavora-server)** 企业业务后端——零 Electron 臃肿，共享纯 C++20 核心、全链路硬件加速、默认 Fail-Closed E2EE 与内置 AI 协作助手。

[English](../README.md) · [简体中文](README_zh_CN.md) · [繁體中文](i18n/README_zh_TW.md) · [日本語](i18n/README_ja_JP.md) · [Deutsch](i18n/README_de_DE.md) · [Español](i18n/README_es_ES.md) · [Français](i18n/README_fr_FR.md) · [Italiano](i18n/README_it_IT.md) · [한국어](i18n/README_ko_KR.md)<br/>
[Português (Brasil)](i18n/README_pt_BR.md) · [Русский](i18n/README_ru_RU.md) · [Türkçe](i18n/README_tr_TR.md) · [Polski](i18n/README_pl_PL.md) · [Čeština](i18n/README_cs_CZ.md) · [العربية](i18n/README_ar_SA.md) · [Tiếng Việt](i18n/README_vi_VN.md) · [Bahasa Indonesia](i18n/README_id_ID.md)

[![Releases](https://img.shields.io/github/v/release/a980374208/Cohavora?include_prereleases&label=Release&color=0969da)](https://github.com/a980374208/Cohavora/releases)
[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](../LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](../CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![Platforms](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#各端适配与预编译发版)

[快速开始](#3-步快速开始) · [对比与选型](#对比与选型) · [核心特性](#核心特性) · [共享内核](#共享内核架构) · [各端与发版](#各端适配与预编译发版) · [源码构建](#从源码构建) · [文档与工具](#深入文档工具与许可) · [欢迎贡献](#欢迎贡献)

</div>

---

## 演示视频与多端实机预览

https://github.com/user-attachments/assets/6aff8962-56ee-42f7-82fc-5b1481c3d747

![Cohavora 多端主界面、动态玻璃主题、AI Copilot 与实时语音听写预览](assets/preview-workspace.jpg)
*多端工作区预览：Android 深色玻璃主题、Windows 桌面端星光玻璃主题（含 AI Copilot 与实时语音听写）以及 HarmonyOS NEXT 主页。*

![Cohavora 百路会议画廊与实时遥测跨端预览](assets/preview-meeting-telemetry.jpg)
*多端会中与实时遥测预览：Android、Windows（103 人画廊视图 + Meeting Telemetry Live）与 HarmonyOS NEXT。*

---

## 3 步快速开始

1. **下载预编译产物**：前往 **[Releases](https://github.com/a980374208/Cohavora/releases)** 下载四端安装包（Windows x64 `.exe`、Ubuntu 22.04+ / 24.04 `.deb` 与 `.tar.xz`、Android arm64 `.apk`、HarmonyOS NEXT arm64 `.hap`，均附独立 `<artifact>-sha256sums.txt`），或选择[从源码构建](#从源码构建)。
2. **准备 LiveKit 服务（自托管或云端）**：可通过 [cohavora-server](https://github.com/a980374208/cohavora-server) 的 Docker Compose 配置（[`deployments/docker-compose.yml`](https://github.com/a980374208/cohavora-server/blob/main/deployments/docker-compose.yml)）一键部署 LiveKit 与配套企业业务后端。
3. **30 秒直连入会**：启动 Cohavora → 「**游客访问**」→「**加入会议**」→ 展开「**高级 LiveKit 连接**」→ 填入 `wss://...` 地址与房间 JWT 令牌（[详情](guides/BUILD_zh_CN.md#加入第一场会议)）；或登录 `cohavora-server` 使用企业账号、组织架构树、日程预约（含会议密码）、1v1 推送来电唤醒与房间级强制 E2EE。

---

## 对比与选型

| 维度 | **Cohavora** | **网页端 / Electron 套壳**（如 Jitsi Web / 桌面套壳） | **闭源商业软件**（如 Zoom / Teams） |
| --- | --- | --- | --- |
| **运行时与内存** | 原生 **C++20 + Qt**（无 Chromium）· Win11 实测空闲/稳态私有内存 ~87 MiB（百路画廊会中 ~815 MiB / CPU ~1.8%） | 依赖完整浏览器引擎，通常内存与 CPU 占用更高 | 闭源客户端，资源占用因平台而异 |
| **安装包体积** | Windows x64 安装包 ~21.5 MiB（`lzma2/ultra64`；全静态单文件 `Cohavora.exe` ~68 MiB） | Electron 桌面包通常体积较大 | 视平台而定 |
| **自托管与隐私** | **自托管 LiveKit & Cohavora Server**，默认 Fail-Closed E2EE（`FrameCryptor`），不绑定厂商云 | 视具体产品（Jitsi 支持自建） | 以商业云为主，数据与协议受限 |
| **内置助手与协作** | 流式 ASR 字幕、AI Copilot、白板、批注、远程控制、本地 WAV 录音 | 通常依赖插件或外部机器人 | 多为付费增值或企业版功能 |
| **多端共享核心** | **Windows / Linux / Android / HarmonyOS** 共享一套 C++20 核心（Apple 预留骨架） | 通过 Web UI 复用 | 多端各自维护独立代码库 |

> [!NOTE]
> **当前已知限制**
> - **Windows**：在 **SignPath Foundation** 正式代码签名审核通过前，当前通过公开 GitHub Actions 提供未签名社区安装包（`Cohavora-<版本>-windows-x64-unsigned-Setup.exe`，运行前请核对对应 `-sha256sums.txt`）；应用内自动更新强制校验 `WinVerifyTrust`，待正式签名启用后生效。
> - **Ubuntu 22.04+ / 24.04**：CI 已使用静态 Qt 6.11.0 自动产出完整 UI 的 `.deb` / `.tar.xz` 安装包；Linux 长稳调优、被控端远程输入注入（fail-closed）与 XCB 控制端键盘映射，以及 Linux `E2EE Required` 仍在持续推进。
> - **macOS / iOS**：目前仅含纯 C++20 内核 / 双 C11 ABI 与宿主骨架（`samples/ios_kernel_host/`），暂未适配完整客户端 UI 与真机端侧能力。

---

## 核心特性

- **🚀 纯正原生性能（零 Electron）**：Windows 与 Ubuntu 22.04+/24.04 桌面端采用 **C++20 + 静态 Qt 6.11**（QRhi/QSB 全窗动态玻璃主题、40%–100% 面板不透明度、静态链接 DX11 / OpenGL 渲染器，Windows 支持 DWM 无边框，Linux 兼容可选 Qt 5.15），移动端覆盖 **Android Jetpack Compose** 与 **HarmonyOS NEXT ArkTS / ArkUI**。
- **🧠 一套 C++20 共享内核 + 双 C11 ABI（v4 / v1）**：`cohavora_kernel_rtc` + `cohavora_business_core` 统一承载 WebRTC/LiveKit 会话、`Session Strand` 串行调度、重连与断连分类、E2EE、白板与远程控制状态、统一会控权威矩阵、Copilot/ASR 与更新验签——经由**双 C11 ABI**（`cohavora_kernel_c` v4 + `cohavora_business_c` v1）、JNI 与鸿蒙 NAPI 驱动各端，移动端不维护影子状态机。
- **🎥 硬件优先、零拷贝媒体与 AI 音视频特效**：集成自研 [WebRTC 硬件编码分支](https://github.com/a980374208/webrtc_hardEncoder)（NVENC / Intel QSV / AMD AMF / Android 与鸿蒙原生硬编），落地统一四维视频发布与并发硬编预算治理、Windows 共享 D3D11 零拷贝管线（WGC/MF、D3D11VA H.264/H.265/VP9/AV1 及 SVC 回退）、跨端屏幕共享静态帧降频（`Active → 3 fps → 1 fps`）、量化 INT8 **GTCRN** 音频降噪，以及支持自动熔断回退的 GPU 视频特效（升级版人像分割、MediaPipe V2 美颜形变、默认 Fail-Closed 的虚拟背景隐私护盾、移动端分屏实时特效预览）。
- **🤖 AI 原生协作与跨端动态主题**：支持流式 ASR 实时浮动字幕与同传翻译（OpenAI Realtime / 阿里 DashScope / 火山引擎 SAUC，及可选离线 **Sherpa-ONNX** / **Vosk**）、支持工具调用与共享追问建议的多模态 AI Copilot、智能会议纪要、多页矢量白板、共享批注、远程控制、弹幕投票、纯 C++ 48 kHz WAV 本地录音，以及搭配离线 [Web 主题设计器](../web/theme_designer/README.md) 的统一动态玻璃主题。
- **🛡️ 默认安全防线与跨端签名更新**：默认 Fail-Closed 房间级 E2EE（`FrameCryptor`）、默认仅允许 HTTPS、`COHARCH2`（`AES-256-GCM` + 系统 Keystore）本地归档加密、跨端统一会控权威矩阵、外部插件签名强制校验、默认二进制加固，以及覆盖全部四个发版平台的共享核心 Ed25519 签名更新清单与防回滚水位。
- **🔌 30 秒直连 LiveKit 或完整企业套件**：游客模式仅凭 LiveKit 地址与 JWT 即可直连入会；接入 [cohavora-server](https://github.com/a980374208/cohavora-server) 后解锁企业账号、组织架构树、日程预约（含会议密码）、移动端双通道推送来电唤醒（FCM / MiPush）与房间级强制 E2EE。

<details>
<summary><strong>架构、媒体与安全工程细节（展开查看）</strong></summary>

- **内核与 ABI 契约**：`#pragma pack(push, 8)` 零拷贝 Direct-Buffer 热流视图、FlatBuffers `CHV4` 事件、Protobuf `LITE_RUNTIME` + Arena、`yyjson`、`PFFFT`、可选 `mimalloc`、静态契约门禁（`verifyNoKotlinKernelFallbacks`、`verify_client_contracts.py`）与共享 `ClassifyRoomDisconnect`。
- **桌面 UI 与媒体管线**：非阻塞 `WindowModal` 对话框、非模态单实例设置窗口、全端语言选择器原生名称展示、Windows 旋转显示器本应用窗口自排除屏幕共享、独立音轨系统声音共享、MediaPipe V2 478 点双脸语义、无光晕虚化、Ed25519 签名按需 `mmap` 模型包、STR R-Tree 白板空间索引、远程控制本地输入优先仲裁与 Windows 特权系统按键过滤，以及 `.cohatheme` / `cohatheme1:` 主题格式。
- **安全红线**：登录页提供默认关闭的显式 HTTP 调试开关（`Release` 构建强制剥离调试选项与 `LIVEKIT_UIA_*` 覆写）、默认关闭的加密会议历史落盘开关、Copilot 账号只读工具显式会话授权、外部插件签名校验（Windows Authenticode / macOS Team ID / 非 macOS POSIX fail-closed）、Android `InternalIntentAuth` 与鸿蒙外部 Want 防自动入会守卫、危险附件直开拦截、编译期与 JSON 密钥日志脱敏，以及默认二进制加固（`CFG` / `CET` / `ASLR` / `NX` / `RELRO` / `FORTIFY_SOURCE`）。
- **更新验签**：`UpdateService` Ed25519 签名清单与防回滚水位、Windows `WinVerifyTrust` + `"SignPath Foundation"` 发布者固定、Ubuntu 22.04 / 24.04 DEB、Android APK 与鸿蒙严格 pre-CD HAP 校验。

</details>

---

## 共享内核架构

Cohavora 将全部实时通信与会议业务能力抽离为 **无 UI 依赖的纯 C++20 共享内核**（`cohavora_kernel_rtc` + `cohavora_business_core`），向上暴露稳定的 **双 C11 ABI**（`cohavora_kernel_c` v4 + `cohavora_business_c` v1，以及 `cohavora_media_effect_c`）与 `cohavora_kernel_jni`、`cohavora_ohos_napi` 桥接。各端客户端只负责原生 UI 与平台音视频采集/渲染，不重复实现协议或业务状态机。

```mermaid
flowchart LR
    A["网络与 WebRTC 回调"] --> B["Session Strand 串行处理"]
    B --> C["C++20 共享内核 (cohavora_kernel_rtc + business_core)"]
    C --> D["C++ 直连 / 不可变快照"]
    D --> E["Windows / Ubuntu Qt 客户端"]
    C --> F["双 C11 ABI (v4 / v1) / JNI / NAPI 桥接"]
    F --> G["Android / HarmonyOS / 宿主骨架"]
```

- **独立纯内核构建**：开启 `-DCOHAVORA_BUILD_KERNEL_ONLY=ON`（对应各端 Dev / Release `kernel-*` 预设）即可跳过 Qt 单独构建纯 C++20 内核与双 C11 ABI 静态库；此模式即使请求示例也会自动禁用命令行示例。
- **命令行示例**：配置 `-DCOHAVORA_BUILD_KERNEL_ONLY=OFF -DCOHAVORA_BUILD_SAMPLES=ON` 后显式构建 `simple_room` / `simple_rpc`（Windows 另含 `cohavora_media_broadcaster`）；`windows-x64` 配置预设默认开启示例，但其构建预设默认仅编译 `cohavora_app`。
- **核心入口**：[C11 内核接口 v4](../src/kernel_c/cohavora_kernel_c.h) · [C11 业务接口 v1](../src/business_c/cohavora_business_c.h) · [媒体特效 C 接口](../src/kernel_c/cohavora_media_effect_c.h) · [会议协调器](../src/core/meeting_coordinator.cpp) · [JNI 桥接](../src/kernel_jni/) · [鸿蒙 NAPI 桥接](../src/kernel_ohos_napi/) · [纯内核构建说明](guides/BUILD_zh_CN.md#跨平台纯-c-内核与-applemacos--ios宿主构建)

---

## 各端适配与预编译发版

| 平台 | 适配状态 | 内核接入与界面宿主层 | 媒体与原生平台能力 | 构建说明 |
| --- | --- | --- | --- | --- |
| **Windows x64** | **已适配（完整桌面端）** | C++20 直连内核 + 静态 Qt 6.11.0（QRhi/QSB 玻璃主题、DWM 无边框、MVD 树/列表） | 内建 DX11 / OpenGL 渲染器、D3D11VA 零拷贝硬解（H.264/H.265/VP9/AV1）、NVENC/QSV/AMF 硬编、WGC/D3D11 零拷贝投屏（静态帧降频）、系统声音、远程控制、ONNX Runtime 与 GTCRN 特效 | [Windows](guides/BUILD_zh_CN.md#windows-桌面构建vs-2026--clion--ninja) |
| **Ubuntu 22.04+ / 24.04 x64** | **已适配（完整桌面端）** | C++20 直连内核 + 静态 Qt 6.11.0（预编译默认，含 Wayland 与 XCB；兼容旧版可选 Qt 5.15.18）（`ubuntu-x64` / `ubuntu-meeting`） | V4L2 摄像头、Wayland PipeWire ScreenCast + 原生 X11 采屏回退（`XShm`/`XComposite`/`XRandR`，支持静态帧降频）、PulseAudio 系统声音、Secret Service 凭据存储、可选 VAAPI/NVENC/QSV | [Linux (Ubuntu)](guides/BUILD_zh_CN.md#ubuntu-从源码构建) |
| **Android (`arm64-v8a`)** | **已适配（完整移动端）** | `libcohavora_kernel_jni.so`（JNI → 双 C11 ABI v4/v1）+ Jetpack Compose（API 24–35，16 KB 页对齐）+ 可选 `:plugin-ai-litert` / `:plugin-ai-qnn` / `:plugin-asr` | AAudio 低延迟音频、原生 H.264 与 Surface 零拷贝屏幕共享、画中画、系统声音共享、FCM/MiPush 来电唤醒、全窗玻璃主题、MediaPipe V2 与分屏实时特效预览、白板与 AI Copilot | [Android](guides/BUILD_zh_CN.md#android-客户端与-jni-内核构建) |
| **HarmonyOS NEXT** | **已适配（多模块客户端）** | `libcohavora_ohos_napi.so`（NAPI → 双 C11 ABI v4/v1）+ ArkTS / ArkUI（`API 20 / 6.0.0(20)`，含静态 STL Release 预设） | `OHAudio` / `AVCodec` / `OH_NativeBuffer` 与 `native_vsync` 零拷贝链路（`arm64-v8a` / `x86_64`）、画中画 PiP（`typeNode XComponent`）、MindSpore Lite 与分屏实时特效预览、全窗玻璃主题、批注/白板、有界 HAP 更新器 | [HarmonyOS NEXT](guides/BUILD_zh_CN.md#harmonyos-next-客户端与-napi-内核构建) |
| **macOS / iOS (`arm64`)** | **仅存在骨架，暂未适配** | 纯内核预设（Dev / Release）+ 双 C11 ABI（`CohavoraKernelC` / `CohavoraBusinessC`）与 ObjC++ 宿主骨架（`samples/ios_kernel_host/`） | 仅预置 Swift modulemap、VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent` 契约以及 Metal / CoreML+Vision 推理钩子，**暂无完整客户端 UI 与真机端侧适配** | [骨架说明](guides/BUILD_zh_CN.md#跨平台纯-c-内核与-applemacos--ios宿主构建) |

### 预编译发版产物与校验

| 平台 | 发版产物 | 校验与说明 | 工作流 |
| --- | --- | --- | --- |
| **Windows x64** | `Cohavora-<版本>-windows-x64-Setup.exe`（SignPath 两段式）或 `Cohavora-<版本>-windows-x64-unsigned-Setup.exe` | 独立 `*-sha256sums.txt`；本地仍可通过 `cpack` 生成便携 ZIP | [`windows-release-signpath.yml`](../.github/workflows/windows-release-signpath.yml) |
| **Ubuntu 22.04+ / 24.04 amd64** | `Cohavora-<版本>-Ubuntu22.04-amd64.deb` 与 strip 后的 `.tar.xz` | 在 `ubuntu:22.04` 基线容器构建（`GLIBC <= 2.35` / `GLIBCXX <= 3.4.30`），分离 `.ddeb` 调试符号并附可选 LGPL VAAPI 归档 + `*-sha256sums.txt` | [`linux-release.yml`](../.github/workflows/linux-release.yml) |
| **Android `arm64-v8a`** | 已签名 `Cohavora-<版本>-android-arm64-release.apk` / `directRelease.apk` | 独立 `*-sha256sums.txt`；Google Play `.aab` 包保留在对应工作流的 Actions Artifacts 中 | [`android-release.yml`](../.github/workflows/android-release.yml) |
| **HarmonyOS NEXT `arm64-v8a`** | 已签名 `Cohavora-<版本>-ohos-arm64-release.hap`（包名 `com.cohavora.app`） | 独立 `*-sha256sums.txt`；已签名 AppGallery `.app` 包保留在对应工作流的 Actions Artifacts 中 | [`harmony-release.yml`](../.github/workflows/harmony-release.yml) |

---

## 从源码构建

- **完整构建指南**：[guides/BUILD_zh_CN.md](guides/BUILD_zh_CN.md) — 最低要求 **CMake >= 3.28**；使用 [CMakePresets.json](../CMakePresets.json)（含 Windows MSVC PGO 预设 `windows-x64-pgo-gen` / `windows-x64-pgo-use` 及各端 Dev / Release `kernel-*` 预设）或配置脚本（[build/configure.bat](../build/configure.bat) / [build/configure.sh](../build/configure.sh)），默认从公开 **[cohavora-archive Releases](https://github.com/a980374208/cohavora-archive/releases)** 拉取经 SHA-256 校验的 WebRTC / 静态 Qt 6.11.0 / 可选 `h265-runtime` 预编译归档。
- **各端快捷入口**：[共享内核层](guides/BUILD_zh_CN.md#跨平台纯-c-内核与-applemacos--ios宿主构建) · [Windows](guides/BUILD_zh_CN.md#windows-桌面构建vs-2026--clion--ninja) · [Linux (Ubuntu)](guides/BUILD_zh_CN.md#ubuntu-从源码构建) · [Android](guides/BUILD_zh_CN.md#android-客户端与-jni-内核构建) · [HarmonyOS NEXT](guides/BUILD_zh_CN.md#harmonyos-next-客户端与-napi-内核构建)
- **AI 辅助配置与构建（Windows）**：将 [build/prompts/windows-build-assistant.txt](../build/prompts/windows-build-assistant.txt) 复制给具备本地命令执行能力的 AI 助手，自动探测 VS / CMake / vcpkg 并引导编译。

---

## 深入文档、工具与许可

- **[打包应用与签名升级清单](guides/PACKAGING_zh_CN.md)** — 四端 GitHub Actions Draft-Release 护栏、SignPath 两段式与未签名社区安装器模式、DEB / `.tar.xz` / APK / AAB / HAP 打包，以及覆盖四端的 Ed25519 签名更新清单。
- **[代码签名政策（Code Signing Policy）](CODE_SIGNING_POLICY.md)** — 免费 Windows 代码签名由 [SignPath.io](https://signpath.io/) 提供，证书由 [SignPath Foundation](https://signpath.org/) 签发。
- **[Web 主题设计器](../web/theme_designer/README.md)** — 独立离线 WebGL 1/2 动态主题工作台与 `.cohatheme` / `cohatheme1:` 打包工具（可选 Emscripten WASM 校验）。
- **[性能评分面板（Perf Score Dashboard）](../web/perf_score_dashboard/README.md)** — 独立零依赖本地回环 PassMark 双锚点性能评分面板（控制默认关闭的白盒性能探针、8 角色 CPU 归因、离线回放与 A/B 对比）。
- **[开源依赖与第三方致谢](THIRD_PARTY_NOTICES.md)** — 完整第三方组件清单与二进制分发许可说明。
- **[许可证](../LICENSE)** — Cohavora 自有源码采用 **Apache 2.0 许可证**。

---

## 欢迎贡献

如果用着哪里不顺手、遇到平台兼容问题，或者有顺手的小改进，都非常欢迎直接 [提交 PR](https://github.com/a980374208/Cohavora/pulls) 或 [开 Issue](https://github.com/a980374208/Cohavora/issues)！

- **小修复 / 体验优化**：直接 Fork 提 PR 即可（尽量一个 PR 聚焦一件事），经过测试的 AI 辅助 PR 同样欢迎。
- **较大新功能或跨端架构调整**：建议先开 Issue 简单对齐方向，避免返工（尤其涉及双 C11 ABI 或五端共享内核契约时）。
- **合入前验证**：跑通修改端对应的构建与测试（如 `ctest --preset windows-x64`、`ctest --preset ubuntu-x64`、Android 门禁 `verifyNoKotlinKernelFallbacks`，以及跨端 ABI / i18n / 版本同步 / OHOS / Android 契约检查 `python build/checks/verify_client_contracts.py`），无需手动修改版本号；合并时会保留原作者提交记录与贡献者标记。
- **详细说明与项目边界**（核心单一真源、E2EE 与安全隐私红线、MVD UI 与 ABI 规范）见 [CONTRIBUTING_zh_CN.md](CONTRIBUTING_zh_CN.md)。

---

## Star 趋势

<a href="https://www.star-history.com/#a980374208/Cohavora&Date">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date&theme=dark" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
   <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
 </picture>
</a>
