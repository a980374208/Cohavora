# 打包应用与签名升级清单

[English](PACKAGING.md) · [返回中文首页](../README_zh_CN.md) · [开发构建指南](BUILD_zh_CN.md)

Windows 打包前先完成 [Windows 桌面构建](BUILD_zh_CN.md#windows-桌面构建vs-2026--clion--ninja) 中的 Release 构建（如 `windows-x64-release` 预设或 `build/configure.bat`）。打包命令只封装已有产物，**不会重新编译应用**；源码变更后应先重新执行 `cmake --build --preset windows-x64-release`（或 `cmake --workflow --preset windows-x64-release`；旧别名 `release` 仍兼容）。

---

## ZIP 便携包

```powershell
cpack --config out/build/windows-x64-release/CPackConfig.cmake -C Release -G ZIP
```

输出位于 `out/build/windows-x64-release/packages/`，文件名为 `Cohavora-<版本>-Windows-x64.zip`。默认配置 `COHAVORA_BUILTIN_RENDER_BACKENDS=ON` 下，DX11 与 OpenGL 渲染后端已静态链入 `Cohavora.exe`，因此默认 ZIP 仅含 `Cohavora.exe`（无 `renderers/` 目录）。

仅在显式使用 `-DCOHAVORA_BUILTIN_RENDER_BACKENDS=OFF` 构建时，CPack 才会附带独立覆写模块，解压和分发时须完整保留以下相对布局：

```text
Cohavora.exe
renderers/
  cohavora-render-dx11.dll
  cohavora-render-opengl.dll
```

---

## Inno Setup 安装包

安装 [Inno Setup](https://jrsoftware.org/isinfo.php) 后，用 [Windows 安装脚本](../../packaging/windows/CohavoraInstaller.iss) 编译安装包。建议使用 Inno Setup 7（已通过 7.1 编译验证）；使用 6.x 时至少需要 6.3，并需自行准备与编译器版本匹配的 `ChineseSimplified.isl`。英文使用编译器自带的 `Default.isl`。

安装包及卸载程序要求 Authenticode 签名，当前先使用本机自签名代码签名证书。通过 [打包入口](../../packaging/windows/build-installer.ps1) 执行时，会创建并复用当前用户证书库中的 `Cohavora Self-Signed` 证书，RSA 私钥标记为不可导出；公钥证书与指纹配置保存在 `%LOCALAPPDATA%\Cohavora\signing\authenticode-selfsigned.cer` 和 `authenticode-selfsigned.json`。配置损坏、证书缺失或过期时明确报错，不自动轮换证书。

在仓库根目录执行，按本机安装位置填写 ISCC 和 Windows SDK SignTool 路径；打包入口必须显式传入 `AppBuildDir` 和 `OutputDir`。下面使用标准 Release 预设的运行目录，输出目录须为新目录或空目录，避免复用其他证书的卸载程序签名缓存：

```powershell
$AppBuildDir = (Resolve-Path 'out/build/windows-x64-release/src/app/Release').Path
& .\packaging\windows\build-installer.ps1 `
    -Iscc 'C:\Program Files (x86)\Inno Setup 7\ISCC.exe' `
    -SignTool 'C:\Program Files (x86)\Windows Kits\10\bin\<SDK版本>\x64\signtool.exe' `
    -AppBuildDir $AppBuildDir `
    -OutputDir 'C:\packages\selfsigned-output'
```

该入口不会把证书加入受信任根。自签安装包已嵌入 Authenticode 签名，但 Windows 仍可能显示未知发布者或信任提示；本机自签模式不接受 `-TimestampUrl`。`AppPublisher` 字段不代表证书受信任。现有 Ed25519 PEM 密钥继续用于升级清单，不能代替 Windows 代码签名证书。

ISS 使用名为 `cohavora` 的签名工具，由打包入口通过 ISCC 的 `/Scohavora=<命令>` 提供；缺少工具或签名失败都会停止编译，不回退到未签名安装包。未来取得受信任证书后，可给入口传入 `-CertificateThumbprint`，并同时提供 RFC 3161 时间戳地址 `-TimestampUrl`，或使用下面的直接编译方式。

在 Inno Setup IDE 中直接编译 ISS 前，需要先配置同名工具。使用下面的命令复用本机自签证书并写入当前用户的 IDE 签名工具配置；该模式仅配置工具，不打包。配置后关闭并重新打开 IDE，再编译 `CohavoraInstaller.iss`。命令行的 `/Scohavora=...` 不会自动保存到 IDE，这是直接编译时出现 `SignTool is invalid` 的原因：

```powershell
& .\packaging\windows\build-installer.ps1 -ConfigureIdeSignToolOnly `
    -Iscc 'C:\Program Files (x86)\Inno Setup 7\ISCC.exe' `
    -SignTool 'C:\Program Files (x86)\Windows Kits\10\bin\<SDK版本>\x64\signtool.exe'
```

也可在 IDE 的 `Tools → Configure Sign Tools…` 中添加名为 `cohavora` 的工具，命令使用下面构造的 `$SignCommand` 内容。该配置保留其他已定义的签名工具；更换证书或 SignTool 路径后需要重新配置。

下面以 Windows 当前用户 `My` 证书库和 Microsoft SignTool 为例。在仓库根目录执行，先替换工具路径、证书指纹及证书服务商提供的 RFC 3161 时间戳地址。`/sha1` 用于精确选择证书，文件摘要和时间戳摘要均使用 SHA-256。私钥及密码不写入 ISS、源码或命令示例：

```powershell
$iscc = 'C:\Program Files (x86)\Inno Setup 7\ISCC.exe'
$SignTool = 'C:\Program Files (x86)\Windows Kits\10\bin\<SDK版本>\x64\signtool.exe'
$CertificateThumbprint = '<代码签名证书的40位十六进制指纹>'
$TimestampUrl = '<RFC3161时间戳服务地址>'
$SignCommand = '$q{0}$q sign /sha1 {1} /s My /fd SHA256 /tr $q{2}$q /td SHA256 $f' -f `
    $SignTool, $CertificateThumbprint, $TimestampUrl
$AppBuildDir = (Resolve-Path 'out/build/windows-x64-release/src/app/Release').Path
& $iscc "/Scohavora=$SignCommand" "/DAppBuildDir=$AppBuildDir" packaging/windows/CohavoraInstaller.iss
if ($LASTEXITCODE -ne 0) { throw 'Inno Setup 编译失败' }
```

`$q` 和 `$f` 是 Inno Setup 签名命令占位符：`$q` 表示引号，`$f` 已包含待签文件路径的引号。上面使用单引号格式字符串，避免 PowerShell 提前展开占位符；云签名工具同样通过 `/Scohavora=` 传入命令并以 `$f` 接收文件路径。证书位于本机计算机证书库时按工具配置增加 `/sm`。签名失败不自动重试，避免重复凭据提示或远程签名请求。

直接编译 ISS 且未覆盖参数时，默认读取 `../Cohavora-test/build-debug/src/app/Release/`，输出至 `out/installer/Cohavora-<版本>-windows-x64-Setup.exe`；使用标准 Release 预设时须像上例一样显式传入 `AppBuildDir`。版本来自 `Cohavora.exe` 的版本资源，与构建该 EXE 时的 CMake `PROJECT_VERSION` 一致，无需在安装脚本中另行维护。缺少 EXE、版本资源、中文语言文件（或启用 `ExternalRenderers` 时缺少任一渲染 DLL），编译会明确报错。

ISCC 签署最终安装包、卸载程序及其需要的临时副本；打包前已构建的应用 EXE 和 renderer DLL 不会因此自动获得签名。卸载程序签名缓存保存在输出目录；更换证书或签名策略时使用新的输出目录。签名打包不要传入 ISCC 的禁用签名参数。使用受信任证书及时间戳后，用下列 Microsoft SignTool 命令验证最终安装包，所有非零退出码（含警告）均需处理；本机自签名且未加时间戳的包默认不会通过这项公众信任检查：

```powershell
$Installer = 'out/installer/Cohavora-<版本>-windows-x64-Setup.exe'
& $SignTool verify /pa /all /tw $Installer
if ($LASTEXITCODE -ne 0) { throw '安装包 Authenticode 验证失败或存在警告' }
```

确认安装包的签名状态后，再使用 `packaging/updates/update_manifest.py create` 对最终安装包计算大小、SHA-256 并生成 Ed25519 签名的 `latest.json`；生成清单后不得再次签名或修改安装包。Windows 更新检查默认强制 HTTPS（`COHAVORA_UPDATE_ALLOW_HTTP_ORIGIN=OFF`），并在启动安装器前强制执行 `WinVerifyTrust` Authenticode 验签（支持 `COHAVORA_UPDATE_TRUSTED_SIGNER_SHA256S`／`COHAVORA_UPDATE_TRUSTED_PUBLISHER_NAMES` 证书固定与可选清单 `expires_at` 新鲜度字段）。参考 [Inno Setup 签名工具配置](https://jrsoftware.org/ishelp/topic_setup_signtool.htm)、[Microsoft SignTool](https://learn.microsoft.com/en-us/windows/win32/seccrypto/signtool) 和 [New-SelfSignedCertificate](https://learn.microsoft.com/en-us/powershell/module/pki/new-selfsignedcertificate)。

标准包默认仅包含 `Cohavora.exe`、应用图标（`cohavora.ico`）和项目 [LICENSE](../../LICENSE)（DX11／OpenGL 渲染器已默认静态链入，升级时会自动清理旧版遗留的 `renderers/*.dll`）。仅当构建显式开启 `-DCOHAVORA_BUILTIN_RENDER_BACKENDS=OFF` 时，给 `build-installer.ps1` 传入 `-ExternalRenderers`（或向 `ISCC.exe` 传 `/DExternalRenderers=1`）。需要随包交付 HEVC 解码时，给 `build-installer.ps1` 增加 `-IncludeHevc`：脚本先按 [h265-runtime-profile.json](../../build/prepare/h265-runtime-profile.json) 校验最小化 LGPLv2.1 运行库与许可证（`avcodec-61.dll`、`avutil-59.dll`、`licenses/ffmpeg/COPYING.LGPLv2.1`），再交给 Inno Setup；升级时无论是否包含 HEVC 都会清理历史 GPL／x264／swresample／zlib 遗留文件。正式发布使用 `-Production`，同时传入发行渠道指定的证书指纹和时间戳 URL。

支持以下预处理参数。默认路径相对于脚本位置，不依赖命令执行目录；覆盖路径时请使用绝对路径，并将整个 `/D名称=值` 参数放在双引号内，以支持路径中的空格。

| 参数 | 默认值／用途 |
| --- | --- |
| `AppBuildDir` | 直接编译 ISS 时默认为 `../Cohavora-test/build-debug/src/app/Release/`；可覆盖为包含 `Cohavora.exe`（启用 `ExternalRenderers` 时还需含 `renderers/`）的运行目录，或干净的 CMake install 暂存目录 |
| `OutputDir` | 仓库下的 `out/installer/` |
| `ChineseMessagesFile` | Inno Setup 安装目录下的 `Languages/ChineseSimplified.isl` |
| `PackageCompression` | `lzma2/ultra64`（配 `LZMADictionarySize=65536` 与 `SolidCompression=yes`）；本地快速验证可传 `-Compression lzma2/fast` 或 `/DPackageCompression=lzma2/fast` |
| `ExternalRenderers` | 默认省略（静态内建渲染后端）；`-DCOHAVORA_BUILTIN_RENDER_BACKENDS=OFF` 构建需向脚本传 `-ExternalRenderers` 或向 ISCC 传 `/DExternalRenderers=1` |
| `IncludeHevc` | 默认省略。使用打包脚本的 `-IncludeHevc` 校验并打入最小化 LGPLv2.1 HEVC 运行库与许可证（`avcodec-61.dll` + `avutil-59.dll` + `COPYING.LGPLv2.1`） |

例如对已经构建好的 Release 产物使用一个新的暂存目录打包（省略 `--prefix` 时会安装到预设默认的 `out/install/windows-x64-release`）：

```powershell
cmake --install out/build/windows-x64-release --config Release --prefix C:/packages/Cohavora-stage
if ($LASTEXITCODE -ne 0) { throw '生成打包暂存目录失败' }
& $iscc "/Scohavora=$SignCommand" "/DAppBuildDir=C:\packages\Cohavora-stage" "/DOutputDir=C:\packages\output" packaging/windows/CohavoraInstaller.iss
if ($LASTEXITCODE -ne 0) { throw 'Inno Setup 编译失败' }
```

安装器支持简体中文／英文、桌面快捷方式和可选的登录自启动。默认安装到所有用户的 Program Files，也可在向导中选择仅当前用户，或传入 `/CURRENTUSER`；`/ALLUSERS` 显式选择全机安装。自启动注册项跟随安装范围，全机安装时对所有用户生效。

后续 Inno 安装包通过固定 `AppId` 在相同安装范围下原地升级，无需先卸载旧版。安装时由 Windows Restart Manager 处理占用文件，卸载前需关闭使用该安装目录的应用；脚本不会按进程名强制结束其他实例。卸载保留用户配置、凭据和会议数据。静默部署可使用 `/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /LOG="安装日志路径"`；应用占用导致卸载无法继续时会返回失败，需关闭后重试。

如继续使用 CPack 的 NSIS 安装方式，安装 NSIS 3 后将 ZIP 命令中的 `-G ZIP` 改为 `-G NSIS` 即可；它与上述 Inno Setup 是独立入口，卸载信息不同，不应相互覆盖升级。

### SignPath 云签名（含卸载程序预签）

使用 **SignPath.io / SignPath Foundation** 进行 Windows 正式代码签名时（无本地私钥），仓库提供两段式外部预签流程，确保 `Cohavora.exe`、安装后卸载程序 `unins000.exe` 及最终 `Cohavora-<版本>-windows-x64-Setup.exe` 全部携带有效 Authenticode 签名，且不会对第三方 LGPL FFmpeg 运行库（`avcodec-61.dll` / `avutil-59.dll`）重签。签名政策详见 [CODE_SIGNING_POLICY.md](../CODE_SIGNING_POLICY.md)。

1. **SignPath 控制台与 GitHub Secrets 配置**：
   - 在 SignPath 项目 `cohavora` 的 **Artifact Configurations** 中新增两份配置：
     - slug `windows-payload`：导入 [artifact-config-windows-payload.xml](../../packaging/windows/signpath/artifact-config-windows-payload.xml)（覆盖 `Cohavora.exe`、`uninstaller.exe` 及可选 `renderers/cohavora-render-*.dll`）；
     - slug `windows-installer`：导入 [artifact-config-windows-installer.xml](../../packaging/windows/signpath/artifact-config-windows-installer.xml)（覆盖 `Cohavora-*-windows-x64-Setup.exe`）。
   - 确认已安装 SignPath GitHub App 并启用 Origin Verification；在 GitHub 仓库配置 Secret `SIGNPATH_API_TOKEN` 与 Variable `SIGNPATH_ORGANIZATION_ID`。
2. **两段式预签工作流**：
   - [windows-release-signpath.yml](../../.github/workflows/windows-release-signpath.yml) 运行于 GitHub 托管 `windows-2025` Runner，调用 [signpath-installer.ps1](../../packaging/windows/signpath-installer.ps1)：
     - **Pass 1（`PreparePayload`）**：以 `ISCC.exe -ni /DExternalSign=1 /DSignedUninstallerDir=<dir>` 生成未签名卸载程序存根 `uninst-*.e32`/`.e64`，重命名为 `uninstaller.exe`（满足 SignPath `<pe-file>` 扩展名约束），连同 `Cohavora.exe` 提交 SignPath `windows-payload` 签名。
     - **Pass 2（`BuildInstaller`）**：验签后将已签 `uninstaller.exe` 按原名还原进 `SignedUninstallerDir`，执行第二次 `ISCC.exe` 嵌入预签卸载程序；再将最终安装器提交 SignPath `windows-installer` 签名。
     - **最终校验（`VerifyFinal`）**：在 `release-signing` 策略下强制执行 `signtool verify /pa /all /tw` 与叶证书 CN 校验，并为每个最终产物生成 `<文件名>-sha256sums.txt`。
3. **升级清单与证书固定**：
   - 构建正式版时工作流默认配置 `-DCOHAVORA_UPDATE_TRUSTED_PUBLISHER_NAMES="SignPath Foundation"`（避免固定单一叶证书 SHA-256 导致证书轮换后旧客户端升级失败）。
   - 下载 SignPath 签完的最终安装包后，再于离线环境运行 `packaging/updates/update_manifest.py create` 与 `verify` 生成 Ed25519 签名的 `latest.json` 并附到 Release；生成清单后不得再修改或重签安装包。
   - **审批前云端演练**：在 SignPath Foundation 审批通过与配置密钥前，可手动触发该工作流并选择 `signing_policy: test-signing` 且勾选 `dry_run_self_signed: true`，使用 Runner 临时自签证书演练云端编译、PE 元数据校验与两段式预签打包（仅产出 `cohavora-windows-x64-dry-run-self-signed` Artifact，禁止发布 Release）。
   - **未签名社区发版模式**：手动触发默认 `signing_policy: unsigned`，通过 `/DAllowUnsigned=1` 单次编译输出 `Cohavora-<版本>-windows-x64-unsigned-Setup.exe` 与 `Cohavora-<版本>-windows-x64-unsigned-Setup.exe-sha256sums.txt`（`cohavora-windows-x64-unsigned`），并支持勾选 `publish_draft_release: true` 挂载到 Draft Release；若要在 SignPath 过审前让 `v*.*.*` Tag 推送自动产出未签名包，可设置仓库 Variable `COHAVORA_WINDOWS_RELEASE_SIGNING_MODE=unsigned`。客户端自动更新仍保持 `requireAuthenticode = true`（强制 `WinVerifyTrust`），因此**不要为未签名包发布 `latest.json`**；未签名构建保持 `COHAVORA_UPDATE_TRUSTED_PUBLISHER_NAMES` 为空，将来切换受信任签名后旧版可直接无缝自动升级。
   - **Draft Release 安全护栏**：Windows 仅允许 `release-signing` 或 `unsigned` 使用 `publish_draft_release: true`（禁止 `test-signing` 与 `dry_run_self_signed`）；四端发布工作流（Windows、Linux、Android、HarmonyOS）在构建前预检及上传/创建前均会校验目标 `release_tag` 已存在于 `origin` 且指向当前构建提交 SHA，创建时传 `--verify-tag`，并严格要求既有目标 Release 仍为草稿（`isDraft == true`，含并发创建竞态回退分支），禁止覆盖已正式发布的 Release。

---

## Ubuntu、Android、HarmonyOS 安装包与升级清单

- **Ubuntu 安装包（DEB / `.tar.xz` / 调试符号包 / VAAPI 伴随归档）**：在完成 `ubuntu-x64`（传 `--build-dir out/build/ubuntu-x64`）或兼容预设 `ubuntu-product` 构建后，使用 [packaging/linux/package.py](../../packaging/linux/package.py) 校验源码与许可证材料并调用 CPack 生成包文件。`--generator all` 默认产出 `DEB`（默认 `zstd` 压缩）与 `TXZ`（`.tar.xz`；仍可用 `--generator TGZ` 选择 `.tar.gz`），并生成 LGPLv2.1 VAAPI 源码与重链伴随归档（`cohavora-vaapi-source-relink-<版本>.tar.xz` 及 `-sha256sums.txt`，除非开启 `COHAVORA_LINUX_EMBED_VAAPI_SOURCE=ON`），详见 [Ubuntu 打包说明](../../packaging/linux/README.md)。云端 CI 入口为 [linux-release.yml](../../.github/workflows/linux-release.yml)（在 `ubuntu-24.04` Runner 上使用 `ubuntu:22.04` 基线容器构建，确保 `GLIBC <= 2.35` / `GLIBCXX <= 3.4.30`；支持 `v*.*.*` Tag 触发及手动触发参数 `include_hevc`、`external_renderers`、`debian_revision`、`publish_draft_release`、`release_tag`，产出 `cohavora-linux-ubuntu2204-x64` Artifact 及可选 Draft Release）。
- **Android 安装包（APK / AAB / 可选插件 APK）**：在 `android/` 工程中使用 `:app:assembleDebug`（开发调试）、`:app:assembleLocalRelease`（本地混淆与缩减验证）、`:app:assembleRelease`／`:app:bundleRelease`（正式生产签名；AAB 可传 `-PcohavoraBundlePackaging=true` 关闭 legacy `jniLibs` 打包）或 `:app:assembleDirectRelease`（启用直分发更新通道的生产签名 APK），并可按需构建配套插件 APK（`:plugin-ai-litert`、含 `v68`／`v69`／`v73`／`v75`／`v79` HTP flavor 的 `:plugin-ai-qnn` 与 `:plugin-asr`）；签名校验参数见 [Android 安装包说明](../../packaging/README.android-release.md)。云端 CI 入口为 [android-release.yml](../../.github/workflows/android-release.yml)（支持 `v*.*.*` Tag 触发与手动触发：`local-release` / `debug` 无需密钥即可演练打包，`release` / `direct-release` 需在仓库 Secrets 配置 `COHAVORA_ANDROID_KEYSTORE_BASE64`、`COHAVORA_KEYSTORE_PASSWORD`、`COHAVORA_KEY_ALIAS`、`COHAVORA_KEY_PASSWORD`、`COHAVORA_SIGNER_SHA256`，`direct-release` 另需在 Variables 配置 `COHAVORA_ANDROID_UPDATE_PRIMARY_URL` 与 `COHAVORA_ANDROID_UPDATE_PUBLIC_KEY_HEX`；正式模式支持附加到 Draft Release）。
- **HarmonyOS NEXT 安装包（签名 Release HAP 与校验）**：先构建 `kernel-ohos-arm64-release`（`OHOS_STL=c++_static`、`COHAVORA_ENABLE_AUTOMATION_WS=OFF`），再执行 `python harmony/scripts/stage_native_libs.py --build-type release --arch arm64-v8a` 暂存原生库，通过 Hvigor 构建签名 Release HAP（要求签名环境变量与 64 位十六进制 `COHAVORA_OHOS_UPDATE_PUBLIC_KEY_HEX`，`harmony/entry/build-profile.json5` 会剥离调试符号并排除 `x86_64`），最后用 [harmony/scripts/verify_ohos_release.py](../../harmony/scripts/verify_ohos_release.py) 完成签名、证书与更新公钥校验。云端 CI 入口为 [harmony-release.yml](../../.github/workflows/harmony-release.yml)（基于 `ubuntu-24.04` Runner，每次运行均直接从私有存储拉取华为 Linux 版 Command Line Tools 并强制执行 SHA-256 校验、完成后清理临时下载目录，**不再写入共享 GitHub Actions Cache**：模式一为私有 GitHub Release `COHAVORA_OHOS_SDK_GH_REPO` / `COHAVORA_OHOS_SDK_GH_TAG` / `COHAVORA_OHOS_SDK_GH_ASSET` + Secret `COHAVORA_OHOS_SDK_GH_TOKEN`，模式二为私有 HTTPS/OSS Secret `COHAVORA_OHOS_CLI_URL` + 可选 `COHAVORA_OHOS_CLI_AUTH_HEADER`；两种模式均**必填** 64 位十六进制 Variable `COHAVORA_OHOS_CLI_SHA256`；默认 `unsigned-release` 模式无需签名证书即可演练打包，`release` 模式另需 `COHAVORA_OHOS_STORE_FILE_BASE64`、`COHAVORA_OHOS_STORE_PASSWORD`、`COHAVORA_OHOS_KEY_ALIAS`、`COHAVORA_OHOS_KEY_PASSWORD`、`COHAVORA_OHOS_PROFILE_BASE64`、`COHAVORA_OHOS_CERTPATH_BASE64` 与 Variable `COHAVORA_OHOS_UPDATE_PUBLIC_KEY_HEX`）。
- **多端签名更新清单与符号归档**：Windows（`update_manifest.py`，`schema 1`）、Linux（`linux_update_manifest.py`，`schema 2`）、Android（`android_update_manifest.py`，`schema 3`）和 HarmonyOS（[ohos_update_manifest.py](../../packaging/updates/ohos_update_manifest.py)，`schema 3` 及有界 HAP Central Directory 校验）分别使用独立的 Ed25519 签名清单与公钥信任配置，并均支持可选 `expires_at` 防重放新鲜度字段；详细协议与离线签名步骤见 [升级发行工具说明](../../packaging/updates/README.md)，桌面构建产物的调试符号归档工具见 [符号归档说明](../../packaging/README.symbols.md)。
