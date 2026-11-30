# Cohavora Android Kernel Host (`arm64-v8a` Pathfinder)

本目录为纯 C++ 内核通过极薄 C11 ABI（`cohavora_kernel_c` `v1-rc`）与 JNI（`libcohavora_kernel_jni.so`）接入 Android `arm64-v8a`（API 24+，启用 16KB 页对齐）的最小宿主骨架。

## 前置依赖准备

1. **Android `arm64-android` vcpkg 依赖**：
   ```powershell
   $env:ANDROID_NDK_HOME="C:\Users\<user>\AppData\Local\Android\Sdk\ndk\25.2.9519653"
   vcpkg install asio protobuf spdlog zlib openssl nlohmann-json --triplet=arm64-android
   ```
2. **宿主机 `protoc`**：需在当前构建机具备可执行 `protoc`（可通过 `-DCOHAVORA_HOST_PROTOC=<path/to/protoc>` 显式传入）。
3. **带 `BORINGSSL_PREFIX=cohavora_bssl` 的 Android `arm64-v8a` WebRTC SDK**（Linux 构建机基于 WebRTC NDK 工具链编出）：
   - `WEBRTC_ROOT/lib/{Debug,Release}/libwebrtc.a`
   - `WEBRTC_ROOT/prefix/{Debug,Release}/boringssl_prefix_symbols.h`
   - `WEBRTC_ROOT/generated/{Debug,Release}/build/chromeos_buildflags.h`

## 交叉配置与构建 `libcohavora_kernel_jni.so`

```powershell
cmake --preset kernel-android-arm64 `
  -DWEBRTC_ROOT="E:/path/to/cohavora-webrtc-android-arm64" `
  -DCOHAVORA_HOST_PROTOC="E:/path/to/host/protoc.exe"
cmake --build --preset kernel-android-arm64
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
