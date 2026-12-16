# AGENTS.md — LiveKit Native C++ / Qt

默认使用中文回答。保留无关用户改动，未经明确要求不 commit、push、发布、上传、reset、stash 或 checkout 用户工作。不自动修改 Reference、vendor、generated 或外部仓库。

## 临时文档

临时审计报告、排查笔记、分析草稿和命令输出等一次性材料禁止写入任何仓库的可提交目录，包括仓库根目录。默认存放在 `../Cohavora-private/out/<主题>/`。写入前用目标仓库的 `git check-ignore` 确认目标文件已被忽略，无法确认时改用仓库外的系统临时目录。正式验收报告及需随代码维护的文档仍按各自规则存放。

## 项目与只读参考

目标：构建 LiveKit Native C++/Qt 客户端，保证 Room/Participant/Track 生命周期、Session 状态、reconnect、并发 ownership、Qt 同步和安全输出。

以下参考仓库只读，除非用户明确授权：

| 仓库                      | 用途                                          |
| ----------------------- | ------------------------------------------- |
| `..\client-sdk-cpp`     | C++ API、对象模型、Rust FFI 与生命周期语义               |
| `..\client-sdk-flutter` | 客户端事件、UI 状态和 reconnect UX                   |
| `..\openmeeting`        | Room/Meeting 业务、controller/view-model 与恢复流程 |

比较行为、语义和能力覆盖，不要求复制参考结构；C++ wrapper 不代表完整 Rust SDK 能力。

## 架构约束

- Session：`ASIO / Room / WebRTC callback -> Session Strand -> SessionRuntime -> immutable DTO / Qt queued signal -> UI`。会话可变状态只有一个逻辑 owner；销毁、替换或 generation 过期后拒绝 late callback。
- Startup：`Idle -> ConnectingRoom -> RoomConnected -> StartingLocalMedia -> InMeeting`。transaction 只有一个终态，失败必须 rollback；Qt 不持有 native resource lifetime。
- State：相关修改必须贯通 `LiveKit SDK -> native/business -> Qt/UI`；API、event 或 UI 单独存在不等于功能完整。
- Video：首选 `I420 -> bounded latest-frame router -> DX11`，回退 `I420 -> SIMD/libyuv -> QImage -> Qt`。GPU/CPU backend 互斥；callback thread 不访问 QWidget、D3D immediate context 或等待 UI/GPU；正常路径不做 GPU readback。
- Security：`raw detail -> business/network/state/callback` 与 `raw detail -> typed safe summary -> diagnostics` 分离。不得为日志安全改写业务语义；关注 URL、WebSocket、close/exception、SDP/ICE、Qt cache/clipboard、panic、proxy、region、refresh/reconnect。
- 单一真源与禁回退约束：凡归属共享 C++ 核心（`cohavora_business_core` / `cohavora_kernel`）的会话生命周期、媒体意图、附件传输、本地录制、远端控制、通话/日程/在线状态编排、纪要提取、重试与鉴权策略、网络路径判定等逻辑，Android/移动端 `src/main/` **禁止**新增或保留等价 Kotlin/JVM 回退状态机、影子编解码器或静默捕获 `LinkageError`/`UnsatisfiedLinkError` 的降级路径；新增跨端核心能力统一按 `C++ Core -> src/kernel_jni/ JNI -> fail-fast 极薄桥接 -> 宿主机 cohavora_kernel_jni + Gradle JVM 真测` 落地，并受 Gradle `verifyNoKotlinKernelFallbacks` 门禁约束（Gradle JVM 单元测试统一维护在私有测试仓并通过 `integration/android_tests.init.gradle` 挂载）。
- UI：默认复用 `AppTheme` 和当前统一控件规范；提示框、菜单和选择控件不得定义冲突样式或回退到原生尖角控件。所有新增或重构的树、列表、表格均须采用 `View + Delegate + Model` 架构（`QTreeView`/`QListView`/`QTableView` + `QAbstractItemModel` + `QStyledItemDelegate`），禁止使用 `QTreeWidget`/`QListWidget`/`QTableWidget`、布局堆叠行控件或对常规展示项滥用 `setIndexWidget`/常驻编辑器；局部修复历史非 MVD 代码时不擅自大改，但须主动提示是否重构。
- Windows Qt 控件以设置页为视觉基准。ComboBox 复用 `createAccessibleComboBox` 和 `AppTheme::styleChoiceControls`，紧凑工具栏通过 `AppTheme::setStyleVariant(combo, "compact-choice")` 保留紧凑高度。边框、圆角、颜色、交互状态、箭头和弹层沿用统一样式。应用内确认框使用由 `AppTheme` 装饰和调整布局的 `QMessageBox`，保留原业务结果、模态、默认操作及 Esc 取消语义。
- 每个新增或修改的交互控件都要支持 Windows UI Automation。验证可访问名称、控件类型、焦点、当前值和适用操作，ComboBox 还要验证选项及展开折叠播报，确认框要验证标题、正文、按钮、默认操作和取消后焦点。统一样式试点须在真实 Windows 界面验证深浅主题、至少两档缩放、键盘和讲述人，再推广到其他调用点。
- HarmonyOS / OpenHarmony API 核验：调用任何 `@kit.*`、`@ohos.*`、`@hms.*`、`@arkts.*`、ArkUI 组件或 Native C/NAPI API 前，必须先通过 `harmony-sdk-docs` MCP（只读挂载本机 DevEco Studio SDK 声明与头文件）搜索并核对对应 `.d.ts` 或 `.h` 文件中的函数签名、参数类型与 `@since` 版本要求（以 `harmony/build-profile.json5` 的 `compatibleSdkVersion` / `targetSdkVersion` 为准，当前均为 `6.0.0(20)`），严禁凭记忆编造接口。

## 跨平台实现与选型

修改代码或新增功能涉及 Linux、macOS、Windows、Android、iOS 五端时，先核对各端的功能覆盖、现有实现和平台约束。只有一种符合要求的标准实现，或可直接沿用仓库已有的明确架构约定时，可直接实施。

遇到以下任一情形，须在开始编写相关实现前提交方案对比，等待人工决策：

1. 五端无法共用同一实现，且存在两种及以上可行方案。
2. 五端可以共用同一实现，但一个或多个平台有明显更优的原生或专属方案，例如在渲染、硬件加速、零拷贝、延迟、音视频或外设 I/O 方面有显著收益。

等待决策期间，可以查阅现有代码和平台资料、核对能力并收集已有测量证据。不得擅自选型，也不得仅因统一实现更容易而默认采用最低公分母方案。

方案对比应逐端说明功能覆盖、兼容条件和回退后的能力，并比较各方案的性能差距、实现与维护成本及主要风险。给出推荐方案及理由，标明哪些性能结论有实测依据、哪些仍待验证。

方案确认后，复用现有跨平台接口。将平台差异隔离到清晰的抽象层和独立的平台文件中，按仓库约定命名，例如 `*_win.*`、`*_mac.*`、`*_linux.*`、`*_android.*`、`*_ios.*`。明确回退的触发条件、执行路径和可用能力。没有可行回退时，明确调用方可观察到的不支持状态或错误行为。

## 执行与构建

1. 读取 HEAD 和 `git status`，确认目标，只处理当前授权范围。
2. 配置输入和有效缓存未变时复用已有结果；仅分析变更触及的 caller/callee、public API、state、owner、thread、Qt projection、persistence 和 security sink。
3. 使用项目现有模式完成最小范围修改。先核对 staged diff；混合范围文件按 hunk 处理。
4. 只构建受影响目标；依赖或 CMake 输入变化时才重新 configure。失败、新差异或未解释风险才扩大范围。
5. 核对最终 diff/status，报告实际构建结果及限制。构建成功不代表真实服务、设备、网络或稳定性已验证。

- **默认满核编译**：除非当前任务明确要求限核，任何构建或依赖准备均须默认最大限度利用宿主机的全部逻辑 CPU 核心（`cmake --build` 必传满核 `--parallel`、MSVC 保留 `/MP`、跨项目传 `CMAKE_BUILD_PARALLEL_LEVEL`、`build_webrtc.py` 显式传满核 `--jobs`），仅在遭遇实际 OOM 时才降并发。
- **常驻堆与长稳防泄露**：涉及 Windows 窗口/UIA 清理、Qt 绘制/字体/SVG、日志镜像或遥测缓存、媒体缓冲或 `QSettings` 落盘时，须启用项目技能 [cohavora-build-and-heap-guards](.agents/skills/cohavora-build-and-heap-guards/SKILL.md) 并按其规则审查。

Windows 的 Visual Studio/MSBuild 构建首次执行时直接申请获准环境，保持原命令不变，并说明 MSBuild 需要只读访问用户目录中的 Visual Studio/Windows SDK 定位信息；不要把沙箱访问或 SDK 定位失败当作源码编译失败。

使用 `CMakePresets.json` 中与当前工具链匹配的产品预设。多配置 generator 构建须明确指定 `--config`；性能与指标分析使用 `RelWithDebInfo`，Debug 仅作调试参考。不混用不同 CRT、Qt 或 WebRTC ABI。

修改 bug 后说明根因；有明确下一步建议时在完成回答末尾给出。

## 验收与报告

- 验收报告默认以 HTML 形式存放到 `samples\acceptance`。
- 后续更新验收文档统一遵循“按原格式，仅保留最新测试结果”。“原格式”指当前已推送版本的格式、布局、栏目及表格结构；除非用户另有明确要求，不重设计页面或增加重复的批次展示区。
- 按原测试主题及相同验收口径，仅用最新已完成测试的实测值、状态、日期和来源替换对应栏的历史数据；同一主题不重复展示已被替代的旧结果。不同子门分别保留范围与结论，不拼接为整组通过，不改变原门限、原始判定或授权例外边界。
- 未执行、仅尝试和未完成的测试暂不更新对应栏目，保留原已完成数据及其日期、来源；没有新完成结果时不以计划、准备或局部进度覆盖旧数据。
- 已被替代的旧报告及同名 JSON 移出当前验收目录，存入可追溯归档并维护引用；仍有独立范围未被新结果覆盖的报告继续保留。原始证据与审计资料保留，不随旧报告批量迁出。
- 后续验收测试计划统一维护于 `samples/acceptance/data/test-plan.json`。新增或调整测试时，优先合并到现有验收组及子门，避免另建重复清单或执行入口；批次汇总、历史结果与辅助诊断不重复计作产品验收项。
- 重测前先查私有测试导航和已有入口；同一范围重测只更换配置和新证据目录，不另建日期、批次或 `runXX` 包装脚本。优先给原入口补参数，公共能力复用已有模块；仅新增测量能力时增加模块，并登记回原验收组及导航。
- 所有可复用测试代码（含 C++/Qt 单元测试、Android Gradle 单元测试 `tests/android/`、运行时工具、自测与 UIA 驱动）、公共模块、配置模板和配套说明统一放到本机私有测试仓库 `..\Cohavora-private` 的合适位置：C++/Qt 单元测试归 `tests/<领域>/`，Android Gradle 单元测试归 `tests/android/`，执行工具归 `tests/runtime/tools/<领域>/`，工具自测归 `tests/runtime/selftests/`，UIA 驱动归 `tests/uia/`，接入脚本及模板归 `integration/`，说明随对应工具的 README／领域导航维护；不得只保存在产品仓 `out/` 或临时目录。
- 使用现有私有 `integration/run_private.py` 及运行配置调用；上述绝对路径仅说明本机仓库位置，工具代码须从机器接入配置解析产品、私有和构建根，不硬编码本机路径。凭据和本机参数留在明确忽略的配置目录。历史冻结脚本副本和原始证据可留原位追溯，不作为后续重测的活动入口；工具自测、准备和诊断不另计产品验收项。
- **P20 长稳 100 轮口径红线（严禁短稳冒充完整 P20）**：
  - **正式 P20（`T020` / B14 Formal，`formal_credit=1`）**：必须由同一 Windows 产品进程完成 **100 轮且产品生命周期 ≥ 6 小时（21600 秒）**，在宿主机物理交互桌面 `WinSta0\Default` 经 `run_b14_acceptance.ps1 -Action formal -FormalCycles 100`（并满足 2 轮独立 PILOT 签发的 `READY` 准入）执行。
  - **四端百路协同轨道（`p20_cross_platform_mixed_meeting.py --mode 100s-soak`）**：模式名 `100s` 指 **100 路视频流（100 streams）**，**不是 100 轮**。任何 `< 100` 轮（如 3/4/6/8 轮）或 `-P20ShortSoak`（≤4 轮）均仅为短稳/抽检（`overall_status = PASS_SCOPED`、`soak_tier = SHORT_SCOPED`、`full_p20_rounds_satisfied = false`、`full_p20_credit = 0`、`formal_credit = 0`）；只有显式跑满 `--rounds 100` 才完成百轮四端百路长稳（仍 `formal_credit = 0`，不替代 B14 Windows UIA Formal）。
  - **禁止静默降级与提前结项**：当用户要求“执行完整 P20 长稳”或 `/goal` 时，严禁用 `< 100` 轮冒充完整 100 轮，严禁在 `full_p20_rounds_satisfied = false` 或未完成 100 轮时宣称完成或输出 `<!-- GOAL_COMPLETE -->`。若在代理隔离桌面 `WinSta0\exebox-*` 被 `BLOCKED_SANDBOX_DESKTOP` 阻断，必须立即向用户如实汇报阻断并请示是在物理桌面 `WinSta0\Default` 跑 100 轮 B14 Formal，还是显式授权运行 100 轮四端 AutomationWS 百路长稳（`--mode 100s-soak --rounds 100 --require-full-p20`，`formal_credit = 0`）。
