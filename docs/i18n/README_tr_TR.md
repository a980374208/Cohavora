<div align="center">

# Cohavora

**C++20 ve WebRTC Tabanlı Yerel Çapraz Platform Video Konferans İstemcisi ve Gerçek Zamanlı İletişim Çekirdeği**

Kendi sunucunuzda barındırılan **LiveKit** ve **[cohavora-server](https://github.com/a980374208/cohavora-server)** için tasarlandı — sıfır Electron yükü, birleşik saf C++20 çekirdek, uçtan uca donanım hızlandırma, varsayılan olarak fail-closed E2EE ve yerleşik yapay zeka iş birliği asistanı.

[English](../../README.md) · [简体中文](../README_zh_CN.md) · [繁體中文](README_zh_TW.md) · [日本語](README_ja_JP.md) · [Deutsch](README_de_DE.md) · [Español](README_es_ES.md) · [Français](README_fr_FR.md) · [Italiano](README_it_IT.md) · [한국어](README_ko_KR.md)<br/>
[Português (Brasil)](README_pt_BR.md) · [Русский](README_ru_RU.md) · [Türkçe](README_tr_TR.md) · [Polski](README_pl_PL.md) · [Čeština](README_cs_CZ.md) · [العربية](README_ar_SA.md) · [Tiếng Việt](README_vi_VN.md) · [Bahasa Indonesia](README_id_ID.md)

[![Releases](https://img.shields.io/github/v/release/a980374208/Cohavora?include_prereleases&label=Release&color=0969da)](https://github.com/a980374208/Cohavora/releases)
[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](../../LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![Platforms](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#platformlar-ve-hazır-sürümler)

[Hızlı Başlangıç](#3-adımda-hızlı-başlangıç) · [Karşılaştırma](#cohavora-vs-web--electron--ticari-çözümler) · [Öne Çıkanlar](#öne-çıkan-özellikler) · [Mimari](#paylaşılan-çekirdek-mimarisi) · [Platformlar ve Sürümler](#platformlar-ve-hazır-sürümler) · [Derleme](#kaynak-koddan-derleme) · [Belgeler ve Araçlar](#belgeler-araçlar-ve-lisans) · [Katkıda Bulunma](#katkıda-bulunma)

</div>

---

## Demo ve Çoklu Platform Önizlemeleri

https://github.com/user-attachments/assets/5efcf4a5-c460-4387-9d48-b630c8916b66

![Cam temaları, AI Copilot ve canlı ASR altyazıları içeren Cohavora çoklu platform çalışma alanı](../assets/preview-workspace.jpg)
*Çoklu platform çalışma alanı önizlemesi: Android koyu cam teması, AI Copilot ve canlı konuşma transkripsiyonu içeren Windows masaüstü yıldız ışığı cam teması ve HarmonyOS NEXT ana ekranı.*

![Android, Windows ve HarmonyOS NEXT genelinde canlı telemetrili Cohavora 100+ akış galeri görünümü](../assets/preview-meeting-telemetry.jpg)
*Canlı çoklu platform toplantı ve telemetri önizlemesi: Android, Windows (103 katılımcılı galeri + Meeting Telemetry Live) ve HarmonyOS NEXT.*

---

## 3 Adımda Hızlı Başlangıç

1. **Önceden derlenmiş paketleri indirin**: **[Releases](https://github.com/a980374208/Cohavora/releases)** sayfasından indirin (Windows x64 `.exe`, Ubuntu 22.04+ / 24.04 `.deb` ve `.tar.xz`, Android arm64 `.apk`, HarmonyOS NEXT arm64 `.hap`; her biri `<artifact>-sha256sums.txt` ile eşleştirilmiştir) veya [kaynak koddan derleyin](#kaynak-koddan-derleme).
2. **LiveKit'i hazırlayın (kendi sunucunuzda veya bulutta)**: İsteğe bağlı olarak [cohavora-server](https://github.com/a980374208/cohavora-server) üzerinden Docker Compose ile LiveKit + iş arka ucunu dağıtın ([`deployments/docker-compose.yml`](https://github.com/a980374208/cohavora-server/blob/main/deployments/docker-compose.yml)).
3. **30 saniyede katılın**: Cohavora'yı başlatın → **Misafir Erişimi** → **Toplantıya Katıl** → **Gelişmiş LiveKit Bağlantısı** bölümünü genişletin → `wss://...` URL'nizi ve oda JWT'nizi yapıştırın ([kılavuz](../guides/BUILD.md#joining-your-first-meeting)); veya kurumsal hesaplar, organizasyon ağacı kişileri, zamanlanmış toplantılar (parolalı), bire bir anlık bildirimli aramalar ve zorunlu oda E2EE'si için `cohavora-server` üzerinde oturum açın.

---

## Cohavora vs. Web / Electron / Ticari Çözümler

| Boyut | **Cohavora** | **Tarayıcı / Electron İstemcileri** (ör. Jitsi Web / sarmalanmış uygulamalar) | **Ticari SaaS** (ör. Zoom / Teams) |
| --- | --- | --- | --- |
| **Çalışma Zamanı ve Bellek** | Yerel **C++20 + Qt** (Chromium yok) · Win11'de boşta/yerleşik durumda ~87 MiB özel bellek (100+ akışlı galeride ~815 MiB ve ~1.8% CPU) | Tam tarayıcı motorunu paketler veya içinde çalışır (genellikle daha yüksek RAM ve CPU ek yükü) | Özel mülk istemci; kaynak kullanımı platforma göre değişir |
| **Yükleyici / İkili Dosya Boyutu** | ~21.5 MiB Windows x64 Inno Setup yükleyicisi (`lzma2/ultra64`; ~68 MiB tek dosyalı statik `Cohavora.exe`) | Masaüstü uygulaması olarak dağıtıldığında genellikle büyük Electron paketleri | Değişken |
| **Kendi Sunucusunda Barındırma ve Gizlilik** | **Kendi sunucunuzda barındırılan LiveKit ve Cohavora Server**, fail-closed E2EE (`FrameCryptor`), zorunlu sağlayıcı bulutu yok | Ürüne bağlıdır (Jitsi kendi sunucusunda barındırmayı destekler) | Çoğunlukla bulut tabanlı, sağlayıcıya bağımlı |
| **Yerleşik Asistan ve İş Birliği** | Akışlı ASR altyazıları, AI Copilot, beyaz tahta, uzaktan kontrol, yerel WAV kaydı | Genellikle eklentiler veya harici botlar | Çoğunlukla ücretli eklentiler / kurumsal katmanlar |
| **Çapraz Platform Paylaşılan Çekirdek** | **Windows / Linux / Android / HarmonyOS** genelinde tek C++20 çekirdek (Apple iskeletleri ayrılmıştır) | Web arayüzü üzerinden paylaşılır | Ayrı yerel/web kod tabanları |

> [!NOTE]
> **Mevcut bilinen sınırlar**
> - **Windows**: **SignPath Foundation** Authenticode onayı beklenirken şu anda imzasız topluluk yükleyicileri dağıtılmaktadır (`Cohavora-<version>-windows-x64-unsigned-Setup.exe`, herkese açık GitHub Actions üzerinde derlenmiştir; çalıştırmadan önce `-sha256sums.txt` dosyasını doğrulayın); uygulama içi otomatik güncellemeler `WinVerifyTrust` denetimi uygular ve herkese açık imzalama etkinleştirildiğinde devreye girer.
> - **Ubuntu 22.04+ / 24.04**: Tam arayüzlü `.deb` / `.tar.xz` paketleri CI üzerinden statik Qt 6.11.0 ile derlenir; Linux uzun süreli kararlılık ayarlaması, kontrol edilen tarafta uzaktan giriş enjeksiyonu (fail-closed) ile XCB kontrolcü klavye eşlemesi ve Linux `E2EE Required` desteği halen geliştirme aşamasındadır.
> - **macOS ve iOS**: Şu anda yalnızca saf C++20 çekirdek / çift C11 ABI ve ana bilgisayar iskeletlerini (`samples/ios_kernel_host/`) içerir; henüz tam istemci arayüzü veya cihaz uyarlaması yoktur.

---

## Öne Çıkan Özellikler

- **🚀 Yerel Performans (Sıfır Electron)**: Windows ve Ubuntu 22.04+/24.04 üzerinde C++20 + statik **Qt 6.11** (QRhi/QSB tam pencere dinamik cam temaları, %40–%100 panel opaklığı, statik bağlantılı DX11 / OpenGL işleyicileri, Windows'ta DWM çerçevesiz pencereler, Linux'ta isteğe bağlı Qt 5.15 geri dönüşü), Android'de **Jetpack Compose** ve HarmonyOS NEXT'te **ArkTS / ArkUI**.
- **🧠 Tek C++20 Çekirdek ve Çift C11 ABI (v4 / v1)**: `cohavora_kernel_rtc` + `cohavora_business_core`; WebRTC/LiveKit oturumlarını, `Session Strand` dağıtımını, yeniden bağlanma/bağlantı kesme sınıflandırmasını, E2EE'yi, beyaz tahta/uzaktan kontrol durumunu, moderasyon yetkisini, Copilot/ASR'yi ve güncelleme doğrulamasını yönetir — yinelenen platform durum makineleri olmadan **Çift C11 ABI** (`cohavora_kernel_c` v4 + `cohavora_business_c` v1), JNI ve HarmonyOS NAPI üzerinden sunulur.
- **🎥 Donanım Öncelikli Medya, Sıfır Kopyalama ve Yapay Zeka A/V Efektleri**: Özel [WebRTC donanım kodlayıcı derlemeleri](https://github.com/a980374208/webrtc_hardEncoder) (NVENC / Intel QSV / AMD AMF / Android ve HarmonyOS yerel kodekleri), birleşik 4B video yayını ve eşzamanlı donanım kodlama bütçesi yönetimi, Windows paylaşımlı D3D11 sıfır kopyalama hattı (WGC/MF, SVC geri dönüşlü D3D11VA H.264/H.265/VP9/AV1), platformlar arası statik kare ekran paylaşımı hız sınırlaması (`Active → 3 fps → 1 fps`), nicemlenmiş INT8 **GTCRN** gürültü giderme ve hata devre kesicili GPU video efektleri (yükseltilmiş portre bölütleme, MediaPipe V2 güzelleştirme/şekillendirme, fail-closed Sanal Arka Plan Gizlilik Kalkanı, mobil bölünmüş ekran canlı önizleme).
- **🤖 Yapay Zeka Doğal İş Birliği ve Özel Temalar**: Akışlı ASR kayan altyazıları ve canlı çeviri (OpenAI Realtime, DashScope, Volcengine SAUC, isteğe bağlı çevrimdışı **Sherpa-ONNX** / **Vosk**), toplantı içi araç çağırma ve paylaşılan takip önerileri sunan çok modlu AI Copilot, otomatik toplantı tutanakları, çok sayfalı vektör beyaz tahta, paylaşımlı açıklama ekleme, uzaktan kontrol, akan yorumlar (danmaku)/anketler, 48 kHz saf C++ WAV yerel kayıt ve çevrimdışı [Web Tema Tasarımcısı](../../web/theme_designer/README.md) ile birleşik dinamik cam temaları.
- **🛡️ Fail-Closed Güvenlik ve Doğrulanmış Güncellemeler**: Varsayılan fail-closed oda E2EE (`FrameCryptor`), varsayılan olarak yalnızca HTTPS uç noktaları, `COHARCH2` (`AES-256-GCM` + OS Keystore) yerel arşiv şifrelemesi, birleşik çapraz platform moderasyon yetkisi, imzalı eklenti zorunluluğu, varsayılan ikili dosya sertleştirme ve tüm 4 sürüm platformunda geri alma korumalı filigranlara sahip paylaşılan çekirdek Ed25519 imzalı güncelleme bildirimleri.
- **🔌 Bağımsız LiveKit veya Tam Kurumsal Paket**: Misafir moduyla 30 saniyede herhangi bir LiveKit odasına doğrudan bağlanın ya da hesaplar, organizasyon ağacı kişileri, zamanlanmış toplantılar (toplantı parolalı), bire bir anlık uyandırma aramaları (FCM / MiPush) ve zorunlu E2EE için [cohavora-server](https://github.com/a980374208/cohavora-server) ile eşleştirin.

<details>
<summary><strong>Mimari, Medya ve Güvenlik Derinlemesine İncelemesi</strong></summary>

- **Çekirdek ve ABI Sözleşmeleri**: `#pragma pack(push, 8)` sıfır kopyalamalı Direct-Buffer sıcak görünümleri, FlatBuffers `CHV4` olayları, Protobuf `LITE_RUNTIME` + Arena, `yyjson`, `PFFFT`, isteğe bağlı `mimalloc`, statik sözleşme kapıları (`verifyNoKotlinKernelFallbacks`, `verify_client_contracts.py`) ve paylaşılan `ClassifyRoomDisconnect`.
- **Masaüstü Arayüz ve Medya Hattı**: Engelleyici olmayan `WindowModal` iletişim kutuları, kipsiz tek örnekli ayarlar, dil seçicilerinde yerel dil endonimleri, Windows'ta döndürülmüş ekranda kendini hariç tutan ekran paylaşımı, bağımsız sistem sesi kanalları, MediaPipe V2 478 noktalı çift yüz semantiği, hale içermeyen bulanıklaştırma, Ed25519 imzalı isteğe bağlı `mmap` model paketleri, STR R-Tree beyaz tahta uzamsal dizini, uzaktan kontrol yerel giriş öncelik tahkimi ve Windows ayrıcalıklı sistem tuşu filtreleme ve `.cohatheme` / `cohatheme1:` biçimi.
- **Güvenlik Kırmızı Çizgileri**: İsteğe bağlı oturum açma HTTP hata ayıklama anahtarı (varsayılan kapalı; `Release` derlemelerinde `LIVEKIT_UIA_*` geçersiz kılmalarıyla birlikte zorunlu olarak çıkarılır), isteğe bağlı şifrelenmiş toplantı geçmişi (varsayılan kapalı), Copilot hesap okuma araçları için açık oturum yetkilendirmesi, eklenti imza denetimleri (Windows Authenticode / macOS Team ID / macOS dışı POSIX üzerinde fail-closed), Android `InternalIntentAuth` ve HarmonyOS harici Want otomatik katılma korumaları, tehlikeli eklerin doğrudan açılmasını engelleme, derleme zamanı ve JSON gizli bilgi günlük sansürleme ve varsayılan ikili dosya sertleştirme (`CFG` / `CET` / `ASLR` / `NX` / `RELRO` / `FORTIFY_SOURCE`).
- **Güncelleme Doğrulaması**: `UpdateService` Ed25519 bildirim imzaları + geri alma korumalı filigranlar, Windows `WinVerifyTrust` + `"SignPath Foundation"` yayımcı sabitleme, Ubuntu 22.04 / 24.04 DEB, Android APK ve HarmonyOS katı ön-CD HAP doğrulaması.

</details>

---

## Paylaşılan Çekirdek Mimarisi

Cohavora, tüm gerçek zamanlı iletişim ve toplantı iş mantığını **arayüzden bağımsız saf bir C++20 çekirdeğe** (`cohavora_kernel_rtc` + `cohavora_business_core`) izole eder; `cohavora_kernel_jni` ve `cohavora_ohos_napi` köprülerinin yanı sıra kararlı **çift C11 ABI** (`cohavora_kernel_c` v4 + `cohavora_business_c` v1 ve `cohavora_media_effect_c`) sunar. Platform istemcileri, protokol veya oturum durum makinelerini çoğaltmadan yalnızca yerel arayüz işlemeyi ve işletim sistemi medya yakalama/sunumunu yönetir.

```mermaid
flowchart LR
    A["Ağ ve WebRTC Geri Çağrıları"] --> B["Session Strand (Serileştirilmiş)"]
    B --> C["C++20 Çekirdek (cohavora_kernel_rtc + business_core)"]
    C --> D["Doğrudan C++ / Değişmez Anlık Görüntüler"]
    D --> E["Windows / Ubuntu Qt İstemcileri"]
    C --> F["Çift C11 ABI (v4 / v1) / JNI / NAPI"]
    F --> G["Android / HarmonyOS / Ana Bilgisayar İskeletleri"]
```

- **Bağımsız saf çekirdek SDK derlemesi**: Qt olmadan saf C++20 çekirdeği ve çift C11 ABI kütüphanelerini derlemek için `-DCOHAVORA_BUILD_KERNEL_ONLY=ON` geçin (Dev ve Release `kernel-*` ön ayarları üzerinden); bu mod istense bile CLI örneklerini devre dışı bırakır.
- **CLI örnekleri**: `-DCOHAVORA_BUILD_KERNEL_ONLY=OFF -DCOHAVORA_BUILD_SAMPLES=ON` ile yapılandırın, ardından `simple_room` / `simple_rpc` (ve Windows'ta `cohavora_media_broadcaster`) hedeflerini derleyin. `windows-x64` yapılandırma ön ayarı örnekleri varsayılan olarak etkinleştirirken, derleme ön ayarı yalnızca `cohavora_app` hedefini derler.
- **Temel giriş noktaları**: [C11 Çekirdek ABI v4](../../src/kernel_c/cohavora_kernel_c.h) · [C11 İş ABI v1](../../src/business_c/cohavora_business_c.h) · [Medya Efektleri C ABI](../../src/kernel_c/cohavora_media_effect_c.h) · [Toplantı Koordinatörü](../../src/core/meeting_coordinator.cpp) · [JNI Köprüsü](../../src/kernel_jni/) · [HarmonyOS NAPI Köprüsü](../../src/kernel_ohos_napi/) · [Çekirdek Derleme Ön Ayarları](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios)

---

## Platformlar ve Hazır Sürümler

| Platform | Durum | Çekirdek Bağlaması ve Arayüz Yığını | Medya ve Yerel Yetenekler | Derleme Kılavuzu |
| --- | --- | --- | --- | --- |
| **Windows x64** | **Uyarlandı (Tam Masaüstü)** | Doğrudan C++20 + statik Qt 6.11.0 (QRhi/QSB cam temaları, DWM çerçevesiz, MVD) | Yerleşik DX11 / OpenGL işleyicileri, D3D11VA sıfır kopyalama kod çözme (H.264/H.265/VP9/AV1), NVENC/QSV/AMF, WGC/D3D11 sıfır kopyalama ekran paylaşımı (statik kare hız sınırlaması), sistem sesi, uzaktan kontrol, ONNX Runtime ve GTCRN efektleri | [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) |
| **Ubuntu 22.04+ / 24.04 x64** | **Uyarlandı (Tam Masaüstü)** | Doğrudan C++20 + statik Qt 6.11.0 (varsayılan hazır derleme, Wayland + XCB; isteğe bağlı eski Qt 5.15.18) (`ubuntu-x64` / `ubuntu-meeting`) | V4L2 kamera, Wayland PipeWire ScreenCast + yerel X11 yakalama geri dönüşü (`XShm`/`XComposite`/`XRandR`, statik kare hız sınırlaması), PulseAudio sistem sesi monitörü, Secret Service kimlik bilgisi deposu, isteğe bağlı VAAPI/NVENC/QSV | [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) |
| **Android (`arm64-v8a`)** | **Uyarlandı (Tam Mobil)** | `libcohavora_kernel_jni.so` (JNI → Çift C11 ABI v4/v1) + Jetpack Compose (API 24–35, 16 KB sayfa hizalı) + isteğe bağlı `:plugin-ai-litert` / `:plugin-ai-qnn` / `:plugin-asr` | AAudio düşük gecikmeli ses, yerel H.264 ve sıfır kopyalama Surface ekran paylaşımı, PiP, sistem sesi paylaşımı, FCM/MiPush uyandırma, tam pencere cam teması, MediaPipe V2 ve bölünmüş ekran canlı efektler, beyaz tahta ve AI Copilot | [Android](../guides/BUILD.md#android-client--jni-kernel-build) |
| **HarmonyOS NEXT** | **Uyarlandı (Çok Modüllü)** | `libcohavora_ohos_napi.so` (NAPI → Çift C11 ABI v4/v1) + ArkTS / ArkUI (`API 20 / 6.0.0(20)`, statik STL sürüm ön ayarı) | `OHAudio`, `AVCodec`, `OH_NativeBuffer` / `native_vsync` sıfır kopyalama hattı (`arm64-v8a` / `x86_64`), PiP (`typeNode XComponent`), MindSpore Lite ve bölünmüş ekran canlı efektler, tam pencere cam teması, açıklama/beyaz tahta, sınırlı HAP güncelleyici | [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build) |
| **macOS / iOS (`arm64`)** | **Yalnızca İskelet (Henüz Uyarlanmadı)** | Saf çekirdek ön ayarları (Dev ve Release) + Çift C11 ABI (`CohavoraKernelC` / `CohavoraBusinessC`) ve ObjC++ ana bilgisayar iskeleti (`samples/ios_kernel_host/`) | Swift modulemap'leri, VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent` sözleşme taslakları, Metal ve CoreML+Vision kancaları — **henüz tam istemci arayüzü veya cihaz uyarlaması yok** | [İskelet Notları](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) |

### Hazır Sürüm Paketleri ve Sağlama Toplamları

| Platform | Sürüm Dosyaları | Doğrulama ve Notlar | İş Akışı |
| --- | --- | --- | --- |
| **Windows x64** | `Cohavora-<version>-windows-x64-Setup.exe` (SignPath iki geçişli) veya `Cohavora-<version>-windows-x64-unsigned-Setup.exe` | Her dosya için `*-sha256sums.txt`; taşınabilir ZIP yerel olarak `cpack` ile oluşturulabilir | [`windows-release-signpath.yml`](../../.github/workflows/windows-release-signpath.yml) |
| **Ubuntu 22.04+ / 24.04 amd64** | `Cohavora-<version>-Ubuntu22.04-amd64.deb` ve ayrıştırılmış `.tar.xz` | `ubuntu:22.04` temelinde derlenmiştir (`GLIBC <= 2.35` / `GLIBCXX <= 3.4.30`), ayrı `.ddeb` hata ayıklama sembolleri, isteğe bağlı LGPL VAAPI arşivi + `*-sha256sums.txt` | [`linux-release.yml`](../../.github/workflows/linux-release.yml) |
| **Android `arm64-v8a`** | İmzalı `Cohavora-<version>-android-arm64-release.apk` / `directRelease.apk` | `*-sha256sums.txt`; Google Play `.aab` dosyası iş akışı Actions yapıtlarında saklanır | [`android-release.yml`](../../.github/workflows/android-release.yml) |
| **HarmonyOS NEXT `arm64-v8a`** | İmzalı `Cohavora-<version>-ohos-arm64-release.hap` (`com.cohavora.app`) | `*-sha256sums.txt`; imzalı AppGallery `.app` dosyası iş akışı Actions yapıtlarında saklanır | [`harmony-release.yml`](../../.github/workflows/harmony-release.yml) |

---

## Kaynak Koddan Derleme

- **Tam Derleme Kılavuzu**: [docs/guides/BUILD.md](../guides/BUILD.md) — **CMake >= 3.28** gerektirir; [CMakePresets.json](../../CMakePresets.json) dosyasını (Windows MSVC PGO `windows-x64-pgo-gen` / `windows-x64-pgo-use` ve çapraz platform Dev ve Release `kernel-*` ön ayarları dahil) veya **[cohavora-archive Releases](https://github.com/a980374208/cohavora-archive/releases)** üzerinden SHA-256 doğrulamalı WebRTC / statik Qt 6.11.0 / isteğe bağlı `h265-runtime` arşivlerini indiren yardımcı betikleri ([build/configure.bat](../../build/configure.bat) / [build/configure.sh](../../build/configure.sh)) kullanır.
- **Platform Kısayolları**: [Paylaşılan Çekirdek](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) · [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) · [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) · [Android](../guides/BUILD.md#android-client--jni-kernel-build) · [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build)
- **Yapay Zeka Destekli Windows Kurulumu**: VS / CMake / vcpkg ortamını incelemek ve derleme adımlarını otomatik olarak yürütmek için [build/prompts/windows-build-assistant.txt](../../build/prompts/windows-build-assistant.txt) dosyasını terminal erişimine sahip bir kodlama ajanına kopyalayın.

---

## Belgeler, Araçlar ve Lisans

- **[Paketleme ve İmzalı Güncelleme Bildirimleri](../guides/PACKAGING.md)** — 4 platformlu GitHub Actions Draft-Release korumaları, SignPath iki geçişli ve imzasız topluluk modları, DEB / `.tar.xz` / APK / AAB / HAP paketleme ve Ed25519 imzalı güncelleme bildirimleri.
- **[Kod İmzalama Politikası](../CODE_SIGNING_POLICY.md)** — Ücretsiz kod imzalama [SignPath.io](https://signpath.io/) tarafından, sertifika ise [SignPath Foundation](https://signpath.org/) tarafından sağlanmaktadır.
- **[Web Tema Tasarımcısı](../../web/theme_designer/README.md)** — Bağımsız çevrimdışı WebGL 1/2 dinamik tema stüdyosu ve `.cohatheme` / `cohatheme1:` paketleyicisi (isteğe bağlı Emscripten WASM doğrulaması).
- **[Performans Skoru Panosu](../../web/perf_score_dashboard/README.md)** — Cohavora masaüstü istemcileri için bağımsız, sıfır bağımlılıklı geri döngü PassMark çift çapalı performans panosu (varsayılan olarak kapalı beyaz kutu performans problarını, 8 rollü CPU ilişkilendirmesini, çevrimdışı yeniden oynatmayı ve A/B farkını kontrol eder).
- **[Açık Kaynak Bağımlılıklar ve Üçüncü Taraf Bildirimleri](../THIRD_PARTY_NOTICES.md)** — Tam üçüncü taraf bileşen listesi ve ikili dağıtım uyumluluk notları.
- **[Lisans](../../LICENSE)** — Cohavora'nın kendi kaynak kodu **Apache 2.0 Lisansı** altında lisanslanmıştır.

---

## Katkıda Bulunma

Pürüzlü bir nokta, platform uyumluluk hatası veya faydalı bir iyileştirme mi buldunuz? Çekinmeden [bir PR açın](https://github.com/a980374208/Cohavora/pulls) veya [bir Issue oluşturun](https://github.com/a980374208/Cohavora/issues)!

- **Küçük Düzeltmeler ve Kullanıcı Deneyimi İyileştirmeleri**: Çatallayın (fork) ve doğrudan PR açın (her PR'da tek bir odaklı değişiklik hedefleyin); test edilmiş, yapay zeka destekli PR'lar da aynı şekilde memnuniyetle karşılanır.
- **Daha Büyük Özellikler veya Çapraz Platform / ABI Değişiklikleri**: Yön üzerinde uzlaşmak ve tekrar iş yapmaktan kaçınmak için lütfen önce bir Issue açın (özellikle çift C11 ABI'lere veya paylaşılan çekirdek sözleşmelerine dokunurken).
- **Birleştirmeden Önce**: Hedef platformunuz için ilgili derleme ve testlerden geçin (ör. `ctest --preset windows-x64`, `ctest --preset ubuntu-x64`, Android `verifyNoKotlinKernelFallbacks` ve çapraz platform ABI / i18n / sürüm senkronizasyonu / OHOS / Android sözleşme kontrolleri için `python build/checks/verify_client_contracts.py`); elle sürüm numarası artırmaya gerek yoktur ve birleştirme sırasında özgün yazar atfı korunur.
- **Ayrıntılı Kılavuzlar ve Proje Sınırları** (tek doğruluk kaynağı çekirdek, E2EE/güvenlik kırmızı çizgileri, MVD arayüz ve ABI kuralları) [CONTRIBUTING.md](../CONTRIBUTING.md) dosyasında belgelenmiştir.

---

## Yıldız Geçmişi

<a href="https://www.star-history.com/#a980374208/Cohavora&Date">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date&theme=dark" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
   <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
 </picture>
</a>
