# Contributing to Cohavora

[简体中文](CONTRIBUTING_zh_CN.md) · [Back to README](../README.md) · [Build Guide](guides/BUILD.md)

Thank you for helping improve **Cohavora**! Whether you are fixing a platform quirk, polishing UI/UX, or extending the C++20 real-time kernel, contributions are warmly welcomed.

---

## Pull Request Workflow

- **Small Fixes & UX Polish**: Fork the repository and submit a PR directly (aim to keep one PR focused on one clear change). AI-assisted PRs are welcome as long as you have reviewed the diff and run the relevant checks.
- **New Features, Cross-Platform Changes, or ABI Updates**: Please [open an Issue](https://github.com/a980374208/Cohavora/issues) first to align on design and platform boundaries before writing substantial code — especially when touching `src/kernel_c/`, `src/business_c/`, or cross-end capabilities.
- **No Manual Version Bumps**: Do not manually change `PROJECT_VERSION` in `CMakeLists.txt` or add changelog entries in feature/fix PRs. Original author commits and contributor attribution are preserved on merge.

---

## Pre-Merge Verification

Run the checks covering the platforms and targets you modified:

- **Windows x64 Desktop / Core**:
  ```powershell
  cmake --build --preset windows-x64
  ctest --preset windows-x64
  ```
- **Ubuntu 24.04 x64**:
  ```bash
  cmake --build --preset ubuntu-x64
  ctest --preset ubuntu-x64
  ```
- **Android Guardrail Check** (when modifying `android/` or `src/kernel_jni/`):
  ```powershell
  .\android\gradlew.bat -p android verifyNoKotlinKernelFallbacks
  ```
- **Pure Kernel / HarmonyOS / Apple**: Verify the corresponding `kernel-*` preset compiles cleanly without introducing Qt or desktop headers into `COHAVORA_BUILD_KERNEL_ONLY=ON` targets.

---

## Project Boundaries & Redlines

To keep Cohavora fast, secure, and maintainable across five platforms, please respect these architectural rules:

1. **Single Source of Truth (No Shadow State Machines)**:
   Core session lifecycle, media intent, E2EE policy, local WAV recording, AI Copilot / ASR orchestration, and whiteboard/remote-control state belong in the shared C++20 core (`src/core/`, `src/kernel/`, `src/agent/`) and are exposed through `cohavora_kernel_c`, `cohavora_business_c`, JNI, or HarmonyOS NAPI. Do **not** add duplicate fallback state machines or silent `UnsatisfiedLinkError` fallbacks in Kotlin or ArkTS.
2. **Thread & Lifetime Ownership**:
   Async network and WebRTC callbacks must serialize through `Session Strand`. Never access Qt widgets or D3D11 immediate contexts from WebRTC callback threads, and handle late callbacks after leave/reconnect/generation expiry cleanly.
3. **E2EE & Security Redlines**:
   - Never commit LiveKit JWT tokens, business credentials, signing certificates, or Ed25519 private keys.
   - Keep `E2EE Required` fail-closed (never silently downgrade to plaintext when a verified native E2EE backend is unavailable).
   - Keep plaintext `http://` business connections gated behind `--debug` on desktop, keep automation WebSocket loopback-only, and redact secrets from diagnostic logs.
4. **Desktop UI & Accessibility Consistency**:
   - New or refactored lists, trees, and tables must use Qt's **Model / View / Delegate** architecture (`QListView` / `QTreeView` / `QTableView` + `QAbstractItemModel` + `QStyledItemDelegate` — avoid `QListWidget` / `QTreeWidget` / `QTableWidget`).
   - Preserve Windows UI Automation accessibility names, focus order, and keyboard navigation, and reuse existing `AppTheme` styling.
5. **ABI & License Hygiene**:
   - Keep static `/MT` CRT and Qt/WebRTC ABI consistency on Windows (`RelWithDebInfo` for profiling/metrics).
   - Respect third-party license boundaries documented in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) (avoid introducing incompatible GPL dependencies into default builds).
