---
name: cohavora-build-and-heap-guards
description: >-
  Cohavora 工程构建性能与长期常驻内存/堆防泄露规范。在以下任一场景必须启用：
  (1) 在本项目执行 CMake / MSBuild / Ninja / WebRTC / 第三方依赖编译或准备构建脚本时，确保默认最大限度利用宿主机的全部逻辑 CPU 核心；
  (2) 新增或修改 Windows 窗口与 UIA 生命周期、Qt 绘制/字体/SVG 图标、日志镜像或遥测 Checkpoint 常驻缓存、音视频缓冲释放、QSettings 落盘或运行多轮 P20/Heap ETW 长稳排查时。
---

# Cohavora 全速编译与跨轮常驻堆防泄露规范

本技能聚焦于 `Cohavora` 在本机研发与长稳压测中验证过的两类高频工程守则：**默认满核并发编译规范**，以及 **多轮 `join/share/leave` 场景下默认进程堆零慢泄露约束**。

---

## 一、编译默认最大限度利用 CPU 设备性能

除非用户在当前指令中明确要求限核/降载（例如控制后台发热或指定约 70% 占用率），否则本项目任何编译、依赖准备与原生打包流程均须**默认吃满全部逻辑 CPU 核心（100% 并发度）**，严禁沿用低并发默认值（如 `-j 2`、`--parallel 2` 或单核 MSBuild）。

### 1. CMake / MSBuild / Ninja 通用规则
- **禁止省略并行参数**：调用 `cmake --build` 时必须显式传入满核并发参数；使用环境内置逻辑核数：
  - **Windows PowerShell**：`$jobs = [Environment]::ProcessorCount`（或 `$env:NUMBER_OF_PROCESSORS`），传 `--parallel $jobs`；
  - **Linux**：`-j$(nproc)` / `--parallel $(nproc)`；
  - **macOS**：`-j$(sysctl -n hw.logicalcpu)` / `--parallel $(sysctl -n hw.logicalcpu)`。
- **Windows Visual Studio / MSBuild 特别约束**：
  - `cmake --build` 若不带 `--parallel`，MSBuild 默认仅单工程串行（`/m:1`）；必须传入 `--parallel $env:NUMBER_OF_PROCESSORS`（会透传为 `/m:N` 实现项目级并行）；
  - 同时保留 `cmake/CohavoraCompilerConfig.cmake` 为 MSVC 注入的 `/MP`（多处理器编译单个 `.vcxproj` 内的翻译单元），使“项目间 `/m` + 文件间 `/MP`”双层并发打满 CPU；
  - 仅针对受影响目标迭代编译时（`--target <targets...>`），同样保持满核 `--parallel $env:NUMBER_OF_PROCESSORS`。
- **环境变量兜底**：执行批处理构建或嵌套调用（如 `ctest --build-and-test`、外部子工程构建）时，预先设置 `CMAKE_BUILD_PARALLEL_LEVEL` 为逻辑 CPU 核数（如 `$env:CMAKE_BUILD_PARALLEL_LEVEL = [Environment]::ProcessorCount`）。

### 2. WebRTC 与第三方依赖脚本（`build/prepare/`）
- **`build/prepare/build_webrtc.py`**：其 CLI 参数 `--jobs` 默认值为 `"8"`，在高于 8 线程的机器上会限制编译吞吐。手动或通过脚本调用时必须显式传入满核参数：`--jobs <logical_cores>`。
- **`autoninja` / `Ninja`**：默认按逻辑核数并发，不要额外传低 `-j` 值（如 `-j 2`）。
- **`jom` / `make`**：使用 `jom -j%NUMBER_OF_PROCESSORS%` / `make -j$(nproc)`。
- **vcpkg**：若触发源码 port 编译，设置 `VCPKG_MAX_CONCURRENCY` 为逻辑核数。
- **Android / Gradle（`samples/android_kernel_host`）**：启用 `--parallel` 并配合 `--max-workers=<logical_cores>`。

### 3. 异常保护与缓存复用
- **仅在实测物理内存/虚拟内存告警或链接器/MSVC OOM 时才逐级降并发**（并向用户说明是由于 RAM 限制而非主动限核），不得在未遇瓶颈前预先折半 CPU 核数。
- 无 CMake/依赖输入变化时复用已有有效构建缓存（`RelWithDebInfo` / `build-debug`），不无故全量清仓重编。

---

## 二、长期常驻内存与多轮堆增长防复发约束

针对多轮 `join -> share -> 翻页 -> 日志/遥测 -> leave` 压测暴露出的慢泄露根因，涉及以下模块改动时必须严格遵守：

### 1. Windows UIA COM 与子窗口生命周期
- **独立浮窗/重型子窗退出不得只调 `hide()`**：托管渲染表面、独立工具窗或大列表窗体（如 `FloatingMemberListWindow`）在离会或不再显示时，须执行明确退役流程（`disconnect` -> 停渲染/定时器 -> `hide()` -> `deleteLater()`），禁止跨会话隐身挂载滞留。
- **严禁破坏 `ScopedUiaWindowCleanup` 清理链路**：
  - `src/app/main_meeting_app.cpp` 注册的 `ScopedUiaWindowCleanup` 在 Windows 上同时负责 `WM_DESTROY` 同步执行 `UiaReturnRawElementProvider(hwnd, 0, 0, nullptr)`，以及合并调度 `UiaDisconnectProvider` 断连已在 `QWindowsUiaProviderCache` 中但 `QAccessible::accessibleInterface(id) == nullptr` 的子级 `QWindowsUiaMainProvider`；
  - 任何原生事件过滤器不得吞掉 `WM_DESTROY` 导致其无法到达 `ScopedUiaWindowCleanup`。
- **列表/树/表格禁止每轮重建大量 `QWidget` 子控件**：按 `cross-platform-and-ui-mvd` 规范统一使用 `View + Delegate + Model`，避免触发海量 `QWindowsUiaMainProvider` 与 `UIAutomationCore.dll` 包装对象分配。

### 2. Qt 字体与绘制（严禁 `QFontCache` 驱逐抖动）
- **严禁在像素字号 QSS 下对 `font().pointSizeF()` 做算术派生**：
  - 本项目全局 QSS 使用 `px` 定义字号（例如 `13px`），此时 `widget->font().pointSizeF()` 返回 `-1.0`。
  - 禁止写出 `font.setPointSizeF(std::max(kMinPt, font.pointSizeF() - delta))`（每次会固定生成另一组 `pt` 字体引擎并挤爆 Qt 默认 `QFontCache` `min_cost`，诱发每轮周期性逐出并反复重载 CJK `cmap` / `kerning` 表）。
  - 高频重绘（如 `paintEvent`）优先统一复用 `font()` / `fontMetrics()`；如确需独立小字阶，须先检查 `pixelSize() > 0` 且全页面收敛到极少数固定离散字阶。
- **隐藏控件不得触发布局、样式重算或 Emoji 字体加载**：在 `!isVisible()` / `isHidden()` 时提前跳过 `setStyleVariant`、`setText` 和几何重算，尤其避免带 Emoji 文案（如 `🔄`/`⚠️`/`✅`）的隐藏横幅反复拉起 `Segoe UI Emoji` 引擎。
- **有限状态 SVG/位图图标须按状态缓存**：托盘或按钮在有限几个视觉状态间切换时，在所属控制器实例内部缓存已渲染 `QIcon`（随控制器在 `QGuiApplication` 销毁前释放，不使用进程级静态 `QPixmap`/`QIcon`），禁止每次切态重复解析 SVG。

### 3. 后台常驻队列、缓存与字符串（Telemetry / Logging）
- **高频写入或长驻 LRU/去重缓存禁止使用 `std::list` + `std::map`**：禁止逐项 `new` 链表/树节点引发堆碎片与大量小块常驻；优先使用连续 `std::vector` 槽位数组 + 开放定址哈希索引（或定长环形缓冲）。
- **缓存键与已验证状态严禁保留整份原始报文**：校验状态仅存定长摘要（如 `std::array<std::uint8_t, 32>` SHA-256 原始字节）与长度/版本号，禁止保留整份 `manifest` 原文或 64B 十六进制字符串作为常驻键值。
- **后台日志镜像热路径规范**（如 `MeetingLogConsoleWindow::diagnosticMirror`）：
  - 有限低基数或连续重复字段（`tag`、`component`、`severity`、`sessionId`、`operationId`）使用有界 `intern` 或单槽最近值缓存复用 `QString`；
  - 拼接字段使用 `QLatin1String` 与 `+=`，避免 `+` 生成临时串与倍增扩容；变长 `message` 入跨轮滞留队列前调用 `.squeeze()` 收紧多余 `capacity`；
  - 高频时间戳格式化禁止直接调用 `QDateTime::toString("hh:mm:ss.zzz")`（会触发 `QCalendarBackend`/`QLocale` 内部堆缓存与分配），常规时间范围须走线程安全 `localtime_s`/`localtime_r` 直写 12 字符缓冲，仅极端边界回退 `QDateTime`。

### 4. 音视频缓冲与配置落盘
- **大块媒体像素 `std::vector` 停流必须真正归还堆容量**：释放编码槽位或停流清理时必须用 `decltype(buf){}.swap(buf)`，禁止仅 `.clear()`；纯 GPU 纹理直通路径初始化阶段不得预分配 CPU fallback 像素缓冲区，须延后到首次 fallback 实际发生时按需分配。
- **`QSettings` 写入前必须做脏值比对**：在窗口关闭、移动、隐藏、置顶变更等回调中，仅当几何、屏幕名称或开关值相对上次已落盘快照确有变化时才构造 `QSettings` 写入，防止高频重复构造注册表/配置私有对象。

### 5. 多轮压测与 Heap ETW 实操红线
- **禁止仅以单轮启动退出未崩溃判定内存健康**：修改涉及上述区域后，需在 `RelWithDebInfo` 下执行多轮对比（如 4 轮 P20 短稳并观测 `C2->C4` 及后续稳态段 `released_heap.allocated_bytes` / `committed_bytes` 斜率）。
- **Heap ETW 抓包与短稳执行边界**（详见私有仓 `tests/runtime/tools/diagnostics/heap_etw/AGENTS.md`）：
  - **无损解析文件预算**：3 轮（C2→C3）`BufferSizeMB 512` 采集通常产生 17–21 GiB `heap.etl`，加上 `heap.etlx` 与 `report.json` 合计约 17–20 GiB；传入 `-HeapEtwMaxParseOutputMB` / `-MaxParseOutputMB` 时须设为 **`>= 24576`**（更大窗口按 `>= 32768`），禁止沿用 `16384`，否则写完 `report.json` 后会触发 `PARSE_FILE_BUDGET`；
  - **P20 短稳上限**：`-P20ShortSoak` 受远端 `product_pilot_remote.py` `2820s` 冻结观察预算约束，最多设为 **`4` 轮**（`4×240+1800=2760<=2820`，5 轮会直接 `REMOTE_READY_TIMEOUT`）；
  - **执行环境与互斥**：真桌面 UIA + Heap ETW 须在宿主机 `WinSta0\Default` 交互桌面执行；`-HeapEtwDiagnostic` 不与 `-P20ShortSoak` 或 `-NativeH265ScreenReceiver` 同用。
- **Heap ETW 抓包验收口径**：确认为无损抓包（`events_lost == 0`、`accounting.verdict == PASS`、`difference_bytes == 0`），并同时关注本进程与 `UIAutomationCore.dll`、`combase.dll`、`RPCRT4.dll` 等 COM/系统模块中 `>=10s`、`>=60s` 长寿命存活块是否协同下降。
- **P20 100 轮完整口径与短稳边界**：
  - 完整 P20 强制为 **100 轮**：正式 B14 Formal 须同进程完成 100 周期且产品生命周期 `>= 8` 小时（`WinSta0\Default` 物理桌面）；四端百路协同长稳须通过 `p20_cross_platform_mixed_meeting.py --mode 100s-soak --rounds 100 --require-full-p20` 执行，其中 `100s` 指 **100 路视频流**而非 100 轮，且四端 AutomationWS 轨道 `formal_credit=0`、不替代 B14 Windows UIA Formal；
  - 3/4/6/8 轮或 `-P20ShortSoak`（≤4 轮）仅为 `SHORT_SCOPED` 短稳抽检（`overall_status=PASS_SCOPED`、`full_p20_credit=0`、`formal_credit=0`），严禁冒充完整 P20 或提前输出 `<!-- GOAL_COMPLETE -->`；
  - 当代理运行环境处于 `WinSta0\exebox-*` 沙箱桌面导致 UIA Formal 被 `BLOCKED_SANDBOX_DESKTOP` 阻断时，必须停下向用户如实报告并请示切换物理桌面或显式授权 `--rounds 100` 协同长稳，严禁静默降级成短稳并宣称完成。
