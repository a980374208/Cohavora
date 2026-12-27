<div align="center">

# Cohavora

**Нативный кроссплатформенный клиент видеоконференцсвязи и ядро коммуникаций реального времени на C++20 и WebRTC**

Создан для самостоятельного развёртывания с **LiveKit** и **[cohavora-server](https://github.com/a980374208/cohavora-server)** — без громоздкого Electron, с единым чистым ядром на C++20, сквозным аппаратным ускорением, сквозным шифрованием E2EE по принципу fail-closed по умолчанию и встроенным ИИ-ассистентом для совместной работы.

[English](../../README.md) · [简体中文](../README_zh_CN.md) · [繁體中文](README_zh_TW.md) · [日本語](README_ja_JP.md) · [Deutsch](README_de_DE.md) · [Español](README_es_ES.md) · [Français](README_fr_FR.md) · [Italiano](README_it_IT.md) · [한국어](README_ko_KR.md)<br/>
[Português (Brasil)](README_pt_BR.md) · [Русский](README_ru_RU.md) · [Türkçe](README_tr_TR.md) · [Polski](README_pl_PL.md) · [Čeština](README_cs_CZ.md) · [العربية](README_ar_SA.md) · [Tiếng Việt](README_vi_VN.md) · [Bahasa Indonesia](README_id_ID.md)

[![Releases](https://img.shields.io/github/v/release/a980374208/Cohavora?include_prereleases&label=Release&color=0969da)](https://github.com/a980374208/Cohavora/releases)
[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](../../LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![Platforms](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#платформы-и-готовые-релизы)

[Быстрый старт](#быстрый-старт-за-3-шага) · [Сравнение](#cohavora-против-веб-клиентов-electron-и-коммерческих-решений) · [Особенности](#ключевые-особенности) · [Архитектура](#архитектура-общего-ядра) · [Платформы и релизы](#платформы-и-готовые-релизы) · [Сборка](#сборка-из-исходного-кода) · [Документация и инструменты](#документация-инструменты-и-лицензия) · [Участие](#участие-в-разработке)

</div>

---

## Демонстрация и превью для разных платформ

https://github.com/user-attachments/assets/6aff8962-56ee-42f7-82fc-5b1481c3d747

![Кроссплатформенное рабочее пространство Cohavora со стеклянными темами, AI Copilot и живыми субтитрами ASR](../assets/preview-workspace.jpg)
*Превью кроссплатформенного рабочего пространства: тёмная стеклянная тема на Android, десктопная тема «звёздного стекла» на Windows с AI Copilot и транскрибацией речи в реальном времени, а также главный экран HarmonyOS NEXT.*

![Галерея Cohavora на 100+ потоков с живой телеметрией на Android, Windows и HarmonyOS NEXT](../assets/preview-meeting-telemetry.jpg)
*Превью живой кроссплатформенной конференции и телеметрии: Android, Windows (галерея из 103 участников + Meeting Telemetry Live) и HarmonyOS NEXT.*

---

## Быстрый старт за 3 шага

1. **Скачайте готовые сборки** со страницы **[Releases](https://github.com/a980374208/Cohavora/releases)** (Windows x64 `.exe`, Ubuntu 22.04+ / 24.04 `.deb` и `.tar.xz`, Android arm64 `.apk`, HarmonyOS NEXT arm64 `.hap`, каждый пакет сопровождается файлом `<artifact>-sha256sums.txt`) или [соберите из исходного кода](#сборка-из-исходного-кода).
2. **Подготовьте LiveKit (собственный сервер или облако)**: при необходимости разверните LiveKit и бизнес-бэкенд через Docker Compose из репозитория [cohavora-server](https://github.com/a980374208/cohavora-server) ([`deployments/docker-compose.yml`](https://github.com/a980374208/cohavora-server/blob/main/deployments/docker-compose.yml)).
3. **Подключитесь за 30 секунд**: запустите Cohavora → **Гостевой доступ** → **Присоединиться к встрече** → раскройте **Расширенное подключение LiveKit** → вставьте URL `wss://...` и JWT-токен комнаты ([руководство](../guides/BUILD.md#joining-your-first-meeting)); либо войдите в `cohavora-server` для использования корпоративных учётных записей, контактов по оргструктуре, запланированных встреч (с паролем), push-вызовов 1-на-1 и принудительного E2EE в комнате.

---

## Cohavora против веб-клиентов, Electron и коммерческих решений

| Критерий | **Cohavora** | **Браузерные / Electron-клиенты** (напр., Jitsi Web / обёртки) | **Коммерческие SaaS** (напр., Zoom / Teams) |
| --- | --- | --- | --- |
| **Среда выполнения и память** | Нативный **C++20 + Qt** (без Chromium) · ~87 MiB приватной памяти в покое/устоявшемся режиме на Win11 (~815 MiB и ~1.8% CPU в галерее из 100+ потоков) | Включают или работают внутри полноценного браузерного движка (обычно выше накладные расходы по RAM и CPU) | Проприетарный клиент; потребление ресурсов зависит от платформы |
| **Размер установщика / бинарного файла** | ~21.5 MiB для установщика Inno Setup под Windows x64 (`lzma2/ultra64`; ~68 MiB для статического однофайлового `Cohavora.exe`) | При поставке в виде десктопных приложений пакеты Electron часто имеют большой размер | Зависит от платформы |
| **Самостоятельный хостинг и приватность** | **Собственный LiveKit и Cohavora Server**, fail-closed E2EE (`FrameCryptor`), без привязки к облаку вендора | Зависит от продукта (Jitsi поддерживает самостоятельный хостинг) | Преимущественно облачные решения с привязкой к вендору |
| **Встроенный ассистент и совместная работа** | Потоковые субтитры ASR, AI Copilot, интерактивная доска, удалённое управление, локальная запись WAV | Обычно реализуется через плагины или внешних ботов | Часто платные дополнения или корпоративные тарифы |
| **Общее кроссплатформенное ядро** | Единое ядро на C++20 для **Windows / Linux / Android / HarmonyOS** (зарезервированы каркасы для Apple) | Общий код через Web UI | Раздельные нативные и веб-кодовые базы |

> [!NOTE]
> **Текущие известные ограничения**
> - **Windows**: пока не получено одобрение Authenticode от **SignPath Foundation**, выпускаются неподписанные сборки сообщества (`Cohavora-<version>-windows-x64-unsigned-Setup.exe`, собранные на публичных раннерах GitHub Actions; перед запуском сверьте `-sha256sums.txt`); встроенное автообновление принудительно проверяет `WinVerifyTrust` и активируется после включения публичной подписи.
> - **Ubuntu 22.04+ / 24.04**: пакеты `.deb` / `.tar.xz` с полным UI собираются в CI со статическим Qt 6.11.0; в работе остаются длительное нагрузочное тестирование под Linux, инъекция удалённого ввода на управляемой стороне (fail-closed) и маппинг клавиатуры контроллера XCB, а также режим `E2EE Required` для Linux.
> - **macOS и iOS**: на данный момент содержат только чистое ядро C++20 / двойной C11 ABI и каркасы хост-приложений (`samples/ios_kernel_host/`); полноценный клиентский UI и адаптация под устройства пока отсутствуют.

---

## Ключевые особенности

- **🚀 Нативная производительность (без Electron)**: C++20 + статический **Qt 6.11** на Windows и Ubuntu 22.04+/24.04 (полнооконные динамические стеклянные темы на QRhi/QSB, прозрачность панелей 40%–100%, статически слинкованные рендереры DX11 / OpenGL, безрамочные окна DWM на Windows, опциональный откат на Qt 5.15 на Linux), **Jetpack Compose** на Android и **ArkTS / ArkUI** на HarmonyOS NEXT.
- **🧠 Единое ядро C++20 и двойной C11 ABI (v4 / v1)**: `cohavora_kernel_rtc` + `cohavora_business_core` управляют сессиями WebRTC/LiveKit, диспетчеризацией `Session Strand`, классификацией переподключений/разрывов, E2EE, состоянием доски и удалённого управления, правами модерации, Copilot/ASR и проверкой обновлений — и предоставляются наружу через **двойной C11 ABI** (`cohavora_kernel_c` v4 + `cohavora_business_c` v1), JNI и HarmonyOS NAPI без дублирования конечных автоматов на платформах.
- **🎥 Аппаратное ускорение медиа, Zero-Copy и ИИ-эффекты аудио/видео**: собственные [сборки аппаратных кодировщиков WebRTC](https://github.com/a980374208/webrtc_hardEncoder) (NVENC / Intel QSV / AMD AMF / нативные кодеки Android и HarmonyOS), унифицированная 4D-публикация видео и управление бюджетом параллельного аппаратного кодирования, конвейер zero-copy на базе общего D3D11 в Windows (WGC/MF, D3D11VA H.264/H.265/VP9/AV1 с откатом на SVC), кроссплатформенное троттлинг-ограничение статичных кадров при демонстрации экрана (`Active → 3 fps → 1 fps`), квантованное шумоподавление INT8 **GTCRN** и GPU-видеоэффекты с защитным отключением при сбоях (улучшенная сегментация портрета, бьютификация/коррекция черт MediaPipe V2, экран приватности виртуального фона fail-closed, живое превью с разделением экрана на мобильных устройствах).
- **🤖 ИИ-инструменты совместной работы и пользовательские темы**: потоковые плавающие субтитры ASR и живой перевод (OpenAI Realtime, DashScope, Volcengine SAUC, опциональный офлайн **Sherpa-ONNX** / **Vosk**), мультимодальный AI Copilot с вызовом инструментов во время встречи и общими рекомендациями по дальнейшим шагам, автоматические протоколы встреч, многостраничная векторная доска, совместные аннотации, удалённое управление, лента комментариев (danmaku)/опросы, локальная запись WAV 48 кГц на чистом C++ и единые динамические стеклянные темы с офлайн-[дизайнером веб-тем](../../web/theme_designer/README.md).
- **🛡️ Безопасность Fail-Closed и проверяемые обновления**: шифрование комнат E2EE в режиме fail-closed по умолчанию (`FrameCryptor`), только HTTPS-конечные точки по умолчанию, шифрование локального архива `COHARCH2` (`AES-256-GCM` + системное хранилище ключей OS Keystore), единые кроссплатформенные полномочия модерации, обязательная проверка подписей плагинов, усиленная защита бинарников по умолчанию и подписанные Ed25519 манифесты обновлений из общего ядра с водяными знаками защиты от отката на всех 4 поддерживаемых платформах.
- **🔌 Автономный LiveKit или полный корпоративный комплекс**: подключайтесь напрямую к любой комнате LiveKit за 30 секунд в гостевом режиме или используйте в связке с [cohavora-server](https://github.com/a980374208/cohavora-server) для работы с учётными записями, оргструктурой контактов, запланированными встречами (с паролями), push-вызовами 1-на-1 (FCM / MiPush) и принудительным E2EE.

<details>
<summary><strong>Глубокое погружение: архитектура, медиа и безопасность</strong></summary>

- **Контракты ядра и ABI**: горячие представления прямых буферов zero-copy с `#pragma pack(push, 8)`, события FlatBuffers `CHV4`, Protobuf `LITE_RUNTIME` + Arena, `yyjson`, `PFFFT`, опциональный `mimalloc`, статические проверки контрактов (`verifyNoKotlinKernelFallbacks`, `verify_client_contracts.py`) и общая функция `ClassifyRoomDisconnect`.
- **Десктопный UI и медиаконвейер**: неблокирующие диалоги `WindowModal`, немодальные настройки в одном экземпляре, нативные самоназвания языков в селекторах языка, демонстрация экрана в Windows с исключением собственного окна даже на повёрнутых дисплеях, независимые дорожки системного звука, 478-точечная модель двойного лица MediaPipe V2, размытие без ореолов, загружаемые по требованию через `mmap` пакеты моделей с подписью Ed25519, пространственный индекс доски STR R-Tree, арбитраж приоритета локального ввода при удалённом управлении и фильтрация привилегированных системных клавиш Windows, а также формат `.cohatheme` / `cohatheme1:`.
- **Красные линии безопасности**: опциональный отладочный переключатель HTTP при входе (по умолчанию выключен; принудительно вырезается вместе с переопределениями `LIVEKIT_UIA_*` в `Release`), опциональная шифрованная история встреч (по умолчанию выключена), явная авторизация сессии для инструментов чтения учётной записи в Copilot, проверка подписи плагинов (Windows Authenticode / macOS Team ID / fail-closed на POSIX кроме macOS), защита от автоподключения через Android `InternalIntentAuth` и внешние Want в HarmonyOS, блокировка прямого открытия опасных вложений, удаление секретов из логов на этапе компиляции и в JSON, а также стандартное укрепление бинарников (`CFG` / `CET` / `ASLR` / `NX` / `RELRO` / `FORTIFY_SOURCE`).
- **Проверка обновлений**: подписи манифестов Ed25519 в `UpdateService` + водяные знаки защиты от отката, `WinVerifyTrust` + привязка к издателю `"SignPath Foundation"` в Windows, а также строгая предварительная проверка (pre-CD) для Ubuntu 22.04 / 24.04 DEB, Android APK и HarmonyOS HAP.

</details>

---

## Архитектура общего ядра

Cohavora изолирует всю логику коммуникаций реального времени и бизнес-логику встреч в **независимом от UI чистом ядре на C++20** (`cohavora_kernel_rtc` + `cohavora_business_core`), предоставляя стабильные **двойные C11 ABI** (`cohavora_kernel_c` v4 + `cohavora_business_c` v1, а также `cohavora_media_effect_c`) вместе с мостами `cohavora_kernel_jni` и `cohavora_ohos_napi`. Платформенные клиенты отвечают только за отрисовку нативного интерфейса и системный захват/вывод медиа без дублирования протокольных или сессионных конечных автоматов.

```mermaid
flowchart LR
    A["Сетевые и WebRTC-коллбэки"] --> B["Session Strand (сериализованный поток)"]
    B --> C["Ядро C++20 (cohavora_kernel_rtc + business_core)"]
    C --> D["Прямой C++ / неизменяемые снимки"]
    D --> E["Qt-клиенты для Windows и Ubuntu"]
    C --> F["Двойной C11 ABI (v4 / v1) / JNI / NAPI"]
    F --> G["Android / HarmonyOS / каркасы хостов"]
```

- **Автономная сборка SDK чистого ядра**: передайте `-DCOHAVORA_BUILD_KERNEL_ONLY=ON` (через пресеты Dev и Release `kernel-*`), чтобы собрать чистое ядро C++20 и библиотеки двойного C11 ABI без Qt; этот режим отключает CLI-примеры, даже если они запрошены.
- **CLI-примеры**: сконфигурируйте с `-DCOHAVORA_BUILD_KERNEL_ONLY=OFF -DCOHAVORA_BUILD_SAMPLES=ON`, затем соберите `simple_room` / `simple_rpc` (и `cohavora_media_broadcaster` на Windows). Пресет конфигурации `windows-x64` включает примеры по умолчанию, тогда как его пресет сборки нацелен только на `cohavora_app`.
- **Основные точки входа**: [C11 Kernel ABI v4](../../src/kernel_c/cohavora_kernel_c.h) · [C11 Business ABI v1](../../src/business_c/cohavora_business_c.h) · [Media Effects C ABI](../../src/kernel_c/cohavora_media_effect_c.h) · [Координатор встреч](../../src/core/meeting_coordinator.cpp) · [Мост JNI](../../src/kernel_jni/) · [Мост HarmonyOS NAPI](../../src/kernel_ohos_napi/) · [Пресеты сборки ядра](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios)

---

## Платформы и готовые релизы

| Платформа | Статус | Связывание с ядром и стек UI | Медиа и нативные возможности | Руководство по сборке |
| --- | --- | --- | --- | --- |
| **Windows x64** | **Адаптировано (полный десктоп)** | Прямой C++20 + статический Qt 6.11.0 (стеклянные темы QRhi/QSB, безрамочные окна DWM, MVD) | Встроенные рендереры DX11 / OpenGL, декодирование D3D11VA zero-copy (H.264/H.265/VP9/AV1), NVENC/QSV/AMF, захват экрана WGC/D3D11 zero-copy (троттлинг статичных кадров), системный звук, удалённое управление, эффекты ONNX Runtime и GTCRN | [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) |
| **Ubuntu 22.04+ / 24.04 x64** | **Адаптировано (полный десктоп)** | Прямой C++20 + статический Qt 6.11.0 (по умолчанию в сборках, Wayland + XCB; опционально устаревший Qt 5.15.18) (`ubuntu-x64` / `ubuntu-meeting`) | Камера V4L2, захват экрана Wayland PipeWire ScreenCast + откат на нативный захват X11 (`XShm`/`XComposite`/`XRandR`, троттлинг статичных кадров), мониторинг системного звука PulseAudio, хранилище учётных данных Secret Service, опционально VAAPI/NVENC/QSV | [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) |
| **Android (`arm64-v8a`)** | **Адаптировано (полный мобильный клиент)** | `libcohavora_kernel_jni.so` (JNI → двойной C11 ABI v4/v1) + Jetpack Compose (API 24–35, выравнивание страниц 16 КБ) + опционально `:plugin-ai-litert` / `:plugin-ai-qnn` / `:plugin-asr` | Аудио с низкой задержкой AAudio, нативный H.264 и демонстрация экрана zero-copy через Surface, PiP, трансляция системного звука, пробуждение через FCM/MiPush, полнооконная стеклянная тема, MediaPipe V2 и живые эффекты с разделением экрана, доска и AI Copilot | [Android](../guides/BUILD.md#android-client--jni-kernel-build) |
| **HarmonyOS NEXT** | **Адаптировано (многомодульное приложение)** | `libcohavora_ohos_napi.so` (NAPI → двойной C11 ABI v4/v1) + ArkTS / ArkUI (`API 20 / 6.0.0(20)`, релизный пресет со статическим STL) | `OHAudio`, `AVCodec`, конвейер zero-copy `OH_NativeBuffer` / `native_vsync` (`arm64-v8a` / `x86_64`), PiP (`typeNode XComponent`), MindSpore Lite и живые эффекты с разделением экрана, полнооконная стеклянная тема, аннотации/доска, ограниченный обновлятор HAP | [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build) |
| **macOS / iOS (`arm64`)** | **Только каркас (ещё не адаптировано)** | Пресеты чистого ядра (Dev и Release) + двойной C11 ABI (`CohavoraKernelC` / `CohavoraBusinessC`) и каркас хоста на ObjC++ (`samples/ios_kernel_host/`) | Модульные карты Swift, заглушки контрактов VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent`, хуки Metal и CoreML+Vision — **полноценный клиентский UI и адаптация под устройства пока отсутствуют** | [Заметки по каркасу](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) |

### Готовые артефакты релизов и контрольные суммы

| Платформа | Файлы релиза | Проверка и примечания | Рабочий процесс |
| --- | --- | --- | --- |
| **Windows x64** | `Cohavora-<version>-windows-x64-Setup.exe` (двухэтапная подпись SignPath) или `Cohavora-<version>-windows-x64-unsigned-Setup.exe` | Отдельный `*-sha256sums.txt` для каждого артефакта; переносимый ZIP доступен локально через `cpack` | [`windows-release-signpath.yml`](../../.github/workflows/windows-release-signpath.yml) |
| **Ubuntu 22.04+ / 24.04 amd64** | `Cohavora-<version>-Ubuntu22.04-amd64.deb` и очищенный (stripped) `.tar.xz` | Собрано на базе `ubuntu:22.04` (`GLIBC <= 2.35` / `GLIBCXX <= 3.4.30`), отдельные отладочные символы `.ddeb`, опциональный архив LGPL VAAPI + `*-sha256sums.txt` | [`linux-release.yml`](../../.github/workflows/linux-release.yml) |
| **Android `arm64-v8a`** | Подписанный `Cohavora-<version>-android-arm64-release.apk` / `directRelease.apk` | `*-sha256sums.txt`; пакет `.aab` для Google Play сохраняется в артефактах рабочего процесса Actions | [`android-release.yml`](../../.github/workflows/android-release.yml) |
| **HarmonyOS NEXT `arm64-v8a`** | Подписанный `Cohavora-<version>-ohos-arm64-release.hap` (`com.cohavora.app`) | `*-sha256sums.txt`; подписанный `.app` для AppGallery сохраняется в артефактах рабочего процесса Actions | [`harmony-release.yml`](../../.github/workflows/harmony-release.yml) |

---

## Сборка из исходного кода

- **Полное руководство по сборке**: [docs/guides/BUILD.md](../guides/BUILD.md) — требуется **CMake >= 3.28**; используются [CMakePresets.json](../../CMakePresets.json) (включая Windows MSVC PGO `windows-x64-pgo-gen` / `windows-x64-pgo-use` и кроссплатформенные пресеты Dev и Release `kernel-*`) или вспомогательные скрипты ([build/configure.bat](../../build/configure.bat) / [build/configure.sh](../../build/configure.sh)), которые загружают проверенные по SHA-256 архивы WebRTC / статического Qt 6.11.0 / опционального `h265-runtime` из **[cohavora-archive Releases](https://github.com/a980374208/cohavora-archive/releases)**.
- **Быстрые ссылки по платформам**: [Общее ядро](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) · [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) · [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) · [Android](../guides/BUILD.md#android-client--jni-kernel-build) · [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build)
- **Настройка Windows с помощью ИИ**: передайте файл [build/prompts/windows-build-assistant.txt](../../build/prompts/windows-build-assistant.txt) агенту разработки с доступом к терминалу для автоматической проверки VS / CMake / vcpkg и пошаговой сборки.

---

## Документация, инструменты и лицензия

- **[Упаковка и подписанные манифесты обновлений](../guides/PACKAGING.md)** — правила черновиков релизов (Draft-Release) в GitHub Actions для 4 платформ, двухэтапная подпись SignPath и неподписанный режим сообщества, упаковка DEB / `.tar.xz` / APK / AAB / HAP и манифесты обновлений с подписью Ed25519.
- **[Политика подписи кода](../CODE_SIGNING_POLICY.md)** — бесплатная подпись кода предоставлена [SignPath.io](https://signpath.io/), сертификат выдан [SignPath Foundation](https://signpath.org/).
- **[Дизайнер веб-тем](../../web/theme_designer/README.md)** — автономная офлайн-студия динамических тем на WebGL 1/2 и упаковщик `.cohatheme` / `cohatheme1:` (опциональная валидация через Emscripten WASM).
- **[Панель оценки производительности](../../web/perf_score_dashboard/README.md)** — автономная локальная панель производительности без внешних зависимостей с двойной привязкой к PassMark для десктопных клиентов Cohavora (управляет отключёнными по умолчанию whitebox-зондами производительности, атрибуцией CPU по 8 ролям, офлайн-воспроизведением и A/B-сравнением).
- **[Зависимости с открытым исходным кодом и уведомления третьих лиц](../THIRD_PARTY_NOTICES.md)** — полный список сторонних компонентов и примечания по соблюдению условий распространения бинарных файлов.
- **[Лицензия](../../LICENSE)** — собственный исходный код Cohavora распространяется по **лицензии Apache 2.0**.

---

## Участие в разработке

Нашли шероховатость, ошибку совместимости на платформе или полезное улучшение? Смело [открывайте PR](https://github.com/a980374208/Cohavora/pulls) или [создавайте Issue](https://github.com/a980374208/Cohavora/issues)!

- **Небольшие исправления и улучшение UX**: сделайте форк и сразу откройте PR (желательно одно сфокусированное изменение на PR); протестированные PR, созданные с помощью ИИ, также приветствуются.
- **Крупные функции или кроссплатформенные изменения / правки ABI**: сначала откройте Issue, чтобы согласовать направление и избежать переделок (особенно если затрагиваются двойные C11 ABI или контракты общего ядра).
- **Перед слиянием**: пройдите сборку и тесты для целевой платформы (например, `ctest --preset windows-x64`, `ctest --preset ubuntu-x64`, `verifyNoKotlinKernelFallbacks` для Android и `python build/checks/verify_client_contracts.py` для кроссплатформенной проверки ABI / i18n / синхронизации версий / контрактов OHOS и Android); вручную повышать версию не нужно, а авторство оригинального разработчика сохраняется при слиянии.
- **Подробные правила и границы проекта** (единый источник истины в ядре, красные линии E2EE/безопасности, правила MVD UI и ABI) описаны в [CONTRIBUTING.md](../CONTRIBUTING.md).

---

## История звёзд

<a href="https://www.star-history.com/#a980374208/Cohavora&Date">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date&theme=dark" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
   <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
 </picture>
</a>
