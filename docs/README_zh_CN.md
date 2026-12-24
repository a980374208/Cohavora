<div align="center">

# Cohavora

**基于 C++20 与 WebRTC 的跨平台原生音视频会议客户端及实时通信内核**

原生对接 **LiveKit** 实时音视频服务与 **Cohavora Server** 企业业务后端——告别 Electron 臃肿，共享纯 C++ 核心、全链路硬件加速与内置操作助手/AI 协作能力。

> **为什么选 Cohavora 而不是网页端、Jitsi 或 Zoom？**  
> **原生 C++ 桌面性能与低内存占用** + **支持自托管 LiveKit（隐私优先、默认 Fail-Closed E2EE）** + **内置操作助手与会议协作工具**——无需随应用塞进一整套 Chromium 浏览器。

[English](../README.md) · [简体中文](README_zh_CN.md)

[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](../LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](../CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![Platforms](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#各端应用与适配基于内核层)

<!-- ====================================================================== -->
<!-- [待替换 #1] 一键下载安装包（Releases）链接与版本说明                     -->
<!-- 首个 GitHub Release（.exe / .deb / .apk）发布后请更新下方链接与版本号    -->
<!-- ====================================================================== -->
**[⬇️ 前往 Releases 下载最新版安装包 — 待替换：补充直链 / 版本号，例如 `v0.1.0`](https://github.com/a980374208/Cohavora/releases)**  
*（Windows `.exe` · Linux `.deb` · Android `.apk` — **预编译安装包即将上线**；欢迎先点亮 **Star** 或 **Watch → Releases** 订阅通知，也可使用 [AI 辅助构建提示词](../build/prompts/windows-build-assistant.txt) 快速源码编译。）*

<!-- ====================================================================== -->
<!-- [待替换 #2] 首屏演示 GIF / 实机截图                                     -->
<!-- 建议录制 10–30 秒 GIF（入会 → 屏幕共享 → 批注 → 操作助手联动）放入       -->
<!-- assets/hero-demo.gif，删掉下方提示块并取消图片行注释。                   -->
<!-- ====================================================================== -->
> **[待替换 #2：此处放 10–30 秒演示 GIF 或高清实机截图（`assets/hero-demo.gif`）]**  
> 建议展示：**入会、屏幕共享、批注、内置操作助手联动**。
<!-- ![Cohavora 界面预览](assets/hero-demo.gif) -->

<!-- ====================================================================== -->
<!-- [待替换 #3] B 站演示视频 & 技术拆解文章链接（可选，推荐推广前补齐）       -->
<!-- ====================================================================== -->
> **[待替换 #3：演示视频与技术文章入口]**  
> - **1 分钟实机演示视频**：`待替换：B 站 / YouTube 链接`  
> - **硬核技术拆解文章**：`待替换：掘金 / 知乎链接（如：C++20 + Boost.Asio + LiveKit 跨平台客户端架构、Linux GNOME/Wayland 屏幕共享自动授权踩坑）`

</div>

---

## 3 步自建 / 快速接入 LiveKit

1. **安装或编译客户端**：从 **[Releases](https://github.com/a980374208/Cohavora/releases)** 下载安装包 *（或参考 [docs/guides/BUILD_zh_CN.md](guides/BUILD_zh_CN.md) 从源码编译）*。
2. **准备 LiveKit 服务** *（自托管或云端）*：使用 Docker / NAS 部署自己的 LiveKit 服务 — **[待替换 #4：如有推荐的 `docker-compose.yml` 或一键部署说明，请在此补上链接]**。
3. **30 秒直连入会**：打开 Cohavora → 「**游客访问**」→「**加入会议**」→ 展开「**高级 LiveKit 连接**」→ 填入 `wss://...` 地址与房间 JWT 令牌（[详情](guides/BUILD_zh_CN.md#加入第一场会议)）。

---

## 对比：为什么选 Cohavora？

| 维度 | **Cohavora** | **网页端 / Electron 套壳**（如 Jitsi Web / 桌面套壳） | **闭源商业软件**（如 Zoom / Teams） |
| --- | --- | --- | --- |
| **运行时与内存** | 原生 **C++20 + Qt**（无 Chromium）· **[待替换 #5：Windows 实测空闲/会中内存 MB]** | 依赖完整浏览器引擎，通常内存与 CPU 占用更高 | 闭源客户端，资源占用因平台而异 |
| **安装包体积** | **[待替换 #6：Windows 安装包/便携版体积 MB]** | Electron 桌面包通常体积较大 | 视平台而定 |
| **自托管与隐私** | **自托管 LiveKit & Cohavora Server**，默认 Fail-Closed E2EE（`FrameCryptor`），不绑定厂商云 | 视具体产品（Jitsi 支持自建） | 以商业云为主，数据与协议受限 |
| **内置助手与协作** | 流式 ASR 字幕、AI Copilot、白板、批注、远程控制、本地 WAV 录音 | 通常依赖插件或外部机器人 | 多为付费增值或企业版功能 |
| **多端共享核心** | **Windows / Linux / Android / HarmonyOS** 共享一套 C++20 核心（Apple 预留骨架） | 通过 Web UI 复用 | 多端各自维护独立代码库 |

> **当前已知限制（面向技术社区与早期体验者）**：**[待替换 #7：简要列出 2–3 条真实已知限制，例如 macOS/iOS 目前仅内核骨架、预编译安装包发布进度、当前主力验证平台等]**。

---

## 为什么选择 Cohavora？

市面上多数开源会议客户端基于 Electron 套壳，或桌面与移动端各自维护一套割裂的信令/状态代码。**Cohavora** 选择了一条彻底的原生路线：

- **🚀 纯正原生性能（零 Electron）**：桌面端 Windows 与可选 Linux 采用 **C++20 + Qt 6.11**（Qt6 QRhi/QSB 全窗动态玻璃主题、40%–100% 可调面板不透明度、保持 C ABI 边界的内建静态链接 DX11 / OpenGL 渲染器与原生 DWM 无边框窗口），Ubuntu 默认锁定 **Qt 5.15**；移动端覆盖 **Android Jetpack Compose** 与 **HarmonyOS NEXT ArkTS / ArkUI**，并预留 **Apple C11 ABI + Swift modulemap** 骨架。
- **🧠 一套共享 C++20 内核 + 双 C11 ABI（v4 / v1）**：`cohavora_kernel_rtc` + `cohavora_business_core` 统一承载 WebRTC/LiveKit 会话、`Session Strand` 串行调度、重连状态机、E2EE、白板与远程控制状态、统一会控权威矩阵、Copilot/ASR 与更新验签——经由**双 C11 ABI**（`cohavora_kernel_c` **v4**，含 `#pragma pack(push, 8)` 零拷贝 Direct-Buffer 热流视图与 FlatBuffers `CHV4` 事件；`cohavora_business_c` **v1**）、JNI 与鸿蒙 NAPI 驱动各端，底层使用 Protobuf `LITE_RUNTIME` + Arena、`yyjson`、`PFFFT` 及可选 `mimalloc`，**移动端不维护影子状态机**（由静态契约门禁强制校验）。
- **🎥 硬件优先、零拷贝媒体管线与跨端 AI 特效**：集成自研 [WebRTC 硬件编码分支](https://github.com/a980374208/webrtc_hardEncoder)（NVENC / Intel QSV / AMD AMF / Android 与鸿蒙原生硬编），落地统一四维视频发布策略（`Codec / Encoding / Layering / Backup`）与 SVC / 并发硬编预算治理、Windows 共享 D3D11 零拷贝管线（WGC/MF 摄像头、D3D11VA H.264/H.265/VP9/AV1 硬解及多空域 SVC 自动回退、旋转显示器本应用窗口自排除屏幕共享）、跨端屏幕共享静态帧降频（`Active → 3 fps → 1 fps`）、独立音轨系统声音共享、内嵌量化 INT8 **GTCRN** 音频降噪，以及支持自动熔断回退的 GPU 视频特效管线（MediaPipe V2 478 点双脸语义美颜形变、无光晕虚化、**默认 Fail-Closed 的虚拟背景隐私护盾**与 Ed25519 签名按需 `mmap` 模型包）。
- **🤖 AI 原生会议协作与跨端动态主题**：支持流式 ASR 实时浮动字幕与同传翻译（OpenAI Realtime / 阿里 DashScope / 火山引擎 SAUC，及可选离线 **Sherpa-ONNX** / **Vosk**）、支持工具调用与共享 C++ 追问建议引擎的多模态 AI Copilot、智能会议纪要、多页矢量协作白板（STR R-Tree 空间索引）、共享批注、远程控制（本地输入优先仲裁与 Windows 特权系统按键过滤）、弹幕投票、纯 C++ 48 kHz WAV 本地录音，以及搭配离线 [Web 主题设计器](../web/theme_designer/README.md)（`.cohatheme` / `cohatheme1:`）的统一全窗玻璃主题。
- **🛡️ 默认安全防线与跨端签名更新**：落地默认 Fail-Closed 房间级 E2EE（`FrameCryptor`）、`COHARCH2`（`AES-256-GCM` + 系统 Keystore）本地归档加密与默认关闭的加密会议历史落盘开关、跨端统一会控权威矩阵、Copilot 账号只读工具显式会话授权、危险附件直开拦截、编译期日志脱敏、默认二进制加固（`CFG` / `CET` / `ASLR` / `NX` / `RELRO` / `FORTIFY_SOURCE`），以及共享核心 Ed25519 签名更新清单校验（Windows 默认 HTTPS + `WinVerifyTrust` Authenticode、Linux DEB、Android APK 与鸿蒙有界 HAP 校验）。
- **🔌 30 秒 LiveKit 直连，或接入完整企业业务**：仅凭 LiveKit WebSocket 地址与 JWT 令牌即可“游客访问”直连入会；接入 [cohavora-server](https://github.com/a980374208/cohavora-server) 后端后，可解锁账号登录、企业组织架构树、日程预约（含会议密码支持）、移动端双通道推送来电唤醒（FCM / MiPush）与房间级防降级 E2EE。

---

## 共享内核层（核心底座）

Cohavora 将全部实时通信与会议业务能力抽离为 **无 UI 依赖的纯 C++20 共享内核**（`cohavora_kernel_rtc` + `cohavora_business_core`），向上暴露稳定的 **双 C11 ABI**（`cohavora_kernel_c` v4 + `cohavora_business_c` v1，以及 `cohavora_media_effect_c`）与 `cohavora_kernel_jni`、`cohavora_ohos_napi` 桥接。各端客户端只负责原生 UI 与平台音视频采集/渲染，不重复实现协议或业务状态机。

- **内核层承载能力**：WebRTC 媒体传输、LiveKit 信令与区域/重连状态机、`Session Strand` 串行回调调度、默认 Fail-Closed 房间级 E2EE 与密钥处理、统一会控权威矩阵、协作白板与远程控制状态机、AI Copilot / 追问建议 / 流式 ASR / 实时同传翻译 / 智能纪要、48 kHz 纯 C++ 本地 WAV 录音、Ed25519 更新清单验签，以及企业账号/组织架构/1v1 呼叫编排。
- **独立纯内核构建**：开启 `-DCOHAVORA_BUILD_KERNEL_ONLY=ON` 即可跳过 Qt，在各端 Dev / Release `kernel-*` 预设下单独构建纯 C++20 内核与双 C11 ABI 静态库（以及对应预设的 JNI / 鸿蒙 NAPI / iOS 宿主目标）；此模式即使请求示例也会自动禁用命令行示例。
- **命令行示例**：配置 `-DCOHAVORA_BUILD_KERNEL_ONLY=OFF -DCOHAVORA_BUILD_SAMPLES=ON` 后显式构建 `simple_room` / `simple_rpc`（Windows 另含 `cohavora_media_broadcaster`）；`windows-x64` 配置预设默认开启示例，但其构建预设默认仅编译 `cohavora_app`。
- **核心入口**：[C11 内核接口 v4](../src/kernel_c/cohavora_kernel_c.h) · [C11 业务接口 v1](../src/business_c/cohavora_business_c.h) · [媒体特效 C 接口](../src/kernel_c/cohavora_media_effect_c.h) · [会议协调器](../src/core/meeting_coordinator.cpp) · [JNI 桥接](../src/kernel_jni/) · [鸿蒙 NAPI 桥接](../src/kernel_ohos_napi/) · [纯内核构建说明](guides/BUILD_zh_CN.md#跨平台纯-c-内核与-applemacos--ios宿主构建)

```mermaid
flowchart LR
    A["网络与 WebRTC 回调"] --> B["Session Strand 串行处理"]
    B --> C["C++20 共享内核 (cohavora_kernel_rtc + business_core)"]
    C --> D["C++ 直连 / 不可变快照"]
    D --> E["Windows / Ubuntu Qt 客户端"]
    C --> F["双 C11 ABI (v4 / v1) / JNI / NAPI 桥接"]
    F --> G["Android / HarmonyOS / 宿主骨架"]
```

---

## 各端应用与适配（基于内核层）

以下各端均建立在上述共享内核层之上：

| 平台 | 适配状态 | 内核接入与界面宿主层 | 媒体与原生平台能力 | 构建说明 |
| --- | --- | --- | --- | --- |
| **Windows x64** | **已适配（完整桌面端）** | C++20 直连内核 + Qt 6.11.0（QRhi/QSB 玻璃主题、DWM 无边框、MVD 树/列表） | 内建 DX11 / OpenGL 渲染器、D3D11VA 零拷贝硬解（H.264/H.265/VP9/AV1）、NVENC/QSV/AMF 硬编、WGC/D3D11 零拷贝投屏（静态帧降频）、系统声音、远程控制、ONNX Runtime 与 GTCRN 特效 | [Windows](guides/BUILD_zh_CN.md#windows-桌面构建vs-2026--clion--ninja) |
| **Ubuntu 24.04 x64** | **已适配（基础版 / 完整 UI 开发版）** | C++20 直连内核 + Qt 5.15.18（锁定）/ Qt 6.11.0（可选，条件 Wayland）（`ubuntu-meeting` / `ubuntu-x64`） | V4L2 摄像头、Wayland PipeWire 屏幕共享（静态帧降频）、PulseAudio 系统声音、Secret Service 凭据存储、可选 VAAPI/NVENC/QSV | [Linux (Ubuntu)](guides/BUILD_zh_CN.md#ubuntu-从源码构建) |
| **Android (arm64-v8a)** | **已适配（完整移动端）** | `libcohavora_kernel_jni.so`（JNI → 双 C11 ABI v4/v1）+ Jetpack Compose（API 24–35，16 KB 页对齐）+ 可选 `:plugin-ai-litert` / `:plugin-ai-qnn` / `:plugin-asr` | AAudio 低延迟音频、原生 H.264 与 Surface 零拷贝屏幕共享、画中画、系统声音共享、FCM/MiPush 来电唤醒、全窗玻璃主题、MediaPipe V2 特效、白板与 AI Copilot | [Android](guides/BUILD_zh_CN.md#android-客户端与-jni-内核构建) |
| **HarmonyOS NEXT** | **已适配（多模块客户端）** | `libcohavora_ohos_napi.so`（NAPI → 双 C11 ABI v4/v1）+ ArkTS / ArkUI（API 20 / `6.0.0(20)`，含静态 STL Release 预设） | `OHAudio` / `AVCodec` / `OH_NativeBuffer` 与 `native_vsync` 零拷贝链路（`arm64-v8a` / `x86_64`）、MindSpore Lite 特效、全窗玻璃主题、批注/白板、有界 HAP 更新器 | [HarmonyOS NEXT](guides/BUILD_zh_CN.md#harmonyos-next-客户端与-napi-内核构建) |
| **macOS / iOS (arm64)** | **仅存在骨架，暂未适配** | 纯内核预设（Dev / Release）+ 双 C11 ABI（`CohavoraKernelC` / `CohavoraBusinessC`）与 ObjC++ 宿主骨架（`samples/ios_kernel_host/`） | 仅预置 Swift modulemap、VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent` 契约以及 Metal / CoreML+Vision 推理钩子，**暂无完整客户端 UI 与真机端侧适配** | [骨架说明](guides/BUILD_zh_CN.md#跨平台纯-c-内核与-applemacos--ios宿主构建) |

---

## 快速开始与构建说明

- **构建说明（全平台）**：[guides/BUILD_zh_CN.md](guides/BUILD_zh_CN.md) — 覆盖 [CMakePresets.json](../CMakePresets.json)（含 Windows MSVC PGO 工作流预设 `windows-x64-pgo-gen` / `windows-x64-pgo-use` 及各端 Dev / Release `kernel-*` 预设）与配置脚本（[build/configure.bat](../build/configure.bat) / [build/configure.sh](../build/configure.sh)）：[共享内核层](guides/BUILD_zh_CN.md#跨平台纯-c-内核与-applemacos--ios宿主构建) · [Windows](guides/BUILD_zh_CN.md#windows-桌面构建vs-2026--clion--ninja) · [Linux (Ubuntu)](guides/BUILD_zh_CN.md#ubuntu-从源码构建) · [Android](guides/BUILD_zh_CN.md#android-客户端与-jni-内核构建) · [HarmonyOS NEXT](guides/BUILD_zh_CN.md#harmonyos-next-客户端与-napi-内核构建) *（macOS / iOS 目前仅含内核与宿主骨架，暂未适配）*
- **AI 辅助配置与构建（Windows）**：将 [build/prompts/windows-build-assistant.txt](../build/prompts/windows-build-assistant.txt) 复制给具备本地命令执行能力的 AI 助手，自动探测 VS / CMake / vcpkg 并引导编译
- **30 秒无后端直连体验**：启动客户端 → 「**游客访问**」→「**加入会议**」→ 展开「**高级 LiveKit 连接**」→ 填入 LiveKit `wss://...` 地址与房间 JWT 令牌即可入会（[详情](guides/BUILD_zh_CN.md#加入第一场会议)）

---

## 深入文档与开源许可

- **[打包应用与签名升级清单](guides/PACKAGING_zh_CN.md)** — Windows 便携 ZIP、Authenticode 签名 Inno Setup 安装包、Ubuntu DEB / `.tar.xz`、Android APK / AAB 与可选插件 APK，以及覆盖 Windows / Linux / Android / HarmonyOS 的 Ed25519 签名更新清单
- **[Web 主题设计器](../web/theme_designer/README.md)** — 独立离线 WebGL 1/2 动态主题工作台与 `.cohatheme` / `cohatheme1:` 打包工具（可选 Emscripten WASM 校验）
- **[开源依赖与第三方致谢](THIRD_PARTY_NOTICES.md)** — 完整第三方组件清单（WebRTC、Qt 6.11.0 / 5.15.18、Desktop App Toolkit、Asio、OpenSSL、Protobuf Lite、`yyjson`、FlatBuffers、`PFFFT`、`mimalloc`、可选 ONNX Runtime / LiteRT / Sherpa-ONNX / Vosk、Jetpack Compose 等）及二进制分发许可说明
- **[许可证](../LICENSE)** — Cohavora 自有源码采用 **Apache 2.0 许可证**

---

## 欢迎贡献（PRs Welcome）

如果用着哪里不顺手、遇到平台兼容问题，或者有顺手的小改进，都非常欢迎直接 [提交 PR](https://github.com/a980374208/Cohavora/pulls) 或 [开 Issue](https://github.com/a980374208/Cohavora/issues)！

- **小修复 / 体验优化**：直接 Fork 提 PR 即可（尽量一个 PR 聚焦一件事），经过测试的 AI 辅助 PR 同样欢迎。
- **较大新功能或跨端架构调整**：建议先开 Issue 简单对齐方向，避免返工（尤其涉及双 C11 ABI 或五端共享内核契约时）。
- **合入前验证**：跑通修改端对应的构建与测试（如 `ctest --preset windows-x64`、`ctest --preset ubuntu-x64`、Android 门禁 `verifyNoKotlinKernelFallbacks`，以及跨端 ABI / i18n / OHOS / Android 契约检查 `python build/checks/verify_client_contracts.py`），无需手动修改版本号；合并时会保留原作者提交记录与贡献者标记。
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
