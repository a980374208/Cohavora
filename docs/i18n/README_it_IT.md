<div align="center">

# Cohavora

**Client nativo multipiattaforma per videoconferenze in C++20 e WebRTC e kernel di comunicazione in tempo reale**

Progettato per **LiveKit** self-hosted e **[cohavora-server](https://github.com/a980374208/cohavora-server)** — zero Electron superfluo, un core unificato in puro C++20, accelerazione hardware end-to-end, E2EE fail-closed predefinita e un assistente IA integrato per la collaborazione.

[English](../../README.md) · [简体中文](../README_zh_CN.md) · [繁體中文](README_zh_TW.md) · [日本語](README_ja_JP.md) · [Deutsch](README_de_DE.md) · [Español](README_es_ES.md) · [Français](README_fr_FR.md) · [Italiano](README_it_IT.md) · [한국어](README_ko_KR.md)<br/>
[Português (Brasil)](README_pt_BR.md) · [Русский](README_ru_RU.md) · [Türkçe](README_tr_TR.md) · [Polski](README_pl_PL.md) · [Čeština](README_cs_CZ.md) · [العربية](README_ar_SA.md) · [Tiếng Việt](README_vi_VN.md) · [Bahasa Indonesia](README_id_ID.md)

[![Releases](https://img.shields.io/github/v/release/a980374208/Cohavora?include_prereleases&label=Release&color=0969da)](https://github.com/a980374208/Cohavora/releases)
[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](../../LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![Platforms](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#piattaforme-e-release-precompilate)

[Avvio rapido](#avvio-rapido-in-3-passaggi) · [Confronto](#cohavora-vs-web-electron-e-client-commerciali) · [Caratteristiche](#caratteristiche-principali) · [Architettura](#architettura-a-kernel-condiviso) · [Piattaforme e release](#piattaforme-e-release-precompilate) · [Compilazione](#compilazione-da-sorgente) · [Documentazione e strumenti](#documentazione-strumenti-e-licenza) · [Contribuire](#contribuire)

</div>

---

## Demo e anteprime multipiattaforma

https://github.com/user-attachments/assets/5efcf4a5-c460-4387-9d48-b630c8916b66

![Area di lavoro multipiattaforma di Cohavora con temi glass, AI Copilot e sottotitoli ASR in tempo reale](../assets/preview-workspace.jpg)
*Anteprima dell'area di lavoro multipiattaforma: tema glass scuro su Android, tema glass luce stellare su desktop Windows con AI Copilot e trascrizione vocale in tempo reale e schermata iniziale su HarmonyOS NEXT.*

![Vista galleria a oltre 100 flussi di Cohavora con telemetria in tempo reale su Android, Windows e HarmonyOS NEXT](../assets/preview-meeting-telemetry.jpg)
*Anteprima di riunione e telemetria multipiattaforma in tempo reale: Android, Windows (galleria da 103 partecipanti + Meeting Telemetry Live) e HarmonyOS NEXT.*

---

## Avvio rapido in 3 passaggi

1. **Scarica i pacchetti precompilati** da **[Releases](https://github.com/a980374208/Cohavora/releases)** (Windows x64 `.exe`, Ubuntu 22.04+ / 24.04 `.deb` e `.tar.xz`, Android arm64 `.apk`, HarmonyOS NEXT arm64 `.hap`, ciascuno accompagnato da `<artifact>-sha256sums.txt`), oppure [compila da sorgente](#compilazione-da-sorgente).
2. **Prepara LiveKit (self-hosted o cloud)**: facoltativamente distribuisci LiveKit + il backend applicativo con Docker Compose tramite [cohavora-server](https://github.com/a980374208/cohavora-server) ([`deployments/docker-compose.yml`](https://github.com/a980374208/cohavora-server/blob/main/deployments/docker-compose.yml)).
3. **Partecipa in 30 secondi**: avvia Cohavora → **Accesso ospite** → **Partecipa alla riunione** → espandi **Connessione LiveKit avanzata** → incolla il tuo URL `wss://...` e il JWT della stanza ([guida](../guides/BUILD.md#joining-your-first-meeting)); oppure accedi a `cohavora-server` per account aziendali, contatti della struttura organizzativa, riunioni pianificate (con password), chiamate push 1-a-1 ed E2EE obbligatoria a livello di stanza.

---

## Cohavora vs Web, Electron e client commerciali

| Dimensione | **Cohavora** | **Client Browser / Electron** (es. Jitsi Web / app wrapper) | **SaaS commerciali** (es. Zoom / Teams) |
| --- | --- | --- | --- |
| **Runtime e memoria** | **C++20 + Qt** nativo (senza Chromium) · ~87 MiB di memoria privata a riposo/stabilizzata su Win11 (~815 MiB e ~1.8% CPU in galleria da oltre 100 flussi) | Include o viene eseguito dentro un motore browser completo (in genere maggior consumo di RAM e CPU) | Client proprietario; l'uso delle risorse varia in base alla piattaforma |
| **Dimensione installer / binario** | Installer Inno Setup Windows x64 da ~21.5 MiB (`lzma2/ultra64`; file singolo statico `Cohavora.exe` da ~68 MiB) | Spesso voluminosi pacchetti Electron quando distribuiti come app desktop | Variabile |
| **Self-hosting e privacy** | **LiveKit e Cohavora Server self-hosted**, E2EE fail-closed (`FrameCryptor`), nessun cloud imposto dal fornitore | Dipende dal prodotto (Jitsi supporta il self-hosting) | Prevalentemente ospitati su cloud, legati al fornitore |
| **Assistente integrato e collaborazione** | Sottotitoli ASR in streaming, AI Copilot, lavagna condivisa, controllo remoto, registrazione WAV locale | Solitamente tramite plugin o bot esterni | Spesso componenti aggiuntivi a pagamento o piani enterprise |
| **Core condiviso multipiattaforma** | Unico core C++20 su **Windows / Linux / Android / HarmonyOS** (scheletri Apple riservati) | Condiviso tramite interfaccia Web | Codebase native/web separate |

> [!NOTE]
> **Limitazioni attuali note**
> - **Windows**: attualmente distribuisce installer community non firmati (`Cohavora-<version>-windows-x64-unsigned-Setup.exe`, compilati su GitHub Actions pubblico; verifica il rispettivo file `-sha256sums.txt` prima dell'esecuzione) in attesa dell'approvazione Authenticode da parte di **SignPath Foundation**; gli aggiornamenti automatici in-app applicano `WinVerifyTrust` e si attiveranno una volta abilitata la firma pubblica.
> - **Ubuntu 22.04+ / 24.04**: i pacchetti `.deb` / `.tar.xz` con interfaccia completa vengono compilati via CI con Qt 6.11.0 statico; restano in corso l'ottimizzazione per sessioni prolungate su Linux, l'iniezione di input remoto lato controllato (fail-closed), la mappatura tastiera lato controllore su XCB e il supporto Linux per `E2EE Required`.
> - **macOS e iOS**: attualmente contengono soltanto il kernel puro C++20 / doppia ABI C11 e gli scheletri host (`samples/ios_kernel_host/`); nessuna interfaccia client completa o adattamento ai dispositivi è ancora disponibile.

---

## Caratteristiche principali

- **🚀 Prestazioni native (zero Electron)**: C++20 + **Qt 6.11** statico su Windows e Ubuntu 22.04+/24.04 (temi glass dinamici a finestra intera QRhi/QSB, opacità pannello 40%–100%, renderer DX11 / OpenGL collegati staticamente, finestre senza bordi DWM su Windows, fallback opzionale a Qt 5.15 su Linux), **Jetpack Compose** su Android e **ArkTS / ArkUI** su HarmonyOS NEXT.
- **🧠 Core unico C++20 e doppia ABI C11 (v4 / v1)**: `cohavora_kernel_rtc` + `cohavora_business_core` gestiscono le sessioni WebRTC/LiveKit, il dispatch su `Session Strand`, la classificazione di riconnessione/disconnessione, E2EE, stato di lavagna/controllo remoto, autorità di moderazione, Copilot/ASR e verifica degli aggiornamenti — esposti tramite **doppie ABI C11** (`cohavora_kernel_c` v4 + `cohavora_business_c` v1), JNI e HarmonyOS NAPI senza alcuna duplicazione delle macchine a stati per piattaforma.
- **🎥 Media hardware-first, zero-copy ed effetti A/V basati su IA**: [build personalizzate con encoder hardware WebRTC](https://github.com/a980374208/webrtc_hardEncoder) (NVENC / Intel QSV / AMD AMF / codec nativi Android e HarmonyOS), pubblicazione video 4D unificata e governance del budget di codifica hardware concorrente, pipeline zero-copy D3D11 condivisa su Windows (WGC/MF, D3D11VA H.264/H.265/VP9/AV1 con fallback SVC), throttling multipiattaforma dei fotogrammi statici per la condivisione schermo (`Active → 3 fps → 1 fps`), riduzione del rumore **GTCRN** quantizzata INT8 ed effetti video GPU con circuit breaker contro i guasti (segmentazione del ritratto aggiornata, ritocco/rimodellamento MediaPipe V2, Virtual Background Privacy Shield fail-closed, anteprima dal vivo a schermo diviso su mobile).
- **🤖 Collaborazione IA-nativa e temi personalizzati**: sottotitoli mobili ASR in streaming e traduzione simultanea (OpenAI Realtime, DashScope, Volcengine SAUC, **Sherpa-ONNX** / **Vosk** offline opzionali), AI Copilot multimodale con invocazione di strumenti in riunione e suggerimenti di follow-up condivisi, verbali automatici delle riunioni, lavagna vettoriale multipagina, annotazione condivisa, controllo remoto, danmaku/sondaggi, registrazione locale WAV a 48 kHz in puro C++ e temi glass dinamici unificati con un [Web Theme Designer](../../web/theme_designer/README.md) offline.
- **🛡️ Sicurezza fail-closed e aggiornamenti verificati**: E2EE di stanza fail-closed predefinita (`FrameCryptor`), endpoint solo HTTPS per impostazione predefinita, cifratura degli archivi locali `COHARCH2` (`AES-256-GCM` + Keystore di sistema), autorità di moderazione multipiattaforma unificata, applicazione obbligatoria della firma per i plugin, hardening binario predefinito e manifesti di aggiornamento firmati Ed25519 nel core condiviso con watermark anti-rollback su tutte e 4 le piattaforme di rilascio.
- **🔌 LiveKit autonomo o suite aziendale completa**: collegati direttamente a qualsiasi stanza LiveKit in 30 secondi tramite modalità ospite, oppure abbina [cohavora-server](https://github.com/a980374208/cohavora-server) per account, contatti in struttura organizzativa, riunioni pianificate (con password di accesso), chiamate con risveglio push 1-a-1 (FCM / MiPush) ed E2EE obbligatoria.

<details>
<summary><strong>Approfondimento su architettura, media e sicurezza</strong></summary>

- **Contratti del kernel e dell'ABI**: viste hot `#pragma pack(push, 8)` Direct-Buffer zero-copy, eventi FlatBuffers `CHV4`, Protobuf `LITE_RUNTIME` + Arena, `yyjson`, `PFFFT`, `mimalloc` opzionale, gate di contratto statici (`verifyNoKotlinKernelFallbacks`, `verify_client_contracts.py`) e `ClassifyRoomDisconnect` condiviso.
- **UI desktop e pipeline multimediale**: finestre di dialogo `WindowModal` non bloccanti, impostazioni a istanza singola non modali, endonimi nativi delle lingue nei selettori linguistici, condivisione schermo con auto-esclusione su display ruotati in Windows, tracce audio di sistema indipendenti, semantica a doppio volto a 478 punti di MediaPipe V2, sfocatura senza aloni, pacchetti di modelli `mmap` on-demand firmati con Ed25519, indice spaziale STR R-Tree per la lavagna, arbitraggio di priorità dell'input locale per il controllo remoto e filtraggio dei tasti di sistema privilegiati di Windows, nonché formato `.cohatheme` / `cohatheme1:`.
- **Linee rosse di sicurezza**: selettore opt-in per il debug HTTP al login (disattivato per impostazione predefinita; rimosso forzatamente insieme agli override `LIVEKIT_UIA_*` in `Release`), cronologia delle riunioni cifrata opt-in (disattivata per impostazione predefinita), autorizzazione esplicita della sessione per gli strumenti Copilot di lettura account, verifica della firma dei plugin (Windows Authenticode / macOS Team ID / fail-closed su POSIX non macOS), protezioni per l'accesso automatico Android `InternalIntentAuth` e HarmonyOS da Want esterni, blocco dell'apertura diretta di allegati pericolosi, oscuramento dei segreti nei log a tempo di compilazione e in JSON e hardening binario predefinito (`CFG` / `CET` / `ASLR` / `NX` / `RELRO` / `FORTIFY_SOURCE`).
- **Verifica degli aggiornamenti**: firme Ed25519 dei manifesti `UpdateService` + watermark anti-rollback, Windows `WinVerifyTrust` + pinning dell'editore `"SignPath Foundation"`, verifica rigorosa pre-CD su Ubuntu 22.04 / 24.04 DEB, Android APK e HarmonyOS HAP.

</details>

---

## Architettura a kernel condiviso

Cohavora isola tutta la comunicazione in tempo reale e la logica applicativa delle riunioni in un **kernel puro C++20 indipendente dall'interfaccia utente** (`cohavora_kernel_rtc` + `cohavora_business_core`), esponendo **doppie ABI C11** stabili (`cohavora_kernel_c` v4 + `cohavora_business_c` v1, oltre a `cohavora_media_effect_c`) insieme ai bridge `cohavora_kernel_jni` e `cohavora_ohos_napi`. I client delle singole piattaforme si occupano unicamente del rendering nativo dell'interfaccia e dell'acquisizione/presentazione multimediale a livello di sistema operativo, senza duplicare protocolli o macchine a stati di sessione.

```mermaid
flowchart LR
    A["Callback di rete e WebRTC"] --> B["Session Strand (serializzato)"]
    B --> C["Kernel C++20 (cohavora_kernel_rtc + business_core)"]
    C --> D["C++ diretto / Snapshot immutabili"]
    D --> E["Client Qt Windows / Ubuntu"]
    C --> F["Doppia ABI C11 (v4 / v1) / JNI / NAPI"]
    F --> G["Android / HarmonyOS / Scheletri host"]
```

- **Compilazione standalone del solo SDK kernel**: passa `-DCOHAVORA_BUILD_KERNEL_ONLY=ON` (tramite i preset Dev & Release `kernel-*`) per compilare il kernel puro C++20 e le librerie con doppia ABI C11 senza Qt; questa modalità disabilita gli esempi CLI anche se richiesti.
- **Esempi CLI**: configura con `-DCOHAVORA_BUILD_KERNEL_ONLY=OFF -DCOHAVORA_BUILD_SAMPLES=ON`, poi compila `simple_room` / `simple_rpc` (e `cohavora_media_broadcaster` su Windows). Il preset di configurazione `windows-x64` abilita gli esempi per impostazione predefinita, mentre il suo preset di compilazione ha come target solo `cohavora_app`.
- **Punti di ingresso principali**: [ABI Kernel C11 v4](../../src/kernel_c/cohavora_kernel_c.h) · [ABI Business C11 v1](../../src/business_c/cohavora_business_c.h) · [ABI C Effetti Media](../../src/kernel_c/cohavora_media_effect_c.h) · [Coordinatore riunione](../../src/core/meeting_coordinator.cpp) · [Bridge JNI](../../src/kernel_jni/) · [Bridge NAPI HarmonyOS](../../src/kernel_ohos_napi/) · [Preset di compilazione Kernel](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios)

---

## Piattaforme e release precompilate

| Piattaforma | Stato | Binding kernel e stack UI | Capacità multimediali e native | Guida alla compilazione |
| --- | --- | --- | --- | --- |
| **Windows x64** | **Adattato (Desktop completo)** | C++20 diretto + Qt 6.11.0 statico (temi glass QRhi/QSB, senza bordi DWM, MVD) | Renderer integrati DX11 / OpenGL, decodifica zero-copy D3D11VA (H.264/H.265/VP9/AV1), NVENC/QSV/AMF, condivisione schermo zero-copy WGC/D3D11 (throttling fotogrammi statici), audio di sistema, controllo remoto, effetti ONNX Runtime e GTCRN | [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) |
| **Ubuntu 22.04+ / 24.04 x64** | **Adattato (Desktop completo)** | C++20 diretto + Qt 6.11.0 statico (precompilato predefinito, Wayland + XCB; Qt 5.15.18 legacy opzionale) (`ubuntu-x64` / `ubuntu-meeting`) | Fotocamera V4L2, Wayland PipeWire ScreenCast + fallback di acquisizione X11 nativa (`XShm`/`XComposite`/`XRandR`, throttling fotogrammi statici), monitor audio di sistema PulseAudio, archivio credenziali Secret Service, VAAPI/NVENC/QSV opzionale | [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) |
| **Android (`arm64-v8a`)** | **Adattato (Mobile completo)** | `libcohavora_kernel_jni.so` (JNI → doppia ABI C11 v4/v1) + Jetpack Compose (API 24–35, allineamento a pagine da 16 KB) + opzionale `:plugin-ai-litert` / `:plugin-ai-qnn` / `:plugin-asr` | Audio AAudio a bassa latenza, H.264 nativo e condivisione schermo zero-copy su Surface, PiP, condivisione audio di sistema, risveglio FCM/MiPush, tema glass a finestra intera, MediaPipe V2 ed effetti dal vivo a schermo diviso, lavagna e AI Copilot | [Android](../guides/BUILD.md#android-client--jni-kernel-build) |
| **HarmonyOS NEXT** | **Adattato (Multi-modulo)** | `libcohavora_ohos_napi.so` (NAPI → doppia ABI C11 v4/v1) + ArkTS / ArkUI (`API 20 / 6.0.0(20)`, preset release STL statico) | Pipeline zero-copy `OHAudio`, `AVCodec`, `OH_NativeBuffer` / `native_vsync` (`arm64-v8a` / `x86_64`), PiP (`typeNode XComponent`), MindSpore Lite ed effetti dal vivo a schermo diviso, tema glass a finestra intera, annotazione/lavagna, updater HAP vincolato | [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build) |
| **macOS / iOS (`arm64`)** | **Solo scheletro (non ancora adattato)** | Preset puri kernel (Dev & Release) + doppia ABI C11 (`CohavoraKernelC` / `CohavoraBusinessC`) e scheletro host ObjC++ (`samples/ios_kernel_host/`) | Modulemap Swift, stub contrattuali VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent`, hook Metal e CoreML+Vision — **nessuna interfaccia client completa né adattamento ai dispositivi ancora disponibile** | [Note sullo scheletro](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) |

### Artefatti precompilati di release e checksum

| Piattaforma | Asset di release | Verifica e note | Workflow |
| --- | --- | --- | --- |
| **Windows x64** | `Cohavora-<version>-windows-x64-Setup.exe` (SignPath a due passaggi) oppure `Cohavora-<version>-windows-x64-unsigned-Setup.exe` | `*-sha256sums.txt` per singolo artefatto; ZIP portabile disponibile localmente tramite `cpack` | [`windows-release-signpath.yml`](../../.github/workflows/windows-release-signpath.yml) |
| **Ubuntu 22.04+ / 24.04 amd64** | `Cohavora-<version>-Ubuntu22.04-amd64.deb` e `.tar.xz` con strip dei simboli | Compilato su base `ubuntu:22.04` (`GLIBC <= 2.35` / `GLIBCXX <= 3.4.30`), simboli di debug separati `.ddeb`, archivio VAAPI LGPL opzionale + `*-sha256sums.txt` | [`linux-release.yml`](../../.github/workflows/linux-release.yml) |
| **Android `arm64-v8a`** | `Cohavora-<version>-android-arm64-release.apk` / `directRelease.apk` firmati | `*-sha256sums.txt`; file `.aab` per Google Play conservato negli artefatti del workflow Actions | [`android-release.yml`](../../.github/workflows/android-release.yml) |
| **HarmonyOS NEXT `arm64-v8a`** | `Cohavora-<version>-ohos-arm64-release.hap` firmato (`com.cohavora.app`) | `*-sha256sums.txt`; file `.app` firmato per AppGallery conservato negli artefatti del workflow Actions | [`harmony-release.yml`](../../.github/workflows/harmony-release.yml) |

---

## Compilazione da sorgente

- **Guida completa alla compilazione**: [docs/guides/BUILD.md](../guides/BUILD.md) — richiede **CMake >= 3.28**; utilizza [CMakePresets.json](../../CMakePresets.json) (inclusi i preset MSVC PGO per Windows `windows-x64-pgo-gen` / `windows-x64-pgo-use` e i preset multipiattaforma Dev & Release `kernel-*`) oppure gli script ausiliari ([build/configure.bat](../../build/configure.bat) / [build/configure.sh](../../build/configure.sh)) che scaricano archivi verificati con SHA-256 di WebRTC / Qt 6.11.0 statico / `h265-runtime` opzionale da **[cohavora-archive Releases](https://github.com/a980374208/cohavora-archive/releases)**.
- **Scorciatoie per piattaforma**: [Kernel condiviso](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) · [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) · [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) · [Android](../guides/BUILD.md#android-client--jni-kernel-build) · [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build)
- **Configurazione Windows assistita da IA**: copia [build/prompts/windows-build-assistant.txt](../../build/prompts/windows-build-assistant.txt) in un agente di coding con accesso al terminale per ispezionare VS / CMake / vcpkg ed eseguire automaticamente la compilazione passo dopo passo.

---

## Documentazione, strumenti e licenza

- **[Packaging e manifesti di aggiornamento firmati](../guides/PACKAGING.md)** — protezioni Draft-Release su GitHub Actions per 4 piattaforme, modalità SignPath a due passaggi e community non firmata, pacchettizzazione DEB / `.tar.xz` / APK / AAB / HAP e manifesti di aggiornamento firmati con Ed25519.
- **[Politica di firma del codice](../CODE_SIGNING_POLICY.md)** — firma del codice gratuita fornita da [SignPath.io](https://signpath.io/), certificato rilasciato da [SignPath Foundation](https://signpath.org/).
- **[Web Theme Designer](../../web/theme_designer/README.md)** — studio autonomo offline WebGL 1/2 per temi dinamici e strumento di pacchettizzazione `.cohatheme` / `cohatheme1:` (validazione Emscripten WASM opzionale).
- **[Perf Score Dashboard](../../web/perf_score_dashboard/README.md)** — dashboard delle prestazioni standalone a zero dipendenze su loopback con doppio ancoraggio PassMark per i client desktop Cohavora (controlla probe prestazionali whitebox disattivate per impostazione predefinita, attribuzione CPU su 8 ruoli, replay offline e confronto A/B).
- **[Dipendenze open source e avvisi di terze parti](../THIRD_PARTY_NOTICES.md)** — elenco completo dei componenti di terze parti e note sulla conformità per la distribuzione binaria.
- **[Licenza](../../LICENSE)** — il codice sorgente proprio di Cohavora è distribuito sotto **Licenza Apache 2.0**.

---

## Contribuire

Hai trovato un'imperfezione, un bug di compatibilità su una piattaforma o un miglioramento utile? Sentiti libero di [aprire una PR](https://github.com/a980374208/Cohavora/pulls) o [segnalare una Issue](https://github.com/a980374208/Cohavora/issues)!

- **Piccole correzioni e rifiniture UX**: esegui un fork e apri direttamente una PR (cerca di mantenere una modifica mirata per ogni PR); anche le PR testate e assistite da IA sono benvenute.
- **Funzionalità più ampie o modifiche multipiattaforma / ABI**: apri prima una Issue per allinearti sulla direzione ed evitare rilavorazioni (soprattutto quando si toccano le doppie ABI C11 o i contratti del kernel condiviso).
- **Prima del merge**: supera la compilazione e i test pertinenti per la tua piattaforma di destinazione (ad es. `ctest --preset windows-x64`, `ctest --preset ubuntu-x64`, `verifyNoKotlinKernelFallbacks` su Android e `python build/checks/verify_client_contracts.py` per i controlli sui contratti multipiattaforma ABI / i18n / sincronizzazione versioni / OHOS / Android); non è necessario incrementare manualmente la versione e l'attribuzione all'autore originale viene preservata al momento del merge.
- **Linee guida dettagliate e confini del progetto** (core come unica fonte di verità, linee rosse E2EE/sicurezza, regole MVD UI e ABI) sono documentati in [CONTRIBUTING.md](../CONTRIBUTING.md).

---

## Cronologia delle stelle

<a href="https://www.star-history.com/#a980374208/Cohavora&Date">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date&theme=dark" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
   <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
 </picture>
</a>
