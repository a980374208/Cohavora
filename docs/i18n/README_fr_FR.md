<div align="center">

# Cohavora

**Client de visioconférence multiplateforme natif en C++20 et WebRTC et noyau de communication temps réel**

Conçu pour **LiveKit** auto-hébergé et **[cohavora-server](https://github.com/a980374208/cohavora-server)** — sans surcharge Electron, avec un cœur unifié en C++20 pur, une accélération matérielle de bout en bout, un chiffrement E2EE fail-closed par défaut et un assistant de collaboration IA intégré.

[English](../../README.md) · [简体中文](../README_zh_CN.md) · [繁體中文](README_zh_TW.md) · [日本語](README_ja_JP.md) · [Deutsch](README_de_DE.md) · [Español](README_es_ES.md) · [Français](README_fr_FR.md) · [Italiano](README_it_IT.md) · [한국어](README_ko_KR.md)<br/>
[Português (Brasil)](README_pt_BR.md) · [Русский](README_ru_RU.md) · [Türkçe](README_tr_TR.md) · [Polski](README_pl_PL.md) · [Čeština](README_cs_CZ.md) · [العربية](README_ar_SA.md) · [Tiếng Việt](README_vi_VN.md) · [Bahasa Indonesia](README_id_ID.md)

[![Releases](https://img.shields.io/github/v/release/a980374208/Cohavora?include_prereleases&label=Release&color=0969da)](https://github.com/a980374208/Cohavora/releases)
[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](../../LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![Platforms](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#plateformes-et-versions-précompilées)

[Démarrage rapide](#démarrage-rapide-en-3-étapes) · [Comparatif](#cohavora-face-aux-clients-web-electron-et-commerciaux) · [Points forts](#fonctionnalités-clés) · [Architecture](#architecture-du-noyau-partagé) · [Plateformes et versions](#plateformes-et-versions-précompilées) · [Compilation](#compilation-depuis-les-sources) · [Docs et outils](#documentation-outils-et-licence) · [Contribuer](#contribuer)

</div>

---

## Démonstration et aperçus multiplateformes

https://github.com/user-attachments/assets/6aff8962-56ee-42f7-82fc-5b1481c3d747

![Espace de travail multiplateforme Cohavora avec thèmes verre, AI Copilot et sous-titres ASR en direct](../assets/preview-workspace.jpg)
*Aperçu de l'espace de travail multiplateforme : thème verre sombre sur Android, thème verre stellaire sur bureau Windows avec AI Copilot et transcription vocale en direct, et écran d'accueil HarmonyOS NEXT.*

![Vue galerie de plus de 100 flux sur Cohavora avec télémétrie en direct sur Android, Windows et HarmonyOS NEXT](../assets/preview-meeting-telemetry.jpg)
*Aperçu de réunion multiplateforme et de télémétrie en direct : Android, Windows (galerie de 103 participants + Meeting Telemetry Live) et HarmonyOS NEXT.*

---

## Démarrage rapide en 3 étapes

1. **Téléchargez les paquets précompilés** depuis **[Releases](https://github.com/a980374208/Cohavora/releases)** (Windows x64 `.exe`, Ubuntu 22.04+ / 24.04 `.deb` & `.tar.xz`, Android arm64 `.apk`, HarmonyOS NEXT arm64 `.hap`, chacun accompagné de `<artifact>-sha256sums.txt`), ou [compilez depuis les sources](#compilation-depuis-les-sources).
2. **Préparez LiveKit (auto-hébergé ou cloud)** : déployez éventuellement LiveKit + le backend métier avec Docker Compose via [cohavora-server](https://github.com/a980374208/cohavora-server) ([`deployments/docker-compose.yml`](https://github.com/a980374208/cohavora-server/blob/main/deployments/docker-compose.yml)).
3. **Rejoignez une réunion en 30 secondes** : lancez Cohavora → **Accès invité** → **Rejoindre une réunion** → développez **Connexion LiveKit avancée** → collez votre URL `wss://...` et le JWT de salle ([guide](../guides/BUILD.md#joining-your-first-meeting)) ; ou connectez-vous à `cohavora-server` pour profiter des comptes d'entreprise, de l'annuaire d'organisation en arborescence, des réunions planifiées (avec mot de passe), des appels 1-à-1 par notification push et du chiffrement E2EE imposé par salle.

---

## Cohavora face aux clients Web, Electron et commerciaux

| Critère | **Cohavora** | **Clients Navigateur / Electron** (ex. Jitsi Web / applications encapsulées) | **SaaS commerciaux** (ex. Zoom / Teams) |
| --- | --- | --- | --- |
| **Exécution et mémoire** | Natif **C++20 + Qt** (sans Chromium) · ~87 MiB de mémoire privée au repos/stabilisée sous Win11 (~815 MiB et ~1.8% CPU en galerie de plus de 100 flux) | Embarque ou s'exécute dans un moteur de navigateur complet (consommation RAM et CPU généralement plus élevée) | Client propriétaire ; consommation de ressources variable selon la plateforme |
| **Taille de l'installateur / binaire** | Installateur Inno Setup Windows x64 de ~21.5 MiB (`lzma2/ultra64` ; `Cohavora.exe` statique monofichier de ~68 MiB) | Paquets Electron souvent volumineux en version bureau | Variable |
| **Auto-hébergement et confidentialité** | **LiveKit et Cohavora Server auto-hébergés**, E2EE fail-closed (`FrameCryptor`), aucun cloud fournisseur imposé | Dépend du produit (Jitsi prend en charge l'auto-hébergement) | Principalement hébergé dans le cloud, lié au fournisseur |
| **Assistant et collaboration intégrés** | Sous-titres ASR en flux continu, AI Copilot, tableau blanc, contrôle à distance, enregistrement WAV local | Généralement via des greffons ou des bots externes | Souvent en options payantes ou offres entreprise |
| **Cœur partagé multiplateforme** | Noyau C++20 unique sur **Windows / Linux / Android / HarmonyOS** (squelettes Apple réservés) | Partagé via l'interface Web | Bases de code natives/web séparées |

> [!NOTE]
> **Limites connues actuelles**
> - **Windows** : distribue actuellement des installateurs communautaires non signés (`Cohavora-<version>-windows-x64-unsigned-Setup.exe`, générés sur GitHub Actions public ; vérifiez son fichier `-sha256sums.txt` avant exécution) en attendant l'approbation Authenticode de **SignPath Foundation** ; les mises à jour automatiques intégrées appliquent `WinVerifyTrust` et s'activeront dès que la signature publique sera active.
> - **Ubuntu 22.04+ / 24.04** : les paquets `.deb` / `.tar.xz` avec interface complète sont compilés via CI avec Qt 6.11.0 statique ; l'optimisation longue durée sous Linux, l'injection d'entrées distantes côté contrôlé (fail-closed) et le mappage clavier du contrôleur XCB, ainsi que `E2EE Required` sous Linux restent en cours de finalisation.
> - **macOS et iOS** : ne contiennent actuellement que le noyau C++20 pur / la double ABI C11 et des squelettes hôtes (`samples/ios_kernel_host/`) ; aucune interface client complète ni adaptation matérielle pour le moment.

---

## Fonctionnalités clés

- **🚀 Performances natives (zéro Electron)** : C++20 + **Qt 6.11** statique sur Windows et Ubuntu 22.04+/24.04 (thèmes verre dynamiques plein écran QRhi/QSB, opacité des panneaux de 40%–100%, moteurs de rendu DX11 / OpenGL liés statiquement, fenêtres sans bordure DWM sous Windows, repli optionnel vers Qt 5.15 sous Linux), **Jetpack Compose** sur Android et **ArkTS / ArkUI** sur HarmonyOS NEXT.
- **🧠 Noyau C++20 unique et double ABI C11 (v4 / v1)** : `cohavora_kernel_rtc` + `cohavora_business_core` gèrent les sessions WebRTC/LiveKit, la répartition `Session Strand`, la classification des reconnexions/déconnexions, l'E2EE, l'état du tableau blanc et du contrôle à distance, l'autorité de modération, Copilot/ASR et la vérification des mises à jour — exposés via une **double ABI C11** (`cohavora_kernel_c` v4 + `cohavora_business_c` v1), JNI et HarmonyOS NAPI sans aucune machine à états dupliquée par plateforme.
- **🎥 Médias orientés matériel, zéro copie et effets A/V IA** : [compilations WebRTC avec encodeurs matériels](https://github.com/a980374208/webrtc_hardEncoder) personnalisées (NVENC / Intel QSV / AMD AMF / codecs natifs Android et HarmonyOS), publication vidéo 4D unifiée et gouvernance du budget d'encodage matériel concurrent, pipeline D3D11 partagé zéro copie sous Windows (WGC/MF, D3D11VA H.264/H.265/VP9/AV1 avec repli SVC), limitation adaptative du partage d'écran sur image statique multiplateforme (`Active → 3 fps → 1 fps`), débruitage **GTCRN** quantifié INT8 et effets vidéo GPU avec disjoncteur de défauts (segmentation de portrait améliorée, embellissement/remodelage MediaPipe V2, bouclier de confidentialité d'arrière-plan virtuel fail-closed, aperçu en direct en écran scindé sur mobile).
- **🤖 Collaboration IA native et thèmes personnalisés** : sous-titres flottants ASR en continu et traduction en direct (OpenAI Realtime, DashScope, Volcengine SAUC, **Sherpa-ONNX** / **Vosk** hors ligne en option), AI Copilot multimodal avec appels d'outils en réunion et suggestions de suivi partagées, comptes rendus de réunion automatisés, tableau blanc vectoriel multipage, annotation partagée, contrôle à distance, danmaku/sondages, enregistrement WAV local 48 kHz en C++ pur et thèmes verre dynamiques unifiés avec un [Concepteur de thèmes Web](../../web/theme_designer/README.md) hors ligne.
- **🛡️ Sécurité Fail-Closed et mises à jour vérifiées** : chiffrement de salle E2EE fail-closed par défaut (`FrameCryptor`), points de terminaison HTTPS uniquement par défaut, chiffrement d'archive locale `COHARCH2` (`AES-256-GCM` + trousseau système), autorité de modération multiplateforme unifiée, exécution stricte des greffons signés, durcissement binaire par défaut et manifestes de mise à jour signés Ed25519 dans le cœur partagé avec filigranes anti-retour arrière sur les 4 plateformes de publication.
- **🔌 LiveKit autonome ou suite d'entreprise complète** : connectez-vous directement à n'importe quelle salle LiveKit en 30 secondes en mode invité, ou associez-le à [cohavora-server](https://github.com/a980374208/cohavora-server) pour les comptes, l'annuaire en arborescence, les réunions planifiées (avec mots de passe de réunion), les appels 1-à-1 avec réveil par push (FCM / MiPush) et l'E2EE imposé.

<details>
<summary><strong>Plongée technique : architecture, médias et sécurité</strong></summary>

- **Contrats du noyau et de l'ABI** : vues chaudes Direct-Buffer zéro copie `#pragma pack(push, 8)`, événements FlatBuffers `CHV4`, Protobuf `LITE_RUNTIME` + Arena, `yyjson`, `PFFFT`, `mimalloc` en option, garde-fous de contrats statiques (`verifyNoKotlinKernelFallbacks`, `verify_client_contracts.py`) et `ClassifyRoomDisconnect` partagé.
- **Interface bureau et pipeline média** : boîtes de dialogue non bloquantes `WindowModal`, paramètres non modaux à instance unique, endonymes natifs dans les sélecteurs de langue, partage d'écran auto-excluant sur écran pivoté sous Windows, pistes audio système indépendantes, sémantique double visage à 478 points MediaPipe V2, flou sans halo, packs de modèles `mmap` à la demande signés Ed25519, index spatial de tableau blanc STR R-Tree, arbitrage prioritaire des entrées locales en contrôle à distance et filtrage des touches système privilégiées sous Windows, et format `.cohatheme` / `cohatheme1:`.
- **Lignes rouges de sécurité** : option de débogage HTTP à la connexion désactivée par défaut (supprimée de force avec les surcharges `LIVEKIT_UIA_*` en `Release`), historique de réunions chiffré optionnel (désactivé par défaut), autorisation de session explicite pour les outils Copilot de lecture de compte, vérification de signature des greffons (Authenticode sous Windows / Team ID sous macOS / fail-closed sur POSIX non-macOS), protections d'auto-connexion Android `InternalIntentAuth` et HarmonyOS Want externe, blocage d'ouverture directe des pièces jointes dangereuses, masquage des secrets à la compilation et dans les journaux JSON, et durcissement binaire par défaut (`CFG` / `CET` / `ASLR` / `NX` / `RELRO` / `FORTIFY_SOURCE`).
- **Vérification des mises à jour** : signatures de manifeste Ed25519 `UpdateService` + filigranes anti-retour arrière, `WinVerifyTrust` sous Windows + épinglage d'éditeur `"SignPath Foundation"`, DEB Ubuntu 22.04 / 24.04, APK Android et vérification stricte pre-CD des HAP sous HarmonyOS.

</details>

---

## Architecture du noyau partagé

Cohavora isole toute la logique de communication temps réel et de gestion de réunion dans un **noyau en C++20 pur indépendant de l'interface** (`cohavora_kernel_rtc` + `cohavora_business_core`), exposant des **doubles ABI C11** stables (`cohavora_kernel_c` v4 + `cohavora_business_c` v1, ainsi que `cohavora_media_effect_c`) accompagnées des passerelles `cohavora_kernel_jni` et `cohavora_ohos_napi`. Les clients de chaque plateforme gèrent uniquement le rendu d'interface natif ainsi que la capture et l'affichage média du système, sans dupliquer le protocole ni les machines à états de session.

```mermaid
flowchart LR
    A["Callbacks réseau et WebRTC"] --> B["Session Strand (sérialisé)"]
    B --> C["Noyau C++20 (cohavora_kernel_rtc + business_core)"]
    C --> D["C++ direct / Instantanés immuables"]
    D --> E["Clients Qt Windows / Ubuntu"]
    C --> F["Double ABI C11 (v4 / v1) / JNI / NAPI"]
    F --> G["Android / HarmonyOS / Squelettes hôtes"]
```

- **Compilation SDK en noyau pur autonome** : passez `-DCOHAVORA_BUILD_KERNEL_ONLY=ON` (via les préréglages Dev et Release `kernel-*`) pour compiler le noyau C++20 pur et les bibliothèques double ABI C11 sans Qt ; ce mode désactive les exemples CLI même s'ils sont demandés.
- **Exemples CLI** : configurez avec `-DCOHAVORA_BUILD_KERNEL_ONLY=OFF -DCOHAVORA_BUILD_SAMPLES=ON`, puis compilez `simple_room` / `simple_rpc` (et `cohavora_media_broadcaster` sous Windows). Le préréglage de configuration `windows-x64` active les exemples par défaut tandis que son préréglage de compilation cible uniquement `cohavora_app`.
- **Points d'entrée clés** : [ABI C11 du noyau v4](../../src/kernel_c/cohavora_kernel_c.h) · [ABI C11 métier v1](../../src/business_c/cohavora_business_c.h) · [ABI C des effets média](../../src/kernel_c/cohavora_media_effect_c.h) · [Coordinateur de réunion](../../src/core/meeting_coordinator.cpp) · [Passerelle JNI](../../src/kernel_jni/) · [Passerelle NAPI HarmonyOS](../../src/kernel_ohos_napi/) · [Préréglages de compilation du noyau](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios)

---

## Plateformes et versions précompilées

| Plateforme | Statut | Liaison noyau et pile UI | Capacités média et natives | Guide de compilation |
| --- | --- | --- | --- | --- |
| **Windows x64** | **Adapté (bureau complet)** | C++20 direct + Qt 6.11.0 statique (thèmes verre QRhi/QSB, sans bordure DWM, MVD) | Moteurs de rendu intégrés DX11 / OpenGL, décodage zéro copie D3D11VA (H.264/H.265/VP9/AV1), NVENC/QSV/AMF, partage d'écran zéro copie WGC/D3D11 (limitation sur image statique), audio système, contrôle à distance, effets ONNX Runtime et GTCRN | [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) |
| **Ubuntu 22.04+ / 24.04 x64** | **Adapté (bureau complet)** | C++20 direct + Qt 6.11.0 statique (précompilé par défaut, Wayland + XCB ; Qt 5.15.18 hérité en option) (`ubuntu-x64` / `ubuntu-meeting`) | Caméra V4L2, PipeWire ScreenCast sous Wayland + repli de capture X11 native (`XShm`/`XComposite`/`XRandR`, limitation sur image statique), capture audio système PulseAudio, stockage d'identifiants Secret Service, VAAPI/NVENC/QSV en option | [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) |
| **Android (`arm64-v8a`)** | **Adapté (mobile complet)** | `libcohavora_kernel_jni.so` (JNI → Double ABI C11 v4/v1) + Jetpack Compose (API 24–35, alignement de pages 16 KB) + `:plugin-ai-litert` / `:plugin-ai-qnn` / `:plugin-asr` en option | Audio faible latence AAudio, H.264 natif et partage d'écran Surface zéro copie, PiP, partage audio système, réveil FCM/MiPush, thème verre plein écran, MediaPipe V2 et effets en direct en écran scindé, tableau blanc et AI Copilot | [Android](../guides/BUILD.md#android-client--jni-kernel-build) |
| **HarmonyOS NEXT** | **Adapté (multimodule)** | `libcohavora_ohos_napi.so` (NAPI → Double ABI C11 v4/v1) + ArkTS / ArkUI (`API 20 / 6.0.0(20)`, préréglage release STL statique) | Pipeline zéro copie `OHAudio`, `AVCodec`, `OH_NativeBuffer` / `native_vsync` (`arm64-v8a` / `x86_64`), PiP (`typeNode XComponent`), MindSpore Lite et effets en direct en écran scindé, thème verre plein écran, annotation/tableau blanc, outil de mise à jour HAP borné | [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build) |
| **macOS / iOS (`arm64`)** | **Squelette uniquement (pas encore adapté)** | Préréglages noyau pur (Dev et Release) + double ABI C11 (`CohavoraKernelC` / `CohavoraBusinessC`) et squelette hôte ObjC++ (`samples/ios_kernel_host/`) | Modulemaps Swift, ébauches de contrats VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent`, points d'accroche Metal et CoreML+Vision — **pas encore d'interface client complète ni d'adaptation matérielle** | [Notes sur les squelettes](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) |

### Artefacts de version précompilés et sommes de contrôle

| Plateforme | Fichiers publiés | Vérification et remarques | Workflow |
| --- | --- | --- | --- |
| **Windows x64** | `Cohavora-<version>-windows-x64-Setup.exe` (SignPath en deux passes) ou `Cohavora-<version>-windows-x64-unsigned-Setup.exe` | Un fichier `*-sha256sums.txt` par artefact ; archive ZIP portable générable localement via `cpack` | [`windows-release-signpath.yml`](../../.github/workflows/windows-release-signpath.yml) |
| **Ubuntu 22.04+ / 24.04 amd64** | `Cohavora-<version>-Ubuntu22.04-amd64.deb` et `.tar.xz` allégé | Compilé sur la base `ubuntu:22.04` (`GLIBC <= 2.35` / `GLIBCXX <= 3.4.30`), symboles de débogage `.ddeb` séparés, archive VAAPI LGPL optionnelle + `*-sha256sums.txt` | [`linux-release.yml`](../../.github/workflows/linux-release.yml) |
| **Android `arm64-v8a`** | `Cohavora-<version>-android-arm64-release.apk` / `directRelease.apk` signés | `*-sha256sums.txt` ; fichier `.aab` Google Play conservé dans les artefacts du workflow Actions | [`android-release.yml`](../../.github/workflows/android-release.yml) |
| **HarmonyOS NEXT `arm64-v8a`** | `Cohavora-<version>-ohos-arm64-release.hap` signé (`com.cohavora.app`) | `*-sha256sums.txt` ; fichier `.app` AppGallery signé conservé dans les artefacts du workflow Actions | [`harmony-release.yml`](../../.github/workflows/harmony-release.yml) |

---

## Compilation depuis les sources

- **Guide de compilation complet** : [docs/guides/BUILD.md](../guides/BUILD.md) — nécessite **CMake >= 3.28** ; utilise [CMakePresets.json](../../CMakePresets.json) (y compris les préréglages Windows MSVC PGO `windows-x64-pgo-gen` / `windows-x64-pgo-use` et les préréglages multiplateformes Dev et Release `kernel-*`) ou les scripts assistants ([build/configure.bat](../../build/configure.bat) / [build/configure.sh](../../build/configure.sh)) qui téléchargent les archives WebRTC / Qt 6.11.0 statique / `h265-runtime` optionnel vérifiées par SHA-256 depuis **[cohavora-archive Releases](https://github.com/a980374208/cohavora-archive/releases)**.
- **Raccourcis par plateforme** : [Noyau partagé](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) · [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) · [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) · [Android](../guides/BUILD.md#android-client--jni-kernel-build) · [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build)
- **Configuration Windows assistée par IA** : copiez [build/prompts/windows-build-assistant.txt](../../build/prompts/windows-build-assistant.txt) vers un agent de code disposant d'un accès terminal pour inspecter VS / CMake / vcpkg et vous guider automatiquement tout au long de la compilation.

---

## Documentation, outils et licence

- **[Empaquetage et manifestes de mise à jour signés](../guides/PACKAGING.md)** — garde-fous des versions brouillons GitHub Actions sur 4 plateformes, modes SignPath en deux passes et communautaire non signé, empaquetage DEB / `.tar.xz` / APK / AAB / HAP et manifestes de mise à jour signés Ed25519.
- **[Politique de signature de code](../CODE_SIGNING_POLICY.md)** — signature de code gratuite fournie par [SignPath.io](https://signpath.io/), certificat délivré par [SignPath Foundation](https://signpath.org/).
- **[Concepteur de thèmes Web](../../web/theme_designer/README.md)** — studio autonome hors ligne de thèmes dynamiques WebGL 1/2 et outil d'empaquetage `.cohatheme` / `cohatheme1:` (validation WASM Emscripten optionnelle).
- **[Tableau de bord des scores de performance](../../web/perf_score_dashboard/README.md)** — tableau de bord autonome sans dépendance en boucle locale à double ancrage de type PassMark pour les clients bureau Cohavora (pilote les sondes de performance boîte blanche désactivées par défaut, l'attribution CPU sur 8 rôles, la relecture hors ligne et la comparaison A/B).
- **[Dépendances open source et mentions tierces](../THIRD_PARTY_NOTICES.md)** — liste complète des composants tiers et notes de conformité pour la distribution binaire.
- **[Licence](../../LICENSE)** — le code source propre à Cohavora est distribué sous licence **Apache 2.0**.

---

## Contribuer

Vous avez repéré un point perfectible, un bogue de compatibilité plateforme ou une amélioration utile ? N'hésitez pas à [ouvrir une PR](https://github.com/a980374208/Cohavora/pulls) ou à [créer une Issue](https://github.com/a980374208/Cohavora/issues) !

- **Petits correctifs et finitions UX** : faites un fork et ouvrez directement une PR (visez une modification ciblée par PR) ; les PR testées et assistées par IA sont tout aussi bienvenues.
- **Fonctionnalités plus importantes ou changements multiplateformes / d'ABI** : veuillez d'abord ouvrir une Issue pour aligner l'orientation et éviter tout travail redondant (en particulier lorsque les doubles ABI C11 ou les contrats du noyau partagé sont concernés).
- **Avant de fusionner** : validez la compilation et les tests correspondant à votre plateforme cible (par ex. `ctest --preset windows-x64`, `ctest --preset ubuntu-x64`, Android `verifyNoKotlinKernelFallbacks` et `python build/checks/verify_client_contracts.py` pour les vérifications de contrats multiplateformes ABI / i18n / synchronisation de version / OHOS / Android) ; aucune incrémentation manuelle de version n'est nécessaire, et l'attribution de l'auteur d'origine est préservée lors de la fusion.
- **Directives détaillées et limites du projet** (cœur comme source unique de vérité, lignes rouges E2EE/sécurité, règles d'interface MVD et d'ABI) sont documentées dans [CONTRIBUTING.md](../CONTRIBUTING.md).

---

## Historique des étoiles

<a href="https://www.star-history.com/#a980374208/Cohavora&Date">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date&theme=dark" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
   <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
 </picture>
</a>
