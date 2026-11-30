# iOS arm64 内核宿主

在安装 Xcode 与 iPhoneOS SDK 的 macOS 主机上设置 `VCPKG_ROOT`，准备 `arm64-ios` 依赖、在 macOS 上运行的 protoc，以及以 `cohavora_bssl` 为前缀的 iPhoneOS arm64 WebRTC SDK。预设的最低系统版本是 iOS 13。

```sh
cmake --preset kernel-ios-arm64 -DWEBRTC_ROOT="$IOS_WEBRTC_ROOT" -DCOHAVORA_HOST_PROTOC="$HOST_PROTOC"
cmake --build --preset kernel-ios-arm64
```

在同一 CMake 工程的 iOS 应用中链接 `cohavora_ios_host`，导入 `CohavoraRoomHost.h`。在宿主串行队列创建实例并调用 `connectTo:token:completion:context:`。通过借用的 `room` 接入白板、媒体或数据接口。C 回调捕获的数据需在回调期间复制，UI 更新切回主队列。完成后调用 `close`，待 Room 回调排空后释放运行时。宿主骨架产物是静态库，最终应用链接、签名、真机连房和 TLS 正反例须在 Apple 环境验证。
