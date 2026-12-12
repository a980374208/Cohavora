# 参与 Cohavora 贡献

[English](CONTRIBUTING.md) · [返回中文首页](README_zh_CN.md) · [开发构建指南](guides/BUILD_zh_CN.md)

感谢你关注并参与 **Cohavora**！无论是修复某端的兼容问题、打磨桌面/移动端体验，还是完善 C++20 实时音视频内核，我们都非常欢迎你的贡献。

---

## PR 提交流程

- **小修复 / 体验优化**：直接 Fork 仓库并提交 PR 即可（尽量让一个 PR 只聚焦一件事）。经过人工审阅并跑通相应测试的 **AI 辅助 PR** 同样欢迎。
- **较大新功能、跨端改造或 ABI 变更**：建议先[开 Issue](https://github.com/a980374208/Cohavora/issues) 简单对齐方向再动手，避免返工——尤其是涉及 `src/kernel_c/`、`src/business_c/` 双 C11 ABI 或五端共享协议的改动。
- **无需手动改版本号**：PR 中不需要手动修改 `CMakeLists.txt` 的 `PROJECT_VERSION` 或维护变更日志；合并时会保留原作者提交记录与贡献者标记。

---

## 合入前验证

请按修改涉及的端与目标运行对应构建与测试：

- **Windows x64 桌面 / 核心**：
  ```powershell
  cmake --build --preset windows-x64
  ctest --preset windows-x64
  ```
- **Ubuntu 24.04 x64**：
  ```bash
  cmake --build --preset ubuntu-x64
  ctest --preset ubuntu-x64
  ```
- **Android 门禁检查**（改动 `android/` 或 `src/kernel_jni/` 时）：
  ```powershell
  .\android\gradlew.bat -p android verifyNoKotlinKernelFallbacks
  ```
- **纯内核 / HarmonyOS NEXT / Apple**：确认对应的 `kernel-*` 预设可正常编过，且不要把 Qt 或桌面采集头文件引入 `COHAVORA_BUILD_KERNEL_ONLY=ON` 目标。

---

## 项目工程边界与红线

为保证 Cohavora 在五个平台上保持一致的稳定性、性能与安全性，提交代码时请遵守以下边界：

1. **核心单一真源与禁回退红线**：
   会话生命周期、媒体意图、E2EE 策略、本地 WAV 录音、AI Copilot / ASR 编排、白板与远程控制状态均沉淀在共享 C++20 核心（`src/core/`、`src/kernel/`、`src/agent/`），并通过 `cohavora_kernel_c`、`cohavora_business_c`、JNI 或鸿蒙 NAPI 暴露。**禁止**在 Kotlin 或 ArkTS 层新增等价回退状态机或静默吞掉 `UnsatisfiedLinkError` 降级。
2. **线程模型与生命周期边界**：
   网络与 WebRTC 异步回调必须收敛到 `Session Strand` 串行处理。禁止在回调线程中直接操作 Qt Widget 或 D3D11 immediate context，并须正确拦截离会、重连及代次（generation）过期后的迟到回调。
3. **安全与隐私红线**：
   - 严禁将 LiveKit JWT 令牌、账号凭据、签名证书或 Ed25519 私钥提交进仓库。
   - `E2EE Required` 必须严格 fail-closed，未接入通过验证的原生 E2EE 后端时拒绝降级为明文。
   - 桌面端明文 `http://` 业务请求仅限 `--debug` 开发模式；自动化 WebSocket 仅限本机回环；诊断日志输出前须完成脱敏。
4. **桌面 UI 与无障碍规范**：
   - 新增或重构的列表、树、表格须采用 Qt 的 **View + Delegate + Model** 架构（`QListView` / `QTreeView` / `QTableView` + `QAbstractItemModel` + `QStyledItemDelegate`，避免使用 `QListWidget` / `QTreeWidget` / `QTableWidget`）。
   - 保持 Windows UI Automation（可访问名称、焦点顺序、键盘导航）并复用现有 `AppTheme` 样式。
5. **ABI 与第三方许可边界**：
   - Windows 桌面构建保持静态 `/MT` CRT 与 Qt/WebRTC ABI 一致性（性能分析请使用 `RelWithDebInfo`）。
   - 遵守 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) 中的第三方许可证边界，避免在默认发行构建中引入不兼容的 GPL 依赖。
