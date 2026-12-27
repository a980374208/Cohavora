<div align="center">

# Cohavora

**Ứng dụng Hội nghị Truyền hình Đa nền tảng C++20 & WebRTC Nguyên bản và Nhân Giao tiếp Thời gian thực**

Được xây dựng cho **LiveKit** tự lưu trữ và **[cohavora-server](https://github.com/a980374208/cohavora-server)** — không phình to vì Electron, lõi C++20 thuần nhất quán, tăng tốc phần cứng đầu cuối, E2EE mặc định theo cơ chế fail-closed và trợ lý cộng tác AI tích hợp sẵn.

[English](../../README.md) · [简体中文](../README_zh_CN.md) · [繁體中文](README_zh_TW.md) · [日本語](README_ja_JP.md) · [Deutsch](README_de_DE.md) · [Español](README_es_ES.md) · [Français](README_fr_FR.md) · [Italiano](README_it_IT.md) · [한국어](README_ko_KR.md)<br/>
[Português (Brasil)](README_pt_BR.md) · [Русский](README_ru_RU.md) · [Türkçe](README_tr_TR.md) · [Polski](README_pl_PL.md) · [Čeština](README_cs_CZ.md) · [العربية](README_ar_SA.md) · [Tiếng Việt](README_vi_VN.md) · [Bahasa Indonesia](README_id_ID.md)

[![Releases](https://img.shields.io/github/v/release/a980374208/Cohavora?include_prereleases&label=Release&color=0969da)](https://github.com/a980374208/Cohavora/releases)
[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](../../LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![Platforms](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#nền-tảng--bản-phát-hành-dựng-sẵn)

[Bắt đầu nhanh](#bắt-đầu-nhanh-trong-3-bước) · [So sánh](#cohavora-so-với-ứng-dụng-web--electron--thương-mại) · [Điểm nổi bật](#điểm-nổi-bật-chính) · [Kiến trúc](#kiến-trúc-nhân-dùng-chung) · [Nền tảng & Bản phát hành](#nền-tảng--bản-phát-hành-dựng-sẵn) · [Biên dịch](#biên-dịch-từ-mã-nguồn) · [Tài liệu & Công cụ](#tài-liệu-công-cụ--giấy-phép) · [Đóng góp](#đóng-góp)

</div>

---

## Demo & Bản xem trước Đa nền tảng

https://github.com/user-attachments/assets/6aff8962-56ee-42f7-82fc-5b1481c3d747

![Không gian làm việc đa nền tảng Cohavora với giao diện kính, AI Copilot và phụ đề ASR trực tiếp](../assets/preview-workspace.jpg)
*Xem trước không gian làm việc đa nền tảng: giao diện kính tối trên Android, giao diện kính ánh sao trên Windows desktop với AI Copilot & chuyển giọng nói thành văn bản trực tiếp, và màn hình chính HarmonyOS NEXT.*

![Chế độ thư viện hơn 100 luồng của Cohavora kèm dữ liệu đo từ xa trực tiếp trên Android, Windows và HarmonyOS NEXT](../assets/preview-meeting-telemetry.jpg)
*Xem trước cuộc họp & đo từ xa đa nền tảng trực tiếp: Android, Windows (chế độ thư viện 103 người tham gia + Meeting Telemetry Live) và HarmonyOS NEXT.*

---

## Bắt đầu nhanh trong 3 bước

1. **Tải gói dựng sẵn** từ **[Releases](https://github.com/a980374208/Cohavora/releases)** (Windows x64 `.exe`, Ubuntu 22.04+ / 24.04 `.deb` & `.tar.xz`, Android arm64 `.apk`, HarmonyOS NEXT arm64 `.hap`, mỗi gói đi kèm `<artifact>-sha256sums.txt`), hoặc [biên dịch từ mã nguồn](#biên-dịch-từ-mã-nguồn).
2. **Chuẩn bị LiveKit (tự lưu trữ hoặc đám mây)**: tùy chọn triển khai LiveKit + backend nghiệp vụ bằng Docker Compose thông qua [cohavora-server](https://github.com/a980374208/cohavora-server) ([`deployments/docker-compose.yml`](https://github.com/a980374208/cohavora-server/blob/main/deployments/docker-compose.yml)).
3. **Tham gia trong 30 giây**: Khởi chạy Cohavora → **Guest Access** → **Join Meeting** → mở rộng **Advanced LiveKit Connection** → dán URL `wss://...` và JWT phòng của bạn ([hướng dẫn](../guides/BUILD.md#joining-your-first-meeting)); hoặc đăng nhập vào `cohavora-server` để sử dụng tài khoản doanh nghiệp, danh bạ cây tổ chức, cuộc họp đã lên lịch (có mật khẩu), cuộc gọi đẩy 1-1 và E2EE bắt buộc trong phòng.

---

## Cohavora so với Ứng dụng Web / Electron / Thương mại

| Tiêu chí | **Cohavora** | **Trình duyệt / Ứng dụng Electron** (ví dụ: Jitsi Web / ứng dụng đóng gói) | **SaaS Thương mại** (ví dụ: Zoom / Teams) |
| --- | --- | --- | --- |
| **Môi trường chạy & Bộ nhớ** | **C++20 + Qt** nguyên bản (không có Chromium) · ~87 MiB bộ nhớ riêng tư ở trạng thái nghỉ/ổn định trên Win11 (~815 MiB & ~1.8% CPU ở chế độ thư viện 100+ luồng) | Đóng gói hoặc chạy bên trong toàn bộ engine trình duyệt (thường tốn RAM & CPU hơn) | Ứng dụng độc quyền; mức tiêu thụ tài nguyên tùy thuộc từng nền tảng |
| **Kích thước bộ cài / tệp thực thi** | Bộ cài Inno Setup Windows x64 ~21.5 MiB (`lzma2/ultra64`; ~68 MiB tệp đơn tĩnh `Cohavora.exe`) | Thường là các gói Electron dung lượng lớn khi phát hành cho desktop | Khác nhau tùy nền tảng |
| **Tự lưu trữ & Quyền riêng tư** | **Tự lưu trữ LiveKit & Cohavora Server**, E2EE fail-closed (`FrameCryptor`), không ép buộc dùng đám mây nhà cung cấp | Tùy sản phẩm (Jitsi hỗ trợ tự lưu trữ) | Chủ yếu lưu trữ trên đám mây, phụ thuộc nhà cung cấp |
| **Trợ lý & Cộng tác tích hợp sẵn** | Phụ đề ASR theo luồng, AI Copilot, bảng trắng, điều khiển từ xa, ghi âm WAV cục bộ | Thường cần plugin hoặc bot bên ngoài | Thường là tiện ích trả phí / gói doanh nghiệp |
| **Nhân dùng chung đa nền tảng** | Một nhân C++20 duy nhất trên **Windows / Linux / Android / HarmonyOS** (đã chừa sẵn khung cho Apple) | Dùng chung qua Web UI | Mã nguồn native/web tách biệt |

> [!NOTE]
> **Các giới hạn hiện tại đã biết**
> - **Windows**: Hiện phát hành bộ cài cộng đồng chưa ký (`Cohavora-<version>-windows-x64-unsigned-Setup.exe`, được biên dịch trên GitHub Actions công khai; hãy kiểm tra tệp `-sha256sums.txt` trước khi chạy) trong thời gian chờ phê duyệt chứng chỉ Authenticode từ **SignPath Foundation**; tính năng tự động cập nhật trong ứng dụng áp dụng `WinVerifyTrust` và sẽ kích hoạt ngay khi việc ký công khai được bật.
> - **Ubuntu 22.04+ / 24.04**: Các gói `.deb` / `.tar.xz` đầy đủ giao diện được biên dịch qua CI với Qt 6.11.0 tĩnh; việc tinh chỉnh chạy dài hạn trên Linux, chèn thao tác điều khiển từ xa phía bị điều khiển (fail-closed) & ánh xạ bàn phím điều khiển XCB, và `E2EE Required` trên Linux vẫn đang được hoàn thiện.
> - **macOS & iOS**: Hiện chỉ bao gồm nhân C++20 thuần / ABI C11 kép và khung host (`samples/ios_kernel_host/`); chưa có giao diện ứng dụng đầy đủ hoặc thích ứng thiết bị.

---

## Điểm nổi bật chính

- **🚀 Hiệu năng nguyên bản (Không Electron)**: C++20 + **Qt 6.11** tĩnh trên Windows và Ubuntu 22.04+/24.04 (giao diện kính động toàn cửa sổ QRhi/QSB, độ trong suốt bảng 40%–100%, bộ kết xuất DX11 / OpenGL liên kết tĩnh, cửa sổ không viền DWM trên Windows, tùy chọn dự phòng Qt 5.15 trên Linux), **Jetpack Compose** trên Android và **ArkTS / ArkUI** trên HarmonyOS NEXT.
- **🧠 Một nhân C++20 duy nhất & ABI C11 kép (v4 / v1)**: `cohavora_kernel_rtc` + `cohavora_business_core` quản lý phiên WebRTC/LiveKit, điều phối `Session Strand`, phân loại kết nối lại/ngắt kết nối, E2EE, trạng thái bảng trắng/điều khiển từ xa, quyền điều phối, Copilot/ASR và xác minh cập nhật — được xuất qua **ABI C11 kép** (`cohavora_kernel_c` v4 + `cohavora_business_c` v1), JNI và HarmonyOS NAPI mà không trùng lặp máy trạng thái giữa các nền tảng.
- **🎥 Truyền thông ưu tiên phần cứng, Zero-Copy & Hiệu ứng Âm thanh/Hình ảnh AI**: Các bản [dựng bộ mã hóa phần cứng WebRTC](https://github.com/a980374208/webrtc_hardEncoder) tùy chỉnh (NVENC / Intel QSV / AMD AMF / codec nguyên bản Android & HarmonyOS), xuất bản video 4D hợp nhất & quản trị ngân sách mã hóa phần cứng đồng thời, đường ống D3D11 zero-copy dùng chung trên Windows (WGC/MF, D3D11VA H.264/H.265/VP9/AV1 kèm dự phòng SVC), điều tiết khung hình tĩnh khi chia sẻ màn hình đa nền tảng (`Active → 3 fps → 1 fps`), khử nhiễu **GTCRN** lượng tử hóa INT8 và các hiệu ứng video GPU có cơ chế ngắt mạch lỗi (tách nền chân dung nâng cấp, làm đẹp/tạo hình khuôn mặt MediaPipe V2, Lá chắn Quyền riêng tư Nền ảo fail-closed, xem trước trực tiếp chia đôi màn hình trên di động).
- **🤖 Cộng tác AI bản địa & Giao diện tùy biến**: Phụ đề nổi ASR theo luồng & dịch trực tiếp (OpenAI Realtime, DashScope, Volcengine SAUC, tùy chọn ngoại tuyến **Sherpa-ONNX** / **Vosk**), AI Copilot đa phương thức hỗ trợ gọi công cụ trong cuộc họp & gợi ý tiếp theo dùng chung, biên bản cuộc họp tự động, bảng trắng vector nhiều trang, chú thích chia sẻ, điều khiển từ xa, danmaku/bình chọn, ghi âm WAV 48 kHz thuần C++ cục bộ, cùng giao diện kính động thống nhất với trình thiết kế ngoại tuyến [Web Theme Designer](../../web/theme_designer/README.md).
- **🛡️ Bảo mật Fail-Closed & Cập nhật đã xác minh**: E2EE phòng mặc định theo cơ chế fail-closed (`FrameCryptor`), mặc định chỉ dùng điểm cuối HTTPS, mã hóa lưu trữ cục bộ `COHARCH2` (`AES-256-GCM` + OS Keystore), quyền điều phối thống nhất đa nền tảng, bắt buộc plugin có chữ ký, tăng cường bảo mật tệp nhị phân mặc định, và manifest cập nhật ký Ed25519 từ nhân dùng chung kèm dấu chống hạ cấp phiên bản trên cả 4 nền tảng phát hành.
- **🔌 LiveKit độc lập hoặc Bộ giải pháp Doanh nghiệp đầy đủ**: Kết nối trực tiếp tới bất kỳ phòng LiveKit nào trong 30 giây qua chế độ khách, hoặc kết hợp với [cohavora-server](https://github.com/a980374208/cohavora-server) để có tài khoản, danh bạ cây tổ chức, cuộc họp đã lên lịch (có mật khẩu phòng), cuộc gọi đánh thức qua đẩy 1-1 (FCM / MiPush) và E2EE bắt buộc.

<details>
<summary><strong>Phân tích chuyên sâu về Kiến trúc, Truyền thông & Bảo mật</strong></summary>

- **Hợp đồng Nhân & ABI**: Góc nhìn nóng Direct-Buffer zero-copy `#pragma pack(push, 8)`, sự kiện FlatBuffers `CHV4`, Protobuf `LITE_RUNTIME` + Arena, `yyjson`, `PFFFT`, tùy chọn `mimalloc`, các cổng kiểm tra hợp đồng tĩnh (`verifyNoKotlinKernelFallbacks`, `verify_client_contracts.py`) và hàm dùng chung `ClassifyRoomDisconnect`.
- **Giao diện Desktop & Đường ống Truyền thông**: Hộp thoại `WindowModal` không chặn luồng, cửa sổ cài đặt đơn thể không khóa chế độ (modeless single-instance), tên ngôn ngữ bản địa trong bộ chọn ngôn ngữ, chia sẻ màn hình tự loại trừ cửa sổ ứng dụng hỗ trợ màn hình xoay trên Windows, track âm thanh hệ thống độc lập, ngữ nghĩa khuôn mặt kép 478 điểm MediaPipe V2, làm mờ không viền quầng, gói mô hình `mmap` tải theo yêu cầu có chữ ký Ed25519, chỉ mục không gian bảng trắng STR R-Tree, phân xử ưu tiên nhập liệu cục bộ khi điều khiển từ xa & lọc phím hệ thống đặc quyền trên Windows, cùng định dạng `.cohatheme` / `cohatheme1:`.
- **Giới hạn đỏ Bảo mật**: Công tắc gỡ lỗi HTTP đăng nhập tùy chọn (mặc định tắt; bị loại bỏ cưỡng bức cùng các biến ghi đè `LIVEKIT_UIA_*` trong bản `Release`), lịch sử cuộc họp mã hóa tùy chọn (mặc định tắt), cấp quyền phiên rõ ràng cho các công cụ đọc tài khoản của Copilot, kiểm tra chữ ký plugin (Windows Authenticode / macOS Team ID / fail-closed trên POSIX không phải macOS), cơ chế bảo vệ tự động tham gia từ `InternalIntentAuth` trên Android & Want bên ngoài trên HarmonyOS, chặn mở trực tiếp tệp đính kèm nguy hiểm, che giấu bí mật trong nhật ký tại thời điểm biên dịch & JSON, và tăng cường bảo mật nhị phân mặc định (`CFG` / `CET` / `ASLR` / `NX` / `RELRO` / `FORTIFY_SOURCE`).
- **Xác minh Cập nhật**: Chữ ký manifest Ed25519 của `UpdateService` + dấu chống hạ cấp phiên bản, Windows `WinVerifyTrust` + ghim nhà phát hành `"SignPath Foundation"`, gói DEB Ubuntu 22.04 / 24.04, Android APK và xác minh HAP tiền-CD nghiêm ngặt trên HarmonyOS.

</details>

---

## Kiến trúc Nhân dùng chung

Cohavora tách biệt toàn bộ logic giao tiếp thời gian thực và nghiệp vụ cuộc họp vào một **nhân C++20 thuần không phụ thuộc UI** (`cohavora_kernel_rtc` + `cohavora_business_core`), cung cấp **ABI C11 kép** ổn định (`cohavora_kernel_c` v4 + `cohavora_business_c` v1, cùng `cohavora_media_effect_c`) kèm các cầu nối `cohavora_kernel_jni` và `cohavora_ohos_napi`. Ứng dụng trên các nền tảng chỉ xử lý kết xuất UI bản địa và thu/hiển thị truyền thông của hệ điều hành mà không trùng lặp giao thức hay máy trạng thái phiên.

```mermaid
flowchart LR
    A["Callback Mạng & WebRTC"] --> B["Session Strand (Tuần tự hóa)"]
    B --> C["Nhân C++20 (cohavora_kernel_rtc + business_core)"]
    C --> D["C++ Trực tiếp / Ảnh chụp Bất biến"]
    D --> E["Ứng dụng Qt Windows / Ubuntu"]
    C --> F["ABI C11 kép (v4 / v1) / JNI / NAPI"]
    F --> G["Android / HarmonyOS / Khung Host"]
```

- **Bản dựng SDK nhân thuần độc lập**: Truyền `-DCOHAVORA_BUILD_KERNEL_ONLY=ON` (qua các preset `kernel-*` cho Dev & Release) để biên dịch nhân C++20 thuần và các thư viện ABI C11 kép mà không cần Qt; chế độ này tắt các mẫu CLI ngay cả khi được yêu cầu.
- **Mẫu CLI**: Cấu hình với `-DCOHAVORA_BUILD_KERNEL_ONLY=OFF -DCOHAVORA_BUILD_SAMPLES=ON`, sau đó biên dịch `simple_room` / `simple_rpc` (và `cohavora_media_broadcaster` trên Windows). Preset cấu hình `windows-x64` bật sẵn các mẫu theo mặc định trong khi preset biên dịch của nó chỉ nhắm tới `cohavora_app`.
- **Các điểm vào chính**: [C11 Kernel ABI v4](../../src/kernel_c/cohavora_kernel_c.h) · [C11 Business ABI v1](../../src/business_c/cohavora_business_c.h) · [Media Effects C ABI](../../src/kernel_c/cohavora_media_effect_c.h) · [Điều phối cuộc họp](../../src/core/meeting_coordinator.cpp) · [Cầu nối JNI](../../src/kernel_jni/) · [Cầu nối HarmonyOS NAPI](../../src/kernel_ohos_napi/) · [Preset biên dịch Nhân](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios)

---

## Nền tảng & Bản phát hành Dựng sẵn

| Nền tảng | Trạng thái | Liên kết Nhân & Ngăn xếp UI | Khả năng Truyền thông & Bản địa | Hướng dẫn Biên dịch |
| --- | --- | --- | --- | --- |
| **Windows x64** | **Đã thích ứng (Desktop đầy đủ)** | C++20 trực tiếp + Qt 6.11.0 tĩnh (giao diện kính QRhi/QSB, không viền DWM, MVD) | Bộ kết xuất DX11 / OpenGL tích hợp sẵn, giải mã zero-copy D3D11VA (H.264/H.265/VP9/AV1), NVENC/QSV/AMF, chia sẻ màn hình zero-copy WGC/D3D11 (điều tiết khung hình tĩnh), âm thanh hệ thống, điều khiển từ xa, hiệu ứng ONNX Runtime & GTCRN | [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) |
| **Ubuntu 22.04+ / 24.04 x64** | **Đã thích ứng (Desktop đầy đủ)** | C++20 trực tiếp + Qt 6.11.0 tĩnh (mặc định dựng sẵn, Wayland + XCB; tùy chọn Qt 5.15.18 cũ) (`ubuntu-x64` / `ubuntu-meeting`) | Camera V4L2, Wayland PipeWire ScreenCast + dự phòng thu X11 bản địa (`XShm`/`XComposite`/`XRandR`, điều tiết khung hình tĩnh), giám sát âm thanh hệ thống PulseAudio, kho thông tin xác thực Secret Service, tùy chọn VAAPI/NVENC/QSV | [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) |
| **Android (`arm64-v8a`)** | **Đã thích ứng (Di động đầy đủ)** | `libcohavora_kernel_jni.so` (JNI → ABI C11 kép v4/v1) + Jetpack Compose (API 24–35, căn chỉnh trang 16 KB) + tùy chọn `:plugin-ai-litert` / `:plugin-ai-qnn` / `:plugin-asr` | Âm thanh độ trễ thấp AAudio, chia sẻ màn hình Surface zero-copy & H.264 bản địa, PiP, chia sẻ âm thanh hệ thống, đánh thức qua FCM/MiPush, giao diện kính toàn cửa sổ, MediaPipe V2 & hiệu ứng trực tiếp chia đôi màn hình, bảng trắng & AI Copilot | [Android](../guides/BUILD.md#android-client--jni-kernel-build) |
| **HarmonyOS NEXT** | **Đã thích ứng (Đa mô-đun)** | `libcohavora_ohos_napi.so` (NAPI → ABI C11 kép v4/v1) + ArkTS / ArkUI (`API 20 / 6.0.0(20)`, preset phát hành STL tĩnh) | `OHAudio`, `AVCodec`, đường ống zero-copy `OH_NativeBuffer` / `native_vsync` (`arm64-v8a` / `x86_64`), PiP (`typeNode XComponent`), MindSpore Lite & hiệu ứng trực tiếp chia đôi màn hình, giao diện kính toàn cửa sổ, chú thích/bảng trắng, trình cập nhật HAP giới hạn phạm vi | [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build) |
| **macOS / iOS (`arm64`)** | **Chỉ có khung (Chưa thích ứng)** | Các preset nhân thuần (Dev & Release) + ABI C11 kép (`CohavoraKernelC` / `CohavoraBusinessC`) & khung host ObjC++ (`samples/ios_kernel_host/`) | Modulemap Swift, stub hợp đồng VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent`, hook Metal & CoreML+Vision — **chưa có giao diện ứng dụng đầy đủ hoặc thích ứng thiết bị** | [Ghi chú Khung](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) |

### Sản phẩm Phát hành Dựng sẵn & Mã kiểm tra

| Nền tảng | Tệp phát hành | Xác minh & Ghi chú | Quy trình |
| --- | --- | --- | --- |
| **Windows x64** | `Cohavora-<version>-windows-x64-Setup.exe` (SignPath hai lượt) hoặc `Cohavora-<version>-windows-x64-unsigned-Setup.exe` | Tệp `*-sha256sums.txt` cho từng gói; có bản ZIP di động cục bộ qua `cpack` | [`windows-release-signpath.yml`](../../.github/workflows/windows-release-signpath.yml) |
| **Ubuntu 22.04+ / 24.04 amd64** | `Cohavora-<version>-Ubuntu22.04-amd64.deb` & `.tar.xz` đã lược bỏ ký hiệu gỡ lỗi | Biên dịch trên nền `ubuntu:22.04` (`GLIBC <= 2.35` / `GLIBCXX <= 3.4.30`), tách riêng ký hiệu gỡ lỗi `.ddeb`, tùy chọn gói lưu trữ LGPL VAAPI + `*-sha256sums.txt` | [`linux-release.yml`](../../.github/workflows/linux-release.yml) |
| **Android `arm64-v8a`** | `Cohavora-<version>-android-arm64-release.apk` / `directRelease.apk` đã ký | `*-sha256sums.txt`; tệp `.aab` cho Google Play được lưu giữ trong sản phẩm Actions của quy trình | [`android-release.yml`](../../.github/workflows/android-release.yml) |
| **HarmonyOS NEXT `arm64-v8a`** | `Cohavora-<version>-ohos-arm64-release.hap` đã ký (`com.cohavora.app`) | `*-sha256sums.txt`; tệp `.app` cho AppGallery đã ký được lưu giữ trong sản phẩm Actions của quy trình | [`harmony-release.yml`](../../.github/workflows/harmony-release.yml) |

---

## Biên dịch từ Mã nguồn

- **Hướng dẫn Biên dịch Đầy đủ**: [docs/guides/BUILD.md](../guides/BUILD.md) — yêu cầu **CMake >= 3.28**; sử dụng [CMakePresets.json](../../CMakePresets.json) (bao gồm PGO MSVC trên Windows `windows-x64-pgo-gen` / `windows-x64-pgo-use` và các preset `kernel-*` đa nền tảng cho Dev & Release) hoặc các kịch bản hỗ trợ ([build/configure.bat](../../build/configure.bat) / [build/configure.sh](../../build/configure.sh)) tự động tải các gói WebRTC / Qt 6.11.0 tĩnh / `h265-runtime` tùy chọn đã xác minh SHA-256 từ **[cohavora-archive Releases](https://github.com/a980374208/cohavora-archive/releases)**.
- **Lối tắt theo Nền tảng**: [Nhân dùng chung](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) · [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) · [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) · [Android](../guides/BUILD.md#android-client--jni-kernel-build) · [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build)
- **Thiết lập Windows có AI hỗ trợ**: Sao chép [build/prompts/windows-build-assistant.txt](../../build/prompts/windows-build-assistant.txt) cho một tác tử lập trình có quyền truy cập terminal để tự động kiểm tra VS / CMake / vcpkg và hướng dẫn từng bước biên dịch.

---

## Tài liệu, Công cụ & Giấy phép

- **[Đóng gói & Manifest Cập nhật Có chữ ký](../guides/PACKAGING.md)** — Quy định bảo vệ Draft-Release GitHub Actions cho 4 nền tảng, chế độ SignPath hai lượt & chế độ cộng đồng chưa ký, đóng gói DEB / `.tar.xz` / APK / AAB / HAP và manifest cập nhật ký Ed25519.
- **[Chính sách Ký Mã nguồn](../CODE_SIGNING_POLICY.md)** — Dịch vụ ký mã nguồn miễn phí được cung cấp bởi [SignPath.io](https://signpath.io/), chứng chỉ do [SignPath Foundation](https://signpath.org/) cấp.
- **[Web Theme Designer](../../web/theme_designer/README.md)** — Studio thiết kế giao diện động WebGL 1/2 chạy ngoại tuyến độc lập và trình đóng gói `.cohatheme` / `cohatheme1:` (tùy chọn xác thực Emscripten WASM).
- **[Perf Score Dashboard](../../web/perf_score_dashboard/README.md)** — Bảng điều khiển hiệu năng tham chiếu kép PassMark chạy loopback không phụ thuộc bên ngoài dành cho ứng dụng desktop Cohavora (điều khiển các đầu dò hiệu năng hộp trắng mặc định tắt, phân bổ CPU 8 vai trò, phát lại ngoại tuyến & so sánh A/B).
- **[Phụ thuộc Mã nguồn Mở & Thông báo Bên thứ ba](../THIRD_PARTY_NOTICES.md)** — Danh sách đầy đủ các thành phần bên thứ ba và ghi chú tuân thủ phân phối nhị phân.
- **[Giấy phép](../../LICENSE)** — Mã nguồn riêng của Cohavora được cấp phép theo **Giấy phép Apache 2.0**.

---

## Đóng góp

Bạn phát hiện điểm chưa mượt, lỗi tương thích nền tảng hoặc cải tiến hữu ích? Hãy thoải mái [mở một PR](https://github.com/a980374208/Cohavora/pulls) hoặc [tạo một Issue](https://github.com/a980374208/Cohavora/issues)!

- **Sửa lỗi nhỏ & Trau chuốt UX**: Fork và mở PR trực tiếp (hướng tới một thay đổi tập trung cho mỗi PR); các PR đã kiểm thử có AI hỗ trợ cũng luôn được hoan nghênh.
- **Tính năng lớn hơn hoặc Thay đổi Đa nền tảng / ABI**: Vui lòng mở Issue trước để thống nhất định hướng và tránh phải làm lại (đặc biệt khi đụng chạm đến ABI C11 kép hoặc các hợp đồng nhân dùng chung).
- **Trước khi Hợp nhất (Merge)**: Vượt qua bước biên dịch và kiểm thử tương ứng cho nền tảng mục tiêu của bạn (ví dụ: `ctest --preset windows-x64`, `ctest --preset ubuntu-x64`, `verifyNoKotlinKernelFallbacks` trên Android và `python build/checks/verify_client_contracts.py` để kiểm tra hợp đồng ABI đa nền tảng / i18n / đồng bộ phiên bản / OHOS / Android); không cần tăng số phiên bản thủ công và thông tin tác giả gốc được giữ nguyên khi hợp nhất.
- **Hướng dẫn Chi tiết & Ranh giới Dự án** (nhân nguồn chân lý duy nhất, giới hạn đỏ E2EE/bảo mật, quy tắc MVD UI & ABI) được ghi rõ trong [CONTRIBUTING.md](../CONTRIBUTING.md).

---

## Lịch sử Sao (Star History)

<a href="https://www.star-history.com/#a980374208/Cohavora&Date">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date&theme=dark" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
   <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
 </picture>
</a>
