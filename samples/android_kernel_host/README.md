# Cohavora Android 会话宿主（arm64-v8a）

本目录为纯 C++ 内核通过极薄 C11 ABI（`cohavora_kernel_c` `v1-rc`）与 JNI（`libcohavora_kernel_jni.so`）接入 Android `arm64-v8a`（API 24+，启用 16KB 页对齐）的最小宿主骨架。

样例应用名为 Cohavora Kernel Sample，应用 ID 为 `com.cohavora.host`。它与产品共用 `android/core-kernel` 的 JNI 声明、TLS 桥接和内核打包任务。独立构建样例时，模块产物写入样例自身的构建目录。

样例结果用于 ABI 加载、收帧和资源退出检查。产品验收使用 `android/app` 的产品 APK，记录应用 ID、APK SHA-256、内核 Build ID 与会话角色。远端画面的 Bitmap 预览用于样例验证，产品 EGL 渲染使用产品入口单独验收。

## Kotlin / Compose 会话页

在 Android Studio 从完整仓库打开本目录，或使用 JDK 17+ 和 Android SDK 35，通过产品的 Gradle Wrapper 构建。先按下文构建 Android JNI，再打包 APK。

```powershell
$Jobs = [Environment]::ProcessorCount
cmake --build --preset kernel-android-arm64 --target cohavora_kernel_jni --parallel $Jobs
.\android\gradlew.bat -p samples/android_kernel_host :assembleDebug --parallel --max-workers=$Jobs
adb install -r samples/android_kernel_host/build/outputs/apk/debug/CohavoraAndroidHost-debug.apk
```

Gradle 默认打包产品构建目录中的 `libcohavora_kernel_jni.so`，可通过 `-PcohavoraJni=<绝对路径>` 指定另一个 arm64 JNI 库。保留 `ANDROID_NDK_HOME` 可让 Gradle 使用同一 NDK 剥离包内调试符号。启动后以 WSS 地址和已签发的房间令牌进房。Debug 包可接入 `ws://127.0.0.1` 的回环测试服务。

界面从 ViewModel 观察会话状态和成员快照。成员快照包含没有发布轨道的参会者。麦克风默认关闭，授权后可发布 Opus 音轨；静音同步更新本地采集和 SFU 的轨道状态，进入后台会暂停采集。首版远端预览使用 I420，渲染工作线程持有并释放 JNI 帧引用，Compose 接收绘制结果。

## 前置依赖准备

1. **Android `arm64-android` vcpkg 依赖**：
   ```powershell
   $env:ANDROID_NDK_HOME="C:\Users\<user>\AppData\Local\Android\Sdk\ndk\25.2.9519653"
   vcpkg install asio protobuf spdlog zlib openssl nlohmann-json --triplet=arm64-android
   ```
2. **宿主机 `protoc`**：需在当前构建机具备可执行 `protoc`（可通过 `-DCOHAVORA_HOST_PROTOC=<path/to/protoc>` 显式传入）。
3. **带 `BORINGSSL_PREFIX=cohavora_bssl` 的 Android `arm64-v8a` WebRTC SDK**（从 `a980374208/webrtc_hardEncoder` 自动拉取并校验至 `deps/webrtc-android-arm64`，或手动指定 `WEBRTC_ROOT`）：
   ```powershell
   python build/prepare/prepare.py --android-webrtc-only
   ```
   - `WEBRTC_ROOT/lib/{Debug,Release}/libwebrtc.a`
   - `WEBRTC_ROOT/prefix/{Debug,Release}/boringssl_prefix_symbols.h`
   - `WEBRTC_ROOT/generated/{Debug,Release}/build/chromeos_buildflags.h`

## 交叉配置与构建 `libcohavora_kernel_jni.so`

```powershell
cmake --preset kernel-android-arm64 `
  -DCOHAVORA_HOST_PROTOC="E:/path/to/host/protoc.exe"
cmake --build --preset kernel-android-arm64 --parallel $env:NUMBER_OF_PROCESSORS
```

输出动态库位于 `out/build/kernel-android-arm64/libcohavora_kernel_jni.so`（已配置 `-Wl,-z,max-page-size=16384` 与 `-fvisibility=hidden` 仅导出 JNI 入口符号）。

## 真机/模拟器验收清单

1. **加载与符号隔离**：在 Android `arm64-v8a` 应用打包加载 `libcohavora_kernel_jni.so`，确认 `CohavoraKernelBridge.nativeAbiTag()` 返回 `"v1-rc"`，且无 BoringSSL/OpenSSL 符号冲突或系统库缺失。
2. **最小会话闭环**：`nativeInit` -> `nativeCreateRoom` -> `nativeConnectAsync` -> `nativeConfigureWhiteboard` + `nativeSubmitWhiteboardStroke` 收发同步消息 -> `nativeDisconnectAsync` -> `nativeDestroyRoom` -> `nativeShutdown`。
3. **TLS 与 Network Security Config 验证**（WSS + HTTPS）：
   - 可信 CA + 匹配主机名通过；
   - 错主机名 / 不受信证书链拒绝；
   - 通过 `AndroidTlsTrustBridge` 验证应用 `network_security_config.xml` 中配置的用户/企业 CA 信任策略对原生 OpenSSL 链路实际生效。

## v1-rc 宿主调用

通过 `KernelV1.createRoom(runtime, events)` 一次安装媒体、数据、RPC 与 E2EE 监听。用 `createVideo` / `createAudio` 创建采集源，推入直接缓冲区或 PCM，再用 `publishVideo` / `publishAudio` 发布。异步提交返回 0 表示已受理，最终状态由 `Result` 接收。Room 关闭会取消未投递的回调。UTF-8 文本和 RPC 负载使用显式长度的字节数组。

`Events.onVideo` 收到一份帧引用，可以转交其他线程。需要多个所有者时调用 `retainFrame`，消费完成后对每一份持有引用调用一次 `releaseFrame`。CPU 路径可调用 `frameInfo` / `copyPlane`。原生描述符可用时，宿主须将 GPU 退休同步交给最后一次释放。发布成功的 DataTrack 由宿主调用 `destroyDataTrack`。在宿主队列上协调 Room、采集源与运行时的销毁，避免销毁后再次传入句柄。
