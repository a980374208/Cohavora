<div align="center">

# Cohavora

**基於 C++20 與 WebRTC 的跨平台原生視訊會議用戶端及即時通訊核心**

專為自託管 **LiveKit** 與 **[cohavora-server](https://github.com/a980374208/cohavora-server)** 打造——零 Electron 臃腫負擔、統一的純 C++20 核心、端到端硬體加速、預設 Fail-Closed E2EE 端對端加密，並內建 AI 協作助手。

[English](../../README.md) · [简体中文](../README_zh_CN.md) · [繁體中文](README_zh_TW.md) · [日本語](README_ja_JP.md) · [Deutsch](README_de_DE.md) · [Español](README_es_ES.md) · [Français](README_fr_FR.md) · [Italiano](README_it_IT.md) · [한국어](README_ko_KR.md)<br/>
[Português (Brasil)](README_pt_BR.md) · [Русский](README_ru_RU.md) · [Türkçe](README_tr_TR.md) · [Polski](README_pl_PL.md) · [Čeština](README_cs_CZ.md) · [العربية](README_ar_SA.md) · [Tiếng Việt](README_vi_VN.md) · [Bahasa Indonesia](README_id_ID.md)

[![Releases](https://img.shields.io/github/v/release/a980374208/Cohavora?include_prereleases&label=Release&color=0969da)](https://github.com/a980374208/Cohavora/releases)
[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](../../LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![Platforms](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#各平台支援與預編譯發版)

[快速開始](#3-步驟快速開始) · [對比評估](#cohavora-與-web--electron--商業用戶端對比) · [核心亮點](#核心亮點) · [共享架構](#共享核心架構) · [平台與發版](#各平台支援與預編譯發版) · [原始碼建置](#從原始碼建置) · [文件與工具](#文件工具與授權條款) · [參與貢獻](#參與貢獻)

</div>

---

## 示範影片與多平台實機預覽

https://github.com/user-attachments/assets/6aff8962-56ee-42f7-82fc-5b1481c3d747

![Cohavora 多平台工作區預覽：動態玻璃主題、AI Copilot 與即時 ASR 字幕](../assets/preview-workspace.jpg)
*多平台工作區預覽：Android 深色玻璃主題、Windows 桌面端星光玻璃主題（含 AI Copilot 與即時語音轉寫）以及 HarmonyOS NEXT 主畫面。*

![Cohavora 跨 Android、Windows 與 HarmonyOS NEXT 的百路串流畫廊與即時遙測預覽](../assets/preview-meeting-telemetry.jpg)
*多平台即時會議與遙測預覽：Android、Windows（103 人畫廊檢視 + Meeting Telemetry Live）與 HarmonyOS NEXT。*

---

## 3 步驟快速開始

1. **下載預編譯套件**：前往 **[Releases](https://github.com/a980374208/Cohavora/releases)** 下載各平台安裝檔（Windows x64 `.exe`、Ubuntu 22.04+ / 24.04 `.deb` 與 `.tar.xz`、Android arm64 `.apk`、HarmonyOS NEXT arm64 `.hap`，皆附有對應的 `<artifact>-sha256sums.txt`），或[從原始碼建置](#從原始碼建置)。
2. **準備 LiveKit 服務（自託管或雲端）**：亦可透過 [cohavora-server](https://github.com/a980374208/cohavora-server) 的 Docker Compose 設定（[`deployments/docker-compose.yml`](https://github.com/a980374208/cohavora-server/blob/main/deployments/docker-compose.yml)）一鍵部署 LiveKit 與企業業務後端。
3. **30 秒快速入會**：啟動 Cohavora → **訪客存取** → **加入會議** → 展開 **進階 LiveKit 連線** → 貼上您的 `wss://...` 位址與房間 JWT 權杖（[操作指南](../guides/BUILD.md#joining-your-first-meeting)）；或登入 `cohavora-server`，啟用企業帳號、組織架構樹聯絡人、預約會議（含會議密碼）、一對一推播來電與房間強制 E2EE 加密。

---

## Cohavora 與 Web / Electron / 商業用戶端對比

| 評估維度 | **Cohavora** | **瀏覽器 / Electron 用戶端**（如 Jitsi Web / 封裝應用） | **商業 SaaS 軟體**（如 Zoom / Teams） |
| --- | --- | --- | --- |
| **執行環境與記憶體** | 原生 **C++20 + Qt**（無 Chromium）· Win11 閒置／穩態私有記憶體 ~87 MiB（百路以上串流畫廊 ~815 MiB、CPU ~1.8%） | 內嵌或執行於完整瀏覽器引擎（通常記憶體與 CPU 開銷較高） | 專有用戶端；資源消耗因平台而異 |
| **安裝檔 / 執行檔大小** | Windows x64 Inno Setup 安裝檔 ~21.5 MiB（`lzma2/ultra64`；單檔靜態 `Cohavora.exe` ~68 MiB） | 作為桌面應用發佈時，Electron 封裝通常體積龐大 | 依平台而定 |
| **自託管與隱私安全** | **自託管 LiveKit 與 Cohavora Server**，預設 Fail-Closed E2EE（`FrameCryptor`），不綁定廠商雲端 | 視產品而定（Jitsi 支援自架部署） | 多為雲端託管，受限於廠商生態鎖定 |
| **內建助手與協作工具** | 串流 ASR 字幕、AI Copilot、白板、遠端控制、本機 WAV 錄音 | 通常仰賴外掛程式或外部機器人 | 多為付費加購項目或企業版限定功能 |
| **跨平台共享核心** | **Windows / Linux / Android / HarmonyOS** 共用單一 C++20 核心（已預留 Apple 骨架） | 透過 Web UI 共用介面 | 各端分別維護獨立的原生／網頁程式碼庫 |

> [!NOTE]
> **目前已知限制**
> - **Windows**：在 **SignPath Foundation** Authenticode 程式碼簽章審核通過前，目前先透過公開 GitHub Actions 提供未簽章社群安裝檔（`Cohavora-<version>-windows-x64-unsigned-Setup.exe`，執行前請先核對對應的 `-sha256sums.txt`）；應用程式內自動更新已強制執行 `WinVerifyTrust` 驗證，將於公開簽章啟用後正式運作。
> - **Ubuntu 22.04+ / 24.04**：CI 已採用靜態 Qt 6.11.0 建置完整 UI 的 `.deb` / `.tar.xz` 套件；Linux 長時間穩定性調校、被控端遠端輸入注入（fail-closed）與 XCB 控制端鍵盤對應，以及 Linux 版 `E2EE Required` 仍在持續開發中。
> - **macOS 與 iOS**：目前僅包含純 C++20 核心／雙 C11 ABI 及宿主骨架（`samples/ios_kernel_host/`），尚未提供完整用戶端 UI 或實機裝置適配。

---

## 核心亮點

- **🚀 原生效能（零 Electron 負擔）**：Windows 與 Ubuntu 22.04+/24.04 採用 C++20 + 靜態 **Qt 6.11**（QRhi/QSB 全視窗動態玻璃主題、40%–100% 面板不透明度、靜態連結 DX11 / OpenGL 算繪器、Windows 支援 DWM 無邊框視窗，Linux 可選 Qt 5.15 相容回退）、Android 採用 **Jetpack Compose**，HarmonyOS NEXT 採用 **ArkTS / ArkUI**。
- **🧠 單一 C++20 核心與雙 C11 ABI（v4 / v1）**：由 `cohavora_kernel_rtc` + `cohavora_business_core` 統一負責 WebRTC/LiveKit 工作階段、`Session Strand` 排程分派、重連與斷線分類、E2EE、白板／遠端控制狀態、會控權限矩陣、Copilot/ASR 與更新驗簽——透過**雙 C11 ABI**（`cohavora_kernel_c` v4 + `cohavora_business_c` v1）、JNI 與 HarmonyOS NAPI 對外提供介面，完全消除跨平台重複的狀態機邏輯。
- **🎥 硬體優先媒體管線、零拷貝與 AI 影音特效**：整合自訂 [WebRTC 硬體編碼建置](https://github.com/a980374208/webrtc_hardEncoder)（NVENC / Intel QSV / AMD AMF / Android 與 HarmonyOS 原生編解碼器）、統一四維視訊發佈與併發硬體編碼預算治理、Windows 共享 D3D11 零拷貝管線（WGC/MF、D3D11VA H.264/H.265/VP9/AV1 並支援 SVC 回退）、跨平台螢幕分享靜態影格降頻節流（`Active → 3 fps → 1 fps`）、INT8 量化 **GTCRN** 音訊降噪，以及支援故障熔斷機制的 GPU 視訊特效（升級版人像分割、MediaPipe V2 美顏與臉型微調、Fail-Closed 虛擬背景隱私護盾、行動端分割畫面即時預覽）。
- **🤖 AI 原生協作與自訂動態主題**：支援串流 ASR 浮動字幕與即時翻譯（OpenAI Realtime、DashScope、Volcengine SAUC，並可選離線 **Sherpa-ONNX** / **Vosk**）、支援會中工具呼叫與共享追問建議的多模態 AI Copilot、自動化會議紀錄、多頁向量白板、共享標註、遠端控制、彈幕／投票、48 kHz 純 C++ 本機 WAV 錄音，以及搭配離線 [Web 主題設計器](../../web/theme_designer/README.md) 的統一動態玻璃主題。
- **🛡️ Fail-Closed 安全防線與簽章更新驗證**：預設 Fail-Closed 房間級 E2EE（`FrameCryptor`）、預設僅允許 HTTPS 端點、`COHARCH2`（`AES-256-GCM` + 作業系統 Keystore）本機封存加密、跨平台統一會控權限矩陣、外掛程式簽章強制驗證、預設二進位檔安全強化，以及涵蓋全部 4 個發版平台的共享核心 Ed25519 簽章更新清單與防回滾水位線。
- **🔌 獨立 LiveKit 快速連線或完整企業套件**：訪客模式可在 30 秒內直接連入任何 LiveKit 房間；搭配 [cohavora-server](https://github.com/a980374208/cohavora-server) 即可使用企業帳號、組織架構樹聯絡人、預約會議（含會議密碼）、一對一推播喚醒來電（FCM / MiPush）以及強制 E2EE 加密。

<details>
<summary><strong>架構、媒體與安全工程細節</strong></summary>

- **核心與 ABI 契約**：`#pragma pack(push, 8)` 零拷貝 Direct-Buffer 熱路徑檢視、FlatBuffers `CHV4` 事件、Protobuf `LITE_RUNTIME` + Arena、`yyjson`、`PFFFT`、可選 `mimalloc`、靜態契約閘門（`verifyNoKotlinKernelFallbacks`、`verify_client_contracts.py`），以及共享 `ClassifyRoomDisconnect`。
- **桌面端 UI 與媒體管線**：非阻塞式 `WindowModal` 對話方塊、非模態單一執行個體設定視窗、各語言選擇器顯示原生語言名稱、Windows 旋轉顯示器下排除自身視窗的螢幕分享、獨立系統音訊軌、MediaPipe V2 478 點雙臉語意、無光暈背景模糊、Ed25519 簽章隨選 `mmap` 模型套件、STR R-Tree 白板空間索引、遠端控制本機輸入優先仲裁與 Windows 特權系統按鍵過濾，以及 `.cohatheme` / `cohatheme1:` 主題格式。
- **安全紅線**：登入頁提供預設關閉的 HTTP 除錯開關（於 `Release` 建置中會與 `LIVEKIT_UIA_*` 覆寫一併強制移除）、預設關閉的加密會議歷史紀錄、Copilot 帳號讀取工具需明確工作階段授權、外掛程式簽章檢查（Windows Authenticode / macOS Team ID / 非 macOS POSIX 採 fail-closed）、Android `InternalIntentAuth` 與 HarmonyOS 外部 Want 自動入會防護守衛、危險附件直接開啟攔截、編譯期與 JSON 機密日誌遮罩脫敏，以及預設二進位檔安全強化（`CFG` / `CET` / `ASLR` / `NX` / `RELRO` / `FORTIFY_SOURCE`）。
- **更新驗證機制**：`UpdateService` Ed25519 清單簽章與防回滾水位線、Windows `WinVerifyTrust` + `"SignPath Foundation"` 發佈者釘選、Ubuntu 22.04 / 24.04 DEB、Android APK 與 HarmonyOS 嚴格 pre-CD HAP 驗證。

</details>

---

## 共享核心架構

Cohavora 將所有即時通訊與會議業務邏輯隔離至**不依賴 UI 的純 C++20 核心**（`cohavora_kernel_rtc` + `cohavora_business_core`），對外提供穩定的**雙 C11 ABI**（`cohavora_kernel_c` v4 + `cohavora_business_c` v1，以及 `cohavora_media_effect_c`）與 `cohavora_kernel_jni`、`cohavora_ohos_napi` 橋接層。各平台用戶端僅負責原生 UI 算繪與作業系統媒體擷取／呈現，無須重複實作通訊協定或工作階段狀態機。

```mermaid
flowchart LR
    A["網路與 WebRTC 回呼"] --> B["Session Strand（序列化處理）"]
    B --> C["C++20 核心 (cohavora_kernel_rtc + business_core)"]
    C --> D["C++ 直連 / 不可變快照"]
    D --> E["Windows / Ubuntu Qt 用戶端"]
    C --> F["雙 C11 ABI (v4 / v1) / JNI / NAPI"]
    F --> G["Android / HarmonyOS / 宿主骨架"]
```

- **獨立純核心 SDK 建置**：傳入 `-DCOHAVORA_BUILD_KERNEL_ONLY=ON`（透過 Dev 與 Release `kernel-*` 預設集）即可在不依賴 Qt 的情況下建置純 C++20 核心與雙 C11 ABI 函式庫；此模式即使要求編譯 CLI 範例也會自動停用。
- **CLI 範例程式**：設定 `-DCOHAVORA_BUILD_KERNEL_ONLY=OFF -DCOHAVORA_BUILD_SAMPLES=ON` 後，即可建置 `simple_room` / `simple_rpc`（Windows 另包含 `cohavora_media_broadcaster`）。`windows-x64` 設定預設集預設啟用範例，但其建置預設集僅編譯 `cohavora_app`。
- **核心程式進入點**：[C11 核心 ABI v4](../../src/kernel_c/cohavora_kernel_c.h) · [C11 業務 ABI v1](../../src/business_c/cohavora_business_c.h) · [媒體特效 C ABI](../../src/kernel_c/cohavora_media_effect_c.h) · [會議協調器](../../src/core/meeting_coordinator.cpp) · [JNI 橋接層](../../src/kernel_jni/) · [HarmonyOS NAPI 橋接層](../../src/kernel_ohos_napi/) · [核心建置預設集](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios)

---

## 各平台支援與預編譯發版

| 平台 | 支援狀態 | 核心繫結與 UI 技術棧 | 媒體與原生平台能力 | 建置指南 |
| --- | --- | --- | --- | --- |
| **Windows x64** | **已適配（完整桌面端）** | C++20 直連 + 靜態 Qt 6.11.0（QRhi/QSB 玻璃主題、DWM 無邊框、MVD） | 內建 DX11 / OpenGL 算繪器、D3D11VA 零拷貝解碼（H.264/H.265/VP9/AV1）、NVENC/QSV/AMF、WGC/D3D11 零拷貝螢幕分享（靜態影格降頻節流）、系統音訊、遠端控制、ONNX Runtime 與 GTCRN 特效 | [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) |
| **Ubuntu 22.04+ / 24.04 x64** | **已適配（完整桌面端）** | C++20 直連 + 靜態 Qt 6.11.0（預編譯預設，含 Wayland + XCB；可選舊版 Qt 5.15.18）（`ubuntu-x64` / `ubuntu-meeting`） | V4L2 攝影機、Wayland PipeWire ScreenCast + 原生 X11 螢幕擷取回退（`XShm`/`XComposite`/`XRandR`，支援靜態影格降頻節流）、PulseAudio 系統音訊監聽、Secret Service 憑證儲存、可選 VAAPI/NVENC/QSV | [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) |
| **Android (`arm64-v8a`)** | **已適配（完整行動端）** | `libcohavora_kernel_jni.so`（JNI → 雙 C11 ABI v4/v1）+ Jetpack Compose（API 24–35，16 KB 頁面大小對齊）+ 可選 `:plugin-ai-litert` / `:plugin-ai-qnn` / `:plugin-asr` | AAudio 低延遲音訊、原生 H.264 與零拷貝 Surface 螢幕分享、子母畫面（PiP）、系統音訊分享、FCM/MiPush 喚醒、全視窗玻璃主題、MediaPipe V2 與分割畫面即時特效、白板與 AI Copilot | [Android](../guides/BUILD.md#android-client--jni-kernel-build) |
| **HarmonyOS NEXT** | **已適配（多模組用戶端）** | `libcohavora_ohos_napi.so`（NAPI → 雙 C11 ABI v4/v1）+ ArkTS / ArkUI（`API 20 / 6.0.0(20)`，靜態 STL Release 預設集） | `OHAudio`、`AVCodec`、`OH_NativeBuffer` / `native_vsync` 零拷貝管線（`arm64-v8a` / `x86_64`）、子母畫面 PiP（`typeNode XComponent`）、MindSpore Lite 與分割畫面即時特效、全視窗玻璃主題、標註／白板、有界 HAP 更新器 | [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build) |
| **macOS / iOS (`arm64`)** | **僅具骨架（尚未適配）** | 純核心預設集（Dev 與 Release）+ 雙 C11 ABI（`CohavoraKernelC` / `CohavoraBusinessC`）與 ObjC++ 宿主骨架（`samples/ios_kernel_host/`） | Swift modulemaps、VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent` 契約存根、Metal 與 CoreML+Vision 掛鉤——**目前尚無完整用戶端 UI 或實機裝置適配** | [骨架說明](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) |

### 預編譯發版產物與校驗碼

| 平台 | 發版檔案 | 驗證與說明 | 工作流程 |
| --- | --- | --- | --- |
| **Windows x64** | `Cohavora-<version>-windows-x64-Setup.exe`（SignPath 兩階段簽章）或 `Cohavora-<version>-windows-x64-unsigned-Setup.exe` | 隨附各產物獨立 `*-sha256sums.txt`；本機亦可透過 `cpack` 產出免安裝可攜式 ZIP | [`windows-release-signpath.yml`](../../.github/workflows/windows-release-signpath.yml) |
| **Ubuntu 22.04+ / 24.04 amd64** | `Cohavora-<version>-Ubuntu22.04-amd64.deb` 與經過 strip 的 `.tar.xz` | 於 `ubuntu:22.04` 基準環境建置（`GLIBC <= 2.35` / `GLIBCXX <= 3.4.30`），分離獨立 `.ddeb` 除錯符號，並附可選 LGPL VAAPI 封存檔 + `*-sha256sums.txt` | [`linux-release.yml`](../../.github/workflows/linux-release.yml) |
| **Android `arm64-v8a`** | 已簽章 `Cohavora-<version>-android-arm64-release.apk` / `directRelease.apk` | `*-sha256sums.txt`；Google Play `.aab` 套件保留於工作流程 Actions 產物中 | [`android-release.yml`](../../.github/workflows/android-release.yml) |
| **HarmonyOS NEXT `arm64-v8a`** | 已簽章 `Cohavora-<version>-ohos-arm64-release.hap`（`com.cohavora.app`） | `*-sha256sums.txt`；已簽章 AppGallery `.app` 套件保留於工作流程 Actions 產物中 | [`harmony-release.yml`](../../.github/workflows/harmony-release.yml) |

---

## 從原始碼建置

- **完整建置指南**：[docs/guides/BUILD.md](../guides/BUILD.md) — 最低需求為 **CMake >= 3.28**；使用 [CMakePresets.json](../../CMakePresets.json)（包含 Windows MSVC PGO `windows-x64-pgo-gen` / `windows-x64-pgo-use` 與跨平台 Dev 及 Release `kernel-*` 預設集）或輔助腳本（[build/configure.bat](../../build/configure.bat) / [build/configure.sh](../../build/configure.sh)），預設自 **[cohavora-archive Releases](https://github.com/a980374208/cohavora-archive/releases)** 下載經 SHA-256 驗證的 WebRTC / 靜態 Qt 6.11.0 / 可選 `h265-runtime` 封存檔。
- **各平台快速連結**：[共享核心](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) · [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) · [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) · [Android](../guides/BUILD.md#android-client--jni-kernel-build) · [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build)
- **AI 輔助 Windows 環境設定**：將 [build/prompts/windows-build-assistant.txt](../../build/prompts/windows-build-assistant.txt) 複製給具備終端機存取權限的程式開發代理人，即可自動檢查 VS / CMake / vcpkg 環境並引導完成建置。

---

## 文件、工具與授權條款

- **[打包封裝與簽章更新清單](../guides/PACKAGING.md)** — 4 平台 GitHub Actions Draft-Release 防護機制、SignPath 兩階段與未簽章社群模式、DEB / `.tar.xz` / APK / AAB / HAP 打包流程，以及 Ed25519 簽章更新清單。
- **[程式碼簽章政策](../CODE_SIGNING_POLICY.md)** — 免費程式碼簽章服務由 [SignPath.io](https://signpath.io/) 提供，憑證由 [SignPath Foundation](https://signpath.org/) 簽發。
- **[Web 主題設計器](../../web/theme_designer/README.md)** — 獨立離線 WebGL 1/2 動態主題工作室與 `.cohatheme` / `cohatheme1:` 打包工具（可選 Emscripten WASM 驗證）。
- **[效能評分儀表板（Perf Score Dashboard）](../../web/perf_score_dashboard/README.md)** — 適用於 Cohavora 桌面用戶端的獨立零依賴本機迴路 PassMark 雙錨點效能儀表板（控制預設關閉的白箱效能探針、8 角色 CPU 歸因分析、離線重播與 A/B 差異比對）。
- **[開源相依元件與第三方聲明](../THIRD_PARTY_NOTICES.md)** — 完整的第三方元件清單與二進位發佈合規說明。
- **[授權條款](../../LICENSE)** — Cohavora 自身原始碼採用 **Apache 2.0 授權條款（Apache License 2.0）**。

---

## 參與貢獻

發現操作不夠順手之處、跨平台相容性錯誤，或有實用的改進點子嗎？歡迎隨時[發起 PR](https://github.com/a980374208/Cohavora/pulls) 或[提出 Issue](https://github.com/a980374208/Cohavora/issues)！

- **小型修正與使用者體驗最佳化**：歡迎直接 Fork 並發起 PR（建議每個 PR 專注於單一明確變更）；經過完整測試且由 AI 輔助撰寫的 PR 同樣歡迎。
- **較大型功能或跨平台 / ABI 變更**：請先開啟 Issue 對齊實作方向以避免重複工（特別是在修改雙 C11 ABI 或共享核心契約時）。
- **合併前驗證**：請通過目標平台的相關建置與測試（例如 `ctest --preset windows-x64`、`ctest --preset ubuntu-x64`、Android `verifyNoKotlinKernelFallbacks`，以及用於跨平台 ABI / i18n / 版本同步 / OHOS / Android 契約檢查的 `python build/checks/verify_client_contracts.py`）；無須手動調升版本號，合併時會保留原作者歸屬紀錄。
- **詳細規範與專案邊界**（單一真實來源核心、E2EE／安全紅線、MVD UI 與 ABI 規則）請參閱 [CONTRIBUTING.md](../CONTRIBUTING.md)。

---

## Star 趨勢

<a href="https://www.star-history.com/#a980374208/Cohavora&Date">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date&theme=dark" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
   <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
 </picture>
</a>
