<div align="center">

# Cohavora

**Klien Konferensi Video Lintas Platform dan Kernel Komunikasi Waktu Nyata Native C++20 & WebRTC**

Dibangun untuk **LiveKit** dan **[cohavora-server](https://github.com/a980374208/cohavora-server)** yang di-hosting sendiri — tanpa beban berlebih Electron, inti C++20 murni yang terpadu, akselerasi perangkat keras ujung ke ujung, E2EE *fail-closed* secara default, serta asisten kolaborasi AI bawaan.

[English](../../README.md) · [简体中文](../README_zh_CN.md) · [繁體中文](README_zh_TW.md) · [日本語](README_ja_JP.md) · [Deutsch](README_de_DE.md) · [Español](README_es_ES.md) · [Français](README_fr_FR.md) · [Italiano](README_it_IT.md) · [한국어](README_ko_KR.md)<br/>
[Português (Brasil)](README_pt_BR.md) · [Русский](README_ru_RU.md) · [Türkçe](README_tr_TR.md) · [Polski](README_pl_PL.md) · [Čeština](README_cs_CZ.md) · [العربية](README_ar_SA.md) · [Tiếng Việt](README_vi_VN.md) · [Bahasa Indonesia](README_id_ID.md)

[![Rilis](https://img.shields.io/github/v/release/a980374208/Cohavora?include_prereleases&label=Release&color=0969da)](https://github.com/a980374208/Cohavora/releases)
[![Lisensi: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](../../LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![Platform](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#platform--rilis-prabangun)

[Mulai Cepat](#mulai-cepat-3-langkah) · [Perbandingan](#cohavora-vs-klien-web--electron--komersial) · [Keunggulan](#keunggulan-utama) · [Arsitektur](#arsitektur-kernel-bersama) · [Platform & Rilis](#platform--rilis-prabangun) · [Bangun](#membangun-dari-kode-sumber) · [Dokumentasi & Alat](#dokumentasi-alat--lisensi) · [Berkontribusi](#berkontribusi)

</div>

---

## Demo & Pratinjau Multi-Platform

https://github.com/user-attachments/assets/5efcf4a5-c460-4387-9d48-b630c8916b66

![Ruang kerja multi-platform Cohavora dengan tema kaca, AI Copilot, dan takarir ASR langsung](../assets/preview-workspace.jpg)
*Pratinjau ruang kerja multi-platform: tema kaca gelap Android, tema kaca cahaya bintang desktop Windows dengan AI Copilot & transkripsi ucapan langsung, dan layar beranda HarmonyOS NEXT.*

![Tampilan galeri 100+ aliran Cohavora dengan telemetri langsung di Android, Windows, dan HarmonyOS NEXT](../assets/preview-meeting-telemetry.jpg)
*Pratinjau rapat & telemetri multi-platform langsung: Android, Windows (galeri 103 peserta + Meeting Telemetry Live), dan HarmonyOS NEXT.*

---

## Mulai Cepat 3 Langkah

1. **Unduh paket prabangun** dari **[Rilis](https://github.com/a980374208/Cohavora/releases)** (Windows x64 `.exe`, Ubuntu 22.04+ / 24.04 `.deb` & `.tar.xz`, Android arm64 `.apk`, HarmonyOS NEXT arm64 `.hap`, masing-masing disertai `<artifact>-sha256sums.txt`), atau [bangun dari kode sumber](#membangun-dari-kode-sumber).
2. **Siapkan LiveKit (hosting sendiri atau cloud)**: secara opsional sebarkan LiveKit + backend bisnis dengan Docker Compose melalui [cohavora-server](https://github.com/a980374208/cohavora-server) ([`deployments/docker-compose.yml`](https://github.com/a980374208/cohavora-server/blob/main/deployments/docker-compose.yml)).
3. **Bergabung dalam 30 detik**: Luncurkan Cohavora → **Akses Tamu** → **Gabung Rapat** → perluas **Koneksi LiveKit Lanjutan** → tempel URL `wss://...` dan JWT ruang Anda ([panduan](../guides/BUILD.md#joining-your-first-meeting)); atau masuk ke `cohavora-server` untuk akun perusahaan, kontak struktur organisasi, rapat terjadwal (dengan kata sandi), panggilan push 1-on-1, dan E2EE ruang yang diwajibkan.

---

## Cohavora vs. Klien Web / Electron / Komersial

| Dimensi | **Cohavora** | **Klien Browser / Electron** (mis. Jitsi Web / aplikasi terbungkus) | **SaaS Komersial** (mis. Zoom / Teams) |
| --- | --- | --- | --- |
| **Runtime & Memori** | Native **C++20 + Qt** (tanpa Chromium) · ~87 MiB memori privat saat diam/stabil di Win11 (~815 MiB & ~1.8% CPU pada galeri 100+ aliran) | Membundel atau berjalan di dalam mesin peramban penuh (umumnya konsumsi RAM & CPU lebih tinggi) | Klien proprietari; penggunaan sumber daya bervariasi menurut platform |
| **Ukuran Pemasang / Biner** | ~21.5 MiB pemasang Inno Setup Windows x64 (`lzma2/ultra64`; ~68 MiB berkas tunggal statis `Cohavora.exe`) | Sering berupa bundel Electron berukuran besar saat dirilis sebagai aplikasi desktop | Bervariasi |
| **Hosting Mandiri & Privasi** | **LiveKit & Cohavora Server yang di-hosting sendiri**, E2EE *fail-closed* (`FrameCryptor`), tanpa cloud vendor yang dipaksakan | Bergantung pada produk (Jitsi mendukung hosting sendiri) | Sebagian besar di-hosting di cloud, terkunci pada vendor |
| **Asisten Bawaan & Kolaborasi** | Takarir ASR streaming, AI Copilot, papan tulis, kendali jarak jauh, perekaman WAV lokal | Biasanya berupa plugin atau bot eksternal | Sering menjadi add-on berbayar / paket enterprise |
| **Inti Bersama Lintas Platform** | Inti C++20 tunggal di **Windows / Linux / Android / HarmonyOS** (kerangka Apple dicadangkan) | Berbagi melalui Web UI | Basis kode native/web yang terpisah |

> [!NOTE]
> **Batasan yang diketahui saat ini**
> - **Windows**: Saat ini merilis pemasang komunitas tanpa tanda tangan (`Cohavora-<version>-windows-x64-unsigned-Setup.exe`, dibangun di GitHub Actions publik; verifikasi `-sha256sums.txt`-nya sebelum menjalankan) sementara persetujuan Authenticode **SignPath Foundation** masih diproses; pembaruan otomatis di aplikasi memberlakukan `WinVerifyTrust` dan aktif setelah penandatanganan publik diaktifkan.
> - **Ubuntu 22.04+ / 24.04**: Paket UI penuh `.deb` / `.tar.xz` dibangun melalui CI dengan Qt 6.11.0 statis; penyetelan ketahanan jangka panjang Linux, injeksi input jarak jauh sisi yang dikendalikan (*fail-closed*) & pemetaan keyboard pengontrol XCB, serta `E2EE Required` Linux masih dalam pengembangan.
> - **macOS & iOS**: Saat ini hanya berisi kernel C++20 murni / ABI C11 ganda dan kerangka host (`samples/ios_kernel_host/`); belum ada UI klien penuh atau adaptasi perangkat.

---

## Keunggulan Utama

- **🚀 Performa Native (Tanpa Electron)**: C++20 + **Qt 6.11** statis di Windows dan Ubuntu 22.04+/24.04 (tema kaca dinamis seluruh jendela QRhi/QSB, opasitas panel 40%–100%, perender DX11 / OpenGL tertaut statis, jendela tanpa bingkai DWM di Windows, fallback Qt 5.15 opsional di Linux), **Jetpack Compose** di Android, dan **ArkTS / ArkUI** di HarmonyOS NEXT.
- **🧠 Inti C++20 Tunggal & Dual C11 ABI (v4 / v1)**: `cohavora_kernel_rtc` + `cohavora_business_core` mengelola sesi WebRTC/LiveKit, pengiriman `Session Strand`, klasifikasi sambung ulang/putus koneksi, E2EE, status papan tulis/kendali jarak jauh, otoritas moderasi, Copilot/ASR, dan verifikasi pembaruan — diekspos melalui **Dual C11 ABI** (`cohavora_kernel_c` v4 + `cohavora_business_c` v1), JNI, dan HarmonyOS NAPI tanpa duplikasi mesin status platform.
- **🎥 Media Berorientasi Perangkat Keras, Zero-Copy & Efek A/V AI**: Build kustom [enkoder perangkat keras WebRTC](https://github.com/a980374208/webrtc_hardEncoder) (NVENC / Intel QSV / AMD AMF / kodek native Android & HarmonyOS), tata kelola anggaran publikasi video 4D & enkoding perangkat keras konkuren terpadu, alur zero-copy D3D11 bersama Windows (WGC/MF, D3D11VA H.264/H.265/VP9/AV1 dengan fallback SVC), pembatasan berbagi layar frame statis lintas platform (`Active → 3 fps → 1 fps`), peredam bising **GTCRN** INT8 terkuantisasi, serta efek video GPU dengan pemutus sirkuit kesalahan (segmentasi potret yang ditingkatkan, kecantikan/pembentukan wajah MediaPipe V2, Pelindung Privasi Latar Belakang Virtual *fail-closed*, pratinjau langsung layar terpisah seluler).
- **🤖 Kolaborasi AI-Native & Tema Kustom**: Takarir mengambang ASR streaming & terjemahan langsung (OpenAI Realtime, DashScope, Volcengine SAUC, opsi luring **Sherpa-ONNX** / **Vosk**), AI Copilot multimodal dengan pemanggilan alat di dalam rapat & saran tindak lanjut bersama, notula rapat otomatis, papan tulis vektor multihalaman, anotasi bersama, kendali jarak jauh, danmaku/jajak pendapat, perekaman lokal WAV C++ murni 48 kHz, dan tema kaca dinamis terpadu dengan [Perancang Tema Web](../../web/theme_designer/README.md) luring.
- **🛡️ Keamanan Fail-Closed & Pembaruan Terverifikasi**: E2EE ruang *fail-closed* default (`FrameCryptor`), titik akhir khusus HTTPS secara default, enkripsi arsip lokal `COHARCH2` (`AES-256-GCM` + OS Keystore), otoritas moderasi lintas platform terpadu, penegakan plugin bertanda tangan, pengerasan biner default, dan manifes pembaruan bertanda tangan Ed25519 dari inti bersama dengan marka air anti-rollback di seluruh 4 platform rilis.
- **🔌 LiveKit Mandiri atau Paket Enterprise Penuh**: Terhubung langsung ke ruang LiveKit mana pun dalam 30 detik melalui mode tamu, atau pasangkan dengan [cohavora-server](https://github.com/a980374208/cohavora-server) untuk akun, kontak struktur organisasi, rapat terjadwal (dengan kata sandi rapat), panggilan push-wake 1-on-1 (FCM / MiPush), dan E2EE wajib.

<details>
<summary><strong>Pendalaman Arsitektur, Media & Keamanan</strong></summary>

- **Kontrak Kernel & ABI**: Tampilan panas Direct-Buffer zero-copy `#pragma pack(push, 8)`, peristiwa FlatBuffers `CHV4`, Protobuf `LITE_RUNTIME` + Arena, `yyjson`, `PFFFT`, `mimalloc` opsional, gerbang kontrak statis (`verifyNoKotlinKernelFallbacks`, `verify_client_contracts.py`), dan `ClassifyRoomDisconnect` bersama.
- **UI Desktop & Alur Media**: Dialog `WindowModal` non-pemblokir, pengaturan instans tunggal tanpa modal, endonim bahasa asli di seluruh pemilih bahasa, berbagi layar pengecualian diri untuk layar terrotasi di Windows, trek audio sistem independen, semantik wajah ganda 478 titik MediaPipe V2, buram tanpa halo, paket model `mmap` sesuai permintaan bertanda tangan Ed25519, indeks spasial papan tulis STR R-Tree, arbitrasi prioritas input lokal kendali jarak jauh & penyaringan tombol sistem berhak istimewa Windows, serta format `.cohatheme` / `cohatheme1:`.
- **Garis Merah Keamanan**: Tombol debug HTTP masuk opsional (mati secara default; dihapus paksa bersama override `LIVEKIT_UIA_*` di `Release`), riwayat rapat terenkripsi opsional (mati secara default), otorisasi sesi eksplisit untuk alat baca akun Copilot, pemeriksaan tanda tangan plugin (Windows Authenticode / macOS Team ID / *fail-closed* pada POSIX non-macOS), penjaga gabung otomatis `InternalIntentAuth` Android & Want eksternal HarmonyOS, pemblokiran buka langsung lampiran berbahaya, penyensoran rahasia log waktu kompilasi & JSON, serta pengerasan biner default (`CFG` / `CET` / `ASLR` / `NX` / `RELRO` / `FORTIFY_SOURCE`).
- **Verifikasi Pembaruan**: Tanda tangan manifes Ed25519 `UpdateService` + marka air anti-rollback, `WinVerifyTrust` Windows + penyematan penerbit `"SignPath Foundation"`, verifikasi ketat pra-CD untuk DEB Ubuntu 22.04 / 24.04, APK Android, dan HAP HarmonyOS.

</details>

---

## Arsitektur Kernel Bersama

Cohavora mengisolasi seluruh logika komunikasi waktu nyata dan bisnis rapat ke dalam **kernel C++20 murni yang agnostik terhadap UI** (`cohavora_kernel_rtc` + `cohavora_business_core`), mengekspos **dual C11 ABI** yang stabil (`cohavora_kernel_c` v4 + `cohavora_business_c` v1, ditambah `cohavora_media_effect_c`) beserta jembatan `cohavora_kernel_jni` dan `cohavora_ohos_napi`. Klien platform hanya menangani perenderan UI native dan penangkapan/penyajian media OS tanpa menduplikasi protokol atau mesin status sesi.

```mermaid
flowchart LR
    A["Callback Jaringan & WebRTC"] --> B["Session Strand (Terserialisasi)"]
    B --> C["Kernel C++20 (cohavora_kernel_rtc + business_core)"]
    C --> D["C++ Langsung / Snapshot Imutabel"]
    D --> E["Klien Qt Windows / Ubuntu"]
    C --> F["Dual C11 ABI (v4 / v1) / JNI / NAPI"]
    F --> G["Android / HarmonyOS / Kerangka Host"]
```

- **Build SDK kernel murni mandiri**: Teruskan `-DCOHAVORA_BUILD_KERNEL_ONLY=ON` (melalui preset Dev & Release `kernel-*`) untuk membangun kernel C++20 murni dan pustaka dual C11 ABI tanpa Qt; mode ini menonaktifkan sampel CLI meskipun diminta.
- **Sampel CLI**: Konfigurasikan dengan `-DCOHAVORA_BUILD_KERNEL_ONLY=OFF -DCOHAVORA_BUILD_SAMPLES=ON`, lalu bangun `simple_room` / `simple_rpc` (dan `cohavora_media_broadcaster` di Windows). Preset konfigurasi `windows-x64` mengaktifkan sampel secara default sementara preset build-nya hanya menargetkan `cohavora_app`.
- **Titik masuk utama**: [C11 Kernel ABI v4](../../src/kernel_c/cohavora_kernel_c.h) · [C11 Business ABI v1](../../src/business_c/cohavora_business_c.h) · [Media Effects C ABI](../../src/kernel_c/cohavora_media_effect_c.h) · [Meeting Coordinator](../../src/core/meeting_coordinator.cpp) · [Jembatan JNI](../../src/kernel_jni/) · [Jembatan NAPI HarmonyOS](../../src/kernel_ohos_napi/) · [Preset Build Kernel](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios)

---

## Platform & Rilis Prabangun

| Platform | Status | Pengikatan Kernel & Tumpukan UI | Kemampuan Media & Native | Panduan Build |
| --- | --- | --- | --- | --- |
| **Windows x64** | **Diadaptasi (Desktop Penuh)** | C++20 langsung + Qt 6.11.0 statis (tema kaca QRhi/QSB, tanpa bingkai DWM, MVD) | Perender DX11 / OpenGL bawaan, dekode zero-copy D3D11VA (H.264/H.265/VP9/AV1), NVENC/QSV/AMF, berbagi layar zero-copy WGC/D3D11 (pembatasan frame statis), audio sistem, kendali jarak jauh, efek ONNX Runtime & GTCRN | [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) |
| **Ubuntu 22.04+ / 24.04 x64** | **Diadaptasi (Desktop Penuh)** | C++20 langsung + Qt 6.11.0 statis (bawaan prabangun, Wayland + XCB; opsi Qt 5.15.18 lama) (`ubuntu-x64` / `ubuntu-meeting`) | Kamera V4L2, Wayland PipeWire ScreenCast + fallback penangkapan X11 native (`XShm`/`XComposite`/`XRandR`, pembatasan frame statis), pemantau audio sistem PulseAudio, penyimpanan kredensial Secret Service, opsi VAAPI/NVENC/QSV | [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) |
| **Android (`arm64-v8a`)** | **Diadaptasi (Seluler Penuh)** | `libcohavora_kernel_jni.so` (JNI → Dual C11 ABI v4/v1) + Jetpack Compose (API 24–35, selaras halaman 16 KB) + opsi `:plugin-ai-litert` / `:plugin-ai-qnn` / `:plugin-asr` | Audio latensi rendah AAudio, H.264 native & berbagi layar Surface zero-copy, PiP, berbagi audio sistem, bangun push FCM/MiPush, tema kaca layar penuh, MediaPipe V2 & efek langsung layar terpisah, papan tulis & AI Copilot | [Android](../guides/BUILD.md#android-client--jni-kernel-build) |
| **HarmonyOS NEXT** | **Diadaptasi (Multi-Modul)** | `libcohavora_ohos_napi.so` (NAPI → Dual C11 ABI v4/v1) + ArkTS / ArkUI (`API 20 / 6.0.0(20)`, preset rilis STL statis) | `OHAudio`, `AVCodec`, alur zero-copy `OH_NativeBuffer` / `native_vsync` (`arm64-v8a` / `x86_64`), PiP (`typeNode XComponent`), MindSpore Lite & efek langsung layar terpisah, tema kaca layar penuh, anotasi/papan tulis, pembaru HAP terbatas | [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build) |
| **macOS / iOS (`arm64`)** | **Hanya Kerangka (Belum Diadaptasi)** | Preset kernel murni (Dev & Release) + Dual C11 ABI (`CohavoraKernelC` / `CohavoraBusinessC`) & kerangka host ObjC++ (`samples/ios_kernel_host/`) | Modulemap Swift, stub kontrak VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent`, kait Metal & CoreML+Vision — **belum ada UI klien penuh atau adaptasi perangkat** | [Catatan Kerangka](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) |

### Artifak Rilis Prabangun & Checksum

| Platform | Aset Rilis | Verifikasi & Catatan | Alur Kerja |
| --- | --- | --- | --- |
| **Windows x64** | `Cohavora-<version>-windows-x64-Setup.exe` (SignPath dua tahap) atau `Cohavora-<version>-windows-x64-unsigned-Setup.exe` | `*-sha256sums.txt` per artifak; ZIP portabel tersedia secara lokal melalui `cpack` | [`windows-release-signpath.yml`](../../.github/workflows/windows-release-signpath.yml) |
| **Ubuntu 22.04+ / 24.04 amd64** | `Cohavora-<version>-Ubuntu22.04-amd64.deb` & `.tar.xz` yang dipangkas | Dibangun di basis `ubuntu:22.04` (`GLIBC <= 2.35` / `GLIBCXX <= 3.4.30`), simbol debug `.ddeb` terpisah, arsip LGPL VAAPI opsional + `*-sha256sums.txt` | [`linux-release.yml`](../../.github/workflows/linux-release.yml) |
| **Android `arm64-v8a`** | `Cohavora-<version>-android-arm64-release.apk` / `directRelease.apk` bertanda tangan | `*-sha256sums.txt`; `.aab` Google Play disimpan di artifak alur kerja Actions | [`android-release.yml`](../../.github/workflows/android-release.yml) |
| **HarmonyOS NEXT `arm64-v8a`** | `Cohavora-<version>-ohos-arm64-release.hap` (`com.cohavora.app`) bertanda tangan | `*-sha256sums.txt`; `.app` AppGallery bertanda tangan disimpan di artifak alur kerja Actions | [`harmony-release.yml`](../../.github/workflows/harmony-release.yml) |

---

## Membangun dari Kode Sumber

- **Panduan Build Lengkap**: [docs/guides/BUILD.md](../guides/BUILD.md) — memerlukan **CMake >= 3.28**; menggunakan [CMakePresets.json](../../CMakePresets.json) (termasuk preset Windows MSVC PGO `windows-x64-pgo-gen` / `windows-x64-pgo-use` serta preset Dev & Release `kernel-*` lintas platform) atau skrip pembantu ([build/configure.bat](../../build/configure.bat) / [build/configure.sh](../../build/configure.sh)) yang mengambil arsip WebRTC / Qt 6.11.0 statis / `h265-runtime` opsional terverifikasi SHA-256 dari **[Rilis cohavora-archive](https://github.com/a980374208/cohavora-archive/releases)**.
- **Pintasan Platform**: [Kernel Bersama](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) · [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) · [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) · [Android](../guides/BUILD.md#android-client--jni-kernel-build) · [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build)
- **Penyiapan Windows Berbantuan AI**: Salin [build/prompts/windows-build-assistant.txt](../../build/prompts/windows-build-assistant.txt) ke agen pengodean dengan akses terminal untuk memeriksa VS / CMake / vcpkg dan memandu proses build secara otomatis.

---

## Dokumentasi, Alat & Lisensi

- **[Pemaketan & Manifes Pembaruan Bertanda Tangan](../guides/PACKAGING.md)** — Penjaga Draft-Release GitHub Actions 4 platform, mode komunitas tanpa tanda tangan & SignPath dua tahap, pemaketan DEB / `.tar.xz` / APK / AAB / HAP, serta manifes pembaruan bertanda tangan Ed25519.
- **[Kebijakan Penandatanganan Kode](../CODE_SIGNING_POLICY.md)** — Penandatanganan kode gratis disediakan oleh [SignPath.io](https://signpath.io/), sertifikat oleh [SignPath Foundation](https://signpath.org/).
- **[Perancang Tema Web](../../web/theme_designer/README.md)** — Studio tema dinamis WebGL 1/2 luring mandiri dan pemaket `.cohatheme` / `cohatheme1:` (validasi WASM Emscripten opsional).
- **[Dasbor Skor Performa](../../web/perf_score_dashboard/README.md)** — Dasbor performa jangkar ganda PassMark loopback tanpa dependensi mandiri untuk klien desktop Cohavora (mengontrol probe performa whitebox yang mati secara default, atribusi CPU 8 peran, pemutaran ulang luring & perbandingan A/B).
- **[Dependensi Sumber Terbuka & Pemberitahuan Pihak Ketiga](../THIRD_PARTY_NOTICES.md)** — Daftar lengkap komponen pihak ketiga dan catatan kepatuhan distribusi biner.
- **[Lisensi](../../LICENSE)** — Kode sumber milik Cohavora sendiri dilisensikan di bawah **Apache License 2.0**.

---

## Berkontribusi

Menemukan bagian yang kurang rapi, bug kompatibilitas platform, atau peningkatan yang bermanfaat? Silakan [buka PR](https://github.com/a980374208/Cohavora/pulls) atau [ajukan Issue](https://github.com/a980374208/Cohavora/issues)!

- **Perbaikan Kecil & Penyempurnaan UX**: Fork dan buka PR secara langsung (usahakan satu perubahan terfokus per PR); PR berbantuan AI yang telah diuji sama-sama kami sambut.
- **Fitur Besar atau Perubahan Lintas Platform / ABI**: Harap buka Issue terlebih dahulu untuk menyelaraskan arah dan menghindari pengerjaan ulang (terutama saat menyentuh dual C11 ABI atau kontrak kernel bersama).
- **Sebelum Menggabungkan**: Luluskan build dan pengujian yang relevan untuk platform target Anda (mis. `ctest --preset windows-x64`, `ctest --preset ubuntu-x64`, `verifyNoKotlinKernelFallbacks` Android, dan `python build/checks/verify_client_contracts.py` untuk pemeriksaan kontrak ABI / i18n / sinkronisasi versi / OHOS / Android lintas platform); tidak diperlukan kenaikan versi manual, dan atribusi penulis asli dipertahankan saat penggabungan.
- **Pedoman Terperinci & Batasan Proyek** (inti sumber kebenaran tunggal, garis merah E2EE/keamanan, aturan MVD UI & ABI) didokumentasikan di [CONTRIBUTING.md](../CONTRIBUTING.md).

---

## Riwayat Bintang

<a href="https://www.star-history.com/#a980374208/Cohavora&Date">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date&theme=dark" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
   <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
 </picture>
</a>
