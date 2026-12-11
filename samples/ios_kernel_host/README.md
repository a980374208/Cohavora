# iOS arm64 内核宿主

在安装 Xcode 与 iPhoneOS SDK 的 macOS 主机上设置 `VCPKG_ROOT`，准备 `arm64-ios` 依赖、在 macOS 上运行的 protoc，以及以 `cohavora_bssl` 为前缀的 iPhoneOS arm64 WebRTC SDK。预设的最低系统版本是 iOS 13。

```sh
cmake --preset kernel-ios-arm64 -DWEBRTC_ROOT="$IOS_WEBRTC_ROOT" -DCOHAVORA_HOST_PROTOC="$HOST_PROTOC"
cmake --build --preset kernel-ios-arm64
```

在同一 CMake 工程的 iOS 应用中链接 `cohavora_ios_host`，通过 Swift Bridging Header 导入 `CohavoraRoomHost.h`。在宿主串行队列创建实例并调用 `connectTo:token:completion:context:`。通过借用的 `room` 与 `runtime` 接入白板、媒体特效、弹幕/投票或业务策略接口：

- **域 A（媒体特效与 AI 降噪）**：通过 `registerMediaPackDirectory:` / `importChvpackAtPath:requireE2eeSignature:outStatus:` 导入 Ed25519 签名 `.chvpack` 模型包（iOS 编译期硬禁用外部 `dlopen`，仅使用内置静态插件 + CoreML / Vision + Metal 3-Pass `CVPixelBuffer` 零拷贝渲染），通过 `attachVideoEffectSource:` / `setVideoEffectConfigJson:` 挂接视频特效，并通过 `setAudioDenoiseMode:forSource:pluginId:optionsJson:` 与 `applyAudioSession3ADirectiveForSource:outDirective:error:` 联动 `AVAudioSession` 3A 策略（保硬件 AEC、按需关闭冗余硬件 NS）。
- **域 B（生物识别策略真源）**：通过 `CohavoraBiometricPolicyBridge` 调用 `cohavora_biometric_policy_evaluate`、`cohavora_biometric_policy_on_logout_choice` 与 `cohavora_biometric_policy_on_server_rejection`。
- **域 C（弹幕与投票）**：通过 `configureDanmaku:callbacks:`、`sendDanmaku:retryAfterMs:`、`configurePoll:callbacks:`、`exportPollSnapshotForPollId:format:outStatus:` 等接入房间弹幕与纯会中投票。
- **域 D（远控 120Hz 输入整形）**：通过 `CohavoraRemoteControlInputShaper` 消费 `cohavora_rc_input_shaper_*`。
- **域 E（聊天去重与撤回鉴权）**：通过 `CohavoraChatTextDeduplicator` 消费 `cohavora_chat_text_dedup_*`、`cohavora_chat_format_remote_ui_id` 与 `cohavora_chat_can_remote_recall`。

C 回调捕获的数据需在回调期间复制，UI 更新切回主队列。完成后调用 `close`（自动执行 `cohavora_room_danmaku_retire` 与 `cohavora_room_poll_retire`），待 Room 回调排空后释放运行时。宿主骨架产物是静态库，最终应用链接、签名、真机连房和 TLS 正反例须在 Apple 环境验证。

## 实名投票详情

使用 UIKit 的宿主可导入 `CohavoraPollVotersViewController.h`。由应用持有 `CohavoraRoomHost`，在主队列使用该宿主。用户打开可见的实名投票时，使用 `initWithHost:pollId:title:optionTitles:` 创建详情页并推入 `UINavigationController`。页面会加载首批名单，点击「加载更多投票人」后追加名单。失败时可重试原批次，尾页会隐藏加载入口。

宿主收到投票状态更新时，将名单可见性同步给 `setResultsVisible:`。结果权限收回、投票移除或离会时传入 `NO`，以清除名单和待处理请求。自定义页面也可直接调用 `requestPollDetailAsyncForPollId:offset:completion:userData:`，从 `0` 开始，使用响应中的 `detail_next_offset` 加载后续批次，直至 `detail_has_more` 为假。
