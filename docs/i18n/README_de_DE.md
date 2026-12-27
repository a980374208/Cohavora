<div align="center">

# Cohavora

**Plattformübergreifender nativer C++20- & WebRTC-Videokonferenz-Client und Echtzeit-Kommunikationskernel**

Entwickelt für selbst gehostetes **LiveKit** und **[cohavora-server](https://github.com/a980374208/cohavora-server)** — null Electron-Ballast, ein einheitlicher reiner C++20-Kern, durchgängige Hardwarebeschleunigung, standardmäßige Fail-Closed-Ende-zu-Ende-Verschlüsselung (E2EE) und ein integrierter KI-Kollaborationsassistent.

[English](../../README.md) · [简体中文](../README_zh_CN.md) · [繁體中文](README_zh_TW.md) · [日本語](README_ja_JP.md) · [Deutsch](README_de_DE.md) · [Español](README_es_ES.md) · [Français](README_fr_FR.md) · [Italiano](README_it_IT.md) · [한국어](README_ko_KR.md)<br/>
[Português (Brasil)](README_pt_BR.md) · [Русский](README_ru_RU.md) · [Türkçe](README_tr_TR.md) · [Polski](README_pl_PL.md) · [Čeština](README_cs_CZ.md) · [العربية](README_ar_SA.md) · [Tiếng Việt](README_vi_VN.md) · [Bahasa Indonesia](README_id_ID.md)

[![Releases](https://img.shields.io/github/v/release/a980374208/Cohavora?include_prereleases&label=Release&color=0969da)](https://github.com/a980374208/Cohavora/releases)
[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](../../LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![Platforms](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#plattformen--vorgefertigte-releases)

[Schnellstart](#3-schritte-schnellstart) · [Vergleich](#cohavora-vs-web--electron--kommerzielle-clients) · [Highlights](#wichtigste-highlights) · [Architektur](#gemeinsame-kernel-architektur) · [Plattformen & Releases](#plattformen--vorgefertigte-releases) · [Build](#aus-dem-quellcode-bauen) · [Doku & Tools](#dokumentation-tools--lizenz) · [Mitwirken](#mitwirken)

</div>

---

## Demo & plattformübergreifende Vorschau

https://github.com/user-attachments/assets/6aff8962-56ee-42f7-82fc-5b1481c3d747

![Plattformübergreifender Cohavora-Arbeitsbereich mit Glas-Themes, AI Copilot und Live-ASR-Untertiteln](../assets/preview-workspace.jpg)
*Vorschau des plattformübergreifenden Arbeitsbereichs: dunkles Glas-Theme unter Android, Starlight-Glas-Theme unter Windows-Desktop mit AI Copilot & Live-Sprachtranskription sowie HarmonyOS NEXT-Startbildschirm.*

![Cohavora-Galerieansicht mit über 100 Streams und Live-Telemetrie auf Android, Windows und HarmonyOS NEXT](../assets/preview-meeting-telemetry.jpg)
*Vorschau für plattformübergreifende Live-Meetings & Telemetrie: Android, Windows (103-Teilnehmer-Galerie + Meeting Telemetry Live) und HarmonyOS NEXT.*

---

## 3-Schritte-Schnellstart

1. **Vorgefertigte Pakete herunterladen** unter **[Releases](https://github.com/a980374208/Cohavora/releases)** (Windows x64 `.exe`, Ubuntu 22.04+ / 24.04 `.deb` & `.tar.xz`, Android arm64 `.apk`, HarmonyOS NEXT arm64 `.hap`, jeweils gepaart mit `<artifact>-sha256sums.txt`), oder [aus dem Quellcode bauen](#aus-dem-quellcode-bauen).
2. **LiveKit vorbereiten (selbst gehostet oder Cloud)**: Optional LiveKit + das Business-Backend mit Docker Compose über [cohavora-server](https://github.com/a980374208/cohavora-server) ([`deployments/docker-compose.yml`](https://github.com/a980374208/cohavora-server/blob/main/deployments/docker-compose.yml)) bereitstellen.
3. **Beitritt in 30 Sekunden**: Cohavora starten → **Gastzugang** → **Meeting beitreten** → **Erweiterte LiveKit-Verbindung** aufklappen → `wss://...`-URL und Raum-JWT einfügen ([Anleitung](../guides/BUILD.md#joining-your-first-meeting)); oder bei `cohavora-server` anmelden für Unternehmenskonten, Organisationsbaum-Kontakte, geplante Meetings (mit Passwort), 1-zu-1-Push-Anrufe und erzwungene Raum-E2EE.

---

## Cohavora vs. Web / Electron / kommerzielle Clients

| Dimension | **Cohavora** | **Browser- / Electron-Clients** (z. B. Jitsi Web / Wrapper-Apps) | **Kommerzielles SaaS** (z. B. Zoom / Teams) |
| --- | --- | --- | --- |
| **Laufzeitumgebung & Speicher** | Natives **C++20 + Qt** (kein Chromium) · ~87 MiB privater Speicher im Leerlauf/eingependelt unter Win11 (~815 MiB & ~1.8% CPU in der Galerie mit 100+ Streams) | Bündelt oder läuft in einer vollständigen Browser-Engine (typischerweise höherer RAM- & CPU-Overhead) | Proprietärer Client; Ressourcenverbrauch variiert je nach Plattform |
| **Installer- / Binärgröße** | ~21.5 MiB Windows x64 Inno-Setup-Installer (`lzma2/ultra64`; ~68 MiB statische Einzeldatei `Cohavora.exe`) | Als Desktop-Apps oft große Electron-Bundles | Variiert |
| **Self-Hosting & Datenschutz** | **Selbst gehostetes LiveKit & Cohavora Server**, Fail-Closed-E2EE (`FrameCryptor`), keine erzwungene Anbieter-Cloud | Abhängig vom Produkt (Jitsi unterstützt Self-Hosting) | Meist Cloud-gehostet, Anbieterbindung |
| **Integrierter Assistent & Kollaboration** | Streaming-ASR-Untertitel, AI Copilot, Whiteboard, Fernsteuerung, lokale WAV-Aufnahme | Meist Plugins oder externe Bots | Oft kostenpflichtige Add-ons / Enterprise-Tarife |
| **Plattformübergreifender gemeinsamer Kern** | Ein einziger C++20-Kern für **Windows / Linux / Android / HarmonyOS** (Apple-Skelette reserviert) | Geteilt über Web-UI | Getrennte native/Web-Codebasen |

> [!NOTE]
> **Aktuell bekannte Einschränkungen**
> - **Windows**: Liefert derzeit unsignierte Community-Installer aus (`Cohavora-<version>-windows-x64-unsigned-Setup.exe`, gebaut über öffentliche GitHub Actions; vor der Ausführung die zugehörige `-sha256sums.txt` prüfen), während die Authenticode-Freigabe der **SignPath Foundation** aussteht; automatische In-App-Updates erzwingen `WinVerifyTrust` und werden aktiviert, sobald die öffentliche Signierung freigeschaltet ist.
> - **Ubuntu 22.04+ / 24.04**: Vollständige UI-Pakete (`.deb` / `.tar.xz`) werden per CI mit statischem Qt 6.11.0 gebaut; die Linux-Langzeitstabilitätsabstimmung, die Eingabeinjektion auf der gesteuerten Seite bei Fernsteuerung (Fail-Closed) & XCB-Controller-Tastaturzuordnung sowie Linux `E2EE Required` befinden sich noch in Arbeit.
> - **macOS & iOS**: Enthalten derzeit nur den reinen C++20-Kernel / die duale C11-ABI und Host-Skelette (`samples/ios_kernel_host/`); noch keine vollständige Client-UI oder Geräteanpassung.

---

## Wichtigste Highlights

- **🚀 Native Performance (ohne Electron)**: C++20 + statisches **Qt 6.11** unter Windows und Ubuntu 22.04+/24.04 (dynamische QRhi/QSB-Vollfenster-Glas-Themes, 40%–100% Panel-Deckkraft, statisch gelinkte DX11- / OpenGL-Renderer, rahmenlose DWM-Fenster unter Windows, optionaler Qt 5.15-Fallback unter Linux), **Jetpack Compose** unter Android und **ArkTS / ArkUI** unter HarmonyOS NEXT.
- **🧠 Einheitlicher C++20-Kern & duale C11-ABI (v4 / v1)**: `cohavora_kernel_rtc` + `cohavora_business_core` steuern WebRTC/LiveKit-Sitzungen, `Session Strand`-Dispatch, Wiederverbindungs-/Verbindungsabbruch-Klassifizierung, E2EE, Whiteboard-/Fernsteuerungsstatus, Moderationshoheit, Copilot/ASR und Update-Verifizierung — bereitgestellt über **duale C11-ABIs** (`cohavora_kernel_c` v4 + `cohavora_business_c` v1), JNI und HarmonyOS NAPI ohne duplizierte Plattform-Zustandsautomaten.
- **🎥 Hardware-First-Medien, Zero-Copy & KI-A/V-Effekte**: Eigene [WebRTC-Hardware-Encoder-Builds](https://github.com/a980374208/webrtc_hardEncoder) (NVENC / Intel QSV / AMD AMF / native Android- & HarmonyOS-Codecs), einheitliche 4D-Videopublizierung & Budgetsteuerung für gleichzeitige Hardware-Encodes, geteilte Windows-D3D11-Zero-Copy-Pipeline (WGC/MF, D3D11VA H.264/H.265/VP9/AV1 mit SVC-Fallback), plattformübergreifende Drosselung statischer Bildschirmfreigabe-Frames (`Active → 3 fps → 1 fps`), quantisierte INT8-**GTCRN**-Rauschunterdrückung und GPU-Videoeffekte mit Fehlerschutzschalter (verbesserte Porträtsegmentierung, MediaPipe V2 Beauty/Reshaping, Fail-Closed Virtual Background Privacy Shield, mobile Split-Screen-Live-Vorschau).
- **🤖 KI-native Kollaboration & benutzerdefinierte Themes**: Fließende Streaming-ASR-Untertitel & Live-Übersetzung (OpenAI Realtime, DashScope, Volcengine SAUC, optional offline mit **Sherpa-ONNX** / **Vosk**), multimodaler AI Copilot mit Tool-Aufrufen im Meeting & geteilten Anschlussvorschlägen, automatisierte Meeting-Protokolle, mehrseitiges Vektor-Whiteboard, gemeinsame Annotationen, Fernsteuerung, Danmaku/Umfragen, lokale 48-kHz-WAV-Aufnahme in reinem C++ sowie einheitliche dynamische Glas-Themes mit einem Offline-[Web Theme Designer](../../web/theme_designer/README.md).
- **🛡️ Fail-Closed-Sicherheit & verifizierte Updates**: Standardmäßige Fail-Closed-Raum-E2EE (`FrameCryptor`), standardmäßig nur HTTPS-Endpunkte, lokale Archivverschlüsselung `COHARCH2` (`AES-256-GCM` + OS-Keystore), einheitliche plattformübergreifende Moderationshoheit, Durchsetzung signierter Plugins, standardmäßige Binärhärtung und im gemeinsamen Kern Ed25519-signierte Update-Manifeste mit Anti-Rollback-Wasserzeichen auf allen 4 Release-Plattformen.
- **🔌 Eigenständiges LiveKit oder vollständige Enterprise-Suite**: Direkt im Gastmodus in 30 Sekunden mit jedem LiveKit-Raum verbinden oder mit [cohavora-server](https://github.com/a980374208/cohavora-server) kombinieren für Konten, Organisationsbaum-Kontakte, geplante Meetings (mit Meeting-Passwörtern), 1-zu-1-Push-Wake-Anrufe (FCM / MiPush) und erzwungene E2EE.

<details>
<summary><strong>Architektur, Medien & Sicherheit im Detail</strong></summary>

- **Kernel- & ABI-Verträge**: `#pragma pack(push, 8)` Zero-Copy-Direct-Buffer-Hot-Views, FlatBuffers-`CHV4`-Events, Protobuf `LITE_RUNTIME` + Arena, `yyjson`, `PFFFT`, optionales `mimalloc`, statische Vertragsprüfungen (`verifyNoKotlinKernelFallbacks`, `verify_client_contracts.py`) und gemeinsames `ClassifyRoomDisconnect`.
- **Desktop-UI & Medienpipeline**: Nicht-blockierende `WindowModal`-Dialoge, nicht-modale Einzelinstanz-Einstellungen, native Sprach-Endonyme in Sprachauswahlen, sich selbst ausschließende Bildschirmfreigabe auf gedrehten Displays unter Windows, unabhängige Systemaudio-Tracks, MediaPipe V2 478-Punkt-Dual-Face-Semantik, halofreie Unschärfe, Ed25519-signierte On-Demand-`mmap`-Modellpakete, räumlicher STR-R-Tree-Whiteboard-Index, lokale Eingabeprioritätsarbitrierung bei Fernsteuerung & Filterung privilegierter Windows-Systemtasten sowie das Format `.cohatheme` / `cohatheme1:`.
- **Sicherheits-Redlines**: Opt-in-HTTP-Debug-Schalter beim Login (standardmäßig aus; wird zusammen mit `LIVEKIT_UIA_*`-Overrides in `Release` zwangsweise entfernt), Opt-in für verschlüsselten Meeting-Verlauf (standardmäßig aus), explizite Sitzungsautorisierung für Copilot-Werkzeuge zum Lesen von Kontodaten, Plugin-Signaturprüfungen (Windows Authenticode / macOS Team ID / Fail-Closed auf Nicht-macOS-POSIX), Android-`InternalIntentAuth` & HarmonyOS-Schutz gegen automatischen Beitritt per externem Want, Blockierung des direkten Öffnens gefährlicher Anhänge, Bereinigung sensibler Geheimnisse in Logs zur Kompilierzeit & in JSON sowie standardmäßige Binärhärtung (`CFG` / `CET` / `ASLR` / `NX` / `RELRO` / `FORTIFY_SOURCE`).
- **Update-Verifizierung**: Ed25519-Manifestsignaturen des `UpdateService` + Anti-Rollback-Wasserzeichen, Windows `WinVerifyTrust` + Publisher-Pinning auf `"SignPath Foundation"`, Ubuntu 22.04 / 24.04 DEB, Android APK sowie strikte Vorab-CD-HAP-Verifizierung unter HarmonyOS.

</details>

---

## Gemeinsame Kernel-Architektur

Cohavora kapselt die gesamte Echtzeitkommunikations- und Meeting-Geschäftslogik in einem **UI-agnostischen reinen C++20-Kernel** (`cohavora_kernel_rtc` + `cohavora_business_core`) und stellt stabile **duale C11-ABIs** (`cohavora_kernel_c` v4 + `cohavora_business_c` v1 sowie `cohavora_media_effect_c`) samt `cohavora_kernel_jni`- und `cohavora_ohos_napi`-Bridges bereit. Plattform-Clients übernehmen ausschließlich das native UI-Rendering sowie die Betriebssystem-Medienerfassung und -darstellung, ohne Protokoll- oder Sitzungszustandsautomaten zu duplizieren.

```mermaid
flowchart LR
    A["Netzwerk- & WebRTC-Callbacks"] --> B["Session Strand (serialisiert)"]
    B --> C["C++20-Kernel (cohavora_kernel_rtc + business_core)"]
    C --> D["Direktes C++ / unveränderliche Snapshots"]
    D --> E["Windows- / Ubuntu-Qt-Clients"]
    C --> F["Duale C11-ABI (v4 / v1) / JNI / NAPI"]
    F --> G["Android / HarmonyOS / Host-Skelette"]
```

- **Eigenständiger Pure-Kernel-SDK-Build**: Übergeben Sie `-DCOHAVORA_BUILD_KERNEL_ONLY=ON` (über die Dev- & Release-Presets `kernel-*`), um den reinen C++20-Kernel und die dualen C11-ABI-Bibliotheken ohne Qt zu bauen; dieser Modus deaktiviert CLI-Beispiele selbst dann, wenn sie angefordert werden.
- **CLI-Beispiele**: Konfigurieren Sie mit `-DCOHAVORA_BUILD_KERNEL_ONLY=OFF -DCOHAVORA_BUILD_SAMPLES=ON` und bauen Sie anschließend `simple_room` / `simple_rpc` (sowie `cohavora_media_broadcaster` unter Windows). Das Konfigurations-Preset `windows-x64` aktiviert Beispiele standardmäßig, während sein Build-Preset nur auf `cohavora_app` abzielt.
- **Wichtige Einstiegspunkte**: [C11-Kernel-ABI v4](../../src/kernel_c/cohavora_kernel_c.h) · [C11-Business-ABI v1](../../src/business_c/cohavora_business_c.h) · [Media-Effects-C-ABI](../../src/kernel_c/cohavora_media_effect_c.h) · [Meeting Coordinator](../../src/core/meeting_coordinator.cpp) · [JNI-Bridge](../../src/kernel_jni/) · [HarmonyOS-NAPI-Bridge](../../src/kernel_ohos_napi/) · [Kernel-Build-Presets](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios)

---

## Plattformen & vorgefertigte Releases

| Plattform | Status | Kernel-Anbindung & UI-Stack | Medien & native Fähigkeiten | Build-Anleitung |
| --- | --- | --- | --- | --- |
| **Windows x64** | **Angepasst (vollständiger Desktop)** | Direktes C++20 + statisches Qt 6.11.0 (QRhi/QSB-Glas-Themes, rahmenlos via DWM, MVD) | Integrierte DX11- / OpenGL-Renderer, D3D11VA-Zero-Copy-Dekodierung (H.264/H.265/VP9/AV1), NVENC/QSV/AMF, WGC/D3D11-Zero-Copy-Bildschirmfreigabe (Drosselung statischer Frames), Systemaudio, Fernsteuerung, ONNX Runtime & GTCRN-Effekte | [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) |
| **Ubuntu 22.04+ / 24.04 x64** | **Angepasst (vollständiger Desktop)** | Direktes C++20 + statisches Qt 6.11.0 (Standard-Prebuilt, Wayland + XCB; optional Legacy-Qt 5.15.18) (`ubuntu-x64` / `ubuntu-meeting`) | V4L2-Kamera, Wayland-PipeWire-ScreenCast + nativer X11-Capture-Fallback (`XShm`/`XComposite`/`XRandR`, Drosselung statischer Frames), PulseAudio-Systemaudio-Monitor, Secret-Service-Anmeldeinformationsspeicher, optional VAAPI/NVENC/QSV | [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) |
| **Android (`arm64-v8a`)** | **Angepasst (vollständig mobil)** | `libcohavora_kernel_jni.so` (JNI → Duale C11-ABI v4/v1) + Jetpack Compose (API 24–35, 16-KB-Seitenausrichtung) + optional `:plugin-ai-litert` / `:plugin-ai-qnn` / `:plugin-asr` | AAudio mit geringer Latenz, natives H.264 & Zero-Copy-Surface-Bildschirmfreigabe, PiP, Systemaudio-Freigabe, FCM/MiPush-Wake-up, Vollfenster-Glas-Theme, MediaPipe V2 & Split-Screen-Live-Effekte, Whiteboard & AI Copilot | [Android](../guides/BUILD.md#android-client--jni-kernel-build) |
| **HarmonyOS NEXT** | **Angepasst (Multi-Modul)** | `libcohavora_ohos_napi.so` (NAPI → Duale C11-ABI v4/v1) + ArkTS / ArkUI (`API 20 / 6.0.0(20)`, statisches STL-Release-Preset) | `OHAudio`, `AVCodec`, `OH_NativeBuffer` / `native_vsync`-Zero-Copy-Pipeline (`arm64-v8a` / `x86_64`), PiP (`typeNode XComponent`), MindSpore Lite & Split-Screen-Live-Effekte, Vollfenster-Glas-Theme, Annotationen/Whiteboard, begrenzter HAP-Updater | [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build) |
| **macOS / iOS (`arm64`)** | **Nur Skelett (noch nicht angepasst)** | Reine Kernel-Presets (Dev & Release) + Duale C11-ABI (`CohavoraKernelC` / `CohavoraBusinessC`) & ObjC++-Host-Skelett (`samples/ios_kernel_host/`) | Swift-Modulemaps, VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent`-Vertragsstubs, Metal- & CoreML+Vision-Hooks — **noch keine vollständige Client-UI oder Geräteanpassung** | [Skelett-Hinweise](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) |

### Vorgefertigte Release-Artefakte & Prüfsummen

| Plattform | Release-Assets | Verifizierung & Hinweise | Workflow |
| --- | --- | --- | --- |
| **Windows x64** | `Cohavora-<version>-windows-x64-Setup.exe` (SignPath Two-Pass) oder `Cohavora-<version>-windows-x64-unsigned-Setup.exe` | `*-sha256sums.txt` pro Artefakt; portables ZIP lokal über `cpack` verfügbar | [`windows-release-signpath.yml`](../../.github/workflows/windows-release-signpath.yml) |
| **Ubuntu 22.04+ / 24.04 amd64** | `Cohavora-<version>-Ubuntu22.04-amd64.deb` & gestripptes `.tar.xz` | Gebaut auf `ubuntu:22.04`-Basislinie (`GLIBC <= 2.35` / `GLIBCXX <= 3.4.30`), getrennte `.ddeb`-Debugsymbole, optionales LGPL-VAAPI-Archiv + `*-sha256sums.txt` | [`linux-release.yml`](../../.github/workflows/linux-release.yml) |
| **Android `arm64-v8a`** | Signiertes `Cohavora-<version>-android-arm64-release.apk` / `directRelease.apk` | `*-sha256sums.txt`; Google-Play-`.aab` in den Workflow-Actions-Artefakten aufbewahrt | [`android-release.yml`](../../.github/workflows/android-release.yml) |
| **HarmonyOS NEXT `arm64-v8a`** | Signiertes `Cohavora-<version>-ohos-arm64-release.hap` (`com.cohavora.app`) | `*-sha256sums.txt`; signiertes AppGallery-`.app` in den Workflow-Actions-Artefakten aufbewahrt | [`harmony-release.yml`](../../.github/workflows/harmony-release.yml) |

---

## Aus dem Quellcode bauen

- **Vollständige Build-Anleitung**: [docs/guides/BUILD.md](../guides/BUILD.md) — erfordert **CMake >= 3.28**; verwendet [CMakePresets.json](../../CMakePresets.json) (einschließlich Windows-MSVC-PGO `windows-x64-pgo-gen` / `windows-x64-pgo-use` sowie plattformübergreifender Dev- & Release-Presets `kernel-*`) oder Hilfsskripte ([build/configure.bat](../../build/configure.bat) / [build/configure.sh](../../build/configure.sh)), die SHA-256-verifizierte Archive für WebRTC / statisches Qt 6.11.0 / optionales `h265-runtime` aus den **[cohavora-archive Releases](https://github.com/a980374208/cohavora-archive/releases)** herunterladen.
- **Plattform-Direktlinks**: [Gemeinsamer Kernel](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) · [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) · [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) · [Android](../guides/BUILD.md#android-client--jni-kernel-build) · [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build)
- **KI-gestützte Windows-Einrichtung**: Kopieren Sie [build/prompts/windows-build-assistant.txt](../../build/prompts/windows-build-assistant.txt) an einen Coding-Agenten mit Terminalzugriff, um VS / CMake / vcpkg zu prüfen und den Build automatisch Schritt für Schritt durchzuführen.

---

## Dokumentation, Tools & Lizenz

- **[Paketierung & signierte Update-Manifeste](../guides/PACKAGING.md)** — GitHub-Actions-Draft-Release-Schutzmaßnahmen für 4 Plattformen, SignPath-Two-Pass- & unsignierte Community-Modi, DEB- / `.tar.xz`- / APK- / AAB- / HAP-Paketierung sowie Ed25519-signierte Update-Manifeste.
- **[Richtlinie zur Code-Signierung](../CODE_SIGNING_POLICY.md)** — Kostenlose Code-Signierung bereitgestellt von [SignPath.io](https://signpath.io/), Zertifikat von [SignPath Foundation](https://signpath.org/).
- **[Web Theme Designer](../../web/theme_designer/README.md)** — Eigenständiges Offline-WebGL-1/2-Studio für dynamische Themes und `.cohatheme`- / `cohatheme1:`-Packer (optionale Emscripten-WASM-Validierung).
- **[Perf Score Dashboard](../../web/perf_score_dashboard/README.md)** — Eigenständiges, abhängigkeitsfreies Loopback-PassMark-Dual-Anchor-Performance-Dashboard für Cohavora-Desktop-Clients (steuert standardmäßig deaktivierte Whitebox-Performance-Probes, 8-Rollen-CPU-Zuordnung, Offline-Replay & A/B-Diff).
- **[Open-Source-Abhängigkeiten & Hinweise zu Drittanbietern](../THIRD_PARTY_NOTICES.md)** — Vollständige Liste der Drittanbieterkomponenten und Hinweise zur Compliance bei der Binärverteilung.
- **[Lizenz](../../LICENSE)** — Der eigene Quellcode von Cohavora steht unter der **Apache-2.0-Lizenz**.

---

## Mitwirken

Haben Sie eine raue Kante, einen Plattformkompatibilitätsfehler oder eine nützliche Verbesserung gefunden? Gerne können Sie einen [PR eröffnen](https://github.com/a980374208/Cohavora/pulls) oder ein [Issue melden](https://github.com/a980374208/Cohavora/issues)!

- **Kleine Korrekturen & UX-Feinschliff**: Forken Sie das Repository und eröffnen Sie direkt einen PR (streben Sie eine fokussierte Änderung pro PR an); getestete, KI-gestützte PRs sind ebenso willkommen.
- **Größere Funktionen oder plattformübergreifende / ABI-Änderungen**: Bitte eröffnen Sie zuerst ein Issue, um die Richtung abzustimmen und Nacharbeit zu vermeiden (insbesondere bei Änderungen an den dualen C11-ABIs oder gemeinsamen Kernel-Verträgen).
- **Vor dem Zusammenführen**: Bestehen Sie die relevanten Builds und Tests für Ihre Zielplattform (z. B. `ctest --preset windows-x64`, `ctest --preset ubuntu-x64`, Android `verifyNoKotlinKernelFallbacks` sowie `python build/checks/verify_client_contracts.py` für plattformübergreifende ABI- / i18n- / Version-Sync- / OHOS- / Android-Vertragsprüfungen); eine manuelle Versionsnummernerhöhung ist nicht erforderlich, und die ursprüngliche Autorenzuschreibung bleibt beim Merge erhalten.
- **Detaillierte Richtlinien & Projektgrenzen** (Single-Source-of-Truth-Kern, E2EE-/Sicherheits-Redlines, MVD-UI- & ABI-Regeln) sind in [CONTRIBUTING.md](../CONTRIBUTING.md) dokumentiert.

---

## Star-Verlauf

<a href="https://www.star-history.com/#a980374208/Cohavora&Date">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date&theme=dark" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
   <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
 </picture>
</a>
