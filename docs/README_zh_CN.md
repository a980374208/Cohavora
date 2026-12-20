<div align="center">

# Cohavora

**基于 C++20 与 WebRTC 的跨平台原生音视频会议客户端及实时通信内核**

原生对接 **LiveKit** 实时音视频服务与 **Cohavora Server** 企业业务后端——告别 Electron 臃肿，共享纯 C++ 核心、全链路硬件加速与内置 AI 协作能力。

[English](../README.md) · [简体中文](README_zh_CN.md)

[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](../LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](../CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![Platforms](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#各端应用与适配基于内核层)

> **Windows / Linux / Android 预编译安装包即将上线。**  
> 欢迎先点亮 **Star** 或 **Watch → Releases** 订阅发布通知；现在即可通过内置的 [AI 辅助构建提示词](../build/prompts/windows-build-assistant.txt) 快速完成源码编译体验。

<!-- TODO: 将 15-30 秒演示 GIF 或桌面端+移动端拼接截图放至 assets/hero-demo.gif 后取消下方注释 -->
<!-- ![Cohavora 界面预览](assets/hero-demo.gif) -->

</div>

---

## 为什么选择 Cohavora？

市面上多数开源会议客户端基于 Electron 套壳，或桌面与移动端各自维护一套割裂的信令/状态代码。**Cohavora** 选择了一条彻底的原生路线：

- **🚀 纯正原生性能（零 Electron）**：桌面端采用 **C++20 + Qt 5.15**（DirectX 11 / OpenGL 渲染后端与原生 DWM 无边框窗口），移动端覆盖 **Android Jetpack Compose** 与 **HarmonyOS NEXT ArkTS / ArkUI**，并预留 **Apple C11 ABI + Swift modulemap** 骨架。
- **🧠 一套共享 C++20 内核 + 双 C11 ABI**：音视频会话、`Session Strand` 串行调度、重连状态机、E2EE、白板模型与业务编排全部收敛在 `cohavora_kernel` + `cohavora_business_core`，通过 `cohavora_kernel_c`、`cohavora_business_c`、JNI 与鸿蒙 NAPI 驱动各端，**移动端不维护影子状态机**。
- **🎥 硬件优先与零拷贝媒体管线**：集成自研 [WebRTC 硬件编码分支](https://github.com/a980374208/webrtc_hardEncoder)（NVENC / Intel QSV / AMD AMF / 移动端原生硬编）、Windows D3D11 旋转显示器零拷贝屏幕共享与本应用窗口自排除、独立音轨系统声音共享，以及支持自动熔断回退的跨端音视频特效插件管线。
- **🤖 AI 原生会议协作体验**：支持流式 ASR 实时浮动字幕与同传翻译（OpenAI Realtime / 阿里 DashScope / 火山引擎 SAUC）、支持工具调用的多模态 AI Copilot、智能会议纪要、多页矢量协作白板、共享批注、远程控制（本地输入优先仲裁）、弹幕投票与纯 C++ 48 kHz WAV 本地录音。
- **🔌 30 秒 LiveKit 直连，或接入完整企业业务**：仅凭 LiveKit WebSocket 地址与 JWT 令牌即可“游客访问”直连入会；接入 [cohavora-server](https://github.com/a980374208/cohavora-server) 后端后，可解锁账号登录、企业组织架构树、日程预约、移动端双通道推送来电唤醒与房间级防降级 E2EE。

---

## 共享内核层（核心底座）

Cohavora 将全部实时通信与会议业务能力抽离为 **无 UI 依赖的纯 C++20 共享内核**（`cohavora_kernel_rtc` + `cohavora_business_core`），向上暴露稳定的 **双 C11 ABI**（`cohavora_kernel_c` + `cohavora_business_c`）以及 JNI、鸿蒙 NAPI 桥接。各端客户端只负责原生 UI 与平台音视频采集/渲染，不重复实现协议或业务状态机。

- **内核层承载能力**：WebRTC 媒体传输、LiveKit 信令与区域/重连状态机、`Session Strand` 串行回调调度、房间级 E2EE 策略与密钥处理、协作白板与远程控制状态机、AI Copilot / 流式 ASR / 实时同传翻译 / 智能纪要、48 kHz 纯 C++ 本地 WAV 录音，以及企业账号/组织架构/1v1 呼叫编排。
- **独立纯内核构建**：开启 `-DCOHAVORA_BUILD_KERNEL_ONLY=ON` 即可跳过 Qt，单独输出纯 C++ / 双 C11 ABI 静态库与命令行示例（`simple_room`、`simple_rpc`）。
- **核心入口**：[C11 内核接口](../src/kernel_c/cohavora_kernel_c.h) · [C11 业务接口](../src/business_c/cohavora_business_c.h) · [会议协调器](../src/core/meeting_coordinator.cpp) · [JNI 桥接](../src/kernel_jni/) · [纯内核构建说明](guides/BUILD_zh_CN.md#跨平台纯-c-内核与-applemacos--ios宿主构建)

```mermaid
flowchart LR
    A["网络与 WebRTC 回调"] --> B["Session Strand 串行处理"]
    B --> C["C++20 共享内核 (cohavora_kernel_rtc + core)"]
    C --> D["C++ 直连 / 不可变快照"]
    D --> E["Windows / Ubuntu Qt 客户端"]
    C --> F["双 C11 ABI / JNI / NAPI 桥接"]
    F --> G["Android / HarmonyOS / 宿主骨架"]
```

---

## 各端应用与适配（基于内核层）

以下各端均建立在上述共享内核层之上：

| 平台 | 适配状态 | 内核接入与界面宿主层 | 媒体与原生平台能力 | 构建说明 |
| --- | --- | --- | --- | --- |
| **Windows x64** | **已适配（完整桌面端）** | C++20 直连内核 + Qt 6.11.0（QRhi/QSB 着色器、DWM 无边框、MVD 树/列表） | DX11 / OpenGL 渲染器、NVENC/QSV/AMF 硬编、可选 HEVC 解码、D3D11 零拷贝投屏、系统声音、远程控制 | [Windows](guides/BUILD_zh_CN.md#windows-桌面构建vs-2026--clion--ninja) |
| **Ubuntu 24.04 x64** | **已适配（基础版 / 开发版）** | C++20 直连内核 + Qt 5.15.18（`ubuntu-meeting` / `ubuntu-x64`） | V4L2 摄像头、Wayland PipeWire 屏幕共享、PulseAudio 系统声音、Secret Service 凭据存储 | [Linux (Ubuntu)](guides/BUILD_zh_CN.md#ubuntu-从源码构建) |
| **Android (arm64-v8a)** | **已适配（完整移动端）** | `libcohavora_kernel_jni.so` JNI 驱动双 C11 ABI + Jetpack Compose（API 24+，16 KB 页对齐） | 原生 H.264、画中画、系统声音共享、FCM/MiPush 来电唤醒、白板与 AI Copilot | [Android](guides/BUILD_zh_CN.md#android-客户端与-jni-内核构建) |
| **HarmonyOS NEXT** | **已适配（多模块客户端）** | `libcohavora_ohos_napi.so` NAPI 桥接双 C11 ABI + ArkTS / ArkUI（API 20 / `6.0.0`） | `OHAudio` / `AVCodec` / `OH_NativeBuffer` 零拷贝链路（`arm64-v8a` / `x86_64`） | [HarmonyOS NEXT](guides/BUILD_zh_CN.md#harmonyos-next-客户端与-napi-内核构建) |
| **macOS / iOS (arm64)** | **仅存在骨架，暂未适配** | 纯内核预设 + 双 C11 ABI（`CohavoraKernelC` / `CohavoraBusinessC`）与 ObjC++ 宿主骨架（`samples/ios_kernel_host/`） | 仅预置 Swift modulemap 与 VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent` 接入契约，**暂无完整客户端 UI 与真机端侧适配** | [骨架说明](guides/BUILD_zh_CN.md#跨平台纯-c-内核与-applemacos--ios宿主构建) |

---

## 快速开始与构建说明

- **构建说明（全平台）**：[guides/BUILD_zh_CN.md](guides/BUILD_zh_CN.md) — 覆盖 CMake 预设与配置脚本（[build/configure.bat](../build/configure.bat) / [build/configure.sh](../build/configure.sh)）：[共享内核层](guides/BUILD_zh_CN.md#跨平台纯-c-内核与-applemacos--ios宿主构建) · [Windows](guides/BUILD_zh_CN.md#windows-桌面构建vs-2026--clion--ninja) · [Linux (Ubuntu)](guides/BUILD_zh_CN.md#ubuntu-从源码构建) · [Android](guides/BUILD_zh_CN.md#android-客户端与-jni-内核构建) · [HarmonyOS NEXT](guides/BUILD_zh_CN.md#harmonyos-next-客户端与-napi-内核构建) *（macOS / iOS 目前仅含内核与宿主骨架，暂未适配）*
- **AI 辅助配置与构建（Windows）**：将 [build/prompts/windows-build-assistant.txt](../build/prompts/windows-build-assistant.txt) 复制给具备本地命令执行能力的 AI 助手，自动探测 VS / CMake / vcpkg 并引导编译
- **30 秒无后端直连体验**：启动客户端 → 「**游客访问**」→「**加入会议**」→ 展开「**高级 LiveKit 连接**」→ 填入 LiveKit `wss://...` 地址与房间 JWT 令牌即可入会（[详情](guides/BUILD_zh_CN.md#加入第一场会议)）

---

## 深入文档与开源许可

- **[打包应用与签名升级清单](guides/PACKAGING_zh_CN.md)** — Windows 便携 ZIP、Authenticode 签名 Inno Setup 安装包、Ubuntu DEB/tar.gz、Android APK/AAB 与 Ed25519 签名更新清单
- **[开源依赖与第三方致谢](THIRD_PARTY_NOTICES.md)** — 完整第三方组件清单（WebRTC、Qt 6.11.0 / 5.15.18、Desktop App Toolkit、Asio、OpenSSL、yyjson、FlatBuffers、mimalloc、Jetpack Compose 等）及二进制分发许可说明
- **[许可证](../LICENSE)** — Cohavora 自有源码采用 **Apache 2.0 许可证**

---

## 欢迎贡献（PRs Welcome）

如果用着哪里不顺手、遇到平台兼容问题，或者有顺手的小改进，都非常欢迎直接 [提交 PR](https://github.com/a980374208/Cohavora/pulls) 或 [开 Issue](https://github.com/a980374208/Cohavora/issues)！

- **小修复 / 体验优化**：直接 Fork 提 PR 即可（尽量一个 PR 聚焦一件事），经过测试的 AI 辅助 PR 同样欢迎。
- **较大新功能或跨端架构调整**：建议先开 Issue 简单对齐方向，避免返工（尤其涉及双 C11 ABI 或五端共享内核契约时）。
- **合入前验证**：跑通修改端对应的构建与测试（如 `ctest --preset windows-x64`、`ctest --preset ubuntu-x64` 或 Android 门禁 `verifyNoKotlinKernelFallbacks`），无需手动修改版本号；合并时会保留原作者提交记录与贡献者标记。
- **详细说明与项目边界**（核心单一真源、E2EE 与安全隐私红线、MVD UI 与 ABI 规范）见 [CONTRIBUTING_zh_CN.md](CONTRIBUTING_zh_CN.md)。

---

## 星际历史

<a href="https://www.star-history.com/#a980374208/Cohavora&Date">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date&theme=dark" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
   <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
 </picture>
</a>
