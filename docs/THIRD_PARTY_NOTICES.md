# Open Source Dependencies & Third-Party Notices / 开源依赖与第三方致谢

[English](../README.md) · [简体中文](README_zh_CN.md)

Thank you to the open-source projects and maintainers below. This list covers third-party libraries explicitly introduced or linked by Cohavora through CMake, vcpkg, Git submodules, pinned dependency archives, and Gradle / Hvigor builds; each library is listed once even if referenced across multiple targets.

感谢以下开源项目及其维护者。本清单覆盖本仓库通过 CMake、vcpkg、Git 子模块、固定依赖包及 Gradle / Hvigor **明确引入或链接**的第三方库；同一个库即使通过多个渠道使用，也只列一次。

---

## Real-Time Communication & Core Infrastructure / 实时通信与通用组件

| Project / 项目 | Usage in Cohavora / 在 Cohavora 中的用途 | Upstream / 上游地址 |
| --- | --- | --- |
| WebRTC | Real-time audio/video & media transport; prebuilt SDKs compiled from the hardware-encoder branch / 实时音视频和媒体传输；基于硬件编码分支编译并发布预打包 SDK | [WebRTC](https://webrtc.googlesource.com/src), [Hardware Encoder Source Branch](https://github.com/a980374208/webrtc_hardEncoder), [Prebuilt Archive Releases](https://github.com/a980374208/cohavora-archive/releases), [Windows](../build/prepare/webrtc-package.json), [Ubuntu](../build/prepare/linux-packages.json), [Android arm64](../build/prepare/webrtc-android-arm64-package.json), [HarmonyOS arm64](../build/prepare/webrtc-ohos-arm64-package.json), [HarmonyOS x86_64](../build/prepare/webrtc-ohos-x86_64-package.json) |
| libyuv | Video/audio frame format conversion (bundled with the WebRTC SDK) / 音视频帧格式转换，随 WebRTC SDK 提供 | [libyuv](https://chromium.googlesource.com/libyuv/libyuv) |
| BoringSSL | Cryptography bundled with WebRTC SDK (internal symbols isolated with the `cohavora_bssl` prefix) / WebRTC SDK 随附的加密实现（内部符号使用 `cohavora_bssl` 前缀隔离） | [BoringSSL](https://boringssl.googlesource.com/boringssl) |
| Asio | Async network connections, coroutines, and `Session Strand` serialization / 异步网络连接、协程与 `Session Strand` 串行调度 | [Asio](https://github.com/chriskohlhoff/asio) |
| OpenSSL | TLS / crypto for business APIs, credential handling, and update manifest verification / 业务网络连接、凭据处理与更新清单验签的 TLS／加密支持 | [OpenSSL](https://github.com/openssl/openssl) |
| Protocol Buffers | Code generation & serialization for LiveKit signaling and Cohavora business protocols / LiveKit 信令与业务协议的代码生成和序列化 | [Protocol Buffers](https://github.com/protocolbuffers/protobuf) |
| spdlog | Structured logging infrastructure / 日志基础设施 | [spdlog](https://github.com/gabime/spdlog) |
| zlib | Data and streaming voice packet compression; also used by Qt desktop dependencies / 数据与流式语音报文压缩；也被 Qt 桌面依赖使用 | [zlib](https://github.com/madler/zlib) |
| nlohmann/json | JSON parsing and serialization / JSON 解析与生成 | [nlohmann/json](https://github.com/nlohmann/json) |
| yyjson | High-performance ANSI C JSON parsing and serialization on hot paths / 热路径高性能 C JSON 解析与序列化 | [yyjson](https://github.com/ibireme/yyjson) |
| FlatBuffers | Zero-copy binary event and Kernel C ABI payload serialization / 零拷贝二进制事件与内核 C ABI 载荷序列化 | [FlatBuffers](https://github.com/google/flatbuffers) |
| PFFFT | SIMD fast Fourier transform for real-time audio spectrum analysis and denoising / 实时音频频谱分析与降噪的 SIMD 快速傅里叶变换 | [PFFFT](https://bitbucket.org/jpommier/pffft/) |
| mimalloc | Optional high-performance static allocator and heap trimming on desktop builds / 桌面端可选高性能静态内存分配器与堆收缩支持 | [mimalloc](https://github.com/microsoft/mimalloc) |

---

## Optional Codecs, Audio & Linux System Extensions / 可选编解码、音频与 Linux 系统扩展

Included conditionally depending on the target platform or explicit CMake options / 以下组件按目标平台或显式 CMake 选项引入：

| Project / 项目 | Usage in Cohavora / 在 Cohavora 中的用途 | Upstream / 上游地址 |
| --- | --- | --- |
| x265 | Optional static HEVC encoder in codec SDKs (disabled in default published Windows / Ubuntu v5 packages) / 可选编解码 SDK 随附的静态 HEVC 编码库（当前默认发布的 Windows / Ubuntu v5 包均已关闭内置 GPL `x265`） | [x265](https://bitbucket.org/multicoreware/x265_git) |
| Intel oneVPL | QSV hardware video encoding interface linked in Windows WebRTC v5 ([webrtc-package.json](../build/prepare/webrtc-package.json) / [webrtc-codecs-profile.json](../build/prepare/webrtc-codecs-profile.json)) / Windows WebRTC v5 包链接的 QSV 硬件视频编码接口 | [oneVPL](https://github.com/intel/libvpl) |
| FFmpeg | Minimal LGPLv2.1 optional standalone Windows/Linux HEVC decode runtime (`avcodec-61.dll` + `avutil-59.dll` / `libavcodec.so.61` + `libavutil.so.59`, [h265-runtime-profile.json](../build/prepare/h265-runtime-profile.json), [h265-runtime-linux-profile.json](../build/prepare/h265-runtime-linux-profile.json)) and isolated Linux VAAPI runtime / 最小化 LGPLv2.1 Windows/Linux 可选独立 HEVC 解码运行时及 Linux 隔离 VAAPI 运行时 | [FFmpeg](https://ffmpeg.org/) |
| SoX Resampler (`libsoxr`) | Optional high-quality audio resampling backend enabled via `-DCOHAVORA_ENABLE_LIBSOXR=ON` (defaults to WebRTC `SincResampler`) / 启用 `-DCOHAVORA_ENABLE_LIBSOXR=ON` 时可选链接的高质量音频重采样后端 | [libsoxr](https://sourceforge.net/projects/soxr/) |
| ONNX Runtime | Optional dynamically loaded C ABI inference runtime for desktop video effects (not bundled by default) / 桌面端视频特效可选动态加载的 C ABI 推理运行时（默认不随包内置） | [ONNX Runtime](https://github.com/microsoft/onnxruntime) |
| Sherpa-ONNX / Vosk | Optional dynamically loaded C ABI runtimes for local offline speech recognition (not bundled by default) / 本地离线语音识别可选动态加载的 C ABI 运行时（默认不随包内置） | [Sherpa-ONNX](https://github.com/k2-fsa/sherpa-onnx), [Vosk](https://github.com/alphacep/vosk-api) |
| PipeWire | Wayland screen / window capture in Linux `ubuntu-product` / Linux `ubuntu-product` Wayland 屏幕／窗口共享视频流捕获 | [PipeWire](https://pipewire.org/) |
| PulseAudio (`libpulse`) | System audio capture (compatible with `pipewire-pulse`) and ringtone playback on Linux `ubuntu-product` / Linux `ubuntu-product` 系统音频捕获与呼叫提示音播放 | [PulseAudio](https://www.freedesktop.org/wiki/Software/PulseAudio/) |
| libsecret | Secret Service (GNOME Keyring) credential storage on Linux `ubuntu-product` / Linux `ubuntu-product` 对接桌面 Secret Service 的登录凭据存储 | [libsecret](https://gitlab.gnome.org/GNOME/libsecret) |

---

## Desktop UI & Graphics Stack / 桌面 UI 与图形组件

| Project / 项目 | Usage in Cohavora / 在 Cohavora 中的用途 | Upstream / 上游地址 |
| --- | --- | --- |
| Qt 6.11.0 (Windows / Linux) | Windows, widgets, QRhi/QSB shaders, OpenGL, networking, SVG, translations, and platform integration (Linux `ubuntu-product` also uses static [QtWayland](https://code.qt.io/cgit/qt/qtwayland.git/)) / 窗口、控件、QRhi/QSB 着色器、OpenGL、网络、SVG、翻译与平台集成 | [Qt](https://code.qt.io/cgit/qt/qt5.git) |
| Desktop App Toolkit `lib_crl` | UI thread and async queue dispatching primitives / UI 线程与异步队列调度基础组件 | [lib_crl](https://github.com/desktop-app/lib_crl) |
| Desktop App Toolkit `lib_rpl` | Reactive streams and event handling / 响应式数据流与事件处理 | [lib_rpl](https://github.com/desktop-app/lib_rpl) |
| Desktop App Toolkit `lib_base` | Desktop utilities and platform integration helpers / 桌面基础工具与平台辅助封装 | [lib_base](https://github.com/desktop-app/lib_base) |
| Desktop App Toolkit `lib_ui` | Desktop widget and styling infrastructure / 桌面控件与样式基础设施 | [lib_ui](https://github.com/desktop-app/lib_ui) |
| Microsoft GSL | C++ Guidelines Support Library / C++ 指导原则支持库 | [GSL](https://github.com/microsoft/GSL) |
| range-v3 | C++ range utilities / C++ 范围操作 | [range-v3](https://github.com/ericniebler/range-v3) |
| tl::expected | Expected/error value handling / 结果与错误值处理 | [expected](https://github.com/TartanLlama/expected) |
| LZ4 | Fast compression used by desktop components / 桌面组件使用的快速压缩算法 | [LZ4](https://github.com/lz4/lz4) |
| xxHash | Fast hashing used by desktop components / 桌面组件使用的快速哈希算法 | [xxHash](https://github.com/Cyan4973/xxHash) |
| mozjpeg | JPEG codec used by Qt image plugins / Qt 图像插件使用的 JPEG 编解码库 | [mozjpeg](https://github.com/mozilla/mozjpeg) |
| libwebp | WebP codec used by Qt image plugins and UI assets / Qt 图像插件与界面资源使用的 WebP 编解码库 | [libwebp](https://github.com/webmproject/libwebp) |

Pinned static Qt builds also link [FreeType](https://freetype.org/), [HarfBuzz](https://github.com/harfbuzz/harfbuzz), [libpng](https://github.com/pnggroup/libpng), and [PCRE2](https://github.com/PCRE2Project/pcre2) for font rendering, text shaping, PNG decoding, and regular expressions. For upstream legal notices covering Desktop App Toolkit style generators, see [Desktop App Toolkit Legal](https://github.com/desktop-app/legal).

固定 Qt 静态包还明确链接了 [FreeType](https://freetype.org/)、[HarfBuzz](https://github.com/harfbuzz/harfbuzz)、[libpng](https://github.com/pnggroup/libpng) 和 [PCRE2](https://github.com/PCRE2Project/pcre2)，分别用于字体、文字排版、PNG 图像和正则表达式。仓库内随 Desktop App Toolkit 生成的样式代码，其原项目声明见 [Desktop App Toolkit 法律信息](https://github.com/desktop-app/legal)。

---

## Android Client Components / Android 客户端组件

| Project / 项目 | Usage in Cohavora Android / 在 Cohavora Android 中的用途 | Upstream / 上游地址 |
| --- | --- | --- |
| Android Jetpack (Compose / Material 3 / Navigation / Lifecycle / Activity) | Declarative UI, navigation, lifecycle, PiP, and foreground service hosting / 声明式界面、导航、生命周期与画中画／前台服务宿主集成 | [AndroidX](https://developer.android.com/jetpack/androidx) |
| Kotlin & kotlinx.coroutines | Language and structured async concurrency / 开发语言与异步协程调度 | [Kotlin](https://github.com/JetBrains/kotlin), [kotlinx.coroutines](https://github.com/Kotlin/kotlinx.coroutines) |
| OkHttp | HTTP business APIs and WebSocket transport (tests also use MockWebServer, [JUnit 4](https://junit.org/junit4/), and [JSON-java](https://github.com/stleary/JSON-java)) / 业务 HTTP 请求与 WebSocket 通信 | [OkHttp](https://github.com/square/okhttp) |

---

## Distribution Notice / 分发许可说明

Cohavora's own source code is licensed under the **[Apache License 2.0](../LICENSE)**. Qt, WebRTC, and other third-party dependencies carry their own open-source licenses (including LGPL/GPL/Apache/BSD terms where applicable). Binary distributions containing static Qt, Desktop App Toolkit, or optional codec runtimes (such as `x265`, LGPLv2.1 minimal FFmpeg, or GPL-configured FFmpeg) must comply with the corresponding third-party license and source-disclosure obligations.

本仓库自有源码采用 **[Apache 2.0 许可证](../LICENSE)**。Qt、WebRTC 及其他第三方组件遵循各自开源许可证；编译或分发包含静态 Qt、Desktop App Toolkit 或可选／平台编解码组件（如 `x265`、最小化 LGPLv2.1 FFmpeg 或 GPL 配置的 FFmpeg）的二进制产物时，须同时满足对应第三方许可证的分发与源码披露要求。
