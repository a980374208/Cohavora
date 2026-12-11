# Cohavora

**基于 C++20 和 WebRTC 的跨平台音视频会议客户端与实时通信内核，对接 LiveKit 实时音视频服务与兼容 OpenMeeting 的业务服务。**

Cohavora 将核心音视频会话、信令重连、数据流／RPC、协作白板模型与业务状态编排沉淀为无 UI 依赖的跨平台纯 C++ 内核（`cohavora_kernel` + `cohavora_business_core`），向上提供 Qt 桌面客户端，并通过双 C11 ABI（`cohavora_kernel_c` + `cohavora_business_c`）和 JNI（`cohavora_kernel_jni`）接入移动端与原生宿主：

- **Windows x64**：完整桌面客户端（C++20 + Qt 5.15.18，DirectX 11／OpenGL 渲染后端）。
- **Ubuntu 24.04 x64**：免子模块的基础会议版（`ubuntu-meeting`），以及共用完整桌面 UI 的开发构建（`ubuntu-x64`，兼容别名 `ubuntu-product`）。
- **Android arm64-v8a（API 24+）**：位于 [android/](android/) 的 Kotlin + Jetpack Compose 多模块客户端（启用 16 KB 页对齐，通过 JNI 直接驱动共享 C++ 内核），另提供最小会话宿主样例（[samples/android_kernel_host/](samples/android_kernel_host/)）与离线布局对比原型（[samples/android_ui_prototypes/](samples/android_ui_prototypes/)）。
- **macOS arm64 / iOS arm64（macOS 13+ / iOS 13+）**：纯 C++ 内核与双 C11 ABI 预设（`kernel-macos-arm64-relwithdebinfo`、`kernel-ios-arm64`、`kernel-ios-arm64-simulator`）及 iOS Objective-C++ 宿主骨架（[samples/ios_kernel_host/](samples/ios_kernel_host/)），供原生 Swift／AppKit／UIKit／Metal 客户端接入（Apple 平台不构建 Qt 桌面端）。

账号登录、日程预约、通讯录与 1v1 呼叫需要兼容 OpenMeeting 的业务服务；只有 LiveKit 服务时，也可以通过 WebSocket 地址和房间访问令牌（JWT）直接入会。

- [开源依赖与致谢](#开源依赖与致谢)
- [主要功能](#主要功能)
- [快速开始](#快速开始)
- [加入第一场会议](#加入第一场会议)
- [开发构建](#开发构建)
- [代码结构](#代码结构)
- [打包应用](#打包应用)
- [常见问题](#常见问题)
- [许可证](#许可证)

## 开源依赖与致谢

感谢以下开源项目及其维护者。清单覆盖本仓库通过 CMake、vcpkg、Git 子模块、固定依赖包和 Gradle **明确引入或链接**的第三方库；同一个库即使通过多个渠道使用，也只列一次。

### 实时通信与通用组件

| 项目 | 在 Cohavora 中的用途 | 上游地址 |
| --- | --- | --- |
| WebRTC | 实时音视频和媒体传输；基于硬件编码分支编译并发布预打包 SDK | [WebRTC](https://webrtc.googlesource.com/src)、[硬编分支与 Release 仓库](https://github.com/a980374208/webrtc_hardEncoder)、[Windows 包元数据](build/prepare/webrtc-package.json)、[Ubuntu 包元数据](build/prepare/linux-packages.json)、[Android 包元数据](build/prepare/webrtc-android-arm64-package.json)、[HarmonyOS arm64 包元数据](build/prepare/webrtc-ohos-arm64-package.json)、[HarmonyOS x86_64 包元数据](build/prepare/webrtc-ohos-x86_64-package.json) |
| libyuv | 音视频帧格式转换，随 WebRTC SDK 提供 | [libyuv](https://chromium.googlesource.com/libyuv/libyuv) |
| BoringSSL | WebRTC SDK 随附的加密实现（内部符号使用 `cohavora_bssl` 前缀隔离） | [BoringSSL](https://boringssl.googlesource.com/boringssl) |
| Asio | 异步网络连接、协程与 Session Strand 串行调度 | [Asio](https://github.com/chriskohlhoff/asio) |
| OpenSSL | 业务网络连接、凭据处理与更新清单验签的 TLS／加密支持 | [OpenSSL](https://github.com/openssl/openssl) |
| Protocol Buffers | LiveKit 信令与业务协议的代码生成和序列化 | [Protocol Buffers](https://github.com/protocolbuffers/protobuf) |
| spdlog | 日志基础设施 | [spdlog](https://github.com/gabime/spdlog) |
| zlib | 数据与流式语音报文压缩；也被 Qt 桌面依赖使用 | [zlib](https://github.com/madler/zlib) |
| nlohmann/json | JSON 解析与生成 | [nlohmann/json](https://github.com/nlohmann/json) |

### 可选编解码、音频与 Linux 系统扩展

以下组件按目标平台或显式 CMake 选项引入：

| 项目 | 在 Cohavora 中的用途 | 上游地址 |
| --- | --- | --- |
| x265 | 可选编解码 SDK 随附的静态 HEVC 编码库（当前默认发布的 Windows / Ubuntu v5 包均已关闭内置 GPL `x265`） | [x265](https://bitbucket.org/multicoreware/x265_git) |
| Intel oneVPL | Windows WebRTC v5 包（[webrtc-package.json](build/prepare/webrtc-package.json)／[webrtc-codecs-profile.json](build/prepare/webrtc-codecs-profile.json)）链接的 QSV 硬件视频编码接口 | [oneVPL](https://github.com/intel/libvpl) |
| FFmpeg | Windows 可选独立 HEVC 解码运行时（[h265-runtime-profile.json](build/prepare/h265-runtime-profile.json)）及 Linux 隔离 VAAPI 运行时 | [FFmpeg](https://ffmpeg.org/) |
| x264 | 随 Windows 可选 HEVC 运行时归档分发的编解码依赖库 | [x264](https://code.videolan.org/videolan/x264) |
| SoX Resampler (`libsoxr`) | 启用 `-DCOHAVORA_ENABLE_LIBSOXR=ON` 时可选链接的高质量音频重采样后端（未启用时使用 WebRTC `SincResampler`） | [libsoxr](https://sourceforge.net/projects/soxr/) |
| PipeWire | Linux `ubuntu-product` Wayland 屏幕／窗口共享视频流捕获 | [PipeWire](https://pipewire.org/) |
| PulseAudio (`libpulse`) | Linux `ubuntu-product` 系统音频捕获（兼容 `pipewire-pulse`）与呼叫提示音播放 | [PulseAudio](https://www.freedesktop.org/wiki/Software/PulseAudio/) |
| libsecret | Linux `ubuntu-product` 对接桌面 Secret Service（GNOME Keyring）的登录凭据存储 | [libsecret](https://gitlab.gnome.org/GNOME/libsecret) |

### 桌面 UI 与图形组件

| 项目 | 在 Cohavora 中的用途 | 上游地址 |
| --- | --- | --- |
| Qt 5.15.18 | 窗口、控件、网络、SVG、翻译与平台集成（Linux `ubuntu-product` 另含同版本静态 [QtWayland](https://code.qt.io/cgit/qt/qtwayland.git/)） | [Qt](https://github.com/qt/qt5) |
| Desktop App Toolkit lib_crl | UI 线程与异步队列调度基础组件 | [lib_crl](https://github.com/desktop-app/lib_crl) |
| Desktop App Toolkit lib_rpl | 响应式数据流与事件处理 | [lib_rpl](https://github.com/desktop-app/lib_rpl) |
| Desktop App Toolkit lib_base | 桌面基础工具与平台辅助封装 | [lib_base](https://github.com/desktop-app/lib_base) |
| Desktop App Toolkit lib_ui | 桌面控件与样式基础设施 | [lib_ui](https://github.com/desktop-app/lib_ui) |
| Microsoft GSL | C++ Guidelines Support Library | [GSL](https://github.com/microsoft/GSL) |
| range-v3 | C++ 范围操作 | [range-v3](https://github.com/ericniebler/range-v3) |
| tl::expected | 结果与错误值处理 | [expected](https://github.com/TartanLlama/expected) |
| LZ4 | 桌面组件使用的快速压缩算法 | [LZ4](https://github.com/lz4/lz4) |
| xxHash | 桌面组件使用的快速哈希算法 | [xxHash](https://github.com/Cyan4973/xxHash) |
| tg_angle / ANGLE | Windows Qt 桌面的 OpenGL ES／EGL 适配 | [tg_angle](https://github.com/desktop-app/tg_angle) |
| mozjpeg | Qt 图像插件使用的 JPEG 编解码库 | [mozjpeg](https://github.com/mozilla/mozjpeg) |
| libwebp | Qt 图像插件与界面资源使用的 WebP 编解码库 | [libwebp](https://github.com/webmproject/libwebp) |

固定 Qt 静态包还明确链接了 [FreeType](https://freetype.org/)、[HarfBuzz](https://github.com/harfbuzz/harfbuzz)、[libpng](https://github.com/pnggroup/libpng) 和 [PCRE2](https://github.com/PCRE2Project/pcre2)，分别用于字体、文字排版、PNG 图像和正则表达式。仓库内随 Desktop App Toolkit 生成的样式代码，其原项目声明见 [Desktop App Toolkit 法律信息](https://github.com/desktop-app/legal)。

### Android 客户端组件

| 项目 | 在 Cohavora Android 中的用途 | 上游地址 |
| --- | --- | --- |
| Android Jetpack（Compose / Material 3 / Navigation / Lifecycle / Activity） | Android 声明式界面、导航、生命周期与画中画／前台服务宿主集成 | [AndroidX](https://developer.android.com/jetpack/androidx) |
| Kotlin & kotlinx.coroutines | Android 客户端开发语言与异步协程调度 | [Kotlin](https://github.com/JetBrains/kotlin)、[kotlinx.coroutines](https://github.com/Kotlin/kotlinx.coroutines) |
| OkHttp | Android 端 HTTP 业务请求与 WebSocket 通信（测试另使用 MockWebServer、[JUnit 4](https://junit.org/junit4/) 与 [JSON-java](https://github.com/stleary/JSON-java)） | [OkHttp](https://github.com/square/okhttp) |

Qt、WebRTC 及其他依赖自身还可能包含传递依赖，实际分发时应以对应版本附带的许可证和声明为准。

## 主要功能

下表描述 **Windows 完整桌面客户端**。其他平台的能力范围如下：

- **Ubuntu 基础会议版（`ubuntu-meeting`）**：提供 LiveKit 直连入会、远端音视频接收、本地麦克风与 V4L2 摄像头发布、设备切换及开关、重连提示和离会；不包含账号登录、日程、通讯录、聊天、屏幕共享、白板及 Copilot 界面。
- **Ubuntu 完整 UI 开发构建（`ubuntu-product`）**：与 Windows 共用完整桌面界面，支持 OpenMeeting 账号业务、Wayland 屏幕／窗口共享、Secret Service 登录状态存储及 Wayland 远程控制发起；系统音频共享与 Linux 硬件编码受显式 CMake 验证开关控制，共享批注、被控端输入注入、本地麦克风／扬声器自测与强制端到端加密（E2EE Required）在 Linux 上仍禁用。
- **Android 客户端（`android/`）**：包含登录、主页日程、会中多宫格／演讲者视图与画中画（PiP）、通讯录与组织架构、1v1 呼叫浮窗、屏幕与 Android 10+ 系统音频共享、协作白板、共享批注、本地会议录音、AI 会议助手及设置模块，核心会话与业务状态全部通过 JNI 由共享 C++ 内核驱动。

| 功能 | 说明 |
| --- | --- |
| 音视频会议 | 麦克风静音、摄像头开关、宫格／演讲者视图、独立悬浮成员列表，支持上行标准降噪与可选外部 AI 音频滤波插件（故障自动熔断回退） |
| 设备与编码设置 | 选择摄像头、麦克风和扬声器，预览摄像头并测试音频设备；支持硬件编码能力探测（NVENC／QSV／AMF）与可选 HEVC 解码运行时 |
| 屏幕共享与远程控制 | 共享屏幕或窗口（支持旋转显示器 D3D11 零拷贝与本应用窗口自排除）、独立轨道共享系统声音、浮动呈现模式（悬浮工具栏、暂停／恢复共享、会中无缝换源）、共享批注与远程控制（含被控端本地输入优先仲裁） |
| 会议聊天 | 基于 Model/View/Delegate 的消息列表，发送文字、图片和文件，支持将本地图片或文件拖入聊天区或输入框确认后发送 |
| 协作白板 | 画笔与荧光笔实时增量预览、自定义取色器、几何图形、文本、多页切换、图片导入、PNG 导出、悬浮工具栏及主持方编辑权限控制 |
| 本地会议录音 | 纯 C++ 实时混音器（输出 48 kHz 单声道 16-bit PCM WAV），支持会中开始、暂停、恢复与停止落盘 |
| AI Copilot 与实时字幕 | 对接 OpenAI 兼容模型接口及会议／通讯录／设置工具调用；支持流式 ASR 实时语音转写（OpenAI Realtime、DashScope、火山引擎 SAUC 等协议适配）、独立浮动实时字幕、实时同传翻译与智能会议纪要生成 |
| 账号、日程与通讯录 | 登录与安全凭据存储、按会议号入会、快速会议、预约／编辑／取消会议、通讯录与企业组织架构一体树、按视口按需订阅在线状态、个人资料与 1v1 直接音视频呼叫（需配套业务服务） |
| 端到端加密（E2EE） | 提供入会加密密钥设置对话框及会中媒体保护状态／密钥重输面板；强制（Required）媒体加密需在构建时接入已通过平台准入验证的原生 E2EE 后端包，未接入时拒绝降级为明文 |
| 连接、诊断与更新 | 断线重连状态提示与网格观看位置恢复、实时音视频遥测图表、崩溃证据／Minidump 收集、脱敏诊断报告导出及 Ed25519 签名更新清单检查 |
| 界面语言 | 支持跟随系统、简体中文和英文，可在设置中即时切换，也可通过 `--language=zh_CN`、`--language=en_US` 或 `--language=system` 启动参数临时覆盖当次运行 |

白板内容保留在当前会议窗口中，需要留存时请在离会前导出。AI Copilot、实时转写、翻译和纪要功能需在设置页配置可用的模型或语音服务端点与密钥。

## 快速开始

Windows 可选择 [AI 分步引导](#方式一ai-辅助构建) 或 [手动编译](#方式二手动编译)；Ubuntu、Android 及跨平台纯 C++ 内核构建参阅[开发构建](#开发构建)。完成构建后，参阅[加入第一场会议](#加入第一场会议)配置服务连接。

### 方式一：AI 辅助构建

适合首次配置 Windows 构建环境，或需要协助诊断工具链与依赖问题的开发者。

1. 打开 <a href="build/prompts/windows-build-assistant.txt" target="_blank" rel="noopener noreferrer">Windows 环境部署与构建提示词（新页面）</a>，复制全文。
2. 将提示词交给具备本地文件与命令执行能力的 AI 助手，说明仓库路径或源码获取位置，并要求“按提示词协助配置环境并构建 Cohavora”。
3. 查看环境探测结果，在需要变更的阶段选择自动执行、手工处理或暂停。

助手会依据所选仓库的当前配置确定工具版本、依赖和命令，分阶段完成环境准备、兼容性诊断、构建与验证。

> GitHub 等平台可能不保留新窗口属性；可按住 Ctrl（macOS 为 ⌘）单击链接，或右键选择“在新标签页中打开”。

### 方式二：手动编译

以下命令使用仓库内置的 VS 2026 预设，在 **Visual Studio 2026 的 Developer PowerShell** 中执行。

#### 1. 准备工具

| 工具 | 要求 |
| --- | --- |
| 系统 | Windows x64 |
| Visual Studio | 2026，安装“使用 C++ 的桌面开发”工作负载及 Windows SDK |
| CMake | 预设要求最低 3.28（`CMakePresets.json` schema v8；源码 `CMakeLists.txt` 最低 3.25）；推荐 4.3 或更新版本，以原生支持 `Visual Studio 18 2026` 生成器 |
| Python | 3.8 或更新版本，确保 `python` 命令可用 |
| Git | 用于获取源码和桌面 UI 子模块 |
| vcpkg | 已完成 bootstrap，用于安装通用 C++ 依赖 |

预设详情见 [CMakePresets.json](CMakePresets.json)；使用其他工具链或 Ninja 生成器时，需先确认编译器环境与预编译依赖的 ABI 兼容性。

#### 2. 获取源码和 vcpkg

克隆主仓库并初始化桌面 UI 公开子模块：

```powershell
git clone https://github.com/a980374208/Cohavora.git
cd Cohavora
git submodule update --init --recursive -- src/ui/tdesktop
```

如果尚未安装 vcpkg，可将它安装到独立目录：

```powershell
git clone https://github.com/microsoft/vcpkg.git C:\dev\vcpkg
& C:\dev\vcpkg\bootstrap-vcpkg.bat -disableMetrics
```

在当前 PowerShell 会话中设置路径；已有 vcpkg 时换成自己的安装目录：

```powershell
$env:VCPKG_ROOT = 'C:\dev\vcpkg'
```

CMake 会通过该路径加载 vcpkg，在加载 toolchain 前将 `VCPKG_MANIFEST_DIR` 默认设为 `build/vcpkg`，并根据 [build/vcpkg/vcpkg.json](build/vcpkg/vcpkg.json) 安装 Asio、OpenSSL、Protobuf、spdlog、zlib、nlohmann-json 及 `desktop-ui` 特性下的 `libwebp`（纯内核模式自动省略 `desktop-ui`）。Windows 默认使用 `x64-windows-static`。

#### 3. 准备依赖并编译

在仓库根目录执行：

```powershell
python build/prepare/prepare.py
cmake --workflow --preset windows-x64-release
```

第一条命令从 [webrtc_hardEncoder](https://github.com/a980374208/webrtc_hardEncoder) 与项目依赖 Release 下载并校验固定版本的 Windows WebRTC m144 v5 双配置包（约 **288 MB**）和 Qt 5.15.18／Libraries 归档（约 **1.22 GB**），将它们部署到 `deps/`；后续运行会检查并复用有效缓存。`cmake --workflow --preset windows-x64-release` 会自动完成首次 CMake 配置（含 vcpkg 依赖安装）与编译；目录初始化后，日常增量编译可直接执行 `cmake --build --preset windows-x64-release`。

`windows-x64-release` 只构建桌面应用目标 `cohavora_app` 及其依赖，不构建示例（旧预设 `windows-vs2026-release`／`release` 作为兼容别名继续保留）。所有构建预设均继承 `build-base`（`"jobs": 0`），自动按宿主机全部逻辑 CPU 核心并行构建且 MSVC 默认开启 `/MP` 文件级并行，无需手动追加 `--parallel`；若机器可用内存较小，可在 `cmake --build` 命令行显式追加 `--parallel 2` 限制并发度。

#### 4. 启动应用

```powershell
.\out\build\windows-x64-release\src\app\Release\Cohavora.exe
```

在本地开发环境中需要连接明文 HTTP 业务服务或启用调试存储隔离时，携带 `--debug` 启动：

```powershell
.\out\build\windows-x64-release\src\app\Release\Cohavora.exe --debug
```

## 加入第一场会议

本仓库提供客户端与内核实现。实际通话需要可访问的 LiveKit 服务；账号、日程、通讯录与 1v1 呼叫还需要配套业务服务。Ubuntu 基础会议版和 Android 内核宿主样例启动后直接在初始界面填写 LiveKit WebSocket 地址与有效房间令牌；下面的游客访问与账号操作适用于完整客户端（Windows、`ubuntu-product` 及 Android 主应用）。

### 方式一：使用 LiveKit 地址和令牌直连

适合已有 LiveKit 服务、想先验证实时音视频与会中协作的开发者。

1. 准备 LiveKit WebSocket 地址，例如 `wss://your-project.livekit.cloud`，以及服务端签发的有效房间访问令牌（JWT）。令牌决定可进入的房间、参与者身份和发布／订阅权限。
2. 启动应用，在登录页选择“游客访问”，填写昵称进入主页。
3. 点击“加入会议”，展开“高级 LiveKit 连接”。
4. 填写 LiveKit 地址和访问令牌后加入；直连模式可不填写会议号。

“游客访问”创建的是本地访客身份，连接 LiveKit 仍需要有效令牌。多人会议时，为各参与者签发属于同一房间、身份（Identity）不同的令牌。

### 方式二：使用账号和会议号

适合已经部署兼容 OpenMeeting 业务服务的环境。

1. 在登录页打开“服务器设置”，填写 HTTPS 会议业务服务地址；需要注册账号时，按部署情况配置注册服务地址。
2. 使用账号登录，创建快速会议、预约会议、从通讯录发起 1v1 呼叫，或输入已有会议号加入。
3. 客户端向业务服务申请入会，获取对应的 LiveKit 地址和房间令牌，再建立实时音视频连接。

会议业务服务地址与 LiveKit WebSocket 地址用途不同，请分别填写。桌面端仅在以 `--debug` 启动的开发模式下允许连接 HTTP 业务服务。

## 开发构建

以下操作沿用前面准备好的依赖和 `VCPKG_ROOT`。完整配置与构建预设见 [CMakePresets.json](CMakePresets.json)。

Windows／Linux 配置辅助脚本位于 [build/configure.py](build/configure.py)，可在仓库根目录执行 `python build/configure.py --help` 查看选项；根目录的 `configure.bat` 会转发到该脚本。

### Windows 桌面开发与调试预设

主预设采用「平台-架构」对称命名，**`configure`／`build`／`workflow`／`test` 共享同一预设名**。所有构建预设均继承 `build-base`（`"jobs": 0`）默认满核并行，所有 `app-base` 派生预设默认将安装目录规范为 `out/install/<预设名>`：

```powershell
# 首次或一键自动初始化并满核构建 RelWithDebInfo（默认推荐开发与性能配置）
cmake --workflow --preset windows-x64
.\out\build\windows-x64\src\app\RelWithDebInfo\Cohavora.exe

# 复用同一多配置构建树直接切换 Debug 调试（无需重新 configure）
cmake --build --preset windows-x64-debug
.\out\build\windows-x64\src\app\Debug\Cohavora.exe

# 运行测试（默认按宿主机逻辑核心并行，自动遵守 RUN_SERIAL / RESOURCE_LOCK）
ctest --preset windows-x64
```

`windows-x64` 与 `windows-x64-debug` 默认只构建桌面应用 `cohavora_app` 及其依赖。项目的 Debug 配置保留应用内嵌调试符号，但 Qt 和默认选择的 WebRTC 依赖仍使用 Release ABI，运行库统一为静态 `/MT`；不要混入 `/MD` 或不同 ABI 的库。性能与指标分析请使用 `RelWithDebInfo` 配置。本机私有 SDK 或自定义路径覆写建议放在未跟踪的 `CMakeUserPresets.json` 中，通过 `inherits` 继承公共预设。

| 需求 | 配置预设 | 构建 / 工作流 / 测试入口与说明 |
| --- | --- | --- |
| Windows x64 开发与调试（VS 2026 多配置） | `windows-x64`（兼容别名 `windows-vs2026-dev`） | `windows-x64`（默认 `RelWithDebInfo`）与 `windows-x64-debug`（`Debug`）共享构建目录 `out/build/windows-x64`，支持同名 `--workflow`、`--build` 与 `ctest --preset`；开启示例构建与本地回环自动化服务 `COHAVORA_ENABLE_AUTOMATION_WS=ON`（旧别名 `dev-debug`、`all-debug` 继续保留） |
| Windows x64 Release 应用 | `windows-x64-release`（兼容别名 `windows-vs2026-release`） | 同名 `--workflow`／`--build` 预设构建 `cohavora_app`（强制校验 UI 翻译资源，关闭自动化服务；旧构建别名 `release` 继续保留） |
| CLion / Ninja 多配置开发 | `windows-clion` / `windows-clion-release` | 采用 `Ninja Multi-Config` 并导出 `compile_commands.json`；`windows-clion`（默认 `RelWithDebInfo`）与 `windows-clion-debug`（`Debug`）共享 `out/build/windows-clion`，提供同名 `--workflow`、`--build` 与 `ctest --preset`（需在已初始化 x64 MSVC 环境的终端或 IDE 工具链中执行） |

### Ubuntu 从源码构建基础会议版

以下命令适用于 Ubuntu 24.04 x86_64。先安装编译工具、vcpkg 所需的下载构建工具，以及静态 Qt 运行时链接所需的系统开发包：

```bash
sudo apt-get update
sudo apt-get install --no-install-recommends \
  build-essential git python3 perl cmake ninja-build pkg-config \
  ca-certificates curl zip unzip tar autoconf automake libtool nasm \
  libssl-dev libfreetype-dev libfontconfig-dev libdbus-1-dev \
  libglib2.0-dev \
  libgl1-mesa-dev libegl1-mesa-dev \
  libx11-dev libx11-xcb-dev libxext-dev libxrender-dev libxi-dev libsm-dev libice-dev \
  libxcb1-dev libxcb-glx0-dev libxcb-icccm4-dev libxcb-image0-dev \
  libxcb-keysyms1-dev libxcb-randr0-dev libxcb-render-util0-dev \
  libxcb-render0-dev libxcb-shape0-dev libxcb-shm0-dev libxcb-sync-dev \
  libxcb-xfixes0-dev libxcb-xinerama0-dev libxcb-xinput-dev libxcb-xkb-dev \
  libxkbcommon-dev libxkbcommon-x11-dev
```

获取源码。Ubuntu 基础会议版不依赖 Git 子模块：

```bash
git clone https://github.com/a980374208/Cohavora.git
cd Cohavora
```

尚未安装 vcpkg 时，可在仓库同级目录安装；已有 vcpkg 则将 `VCPKG_ROOT` 改为实际目录：

```bash
git clone https://github.com/microsoft/vcpkg.git ../vcpkg
../vcpkg/bootstrap-vcpkg.sh -disableMetrics
export VCPKG_ROOT="$(realpath ../vcpkg)"
```

在仓库根目录准备固定版本依赖、配置并编译：

```bash
python3 build/prepare/prepare.py
cmake --preset ubuntu-ninja-relwithdebinfo \
  -DCOHAVORA_WEBRTC_PACKAGE_PROFILE="$PWD/deps/webrtc/metadata/package.json"
cmake --build --preset ubuntu-meeting
./out/build/ubuntu/src/app/Cohavora
```

准备脚本（也可通过 `build/prepare/ubuntu.sh` 调用，支持 `--webrtc-only` 仅准备 WebRTC 供纯内核构建使用）根据 [linux-packages.json](build/prepare/linux-packages.json) 下载并校验 Ubuntu 版静态 Qt 5.15.18（ZIP 约 **1.04 GB**）与 **Ubuntu WebRTC m144 v5 双配置 SDK**（tar.gz 约 **282 MB**，含 Debug/Release `libwebrtc.a`、隔离 LGPL VAAPI 运行时及 `metadata/package.json`，当前构建关闭内置 GPL `x265` 静态库），默认安装到 `deps/Libraries/linux64` 和 `deps/webrtc`，归档缓存在 `deps/.archives/`；网络受限时可用 `--qt-archive`、`--webrtc-archive` 指定本地固定归档。使用 `python3 build/configure.py` 或 CMake 预设配置时，已固定指纹的默认 Ubuntu v5 SDK 会自动匹配 `WEBRTC_ROOT/metadata/package.json`（使用自定义 SDK 时仍请显式传入 `COHAVORA_WEBRTC_PACKAGE_PROFILE`）。

CMake 通过 `VCPKG_ROOT` 加载 vcpkg，以 `x64-linux` 安装通用依赖，默认安装目录为 `deps/vcpkg_installed`，下载缓存为 `deps/vcpkg_downloads`。`ubuntu-meeting`使用 `RelWithDebInfo` 构建基础会议版，支持 LiveKit 入会、远端音视频接收、本地麦克风与 V4L2 摄像头（`/dev/video*`）发布、设备切换、重连提示及离会。Ubuntu 与 Windows 的 Qt／WebRTC 二进制不可混用。

### Ubuntu 完整 UI 开发构建

`ubuntu-x64` 是 Linux 共用完整桌面 UI 的对称主预设（`RelWithDebInfo`，输出到 `out/build/ubuntu-x64`，支持同名 `--workflow`、`--build` 与 `ctest --preset`；另有关闭自动化服务的 `ubuntu-x64-release`／`ubuntu-clion-release`，以及输出到 `out/build/ubuntu-product`、供现有打包脚本复用的兼容预设 `ubuntu-product`）。上面的 `ubuntu-meeting` 基础会议版仍保留；本预设不代表完整 Linux 产品已通过全部发行验收。

先完成上一节的工具、vcpkg 和基础开发包准备，再补齐完整 UI 所需的子模块及 Linux 系统开发包：

```bash
git submodule update --init --recursive -- src/ui/tdesktop
sudo apt-get install --no-install-recommends \
  libwayland-dev libwayland-bin libffi-dev \
  libglib2.0-dev libglib2.0-dev-bin libpcre2-dev \
  libmount-dev libblkid-dev libselinux1-dev libsepol-dev \
  libxtst-dev libgbm-dev libdrm-dev libpipewire-0.3-dev libspa-0.2-dev libpulse-dev \
  libsecret-1-dev
```

完整 UI 需要与本项目 Qt 5.15.18 补丁、编译器及 C++ ABI 匹配的 **静态 QtWayland SDK**，包括 `Qt5WaylandClient`、Wayland QPA、xdg-shell、窗口装饰及 EGL client integration 静态插件。QtWayland 源码应采用 Qt `v5.15.18-lts-lgpl` superproject 锁定的提交 `5a85cd79f9e16f9191d7187aa4b9f34b3f2c969b`；不能将发行版动态 QtWayland 插件混入本项目静态 Qt。需要 Linux 屏幕阅读器或 AT-SPI 桌面验收时，QtBase 还须启用 `accessibility-atspi-bridge`，并以该配置构建 QtWayland。

**当前 `prepare.py` 下载的已发布 Ubuntu Qt 包尚不包含 QtWayland。** 准备脚本仍用于取得固定 WebRTC v5 SDK 和基础 Qt；请另外提供已构建验证的同 ABI 静态 QtWayland SDK，通过 `QT_ROOT` 明确选择：

```bash
python3 build/prepare/prepare.py
export QT_ROOT="/absolute/path/to/qt-5.15.18-with-wayland"
cmake --preset ubuntu-x64 \
  -DQT_ROOT="$QT_ROOT" \
  -DCOHAVORA_WEBRTC_PACKAGE_PROFILE="$PWD/deps/webrtc/metadata/package.json"
cmake --build --preset ubuntu-x64
./out/build/ubuntu-x64/src/app/Cohavora
```

在原生 Wayland 会话下程序会自动优先选用 `wayland` QPA（也可显式指定 `QT_QPA_PLATFORM=wayland`），X11 会话使用 `QT_QPA_PLATFORM=xcb`，两种运行环境分别验收。若已有构建目录后改用另一套 Qt SDK，重新配置时追加 `-U 'Qt5*_DIR' -DQT_ROOT="$QT_ROOT"` 清除旧缓存后再重建。完整 UI 同时链接 Qt 与 WebRTC 各自的 JPEG 实现，构建会通过 [build/isolate_linux_jpeg.py](build/isolate_linux_jpeg.py)（使用 Python 3、`nm` 和 `objcopy`）在构建目录隔离 Chromium JPEG 遗漏的两个内部数据表并核对指纹，不修改 `deps/` 原件。

Linux 完整 UI 的关键平台边界如下：

- **Wayland 屏幕／窗口共享**：需要桌面 ScreenCast Portal 后端及 PipeWire 1.0+，在会中选择分辨率与帧率后经系统选择器单次授权捕获，纯 X11 会话捕获尚未接入；详见 [Wayland capture](src/media/linux/README.md)。
- **系统音频共享**：采用 PulseAudio 播放流 monitor（兼容 `pipewire-pulse`），输出独立 `ScreenShareAudio` 轨道，排除本进程声音，最多混合 32 路。`prepare.py` 默认拉取的 Ubuntu WebRTC v5 Release 库（SHA-256 `dd1fd38aa911fdf949b309f21e23fd522f7530b791e9b29572f1d66b11a5f601`）已完成双轨音频隔离校验，可显式追加 `-DCOHAVORA_LINUX_SYSTEM_AUDIO_VERIFIED=ON` 启用（仅限 Release 依赖 ABI；因 PulseAudio 重初始化缺陷仍阻断完整音频重连验收，该开关默认保持 `OFF`）。
- **Linux 硬件视频编码**：v5 SDK 包含 NVENC／CUDA、QSV／VAAPI DRM 与隔离 `libcohavora_vaapi_runtime.so.1` 后端，产品开关 `COHAVORA_LINUX_HW_ENCODERS` 默认 `OFF`。显式开启时 CMake 核验 sender factory ABI 与运行时指纹，但 Linux 真实 GPU 实机互通与性能仍待独立验收；详见 [Linux WebRTC 接入说明](build/prepare/WEBRTC-LINUX.md)。
- **远程控制与安全边界**：原生 Wayland 支持发起远程控制请求（严格 Set1/E0 键位映射），Linux 被控输入注入因本地输入优先与紧急停止安全能力不足而禁用；共享批注、本地麦克风／扬声器自测及 Linux E2EE Required 同样保持禁用。
- **凭据存储**：登录状态异步保存到 Secret Service（GNOME Keyring），密码不落盘，缺少或拒绝密钥环时仅保留当次内存会话而不回退明文文件。Ubuntu 24.04 自带 `gnome-keyring 46.1-2ubuntu0.2` 存在取消解锁提示崩溃的已知上游缺陷，开发预览可不勾选“记住登录”，详见 [Ubuntu 打包说明](packaging/linux/README.md)。

### Android 客户端与 JNI 内核构建

Android 客户端（`arm64-v8a`，`minSdk 24`，`compileSdk / targetSdk 35`）采用 `共享 C++ 核心 -> src/kernel_jni/ JNI -> Kotlin/Compose UI` 架构，无等价 Kotlin 回退状态机（由 Gradle `verifyNoKotlinKernelFallbacks` 任务强制门禁）。

1. **前置准备**：安装 JDK 17+、Android SDK 35 与 Android NDK（设置环境变量 `ANDROID_NDK_HOME`），通过 vcpkg 安装 `arm64-android` 依赖（`asio`、`openssl`、`protobuf`、`spdlog`、`zlib`、`nlohmann-json`），准备宿主机可执行 `protoc`，并从 [webrtc_hardEncoder](https://github.com/a980374208/webrtc_hardEncoder) 拉取带 `cohavora_bssl` 前缀的 Android `arm64-v8a` WebRTC SDK 到 `deps/webrtc-android-arm64`（元数据见 [webrtc-android-arm64-package.json](build/prepare/webrtc-android-arm64-package.json)，审查配置见 [webrtc-android-arm64-profile.json](build/prepare/webrtc-android-arm64-profile.json)）：
   ```powershell
   python build/prepare/prepare.py --android-webrtc-only
   ```
2. **交叉编译 `libcohavora_kernel_jni.so`**：
   ```powershell
   cmake --preset kernel-android-arm64 `
     -DCOHAVORA_HOST_PROTOC="E:/path/to/host/protoc.exe"
   cmake --build --preset kernel-android-arm64
   ```
   预设默认开启 `COHAVORA_BUILD_KERNEL_ONLY=ON`、`COHAVORA_BUILD_JNI=ON`、`COHAVORA_ANDROID_NATIVE_H264=ON` 及 16 KB 页对齐链接参数，输出 `out/build/kernel-android-arm64/libcohavora_kernel_jni.so`。
3. **构建 Android 应用**：
   ```powershell
   .\android\gradlew.bat -p android :app:assembleDebug --parallel --max-workers=$env:NUMBER_OF_PROCESSORS
   ```
   `:core-kernel:stageKernel` 任务默认自动提取上述路径的 `libcohavora_kernel_jni.so`（也可通过 `-PcohavoraJni=<绝对路径>` 指定）。最小会话宿主样例见 [Android 会话宿主说明](samples/android_kernel_host/README.md)。

### 跨平台纯 C++ 内核与 Apple（macOS / iOS）宿主构建

启用 `COHAVORA_BUILD_KERNEL_ONLY=ON` 时，工程不依赖 Qt、`tdesktop` 或桌面媒体采集层，仅构建跨平台纯 C++ 核心（`cohavora_kernel_rtc`）及双 C11 ABI 静态库（`cohavora_business_c`、`cohavora_kernel_c`）：

| 目标平台 | 配置 / 构建 / 工作流预设 | 默认构建目标 |
| --- | --- | --- |
| Windows x64 | `kernel-win64-relwithdebinfo` | `cohavora_kernel_rtc`、`cohavora_business_c`、`cohavora_kernel_c` |
| Linux x64 | `kernel-linux-x64-relwithdebinfo` | `cohavora_kernel_rtc`、`cohavora_business_c`、`cohavora_kernel_c` |
| Android arm64-v8a | `kernel-android-arm64` | 上述三个目标 + `cohavora_kernel_jni` |
| macOS arm64（macOS 13+） | `kernel-macos-arm64-relwithdebinfo` | `cohavora_kernel_rtc`、`cohavora_business_c`、`cohavora_kernel_c` |
| iOS arm64 真机／模拟器（iOS 13+） | `kernel-ios-arm64` / `kernel-ios-arm64-simulator` | 上述三个目标 + `cohavora_ios_host` |

在装有 Xcode 的 macOS 主机上，准备对应 `arm64-osx`／`arm64-ios`／`arm64-ios-simulator` 的 vcpkg 依赖、宿主机 `protoc` 以及带 `cohavora_bssl` 前缀的 Apple WebRTC SDK 后，即可构建内核及 Objective-C++ 宿主骨架，并通过 Swift modulemap（`CohavoraKernelC`、`CohavoraBusinessC`）与平台音视频／VideoToolbox／`CVPixelBuffer` + `MTLSharedEvent` 零拷贝钩子接入原生客户端；详见 [Apple 内核架构与构建契约](build/prepare/WEBRTC-MACOS.md) 及 [iOS 内核宿主说明](samples/ios_kernel_host/README.md)。

### 运行命令行示例

Windows `windows-x64`（兼容别名 `windows-vs2026-dev`）预设默认开启 `COHAVORA_BUILD_SAMPLES=ON`，提供三个命令行示例目标（Ubuntu 显式设置 `-DCOHAVORA_BUILD_SAMPLES=ON` 时提供前两个）：

| 目标 | 用途 |
| --- | --- |
| `simple_room` | 连接房间、发布示例音视频、观察参与者事件，可配置端到端加密 |
| `simple_rpc` | 演示参与者之间的 RPC 调用 |
| `cohavora_media_broadcaster` | 仅 Windows：通过 WASAPI／DirectShow 采集并发布麦克风、系统声音或摄像头媒体 |

例如在完成 `windows-x64` 配置后构建并查看 `simple_room` 的用法：

```powershell
cmake --build --preset windows-x64 --target simple_room
.\out\build\windows-x64\samples\RelWithDebInfo\simple_room.exe --help
```

示例支持 `--url`、`--token` 参数及 `LIVEKIT_URL`、`LIVEKIT_TOKEN` 环境变量；未提供连接参数时仅显示帮助。访问令牌属于敏感凭据，请勿写入源码或提交到仓库。`simple_room` 默认要求安全信令传输（`wss`），仅对明确使用 `ws` 的私有开发服务可在当次运行环境中设置 `COHAVORA_SAMPLE_ALLOW_INSECURE_TRANSPORT=1`（不影响桌面产品的传输策略）。

## 代码结构

| 路径 | 主要职责 |
| --- | --- |
| `src/app/` | 桌面应用入口（Windows／Linux 完整 UI 与 Ubuntu 基础会议版）、启动参数解析与自动化宿主桥接 |
| `src/kernel/`、`src/kernel_c/`、`src/business_c/` | 跨平台纯 C++ 内核运行时，以及核心音视频会话与业务状态编排的双 C11 ABI（含 Swift `module.modulemap`） |
| `src/kernel_jni/` | Android 客户端与宿主机 JVM 单元测试共用的 JNI 桥接层（`cohavora_kernel_jni`） |
| `src/core/` | 房间、参与者、音视频与数据轨道、会议协调器、通讯录／日程／1v1 呼叫／在线状态策略及本地 WAV 会议录音器 |
| `src/core/whiteboard/`、`src/core/remote_control/` | 协作白板文档／协议／控制器，以及远程控制与屏幕共享批注状态机 |
| `src/agent/` | AI Copilot 协调器、会议工具注册表、流式 ASR 语音识别适配、实时同传翻译与智能会议纪要服务 |
| `src/net/` | OpenMeeting 业务 HTTP 接口、用户事件流（SSE）、登录会话与安全凭据存储（DPAPI／Secret Service） |
| `src/signal/` | LiveKit WebSocket 信令连接、区域选择与重连状态机 |
| `src/rtc/`、`src/media/` | WebRTC 媒体管线、音频滤波插件与上行降噪、可选硬编／HEVC 解码，以及 Windows／Linux／Android 平台媒体适配 |
| `src/render/` | 有界最新帧路由器、跨平台原生视频帧零拷贝契约及独立渲染后端模块（DirectX 11、OpenGL） |
| `src/platform/`、`src/update/` | 系统硬件探测、桌面外壳／锁屏／通知平台封装，以及 Ed25519 签名更新清单校验服务 |
| `src/ui/`、`src/ui/tdesktop/` | Qt 桌面界面（MVD 列表与树组件、主题、多语言翻译、白板、视频画布、遥测图表）及 UI 基础子模块 |
| `src/e2ee/`、`src/rpc/`、`src/automation/` | 端到端加密密钥与帧加解密状态、RPC 消息定义、仅限本地回环的自动化 WebSocket 服务 |
| `src/telemetry/` | 性能指标统计、崩溃证据／Minidump、稳定性账本、日志脱敏与诊断报告导出 |
| `android/` | Android Kotlin + Jetpack Compose 多模块工程（`:app`、6 个 `:core-*` 模块与 8 个 `:feature-*` 模块） |
| `protos/` | LiveKit 信令、指标与 OpenMeeting 业务 Protobuf 定义，构建时生成 C++ 代码 |
| `samples/` | 命令行示例、Android／iOS 内核宿主骨架与 Android 离线界面原型 |
| `cmake/`、`build/`、`packaging/` | CMake 模块、配置辅助脚本、vcpkg 清单、固定依赖准备脚本，以及 Windows／Linux／Android 打包与签名更新清单工具 |

阅读桌面端源码可从 [桌面入口](src/app/main_meeting_app.cpp) 开始，沿着 [会议协调器](src/core/meeting_coordinator.cpp) 阅读到 [Room 实现](src/core/room.cpp)；阅读跨端内核桥接可从 [C11 内核接口](src/kernel_c/cohavora_kernel_c.h)、[C11 业务接口](src/business_c/cohavora_business_c.h) 与 [JNI 桥接目录](src/kernel_jni/) 入手。

会话状态更新的核心路径如下。`Session Strand` 保证异步回调串行收敛，桌面界面通过不可变快照和 Qt 排队信号接收更新，移动端则通过 C11 ABI／JNI 将事件投递到宿主工作队列与单向状态流：

```mermaid
flowchart LR
    A["网络与 WebRTC 回调"] --> B["Session Strand 串行处理"]
    B --> C["SessionRuntime / C++ 核心状态"]
    C --> D["不可变快照与 Qt 排队信号"]
    D --> E["Windows / Linux Qt 界面"]
    C --> F["C11 ABI / JNI 桥接"]
    F --> G["Android Compose / Apple 原生宿主"]
```

音视频资源的生命周期由底层 C++ 会话统一持有；修改会议状态或回调处理时，需要同时考虑离会、重连和旧代次（generation）回调晚到的情况。

## 打包应用

Windows 打包前先完成[快速开始](#快速开始)中的 Release 构建。打包命令只封装已有产物，**不会重新编译应用**；源码变更后应先重新执行 `cmake --build --preset windows-x64-release`（或 `cmake --workflow --preset windows-x64-release`；旧别名 `release` 仍兼容）。Ubuntu、Android 打包与三端签名升级清单入口见本节末尾。

### ZIP 便携包

```powershell
cpack --config out/build/windows-x64-release/CPackConfig.cmake -C Release -G ZIP
```

输出位于 `out/build/windows-x64-release/packages/`，文件名为 `Cohavora-<版本>-Windows-x64.zip`。包内运行文件的相对布局如下，解压和分发时须完整保留：

```text
Cohavora.exe
renderers/
  cohavora-render-dx11.dll
  cohavora-render-opengl.dll
```

### Inno Setup 安装包

安装 [Inno Setup](https://jrsoftware.org/isinfo.php) 后，用 [Windows 安装脚本](packaging/windows/CohavoraInstaller.iss) 编译安装包。建议使用 Inno Setup 7（已通过 7.1 编译验证）；使用 6.x 时至少需要 6.3，并需自行准备与编译器版本匹配的 `ChineseSimplified.isl`。英文使用编译器自带的 `Default.isl`。

安装包及卸载程序要求 Authenticode 签名，当前先使用本机自签名代码签名证书。通过 [打包入口](packaging/windows/build-installer.ps1) 执行时，会创建并复用当前用户证书库中的 `Cohavora Self-Signed` 证书，RSA 私钥标记为不可导出；公钥证书与指纹配置保存在 `%LOCALAPPDATA%\Cohavora\signing\authenticode-selfsigned.cer` 和 `authenticode-selfsigned.json`。配置损坏、证书缺失或过期时明确报错，不自动轮换证书。

在仓库根目录执行，按本机安装位置填写 ISCC 和 Windows SDK SignTool 路径；打包入口必须显式传入 `AppBuildDir` 和 `OutputDir`。下面使用标准 Release 预设的运行目录，输出目录须为新目录或空目录，避免复用其他证书的卸载程序签名缓存：

```powershell
$AppBuildDir = (Resolve-Path 'out/build/windows-x64-release/src/app/Release').Path
& .\packaging\windows\build-installer.ps1 `
    -Iscc 'C:\Program Files (x86)\Inno Setup 7\ISCC.exe' `
    -SignTool 'C:\Program Files (x86)\Windows Kits\10\bin\<SDK版本>\x64\signtool.exe' `
    -AppBuildDir $AppBuildDir `
    -OutputDir 'C:\packages\selfsigned-output'
```

该入口不会把证书加入受信任根。自签安装包已嵌入 Authenticode 签名，但 Windows 仍可能显示未知发布者或信任提示；本机自签模式不接受 `-TimestampUrl`。`AppPublisher` 字段不代表证书受信任。现有 Ed25519 PEM 密钥继续用于升级清单，不能代替 Windows 代码签名证书。

ISS 使用名为 `cohavora` 的签名工具，由打包入口通过 ISCC 的 `/Scohavora=<命令>` 提供；缺少工具或签名失败都会停止编译，不回退到未签名安装包。未来取得受信任证书后，可给入口传入 `-CertificateThumbprint`，并同时提供 RFC 3161 时间戳地址 `-TimestampUrl`，或使用下面的直接编译方式。

在 Inno Setup IDE 中直接编译 ISS 前，需要先配置同名工具。使用下面的命令复用本机自签证书并写入当前用户的 IDE 签名工具配置；该模式仅配置工具，不打包。配置后关闭并重新打开 IDE，再编译 `CohavoraInstaller.iss`。命令行的 `/Scohavora=...` 不会自动保存到 IDE，这是直接编译时出现 `SignTool is invalid` 的原因。

```powershell
& .\packaging\windows\build-installer.ps1 -ConfigureIdeSignToolOnly `
    -Iscc 'C:\Program Files (x86)\Inno Setup 7\ISCC.exe' `
    -SignTool 'C:\Program Files (x86)\Windows Kits\10\bin\<SDK版本>\x64\signtool.exe'
```

也可在 IDE 的 `Tools → Configure Sign Tools…` 中添加名为 `cohavora` 的工具，命令使用下面构造的 `$SignCommand` 内容。该配置保留其他已定义的签名工具；更换证书或 SignTool 路径后需要重新配置。

下面以 Windows 当前用户 `My` 证书库和 Microsoft SignTool 为例。在仓库根目录执行，先替换工具路径、证书指纹及证书服务商提供的 RFC 3161 时间戳地址。`/sha1` 用于精确选择证书，文件摘要和时间戳摘要均使用 SHA-256。私钥及密码不写入 ISS、源码或命令示例：

```powershell
$iscc = 'C:\Program Files (x86)\Inno Setup 7\ISCC.exe'
$SignTool = 'C:\Program Files (x86)\Windows Kits\10\bin\<SDK版本>\x64\signtool.exe'
$CertificateThumbprint = '<代码签名证书的40位十六进制指纹>'
$TimestampUrl = '<RFC3161时间戳服务地址>'
$SignCommand = '$q{0}$q sign /sha1 {1} /s My /fd SHA256 /tr $q{2}$q /td SHA256 $f' -f `
    $SignTool, $CertificateThumbprint, $TimestampUrl
$AppBuildDir = (Resolve-Path 'out/build/windows-x64-release/src/app/Release').Path
& $iscc "/Scohavora=$SignCommand" "/DAppBuildDir=$AppBuildDir" packaging/windows/CohavoraInstaller.iss
if ($LASTEXITCODE -ne 0) { throw 'Inno Setup 编译失败' }
```

`$q` 和 `$f` 是 Inno Setup 签名命令占位符：`$q` 表示引号，`$f` 已包含待签文件路径的引号。上面使用单引号格式字符串，避免 PowerShell 提前展开占位符；云签名工具同样通过 `/Scohavora=` 传入命令并以 `$f` 接收文件路径。证书位于本机计算机证书库时按工具配置增加 `/sm`。签名失败不自动重试，避免重复凭据提示或远程签名请求。

直接编译 ISS 且未覆盖参数时，默认读取 `../Cohavora-private/build-debug/src/app/Release/`，输出至 `out/installer/Cohavora-<版本>-x64-Setup.exe`；使用标准 Release 预设时须像上例一样显式传入 `AppBuildDir`。版本来自 `Cohavora.exe` 的版本资源，与构建该 EXE 时的 CMake `PROJECT_VERSION` 一致，无需在安装脚本中另行维护。缺少 EXE、任一渲染 DLL、版本资源或中文语言文件时，编译会明确报错。

ISCC 签署最终安装包、卸载程序及其需要的临时副本；打包前已构建的应用 EXE 和 renderer DLL 不会因此自动获得签名。卸载程序签名缓存保存在输出目录；更换证书或签名策略时使用新的输出目录。签名打包不要传入 ISCC 的禁用签名参数。使用受信任证书及时间戳后，用下列 Microsoft SignTool 命令验证最终安装包，所有非零退出码（含警告）均需处理；本机自签名且未加时间戳的包默认不会通过这项公众信任检查：

```powershell
$Installer = 'out/installer/Cohavora-<版本>-x64-Setup.exe'
& $SignTool verify /pa /all /tw $Installer
if ($LASTEXITCODE -ne 0) { throw '安装包 Authenticode 验证失败或存在警告' }
```

确认安装包的签名状态后，再使用 `packaging/updates/update_manifest.py create` 对最终安装包计算大小、SHA-256 并生成 Ed25519 签名的 `latest.json`；生成清单后不得再次签名或修改安装包。参考 [Inno Setup 签名工具配置](https://jrsoftware.org/ishelp/topic_setup_signtool.htm)、[Microsoft SignTool](https://learn.microsoft.com/en-us/windows/win32/seccrypto/signtool)和 [New-SelfSignedCertificate](https://learn.microsoft.com/en-us/powershell/module/pki/new-selfsignedcertificate)。

标准包使用上述三个运行文件、应用图标和项目 `LICENSE`。需要随包交付 HEVC 解码时，给 `build-installer.ps1` 增加 `-IncludeHevc`。脚本先按锁定清单校验 `media-codecs` 下的运行库及许可证，再交给 Inno Setup。升级为标准包时，安装器会移除此前打包的 HEVC 运行库。正式发布使用 `-Production`，同时传入发行渠道指定的证书指纹和时间戳 URL。

支持以下预处理参数。默认路径相对于脚本位置，不依赖命令执行目录；覆盖路径时请使用绝对路径，并将整个 `/D名称=值` 参数放在双引号内，以支持路径中的空格。

| 参数 | 默认值／用途 |
| --- | --- |
| `AppBuildDir` | 直接编译 ISS 时默认为 `../Cohavora-private/build-debug/src/app/Release/`；可覆盖为包含 EXE 和 `renderers/` 的运行目录，或干净的 CMake install 暂存目录 |
| `OutputDir` | 仓库下的 `out/installer/` |
| `ChineseMessagesFile` | Inno Setup 安装目录下的 `Languages/ChineseSimplified.isl` |
| `PackageCompression` | `lzma2/max`，兼顾体积与编译资源占用；本地快速验证可用 `lzma2/fast` |
| `IncludeHevc` | 默认省略。使用打包脚本的 `-IncludeHevc` 校验并打入 HEVC 运行库与许可证 |

例如对已经构建好的 Release 产物使用一个新的暂存目录打包（省略 `--prefix` 时会安装到预设默认的 `out/install/windows-x64-release`）：

```powershell
cmake --install out/build/windows-x64-release --config Release --prefix C:/packages/Cohavora-stage
if ($LASTEXITCODE -ne 0) { throw '生成打包暂存目录失败' }
& $iscc "/Scohavora=$SignCommand" "/DAppBuildDir=C:\packages\Cohavora-stage" "/DOutputDir=C:\packages\output" packaging/windows/CohavoraInstaller.iss
if ($LASTEXITCODE -ne 0) { throw 'Inno Setup 编译失败' }
```

安装器支持简体中文／英文、桌面快捷方式和可选的登录自启动。默认安装到所有用户的 Program Files，也可在向导中选择仅当前用户，或传入 `/CURRENTUSER`；`/ALLUSERS` 显式选择全机安装。自启动注册项跟随安装范围，全机安装时对所有用户生效。

后续 Inno 安装包通过固定 `AppId` 在相同安装范围下原地升级，无需先卸载旧版。安装时由 Windows Restart Manager 处理占用文件，卸载前需关闭使用该安装目录的应用；脚本不会按进程名强制结束其他实例。卸载保留用户配置、凭据和会议数据。静默部署可使用 `/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /LOG="安装日志路径"`；应用占用导致卸载无法继续时会返回失败，需关闭后重试。

如继续使用 CPack 的 NSIS 安装方式，安装 NSIS 3 后将 ZIP 命令中的 `-G ZIP` 改为 `-G NSIS` 即可；它与上述 Inno Setup 是独立入口，卸载信息不同，不应相互覆盖升级。

### Ubuntu、Android 安装包与升级清单

- **Ubuntu 安装包（DEB / tar.gz / 调试符号包）**：在完成 `ubuntu-x64`（传 `--build-dir out/build/ubuntu-x64`）或兼容预设 `ubuntu-product` 构建后，使用 [packaging/linux/package.py](packaging/linux/package.py) 校验源码与许可证材料并调用 CPack 生成包文件，详见 [Ubuntu 打包说明](packaging/linux/README.md)。
- **Android 安装包（APK / AAB）**：在 `android/` 工程中使用 `:app:assembleDebug`（开发调试）、`:app:assembleLocalRelease`（本地混淆与缩减验证）、`:app:assembleRelease`／`:app:bundleRelease`（正式生产签名）或 `:app:assembleDirectRelease`（启用直分发更新通道的生产签名 APK），签名校验参数见 [Android 安装包说明](packaging/README.android-release.md)。
- **多端签名更新清单与符号归档**：Windows（`update_manifest.py`）、Linux（`linux_update_manifest.py`）和 Android（`android_update_manifest.py`）分别使用独立的 Ed25519 签名清单与公钥信任配置，详细协议与离线签名步骤见 [升级发行工具说明](packaging/updates/README.md)；桌面构建产物的调试符号归档工具见 [符号归档说明](packaging/README.symbols.md)。

## 常见问题

**找不到 Visual Studio 18 2026 生成器。** 确认已安装 VS 2026 和支持它的 CMake（推荐 CMake 4.3 或更新版本）。切换生成器或架构时请使用新的构建目录。

**找不到 Asio、Protobuf 或 spdlog。** 检查 `VCPKG_ROOT` 是否指向已完成 bootstrap 的 vcpkg，并确认首次配置可以安装 [build/vcpkg/vcpkg.json](build/vcpkg/vcpkg.json) 中的依赖。请在首次 CMake 配置前设置该环境变量。

**已经安装 Qt，为什么还提示缺少依赖？** 桌面端使用固定的 Qt 5.15.18 静态 SDK 及配套库，普通动态 Qt 安装或 Qt 6 不能直接替代。请先运行 `python build/prepare/prepare.py`；需要从源码重编依赖或接入审查版编解码／E2EE 扩展包时参阅 [依赖构建说明](build/prepare/README.md)。

**依赖下载失败，能使用本地压缩包吗？** 可以通过 `python build/prepare/prepare.py --qt-archive "<Qt归档路径>" --webrtc-archive "<WebRTC归档路径>"` 提供预先下载的固定归档。文件大小与 SHA-256 必须匹配对应平台的元数据（Windows 为 [libraries-archive.json](build/prepare/libraries-archive.json) 与 [webrtc-package.json](build/prepare/webrtc-package.json)，Ubuntu 为 [linux-packages.json](build/prepare/linux-packages.json)）；vcpkg 依赖仍需另外准备。

**可以离线配置吗？** 在仓库根目录执行 `python build/configure.py --offline`，但需要提前备齐所需子模块、Qt／WebRTC 依赖树、vcpkg 工具及依赖缓存。它禁用 vcpkg 源站下载，不会自动补齐缺失依赖；`--offline` 与 `--prepare-deps` 不能同时使用。

**能启动界面，但无法加入会议。** 先确认使用的是 LiveKit 直连还是业务服务入会。直连需要正确的 WebSocket 地址（如 `wss://...`）和有效房间 JWT；业务模式需要正确的会议服务地址、账号权限和会议号（本地 HTTP 业务服务须带 `--debug` 启动）。随后检查网络、服务状态及设备权限。

## 许可证

本仓库自有源码采用 **MIT 许可证**，详见 [LICENSE](LICENSE)。第三方依赖遵循各自的开源许可证；编译或分发包含静态 Qt、Desktop App Toolkit 或可选／平台编解码组件（如 x265、x264、GPL 配置的 FFmpeg）的二进制产物时，须同时满足对应第三方许可证的分发与源码披露要求。
