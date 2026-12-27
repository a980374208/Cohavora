# 界面翻译

界面源语言为英文，静态文案使用 `QCoreApplication::translate("MeetingUI", "English source text")`。完整句子使用 `%1` 等占位符，各语言译文维护在 `cohavora_<locale>.ts` 中（共支持 **17 种界面语言**：`en_US`、`zh_CN`、`zh_TW`、`ja_JP`、`de_DE`、`es_ES`、`fr_FR`、`it_IT`、`ko_KR`、`pt_BR`、`ru_RU`、`tr_TR`、`pl_PL`、`cs_CZ`、`ar_SA`、`vi_VN`、`id_ID`，单一真源见 `build/i18n/locales.json`）。

启动时默认跟随系统显示语言：繁体中文（`zh-Hant`/`zh-TW`/`zh-HK`/`zh-MO`）使用繁體中文，其余中文使用简体中文，已支持的语言自动匹配对应目录，其余语言回退英文。全部 `.ts` 编译为 `.qm` 后嵌入客户端，无需手动复制应用译文文件。阿拉伯语（`ar_SA`）保持 `Qt::LeftToRight` 界面框架与 BiDi 文本渲染。

在“设置 → 通用 → 语言”中可选择“跟随系统”或上述 17 种语言原生名称，偏好保存在 `ui/language`，即时生效并在重启后保留。缺失或无效的偏好按“跟随系统”处理。

使用 `--language=<locale>` 或 `--language <locale>`（如 `--language=en_US`、`--language=ja_JP`、`--language=zh_TW`、`--language=ar_SA`、`--language=system`）可覆盖当次启动语言，不修改已保存的偏好。优先级为命令行、已保存偏好、系统显示语言。

更新翻译条目：

```powershell
cmake --build build-debug --config Debug --target update_ui_translations
```

CMake 只在当前 Qt SDK 的 `bin` 目录自动查找 `lupdate` 和 `lrelease`，并校验工具版本与 SDK 一致；SDK 未附带这些工具时，可设置 `COHAVORA_LUPDATE_EXECUTABLE`、`COHAVORA_LRELEASE_EXECUTABLE`。构建时将 TS 编译成 QM 并嵌入客户端。开发配置缺少 Linguist 工具时保留英文源文案显示。

构建时同时从当前 Qt SDK 的 `translations` 目录查找并嵌入 Qt 简体中文资源，供标准按钮、文件对话框使用；可通过 `COHAVORA_QT_ZH_CN_TRANSLATION` 指定资源路径。正式发布配置设置 `COHAVORA_REQUIRE_UI_TRANSLATIONS=ON`，缺少匹配工具、应用目录或 Qt 中文资源时配置失败。

可执行文件旁 `translations` 目录中的 `cohavora_<locale>.qm` 优先于内置目录；内置资源只包含 Cohavora 文件名。Qt 标准控件的 `qt_<locale>.qm` / `qtbase_<locale>.qm` 及其依赖也可放在此目录。缺失条目回退到英文源文案。

用户输入、服务端内容、设备名称、协议值和资源标识保留原始含义。转发到控制台的原生诊断日志使用固定英文，避免依赖界面语言。

界面外观与样式系统基于 `DesignTokens` 与全自绘 `CohavoraStyle`（`QProxyStyle`）实现，不再使用全局 QSS 样式表。标准控件通过 `DesignTokens` 提供的角色属性配置外观，不设置局部 `setStyleSheet()`。
