<div align="center">

# Cohavora

**Natywny wieloplatformowy klient wideokonferencyjny C++20 i WebRTC oraz jądro komunikacji w czasie rzeczywistym**

Stworzony z myślą o samodzielnie hostowanym **LiveKit** oraz **[cohavora-server](https://github.com/a980374208/cohavora-server)** — zero narzutu Electrona, zunifikowany rdzeń w czystym C++20, kompleksowa akceleracja sprzętowa, domyślne szyfrowanie E2EE typu fail-closed oraz wbudowany asystent AI do współpracy.

[English](../../README.md) · [简体中文](../README_zh_CN.md) · [繁體中文](README_zh_TW.md) · [日本語](README_ja_JP.md) · [Deutsch](README_de_DE.md) · [Español](README_es_ES.md) · [Français](README_fr_FR.md) · [Italiano](README_it_IT.md) · [한국어](README_ko_KR.md)<br/>
[Português (Brasil)](README_pt_BR.md) · [Русский](README_ru_RU.md) · [Türkçe](README_tr_TR.md) · [Polski](README_pl_PL.md) · [Čeština](README_cs_CZ.md) · [العربية](README_ar_SA.md) · [Tiếng Việt](README_vi_VN.md) · [Bahasa Indonesia](README_id_ID.md)

[![Releases](https://img.shields.io/github/v/release/a980374208/Cohavora?include_prereleases&label=Release&color=0969da)](https://github.com/a980374208/Cohavora/releases)
[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](../../LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![Platforms](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#platformy-i-gotowe-wydania)

[Szybki start](#szybki-start-w-3-krokach) · [Porównanie](#cohavora-vs-klienci-webowi--electron--komercyjni) · [Najważniejsze cechy](#najważniejsze-cechy) · [Architektura](#architektura-wspólnego-jądra) · [Platformy i wydania](#platformy-i-gotowe-wydania) · [Budowanie](#budowanie-ze-źródeł) · [Dokumentacja i narzędzia](#dokumentacja-narzędzia-i-licencja) · [Współtworzenie](#współtworzenie)

</div>

---

## Demo i podglądy wieloplatformowe

https://github.com/user-attachments/assets/5efcf4a5-c460-4387-9d48-b630c8916b66

![Wieloplatformowa przestrzeń robocza Cohavora z motywami szklanymi, AI Copilot i napisami ASR na żywo](../assets/preview-workspace.jpg)
*Podgląd wieloplatformowej przestrzeni roboczej: ciemny motyw szklany na Androidzie, gwiezdny motyw szklany na desktopie Windows z AI Copilot i transkrypcją mowy na żywo oraz ekran główny HarmonyOS NEXT.*

![Widok galerii ponad 100 strumieni Cohavora z telemetrią na żywo na Androidzie, Windows i HarmonyOS NEXT](../assets/preview-meeting-telemetry.jpg)
*Podgląd wieloplatformowego spotkania na żywo i telemetrii: Android, Windows (galeria 103 uczestników + Meeting Telemetry Live) oraz HarmonyOS NEXT.*

---

## Szybki start w 3 krokach

1. **Pobierz gotowe pakiety** ze strony **[Releases](https://github.com/a980374208/Cohavora/releases)** (Windows x64 `.exe`, Ubuntu 22.04+ / 24.04 `.deb` i `.tar.xz`, Android arm64 `.apk`, HarmonyOS NEXT arm64 `.hap`, każdy w parze z `<artifact>-sha256sums.txt`), lub [zbuduj ze źródeł](#budowanie-ze-źródeł).
2. **Przygotuj LiveKit (self-hosted lub w chmurze)**: opcjonalnie wdróż LiveKit + backend biznesowy za pomocą Docker Compose przez [cohavora-server](https://github.com/a980374208/cohavora-server) ([`deployments/docker-compose.yml`](https://github.com/a980374208/cohavora-server/blob/main/deployments/docker-compose.yml)).
3. **Dołącz w 30 sekund**: Uruchom Cohavora → **Dostęp gościa** → **Dołącz do spotkania** → rozwiń **Zaawansowane połączenie LiveKit** → wklej swój adres URL `wss://...` oraz token JWT pokoju ([przewodnik](../guides/BUILD.md#joining-your-first-meeting)); lub zaloguj się do `cohavora-server`, aby korzystać z kont firmowych, kontaktów z drzewa organizacyjnego, zaplanowanych spotkań (z hasłem), połączeń 1-na-1 wybudzanych przez push oraz wymuszonego szyfrowania E2EE pokoju.

---

## Cohavora vs. klienci webowi / Electron / komercyjni

| Kryterium | **Cohavora** | **Klienci przeglądarkowi / Electron** (np. Jitsi Web / aplikacje opakowane) | **Komercyjne SaaS** (np. Zoom / Teams) |
| --- | --- | --- | --- |
| **Środowisko uruchomieniowe i pamięć** | Natywny **C++20 + Qt** (bez Chromium) · ~87 MiB prywatnej pamięci w spoczynku na Win11 (~815 MiB i ~1.8% CPU w galerii 100+ strumieni) | Zawiera lub działa wewnątrz pełnego silnika przeglądarki (zwykle większy narzut RAM i CPU) | Własnościowy klient; zużycie zasobów zależy od platformy |
| **Rozmiar instalatora / pliku binarnego** | ~21.5 MiB instalator Inno Setup dla Windows x64 (`lzma2/ultra64`; ~68 MiB pojedynczy statyczny plik `Cohavora.exe`) | Często duże pakiety Electron w dystrybucji desktopowej | Różny |
| **Self-hosting i prywatność** | **Self-hosted LiveKit i Cohavora Server**, szyfrowanie E2EE typu fail-closed (`FrameCryptor`), brak wymuszonej chmury dostawcy | Zależy od produktu (Jitsi obsługuje self-hosting) | Przeważnie hostowane w chmurze, uzależnienie od dostawcy |
| **Wbudowany asystent i współpraca** | Strumieniowe napisy ASR, AI Copilot, tablica interaktywna, zdalne sterowanie, lokalne nagrywanie WAV | Zazwyczaj wtyczki lub zewnętrzne boty | Często płatne dodatki / plany enterprise |
| **Wieloplatformowy wspólny rdzeń** | Jeden rdzeń C++20 dla **Windows / Linux / Android / HarmonyOS** (szkielety Apple zarezerwowane) | Współdzielone przez interfejs Web UI | Oddzielne bazy kodu natywnego i webowego |

> [!NOTE]
> **Obecne znane ograniczenia**
> - **Windows**: Obecnie dostarczane są niepodpisane instalatory społecznościowe (`Cohavora-<version>-windows-x64-unsigned-Setup.exe`, budowane w publicznym GitHub Actions; przed uruchomieniem zweryfikuj plik `-sha256sums.txt`), dopóki trwa oczekiwanie na zatwierdzenie certyfikatu Authenticode przez **SignPath Foundation**; automatyczne aktualizacje w aplikacji wymuszają `WinVerifyTrust` i aktywują się po włączeniu publicznego podpisywania.
> - **Ubuntu 22.04+ / 24.04**: Pełne pakiety UI `.deb` / `.tar.xz` są budowane przez CI ze statycznym Qt 6.11.0; strojenie długiej stabilności na Linuksie, wstrzykiwanie zdalnego sterowania po stronie kontrolowanej (fail-closed) i mapowanie klawiatury kontrolera XCB oraz linuksowe `E2EE Required` są nadal w trakcie prac.
> - **macOS i iOS**: Obecnie zawierają wyłącznie czyste jądro C++20 / podwójne ABI C11 oraz szkielety hosta (`samples/ios_kernel_host/`); brak jeszcze pełnego interfejsu klienta i adaptacji urządzeń.

---

## Najważniejsze cechy

- **🚀 Natywna wydajność (zero Electrona)**: C++20 + statyczne **Qt 6.11** na Windows i Ubuntu 22.04+/24.04 (pełnoekranowe dynamiczne motywy szklane QRhi/QSB, przezroczystość paneli 40%–100%, statycznie linkowane renderery DX11 / OpenGL, bezramkowe okna DWM na Windows, opcjonalny fallback Qt 5.15 na Linuksie), **Jetpack Compose** na Androidzie oraz **ArkTS / ArkUI** na HarmonyOS NEXT.
- **🧠 Jeden rdzeń C++20 i podwójne ABI C11 (v4 / v1)**: `cohavora_kernel_rtc` + `cohavora_business_core` odpowiadają za sesje WebRTC/LiveKit, dyspozycję `Session Strand`, klasyfikację ponownych połączeń/rozłączeń, E2EE, stan tablicy/zdalnego sterowania, uprawnienia moderacji, Copilot/ASR oraz weryfikację aktualizacji — udostępniane przez **podwójne ABI C11** (`cohavora_kernel_c` v4 + `cohavora_business_c` v1), JNI i HarmonyOS NAPI bez duplikowania platformowych maszyn stanów.
- **🎥 Multimedia nastawione na sprzęt, zero-copy i efekty A/V oparte na AI**: Własne [kompilacje sprzętowych koderów WebRTC](https://github.com/a980374208/webrtc_hardEncoder) (NVENC / Intel QSV / AMD AMF / natywne kodeki Android i HarmonyOS), ujednolicone zarządzanie publikacją wideo 4D i budżetem jednoczesnego kodowania sprzętowego, potok współdzielonego D3D11 zero-copy na Windows (WGC/MF, dekodowanie D3D11VA H.264/H.265/VP9/AV1 z fallbackiem SVC), wieloplatformowe dławienie klatek statycznego udostępniania ekranu (`Active → 3 fps → 1 fps`), kwantyzowane odszumianie INT8 **GTCRN** oraz odporne na błędy (z wyłącznikiem bezpieczeństwa) efekty wideo GPU (ulepszona segmentacja sylwetki, upiększanie/modelowanie MediaPipe V2, ochrona prywatności wirtualnego tła fail-closed, podgląd na żywo na podzielonym ekranie na urządzeniach mobilnych).
- **🤖 Natywna współpraca z AI i własne motywy**: Strumieniowe pływające napisy ASR i tłumaczenie na żywo (OpenAI Realtime, DashScope, Volcengine SAUC, opcjonalne offline **Sherpa-ONNX** / **Vosk**), multimodalny AI Copilot z wywoływaniem narzędzi podczas spotkania i wspólnymi sugestiami dalszych kroków, automatyczne protokoły ze spotkań, wielostronicowa tablica wektorowa, wspólne adnotacje, zdalne sterowanie, danmaku/ankiety, lokalne nagrywanie WAV 48 kHz w czystym C++ oraz ujednolicone dynamiczne motywy szklane z działającym offline narzędziem [Web Theme Designer](../../web/theme_designer/README.md).
- **🛡️ Bezpieczeństwo fail-closed i zweryfikowane aktualizacje**: Domyślne szyfrowanie E2EE pokoju typu fail-closed (`FrameCryptor`), domyślnie wyłącznie punkty końcowe HTTPS, lokalne szyfrowanie archiwum `COHARCH2` (`AES-256-GCM` + OS Keystore), ujednolicone wieloplatformowe uprawnienia moderacyjne, wymuszanie podpisanych wtyczek, domyślne utwardzanie binariów oraz podpisane kluczem Ed25519 manifesty aktualizacji ze współdzielonego rdzenia ze znacznikami anti-rollback na wszystkich 4 wydawanych platformach.
- **🔌 Samodzielny LiveKit lub pełny pakiet korporacyjny**: Połącz się bezpośrednio z dowolnym pokojem LiveKit w 30 sekund w trybie gościa albo połącz z [cohavora-server](https://github.com/a980374208/cohavora-server), aby uzyskać konta, kontakty z drzewa organizacyjnego, zaplanowane spotkania (z hasłami spotkań), połączenia 1-na-1 wybudzane przez push (FCM / MiPush) oraz wymuszone E2EE.

<details>
<summary><strong>Szczegóły techniczne architektury, multimediów i bezpieczeństwa</strong></summary>

- **Kontrakty jądra i ABI**: widoki hot-path Direct-Buffer zero-copy `#pragma pack(push, 8)`, zdarzenia FlatBuffers `CHV4`, Protobuf `LITE_RUNTIME` + Arena, `yyjson`, `PFFFT`, opcjonalny `mimalloc`, statyczne bramki kontraktów (`verifyNoKotlinKernelFallbacks`, `verify_client_contracts.py`) oraz współdzielone `ClassifyRoomDisconnect`.
- **Desktopowy UI i potok multimedialny**: nieblokujące okna dialogowe `WindowModal`, niemodalne ustawienia pojedynczej instancji, natywne endonimy języków w selektorach języka, wykluczające własne okno udostępnianie ekranu na obróconych wyświetlaczach w Windows, niezależne ścieżki dźwięku systemowego, 478-punktowa semantyka dwóch twarzy MediaPipe V2, rozmycie bez efektu halo, pakiety modeli `mmap` ładowane na żądanie z podpisem Ed25519, indeks przestrzenny tablicy STR R-Tree, arbitraż priorytetu lokalnego wejścia przy zdalnym sterowaniu i filtrowanie uprzywilejowanych klawiszy systemowych Windows oraz format `.cohatheme` / `cohatheme1:`.
- **Czerwone linie bezpieczeństwa**: opcjonalny przełącznik debugowania HTTP przy logowaniu (domyślnie wyłączony; przymusowo usuwany wraz z nadpisaniami `LIVEKIT_UIA_*` w `Release`), opcjonalna szyfrowana historia spotkań (domyślnie wyłączona), jawna autoryzacja sesji dla narzędzi Copilota odczytujących konto, sprawdzanie podpisów wtyczek (Windows Authenticode / macOS Team ID / fail-closed na POSIX innych niż macOS), zabezpieczenia przed automatycznym dołączaniem Android `InternalIntentAuth` oraz zewnętrznych żądań Want w HarmonyOS, blokowanie bezpośredniego otwierania niebezpiecznych załączników, redagowanie tajnych danych z logów w czasie kompilacji i w JSON oraz domyślne utwardzanie binariów (`CFG` / `CET` / `ASLR` / `NX` / `RELRO` / `FORTIFY_SOURCE`).
- **Weryfikacja aktualizacji**: podpisy manifestów Ed25519 w `UpdateService` + znaczniki anti-rollback, Windows `WinVerifyTrust` + przypięcie wydawcy `"SignPath Foundation"`, pakiety DEB dla Ubuntu 22.04 / 24.04, pakiety APK dla Androida oraz ścisła weryfikacja pre-CD plików HAP dla HarmonyOS.

</details>

---

## Architektura wspólnego jądra

Cohavora izoluje całą logikę komunikacji w czasie rzeczywistym i logikę biznesową spotkań w **niezależnym od UI jądrze w czystym C++20** (`cohavora_kernel_rtc` + `cohavora_business_core`), udostępniając stabilne **podwójne ABI C11** (`cohavora_kernel_c` v4 + `cohavora_business_c` v1 oraz `cohavora_media_effect_c`) wraz z mostkami `cohavora_kernel_jni` i `cohavora_ohos_napi`. Klienci platformowi obsługują wyłącznie natywne renderowanie UI oraz przechwytywanie/prezentację multimediów w systemie operacyjnym, bez duplikowania maszyn stanów protokołu lub sesji.

```mermaid
flowchart LR
    A["Wywołania zwrotne sieci i WebRTC"] --> B["Session Strand (serializowane)"]
    B --> C["Jądro C++20 (cohavora_kernel_rtc + business_core)"]
    C --> D["Bezpośredni C++ / niemutowalne migawki"]
    D --> E["Klienci Qt dla Windows / Ubuntu"]
    C --> F["Podwójne ABI C11 (v4 / v1) / JNI / NAPI"]
    F --> G["Android / HarmonyOS / szkielety hostów"]
```

- **Samodzielna kompilacja SDK czystego jądra**: Przekaż `-DCOHAVORA_BUILD_KERNEL_ONLY=ON` (poprzez presety Dev i Release `kernel-*`), aby zbudować czyste jądro C++20 i biblioteki podwójnego ABI C11 bez Qt; ten tryb wyłącza przykłady CLI nawet jeśli zostały zażądane.
- **Przykłady CLI**: Skonfiguruj z `-DCOHAVORA_BUILD_KERNEL_ONLY=OFF -DCOHAVORA_BUILD_SAMPLES=ON`, a następnie zbuduj `simple_room` / `simple_rpc` (oraz `cohavora_media_broadcaster` na Windows). Preset konfiguracji `windows-x64` domyślnie włącza przykłady, natomiast jego preset budowania celuje wyłącznie w `cohavora_app`.
- **Kluczowe punkty wejścia**: [C11 Kernel ABI v4](../../src/kernel_c/cohavora_kernel_c.h) · [C11 Business ABI v1](../../src/business_c/cohavora_business_c.h) · [Media Effects C ABI](../../src/kernel_c/cohavora_media_effect_c.h) · [Koordynator spotkań](../../src/core/meeting_coordinator.cpp) · [Mostek JNI](../../src/kernel_jni/) · [Mostek HarmonyOS NAPI](../../src/kernel_ohos_napi/) · [Presety budowania jądra](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios)

---

## Platformy i gotowe wydania

| Platforma | Status | Powiązanie z jądrem i stos UI | Multimedia i możliwości natywne | Przewodnik budowania |
| --- | --- | --- | --- | --- |
| **Windows x64** | **Zaadaptowana (pełny desktop)** | Bezpośredni C++20 + statyczne Qt 6.11.0 (motywy szklane QRhi/QSB, bezramkowy DWM, MVD) | Wbudowane renderery DX11 / OpenGL, dekodowanie zero-copy D3D11VA (H.264/H.265/VP9/AV1), NVENC/QSV/AMF, udostępnianie ekranu zero-copy WGC/D3D11 (dławienie klatek statycznych), dźwięk systemowy, zdalne sterowanie, efekty ONNX Runtime i GTCRN | [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) |
| **Ubuntu 22.04+ / 24.04 x64** | **Zaadaptowana (pełny desktop)** | Bezpośredni C++20 + statyczne Qt 6.11.0 (domyślne gotowe pakiety, Wayland + XCB; opcjonalny starszy Qt 5.15.18) (`ubuntu-x64` / `ubuntu-meeting`) | Kamera V4L2, Wayland PipeWire ScreenCast + natywny fallback przechwytywania X11 (`XShm`/`XComposite`/`XRandR`, dławienie klatek statycznych), monitorowanie dźwięku systemowego PulseAudio, magazyn poświadczeń Secret Service, opcjonalnie VAAPI/NVENC/QSV | [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) |
| **Android (`arm64-v8a`)** | **Zaadaptowana (pełny mobile)** | `libcohavora_kernel_jni.so` (JNI → podwójne ABI C11 v4/v1) + Jetpack Compose (API 24–35, wyrównanie stron 16 KB) + opcjonalne `:plugin-ai-litert` / `:plugin-ai-qnn` / `:plugin-asr` | Dźwięk o niskim opóźnieniu AAudio, natywny H.264 i udostępnianie ekranu Surface zero-copy, PiP, udostępnianie dźwięku systemowego, wybudzanie FCM/MiPush, pełnoekranowy motyw szklany, MediaPipe V2 i efekty na żywo na podzielonym ekranie, tablica i AI Copilot | [Android](../guides/BUILD.md#android-client--jni-kernel-build) |
| **HarmonyOS NEXT** | **Zaadaptowana (wielomodułowa)** | `libcohavora_ohos_napi.so` (NAPI → podwójne ABI C11 v4/v1) + ArkTS / ArkUI (`API 20 / 6.0.0(20)`, preset wydania ze statycznym STL) | `OHAudio`, `AVCodec`, potok zero-copy `OH_NativeBuffer` / `native_vsync` (`arm64-v8a` / `x86_64`), PiP (`typeNode XComponent`), MindSpore Lite i efekty na żywo na podzielonym ekranie, pełnoekranowy motyw szklany, adnotacje/tablica, ograniczony aktualizator HAP | [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build) |
| **macOS / iOS (`arm64`)** | **Tylko szkielet (jeszcze niezaadaptowana)** | Presety czystego jądra (Dev i Release) + podwójne ABI C11 (`CohavoraKernelC` / `CohavoraBusinessC`) i szkielet hosta ObjC++ (`samples/ios_kernel_host/`) | Mapy modułów Swift, zaślepki kontraktów VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent`, zaczepy Metal i CoreML+Vision — **brak jeszcze pełnego interfejsu klienta i adaptacji urządzeń** | [Notatki o szkielecie](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) |

### Gotowe artefakty wydań i sumy kontrolne

| Platforma | Zasoby wydania | Weryfikacja i uwagi | Przepływ pracy (Workflow) |
| --- | --- | --- | --- |
| **Windows x64** | `Cohavora-<version>-windows-x64-Setup.exe` (dwuprzebiegowy SignPath) lub `Cohavora-<version>-windows-x64-unsigned-Setup.exe` | Plik `*-sha256sums.txt` dla każdego artefaktu; przenośny ZIP dostępny lokalnie przez `cpack` | [`windows-release-signpath.yml`](../../.github/workflows/windows-release-signpath.yml) |
| **Ubuntu 22.04+ / 24.04 amd64** | `Cohavora-<version>-Ubuntu22.04-amd64.deb` oraz okrojone `.tar.xz` | Zbudowane na bazie `ubuntu:22.04` (`GLIBC <= 2.35` / `GLIBCXX <= 3.4.30`), oddzielone symbole debugowania `.ddeb`, opcjonalne archiwum LGPL VAAPI + `*-sha256sums.txt` | [`linux-release.yml`](../../.github/workflows/linux-release.yml) |
| **Android `arm64-v8a`** | Podpisane `Cohavora-<version>-android-arm64-release.apk` / `directRelease.apk` | `*-sha256sums.txt`; plik `.aab` dla Google Play zachowany w artefaktach przepływu pracy Actions | [`android-release.yml`](../../.github/workflows/android-release.yml) |
| **HarmonyOS NEXT `arm64-v8a`** | Podpisany `Cohavora-<version>-ohos-arm64-release.hap` (`com.cohavora.app`) | `*-sha256sums.txt`; podpisany plik `.app` dla AppGallery zachowany w artefaktach przepływu pracy Actions | [`harmony-release.yml`](../../.github/workflows/harmony-release.yml) |

---

## Budowanie ze źródeł

- **Pełny przewodnik budowania**: [docs/guides/BUILD.md](../guides/BUILD.md) — wymaga **CMake >= 3.28**; wykorzystuje [CMakePresets.json](../../CMakePresets.json) (w tym Windows MSVC PGO `windows-x64-pgo-gen` / `windows-x64-pgo-use` oraz wieloplatformowe presety Dev i Release `kernel-*`) lub skrypty pomocnicze ([build/configure.bat](../../build/configure.bat) / [build/configure.sh](../../build/configure.sh)), które pobierają zweryfikowane sumą SHA-256 archiwa WebRTC / statycznego Qt 6.11.0 / opcjonalnego `h265-runtime` z **[cohavora-archive Releases](https://github.com/a980374208/cohavora-archive/releases)**.
- **Skróty platformowe**: [Wspólne jądro](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) · [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) · [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) · [Android](../guides/BUILD.md#android-client--jni-kernel-build) · [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build)
- **Konfiguracja Windows wspomagana przez AI**: Skopiuj [build/prompts/windows-build-assistant.txt](../../build/prompts/windows-build-assistant.txt) do agenta programistycznego z dostępem do terminala, aby automatycznie sprawdził VS / CMake / vcpkg i przeprowadził przez proces budowania.

---

## Dokumentacja, narzędzia i licencja

- **[Pakowanie i podpisane manifesty aktualizacji](../guides/PACKAGING.md)** — zabezpieczenia Draft-Release dla 4 platform w GitHub Actions, dwuprzebiegowy tryb SignPath i niepodpisane tryby społecznościowe, pakowanie DEB / `.tar.xz` / APK / AAB / HAP oraz manifesty aktualizacji podpisane kluczem Ed25519.
- **[Polityka podpisywania kodu](../CODE_SIGNING_POLICY.md)** — bezpłatne podpisywanie kodu zapewnia [SignPath.io](https://signpath.io/), certyfikat wystawiony przez [SignPath Foundation](https://signpath.org/).
- **[Web Theme Designer](../../web/theme_designer/README.md)** — samodzielne studio dynamicznych motywów WebGL 1/2 działające offline oraz pakowacz `.cohatheme` / `cohatheme1:` (opcjonalna walidacja Emscripten WASM).
- **[Perf Score Dashboard](../../web/perf_score_dashboard/README.md)** — samodzielny, bez zależności panel wydajności z podwójnym punktem odniesienia PassMark w pętli zwrotnej dla desktopowych klientów Cohavora (steruje domyślnie wyłączonymi sondami whitebox perf, atrybucją CPU w 8 rolach, odtwarzaniem offline i porównywaniem A/B).
- **[Zależności Open Source i informacje o podmiotach trzecich](../THIRD_PARTY_NOTICES.md)** — pełna lista komponentów firm trzecich i uwagi dotyczące zgodności dystrybucji binarnej.
- **[Licencja](../../LICENSE)** — własny kod źródłowy Cohavora jest udostępniany na licencji **Apache License 2.0**.

---

## Współtworzenie

Znalazłeś niedoróbkę, błąd zgodności na którejś z platform lub przydatne ulepszenie? Śmiało [otwórz PR](https://github.com/a980374208/Cohavora/pulls) lub [zgłoś Issue](https://github.com/a980374208/Cohavora/issues)!

- **Drobne poprawki i dopracowanie UX**: Sforkuj repozytorium i otwórz PR bezpośrednio (staraj się ograniczać jeden PR do jednej konkretnej zmiany); przetestowane PR-y wspomagane przez AI są równie mile widziane.
- **Większe funkcje lub zmiany wieloplatformowe / ABI**: Najpierw otwórz Issue, aby uzgodnić kierunek i uniknąć zbędnej pracy (szczególnie przy zmianach w podwójnym ABI C11 lub kontraktach wspólnego jądra).
- **Przed scaleniem (merge)**: Przejdź odpowiednią kompilację i testy dla swojej platformy docelowej (np. `ctest --preset windows-x64`, `ctest --preset ubuntu-x64`, Android `verifyNoKotlinKernelFallbacks` oraz `python build/checks/verify_client_contracts.py` dla wieloplatformowych testów ABI / i18n / synchronizacji wersji / kontraktów OHOS / Android); ręczne podbijanie wersji nie jest potrzebne, a autorstwo oryginalnego twórcy jest zachowywane przy scaleniu.
- **Szczegółowe wytyczne i granice projektu** (rdzeń jako pojedyncze źródło prawdy, czerwone linie E2EE/bezpieczeństwa, zasady MVD UI i ABI) zostały opisane w [CONTRIBUTING.md](../CONTRIBUTING.md).

---

## Historia gwiazdek

<a href="https://www.star-history.com/#a980374208/Cohavora&Date">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date&theme=dark" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
   <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
 </picture>
</a>
