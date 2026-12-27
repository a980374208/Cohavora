# Development & Multi-Platform Build Guide

[中文版](BUILD_zh_CN.md) · [Back to README](../../README.md) · [Packaging Guide](PACKAGING.md)

Complete preset definitions live in [CMakePresets.json](../../CMakePresets.json). The repository also provides [build/configure.bat](../../build/configure.bat) (Windows) and [build/configure.sh](../../build/configure.sh) (Linux), which forward to [build/configure.py](../../build/configure.py) for one-step `--prepare-deps`, dependency validation, offline caching, and custom build options.

- [Joining Your First Meeting](#joining-your-first-meeting)
- [Windows Desktop Builds (VS 2026 & CLion / Ninja)](#windows-desktop-builds-vs-2026--clion--ninja)
- [Ubuntu 24.04 x64 Source Builds](#ubuntu-2404-x64-source-builds)
- [`build/configure.bat` / `build/configure.sh` Common Options](#buildconfigurebat--buildconfiguresh-common-options)
- [Android Client & JNI Kernel Build](#android-client--jni-kernel-build)
- [HarmonyOS NEXT Client & NAPI Kernel Build](#harmonyos-next-client--napi-kernel-build)
- [Cross-Platform Pure C++ Kernel & Apple (macOS / iOS)](#cross-platform-pure-c-kernel--apple-macos--ios)
- [Running CLI Samples](#running-cli-samples)
- [Code Structure](#code-structure)
- [FAQ](#faq)

---

## Joining Your First Meeting

This repository provides the client and real-time kernel implementations. Live calls require an accessible LiveKit server; account login, scheduled meetings, contacts, and 1-on-1 calling also require a Cohavora Server business backend.

- **Minimal clients** (`ubuntu-meeting` and [samples/android_kernel_host/](../../samples/android_kernel_host/)) prompt directly for a LiveKit WebSocket URL and room token on startup.
- **Full clients** (Windows, `ubuntu-product`, Android, HarmonyOS NEXT) support both guest LiveKit direct join and business account login:

### Method 1: Direct Connect with LiveKit URL & Token
Ideal for verifying real-time A/V and in-meeting collaboration against any existing LiveKit deployment:
1. Prepare a LiveKit WebSocket URL (for example, `wss://your-project.livekit.cloud`) and a valid room access token (JWT).
2. Launch the app, choose **Guest Access** on the login screen, and enter a display name.
3. Click **Join Meeting** and expand **Advanced LiveKit Connection**.
4. Enter the LiveKit URL and token to join (no meeting number is required in direct mode; issue distinct participant identities per client for multi-user tests).

### Method 2: Sign In with a Cohavora Business Backend
1. Open **Server Settings** on the login screen and enter your HTTPS business service URL (and registration URL if applicable).
2. Sign in to create instant meetings, schedule meetings, place 1-on-1 calls from the org tree/contacts, or join by meeting number.
3. Desktop builds only permit plaintext `http://` business endpoints when launched with `--debug`.

---

## Windows Desktop Builds (VS 2026 & CLion / Ninja)

**Prerequisites & Source Checkout**:
- **OS**: Windows x64
- **Visual Studio 2026** with the *Desktop development with C++* workload and Windows SDK (run commands in **VS 2026 Developer PowerShell**)
- **CMake >= 3.28** for presets (`3.25` minimum in `CMakeLists.txt`; **4.3+ recommended** for native `Visual Studio 18 2026` support)
- **Python 3.8+** (`python` on `PATH`), **Git**, and a bootstrapped **vcpkg** (`$env:VCPKG_ROOT`)

```powershell
git clone https://github.com/a980374208/Cohavora.git
cd Cohavora
git submodule update --init --recursive -- src/ui/tdesktop

# Bootstrap vcpkg in a separate directory if not already installed:
# git clone https://github.com/microsoft/vcpkg.git C:\dev\vcpkg
# & C:\dev\vcpkg\bootstrap-vcpkg.bat -disableMetrics
$env:VCPKG_ROOT = 'C:\dev\vcpkg'
```

### Option 1: Using `build/configure.bat` (Recommended)

[build/configure.bat](../../build/configure.bat) fetches and verifies the pinned Windows WebRTC m144 v5 (~288 MB) and static Qt 6.11.0 (~165 MB) archives, validates dependencies, and configures `out/build/manual` in one step (supports `--offline`, `--qt-archive`, `--webrtc-archive`, `--tdesktop-libs`, etc.; see the [options reference](#buildconfigurebat--buildconfiguresh-common-options)):

```powershell
.\build\configure.bat --prepare-deps
cmake --build out/build/manual --config Release --parallel

# Launch (pass --debug when connecting to local plaintext http:// business backends)
.\out\build\manual\src\app\Release\Cohavora.exe
```

### Option 2: Using CMake Presets (`cmake --workflow`)

Use `prepare.py` and the preset workflow directly to build the Release app target (`windows-x64-release`) into `out/build/windows-x64-release`:

```powershell
python build/prepare/prepare.py
cmake --workflow --preset windows-x64-release
.\out\build\windows-x64-release\src\app\Release\Cohavora.exe
```

### Option 3: AI-Assisted Windows Setup (First-Time Environment Setup)

Copy [build/prompts/windows-build-assistant.txt](../../build/prompts/windows-build-assistant.txt) to any coding assistant with local shell access — it probes your Visual Studio / CMake / vcpkg installation and walks through dependency setup and compilation step by step.

### Development & Debug Presets

Primary presets follow symmetric `<platform>-<arch>` naming where `configure`, `build`, `workflow`, and `test` share the same preset name. All build presets inherit `build-base` (`"jobs": 0`, full host logical-core parallelism with `/MP` enabled on MSVC), and `app-base` presets install to `out/install/<preset>`:

```powershell
# First-time configure + full-core RelWithDebInfo build (recommended for development & profiling)
cmake --workflow --preset windows-x64
.\out\build\windows-x64\src\app\RelWithDebInfo\Cohavora.exe

# Switch to Debug using the same multi-config build tree (no reconfigure needed)
cmake --build --preset windows-x64-debug
.\out\build\windows-x64\src\app\Debug\Cohavora.exe

# Run tests in parallel (automatically respects RUN_SERIAL / RESOURCE_LOCK)
ctest --preset windows-x64
```

- **ABI & CRT consistency**: `windows-x64` / `windows-x64-debug` retain application debug symbols while Qt and the default WebRTC SDK use the Release ABI with static `/MT` CRT. Never mix `/MD` or mismatched ABIs. Use `RelWithDebInfo` for performance and telemetry profiling.
- **Render backends & hardening**: `COHAVORA_BUILTIN_RENDER_BACKENDS=ON` is enabled by default (statically links DX11 and OpenGL render backends into `Cohavora.exe` while preserving the C ABI boundary; set `-DCOHAVORA_BUILTIN_RENDER_BACKENDS=OFF` only when standalone `renderers/*.dll` override modules are needed for tests/samples). Binary hardening (`COHAVORA_ENABLE_BINARY_HARDENING=ON`: CFG/CET/ASLR/NX) and Release LTO are enabled by default.
- Put machine-local overrides in an untracked `CMakeUserPresets.json` inheriting from the shared presets.

| Need | Preset | Notes & Targets |
| --- | --- | --- |
| Windows x64 Dev & Debug (VS 2026) | `windows-x64` / `windows-x64-debug` | Shares `out/build/windows-x64`; enables CLI samples and loopback automation service (`COHAVORA_ENABLE_AUTOMATION_WS=ON`). Legacy aliases: `windows-vs2026-dev`, `dev-debug`, `all-debug`. |
| Windows x64 Release App | `windows-x64-release` | Builds `cohavora_app` only, validates UI translation resources, disables automation service. Legacy aliases: `windows-vs2026-release`, `release`. |
| Windows x64 Release PGO | `windows-x64-pgo-gen` / `windows-x64-pgo-use` | Matching `--workflow` / `--build` presets for MSVC PGO profile instrumentation (`/LTCG:PGINSTRUMENT`) and profile-guided optimization (`/LTCG:PGOPTIMIZE`). |
| CLion / Ninja Multi-Config | `windows-clion` / `windows-clion-debug` / `windows-clion-release` | Uses `Ninja Multi-Config` and exports `compile_commands.json` under `out/build/windows-clion` (run inside an initialized x64 MSVC environment). |

---

## Ubuntu 24.04 x64 Source Builds

### Minimal Meeting Edition (`ubuntu-meeting`)

`ubuntu-meeting` does not require the `tdesktop` Git submodule. Install toolchain and X11/GL/font development packages first:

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

# Install vcpkg alongside the repo if not already available
git clone https://github.com/microsoft/vcpkg.git ../vcpkg
../vcpkg/bootstrap-vcpkg.sh -disableMetrics
export VCPKG_ROOT="$(realpath ../vcpkg)"
```

#### Option 1: Using `build/configure.sh` (Recommended)

[build/configure.sh](../../build/configure.sh) prepares the pinned dependencies (`deps/Libraries/linux64` & `deps/webrtc`) and configures `out/build/ubuntu` with `Ninja`, `vcpkg`, and `COHAVORA_WEBRTC_PACKAGE_PROFILE`:

```bash
./build/configure.sh --prepare-deps
cmake --build out/build/ubuntu --parallel
./out/build/ubuntu/src/app/Cohavora
```

#### Option 2: Using CMake Presets (`cmake --preset`)

```bash
python3 build/prepare/prepare.py
cmake --preset ubuntu-ninja-relwithdebinfo \
  -DCOHAVORA_WEBRTC_PACKAGE_PROFILE="$PWD/deps/webrtc/metadata/package.json"
cmake --build --preset ubuntu-meeting
./out/build/ubuntu/src/app/Cohavora
```

`prepare.py` (or `build/prepare/ubuntu.sh`, which also accepts `--webrtc-only`) fetches pinned static Qt 6.11.0 (~100 MB, including `Qt6WaylandClient`, Wayland/XCB QPA plugins, and `qsb`) and the Ubuntu WebRTC m144 v5 dual-config SDK (~282 MB, without GPL `x265`, with isolated LGPL VAAPI runtime) into `deps/Libraries/linux64` and `deps/webrtc` per [linux-packages.json](../../build/prepare/linux-packages.json). Offline/mirror archives can be supplied via `--qt-archive` and `--webrtc-archive`.

### Full UI Development Build (`ubuntu-x64`)

`ubuntu-x64` (output in `out/build/ubuntu-x64`; legacy packaging preset `ubuntu-product` outputs to `out/build/ubuntu-product`) builds the full shared desktop UI:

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

Full UI supports two static Qt SDK paths (selected automatically by `cmake/CohavoraQtDependencies.cmake` based on `QT_ROOT`):
- **Pinned static Qt 6.11.0 + QtWayland (default)**: Fetched automatically into `deps/Libraries/linux64` by `prepare.py` per [linux-packages.json](../../build/prepare/linux-packages.json) (includes `Qt6WaylandClient`, Wayland/XCB QPA plugins, `xdg-shell`, EGL client integration, and `qsb` for QRhi/QSB dynamic glass themes). `cmake/CohavoraQtDependencies.cmake` detects `lib/cmake/Qt6/Qt6Config.cmake` automatically with conditional `Qt6WaylandClient` compilation.
- **Legacy compatibility: custom static Qt 5.15.18 + QtWayland**: If you pass a custom Qt 5 SDK via `QT_ROOT` / `--qt-root`, CMake falls back to Qt 5.15.18 (requires a matching static `Qt5WaylandClient` SDK built from Qt `v5.15.18-lts-lgpl` commit `5a85cd79f9e16f9191d7187aa4b9f34b3f2c969b`; enable `accessibility-atspi-bridge` in QtBase for AT-SPI accessibility testing).

#### Option 1: Using `build/configure.sh` (Recommended)

```bash
./build/configure.sh -B out/build/ubuntu-x64 --prepare-deps \
  -DCOHAVORA_LINUX_PRODUCT_UI=ON -DCOHAVORA_ENABLE_AUTOMATION_WS=ON
cmake --build out/build/ubuntu-x64 --parallel
./out/build/ubuntu-x64/src/app/Cohavora
```

To use a custom Qt SDK (for example, legacy static Qt 5.15.18), prepare WebRTC only with `python3 build/prepare/prepare.py --webrtc-only` and pass `--qt-root "$QT_ROOT"` instead of `--prepare-deps` (`--prepare-deps` cannot be combined with a custom `--qt-root`).

#### Option 2: Using CMake Presets (`ubuntu-x64`)

```bash
python3 build/prepare/prepare.py
cmake --preset ubuntu-x64 \
  -DCOHAVORA_WEBRTC_PACKAGE_PROFILE="$PWD/deps/webrtc/metadata/package.json"
cmake --build --preset ubuntu-x64
./out/build/ubuntu-x64/src/app/Cohavora
```

> When switching Qt SDKs on an existing build directory, pass `-U 'Qt5*_DIR' -U 'Qt6*_DIR' -DQT_ROOT="$QT_ROOT"`. [build/isolate_linux_jpeg.py](../../build/isolate_linux_jpeg.py) isolates internal Chromium JPEG symbol tables in the build directory without touching `deps/`.

Key Linux full-UI platform boundaries:
- **Screen / Window Share (Wayland & X11)**: Uses ScreenCast Portal + PipeWire 1.0+ on Wayland (with `SPA_META_VideoDamage` static-frame throttling; see [src/media/linux/README.md](../../src/media/linux/README.md)) and automatically falls back to native X11 capture ([src/media/linux/x11_capture.cpp](../../src/media/linux/x11_capture.cpp), dynamically loading `XShm` / `XComposite` / `XRandR`, also with static-frame throttling) outside Wayland portal sessions.
- **System Audio Share**: PulseAudio playback monitor (`pipewire-pulse` compatible) on an independent `ScreenShareAudio` track (up to 32 mixed streams, self-process audio excluded). Enable explicitly for Release ABI with `-DCOHAVORA_LINUX_SYSTEM_AUDIO_VERIFIED=ON` (kept `OFF` by default due to an upstream PulseAudio re-init reconnect limitation).
- **Linux Hardware Video Encoding**: v5 SDK includes NVENC/CUDA, QSV/VAAPI DRM, and isolated `libcohavora_vaapi_runtime.so.1`; `COHAVORA_LINUX_HW_ENCODERS` defaults to `OFF`. See [build/prepare/README.md](../../build/prepare/README.md).
- **Remote Control & Security**: Native Wayland supports initiating remote control (`Set1/E0` mapping; XCB controller keyboard mapping remains disabled pending verified XKB mapping); controlled-side input injection, shared annotation, local audio loopback test, and Linux E2EE Required remain disabled.
- **Credential Storage**: Uses Secret Service (GNOME Keyring) with no plaintext fallback. Ubuntu 24.04 `gnome-keyring 46.1-2ubuntu0.2` has a known upstream crash when canceling an unlock prompt; leave "Remember login" unchecked in dev preview (see [packaging/linux/README.md](../../packaging/linux/README.md)).

---

## `build/configure.bat` / `build/configure.sh` Common Options

Both [build/configure.bat](../../build/configure.bat) (Windows) and [build/configure.sh](../../build/configure.sh) (Linux) forward to [build/configure.py](../../build/configure.py) (requires Python 3.8+ and CMake 3.25+) and target x64 host desktop builds (`x64-windows-static` / `x64-linux`). Cross-compiled targets (Android, HarmonyOS NEXT, Apple kernels) use their dedicated `kernel-*` CMake presets directly.

| Option | Purpose |
| --- | --- |
| `--prepare-deps` | Run `build/prepare/prepare.py` into `DEPS_DIR` (default `./deps`) before CMake configuration (supports `--qt-archive`, `--libraries-src`, `--webrtc-archive`, `--no-repair`) |
| `--offline` | Use existing dependencies and disable vcpkg origin downloads (mutually exclusive with `--prepare-deps`) |
| `--vcpkg-only` | Linux only: pre-install `build/vcpkg` `desktop-ui` dependencies without running CMake |
| `--webrtc-root` / `--tdesktop-libs` / `--qt-root` / `--deps-dir` | Point to custom external SDKs (`--tdesktop-libs` on Windows, `--qt-root` on Linux; cannot combine custom roots with `--prepare-deps`) |
| `-B`, `-G`, `-A`, `--build-type`, `-D...` | Override build directory, CMake generator/architecture, build type (`Debug` / `Release` / `RelWithDebInfo` / `MinSizeRel`), or pass any CMake `-D` cache option |

Run `.\build\configure.bat --help` or `./build/configure.sh --help` for the complete flag reference.

---

## Android Client & JNI Kernel Build

Android (`arm64-v8a`, `minSdk 24`, `compileSdk / targetSdk 35`, 16 KB page alignment) runs `Shared C++ Core -> src/kernel_jni/ -> Kotlin/Compose UI` with zero Kotlin fallback state machines (enforced by Gradle `verifyNoKotlinKernelFallbacks`).

1. **Prerequisites**: Install JDK 17+, Android SDK 35, Android NDK (`ANDROID_NDK_HOME`), vcpkg `arm64-android` dependencies per [build/vcpkg/vcpkg.json](../../build/vcpkg/vcpkg.json) (`asio`, `flatbuffers`, `libwebp`, `nlohmann-json`, `openssl`, `pffft`, `protobuf`, `spdlog`, `yyjson`, `zlib`), host `protoc`, and fetch the Android `arm64-v8a` WebRTC SDK ([webrtc-android-arm64-package.json](../../build/prepare/webrtc-android-arm64-package.json)):
   ```powershell
   python build/prepare/prepare.py --android-webrtc-only
   ```
2. **Cross-compile `libcohavora_kernel_jni.so`**:
   ```powershell
   # Development (RelWithDebInfo)
   cmake --preset kernel-android-arm64 `
     -DCOHAVORA_HOST_PROTOC="E:/path/to/host/protoc.exe"
   cmake --build --preset kernel-android-arm64

   # Release (disables COHAVORA_ENABLE_AUTOMATION_WS)
   cmake --preset kernel-android-arm64-release `
     -DCOHAVORA_HOST_PROTOC="E:/path/to/host/protoc.exe"
   cmake --build --preset kernel-android-arm64-release
   ```
3. **Build Android App**:
   ```powershell
   .\android\gradlew.bat -p android :app:assembleDebug --parallel --max-workers=$env:NUMBER_OF_PROCESSORS
   ```
   `:core-kernel:stageDebugKernel` prefers `out/build/kernel-android-arm64/libcohavora_kernel_jni.so`, and `:core-kernel:stageReleaseKernel` prefers `out/build/kernel-android-arm64-release/libcohavora_kernel_jni.so` (each falls back to the other if absent; override either with `-PcohavoraJni=<path>`). Optional companion plugin APKs live under `:plugin-ai-litert`, `:plugin-ai-qnn` (`v68` / `v69` / `v73` / `v75` / `v79` HTP flavors), and `:plugin-asr` (Vosk). `AutomationWsHost` is compiled into `debug` and `localRelease` only (`release` and `directRelease` use `automationWsStub`). See [samples/android_kernel_host/README.md](../../samples/android_kernel_host/README.md) for the minimal host sample.

---

## HarmonyOS NEXT Client & NAPI Kernel Build

The HarmonyOS NEXT client (`harmony/`, `compatibleSdkVersion` / `targetSdkVersion` `6.0.0(20)`) uses `Shared C++ Core -> Dual C11 ABI -> libcohavora_ohos_napi.so -> ArkTS/ArkUI` with `OHAudio`, `AVCodec`, and `OH_NativeBuffer` zero-copy video pipelines.

1. **Fetch HarmonyOS WebRTC SDKs** (`arm64-v8a` device / `x86_64` simulator) after setting `OHOS_SDK_NATIVE` and preparing vcpkg `arm64-ohos` (`RelWithDebInfo`), `arm64-ohos-static-stl` (`Release`), or `x64-ohos` dependencies:
   ```powershell
   python build/prepare/prepare.py --ohos-webrtc-only
   ```
2. **Cross-compile C++ Kernel + `cohavora_ohos_napi`**:
   ```powershell
   # arm64-v8a Dev (RelWithDebInfo, OHOS_STL=c++_shared)
   cmake --preset kernel-ohos-arm64 -DCOHAVORA_HOST_PROTOC="E:/path/to/host/protoc.exe"
   cmake --build --preset kernel-ohos-arm64

   # arm64-v8a Release (OHOS_STL=c++_static, arm64-ohos-static-stl, COHAVORA_ENABLE_AUTOMATION_WS=OFF)
   cmake --preset kernel-ohos-arm64-release -DCOHAVORA_HOST_PROTOC="E:/path/to/host/protoc.exe"
   cmake --build --preset kernel-ohos-arm64-release

   # Or x86_64 simulator:
   # cmake --preset kernel-ohos-x86_64 -DCOHAVORA_HOST_PROTOC="E:/path/to/host/protoc.exe"
   # cmake --build --preset kernel-ohos-x86_64
   ```
3. **Stage native libraries into `harmony/core_kernel/libs/`** using [harmony/scripts/stage_native_libs.py](../../harmony/scripts/stage_native_libs.py) (default `--build-type relwithdebinfo`; pass `--build-type release --arch arm64-v8a` for Release, which detects static C++ STL and skips `libc++_shared.so`):
   ```powershell
   python harmony/scripts/stage_native_libs.py --build-type relwithdebinfo
   # For Release:
   # python harmony/scripts/stage_native_libs.py --build-type release --arch arm64-v8a
   ```
4. Open `harmony/` in DevEco Studio (or build via `hvigorw`) to package the multi-module HarmonyOS application. Per [harmony/hvigorfile.ts](../../harmony/hvigorfile.ts), Release builds require signing env vars (`COHAVORA_OHOS_STORE_FILE`, `COHAVORA_OHOS_STORE_PASSWORD`, `COHAVORA_OHOS_KEY_ALIAS`, `COHAVORA_OHOS_KEY_PASSWORD`, `COHAVORA_OHOS_PROFILE`, `COHAVORA_OHOS_CERTPATH`) and a valid 64-hex `COHAVORA_OHOS_UPDATE_PUBLIC_KEY_HEX` (`COHAVORA_OHOS_ALLOW_LOCAL_UNSIGNED_RELEASE=1` bypasses this only for local obfuscation verification); local debug signing reads untracked `harmony/.sign/sign-config.json5` when present. See [WEBRTC-OHOS.md](../../build/prepare/WEBRTC-OHOS.md) for the full native hook and ABI contract.

---

## Cross-Platform Pure C++ Kernel & Apple (macOS / iOS)

With `-DCOHAVORA_BUILD_KERNEL_ONLY=ON`, Cohavora builds the pure C++20 core (`cohavora_kernel_rtc`) and dual C11 ABI static libraries (`cohavora_kernel_c` v4, `cohavora_business_c` v1) without Qt or `tdesktop`, and automatically disables CLI samples (`COHAVORA_BUILD_SAMPLES=OFF`). Dev kernel presets provide matching `workflow` presets; Release kernel presets (`kernel-*-release`) provide `configure` and `build` presets (`cmake --preset <name>` followed by `cmake --build --preset <name>`):

| Target Platform | Preset | Built Targets |
| --- | --- | --- |
| Windows x64 | `kernel-win64-relwithdebinfo` | `cohavora_kernel_rtc`, `cohavora_business_c`, `cohavora_kernel_c` |
| Linux x64 | `kernel-linux-x64-relwithdebinfo` | `cohavora_kernel_rtc`, `cohavora_business_c`, `cohavora_kernel_c` |
| Android arm64-v8a | `kernel-android-arm64` / `kernel-android-arm64-release` | Above + `cohavora_kernel_jni` |
| HarmonyOS NEXT arm64 / x86_64 | `kernel-ohos-arm64` / `kernel-ohos-arm64-release` / `kernel-ohos-x86_64` | Above + `cohavora_ohos_napi` |
| macOS arm64 (macOS 13+) — *Skeleton only* | `kernel-macos-arm64-relwithdebinfo` / `kernel-macos-arm64-release` | `cohavora_kernel_rtc`, `cohavora_business_c`, `cohavora_kernel_c` |
| iOS arm64 / Simulator (iOS 13+) — *Skeleton only* | `kernel-ios-arm64` / `kernel-ios-arm64-release` / `kernel-ios-arm64-simulator` | Above + `cohavora_ios_host` |

> **Apple Platform Status (Skeleton Only / Not Yet Adapted)**: `macOS` and `iOS (arm64)` currently provide only the pure C++ kernel presets, dual C11 ABI / Swift modulemaps (`CohavoraKernelC`, `CohavoraBusinessC`), VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent` contract hooks, and the Objective-C++ iOS host skeleton ([samples/ios_kernel_host/README.md](../../samples/ios_kernel_host/README.md)). Full desktop/mobile UI apps and real-device Apple client adaptations are **not yet implemented**. On a macOS host with Xcode, you would also need `arm64-osx` / `arm64-ios` / `arm64-ios-simulator` vcpkg dependencies, host `protoc`, and Apple WebRTC SDKs with the `cohavora_bssl` symbol prefix; see [WEBRTC-MACOS.md](../../build/prepare/WEBRTC-MACOS.md).

---

## Running CLI Samples

Windows `windows-x64` enables `-DCOHAVORA_BUILD_SAMPLES=ON` by default (Ubuntu builds the first two when `-DCOHAVORA_BUILD_SAMPLES=ON` is set):

| Target | Purpose |
| --- | --- |
| `simple_room` | Connect to a LiveKit room, publish sample A/V, observe participant events, optional E2EE |
| `simple_rpc` | Demonstrate RPC calls between room participants |
| `cohavora_media_broadcaster` | Windows only: capture and publish mic, system audio, or camera via WASAPI/DirectShow |

```powershell
cmake --build --preset windows-x64 --target simple_room
.\out\build\windows-x64\samples\RelWithDebInfo\simple_room.exe --help
```

Pass `--url` / `--token` or `LIVEKIT_URL` / `LIVEKIT_TOKEN`. `simple_room` requires `wss://` by default; set `COHAVORA_SAMPLE_ALLOW_INSECURE_TRANSPORT=1` only when intentionally testing local plaintext `ws://` servers.

---

## Code Structure

| Path | Responsibility |
| --- | --- |
| `src/app/` | Desktop app entry points (`windows` / `linux`), CLI option parsing, automation host bridge |
| `src/kernel/`, `src/kernel_c/`, `src/business_c/` | Pure C++20 runtime and dual C11 ABI static libraries (`cohavora_kernel_c` v4 + `cohavora_media_effect_c`, `cohavora_business_c` v1, with Swift `module.modulemap`) |
| `src/kernel_jni/` | Shared JNI bridge for Android client and host JVM unit tests (`cohavora_kernel_jni`) |
| `src/kernel_ohos_napi/` | HarmonyOS NEXT NAPI bridge exposing the dual C11 ABIs, effects, and XComponent renderer (`cohavora_ohos_napi`) |
| `src/core/` | Room, participants, tracks, `MeetingCoordinator`, contacts/calendar/1v1 call orchestration, local WAV recorder |
| `src/core/whiteboard/`, `src/core/remote_control/` | Collaborative whiteboard model/protocol/controller, remote control & shared annotation state machines |
| `src/agent/` | AI Copilot coordinator, meeting tool registry, streaming ASR adapters, real-time translator, meeting minutes |
| `src/net/` | Business HTTP APIs, SSE event stream, login session, secure credential store (DPAPI / Secret Service) |
| `src/signal/` | LiveKit WebSocket signaling, region selection, reconnect state machine |
| `src/rtc/`, `src/media/`, `src/plugin/` | WebRTC media pipeline, audio filters, hardware encoding / HEVC decode, platform capture, A/V effects plugins |
| `src/render/` | Bounded latest-frame router, zero-copy frame contracts, and DX11 / OpenGL render backends (statically linked by default via `COHAVORA_BUILTIN_RENDER_BACKENDS=ON`, keeping the C ABI boundary) |
| `src/visual_effects/`, `web/theme_designer/` | Cross-platform dynamic glass theme engine (QRhi/QSB & GLSL shaders, `.cohatheme` package codec) and standalone offline WebGL 1/2 theme studio with optional Emscripten WASM validator |
| `src/platform/`, `src/update/` | Hardware probing, desktop shell/lock-screen/notification adapters, unified Ed25519 update manifest verification, Windows `WinVerifyTrust` Authenticode checks, and HarmonyOS bounded HAP verification |
| `src/ui/`, `src/ui/tdesktop/` | Qt desktop UI (MVD lists/trees, theming, i18n, whiteboard, video canvas, telemetry charts) & UI toolkit submodule |
| `src/e2ee/`, `src/rpc/`, `src/automation/` | E2EE key/frame state, RPC schemas, loopback-only automation WebSocket server |
| `src/telemetry/`, `web/perf_score_dashboard/` | Metrics, default-off whitebox perf probes, crash evidence / minidumps, stability ledger, log redaction, diagnostic bundle export, and standalone loopback PassMark Perf Score Dashboard |
| `android/` | Kotlin + Jetpack Compose multi-module Android project (`:app`, 6 `:core-*`, 7 `:feature-*`, and 3 optional `:plugin-*` modules: `:plugin-ai-litert`, `:plugin-ai-qnn`, `:plugin-asr`) |
| `harmony/` | ArkTS / ArkUI multi-module HarmonyOS NEXT project (`entry`, 6 `core_*`, and 8 `feature_*` modules) plus `harmony/scripts/` (`stage_native_libs.py`, `verify_ohos_gates.py`, `verify_ohos_release.py`) |
| `protos/` | LiveKit signaling, metrics, and Cohavora business Protobuf schemas |
| `samples/` | CLI samples, Android/iOS kernel host skeletons, Android UI prototypes |
| `cmake/`, `build/`, `packaging/` | CMake modules, `configure.py`, vcpkg manifest, pinned dependency scripts, multi-platform packaging & update tools |

---

## FAQ

- **Cannot find Visual Studio 18 2026 generator?** Ensure VS 2026 and a compatible CMake (3.28 minimum for presets, 4.3+ recommended) are installed; use a clean build directory when switching generators/architectures.
- **Cannot find Asio, Protobuf, spdlog, yyjson, FlatBuffers, PFFFT, or mimalloc?** Verify `$env:VCPKG_ROOT` points to a bootstrapped vcpkg directory before first CMake configure so [build/vcpkg/vcpkg.json](../../build/vcpkg/vcpkg.json) installs cleanly.
- **Qt is already installed — why are dependencies still missing?** Desktop builds require the pinned static Qt SDKs (pinned static Qt 6.11.0 on both Windows and Ubuntu, with legacy custom Qt 5.15.18 compatibility on Ubuntu); standard dynamic system Qt installations cannot be substituted. Run `python build/prepare/prepare.py`, or see [build/prepare/README.md](../../build/prepare/README.md) to rebuild dependencies from source.
- **Download failures — can I use local archives?** Yes: `python build/prepare/prepare.py --qt-archive "<path>" --webrtc-archive "<path>"`. File sizes and SHA-256 digests must match [libraries-archive.json](../../build/prepare/libraries-archive.json), [webrtc-package.json](../../build/prepare/webrtc-package.json), or [linux-packages.json](../../build/prepare/linux-packages.json).
- **Can I configure offline?** Run `python build/configure.py --offline` once submodules, `deps/`, and vcpkg binary caches are already populated (cannot be combined with `--prepare-deps`).
- **UI launches, but cannot join a meeting?** Confirm whether you are using direct LiveKit (`wss://...` + valid room JWT) or Cohavora business server mode (requires valid HTTPS server URL, or `--debug` for local `http://`).
