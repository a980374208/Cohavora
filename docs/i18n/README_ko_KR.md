<div align="center">

# Cohavora

**네이티브 C++20 & WebRTC 기반 크로스 플랫폼 화상 회의 클라이언트 및 실시간 통신 커널**

셀프 호스팅 **LiveKit** 및 **[cohavora-server](https://github.com/a980374208/cohavora-server)**용으로 구축 — Electron 비대화 없는 순수 C++20 통합 코어, 엔드 투 엔드 하드웨어 가속, 기본 fail-closed E2EE, 내장 AI 협업 어시스턴트를 제공합니다.

[English](../../README.md) · [简体中文](../README_zh_CN.md) · [繁體中文](README_zh_TW.md) · [日本語](README_ja_JP.md) · [Deutsch](README_de_DE.md) · [Español](README_es_ES.md) · [Français](README_fr_FR.md) · [Italiano](README_it_IT.md) · [한국어](README_ko_KR.md)<br/>
[Português (Brasil)](README_pt_BR.md) · [Русский](README_ru_RU.md) · [Türkçe](README_tr_TR.md) · [Polski](README_pl_PL.md) · [Čeština](README_cs_CZ.md) · [العربية](README_ar_SA.md) · [Tiếng Việt](README_vi_VN.md) · [Bahasa Indonesia](README_id_ID.md)

[![Releases](https://img.shields.io/github/v/release/a980374208/Cohavora?include_prereleases&label=Release&color=0969da)](https://github.com/a980374208/Cohavora/releases)
[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](../../LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![Platforms](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#지원-플랫폼-및-사전-빌드-릴리스)

[빠른 시작](#3단계-빠른-시작) · [비교](#cohavora-vs-web--electron--상용-클라이언트) · [주요 특징](#주요-특징) · [아키텍처](#공유-커널-아키텍처) · [플랫폼 및 릴리스](#지원-플랫폼-및-사전-빌드-릴리스) · [빌드](#소스에서-빌드하기) · [문서 및 도구](#문서-도구-및-라이선스) · [기여하기](#기여하기)

</div>

---

## 데모 및 멀티 플랫폼 미리보기

https://github.com/user-attachments/assets/5efcf4a5-c460-4387-9d48-b630c8916b66

![글래스 테마, AI Copilot 및 실시간 ASR 자막이 포함된 Cohavora 멀티 플랫폼 작업 공간](../assets/preview-workspace.jpg)
*멀티 플랫폼 작업 공간 미리보기: Android 다크 글래스 테마, AI Copilot 및 실시간 음성 전사가 포함된 Windows 데스크톱 스타라이트 글래스 테마, HarmonyOS NEXT 홈 화면.*

![Android, Windows 및 HarmonyOS NEXT에서 실시간 원격 측정이 포함된 Cohavora 100개 이상 스트림 갤러리 보기](../assets/preview-meeting-telemetry.jpg)
*실시간 멀티 플랫폼 회의 및 원격 측정 미리보기: Android, Windows(103명 참가자 갤러리 + Meeting Telemetry Live) 및 HarmonyOS NEXT.*

---

## 3단계 빠른 시작

1. **사전 빌드 패키지 다운로드**: **[Releases](https://github.com/a980374208/Cohavora/releases)**에서 플랫폼별 패키지를 다운로드하거나(Windows x64 `.exe`, Ubuntu 22.04+ / 24.04 `.deb` 및 `.tar.xz`, Android arm64 `.apk`, HarmonyOS NEXT arm64 `.hap`, 각 패키지마다 `<artifact>-sha256sums.txt` 함께 제공) [소스에서 직접 빌드](#소스에서-빌드하기)하세요.
2. **LiveKit 준비(셀프 호스팅 또는 클라우드)**: 필요에 따라 [cohavora-server](https://github.com/a980374208/cohavora-server)의 Docker Compose([`deployments/docker-compose.yml`](https://github.com/a980374208/cohavora-server/blob/main/deployments/docker-compose.yml))로 LiveKit + 비즈니스 백엔드를 함께 배포할 수 있습니다.
3. **30초 만에 회의 참여**: Cohavora 실행 → **Guest Access** → **Join Meeting** → **Advanced LiveKit Connection** 확장 → `wss://...` URL 및 회의실 JWT 붙여넣기([가이드](../guides/BUILD.md#joining-your-first-meeting)); 또는 `cohavora-server`에 로그인하여 기업 계정, 조직도 연락처, 예약 회의(비밀번호 포함), 1:1 푸시 통화 및 회의실 강제 E2EE를 사용할 수 있습니다.

---

## Cohavora vs. Web / Electron / 상용 클라이언트

| 비교 항목 | **Cohavora** | **브라우저 / Electron 클라이언트** (예: Jitsi Web / 래핑된 앱) | **상용 SaaS** (예: Zoom / Teams) |
| --- | --- | --- | --- |
| **런타임 및 메모리** | 네이티브 **C++20 + Qt**(Chromium 없음) · Win11 유휴/안정 상태 프라이빗 메모리 ~87 MiB(100개 이상 스트림 갤러리에서 ~815 MiB 및 CPU ~1.8%) | 전체 브라우저 엔진을 번들하거나 그 내부에서 실행(일반적으로 RAM 및 CPU 오버헤드가 더 큼) | 독점 클라이언트; 리소스 사용량은 플랫폼별로 다름 |
| **설치 관리자 / 바이너리 크기** | ~21.5 MiB Windows x64 Inno Setup 설치 관리자(`lzma2/ultra64`; 단일 파일 정적 `Cohavora.exe` ~68 MiB) | 데스크톱 앱으로 배포 시 Electron 번들이 큰 경우가 많음 | 플랫폼별로 다름 |
| **셀프 호스팅 및 개인정보 보호** | **셀프 호스팅 LiveKit & Cohavora Server**, fail-closed E2EE(`FrameCryptor`), 강제 벤더 클라우드 없음 | 제품에 따라 다름(Jitsi는 셀프 호스팅 지원) | 대부분 클라우드 호스팅 및 벤더 종속 |
| **내장 어시스턴트 및 협업** | 스트리밍 ASR 자막, AI Copilot, 화이트보드, 원격 제어, 로컬 WAV 녹음 | 보통 플러그인이나 외부 봇 사용 | 유료 추가 기능 또는 엔터프라이즈 등급인 경우가 많음 |
| **크로스 플랫폼 공유 코어** | **Windows / Linux / Android / HarmonyOS** 전반에서 단일 C++20 코어 공유(Apple 스켈레톤 예약됨) | Web UI를 통해 공유 | 네이티브/웹 코드베이스 별도 유지 |

> [!NOTE]
> **현재 알려진 제한 사항**
> - **Windows**: **SignPath Foundation** Authenticode 승인이 대기 중인 동안에는 공개 GitHub Actions에서 빌드된 미서명 커뮤니티 설치 관리자(`Cohavora-<version>-windows-x64-unsigned-Setup.exe`, 실행 전 `-sha256sums.txt` 검증 필요)가 배포됩니다. 앱 내 자동 업데이트는 `WinVerifyTrust`를 강제 적용하며 공개 서명이 활성화되면 작동합니다.
> - **Ubuntu 22.04+ / 24.04**: 정적 Qt 6.11.0을 사용한 전체 UI `.deb` / `.tar.xz` 패키지가 CI를 통해 빌드됩니다. Linux 장시간 안정성(long-soak) 튜닝, 피제어 측 원격 입력 주입(fail-closed) 및 XCB 제어 측 키보드 매핑, Linux `E2EE Required`는 현재 개발 진행 중입니다.
> - **macOS & iOS**: 현재 순수 C++20 커널 / 듀얼 C11 ABI 및 호스트 스켈레톤(`samples/ios_kernel_host/`)만 포함되어 있으며, 전체 클라이언트 UI 및 디바이스 어댑테이션은 아직 제공되지 않습니다.

---

## 주요 특징

- **🚀 네이티브 성능(Zero Electron)**: Windows 및 Ubuntu 22.04+/24.04의 C++20 + 정적 **Qt 6.11**(QRhi/QSB 전체 창 동적 글래스 테마, 40%–100% 패널 불투명도, 정적 링크된 DX11 / OpenGL 렌더러, Windows DWM 프레임리스 창, Linux 선택적 Qt 5.15 폴백), Android의 **Jetpack Compose**, HarmonyOS NEXT의 **ArkTS / ArkUI**를 지원합니다.
- **🧠 단일 C++20 코어 및 듀얼 C11 ABI(v4 / v1)**: `cohavora_kernel_rtc` + `cohavora_business_core`가 WebRTC/LiveKit 세션, `Session Strand` 디스패치, 재연결/연결 해제 분류, E2EE, 화이트보드/원격 제어 상태, 중재 권한, Copilot/ASR 및 업데이트 검증을 전담하며, **듀얼 C11 ABI**(`cohavora_kernel_c` v4 + `cohavora_business_c` v1), JNI 및 HarmonyOS NAPI를 통해 중복된 플랫폼 상태 머신 없이 노출됩니다.
- **🎥 하드웨어 우선 미디어, 제로 카피 및 AI A/V 효과**: 커스텀 [WebRTC 하드웨어 인코더 빌드](https://github.com/a980374208/webrtc_hardEncoder)(NVENC / Intel QSV / AMD AMF / Android & HarmonyOS 네이티브 코덱), 통합 4D 비디오 퍼블리시 및 동시 하드웨어 인코딩 예산 관리, Windows 공유 D3D11 제로 카피 파이프라인(WGC/MF, SVC 폴백 포함 D3D11VA H.264/H.265/VP9/AV1), 크로스 플랫폼 정적 프레임 화면 공유 스로틀링(`Active → 3 fps → 1 fps`), 양자화 INT8 **GTCRN** 노이즈 제거, 장애 차단(fault-circuit-breaking) GPU 비디오 효과(고도화된 인물 세그멘테이션, MediaPipe V2 뷰티/리셰이핑, fail-closed 가상 배경 프라이버시 실드, 모바일 분할 화면 실시간 미리보기)를 제공합니다.
- **🤖 AI 네이티브 협업 및 커스텀 테마**: 스트리밍 ASR 플로팅 자막 및 실시간 번역(OpenAI Realtime, DashScope, Volcengine SAUC, 선택적 오프라인 **Sherpa-ONNX** / **Vosk**), 회의 중 도구 호출 및 공유 후속 제안을 지원하는 멀티모달 AI Copilot, 자동 회의록, 다중 페이지 벡터 화이트보드, 공유 주석, 원격 제어, 탄막(danmaku)/투표, 48 kHz 순수 C++ WAV 로컬 녹음, 오프라인 [Web Theme Designer](../../web/theme_designer/README.md)를 지원하는 통합 동적 글래스 테마를 제공합니다.
- **🛡️ Fail-Closed 보안 및 검증된 업데이트**: 기본 fail-closed 회의실 E2EE(`FrameCryptor`), 기본 HTTPS 전용 엔드포인트, `COHARCH2`(`AES-256-GCM` + OS Keystore) 로컬 아카이브 암호화, 통합 크로스 플랫폼 중재 권한, 서명된 플러그인 강제 적용, 기본 바이너리 하드닝, 4개 릴리스 플랫폼 전반에 걸친 롤백 방지 워터마크 포함 공유 코어 Ed25519 서명 업데이트 매니페스트를 제공합니다.
- **🔌 단독 LiveKit 또는 전체 엔터프라이즈 스위트**: 게스트 모드로 30초 만에 모든 LiveKit 회의실에 직접 연결하거나, [cohavora-server](https://github.com/a980374208/cohavora-server)와 연동하여 계정, 조직도 연락처, 예약 회의(회의 비밀번호 포함), 1:1 푸시 웨이크업 통화(FCM / MiPush) 및 강제 E2EE를 사용할 수 있습니다.

<details>
<summary><strong>아키텍처, 미디어 및 보안 심층 분석</strong></summary>

- **커널 및 ABI 계약**: `#pragma pack(push, 8)` 제로 카피 Direct-Buffer 핫 뷰, FlatBuffers `CHV4` 이벤트, Protobuf `LITE_RUNTIME` + Arena, `yyjson`, `PFFFT`, 선택적 `mimalloc`, 정적 계약 게이트(`verifyNoKotlinKernelFallbacks`, `verify_client_contracts.py`) 및 공유 `ClassifyRoomDisconnect`.
- **데스크톱 UI 및 미디어 파이프라인**: 논블로킹 `WindowModal` 대화 상자, 모달리스(modeless) 단일 인스턴스 설정, 언어 선택기 전반의 현지어 표기(endonym), Windows 회전 디스플레이 자체 창 제외 화면 공유, 독립 시스템 오디오 트랙, MediaPipe V2 478포인트 듀얼 페이스 시맨틱, 헤일로 없는 블러, Ed25519 서명 기반 온디맨드 `mmap` 모델 팩, STR R-Tree 화이트보드 공간 인덱스, 원격 제어 로컬 입력 우선순위 중재 및 Windows 권한 시스템 키 필터링, `.cohatheme` / `cohatheme1:` 형식.
- **보안 레드라인**: 옵트인(opt-in) 로그인 HTTP 디버그 토글(기본 비활성화; `Release`에서 `LIVEKIT_UIA_*` 오버라이드와 함께 강제 제거), 옵트인 암호화 회의 기록(기본 비활성화), Copilot 계정 읽기 도구의 명시적 세션 승인, 플러그인 서명 검사(Windows Authenticode / macOS Team ID / 비-macOS POSIX에서 fail-closed), Android `InternalIntentAuth` 및 HarmonyOS 외부 Want 자동 참여 가드, 위험 첨부 파일 직접 열기 차단, 컴파일 타임 및 JSON 비밀 로그 마스킹, 기본 바이너리 하드닝(`CFG` / `CET` / `ASLR` / `NX` / `RELRO` / `FORTIFY_SOURCE`).
- **업데이트 검증**: `UpdateService` Ed25519 매니페스트 서명 + 롤백 방지 워터마크, Windows `WinVerifyTrust` + `"SignPath Foundation"` 게시자 피닝, Ubuntu 22.04 / 24.04 DEB, Android APK 및 HarmonyOS 엄격한 pre-CD HAP 검증.

</details>

---

## 공유 커널 아키텍처

Cohavora는 모든 실시간 통신 및 회의 비즈니스 로직을 **UI 비의존 순수 C++20 커널**(`cohavora_kernel_rtc` + `cohavora_business_core`)로 격리하며, `cohavora_kernel_jni` 및 `cohavora_ohos_napi` 브리지와 함께 안정적인 **듀얼 C11 ABI**(`cohavora_kernel_c` v4 + `cohavora_business_c` v1, 및 `cohavora_media_effect_c`)를 노출합니다. 플랫폼 클라이언트는 프로토콜이나 세션 상태 머신을 중복 구현하지 않고 네이티브 UI 렌더링과 OS 미디어 캡처/표시만 담당합니다.

```mermaid
flowchart LR
    A["네트워크 및 WebRTC 콜백"] --> B["Session Strand (직렬화됨)"]
    B --> C["C++20 커널 (cohavora_kernel_rtc + business_core)"]
    C --> D["직접 C++ / 불변 스냅샷"]
    D --> E["Windows / Ubuntu Qt 클라이언트"]
    C --> F["듀얼 C11 ABI (v4 / v1) / JNI / NAPI"]
    F --> G["Android / HarmonyOS / 호스트 스켈레톤"]
```

- **독립 실행형 순수 커널 SDK 빌드**: `-DCOHAVORA_BUILD_KERNEL_ONLY=ON`(Dev 및 Release `kernel-*` 프리셋 사용)을 전달하여 Qt 없이 순수 C++20 커널과 듀얼 C11 ABI 라이브러리를 빌드할 수 있습니다. 이 모드에서는 요청하더라도 CLI 샘플이 비활성화됩니다.
- **CLI 샘플**: `-DCOHAVORA_BUILD_KERNEL_ONLY=OFF -DCOHAVORA_BUILD_SAMPLES=ON`으로 구성한 뒤 `simple_room` / `simple_rpc`(및 Windows의 `cohavora_media_broadcaster`)를 빌드하세요. `windows-x64` 구성 프리셋은 기본적으로 샘플을 활성화하지만, 해당 빌드 프리셋은 `cohavora_app`만 대상으로 합니다.
- **주요 진입점**: [C11 커널 ABI v4](../../src/kernel_c/cohavora_kernel_c.h) · [C11 비즈니스 ABI v1](../../src/business_c/cohavora_business_c.h) · [미디어 효과 C ABI](../../src/kernel_c/cohavora_media_effect_c.h) · [회의 코디네이터](../../src/core/meeting_coordinator.cpp) · [JNI 브리지](../../src/kernel_jni/) · [HarmonyOS NAPI 브리지](../../src/kernel_ohos_napi/) · [커널 빌드 프리셋](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios)

---

## 지원 플랫폼 및 사전 빌드 릴리스

| 플랫폼 | 상태 | 커널 바인딩 및 UI 스택 | 미디어 및 네이티브 기능 | 빌드 가이드 |
| --- | --- | --- | --- | --- |
| **Windows x64** | **지원 완료 (전체 데스크톱)** | 직접 C++20 + 정적 Qt 6.11.0(QRhi/QSB 글래스 테마, DWM 프레임리스, MVD) | 내장 DX11 / OpenGL 렌더러, D3D11VA 제로 카피 디코딩(H.264/H.265/VP9/AV1), NVENC/QSV/AMF, WGC/D3D11 제로 카피 화면 공유(정적 프레임 스로틀링), 시스템 오디오, 원격 제어, ONNX Runtime & GTCRN 효과 | [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) |
| **Ubuntu 22.04+ / 24.04 x64** | **지원 완료 (전체 데스크톱)** | 직접 C++20 + 정적 Qt 6.11.0(기본 사전 빌드, Wayland + XCB; 선택적 레거시 Qt 5.15.18)(`ubuntu-x64` / `ubuntu-meeting`) | V4L2 카메라, Wayland PipeWire ScreenCast + 네이티브 X11 캡처 폴백(`XShm`/`XComposite`/`XRandR`, 정적 프레임 스로틀링), PulseAudio 시스템 오디오 모니터, Secret Service 자격 증명 저장소, 선택적 VAAPI/NVENC/QSV | [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) |
| **Android (`arm64-v8a`)** | **지원 완료 (전체 모바일)** | `libcohavora_kernel_jni.so`(JNI → 듀얼 C11 ABI v4/v1) + Jetpack Compose(API 24–35, 16 KB 페이지 정렬) + 선택적 `:plugin-ai-litert` / `:plugin-ai-qnn` / `:plugin-asr` | AAudio 저지연 오디오, 네이티브 H.264 및 제로 카피 Surface 화면 공유, PiP, 시스템 오디오 공유, FCM/MiPush 웨이크업, 전체 창 글래스 테마, MediaPipe V2 및 분할 화면 실시간 효과, 화이트보드 & AI Copilot | [Android](../guides/BUILD.md#android-client--jni-kernel-build) |
| **HarmonyOS NEXT** | **지원 완료 (멀티 모듈)** | `libcohavora_ohos_napi.so`(NAPI → 듀얼 C11 ABI v4/v1) + ArkTS / ArkUI(`API 20 / 6.0.0(20)`, 정적 STL 릴리스 프리셋) | `OHAudio`, `AVCodec`, `OH_NativeBuffer` / `native_vsync` 제로 카피 파이프라인(`arm64-v8a` / `x86_64`), PiP(`typeNode XComponent`), MindSpore Lite 및 분할 화면 실시간 효과, 전체 창 글래스 테마, 주석/화이트보드, 제한된 HAP 업데이터 | [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build) |
| **macOS / iOS (`arm64`)** | **스켈레톤만 제공 (미지원)** | 순수 커널 프리셋(Dev & Release) + 듀얼 C11 ABI(`CohavoraKernelC` / `CohavoraBusinessC`) 및 ObjC++ 호스트 스켈레톤(`samples/ios_kernel_host/`) | Swift modulemap, VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent` 계약 스텁, Metal & CoreML+Vision 훅 — **전체 클라이언트 UI 및 디바이스 어댑테이션 미구현** | [스켈레톤 안내](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) |

### 사전 빌드 릴리스 아티팩트 및 체크섬

| 플랫폼 | 릴리스 에셋 | 검증 및 참고 사항 | 워크플로 |
| --- | --- | --- | --- |
| **Windows x64** | `Cohavora-<version>-windows-x64-Setup.exe`(SignPath 2단계 서명) 또는 `Cohavora-<version>-windows-x64-unsigned-Setup.exe` | 아티팩트별 `*-sha256sums.txt` 제공; `cpack`을 통해 로컬에서 포터블 ZIP 생성 가능 | [`windows-release-signpath.yml`](../../.github/workflows/windows-release-signpath.yml) |
| **Ubuntu 22.04+ / 24.04 amd64** | `Cohavora-<version>-Ubuntu22.04-amd64.deb` 및 스트립된 `.tar.xz` | `ubuntu:22.04` 베이스라인(`GLIBC <= 2.35` / `GLIBCXX <= 3.4.30`)에서 빌드, 분리된 `.ddeb` 디버그 심볼, 선택적 LGPL VAAPI 아카이브 + `*-sha256sums.txt` | [`linux-release.yml`](../../.github/workflows/linux-release.yml) |
| **Android `arm64-v8a`** | 서명된 `Cohavora-<version>-android-arm64-release.apk` / `directRelease.apk` | `*-sha256sums.txt`; Google Play `.aab`는 워크플로 Actions 아티팩트에 보존됨 | [`android-release.yml`](../../.github/workflows/android-release.yml) |
| **HarmonyOS NEXT `arm64-v8a`** | 서명된 `Cohavora-<version>-ohos-arm64-release.hap`(`com.cohavora.app`) | `*-sha256sums.txt`; 서명된 AppGallery `.app`은 워크플로 Actions 아티팩트에 보존됨 | [`harmony-release.yml`](../../.github/workflows/harmony-release.yml) |

---

## 소스에서 빌드하기

- **전체 빌드 가이드**: [docs/guides/BUILD.md](../guides/BUILD.md) — **CMake >= 3.28**이 필요하며, [CMakePresets.json](../../CMakePresets.json)(Windows MSVC PGO `windows-x64-pgo-gen` / `windows-x64-pgo-use` 및 크로스 플랫폼 Dev & Release `kernel-*` 프리셋 포함) 또는 **[cohavora-archive Releases](https://github.com/a980374208/cohavora-archive/releases)**에서 SHA-256이 검증된 WebRTC / 정적 Qt 6.11.0 / 선택적 `h265-runtime` 아카이브를 받아오는 헬퍼 스크립트([build/configure.bat](../../build/configure.bat) / [build/configure.sh](../../build/configure.sh))를 사용합니다.
- **플랫폼별 바로가기**: [공유 커널](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) · [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) · [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) · [Android](../guides/BUILD.md#android-client--jni-kernel-build) · [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build)
- **AI 지원 Windows 설정**: [build/prompts/windows-build-assistant.txt](../../build/prompts/windows-build-assistant.txt)의 내용을 터미널 접근 권한이 있는 코딩 에이전트에 복사하면 VS / CMake / vcpkg를 점검하고 빌드 과정을 자동으로 안내받을 수 있습니다.

---

## 문서, 도구 및 라이선스

- **[패키징 및 서명된 업데이트 매니페스트](../guides/PACKAGING.md)** — 4개 플랫폼 GitHub Actions Draft-Release 가드레일, SignPath 2단계 서명 및 미서명 커뮤니티 모드, DEB / `.tar.xz` / APK / AAB / HAP 패키징, Ed25519 서명 업데이트 매니페스트를 다룹니다.
- **[코드 서명 정책](../CODE_SIGNING_POLICY.md)** — 무료 코드 서명은 [SignPath.io](https://signpath.io/)에서, 인증서는 [SignPath Foundation](https://signpath.org/)에서 제공합니다.
- **[Web Theme Designer](../../web/theme_designer/README.md)** — 독립 실행형 오프라인 WebGL 1/2 동적 테마 스튜디오 및 `.cohatheme` / `cohatheme1:` 패키저입니다(선택적 Emscripten WASM 검증 지원).
- **[Perf Score Dashboard](../../web/perf_score_dashboard/README.md)** — Cohavora 데스크톱 클라이언트용 독립 실행형 무의존성 루프백 PassMark 듀얼 앵커 성능 대시보드입니다(기본 비활성화 화이트박스 성능 프로브 제어, 8개 역할 CPU 기여도 분석, 오프라인 리플레이 및 A/B 비교).
- **[오픈 소스 의존성 및 서드파티 고지](../THIRD_PARTY_NOTICES.md)** — 전체 서드파티 컴포넌트 목록 및 바이너리 배포 준수 안내입니다.
- **[라이선스](../../LICENSE)** — Cohavora 자체 소스 코드는 **Apache 2.0 라이선스**에 따라 배포됩니다.

---

## 기여하기

불편한 점이나 플랫폼 호환성 버그, 또는 유용한 개선 사항을 발견하셨다면 부담 없이 [PR을 열거나](https://github.com/a980374208/Cohavora/pulls) [Issue를 등록](https://github.com/a980374208/Cohavora/issues)해 주세요!

- **작은 수정 및 UX 개선**: 포크 후 바로 PR을 열어 주세요(PR 하나당 하나의 집중된 변경 사항을 권장). 테스트를 거친 AI 지원 PR도 동일하게 환영합니다.
- **대규모 기능 또는 크로스 플랫폼 / ABI 변경**: 재작업을 방지하고 방향을 맞추기 위해 먼저 Issue를 열어 논의해 주세요(특히 듀얼 C11 ABI 또는 공유 커널 계약을 변경할 때).
- **병합 전 확인**: 대상 플랫폼에 해당하는 빌드 및 테스트를 통과해야 합니다(예: `ctest --preset windows-x64`, `ctest --preset ubuntu-x64`, Android `verifyNoKotlinKernelFallbacks`, 크로스 플랫폼 ABI / i18n / 버전 동기화 / OHOS / Android 계약 검사를 위한 `python build/checks/verify_client_contracts.py`). 버전 번호를 수동으로 올릴 필요는 없으며, 병합 시 원작성자의 저작자 표시가 유지됩니다.
- **세부 가이드라인 및 프로젝트 경계**(단일 진실 공급원 코어, E2EE/보안 레드라인, MVD UI 및 ABI 규칙)는 [CONTRIBUTING.md](../CONTRIBUTING.md)에 문서화되어 있습니다.

---

## 스타 히스토리

<a href="https://www.star-history.com/#a980374208/Cohavora&Date">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date&theme=dark" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
   <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
 </picture>
</a>
