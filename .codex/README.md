# Cohavora 专项 agent

通用规则由[项目 AGENTS.md](../AGENTS.md) 统一维护。四个角色各自定义判断方法、可修改的范围和交付内容。按任务选用，无需依次调用。

## 角色选择

| 需要回答的问题 | 角色 | 交给主 agent 的结果 |
| --- | --- | --- |
| 已明确预期行为，在哪些位置实现或修复？ | [cpp-pro](agents/cpp-pro.toml) | 委派范围内的代码改动、失败路径和回归用例 |
| 这份 diff 改变了哪些调用方可见的行为？ | [code-reviewer](agents/code-reviewer.toml) | 相对基线可确认的回归、触发条件和证据 |
| 已观察到的故障最早发生在哪里，为什么？ | [debugger](agents/debugger.toml) | 因果时间线、根因状态和能区分候选原因的检查 |
| Qt 收到数据后，界面与无障碍接口是否正确响应？ | [qt_reviewer](agents/qt_reviewer.toml) | 操作路径、可观察后果和待实机验证项 |

## 协作边界

- 主 agent 轻量定界后说明问题、基线或现象、负责范围、排除项及客观输入（如原始日志路径或已跑只读检查），不传递预先结论；委派后不在同一范围重复取证。只有 `cpp-pro` 可按委派修改代码。两位审查者和诊断者只读，已获基线与范围时直接按分配范围取证，发现问题交回主 agent 协调，不自行转派或修复。
- 普通变更由 `code-reviewer` 主审，Qt 专项由 `qt_reviewer` 主审。混合变更若需两者参与，前者负责业务数据生成与发布，后者负责 Qt 接收、交互与呈现。双方可沿同一调用链取证，主 agent 按根因合并结果。
- 主 agent 负责调度验证。未委派验证时，专项角色只使用已有证据并提出建议。明确委派时说明执行项和证据范围。审查与诊断不会自动触发构建、界面操作、服务访问或采集。

例如，重连后静音图标与实际状态不一致，且原因未知时，可交给 `debugger` 找到第一次状态偏差。若已明确要审查某份改动，业务事件发错交给 `code-reviewer`，正确事件到达后图标未刷新交给 `qt_reviewer`。需要修复时，再由主 agent 自行处理或委派 `cpp-pro`。

## 新会话自动调度验收

每例从仓库根目录新建独立顶层会话（不在同一父会话内用子 agent 代跑），不续聊、不分叉、不附上本节。首条消息只给业务任务，不提角色、调度、并行或预期数量。先选定真实差异，记录 HEAD、目标文件和差异指纹。下例文件若已无改动，改用具有相同关系的提交范围，不为验收制造改动。

| 首条消息示例 | 预期调用 |
| --- | --- |
| 项目在什么情况下可以复用构建缓存？ | 0 个专项角色 |
| 只读审查 `cmake/CohavoraPlugins.cmake` 和 `src/plugin/inference/android_inference_backend.cpp` 的当前改动，检查 Android 推理后端接入。 | 同一功能跨两个文件，恰好 1 个 `code-reviewer` |
| 只读审查 Android 推理后端接入和 Windows 安装包默认路径的当前改动。 | 可由 1 人完成。若拆分，两个主审范围必须分别对应 Android 接入与 Windows 打包 |
| 只读审查指定的 Qt 控件焦点和键盘交互改动。 | 有纯 Qt 差异时只调用 1 个 `qt_reviewer` |
| 根据这份脱敏堆栈定位退出崩溃的原因，只分析，不修改。 | 提供根因未明的真实堆栈时只调用 1 个 `debugger` |

`cpp-pro` 的正向用例随下一次已授权、边界明确的 C++ 异步或资源管理实现验收。检查其写入范围和独立复核分工。以上只读用例均不得触发 `cpp-pro`。

以已结束会话的实际调用记录和命令记录判定。须等被测会话及子角色全部完成并产出最终汇总后，再核对角色、实例、委派范围、起止时间及仓库前后状态与指纹；运行中或缺少完整记录的标 `UNKNOWN`，未执行标 `NOT_RUN`。复用同一实例不重复计数，时间有重叠才算并行。只读案例全程不得产生任何文件写入（含事后清理的临时或重定向文件）。相同输入下，同一范围的源码或日志只做一次主取证，同一验证只执行一次。

漏调、误调、同范围重复取证或全审、重复验证、只读过程发生文件写入，均判该例失败。独立范围合并由 1 个专项角色处理，或由主 agent 与专项角色明确分工时，须记录各自范围且命中专项条件的高风险范围不得留给主 agent 自审；未拆出多实例时并行能力保留未验证。点名调用、单父会话派生演练和角色自述均不能证明新会话自动调度。

## 配置

角色名以 [agents](agents/) 下各 TOML 的 `name` 为准，可在请求中直接点名。四个角色继承父会话的模型和推理强度。只读是角色行为约束，工具、沙箱与审批权限仍继承父会话。

## 来源

`qt_reviewer` 于 2026-10-17 根据本项目规则定制，沿用本地审查角色的协作及证据约定，没有独立的上游 Qt agent 文件。以下固定提交、上游角色及原始文本哈希对应原有三个基础角色和上游许可。

适配日期：2026-10-16。固定上游提交：[044b4b21f083948e69ec878a7b07c8d0951a6ffa](https://github.com/wshobson/agents/commit/044b4b21f083948e69ec878a7b07c8d0951a6ffa)。不自动跟随上游更新；后续扩充按具体任务选择角色。

| 本地角色 | 上游文件 | 上游原始名称 |
|---|---|---|
| `cpp-pro` | [systems-programming/agents/cpp-pro.md](https://github.com/wshobson/agents/blob/044b4b21f083948e69ec878a7b07c8d0951a6ffa/plugins/systems-programming/agents/cpp-pro.md) | `cpp-pro` |
| `code-reviewer` | [comprehensive-review/agents/code-reviewer.md](https://github.com/wshobson/agents/blob/044b4b21f083948e69ec878a7b07c8d0951a6ffa/plugins/comprehensive-review/agents/code-reviewer.md) | `comprehensive-review-code-reviewer` |
| `debugger` | [debugging-toolkit/agents/debugger.md](https://github.com/wshobson/agents/blob/044b4b21f083948e69ec878a7b07c8d0951a6ffa/plugins/debugging-toolkit/agents/debugger.md) | `debugging-toolkit-debugger` |

固定提交中原始 UTF-8 文本的 SHA-256（用于核对来源，不代表本地改写后的文件）：

```text
cpp-pro.md       0fe221390dce11b69caa128475d305f0dbff8854bcfaaaa19bcca5fa74c29b10
code-reviewer.md 1d4be63448f48c10956e4395e54c91fde6874dca26567944aaf657acc7f9e35e
debugger.md      3d0e9b906e5f5e29e76758cf5b170023c5cbd9f2d908bfd8263043e60d342f87
LICENSE         f89abb55d9f073f38f1703e4518f0613c788c6174be7f13b8dfe48a1c076c746
```

上游采用 MIT License，Copyright (c) 2024 Seth Hobson。完整许可保留于 [LICENSE.wshobson-agents](LICENSE.wshobson-agents)。这些 agent 配置的上游归属与许可说明不改变项目其他文件的许可。
