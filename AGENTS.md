# Cohavora 项目规则

默认用中文，结论先行。本仓库维护 Cohavora 客户端和 C++20 共享核心。

## 仓库分工

- **当前业务服务端是 `../cohavora-server`（Go）**，音视频传输由 LiveKit 负责。客户端保留的旧协议名不能用来判断服务端实现。
- 联查 HTTP / WebSocket 接口先看服务端 `internal/transport`，鉴权、通话和会议逻辑看 `internal/service`，请求响应与事件看 `internal/dto`、`internal/events`，会议通知协议看 `proto/wire`。默认只读，用户明确授权后才修改服务端。
- 按需只读参考 `../client-sdk-cpp`（API、生命周期、Rust FFI）和 `../client-sdk-flutter`（事件、重连体验）。比较语义与能力，不照搬结构。C++ wrapper 不代表完整 Rust SDK 能力。

## 工作范围

- 开始时先用 `HEAD`、`git.exe --no-optional-locks -c core.fsmonitor=false status --short --branch` 及 `diff --stat`（或目标路径）轻量定界并判断是否委派专项角色；仅实际承担该范围的执行或主审角色深入读取完整 diff、日志及受影响的调用链、状态、资源归属、线程、持久化、UI 和安全出口。保留用户改动。
- 审查和诊断全程只读，不得产生临时文件或重定向写盘。Windows 直接用 `git.exe --no-optional-locks -c core.fsmonitor=false` 和 `python.exe -B`，避免批处理包装器误解析特殊字符、可选索引刷新、文件监视器同步写入和字节码写入。非 Windows 对应使用 `git --no-optional-locks -c core.fsmonitor=false` 和 `python3 -B`。源码检索优先用内置搜索工具。实现沿用现有模式，做最小必要改动。
- 未经明确要求，不 commit、push、发布、上传、reset、stash 或 checkout 用户工作。提交前核对 staged diff，混合范围按 hunk 处理。不自动修改 Reference、vendor、generated、子模块或外部仓库。
- 临时报告、草稿、排查笔记和命令输出禁止放在可提交目录。用 `git.exe -C ../Cohavora-test check-ignore -- out/<主题>/<文件>`（非 Windows 用 `git`）确认目标被忽略后再写入，无法确认时用仓库外的系统临时目录。

## 专项 agent 调度

仅主 agent 发起委派，用户指定的角色、范围和并行限制优先。按下表自动选用角色，其余任务由主 agent 直接处理。角色不可用时由主 agent 接手并说明复核限制。[新会话自动调度验收](.codex/README.md#新会话自动调度验收)仅在验收时查阅。

| 自动调用条件 | 角色 | 负责范围 |
| --- | --- | --- |
| 崩溃、异常状态、资源增长或测试失败且根因未明 | `debugger` | 只读定位首次异常，区分根因与假设 |
| 已授权且范围明确的 C++/Qt/WebRTC 实现或修复，涉及资源管理、异步时序或多处联动 | `cpp-pro` | 只写分配的文件或模块。仅要求审查或诊断时不修复 |
| 要求通用代码审查，或改动涉及公共接口、跨模块状态、并发、重连、持久化或安全风险 | `code-reviewer` | 只读审查行为回归、业务数据生成和事件发布 |
| 要求 Qt 审查，或改动影响信号接收、QObject 生命周期、交互、主题、布局、无障碍或原生窗口交接 | `qt_reviewer` | 只读审查 Qt 接收与呈现。仅引用 Qt 类型不触发 |

### 并行与交接

- **同一角色默认只启动一个实例**。仅当风险独立、主审差异不重叠、各组能独立得出结论且并行收益大于重复取证成本时，才拆给多个 `code-reviewer`。同一调用链、状态机或资源生命周期内的关联改动由同一主审负责，不按文件数、目录或平台机械拆分。
- **先派齐再等待**。轻量定界后，主 agent 在可用并发额度内先发出所有独立委派，再统一等待，空出名额就补派。不得预读实现、追踪调用链或解码日志。等待期间只处理未委派且不触发专项条件的独立范围，不自审高风险范围，不重复检索已委派内容。
- 拆分或委派前明确问题、主审范围和排除项。独立审查与诊断优先用 `fork_turns="none"`，交接适用指令、授权边界、`HEAD` 与比较基线、目标文件或原始日志路径，以及已执行的只读检查结果；**不传递主 agent 的预先推断或结论**。专项角色已获明确基线与范围时直接按分配范围取证，不重复全仓定界。已有主审时向其补充信息，发现重叠就合并，修订后只复核新差异及受影响的结论。
- 动态日志由诊断者一次读取原始字节，在内存中对同一份内容计算 SHA-256 并解码，记录路径、修改时间（UTC）与字节数。读取前后核对时间和大小，后续引用须匹配指纹。发生变化时分开记录，无法确认版本一致则标 `UNKNOWN`，不得拼接结论。
- 纯 Qt 变更只由 `qt_reviewer` 主审。业务与 Qt 均需审查时，以事件发布和接收为界并行分工。主 agent 汇总争议点，不重复全审。
- 依赖根因的修复在诊断确认后开始，审查针对稳定差异。同一文件、状态机或资源生命周期只允许一个写入者，包括主 agent。

### 汇总与裁决

- 专项报告须列明基线、已查范围、触发条件、关键位置与证据、影响及缺口。主 agent 收到阶段消息或最终报告后只核对这些字段和版本指纹，证据充分即采纳。不得为了确认位置、补行号或提升信心重新打开源码、读取 diff、检索调用链或解码日志。
- 只有证据缺失、结论冲突或输入变化时才补证。先指出具体缺口，交原主审复用已有记录，只补缺失事实或变化部分。仅原主审不可用且现有证据不足时，主 agent 才可核对指定位置，并说明理由，禁止沿调用链扩查。仍不能确认则标 `UNKNOWN`。
- 按根因合并重复发现，保留不同触发路径。按 P0–P3 列出位置、触发条件、证据和影响，另列假设、未完成项与验证缺口。无确认问题时说明覆盖范围，不逐份转贴角色报告。

## 验证与交付

- 主 agent 合并验证建议，选能覆盖风险的最小集合。每项验证只有一个执行者，未获委派的角色不自行构建、测试、启动应用或采集。同一构建目录、设备或测试会话不得并发争用。
- 输入、版本、哈希和环境匹配时，在跑的验证共享结果，已完成的复用有效证据。较大集合已覆盖的检查不再单跑。仅在失败、出现新差异或风险仍未解释时扩大范围。

| 任务 | 验证范围 |
| --- | --- |
| 文档、报告、agent 配置、提交整理 | 核对差异、引用和相关格式，不构建、不跑产品测试 |
| 局部代码 | 构建受影响目标，运行少量直接测试 |
| 跨模块、公共 API、状态、线程、资源归属、重连或安全 | 选择能覆盖风险的 focused 或 core 验证 |
| P0、重大架构、多个关联高风险变更、Snapshot/RC/Release 或窄范围不足 | 按需运行全量测试 |
| 结论依赖设备、服务、网络、界面或长稳 | 仅在授权范围内做对应实测，保留各项独立判定 |

结束前核对 diff 和 status。简述结果、实际验证、复用或跳过理由及剩余风险。未执行项按实标记 `NOT_RUN`、`DEFERRED` 或 `UNKNOWN`。构建、单测、静态检查通过不能证明运行时通过或可发布。修复 bug 要说明根因，有明确下一步建议时放在答复末尾。

## 构建与常驻内存

构建、准备依赖或编写构建脚本时，先使用 [cohavora-build-and-heap-guards](.agents/skills/cohavora-build-and-heap-guards/SKILL.md)。涉及 Windows 窗口/UIA 清理、Qt 绘制/字体/SVG、日志镜像、遥测缓存、媒体缓冲、`QSettings` 落盘、P20 或 Heap ETW 时也必须使用该技能。

- 从 `CMakePresets.json` 选择匹配工具链的产品预设。缓存有效且依赖和 CMake 输入未变时不重复 configure。多配置构建显式传 `--config`，性能与指标用 `RelWithDebInfo`，Debug 仅供调试。禁止混用 CRT、Qt 或 WebRTC ABI。
- 默认用全部逻辑核。显式指定 `cmake --build` 的 `--parallel` 和 `build_webrtc.py` 的 `--jobs`，跨项目传 `CMAKE_BUILD_PARALLEL_LEVEL`，MSVC 保留 `/MP`。仅用户要求限核或实际 OOM 时降并发。
- Windows Visual Studio/MSBuild 构建首次即在获准环境执行。需申请时保持原命令，说明 MSBuild 需要只读访问用户目录中的 Visual Studio/Windows SDK 定位信息。禁止先在沙箱试跑或将访问受限、SDK 定位失败直接判为源码错误。

## 会话、媒体与安全

- **状态**沿 `ASIO / Room / WebRTC callback -> Session Strand -> SessionRuntime -> immutable DTO / Qt queued signal -> UI` 传递。会话可变状态只有一个逻辑 owner。检查 Room、Participant、Track 的重连与生命周期，拒绝销毁、替换或 generation 过期后的回调。状态变更须贯通 SDK、native/business 和 Qt/UI。
- **启动**遵循 `Idle -> ConnectingRoom -> RoomConnected -> StartingLocalMedia -> InMeeting`。事务只有一个终态，失败必须回滚。Qt 不管理原生资源的生命周期。
- **视频**优先 `I420 -> bounded latest-frame router -> DX11`，回退 `I420 -> SIMD/libyuv -> QImage -> Qt`。GPU/CPU 后端互斥。回调线程不得访问 QWidget 或 D3D immediate context，不等待 UI/GPU。正常路径禁止 GPU 回读。
- **诊断**只接收类型化的安全摘要（typed safe summary）。业务、网络、状态和回调保留原始语义。检查 URL、WebSocket、close/exception、SDP/ICE、Qt 缓存与剪贴板、panic、proxy、region、refresh/reconnect 等相关出口，避免把敏感原文写入日志或报告。

## 跨平台实现

- **五端选型**涉及 Linux、macOS、Windows、Android、iOS 时，先核对逐端覆盖、实现和约束。若无法共用实现且有多种可行方案，或平台专属方案明显更优，**写相关代码前须比较方案并等待用户决定**。逐端说明兼容性、能力和回退，比较性能、实现与维护成本、风险，区分实测与推测并给出推荐理由。等待期间只查资料、源码和既有证据。其余情况可直接沿用既定架构或唯一合规实现。
- **平台差异**复用现有接口，隔离到 `*_win.*`、`*_mac.*`、`*_linux.*`、`*_android.*`、`*_ios.*`。明确回退条件、路径和能力，无回退时让调用方能识别不支持或失败。
- **共享核心**由 `cohavora_business_core` / `cohavora_kernel` 统一管理会话、媒体意图、附件、本地录制、远控、通话、日程、在线状态、纪要提取、重试、鉴权及网络路径判定。移动端 `src/main/` 禁止新增或保留 Kotlin/JVM 等价回退状态机、影子编解码器，禁止静默捕获 `LinkageError` / `UnsatisfiedLinkError` 降级。
- **Android** 新增核心能力经 `C++ Core -> src/kernel_jni/ -> fail-fast 薄桥接` 接入。用宿主机 `cohavora_kernel_jni` 跑真实 Gradle JVM 测试，通过私有仓 `integration/android_tests.init.gradle` 挂载，保留 `verifyNoKotlinKernelFallbacks` 门禁。
- **HarmonyOS / OpenHarmony** 调用 `@kit.*`、`@ohos.*`、`@hms.*`、`@arkts.*`、ArkUI 或 Native C/NAPI 前，必须通过 `harmony-sdk-docs` MCP 查本机 SDK 的 `.d.ts` / `.h`，逐项核对签名、参数类型和 `@since`。版本以 `harmony/build-profile.json5` 的 `compatibleSdkVersion` 和 `targetSdkVersion` 为准。

## Qt 界面与无障碍

- 以 Windows 设置页为基准，复用 `AppTheme`。菜单、提示框、选择控件及弹层保持统一样式和交互，禁止冲突样式或退回原生尖角控件。
- 新增或重构树、列表、表格统一用 View + Delegate + Model（`QTreeView` / `QListView` / `QTableView`、`QStyledItemDelegate`、`QAbstractItemModel`）。禁用 `QTreeWidget` / `QListWidget` / `QTableWidget` 和布局堆叠行控件。常规展示项不用 `setIndexWidget` 或常驻编辑器。局部修复旧实现时提示是否重构，不擅自扩大范围。
- ComboBox 用 `createAccessibleComboBox` 和 `AppTheme::styleChoiceControls`，紧凑工具栏用 `AppTheme::setStyleVariant(combo, "compact-choice")`。确认框用 `AppTheme` 装饰并调整布局的 `QMessageBox`，保留业务结果、模态、默认操作及 Esc 取消语义。
- 新增或修改交互控件必须支持平台无障碍接口。在 Windows 用 UI Automation 验证名称、类型、状态、焦点、值和操作。ComboBox 还要验证选项及展开折叠播报，确认框验证标题、正文、按钮、默认操作与取消后焦点。样式试点须在真实 Windows 界面通过深浅主题、至少两档缩放、键盘与讲述人验证后再推广。

## 私有测试与验收

- 可复用测试、模板、公共模块和说明统一放在 `../Cohavora-test`。先查该仓 `AGENTS.md`、`manual_test_guide.html` 和领域导航。C++/Qt 测试放 `tests/<领域>/`，Gradle 测试放 `tests/android/`，运行工具放 `tests/runtime/tools/<领域>/`，工具自测放 `tests/runtime/selftests/`，UIA 放 `tests/uia/`，接入脚本和模板放 `integration/`。说明随工具维护并登记导航。
- 复用 `integration/run_private.py` 和运行配置。工作根从机器配置解析，不硬编码本机路径。凭据与本机参数仅放在明确忽略的配置目录。重测只换配置和新证据目录，优先给原入口补参数，不建日期、批次或 `runXX` 包装脚本。仅新增测量能力时增加模块。历史冻结脚本和原始证据保留追溯，不作重测入口。
- 验收计划只维护 `samples/acceptance/data/test-plan.json`。优先并入原组及子门，批次汇总、历史结果、诊断和工具自测不另计验收项。
- 默认在 `samples/acceptance` 维护 HTML。沿用已推送版本的布局、栏目和表格。按同主题、同口径只保留最新已完成的实测值、状态、日期与来源。未执行或未完成时保留原结果。各子门独立判定，禁止拼成整组通过或改变门限、原始结论及授权例外。
- 完全被替代的报告与同名 JSON 移入可追溯归档并更新引用。仍覆盖独立范围的报告留在原处，保留原始证据和审计材料。

## P20 长稳

- **正式 P20（T020 / B14 Formal）** 需独立 2 轮 PILOT 签发 `READY`，在宿主机物理交互桌面 `WinSta0\Default` 使用 `run_b14_acceptance.ps1 -Action formal -FormalCycles 100`。同一 Windows 产品进程必须完成 **100 轮且生命周期 ≥ 6 小时（21600 秒）**，正式验收通过才可记 `formal_credit=1`。
- **四端百路协同** 用 `p20_cross_platform_mixed_meeting.py --mode 100s-soak --rounds 100 --require-full-p20`。`100s` 表示 100 路视频流，轮数另计。跑满 100 轮仍为 `formal_credit=0`，不可替代 B14。
- **短稳** 少于 100 轮或使用 `-P20ShortSoak`（最多 4 轮）仅作抽检。通过时最多记 `overall_status=PASS_SCOPED`、`soak_tier=SHORT_SCOPED`、`full_p20_rounds_satisfied=false`、`full_p20_credit=0`、`formal_credit=0`。
- 完整 P20 或相关 `/goal` 未满 100 轮、`full_p20_rounds_satisfied=false` 或未达到所选验收条件时，禁止宣称完成或输出 `<!-- GOAL_COMPLETE -->`。在 `WinSta0\exebox-*` 遇到 `BLOCKED_SANDBOX_DESKTOP` 时立即报告，请用户选择物理桌面 B14 Formal 或显式授权四端 AutomationWS 百轮协同。禁止静默降级。
