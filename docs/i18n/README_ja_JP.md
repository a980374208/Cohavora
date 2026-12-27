<div align="center">

# Cohavora

**C++20 と WebRTC によるネイティブ・クロスプラットフォームビデオ会議クライアントおよびリアルタイム通信カーネル**

セルフホスト型の **LiveKit** および **[cohavora-server](https://github.com/a980374208/cohavora-server)** 向けに設計 — Electron の肥大化ゼロ、統一された純粋 C++20 コア、エンドツーエンドのハードウェアアクセラレーション、デフォルトの Fail-Closed E2EE、組み込み AI コラボレーションアシスタントを備えています。

[English](../../README.md) · [简体中文](../README_zh_CN.md) · [繁體中文](README_zh_TW.md) · [日本語](README_ja_JP.md) · [Deutsch](README_de_DE.md) · [Español](README_es_ES.md) · [Français](README_fr_FR.md) · [Italiano](README_it_IT.md) · [한국어](README_ko_KR.md)<br/>
[Português (Brasil)](README_pt_BR.md) · [Русский](README_ru_RU.md) · [Türkçe](README_tr_TR.md) · [Polski](README_pl_PL.md) · [Čeština](README_cs_CZ.md) · [العربية](README_ar_SA.md) · [Tiếng Việt](README_vi_VN.md) · [Bahasa Indonesia](README_id_ID.md)

[![Releases](https://img.shields.io/github/v/release/a980374208/Cohavora?include_prereleases&label=Release&color=0969da)](https://github.com/a980374208/Cohavora/releases)
[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](../../LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![Platforms](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#対応プラットフォームとビルド済みリリース)

[クイックスタート](#3ステップクイックスタート) · [比較](#cohavora-と-web--electron--商用クライアントの比較) · [主な特長](#主な特長) · [アーキテクチャ](#共有カーネルアーキテクチャ) · [対応環境とリリース](#対応プラットフォームとビルド済みリリース) · [ビルド](#ソースからのビルド) · [ドキュメント・ツール](#ドキュメントツールライセンス) · [コントリビューション](#コントリビューション)

</div>

---

## デモとマルチプラットフォームプレビュー

https://github.com/user-attachments/assets/5efcf4a5-c460-4387-9d48-b630c8916b66

![ガラステーマ、AI Copilot、リアルタイム ASR 字幕を備えた Cohavora マルチプラットフォームワークスペース](../assets/preview-workspace.jpg)
*マルチプラットフォームワークスペースのプレビュー：Android ダークガラステーマ、AI Copilot とリアルタイム音声文字起こしを備えた Windows デスクトップ向けスターライトガラステーマ、および HarmonyOS NEXT ホーム画面。*

![Android、Windows、HarmonyOS NEXT における 100 ストリーム超のギャラリービューとリアルタイムテレメトリ](../assets/preview-meeting-telemetry.jpg)
*マルチプラットフォーム会議・テレメトリのライブプレビュー：Android、Windows（103 名参加のギャラリービュー + Meeting Telemetry Live）、および HarmonyOS NEXT。*

---

## 3ステップ・クイックスタート

1. **ビルド済みパッケージをダウンロード**：**[Releases](https://github.com/a980374208/Cohavora/releases)** から各プラットフォーム向けパッケージ（Windows x64 `.exe`、Ubuntu 22.04+ / 24.04 `.deb` および `.tar.xz`、Android arm64 `.apk`、HarmonyOS NEXT arm64 `.hap`、いずれも対応する `<artifact>-sha256sums.txt` 付き）をダウンロードするか、[ソースからビルド](#ソースからのビルド)します。
2. **LiveKit（セルフホストまたはクラウド）を準備**：必要に応じて [cohavora-server](https://github.com/a980374208/cohavora-server) の Docker Compose 設定（[`deployments/docker-compose.yml`](https://github.com/a980374208/cohavora-server/blob/main/deployments/docker-compose.yml)）を使い、LiveKit と業務バックエンドを一括デプロイできます。
3. **30 秒で会議に参加**：Cohavora を起動 → **ゲストアクセス** → **会議に参加** → **高度な LiveKit 接続** を展開 → `wss://...` URL とルーム JWT を貼り付けます（[ガイド](../guides/BUILD.md#joining-your-first-meeting)）。あるいは `cohavora-server` にサインインして、エンタープライズアカウント、組織ツリー連絡先、予約会議（パスワード付き）、1 対 1 プッシュ着信、およびルーム単位の強制 E2EE を利用できます。

---

## Cohavora と Web / Electron / 商用クライアントの比較

| 比較項目 | **Cohavora** | **ブラウザ / Electron クライアント**（Jitsi Web / ラッパーアプリ等） | **商用 SaaS**（Zoom / Teams 等） |
| --- | --- | --- | --- |
| **ランタイムとメモリ** | ネイティブ **C++20 + Qt**（Chromium 不使用）· Win11 アイドル／安定時プライベートメモリ ~87 MiB（100 ストリーム超ギャラリー時 ~815 MiB、CPU 使用率 ~1.8%） | フルブラウザエンジンを同梱または内部で実行（一般に RAM・CPU オーバーヘッドが大きい） | プロプライエタリクライアント（リソース使用量はプラットフォームにより異なる） |
| **インストーラー／バイナリサイズ** | Windows x64 Inno Setup インストーラー ~21.5 MiB（`lzma2/ultra64`、単一ファイル静的 `Cohavora.exe` は ~68 MiB） | デスクトップアプリとして配布される場合、Electron バンドルが肥大化しがち | 製品により異なる |
| **セルフホスティングとプライバシー** | **LiveKit および Cohavora Server のセルフホスト**、Fail-Closed E2EE（`FrameCryptor`）、ベンダークラウドの強制なし | 製品に依存（Jitsi はセルフホスト対応） | 主にクラウドホスト型でベンダーロックインあり |
| **組み込みアシスタントとコラボレーション** | ストリーミング ASR 字幕、AI Copilot、ホワイトボード、リモート操作、ローカル WAV 録音 | 通常はプラグインまたは外部ボットが必要 | 有料アドオンやエンタープライズプラン限定であることが多い |
| **クロスプラットフォーム共有コア** | **Windows / Linux / Android / HarmonyOS** 間で単一の C++20 コアを共有（Apple 向けスケルトンを予約済み） | Web UI 経由で共有 | ネイティブ版・Web 版で別個のコードベース |

> [!NOTE]
> **既知の制限事項**
> - **Windows**：**SignPath Foundation** による Authenticode 承認の完了を待っている間、現在は未署名のコミュニティ向けインストーラー（`Cohavora-<version>-windows-x64-unsigned-Setup.exe`、公開 GitHub Actions 上でビルド；実行前に `-sha256sums.txt` で検証してください）を配布しています。アプリ内自動更新は `WinVerifyTrust` を強制しており、公開署名が有効になり次第稼働します。
> - **Ubuntu 22.04+ / 24.04**：フル UI 版の `.deb` / `.tar.xz` パッケージは静的リンクされた Qt 6.11.0 を用いて CI でビルドされています。Linux 向け長期安定化チューニング、被制御側のリモート入力インジェクション（Fail-Closed）と XCB 制御側キーボードマッピング、および Linux 版の `E2EE Required` は現在開発中です。
> - **macOS & iOS**：現時点では純粋な C++20 カーネル／デュアル C11 ABI とホストスケルトン（`samples/ios_kernel_host/`）のみが含まれており、完全なクライアント UI や実機アダプテーションはまだ実装されていません。

---

## 主な特長

- **🚀 ネイティブ性能（Electron ゼロ）**：Windows および Ubuntu 22.04+/24.04 では C++20 + 静的 **Qt 6.11**（QRhi/QSB 全画面動的ガラステーマ、パネル不透明度 40%–100%、静的リンク DX11 / OpenGL レンダラー、Windows 上の DWM フレームレスウィンドウ、Linux 上のオプション Qt 5.15 フォールバック）、Android では **Jetpack Compose**、HarmonyOS NEXT では **ArkTS / ArkUI** を採用。
- **🧠 単一 C++20 コア & デュアル C11 ABI（v4 / v1）**：`cohavora_kernel_rtc` + `cohavora_business_core` が WebRTC/LiveKit セッション、`Session Strand` ディスパッチ、再接続／切断分類、E2EE、ホワイトボード／リモート操作状態、モデレーション権限、Copilot/ASR、および更新検証を一元管理し、**デュアル C11 ABI**（`cohavora_kernel_c` v4 + `cohavora_business_c` v1）、JNI、HarmonyOS NAPI 経由で公開するため、各プラットフォームでの状態機械の重複を完全に排除しています。
- **🎥 ハードウェア優先メディア、ゼロコピー & AI 映像・音声エフェクト**：カスタム [WebRTC ハードウェアエンコーダービルド](https://github.com/a980374208/webrtc_hardEncoder)（NVENC / Intel QSV / AMD AMF / Android & HarmonyOS ネイティブコーデック）、統合 4D ビデオ配信と同時ハードウェアエンコード予算制御、Windows 共有 D3D11 ゼロコピーパイプライン（WGC/MF、SVC フォールバック付き D3D11VA H.264/H.265/VP9/AV1）、クロスプラットフォームの静止フレーム画面共有スロットリング（`Active → 3 fps → 1 fps`）、量子化 INT8 **GTCRN** ノイズ抑制、およびフォールトサーキットブレーカー付き GPU ビデオエフェクト（強化版人物セグメンテーション、MediaPipe V2 美顔・輪郭補正、Fail-Closed バーチャル背景プライバシーシールド、モバイル分割画面リアルタイムプレビュー）を搭載。
- **🤖 AI ネイティブ協業 & カスタムテーマ**：ストリーミング ASR フローティング字幕＆リアルタイム翻訳（OpenAI Realtime、DashScope、Volcengine SAUC、オプションのオフライン **Sherpa-ONNX** / **Vosk**）、会議中ツール呼び出しと共有フォローアップ提案を備えたマルチモーダル AI Copilot、自動議事録、マルチページベクターホワイトボード、共有注釈、リモート操作、弾幕／投票、48 kHz 純粋 C++ WAV ローカル録音、およびオフライン [Web Theme Designer](../../web/theme_designer/README.md) と連携した統一動的ガラステーマを提供。
- **🛡️ Fail-Closed セキュリティ & 検証済みアップデート**：デフォルトで Fail-Closed のルーム E2EE（`FrameCryptor`）、デフォルト HTTPS 専用エンドポイント、`COHARCH2`（`AES-256-GCM` + OS キーストア）によるローカルアーカイブ暗号化、クロスプラットフォーム統一モデレーション権限、署名済みプラグインの強制検証、デフォルトのバイナリハードニング、および 4 つのリリースプラットフォームすべてを対象としたアンチロールバック・ウォーターマーク付き共有コア Ed25519 署名済み更新マニフェストを実装。
- **🔌 単体 LiveKit にもフルエンタープライズスイートにも対応**：ゲストモードで 30 秒以内に任意の LiveKit ルームへ直接接続できるほか、[cohavora-server](https://github.com/a980374208/cohavora-server) と連携してアカウント管理、組織ツリー連絡先、予約会議（会議パスワード対応）、1 対 1 プッシュ着信起動（FCM / MiPush）、および強制 E2EE を利用できます。

<details>
<summary><strong>アーキテクチャ・メディア・セキュリティの詳細</strong></summary>

- **カーネルと ABI 契約**：`#pragma pack(push, 8)` ゼロコピー Direct-Buffer ホットビュー、FlatBuffers `CHV4` イベント、Protobuf `LITE_RUNTIME` + Arena、`yyjson`、`PFFFT`、オプションの `mimalloc`、静的契約ゲート（`verifyNoKotlinKernelFallbacks`、`verify_client_contracts.py`）、および共有 `ClassifyRoomDisconnect`。
- **デスクトップ UI とメディアパイプライン**：ノンブロッキング `WindowModal` ダイアログ、モードレス単一インスタンス設定、言語選択 UI におけるネイティブ言語自称（エンドニム）表示、Windows における回転ディスプレイ対応の自画面除外画面共有、独立したシステム音声トラック、MediaPipe V2 478 点デュアルフェイスセマンティクス、ハロー（輪郭のにじみ）のないぼかし、Ed25519 署名付きオンデマンド `mmap` モデルパック、STR R-Tree ホワイトボード空間インデックス、リモート操作時のローカル入力優先調停と Windows 特権システムキーフィルタリング、および `.cohatheme` / `cohatheme1:` フォーマット。
- **セキュリティレッドライン**：オプトイン式のログイン HTTP デバッグトグル（デフォルト無効；`Release` ビルドでは `LIVEKIT_UIA_*` オーバーライドとともに強制削除）、オプトイン式の暗号化会議履歴（デフォルト無効）、Copilot アカウント読み取りツールに対する明示的なセッション認可、プラグイン署名チェック（Windows Authenticode / macOS Team ID / 非 macOS POSIX では Fail-Closed）、Android `InternalIntentAuth` および HarmonyOS 外部 Want 自動参加ガード、危険な添付ファイルの直接開封ブロック、コンパイル時および JSON 機密ログのマスキング、ならびにデフォルトのバイナリハードニング（`CFG` / `CET` / `ASLR` / `NX` / `RELRO` / `FORTIFY_SOURCE`）。
- **アップデート検証**：`UpdateService` の Ed25519 マニフェスト署名 + アンチロールバック・ウォーターマーク、Windows `WinVerifyTrust` + `"SignPath Foundation"` パブリッシャー固定、Ubuntu 22.04 / 24.04 DEB、Android APK、および HarmonyOS 厳格 pre-CD HAP 検証。

</details>

---

## 共有カーネルアーキテクチャ

Cohavora はすべてのリアルタイム通信および会議ビジネスロジックを **UI 非依存の純粋 C++20 カーネル**（`cohavora_kernel_rtc` + `cohavora_business_core`）に分離し、安定した **デュアル C11 ABI**（`cohavora_kernel_c` v4 + `cohavora_business_c` v1、および `cohavora_media_effect_c`）とともに `cohavora_kernel_jni` および `cohavora_ohos_napi` ブリッジを公開しています。各プラットフォームクライアントはネイティブ UI の描画と OS のメディアキャプチャ／表示のみを担当し、プロトコルやセッション状態機械を重複実装しません。

```mermaid
flowchart LR
    A["ネットワーク & WebRTC コールバック"] --> B["Session Strand（直列化）"]
    B --> C["C++20 カーネル（cohavora_kernel_rtc + business_core）"]
    C --> D["直接 C++ / イミュータブルスナップショット"]
    D --> E["Windows / Ubuntu Qt クライアント"]
    C --> F["デュアル C11 ABI（v4 / v1）/ JNI / NAPI"]
    F --> G["Android / HarmonyOS / ホストスケルトン"]
```

- **単体純粋カーネル SDK ビルド**：`-DCOHAVORA_BUILD_KERNEL_ONLY=ON`（Dev および Release の `kernel-*` プリセット経由）を指定すると、Qt なしで純粋 C++20 カーネルとデュアル C11 ABI ライブラリをビルドできます。このモードでは CLI サンプルは要求されても無効化されます。
- **CLI サンプル**：`-DCOHAVORA_BUILD_KERNEL_ONLY=OFF -DCOHAVORA_BUILD_SAMPLES=ON` で構成し、`simple_room` / `simple_rpc`（および Windows では `cohavora_media_broadcaster`）をビルドします。`windows-x64` 構成プリセットではデフォルトでサンプルが有効化されますが、そのビルドプリセットは `cohavora_app` のみをターゲットとします。
- **主要エントリーポイント**：[C11 Kernel ABI v4](../../src/kernel_c/cohavora_kernel_c.h) · [C11 Business ABI v1](../../src/business_c/cohavora_business_c.h) · [メディアエフェクト C ABI](../../src/kernel_c/cohavora_media_effect_c.h) · [会議コーディネーター](../../src/core/meeting_coordinator.cpp) · [JNI ブリッジ](../../src/kernel_jni/) · [HarmonyOS NAPI ブリッジ](../../src/kernel_ohos_napi/) · [カーネルビルドプリセット](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios)

---

## 対応プラットフォームとビルド済みリリース

| プラットフォーム | ステータス | カーネルバインディング & UI スタック | メディア & ネイティブ機能 | ビルドガイド |
| --- | --- | --- | --- | --- |
| **Windows x64** | **対応済み（フルデスクトップ）** | 直接 C++20 + 静的 Qt 6.11.0（QRhi/QSB ガラステーマ、DWM フレームレス、MVD） | 内蔵 DX11 / OpenGL レンダラー、D3D11VA ゼロコピーデコード（H.264/H.265/VP9/AV1）、NVENC/QSV/AMF、WGC/D3D11 ゼロコピー画面共有（静止フレームスロットリング）、システム音声、リモート操作、ONNX Runtime & GTCRN エフェクト | [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) |
| **Ubuntu 22.04+ / 24.04 x64** | **対応済み（フルデスクトップ）** | 直接 C++20 + 静的 Qt 6.11.0（標準ビルド済み版、Wayland + XCB；オプションでレガシー Qt 5.15.18）（`ubuntu-x64` / `ubuntu-meeting`） | V4L2 カメラ、Wayland PipeWire ScreenCast + ネイティブ X11 キャプチャフォールバック（`XShm`/`XComposite`/`XRandR`、静止フレームスロットリング）、PulseAudio システム音声モニター、Secret Service 資格情報ストア、オプション VAAPI/NVENC/QSV | [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) |
| **Android (`arm64-v8a`)** | **対応済み（フルモバイル）** | `libcohavora_kernel_jni.so`（JNI → デュアル C11 ABI v4/v1）+ Jetpack Compose（API 24–35、16 KB ページアライメント）+ オプション `:plugin-ai-litert` / `:plugin-ai-qnn` / `:plugin-asr` | AAudio 低遅延音声、ネイティブ H.264 & ゼロコピー Surface 画面共有、PiP、システム音声共有、FCM/MiPush 起動、全画面ガラステーマ、MediaPipe V2 & 分割画面ライブエフェクト、ホワイトボード & AI Copilot | [Android](../guides/BUILD.md#android-client--jni-kernel-build) |
| **HarmonyOS NEXT** | **対応済み（マルチモジュール）** | `libcohavora_ohos_napi.so`（NAPI → デュアル C11 ABI v4/v1）+ ArkTS / ArkUI（`API 20 / 6.0.0(20)`、静的 STL リリースプリセット） | `OHAudio`、`AVCodec`、`OH_NativeBuffer` / `native_vsync` ゼロコピーパイプライン（`arm64-v8a` / `x86_64`）、PiP（`typeNode XComponent`）、MindSpore Lite & 分割画面ライブエフェクト、全画面ガラステーマ、注釈／ホワイトボード、境界付き HAP アップデーター | [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build) |
| **macOS / iOS (`arm64`)** | **スケルトンのみ（未対応）** | 純粋カーネルプリセット（Dev & Release）+ デュアル C11 ABI（`CohavoraKernelC` / `CohavoraBusinessC`）& ObjC++ ホストスケルトン（`samples/ios_kernel_host/`） | Swift モジュールマップ、VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent` 契約スタブ、Metal & CoreML+Vision フック — **完全なクライアント UI や実機アダプテーションはまだありません** | [スケルトンノート](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) |

### ビルド済みリリース成果物とチェックサム

| プラットフォーム | リリースアセット | 検証・備考 | ワークフロー |
| --- | --- | --- | --- |
| **Windows x64** | `Cohavora-<version>-windows-x64-Setup.exe`（SignPath 2 パス）または `Cohavora-<version>-windows-x64-unsigned-Setup.exe` | 成果物ごとの `*-sha256sums.txt` 付き；`cpack` によりローカルでポータブル ZIP を生成可能 | [`windows-release-signpath.yml`](../../.github/workflows/windows-release-signpath.yml) |
| **Ubuntu 22.04+ / 24.04 amd64** | `Cohavora-<version>-Ubuntu22.04-amd64.deb` & strip 済み `.tar.xz` | `ubuntu:22.04` ベースラインでビルド（`GLIBC <= 2.35` / `GLIBCXX <= 3.4.30`）、分離された `.ddeb` デバッグシンボル、オプション LGPL VAAPI アーカイブ + `*-sha256sums.txt` | [`linux-release.yml`](../../.github/workflows/linux-release.yml) |
| **Android `arm64-v8a`** | 署名済み `Cohavora-<version>-android-arm64-release.apk` / `directRelease.apk` | `*-sha256sums.txt`；Google Play 用 `.aab` はワークフロー Actions アーティファクトに保存 | [`android-release.yml`](../../.github/workflows/android-release.yml) |
| **HarmonyOS NEXT `arm64-v8a`** | 署名済み `Cohavora-<version>-ohos-arm64-release.hap`（`com.cohavora.app`） | `*-sha256sums.txt`；署名済み AppGallery 用 `.app` はワークフロー Actions アーティファクトに保存 | [`harmony-release.yml`](../../.github/workflows/harmony-release.yml) |

---

## ソースからのビルド

- **完全なビルドガイド**：[docs/guides/BUILD.md](../guides/BUILD.md) — **CMake >= 3.28** が必要です。[CMakePresets.json](../../CMakePresets.json)（Windows MSVC PGO `windows-x64-pgo-gen` / `windows-x64-pgo-use` およびクロスプラットフォーム Dev & Release `kernel-*` プリセットを含む）またはヘルパースクリプト（[build/configure.bat](../../build/configure.bat) / [build/configure.sh](../../build/configure.sh)）を使用し、**[cohavora-archive Releases](https://github.com/a980374208/cohavora-archive/releases)** から SHA-256 検証済みの WebRTC / 静的 Qt 6.11.0 / オプション `h265-runtime` アーカイブを取得します。
- **プラットフォーム別ショートカット**：[共有カーネル](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) · [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) · [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) · [Android](../guides/BUILD.md#android-client--jni-kernel-build) · [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build)
- **AI 支援による Windows セットアップ**：[build/prompts/windows-build-assistant.txt](../../build/prompts/windows-build-assistant.txt) をターミナルアクセス権のあるコーディングエージェントにコピーすると、VS / CMake / vcpkg の環境検査からビルド手順の案内までを自動で実行できます。

---

## ドキュメント・ツール・ライセンス

- **[パッケージングと署名済み更新マニフェスト](../guides/PACKAGING.md)** — 4 プラットフォーム向け GitHub Actions Draft-Release ガードレール、SignPath 2 パスおよび未署名コミュニティモード、DEB / `.tar.xz` / APK / AAB / HAP パッケージング、および Ed25519 署名済み更新マニフェスト。
- **[コード署名ポリシー](../CODE_SIGNING_POLICY.md)** — [SignPath.io](https://signpath.io/) による無償コード署名提供、証明書発行：[SignPath Foundation](https://signpath.org/)。
- **[Web Theme Designer](../../web/theme_designer/README.md)** — スタンドアロンのオフライン WebGL 1/2 動的テーマスタジオおよび `.cohatheme` / `cohatheme1:` パッケージャー（オプションの Emscripten WASM 検証対応）。
- **[Perf Score Dashboard](../../web/perf_score_dashboard/README.md)** — Cohavora デスクトップクライアント向けの依存関係ゼロのスタンドアロン・ループバック PassMark デュアルアンカー性能ダッシュボード（デフォルト無効のホワイトボックス性能プローブ制御、8 ロール CPU 帰属分析、オフラインリプレイ＆ A/B 比較）。
- **[オープンソース依存関係とサードパーティ通知](../THIRD_PARTY_NOTICES.md)** — サードパーティコンポーネント一覧およびバイナリ配布コンプライアンスに関する注記。
- **[ライセンス](../../LICENSE)** — Cohavora 独自のソースコードは **Apache License 2.0** の下で公開されています。

---

## コントリビューション

細部の粗やプラットフォーム互換性のバグ、便利な改善点を見つけましたか？ぜひ [PR を送信](https://github.com/a980374208/Cohavora/pulls) または [Issue を登録](https://github.com/a980374208/Cohavora/issues) してください！

- **小規模な修正と UX の磨き込み**：フォークして直接 PR を作成してください（1 PR あたり 1 つの明確な変更を推奨）。テスト済みの AI 支援 PR も同様に歓迎します。
- **大規模な機能やクロスプラットフォーム／ABI の変更**：手戻りを防ぐため、特にデュアル C11 ABI や共有カーネル契約に触れる場合は、事前に Issue を立てて方向性を擦り合わせてください。
- **マージ前の確認事項**：対象プラットフォームのビルドおよびテスト（例：`ctest --preset windows-x64`、`ctest --preset ubuntu-x64`、Android の `verifyNoKotlinKernelFallbacks`、クロスプラットフォーム ABI / i18n / バージョン同期 / OHOS / Android 契約チェックを行う `python build/checks/verify_client_contracts.py`）に合格してください。手動でのバージョン番号の更新は不要であり、マージ時には元の著者の帰属が保持されます。
- **詳細なガイドラインとプロジェクト境界**（単一真実源コア、E2EE／セキュリティレッドライン、MVD UI & ABI ルール）については [CONTRIBUTING.md](../CONTRIBUTING.md) に記載されています。

---

## Star 履歴

<a href="https://www.star-history.com/#a980374208/Cohavora&Date">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date&theme=dark" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
   <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
 </picture>
</a>
