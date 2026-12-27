# 开发构建与源码导航指南

[English](BUILD.md) · [返回中文首页](../README_zh_CN.md) · [打包与签名清单](PACKAGING_zh_CN.md)

完整配置与构建预设见 [CMakePresets.json](../../CMakePresets.json)。仓库还提供了 [build/configure.bat](../../build/configure.bat)（Windows）与 [build/configure.sh](../../build/configure.sh)（Linux），两者均转发至 [build/configure.py](../../build/configure.py)，支持一步 `--prepare-deps` 拉取依赖与配置、依赖校验、离线缓存及自定义构建参数。

- [加入第一场会议](#加入第一场会议)
- [Windows 桌面构建（VS 2026 & CLion / Ninja）](#windows-桌面构建vs-2026--clion--ninja)
- [Ubuntu 从源码构建](#ubuntu-从源码构建)
- [`build/configure.bat` / `build/configure.sh` 常用参数参考](#buildconfigurebat--buildconfiguresh-常用参数参考)
- [Android 客户端与 JNI 内核构建](#android-客户端与-jni-内核构建)
- [HarmonyOS NEXT 客户端与 NAPI 内核构建](#harmonyos-next-客户端与-napi-内核构建)
- [跨平台纯 C++ 内核与 Apple（macOS / iOS）宿主构建](#跨平台纯-c-内核与-applemacos--ios宿主构建)
- [运行命令行示例](#运行命令行示例)
- [代码结构](#代码结构)
- [常见问题](#常见问题)

---

## 加入第一场会议

本仓库提供客户端与内核实现。实际通话需要可访问的 LiveKit 服务；账号、日程、通讯录与 1v1 呼叫还需要配套业务服务。Ubuntu 基础会议版和 Android 内核宿主样例启动后直接在初始界面填写 LiveKit WebSocket 地址与有效房间令牌；下面的游客访问与账号操作适用于完整客户端（Windows、`ubuntu-product`、Android 主应用及 HarmonyOS NEXT）。

### 方式一：使用 LiveKit 地址和令牌直连

适合已有 LiveKit 服务、想先验证实时音视频与会中协作的开发者：

1. 准备 LiveKit WebSocket 地址，例如 `wss://your-project.livekit.cloud`，以及服务端签发的有效房间访问令牌（JWT）。令牌决定可进入的房间、参与者身份和发布／订阅权限。
2. 启动应用，在登录页选择“游客访问”，填写昵称进入主页。
3. 点击“加入会议”，展开“高级 LiveKit 连接”。
4. 填写 LiveKit 地址和访问令牌后加入；直连模式可不填写会议号。

“游客访问”创建的是本地访客身份，连接 LiveKit 仍需要有效令牌。多人会议时，为各参与者签发属于同一房间、身份（Identity）不同的令牌。

### 方式二：使用账号和会议号

适合已经部署 Cohavora 业务服务（[cohavora-server](https://github.com/a980374208/cohavora-server)）的环境：

1. 在登录页打开“服务器设置”，填写 HTTPS 会议业务服务地址；需要注册账号时，按部署情况配置注册服务地址。
2. 使用账号登录，创建快速会议、预约会议、从通讯录发起 1v1 呼叫，或输入已有会议号加入。
3. 客户端向业务服务申请入会，获取对应的 LiveKit 地址和房间令牌，再建立实时音视频连接。

会议业务服务地址与 LiveKit WebSocket 地址用途不同，请分别填写。桌面端仅在以 `--debug` 启动的开发模式下允许连接 HTTP 业务服务。

---

## Windows 桌面构建（VS 2026 & CLion / Ninja）

**前置工具与源码准备**：
- **系统**：Windows x64
- **Visual Studio 2026**：安装“使用 C++ 的桌面开发”工作负载及 Windows SDK（建议在 **Visual Studio 2026 的 Developer PowerShell** 中执行命令）
- **CMake**：预设要求最低 3.28（`CMakePresets.json` schema v8；源码 `CMakeLists.txt` 最低 3.25），推荐 **4.3 或更新版本**以原生支持 `Visual Studio 18 2026` 生成器
- **Python 3.8+**（确保 `python` 命令可用）、**Git** 及已完成 bootstrap 的 **vcpkg**（设置 `$env:VCPKG_ROOT`）

```powershell
git clone https://github.com/a980374208/Cohavora.git
cd Cohavora
git submodule update --init --recursive -- src/ui/tdesktop

# 如尚未安装 vcpkg，可在独立目录执行 bootstrap：
# git clone https://github.com/microsoft/vcpkg.git C:\dev\vcpkg
# & C:\dev\vcpkg\bootstrap-vcpkg.bat -disableMetrics
$env:VCPKG_ROOT = 'C:\dev\vcpkg'
```

### 方式一：使用 `build/configure.bat` 脚本（推荐）

[build/configure.bat](../../build/configure.bat) 会自动下载并校验固定版本的 Windows WebRTC m144 v5（约 **288 MB**）与静态 Qt 6.11.0（约 **165 MB**），检查依赖完整性并一步完成 `out/build/manual` 配置（支持 `--offline`、`--qt-archive`、`--webrtc-archive`、`--tdesktop-libs` 等选项，见[常用参数参考](#buildconfigurebat--buildconfiguresh-常用参数参考)）：

```powershell
.\build\configure.bat --prepare-deps
cmake --build out/build/manual --config Release --parallel

# 启动应用（本地连接明文 http:// 业务服务时追加 --debug）
.\out\build\manual\src\app\Release\Cohavora.exe
```

### 方式二：使用 CMake 预设构建（`cmake --workflow`）

先通过 `prepare.py` 准备固定依赖，再直接通过预设工作流满核编译 Release 应用（输出至 `out/build/windows-x64-release`）：

```powershell
python build/prepare/prepare.py
cmake --workflow --preset windows-x64-release
.\out\build\windows-x64-release\src\app\Release\Cohavora.exe
```

### 方式三：AI 辅助配置与构建（适合首次搭建环境）

打开 [build/prompts/windows-build-assistant.txt](../../build/prompts/windows-build-assistant.txt) 复制全文交给具备本地文件与命令执行能力的 AI 助手，即可自动探测 VS / CMake / vcpkg 环境并分阶段完成依赖拉取与编译。

### 开发与调试预设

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

`windows-x64` 与 `windows-x64-debug` 默认只构建桌面应用 `cohavora_app` 及其依赖。项目的 Debug 配置保留应用内嵌调试符号，但 Qt 和默认选择的 WebRTC 依赖仍使用 Release ABI，运行库统一为静态 `/MT`；不要混入 `/MD` 或不同 ABI 的库。性能与指标分析请使用 `RelWithDebInfo` 配置。渲染后端默认开启 `COHAVORA_BUILTIN_RENDER_BACKENDS=ON`（将 DX11 与 OpenGL 后端静态链入 `Cohavora.exe`，同时保留 C ABI 边界；仅在测试或示例需要独立 `renderers/*.dll` 覆写模块时传 `-DCOHAVORA_BUILTIN_RENDER_BACKENDS=OFF`）。二进制加固（`COHAVORA_ENABLE_BINARY_HARDENING=ON`：CFG/CET/ASLR/NX）与 Release LTO 默认启用。本机私有 SDK 或自定义路径覆写建议放在未跟踪的 `CMakeUserPresets.json` 中，通过 `inherits` 继承公共预设。

| 需求 | 配置预设 | 构建 / 工作流 / 测试入口与说明 |
| --- | --- | --- |
| Windows x64 开发与调试（VS 2026 多配置） | `windows-x64`（兼容别名 `windows-vs2026-dev`） | `windows-x64`（默认 `RelWithDebInfo`）与 `windows-x64-debug`（`Debug`）共享构建目录 `out/build/windows-x64`，支持同名 `--workflow`、`--build` 与 `ctest --preset`；开启示例构建与本地回环自动化服务 `COHAVORA_ENABLE_AUTOMATION_WS=ON`（旧别名 `dev-debug`、`all-debug` 继续保留） |
| Windows x64 Release 应用 | `windows-x64-release`（兼容别名 `windows-vs2026-release`） | 同名 `--workflow`／`--build` 预设构建 `cohavora_app`（强制校验 UI 翻译资源，关闭自动化服务；旧构建别名 `release` 继续保留） |
| Windows x64 Release PGO 优化 | `windows-x64-pgo-gen` / `windows-x64-pgo-use` | 提供同名 `--workflow`／`--build` 预设，分别用于采集 PGO 剖面（`/LTCG:PGINSTRUMENT`）与消费剖面优化构建（`/LTCG:PGOPTIMIZE`） |
| CLion / Ninja 多配置开发 | `windows-clion` / `windows-clion-release` | 采用 `Ninja Multi-Config` 并导出 `compile_commands.json`；`windows-clion`（默认 `RelWithDebInfo`）与 `windows-clion-debug`（`Debug`）共享 `out/build/windows-clion`，提供同名 `--workflow`、`--build` 与 `ctest --preset`（需在已初始化 x64 MSVC 环境的终端或 IDE 工具链中执行） |

---

## Ubuntu 从源码构建

### 基础会议版（`ubuntu-meeting`）

以下命令适用于 Ubuntu 24.04 x86_64，基础会议版不依赖 Git 子模块：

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

git clone https://github.com/a980374208/Cohavora.git && cd Cohavora

# 如尚未安装 vcpkg，可在同级目录安装
git clone https://github.com/microsoft/vcpkg.git ../vcpkg
../vcpkg/bootstrap-vcpkg.sh -disableMetrics
export VCPKG_ROOT="$(realpath ../vcpkg)"
```

#### 方式一：使用 `build/configure.sh` 脚本（推荐）

[build/configure.sh](../../build/configure.sh) 会自动拉取固定依赖（`deps/Libraries/linux64` 与 `deps/webrtc`）并完成 `out/build/ubuntu`（`Ninja` + vcpkg + `COHAVORA_WEBRTC_PACKAGE_PROFILE`）配置：

```bash
./build/configure.sh --prepare-deps
cmake --build out/build/ubuntu --parallel
./out/build/ubuntu/src/app/Cohavora
```

#### 方式二：使用 CMake 预设构建（`cmake --preset`）

```bash
python3 build/prepare/prepare.py
cmake --preset ubuntu-ninja-relwithdebinfo \
  -DCOHAVORA_WEBRTC_PACKAGE_PROFILE="$PWD/deps/webrtc/metadata/package.json"
cmake --build --preset ubuntu-meeting
./out/build/ubuntu/src/app/Cohavora
```

准备脚本（也可通过 `build/prepare/ubuntu.sh` 调用，支持 `--webrtc-only` 仅准备 WebRTC 供纯内核构建使用）根据 [linux-packages.json](../../build/prepare/linux-packages.json) 下载并校验 Ubuntu 版静态 Qt 6.11.0（ZIP 约 **100 MB**，已内置 `Qt6WaylandClient`、Wayland／XCB QPA 插件与 `qsb`）与 **Ubuntu WebRTC m144 v5 双配置 SDK**（tar.gz 约 **282 MB**，含 Debug/Release `libwebrtc.a`、隔离 LGPL VAAPI 运行时及 `metadata/package.json`，当前构建关闭内置 GPL `x265` 静态库），默认安装到 `deps/Libraries/linux64` 和 `deps/webrtc`，归档缓存在 `deps/.archives/`；网络受限时可用 `--qt-archive`、`--webrtc-archive` 指定本地固定归档。`ubuntu-meeting` 支持 LiveKit 入会、远端音视频接收、本地麦克风与 V4L2 摄像头（`/dev/video*`）发布、设备切换、重连提示及离会。Ubuntu 与 Windows 的 Qt／WebRTC 二进制不可混用。

### 完整 UI 开发构建（`ubuntu-x64`）

`ubuntu-x64` 是 Linux 共用完整桌面 UI 的对称主预设（`RelWithDebInfo`，输出到 `out/build/ubuntu-x64`，支持同名 `--workflow`、`--build` 与 `ctest --preset`；另有关闭自动化服务的 `ubuntu-x64-release`／`ubuntu-clion-release`，以及输出到 `out/build/ubuntu-product`、供现有打包脚本复用的兼容预设 `ubuntu-product`）。本预设不代表完整 Linux 产品已通过全部发行验收。

先完成上一节的工具、vcpkg 和基础开发包准备，再补齐完整 UI 所需的子模块及 Linux 系统开发包：

```bash
git submodule update --init --recursive -- src/ui/tdesktop
sudo apt-get install --no-install-recommends \
  libwayland-dev libwayland-bin wayland-protocols libffi-dev \
  libglib2.0-dev libglib2.0-dev-bin libpcre2-dev \
  libmount-dev libblkid-dev libselinux1-dev libsepol-dev \
  libxcb-cursor-dev libxcb-util-dev libatspi2.0-dev \
  libxtst-dev libgbm-dev libdrm-dev libpipewire-0.3-dev libspa-0.2-dev libpulse-dev \
  libsecret-1-dev
```

完整 UI 支持以下两套静态 Qt SDK 路径（由 `cmake/CohavoraQtDependencies.cmake` 按 `QT_ROOT` 自动识别）：
- **锁定静态 Qt 6.11.0 + QtWayland（默认）**：由 `prepare.py` 按 [linux-packages.json](../../build/prepare/linux-packages.json) 自动下载并解压至 `deps/Libraries/linux64`，已内置 `Qt6WaylandClient`、Wayland／XCB QPA、xdg-shell、窗口装饰、EGL client integration 静态插件与 `qsb`（支持 QRhi/QSB 动态玻璃主题），无需手动指定 `QT_ROOT`。`cmake/CohavoraQtDependencies.cmake` 检测到 `lib/cmake/Qt6/Qt6Config.cmake` 后会自动启用 Qt 6.11.0 并按需链接 `Qt6WaylandClient`。
- **旧版兼容：自定义静态 Qt 5.15.18 + QtWayland**：若显式通过 `QT_ROOT`／`--qt-root` 指向自定义 Qt 5 SDK，CMake 会自动回退至 Qt 5.15.18（需匹配本项目 Qt 5.15.18 补丁与 ABI 的静态 QtWayland SDK，源码对应 Qt `v5.15.18-lts-lgpl` 提交 `5a85cd79f9e16f9191d7187aa4b9f34b3f2c969b`；需要 Linux 屏幕阅读器或 AT-SPI 验收时，QtBase 须启用 `accessibility-atspi-bridge`）。

#### 方式一：使用 `build/configure.sh` 脚本（推荐）

```bash
./build/configure.sh -B out/build/ubuntu-x64 --prepare-deps \
  -DCOHAVORA_LINUX_PRODUCT_UI=ON -DCOHAVORA_ENABLE_AUTOMATION_WS=ON
cmake --build out/build/ubuntu-x64 --parallel
./out/build/ubuntu-x64/src/app/Cohavora
```

如需使用自定义 Qt SDK（例如旧版静态 Qt 5.15.18），请先执行 `python3 build/prepare/prepare.py --webrtc-only` 仅拉取固定 WebRTC SDK，再传入 `--qt-root "$QT_ROOT"` 替代 `--prepare-deps`（`--prepare-deps` 不能与自定义 `--qt-root` 同用）。

#### 方式二：使用 CMake 预设构建（`ubuntu-x64`）

```bash
python3 build/prepare/prepare.py
cmake --preset ubuntu-x64 \
  -DCOHAVORA_WEBRTC_PACKAGE_PROFILE="$PWD/deps/webrtc/metadata/package.json"
cmake --build --preset ubuntu-x64
./out/build/ubuntu-x64/src/app/Cohavora
```

在原生 Wayland 会话下程序会自动优先选用 `wayland` QPA（也可显式指定 `QT_QPA_PLATFORM=wayland`），X11 会话使用 `QT_QPA_PLATFORM=xcb`，两种运行环境分别验收。若已有构建目录后改用另一套 Qt SDK，重新配置时追加 `-U 'Qt5*_DIR' -U 'Qt6*_DIR' -DQT_ROOT="$QT_ROOT"` 清除旧缓存后再重建。完整 UI 同时链接 Qt 与 WebRTC 各自的 JPEG 实现，构建会通过 [build/isolate_linux_jpeg.py](../../build/isolate_linux_jpeg.py)（使用 Python 3、`nm` 和 `objcopy`）在构建目录隔离 Chromium JPEG 遗漏的两个内部数据表并核对指纹，不修改 `deps/` 原件。

Linux 完整 UI 的关键平台边界如下：

- **屏幕／窗口共享（Wayland 与 X11）**：原生 Wayland 会话优先使用桌面 ScreenCast Portal 后端与 PipeWire 1.0+，支持基于 `SPA_META_VideoDamage` 的静态帧降频，经系统选择器单次授权捕获（详见 [Wayland capture](../../src/media/linux/README.md)）；非 Wayland Portal 会话自动回退至原生 X11 采集后端（[src/media/linux/x11_capture.cpp](../../src/media/linux/x11_capture.cpp)，动态加载 `XShm`／`XComposite`／`XRandR`，同样支持静态帧降频）。
- **系统音频共享**：采用 PulseAudio 播放流 monitor（兼容 `pipewire-pulse`），输出独立 `ScreenShareAudio` 轨道，排除本进程声音，最多混合 32 路。`prepare.py` 默认拉取的 Ubuntu WebRTC v5 Release 库（SHA-256 `dd1fd38aa911fdf949b309f21e23fd522f7530b791e9b29572f1d66b11a5f601`）已完成双轨音频隔离校验，可显式追加 `-DCOHAVORA_LINUX_SYSTEM_AUDIO_VERIFIED=ON` 启用（仅限 Release 依赖 ABI；因 PulseAudio 重初始化缺陷仍阻断完整音频重连验收，该开关默认保持 `OFF`）。
- **Linux 硬件视频编码**：v5 SDK 包含 NVENC／CUDA、QSV／VAAPI DRM 与隔离 `libcohavora_vaapi_runtime.so.1` 后端，产品开关 `COHAVORA_LINUX_HW_ENCODERS` 默认 `OFF`。显式开启时 CMake 核验 sender factory ABI 与运行时指纹，但 Linux 真实 GPU 实机互通与性能仍待独立验收；详见 [依赖准备说明](../../build/prepare/README.md)。
- **远程控制与安全边界**：原生 Wayland 支持发起远程控制请求（严格 Set1/E0 键位映射；XCB 控制端因需独立 XKB 校验保持禁用），Linux 被控输入注入因本地输入优先与紧急停止安全能力不足而禁用；共享批注、本地麦克风／扬声器自测及 Linux E2EE Required 同样保持禁用。
- **凭据存储**：登录状态异步保存到 Secret Service（GNOME Keyring），密码不落盘，缺少或拒绝密钥环时仅保留当次内存会话而不回退明文文件。Ubuntu 24.04 自带 `gnome-keyring 46.1-2ubuntu0.2` 存在取消解锁提示崩溃的已知上游缺陷，开发预览可不勾选“记住登录”，详见 [Ubuntu 打包说明](../../packaging/linux/README.md)。

---

## `build/configure.bat` / `build/configure.sh` 常用参数参考

[build/configure.bat](../../build/configure.bat)（Windows）与 [build/configure.sh](../../build/configure.sh)（Linux）均转发至 [build/configure.py](../../build/configure.py)（要求 Python 3.8+ 与 CMake 3.25+），定位为 **Windows x64 / Linux x64 宿主构建配置包装器**（`x64-windows-static` / `x64-linux`）。Android、HarmonyOS NEXT 与 Apple 纯内核交叉编译请直接使用对应的 `kernel-*` CMake 预设。

| 常用参数 | 用途说明 |
| --- | --- |
| `--prepare-deps` | 在 CMake 配置前调用 `build/prepare/prepare.py` 准备 `DEPS_DIR`（默认 `./deps`）依赖；可配合 `--qt-archive`、`--libraries-src`、`--webrtc-archive`、`--no-repair` |
| `--offline` | 复用已有依赖并禁用 vcpkg 源站下载（与 `--prepare-deps` 互斥） |
| `--vcpkg-only` | 仅 Linux：预安装 `build/vcpkg` 的 `desktop-ui` 依赖，不执行 CMake 配置 |
| `--webrtc-root` / `--tdesktop-libs` / `--qt-root` / `--deps-dir` | 指定自定义外部依赖目录（Windows 用 `--tdesktop-libs`，Linux 用 `--qt-root`；指定自定义路径时不可与 `--prepare-deps` 同用） |
| `-B`、`-G`、`-A`、`--build-type`、`-D...` | 自定义构建目录、生成器/架构、构建类型（`Debug` / `Release` / `RelWithDebInfo` / `MinSizeRel`）或透传任意 CMake `-D` 参数 |

执行 `.\build\configure.bat --help` 或 `./build/configure.sh --help` 可查看全部选项。

---

## Android 客户端与 JNI 内核构建

Android 客户端（`arm64-v8a`，`minSdk 24`，`compileSdk / targetSdk 35`）采用 `共享 C++ 核心 -> src/kernel_jni/ JNI -> Kotlin/Compose UI` 架构，无等价 Kotlin 回退状态机（由 Gradle `verifyNoKotlinKernelFallbacks` 任务强制门禁）。

1. **前置准备**：安装 JDK 17+、Android SDK 35 与 Android NDK（设置环境变量 `ANDROID_NDK_HOME`），按 [build/vcpkg/vcpkg.json](../../build/vcpkg/vcpkg.json) 通过 vcpkg 安装 `arm64-android` 依赖（`asio`、`flatbuffers`、`libwebp`、`nlohmann-json`、`openssl`、`pffft`、`protobuf`、`spdlog`、`yyjson`、`zlib`），准备宿主机可执行 `protoc`，并从 [cohavora-archive](https://github.com/a980374208/cohavora-archive/releases) 拉取带 `cohavora_bssl` 前缀的 Android `arm64-v8a` WebRTC SDK 到 `deps/webrtc-android-arm64`（元数据见 [webrtc-android-arm64-package.json](../../build/prepare/webrtc-android-arm64-package.json)，审查配置见 [webrtc-android-arm64-profile.json](../../build/prepare/webrtc-android-arm64-profile.json)）：
   ```powershell
   python build/prepare/prepare.py --android-webrtc-only
   ```
2. **交叉编译 `libcohavora_kernel_jni.so`**：
   ```powershell
   # 开发预设（RelWithDebInfo）
   cmake --preset kernel-android-arm64 `
     -DCOHAVORA_HOST_PROTOC="E:/path/to/host/protoc.exe"
   cmake --build --preset kernel-android-arm64

   # Release 预设（关闭 COHAVORA_ENABLE_AUTOMATION_WS）
   cmake --preset kernel-android-arm64-release `
     -DCOHAVORA_HOST_PROTOC="E:/path/to/host/protoc.exe"
   cmake --build --preset kernel-android-arm64-release
   ```
   预设默认开启 `COHAVORA_BUILD_KERNEL_ONLY=ON`、`COHAVORA_BUILD_JNI=ON`、`COHAVORA_ANDROID_NATIVE_H264=ON` 及 16 KB 页对齐链接参数，分别输出至 `out/build/kernel-android-arm64/` 与 `out/build/kernel-android-arm64-release/`。
3. **构建 Android 应用**：
   ```powershell
   .\android\gradlew.bat -p android :app:assembleDebug --parallel --max-workers=$env:NUMBER_OF_PROCESSORS
   ```
   `:core-kernel:stageDebugKernel` 优先提取 `out/build/kernel-android-arm64/libcohavora_kernel_jni.so`，`:core-kernel:stageReleaseKernel` 优先提取 `out/build/kernel-android-arm64-release/libcohavora_kernel_jni.so`（缺失时互为回退，也可通过 `-PcohavoraJni=<绝对路径>` 显式指定）。可选配套插件 APK 位于 `:plugin-ai-litert`、`:plugin-ai-qnn`（含 `v68`／`v69`／`v73`／`v75`／`v79` HTP flavor）与 `:plugin-asr`（Vosk）。`AutomationWsHost` 仅编入 `debug` 与 `localRelease`（`release` 与 `directRelease` 使用 `automationWsStub`）。最小会话宿主样例见 [Android 会话宿主说明](../../samples/android_kernel_host/README.md)。

---

## HarmonyOS NEXT 客户端与 NAPI 内核构建

HarmonyOS NEXT 客户端（`harmony/`，`compatibleSdkVersion` 与 `targetSdkVersion` 为 `6.0.0(20)`）采用 `共享 C++ 核心 -> 双 C11 ABI -> libcohavora_ohos_napi.so -> ArkTS/ArkUI` 架构，集成 `OHAudio`、`AVCodec` 与 `OH_NativeBuffer` 零拷贝视频链路。

1. **前置准备**：设置 `OHOS_SDK_NATIVE` 环境变量，通过 vcpkg 准备 `arm64-ohos`（`RelWithDebInfo`）、`arm64-ohos-static-stl`（`Release`）或 `x64-ohos` 依赖及宿主机 `protoc`，并拉取固定版本 HarmonyOS WebRTC SDK：
   ```powershell
   python build/prepare/prepare.py --ohos-webrtc-only
   ```
2. **交叉编译 C++ 内核与 `cohavora_ohos_napi`**：
   ```powershell
   # arm64-v8a 开发版（RelWithDebInfo，OHOS_STL=c++_shared）
   cmake --preset kernel-ohos-arm64 -DCOHAVORA_HOST_PROTOC="E:/path/to/host/protoc.exe"
   cmake --build --preset kernel-ohos-arm64

   # arm64-v8a 发布版（Release，OHOS_STL=c++_static，arm64-ohos-static-stl，关闭 AutomationWS）
   cmake --preset kernel-ohos-arm64-release -DCOHAVORA_HOST_PROTOC="E:/path/to/host/protoc.exe"
   cmake --build --preset kernel-ohos-arm64-release

   # 或 x86_64 模拟器预设：
   # cmake --preset kernel-ohos-x86_64 -DCOHAVORA_HOST_PROTOC="E:/path/to/host/protoc.exe"
   # cmake --build --preset kernel-ohos-x86_64
   ```
3. **暂存原生库至 `harmony/core_kernel/libs/`**：调用 [harmony/scripts/stage_native_libs.py](../../harmony/scripts/stage_native_libs.py)（默认 `--build-type relwithdebinfo`；Release 请传入 `--build-type release --arch arm64-v8a`，脚本会自动检测静态 C++ STL 并跳过 `libc++_shared.so`）：
   ```powershell
   python harmony/scripts/stage_native_libs.py --build-type relwithdebinfo
   # Release：
   # python harmony/scripts/stage_native_libs.py --build-type release --arch arm64-v8a
   ```
4. 使用 DevEco Studio 打开 `harmony/` 目录（或调用 `hvigorw`）构建 HarmonyOS 多模块应用。按 [harmony/hvigorfile.ts](../../harmony/hvigorfile.ts)，Release 构建强制要求签名环境变量（`COHAVORA_OHOS_STORE_FILE`、`COHAVORA_OHOS_STORE_PASSWORD`、`COHAVORA_OHOS_KEY_ALIAS`、`COHAVORA_OHOS_KEY_PASSWORD`、`COHAVORA_OHOS_PROFILE`、`COHAVORA_OHOS_CERTPATH`）与 64 位十六进制 `COHAVORA_OHOS_UPDATE_PUBLIC_KEY_HEX`（仅本地混淆验证可设 `COHAVORA_OHOS_ALLOW_LOCAL_UNSIGNED_RELEASE=1`）；本地调试签名自动读取未跟踪的 `harmony/.sign/sign-config.json5`。原生钩子与 ABI 契约见 [HarmonyOS NEXT 原生架构与构建契约](../../build/prepare/WEBRTC-OHOS.md)。

---

## 跨平台纯 C++ 内核与 Apple（macOS / iOS）宿主构建

启用 `COHAVORA_BUILD_KERNEL_ONLY=ON` 时，工程不依赖 Qt、`tdesktop` 或桌面媒体采集层，自动禁用命令行示例（`COHAVORA_BUILD_SAMPLES=OFF`），仅构建跨平台纯 C++ 核心（`cohavora_kernel_rtc`）及双 C11 ABI 静态库（`cohavora_kernel_c` v4、`cohavora_business_c` v1）。开发期纯内核预设提供同名 `--workflow` 预设；Release 纯内核预设（`kernel-*-release`）提供 `--preset` 配置与构建预设（请依次执行 `cmake --preset <预设>` 与 `cmake --build --preset <预设>`）：

| 目标平台 | 配置 / 构建预设 | 默认构建目标 |
| --- | --- | --- |
| Windows x64 | `kernel-win64-relwithdebinfo` | `cohavora_kernel_rtc`、`cohavora_business_c`、`cohavora_kernel_c` |
| Linux x64 | `kernel-linux-x64-relwithdebinfo` | `cohavora_kernel_rtc`、`cohavora_business_c`、`cohavora_kernel_c` |
| Android arm64-v8a | `kernel-android-arm64` / `kernel-android-arm64-release` | 上述三个目标 + `cohavora_kernel_jni` |
| HarmonyOS NEXT arm64 / x86_64 | `kernel-ohos-arm64` / `kernel-ohos-arm64-release` / `kernel-ohos-x86_64` | 上述三个目标 + `cohavora_ohos_napi` |
| macOS arm64（macOS 13+）— *仅骨架* | `kernel-macos-arm64-relwithdebinfo` / `kernel-macos-arm64-release` | `cohavora_kernel_rtc`、`cohavora_business_c`、`cohavora_kernel_c` |
| iOS arm64 真机／模拟器（iOS 13+）— *仅骨架* | `kernel-ios-arm64` / `kernel-ios-arm64-release` / `kernel-ios-arm64-simulator` | 上述三个目标 + `cohavora_ios_host` |

> **Apple 端现状说明（仅存在骨架，暂未适配）**：`macOS` 与 `iOS (arm64)` 目前仅提供纯内核 CMake 预设、双 C11 ABI / Swift modulemap（`CohavoraKernelC`、`CohavoraBusinessC`）、VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent` 接口契约，以及 Objective-C++ iOS 宿主骨架（[samples/ios_kernel_host/README.md](../../samples/ios_kernel_host/README.md)），**尚未完成完整客户端 UI 及 Apple 端真机适配**。若在装有 Xcode 的 macOS 主机上继续完善与编译，需另外准备 `arm64-osx`／`arm64-ios`／`arm64-ios-simulator` 的 vcpkg 依赖、宿主机 `protoc` 及带 `cohavora_bssl` 前缀的 Apple WebRTC SDK，详见 [Apple 内核架构与构建契约](../../build/prepare/WEBRTC-MACOS.md)。

---

## 运行命令行示例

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

---

## 代码结构

| 路径 | 主要职责 |
| --- | --- |
| `src/app/` | 桌面应用入口（Windows／Linux 完整 UI 与 Ubuntu 基础会议版）、启动参数解析与自动化宿主桥接 |
| `src/kernel/`、`src/kernel_c/`、`src/business_c/` | 跨平台纯 C++ 内核运行时，以及双 C11 ABI 静态库（`cohavora_kernel_c` v4 与 `cohavora_media_effect_c`、`cohavora_business_c` v1，含 Swift `module.modulemap`） |
| `src/kernel_jni/` | Android 客户端与宿主机 JVM 单元测试共用的 JNI 桥接层（`cohavora_kernel_jni`） |
| `src/kernel_ohos_napi/` | HarmonyOS NEXT NAPI 桥接层，导出双 C11 ABI、特效与 XComponent 渲染器（`cohavora_ohos_napi`） |
| `src/core/` | 房间、参与者、音视频与数据轨道、会议协调器、通讯录／日程／1v1 呼叫／在线状态策略及本地 WAV 会议录音器 |
| `src/core/whiteboard/`、`src/core/remote_control/` | 协作白板文档／协议／控制器，以及远程控制与屏幕共享批注状态机 |
| `src/agent/` | AI Copilot 协调器、会议工具注册表、流式 ASR 语音识别适配、实时同传翻译与智能会议纪要服务 |
| `src/net/` | 会议业务 HTTP 接口、用户事件流（SSE）、登录会话与安全凭据存储（DPAPI／Secret Service） |
| `src/signal/` | LiveKit WebSocket 信令连接、区域选择与重连状态机 |
| `src/rtc/`、`src/media/`、`src/plugin/` | WebRTC 媒体管线、音频滤波插件与上行降噪、可选硬编／HEVC 解码、跨端音视频特效插件管线及各平台媒体适配 |
| `src/render/` | 有界最新帧路由器、跨平台原生视频帧零拷贝契约及 DirectX 11 / OpenGL 渲染后端（默认 `COHAVORA_BUILTIN_RENDER_BACKENDS=ON` 静态链入主程序并保持 C ABI 边界） |
| `src/visual_effects/`、`web/theme_designer/` | 跨端动态玻璃主题引擎（QRhi/QSB 与 GLSL 着色器、`.cohatheme` 包编解码）及独立离线 WebGL 1/2 主题工作台（可选 Emscripten WASM 校验） |
| `src/platform/`、`src/update/` | 系统硬件探测、桌面外壳／锁屏／通知平台封装，以及统一 Ed25519 更新清单验签、Windows `WinVerifyTrust` Authenticode 校验与鸿蒙有界 HAP 校验 |
| `src/ui/`、`src/ui/tdesktop/` | Qt 桌面界面（MVD 列表与树组件、主题、多语言翻译、白板、视频画布、遥测图表）及 UI 基础子模块 |
| `src/e2ee/`、`src/rpc/`、`src/automation/` | 端到端加密密钥与帧加解密状态、RPC 消息定义、仅限本地回环的自动化 WebSocket 服务 |
| `src/telemetry/`、`web/perf_score_dashboard/` | 性能指标统计、默认关闭的白盒性能探针、崩溃证据／Minidump、稳定性账本、日志脱敏、诊断报告导出及独立零依赖本地性能评分面板 |
| `android/` | Android Kotlin + Jetpack Compose 多模块工程（`:app`、6 个 `:core-*`、7 个 `:feature-*` 与 3 个可选 `:plugin-*` 模块：`:plugin-ai-litert`、`:plugin-ai-qnn`、`:plugin-asr`） |
| `harmony/` | HarmonyOS NEXT ArkTS / ArkUI 多模块工程（`entry`、6 个 `core_*` 与 8 个 `feature_*` 模块）及 `harmony/scripts/`（`stage_native_libs.py`、`verify_ohos_gates.py`、`verify_ohos_release.py`） |
| `protos/` | LiveKit 信令、指标与会议业务 Protobuf 定义，构建时生成 C++ 代码 |
| `samples/` | 命令行示例、Android／iOS 内核宿主骨架与 Android 离线界面原型 |
| `cmake/`、`build/`、`packaging/` | CMake 模块、配置辅助脚本、vcpkg 清单、固定依赖准备脚本，以及 Windows／Linux／Android 打包与签名更新清单工具 |

阅读桌面端源码可从 [桌面入口](../../src/app/main_meeting_app.cpp) 开始，沿着 [会议协调器](../../src/core/meeting_coordinator.cpp) 阅读到 [Room 实现](../../src/core/room.cpp)；阅读跨端内核桥接可从 [C11 内核接口](../../src/kernel_c/cohavora_kernel_c.h)、[C11 业务接口](../../src/business_c/cohavora_business_c.h) 与 [JNI 桥接目录](../../src/kernel_jni/) 入手。

---

## 常见问题

**找不到 Visual Studio 18 2026 生成器。** 确认已安装 VS 2026 和支持它的 CMake（推荐 CMake 4.3 或更新版本）。切换生成器或架构时请使用新的构建目录。

**找不到 Asio、Protobuf、spdlog、yyjson、FlatBuffers、PFFFT 或 mimalloc。** 检查 `VCPKG_ROOT` 是否指向已完成 bootstrap 的 vcpkg，并确认首次配置可以安装 [build/vcpkg/vcpkg.json](../../build/vcpkg/vcpkg.json) 中的依赖。请在首次 CMake 配置前设置该环境变量。

**已经安装 Qt，为什么还提示缺少依赖？** 桌面端使用固定版本的静态 Qt SDK 及配套库（Windows 与 Ubuntu 默认均为锁定静态 Qt 6.11.0，Ubuntu 另兼容自定义旧版静态 Qt 5.15.18），普通动态系统 Qt 安装不能直接替代。请先运行 `python build/prepare/prepare.py`；需要从源码重编依赖或接入审查版编解码／E2EE 扩展包时参阅 [依赖构建说明](../../build/prepare/README.md)。

**依赖下载失败，能使用本地压缩包吗？** 可以通过 `python build/prepare/prepare.py --qt-archive "<Qt归档路径>" --webrtc-archive "<WebRTC归档路径>"` 提供预先下载的固定归档。文件大小与 SHA-256 必须匹配对应平台的元数据（Windows 为 [libraries-archive.json](../../build/prepare/libraries-archive.json) 与 [webrtc-package.json](../../build/prepare/webrtc-package.json)，Ubuntu 为 [linux-packages.json](../../build/prepare/linux-packages.json)）；vcpkg 依赖仍需另外准备。

**可以离线配置吗？** 在仓库根目录执行 `python build/configure.py --offline`，但需要提前备齐所需子模块、Qt／WebRTC 依赖树、vcpkg 工具及依赖缓存。它禁用 vcpkg 源站下载，不会自动补齐缺失依赖；`--offline` 与 `--prepare-deps` 不能同时使用。

**能启动界面，但无法加入会议。** 先确认使用的是 LiveKit 直连还是业务服务入会。直连需要正确的 WebSocket 地址（如 `wss://...`）和有效房间 JWT；业务模式需要正确的会议服务地址、账号权限和会议号（本地 HTTP 业务服务须带 `--debug` 启动）。随后检查网络、服务状态及设备权限。
