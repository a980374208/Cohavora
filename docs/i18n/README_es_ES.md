<div align="center">

# Cohavora

**Cliente de videoconferencia multiplataforma nativo en C++20 y WebRTC y núcleo de comunicación en tiempo real**

Diseñado para **LiveKit** autoalojado y **[cohavora-server](https://github.com/a980374208/cohavora-server)** — sin sobrecarga de Electron, un núcleo unificado en C++20 puro, aceleración por hardware de extremo a extremo, cifrado E2EE fail-closed por defecto y un asistente de colaboración con IA integrado.

[English](../../README.md) · [简体中文](../README_zh_CN.md) · [繁體中文](README_zh_TW.md) · [日本語](README_ja_JP.md) · [Deutsch](README_de_DE.md) · [Español](README_es_ES.md) · [Français](README_fr_FR.md) · [Italiano](README_it_IT.md) · [한국어](README_ko_KR.md)<br/>
[Português (Brasil)](README_pt_BR.md) · [Русский](README_ru_RU.md) · [Türkçe](README_tr_TR.md) · [Polski](README_pl_PL.md) · [Čeština](README_cs_CZ.md) · [العربية](README_ar_SA.md) · [Tiếng Việt](README_vi_VN.md) · [Bahasa Indonesia](README_id_ID.md)

[![Releases](https://img.shields.io/github/v/release/a980374208/Cohavora?include_prereleases&label=Release&color=0969da)](https://github.com/a980374208/Cohavora/releases)
[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](../../LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![Platforms](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#plataformas-y-versiones-precompiladas)

[Inicio rápido](#inicio-rápido-en-3-pasos) · [Comparativa](#cohavora-frente-a-clientes-web--electron--comerciales) · [Destacados](#características-principales) · [Arquitectura](#arquitectura-del-núcleo-compartido) · [Plataformas y versiones](#plataformas-y-versiones-precompiladas) · [Compilación](#compilación-desde-el-código-fuente) · [Documentación y herramientas](#documentación-herramientas-y-licencia) · [Contribuciones](#contribuciones)

</div>

---

## Demostración y vistas previas multiplataforma

https://github.com/user-attachments/assets/5efcf4a5-c460-4387-9d48-b630c8916b66

![Espacio de trabajo multiplataforma de Cohavora con temas de cristal, AI Copilot y subtítulos ASR en vivo](../assets/preview-workspace.jpg)
*Vista previa del espacio de trabajo multiplataforma: tema de cristal oscuro en Android, tema de cristal estelar en escritorio Windows con AI Copilot y transcripción de voz en vivo, y pantalla de inicio de HarmonyOS NEXT.*

![Vista de galería de más de 100 transmisiones de Cohavora con telemetría en vivo en Android, Windows y HarmonyOS NEXT](../assets/preview-meeting-telemetry.jpg)
*Vista previa de reunión y telemetría multiplataforma en vivo: Android, Windows (galería de 103 participantes + Meeting Telemetry Live) y HarmonyOS NEXT.*

---

## Inicio rápido en 3 pasos

1. **Descarga los paquetes precompilados** desde **[Releases](https://github.com/a980374208/Cohavora/releases)** (Windows x64 `.exe`, Ubuntu 22.04+ / 24.04 `.deb` y `.tar.xz`, Android arm64 `.apk`, HarmonyOS NEXT arm64 `.hap`, cada uno acompañado de `<artifact>-sha256sums.txt`), o [compila desde el código fuente](#compilación-desde-el-código-fuente).
2. **Prepara LiveKit (autoalojado o en la nube)**: opcionalmente despliega LiveKit + el backend de negocio con Docker Compose mediante [cohavora-server](https://github.com/a980374208/cohavora-server) ([`deployments/docker-compose.yml`](https://github.com/a980374208/cohavora-server/blob/main/deployments/docker-compose.yml)).
3. **Únete en 30 segundos**: Abre Cohavora → **Acceso de invitado** → **Unirse a la reunión** → despliega **Conexión LiveKit avanzada** → pega tu URL `wss://...` y el JWT de la sala ([guía](../guides/BUILD.md#joining-your-first-meeting)); o inicia sesión en `cohavora-server` para disponer de cuentas empresariales, contactos del árbol organizativo, reuniones programadas (con contraseña), llamadas 1 a 1 mediante notificación push y E2EE obligatorio por sala.

---

## Cohavora frente a clientes Web / Electron / comerciales

| Dimensión | **Cohavora** | **Clientes de navegador / Electron** (p. ej., Jitsi Web / aplicaciones empaquetadas) | **SaaS comercial** (p. ej., Zoom / Teams) |
| --- | --- | --- | --- |
| **Entorno de ejecución y memoria** | **C++20 + Qt** nativo (sin Chromium) · ~87 MiB de memoria privada en reposo/estable en Win11 (~815 MiB y ~1.8% de CPU en galería de más de 100 transmisiones) | Incluye o se ejecuta dentro de un motor de navegador completo (normalmente mayor sobrecarga de RAM y CPU) | Cliente propietario; el uso de recursos varía según la plataforma |
| **Tamaño del instalador / binario** | Instalador Inno Setup para Windows x64 de ~21.5 MiB (`lzma2/ultra64`; `Cohavora.exe` estático de un solo archivo de ~68 MiB) | A menudo paquetes Electron de gran tamaño cuando se distribuyen como aplicaciones de escritorio | Variable |
| **Autoalojamiento y privacidad** | **LiveKit y Cohavora Server autoalojados**, E2EE fail-closed (`FrameCryptor`), sin nube obligatoria del proveedor | Depende del producto (Jitsi admite autoalojamiento) | Principalmente alojado en la nube, con dependencia del proveedor |
| **Asistente integrado y colaboración** | Subtítulos ASR en streaming, AI Copilot, pizarra, control remoto, grabación WAV local | Normalmente complementos o bots externos | A menudo complementos de pago o planes empresariales |
| **Núcleo compartido multiplataforma** | Núcleo único en C++20 en **Windows / Linux / Android / HarmonyOS** (esqueletos de Apple reservados) | Compartido mediante interfaz web | Bases de código nativas/web separadas |

> [!NOTE]
> **Límites conocidos actuales**
> - **Windows**: Actualmente distribuye instaladores comunitarios sin firmar (`Cohavora-<version>-windows-x64-unsigned-Setup.exe`, compilados en GitHub Actions público; verifica su `-sha256sums.txt` antes de ejecutarlo) mientras está pendiente la aprobación Authenticode de **SignPath Foundation**; las actualizaciones automáticas integradas exigen `WinVerifyTrust` y se activarán en cuanto se habilite la firma pública.
> - **Ubuntu 22.04+ / 24.04**: Los paquetes `.deb` / `.tar.xz` con interfaz completa se compilan mediante CI con Qt 6.11.0 estático; el ajuste de estabilidad prolongada en Linux, la inyección de entrada remota en el lado controlado (fail-closed) y el mapeo de teclado del controlador XCB, así como `E2EE Required` en Linux siguen en desarrollo.
> - **macOS e iOS**: Actualmente solo contienen el núcleo C++20 puro / ABI dual C11 y esqueletos de host (`samples/ios_kernel_host/`); todavía no cuentan con interfaz de cliente completa ni adaptación de dispositivo.

---

## Características principales

- **🚀 Rendimiento nativo (cero Electron)**: C++20 + **Qt 6.11** estático en Windows y Ubuntu 22.04+/24.04 (temas dinámicos de cristal de ventana completa con QRhi/QSB, opacidad de panel del 40% al 100%, renderizadores DX11 / OpenGL enlazados estáticamente, ventanas sin marco DWM en Windows, respaldo opcional de Qt 5.15 en Linux), **Jetpack Compose** en Android y **ArkTS / ArkUI** en HarmonyOS NEXT.
- **🧠 Núcleo único C++20 y ABI dual C11 (v4 / v1)**: `cohavora_kernel_rtc` + `cohavora_business_core` gestionan sesiones WebRTC/LiveKit, el despacho en `Session Strand`, la clasificación de reconexión/desconexión, E2EE, el estado de pizarra/control remoto, la autoridad de moderación, Copilot/ASR y la verificación de actualizaciones — expuestos mediante **ABI dual C11** (`cohavora_kernel_c` v4 + `cohavora_business_c` v1), JNI y HarmonyOS NAPI con cero máquinas de estados duplicadas por plataforma.
- **🎥 Multimedia con prioridad por hardware, copia cero y efectos A/V con IA**: [Compilaciones personalizadas con codificadores por hardware WebRTC](https://github.com/a980374208/webrtc_hardEncoder) (NVENC / Intel QSV / AMD AMF / códecs nativos de Android y HarmonyOS), publicación de vídeo 4D unificada y gobernanza de presupuesto de codificación por hardware concurrente, canalización compartida de copia cero D3D11 en Windows (WGC/MF, D3D11VA H.264/H.265/VP9/AV1 con respaldo SVC), limitación multiplataforma de fotogramas estáticos al compartir pantalla (`Active → 3 fps → 1 fps`), reducción de ruido **GTCRN** cuantizada a INT8 y efectos de vídeo en GPU con disyuntor ante fallos (segmentación de retrato mejorada, belleza/remodelado MediaPipe V2, escudo de privacidad para fondo virtual fail-closed y vista previa en vivo en pantalla dividida en móvil).
- **🤖 Colaboración nativa con IA y temas personalizados**: Subtítulos flotantes ASR en streaming y traducción en vivo (OpenAI Realtime, DashScope, Volcengine SAUC, y opción sin conexión con **Sherpa-ONNX** / **Vosk**), AI Copilot multimodal con llamada a herramientas en reunión y sugerencias de seguimiento compartidas, actas de reunión automatizadas, pizarra vectorial multipágina, anotación compartida, control remoto, danmaku/encuestas, grabación local WAV a 48 kHz en C++ puro y temas dinámicos de cristal unificados con un [Web Theme Designer](../../web/theme_designer/README.md) sin conexión.
- **🛡️ Seguridad fail-closed y actualizaciones verificadas**: E2EE de sala fail-closed por defecto (`FrameCryptor`), puntos finales solo HTTPS por defecto, cifrado de archivo local `COHARCH2` (`AES-256-GCM` + almacén de claves del SO), autoridad de moderación unificada multiplataforma, cumplimiento obligatorio de complementos firmados, endurecimiento binario por defecto y manifiestos de actualización firmados con Ed25519 desde el núcleo compartido con marcas de agua antiretroceso en las 4 plataformas de lanzamiento.
- **🔌 LiveKit independiente o suite empresarial completa**: Conéctate directamente a cualquier sala LiveKit en 30 segundos mediante el modo invitado, o combínalo con [cohavora-server](https://github.com/a980374208/cohavora-server) para cuentas, contactos del árbol organizativo, reuniones programadas (con contraseña de reunión), llamadas 1 a 1 con activación por push (FCM / MiPush) y E2EE obligatorio.

<details>
<summary><strong>Análisis profundo de arquitectura, multimedia y seguridad</strong></summary>

- **Contratos de núcleo y ABI**: Vistas rápidas Direct-Buffer de copia cero `#pragma pack(push, 8)`, eventos FlatBuffers `CHV4`, Protobuf `LITE_RUNTIME` + Arena, `yyjson`, `PFFFT`, `mimalloc` opcional, puertas de contrato estáticas (`verifyNoKotlinKernelFallbacks`, `verify_client_contracts.py`) y `ClassifyRoomDisconnect` compartido.
- **Interfaz de escritorio y canalización multimedia**: Diálogos `WindowModal` no bloqueantes, configuración no modal de instancia única, endónimos nativos en todos los selectores de idioma, compartición de pantalla autoexcluyente en pantallas rotadas de Windows, pistas independientes de audio del sistema, semántica facial dual de 478 puntos de MediaPipe V2, desenfoque sin halos, paquetes de modelos `mmap` bajo demanda firmados con Ed25519, índice espacial de pizarra STR R-Tree, arbitraje de prioridad de entrada local en control remoto y filtrado de teclas privilegiadas del sistema en Windows, y formato `.cohatheme` / `cohatheme1:`.
- **Líneas rojas de seguridad**: Interruptor opcional de depuración HTTP en inicio de sesión (desactivado por defecto; eliminado de forma forzada junto con las anulaciones `LIVEKIT_UIA_*` en `Release`), historial de reuniones cifrado opcional (desactivado por defecto), autorización explícita de sesión para herramientas de lectura de cuentas de Copilot, comprobaciones de firma de complementos (Authenticode en Windows / Team ID en macOS / fail-closed en POSIX distinto de macOS), protecciones `InternalIntentAuth` en Android y contra unión automática por Want externo en HarmonyOS, bloqueo de apertura directa de adjuntos peligrosos, ocultación de secretos en registros en tiempo de compilación y JSON, y endurecimiento binario por defecto (`CFG` / `CET` / `ASLR` / `NX` / `RELRO` / `FORTIFY_SOURCE`).
- **Verificación de actualizaciones**: Firmas Ed25519 en manifiestos de `UpdateService` + marcas de agua antiretroceso, `WinVerifyTrust` en Windows + fijación de editor `"SignPath Foundation"`, y verificación estricta pre-CD para DEB de Ubuntu 22.04 / 24.04, APK de Android y HAP de HarmonyOS.

</details>

---

## Arquitectura del núcleo compartido

Cohavora aísla toda la lógica de comunicación en tiempo real y de negocio de reuniones en un **núcleo en C++20 puro independiente de la interfaz** (`cohavora_kernel_rtc` + `cohavora_business_core`), exponiendo **ABI duales C11** estables (`cohavora_kernel_c` v4 + `cohavora_business_c` v1, además de `cohavora_media_effect_c`) junto con los puentes `cohavora_kernel_jni` y `cohavora_ohos_napi`. Los clientes de plataforma solo gestionan el renderizado nativo de la interfaz y la captura/presentación multimedia del sistema operativo, sin duplicar máquinas de estados de protocolo ni de sesión.

```mermaid
flowchart LR
    A["Callbacks de red y WebRTC"] --> B["Session Strand (serializado)"]
    B --> C["Núcleo C++20 (cohavora_kernel_rtc + business_core)"]
    C --> D["C++ directo / Instantáneas inmutables"]
    D --> E["Clientes Qt de Windows / Ubuntu"]
    C --> F["ABI dual C11 (v4 / v1) / JNI / NAPI"]
    F --> G["Android / HarmonyOS / Esqueletos de host"]
```

- **Compilación independiente del SDK de núcleo puro**: Pasa `-DCOHAVORA_BUILD_KERNEL_ONLY=ON` (mediante los presets `kernel-*` de Dev y Release) para compilar el núcleo en C++20 puro y las bibliotecas de ABI dual C11 sin Qt; este modo desactiva los ejemplos CLI aunque se soliciten.
- **Ejemplos CLI**: Configura con `-DCOHAVORA_BUILD_KERNEL_ONLY=OFF -DCOHAVORA_BUILD_SAMPLES=ON` y luego compila `simple_room` / `simple_rpc` (y `cohavora_media_broadcaster` en Windows). El preset de configuración `windows-x64` activa los ejemplos por defecto, mientras que su preset de compilación apunta únicamente a `cohavora_app`.
- **Puntos de entrada clave**: [ABI C11 del núcleo v4](../../src/kernel_c/cohavora_kernel_c.h) · [ABI C11 de negocio v1](../../src/business_c/cohavora_business_c.h) · [ABI C de efectos multimedia](../../src/kernel_c/cohavora_media_effect_c.h) · [Coordinador de reuniones](../../src/core/meeting_coordinator.cpp) · [Puente JNI](../../src/kernel_jni/) · [Puente NAPI de HarmonyOS](../../src/kernel_ohos_napi/) · [Presets de compilación del núcleo](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios)

---

## Plataformas y versiones precompiladas

| Plataforma | Estado | Enlace al núcleo y pila de interfaz | Capacidades multimedia y nativas | Guía de compilación |
| --- | --- | --- | --- | --- |
| **Windows x64** | **Adaptado (escritorio completo)** | C++20 directo + Qt 6.11.0 estático (temas de cristal QRhi/QSB, sin marco DWM, MVD) | Renderizadores integrados DX11 / OpenGL, decodificación de copia cero D3D11VA (H.264/H.265/VP9/AV1), NVENC/QSV/AMF, compartición de pantalla de copia cero WGC/D3D11 (limitación de fotogramas estáticos), audio del sistema, control remoto, efectos ONNX Runtime y GTCRN | [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) |
| **Ubuntu 22.04+ / 24.04 x64** | **Adaptado (escritorio completo)** | C++20 directo + Qt 6.11.0 estático (precompilado por defecto, Wayland + XCB; Qt 5.15.18 heredado opcional) (`ubuntu-x64` / `ubuntu-meeting`) | Cámara V4L2, Wayland PipeWire ScreenCast + respaldo de captura nativa X11 (`XShm`/`XComposite`/`XRandR`, limitación de fotogramas estáticos), monitor de audio del sistema PulseAudio, almacén de credenciales Secret Service, VAAPI/NVENC/QSV opcional | [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) |
| **Android (`arm64-v8a`)** | **Adaptado (móvil completo)** | `libcohavora_kernel_jni.so` (JNI → ABI dual C11 v4/v1) + Jetpack Compose (API 24–35, alineación de página de 16 KB) + `:plugin-ai-litert` / `:plugin-ai-qnn` / `:plugin-asr` opcionales | Audio de baja latencia AAudio, H.264 nativo y compartición de pantalla Surface de copia cero, PiP, compartición de audio del sistema, activación por FCM/MiPush, tema de cristal de ventana completa, MediaPipe V2 y efectos en vivo en pantalla dividida, pizarra y AI Copilot | [Android](../guides/BUILD.md#android-client--jni-kernel-build) |
| **HarmonyOS NEXT** | **Adaptado (multimódulo)** | `libcohavora_ohos_napi.so` (NAPI → ABI dual C11 v4/v1) + ArkTS / ArkUI (`API 20 / 6.0.0(20)`, preset de lanzamiento STL estático) | `OHAudio`, `AVCodec`, canalización de copia cero `OH_NativeBuffer` / `native_vsync` (`arm64-v8a` / `x86_64`), PiP (`typeNode XComponent`), MindSpore Lite y efectos en vivo en pantalla dividida, tema de cristal de ventana completa, anotación/pizarra, actualizador HAP acotado | [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build) |
| **macOS / iOS (`arm64`)** | **Solo esqueleto (aún no adaptado)** | Presets de núcleo puro (Dev y Release) + ABI dual C11 (`CohavoraKernelC` / `CohavoraBusinessC`) y esqueleto de host ObjC++ (`samples/ios_kernel_host/`) | Modulemaps de Swift, stubs de contrato VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent`, ganchos de Metal y CoreML+Vision — **aún sin interfaz de cliente completa ni adaptación de dispositivo** | [Notas del esqueleto](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) |

### Artefactos de lanzamiento precompilados y sumas de verificación

| Plataforma | Recursos de lanzamiento | Verificación y notas | Flujo de trabajo |
| --- | --- | --- | --- |
| **Windows x64** | `Cohavora-<version>-windows-x64-Setup.exe` (SignPath en dos pasadas) o `Cohavora-<version>-windows-x64-unsigned-Setup.exe` | `*-sha256sums.txt` por artefacto; ZIP portátil disponible localmente mediante `cpack` | [`windows-release-signpath.yml`](../../.github/workflows/windows-release-signpath.yml) |
| **Ubuntu 22.04+ / 24.04 amd64** | `Cohavora-<version>-Ubuntu22.04-amd64.deb` y `.tar.xz` sin símbolos | Compilado sobre base `ubuntu:22.04` (`GLIBC <= 2.35` / `GLIBCXX <= 3.4.30`), símbolos de depuración `.ddeb` separados, archivo VAAPI LGPL opcional + `*-sha256sums.txt` | [`linux-release.yml`](../../.github/workflows/linux-release.yml) |
| **Android `arm64-v8a`** | `Cohavora-<version>-android-arm64-release.apk` / `directRelease.apk` firmados | `*-sha256sums.txt`; `.aab` de Google Play conservado en los artefactos del flujo de trabajo Actions | [`android-release.yml`](../../.github/workflows/android-release.yml) |
| **HarmonyOS NEXT `arm64-v8a`** | `Cohavora-<version>-ohos-arm64-release.hap` firmado (`com.cohavora.app`) | `*-sha256sums.txt`; `.app` firmado de AppGallery conservado en los artefactos del flujo de trabajo Actions | [`harmony-release.yml`](../../.github/workflows/harmony-release.yml) |

---

## Compilación desde el código fuente

- **Guía completa de compilación**: [docs/guides/BUILD.md](../guides/BUILD.md) — requiere **CMake >= 3.28**; utiliza [CMakePresets.json](../../CMakePresets.json) (incluidos Windows MSVC PGO `windows-x64-pgo-gen` / `windows-x64-pgo-use` y los presets multiplataforma `kernel-*` de Dev y Release) o los scripts auxiliares ([build/configure.bat](../../build/configure.bat) / [build/configure.sh](../../build/configure.sh)) que descargan archivos WebRTC / Qt 6.11.0 estático / `h265-runtime` opcional verificados con SHA-256 desde **[cohavora-archive Releases](https://github.com/a980374208/cohavora-archive/releases)**.
- **Accesos directos por plataforma**: [Núcleo compartido](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) · [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) · [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) · [Android](../guides/BUILD.md#android-client--jni-kernel-build) · [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build)
- **Configuración en Windows asistida por IA**: Copia [build/prompts/windows-build-assistant.txt](../../build/prompts/windows-build-assistant.txt) a un agente de programación con acceso a terminal para inspeccionar VS / CMake / vcpkg y guiarte automáticamente por toda la compilación.

---

## Documentación, herramientas y licencia

- **[Empaquetado y manifiestos de actualización firmados](../guides/PACKAGING.md)** — Protecciones de Draft-Release en GitHub Actions para 4 plataformas, modos SignPath en dos pasadas y comunitario sin firmar, empaquetado DEB / `.tar.xz` / APK / AAB / HAP y manifiestos de actualización firmados con Ed25519.
- **[Política de firma de código](../CODE_SIGNING_POLICY.md)** — Firma de código gratuita proporcionada por [SignPath.io](https://signpath.io/), certificado emitido por [SignPath Foundation](https://signpath.org/).
- **[Web Theme Designer](../../web/theme_designer/README.md)** — Estudio independiente sin conexión de temas dinámicos WebGL 1/2 y empaquetador `.cohatheme` / `cohatheme1:` (validación opcional con Emscripten WASM).
- **[Perf Score Dashboard](../../web/perf_score_dashboard/README.md)** — Panel de rendimiento independiente sin dependencias y de doble anclaje tipo PassMark en bucle local para clientes de escritorio Cohavora (controla sondas de rendimiento de caja blanca desactivadas por defecto, atribución de CPU en 8 roles, reproducción sin conexión y comparación A/B).
- **[Dependencias de código abierto y avisos de terceros](../THIRD_PARTY_NOTICES.md)** — Lista completa de componentes de terceros y notas de cumplimiento para distribución binaria.
- **[Licencia](../../LICENSE)** — El código fuente propio de Cohavora se distribuye bajo la **Licencia Apache 2.0**.

---

## Contribuciones

¿Has encontrado algún detalle por pulir, un error de compatibilidad entre plataformas o una mejora útil? ¡No dudes en [abrir un PR](https://github.com/a980374208/Cohavora/pulls) o [crear un Issue](https://github.com/a980374208/Cohavora/issues)!

- **Correcciones pequeñas y mejoras de UX**: Haz un fork y abre un PR directamente (procura centrar cada PR en un cambio concreto); los PR probados y asistidos por IA son igualmente bienvenidos.
- **Funcionalidades mayores o cambios multiplataforma / de ABI**: Abre primero un Issue para alinear el enfoque y evitar retrabajos (especialmente al tocar las ABI duales C11 o los contratos del núcleo compartido).
- **Antes de fusionar**: Supera la compilación y las pruebas pertinentes para tu plataforma objetivo (p. ej. `ctest --preset windows-x64`, `ctest --preset ubuntu-x64`, `verifyNoKotlinKernelFallbacks` en Android y `python build/checks/verify_client_contracts.py` para comprobaciones multiplataforma de ABI / i18n / sincronización de versiones / contratos de OHOS / Android); no hace falta incrementar la versión manualmente y al fusionar se conserva la atribución al autor original.
- **Las directrices detalladas y los límites del proyecto** (núcleo como fuente única de verdad, líneas rojas de E2EE/seguridad, reglas de interfaz MVD y ABI) están documentados en [CONTRIBUTING.md](../CONTRIBUTING.md).

---

## Historial de estrellas

<a href="https://www.star-history.com/#a980374208/Cohavora&Date">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date&theme=dark" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
   <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
 </picture>
</a>
