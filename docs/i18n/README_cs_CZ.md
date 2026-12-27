<div align="center">

# Cohavora

**Nativní multiplatformní klient pro videokonference a jádro pro komunikaci v reálném čase v C++20 a WebRTC**

Vytvořeno pro vlastní servery **LiveKit** a **[cohavora-server](https://github.com/a980374208/cohavora-server)** — bez zátěže Electronu, s jednotným čistým jádrem v C++20, koncovou hardwarovou akcelerací, výchozím E2EE v režimu fail-closed a vestavěným AI asistentem pro spolupráci.

[English](../../README.md) · [简体中文](../README_zh_CN.md) · [繁體中文](README_zh_TW.md) · [日本語](README_ja_JP.md) · [Deutsch](README_de_DE.md) · [Español](README_es_ES.md) · [Français](README_fr_FR.md) · [Italiano](README_it_IT.md) · [한국어](README_ko_KR.md)<br/>
[Português (Brasil)](README_pt_BR.md) · [Русский](README_ru_RU.md) · [Türkçe](README_tr_TR.md) · [Polski](README_pl_PL.md) · [Čeština](README_cs_CZ.md) · [العربية](README_ar_SA.md) · [Tiếng Việt](README_vi_VN.md) · [Bahasa Indonesia](README_id_ID.md)

[![Releases](https://img.shields.io/github/v/release/a980374208/Cohavora?include_prereleases&label=Release&color=0969da)](https://github.com/a980374208/Cohavora/releases)
[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](../../LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![Platforms](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#platformy-a-předkompilovaná-vydání)

[Rychlý start](#rychlý-start-ve-3-krocích) · [Srovnání](#cohavora-vs-web-electron-a-komerční-klienti) · [Přednosti](#hlavní-přednosti) · [Architektura](#architektura-sdíleného-jádra) · [Platformy a vydání](#platformy-a-předkompilovaná-vydání) · [Sestavení](#sestavení-ze-zdrojových-kódů) · [Dokumentace a nástroje](#dokumentace-nástroje-a-licence) · [Jak přispět](#jak-přispět)

</div>

---

## Ukázka a multiplatformní náhledy

https://github.com/user-attachments/assets/5efcf4a5-c460-4387-9d48-b630c8916b66

![Multiplatformní pracovní prostor Cohavora se skleněnými motivy, AI Copilotem a živými titulky ASR](../assets/preview-workspace.jpg)
*Náhled multiplatformního pracovního prostoru: tmavý skleněný motiv pro Android, desktopový motiv hvězdného světla ve Windows s AI Copilotem a živým přepisem řeči a domovská obrazovka HarmonyOS NEXT.*

![Galerijní zobrazení 100+ streamů v Cohavora s živou telemetrií napříč Androidem, Windows a HarmonyOS NEXT](../assets/preview-meeting-telemetry.jpg)
*Náhled živé multiplatformní schůzky a telemetrie: Android, Windows (galerie se 103 účastníky + Meeting Telemetry Live) a HarmonyOS NEXT.*

---

## Rychlý start ve 3 krocích

1. **Stáhněte si předkompilované balíčky** ze stránky **[Releases](https://github.com/a980374208/Cohavora/releases)** (Windows x64 `.exe`, Ubuntu 22.04+ / 24.04 `.deb` a `.tar.xz`, Android arm64 `.apk`, HarmonyOS NEXT arm64 `.hap`, každý doplněný o `<artifact>-sha256sums.txt`), nebo proveďte [sestavení ze zdrojových kódů](#sestavení-ze-zdrojových-kódů).
2. **Připravte LiveKit (vlastní hosting nebo cloud)**: volitelně nasaďte LiveKit + firemní backend pomocí Docker Compose přes [cohavora-server](https://github.com/a980374208/cohavora-server) ([`deployments/docker-compose.yml`](https://github.com/a980374208/cohavora-server/blob/main/deployments/docker-compose.yml)).
3. **Připojte se za 30 sekund**: Spusťte Cohavora → **Přístup pro hosty** → **Připojit se ke schůzce** → rozbalte **Pokročilé připojení LiveKit** → vložte svou URL `wss://...` a JWT místnosti ([průvodce](../guides/BUILD.md#joining-your-first-meeting)); případně se přihlaste k `cohavora-server` pro firemní účty, kontakty v organizační struktuře, plánované schůzky (s heslem), push hovory 1 na 1 a vynucené E2EE místnosti.

---

## Cohavora vs. web, Electron a komerční klienti

| Aspekt | **Cohavora** | **Prohlížečoví / Electron klienti** (např. Jitsi Web / obalené aplikace) | **Komerční SaaS** (např. Zoom / Teams) |
| --- | --- | --- | --- |
| **Běhové prostředí a paměť** | Nativní **C++20 + Qt** (bez Chromium) · ~87 MiB privátní paměti v klidu / ustáleném stavu na Win11 (~815 MiB a ~1.8% CPU v galerii se 100+ streamy) | Přibaluje celý engine prohlížeče nebo v něm běží (obvykle vyšší režie RAM a CPU) | Proprietární klient; využití prostředků se liší podle platformy |
| **Velikost instalátoru / binárky** | ~21.5 MiB instalátor Inno Setup pro Windows x64 (`lzma2/ultra64`; ~68 MiB samostatný statický soubor `Cohavora.exe`) | Při distribuci jako desktopové aplikace často velké balíky Electronu | Různá |
| **Vlastní hosting a soukromí** | **Vlastní hosting LiveKit a Cohavora Server**, E2EE v režimu fail-closed (`FrameCryptor`), bez vynuceného cloudu dodavatele | Závisí na produktu (Jitsi podporuje vlastní hosting) | Většinou hostováno v cloudu, závislost na dodavateli |
| **Vestavěný asistent a spolupráce** | Streamované titulky ASR, AI Copilot, tabule, vzdálené ovládání, lokální nahrávání WAV | Obvykle pluginy nebo externí boti | Často placené doplňky / firemní tarify |
| **Sdílené multiplatformní jádro** | Jediné jádro v C++20 napříč **Windows / Linux / Android / HarmonyOS** (kostry pro Apple rezervovány) | Sdíleno přes webové UI | Oddělené nativní/webové kódové základy |

> [!NOTE]
> **Aktuálně známá omezení**
> - **Windows**: Aktuálně se distribuují nepodepsané komunitní instalátory (`Cohavora-<version>-windows-x64-unsigned-Setup.exe`, sestavené na veřejných GitHub Actions; před spuštěním ověřte příslušný soubor `-sha256sums.txt`), zatímco se čeká na schválení Authenticode od **SignPath Foundation**; automatické aktualizace v aplikaci vynucují `WinVerifyTrust` a aktivují se po zapnutí veřejného podepisování.
> - **Ubuntu 22.04+ / 24.04**: Balíčky `.deb` / `.tar.xz` s plným UI se sestavují v CI se statickým Qt 6.11.0; ladění dlouhodobé stability na Linuxu, vkládání vzdálených vstupů na ovládané straně (fail-closed) a mapování klávesnice ovladače XCB a také linuxový režim `E2EE Required` jsou stále rozpracovány.
> - **macOS a iOS**: Aktuálně obsahují pouze čisté jádro v C++20 / duální ABI C11 a kostry hostitele (`samples/ios_kernel_host/`); plné klientské UI ani adaptace zařízení zatím nejsou k dispozici.

---

## Hlavní přednosti

- **🚀 Nativní výkon (nulový Electron)**: C++20 + statické **Qt 6.11** na Windows a Ubuntu 22.04+/24.04 (celookenní dynamické skleněné motivy QRhi/QSB, průhlednost panelů 40%–100%, staticky linkované renderery DX11 / OpenGL, bezrámečková okna DWM na Windows, volitelný fallback na Qt 5.15 na Linuxu), **Jetpack Compose** na Androidu a **ArkTS / ArkUI** na HarmonyOS NEXT.
- **🧠 Jediné jádro v C++20 a duální ABI C11 (v4 / v1)**: `cohavora_kernel_rtc` + `cohavora_business_core` zajišťují relace WebRTC/LiveKit, odbavování přes `Session Strand`, klasifikaci opětovného připojení a odpojení, E2EE, stav tabule a vzdáleného ovládání, oprávnění moderování, Copilot/ASR a ověřování aktualizací — vystavené přes **duální ABI C11** (`cohavora_kernel_c` v4 + `cohavora_business_c` v1), JNI a HarmonyOS NAPI bez jakékoli duplikace stavových automatů na platformách.
- **🎥 Hardwarově prioritní média, Zero-Copy a AI A/V efekty**: Vlastní [sestavení hardwarových kodérů WebRTC](https://github.com/a980374208/webrtc_hardEncoder) (NVENC / Intel QSV / AMD AMF / nativní kodeky Android a HarmonyOS), jednotné 4D publikování videa a řízení rozpočtu souběžného hardwarového kódování, sdílená pipeline D3D11 zero-copy na Windows (WGC/MF, D3D11VA H.264/H.265/VP9/AV1 se záložním SVC), multiplatformní omezování frekvence statických snímků při sdílení obrazovky (`Active → 3 fps → 1 fps`), kvantované odšumování INT8 **GTCRN** a GPU videoefekty s jističem chyb (vylepšená segmentace portrétu, zkrášlení/úprava tvaru MediaPipe V2, štít soukromí virtuálního pozadí v režimu fail-closed, živý náhled na rozdělené obrazovce na mobilech).
- **🤖 AI-nativní spolupráce a vlastní motivy**: Streamované plovoucí titulky ASR a živý překlad (OpenAI Realtime, DashScope, Volcengine SAUC, volitelně offline **Sherpa-ONNX** / **Vosk**), multimodální AI Copilot s voláním nástrojů během schůzky a sdílenými návrhy navazujících kroků, automatické zápisy ze schůzek, vícestránková vektorová tabule, sdílené anotace, vzdálené ovládání, danmaku/ankety, lokální nahrávání 48 kHz WAV v čistém C++ a sjednocené dynamické skleněné motivy s offline nástrojem [Web Theme Designer](../../web/theme_designer/README.md).
- **🛡️ Zabezpečení Fail-Closed a ověřené aktualizace**: Výchozí E2EE místnosti v režimu fail-closed (`FrameCryptor`), ve výchozím nastavení pouze koncové body HTTPS, šifrování lokálních archivů `COHARCH2` (`AES-256-GCM` + úložiště klíčů OS), sjednocená multiplatformní autorita moderování, vynucování podepsaných pluginů, výchozí binární hardening a manifesty aktualizací podepsané Ed25519 ze sdíleného jádra s ochrannými vodoznaky proti rollbacku napříč všemi 4 vydávanými platformami.
- **🔌 Samostatný LiveKit nebo kompletní firemní sada**: Připojte se přímo k libovolné místnosti LiveKit za 30 sekund v režimu hosta, nebo spárujte s [cohavora-server](https://github.com/a980374208/cohavora-server) pro účty, kontakty v organizační struktuře, plánované schůzky (s hesly schůzek), push-wake hovory 1 na 1 (FCM / MiPush) a vynucené E2EE.

<details>
<summary><strong>Podrobný pohled na architekturu, média a zabezpečení</strong></summary>

- **Kontrakty jádra a ABI**: `#pragma pack(push, 8)` zero-copy horká zobrazení Direct-Buffer, události FlatBuffers `CHV4`, Protobuf `LITE_RUNTIME` + Arena, `yyjson`, `PFFFT`, volitelně `mimalloc`, statické brány kontraktů (`verifyNoKotlinKernelFallbacks`, `verify_client_contracts.py`) a sdílené `ClassifyRoomDisconnect`.
- **Desktopové UI a mediální pipeline**: Neblokující dialogy `WindowModal`, nemodální nastavení v jediné instanci, nativní endonyma jazyků v přepínačích jazyka, sdílení obrazovky s vyloučením sebe sama i na otočených displejích ve Windows, nezávislé stopy systémového zvuku, sémantika dvou tváří se 478 body MediaPipe V2, rozostření bez halo efektu, balíčky modelů `mmap` na vyžádání podepsané Ed25519, prostorový index tabule STR R-Tree, arbitráž priority lokálního vstupu při vzdáleném ovládání a filtrování privilegovaných systémových kláves Windows a formát `.cohatheme` / `cohatheme1:`.
- **Bezpečnostní červené linie**: Volitelný přepínač ladění HTTP při přihlášení (ve výchozím stavu vypnuto; v `Release` povinně odstraněno spolu s přepisy `LIVEKIT_UIA_*`), volitelná šifrovaná historie schůzek (ve výchozím stavu vypnuto), explicitní autorizace relace pro nástroje Copilota čtoucí účet, kontrola podpisů pluginů (Windows Authenticode / macOS Team ID / fail-closed na POSIX mimo macOS), ochrana Android `InternalIntentAuth` a HarmonyOS proti automatickému připojení přes externí Want, blokování přímého otevírání nebezpečných příloh, maskování tajných údajů v logu při kompilaci i v JSON a výchozí binární hardening (`CFG` / `CET` / `ASLR` / `NX` / `RELRO` / `FORTIFY_SOURCE`).
- **Ověřování aktualizací**: Podpisy manifestů Ed25519 v `UpdateService` + ochranné vodoznaky proti rollbacku, Windows `WinVerifyTrust` + připnutí vydavatele `"SignPath Foundation"`, přísné ověřování DEB pro Ubuntu 22.04 / 24.04, Android APK a před-CD HAP pro HarmonyOS.

</details>

---

## Architektura sdíleného jádra

Cohavora izoluje veškerou komunikaci v reálném čase a obchodní logiku schůzek do **čistého C++20 jádra nezávislého na UI** (`cohavora_kernel_rtc` + `cohavora_business_core`), které vystavuje stabilní **duální ABI C11** (`cohavora_kernel_c` v4 + `cohavora_business_c` v1 a navíc `cohavora_media_effect_c`) spolu s můstky `cohavora_kernel_jni` a `cohavora_ohos_napi`. Platformní klienti se starají pouze o nativní vykreslování UI a zachytávání/prezentaci médií na úrovni OS bez duplikování protokolových nebo stavových automatů relace.

```mermaid
flowchart LR
    A["Síťová a WebRTC zpětná volání"] --> B["Session Strand (serializováno)"]
    B --> C["Jádro C++20 (cohavora_kernel_rtc + business_core)"]
    C --> D["Přímé C++ / neměnné snímky"]
    D --> E["Qt klienti pro Windows / Ubuntu"]
    C --> F["Duální ABI C11 (v4 / v1) / JNI / NAPI"]
    F --> G["Android / HarmonyOS / kostry hostitele"]
```

- **Samostatné sestavení SDK čistého jádra**: Předejte `-DCOHAVORA_BUILD_KERNEL_ONLY=ON` (prostřednictvím předvoleb Dev a Release `kernel-*`) pro sestavení čistého jádra C++20 a knihoven duálního ABI C11 bez Qt; tento režim zakáže ukázky CLI, i když jsou požadovány.
- **Ukázky CLI**: Konfigurujte pomocí `-DCOHAVORA_BUILD_KERNEL_ONLY=OFF -DCOHAVORA_BUILD_SAMPLES=ON` a poté sestavte `simple_room` / `simple_rpc` (a `cohavora_media_broadcaster` na Windows). Konfigurační předvolba `windows-x64` ukázky ve výchozím nastavení povoluje, zatímco její předvolba sestavení cílí pouze na `cohavora_app`.
- **Klíčové vstupní body**: [C11 Kernel ABI v4](../../src/kernel_c/cohavora_kernel_c.h) · [C11 Business ABI v1](../../src/business_c/cohavora_business_c.h) · [Media Effects C ABI](../../src/kernel_c/cohavora_media_effect_c.h) · [Koordinátor schůzek](../../src/core/meeting_coordinator.cpp) · [Můstek JNI](../../src/kernel_jni/) · [Můstek HarmonyOS NAPI](../../src/kernel_ohos_napi/) · [Předvolby sestavení jádra](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios)

---

## Platformy a předkompilovaná vydání

| Platforma | Stav | Vazba na jádro a UI stack | Média a nativní schopnosti | Průvodce sestavením |
| --- | --- | --- | --- | --- |
| **Windows x64** | **Adaptováno (plný desktop)** | Přímé C++20 + statické Qt 6.11.0 (skleněné motivy QRhi/QSB, bezrámečkové DWM, MVD) | Vestavěné renderery DX11 / OpenGL, dekódování zero-copy D3D11VA (H.264/H.265/VP9/AV1), NVENC/QSV/AMF, sdílení obrazovky zero-copy WGC/D3D11 (omezování statických snímků), systémový zvuk, vzdálené ovládání, efekty ONNX Runtime a GTCRN | [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) |
| **Ubuntu 22.04+ / 24.04 x64** | **Adaptováno (plný desktop)** | Přímé C++20 + statické Qt 6.11.0 (výchozí předkompilované, Wayland + XCB; volitelně starší Qt 5.15.18) (`ubuntu-x64` / `ubuntu-meeting`) | Kamera V4L2, Wayland PipeWire ScreenCast + záložní nativní snímání X11 (`XShm`/`XComposite`/`XRandR`, omezování statických snímků), monitor systémového zvuku PulseAudio, úložiště přihlašovacích údajů Secret Service, volitelně VAAPI/NVENC/QSV | [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) |
| **Android (`arm64-v8a`)** | **Adaptováno (plný mobil)** | `libcohavora_kernel_jni.so` (JNI → duální ABI C11 v4/v1) + Jetpack Compose (API 24–35, zarovnání stránek 16 KB) + volitelně `:plugin-ai-litert` / `:plugin-ai-qnn` / `:plugin-asr` | Nízkolatenční zvuk AAudio, nativní H.264 a sdílení obrazovky zero-copy přes Surface, PiP, sdílení systémového zvuku, probuzení přes FCM/MiPush, celookenní skleněný motiv, MediaPipe V2 a živé efekty na rozdělené obrazovce, tabule a AI Copilot | [Android](../guides/BUILD.md#android-client--jni-kernel-build) |
| **HarmonyOS NEXT** | **Adaptováno (vícemodulové)** | `libcohavora_ohos_napi.so` (NAPI → duální ABI C11 v4/v1) + ArkTS / ArkUI (`API 20 / 6.0.0(20)`, předvolba vydání se statickým STL) | Pipeline zero-copy `OHAudio`, `AVCodec`, `OH_NativeBuffer` / `native_vsync` (`arm64-v8a` / `x86_64`), PiP (`typeNode XComponent`), MindSpore Lite a živé efekty na rozdělené obrazovce, celookenní skleněný motiv, anotace/tabule, ohraničený aktualizátor HAP | [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build) |
| **macOS / iOS (`arm64`)** | **Pouze kostra (zatím neadaptováno)** | Předvolby čistého jádra (Dev a Release) + duální ABI C11 (`CohavoraKernelC` / `CohavoraBusinessC`) a ObjC++ kostra hostitele (`samples/ios_kernel_host/`) | Modulové mapy Swift, zástupné kontrakty VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent`, háčky Metal a CoreML+Vision — **plné klientské UI ani adaptace zařízení zatím neexistují** | [Poznámky ke kostře](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) |

### Předkompilované artefakty vydání a kontrolní součty

| Platforma | Soubory vydání | Ověření a poznámky | Workflow |
| --- | --- | --- | --- |
| **Windows x64** | `Cohavora-<version>-windows-x64-Setup.exe` (dvoufázový SignPath) nebo `Cohavora-<version>-windows-x64-unsigned-Setup.exe` | Samostatné `*-sha256sums.txt` pro každý artefakt; přenosný ZIP dostupný lokálně přes `cpack` | [`windows-release-signpath.yml`](../../.github/workflows/windows-release-signpath.yml) |
| **Ubuntu 22.04+ / 24.04 amd64** | `Cohavora-<version>-Ubuntu22.04-amd64.deb` a ořezaný `.tar.xz` | Sestaveno v základně `ubuntu:22.04` (`GLIBC <= 2.35` / `GLIBCXX <= 3.4.30`), oddělené ladicí symboly `.ddeb`, volitelný LGPL archiv VAAPI + `*-sha256sums.txt` | [`linux-release.yml`](../../.github/workflows/linux-release.yml) |
| **Android `arm64-v8a`** | Podepsaný `Cohavora-<version>-android-arm64-release.apk` / `directRelease.apk` | `*-sha256sums.txt`; balíček `.aab` pro Google Play uchován v artefaktech workflow Actions | [`android-release.yml`](../../.github/workflows/android-release.yml) |
| **HarmonyOS NEXT `arm64-v8a`** | Podepsaný `Cohavora-<version>-ohos-arm64-release.hap` (`com.cohavora.app`) | `*-sha256sums.txt`; podepsaný `.app` pro AppGallery uchován v artefaktech workflow Actions | [`harmony-release.yml`](../../.github/workflows/harmony-release.yml) |

---

## Sestavení ze zdrojových kódů

- **Úplný průvodce sestavením**: [docs/guides/BUILD.md](../guides/BUILD.md) — vyžaduje **CMake >= 3.28**; používá [CMakePresets.json](../../CMakePresets.json) (včetně předvoleb Windows MSVC PGO `windows-x64-pgo-gen` / `windows-x64-pgo-use` a multiplatformních předvoleb Dev a Release `kernel-*`) nebo pomocné skripty ([build/configure.bat](../../build/configure.bat) / [build/configure.sh](../../build/configure.sh)), které stahují archivy WebRTC / statického Qt 6.11.0 / volitelného `h265-runtime` ověřené pomocí SHA-256 z **[cohavora-archive Releases](https://github.com/a980374208/cohavora-archive/releases)**.
- **Zkratky pro platformy**: [Sdílené jádro](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) · [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) · [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) · [Android](../guides/BUILD.md#android-client--jni-kernel-build) · [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build)
- **Nastavení ve Windows s asistencí AI**: Zkopírujte [build/prompts/windows-build-assistant.txt](../../build/prompts/windows-build-assistant.txt) programátorskému agentovi s přístupem k terminálu, aby automaticky zkontroloval VS / CMake / vcpkg a provedl vás sestavením.

---

## Dokumentace, nástroje a licence

- **[Balíčkování a podepsané manifesty aktualizací](../guides/PACKAGING.md)** — ochranné mechanismy Draft-Release pro 4 platformy v GitHub Actions, dvoufázové režimy SignPath a nepodepsané komunitní režimy, balíčkování DEB / `.tar.xz` / APK / AAB / HAP a manifesty aktualizací podepsané pomocí Ed25519.
- **[Zásady podepisování kódu](../CODE_SIGNING_POLICY.md)** — bezplatné podepisování kódu zajišťuje [SignPath.io](https://signpath.io/), certifikát poskytuje [SignPath Foundation](https://signpath.org/).
- **[Web Theme Designer](../../web/theme_designer/README.md)** — samostatné offline studio dynamických motivů ve WebGL 1/2 a nástroj pro balíčkování `.cohatheme` / `cohatheme1:` (volitelné ověření přes Emscripten WASM).
- **[Perf Score Dashboard](../../web/perf_score_dashboard/README.md)** — samostatný výkonnostní panel PassMark s duální kotvou na loopbacku a nulovými závislostmi pro desktopové klienty Cohavora (ovládá ve výchozím nastavení vypnuté whitebox výkonnostní sondy, přiřazení CPU k 8 rolím, offline přehrávání a A/B porovnání).
- **[Open-source závislosti a oznámení třetích stran](../THIRD_PARTY_NOTICES.md)** — úplný seznam komponent třetích stran a poznámky k souladu při distribuci binárních souborů.
- **[Licence](../../LICENSE)** — vlastní zdrojový kód Cohavora je licencován pod **Apache License 2.0**.

---

## Jak přispět

Našli jste hrubou hranu, chybu kompatibility na některé platformě nebo užitečné vylepšení? Neváhejte [otevřít PR](https://github.com/a980374208/Cohavora/pulls) nebo [založit Issue](https://github.com/a980374208/Cohavora/issues)!

- **Menší opravy a doladění UX**: Vytvořte fork a otevřete PR přímo (snažte se o jednu cílenou změnu na jeden PR); otestované PR vytvořené s asistencí AI jsou stejně vítány.
- **Větší funkce nebo změny napříč platformami / ABI**: Nejprve prosím založte Issue, abychom sladili směr a předešli zbytečnému přepracování (zvláště pokud zasahujete do duálních ABI C11 nebo kontraktů sdíleného jádra).
- **Před sloučením**: Projděte příslušným sestavením a testy pro vaši cílovou platformu (např. `ctest --preset windows-x64`, `ctest --preset ubuntu-x64`, Android `verifyNoKotlinKernelFallbacks` a `python build/checks/verify_client_contracts.py` pro kontrolu multiplatformních kontraktů ABI / i18n / synchronizace verzí / OHOS / Android); ruční navyšování verze není nutné a při sloučení je zachováno autorství původního autora.
- **Podrobné pokyny a hranice projektu** (jádro jako jediný zdroj pravdy, červené linie E2EE/zabezpečení, pravidla MVD UI a ABI) jsou zdokumentovány v [CONTRIBUTING.md](../CONTRIBUTING.md).

---

## Historie hvězdiček

<a href="https://www.star-history.com/#a980374208/Cohavora&Date">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date&theme=dark" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
   <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
 </picture>
</a>
