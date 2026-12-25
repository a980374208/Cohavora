# 依赖准备与打包

Windows 使用 `win.bat`，Ubuntu 使用 `ubuntu.sh`；两者转入对应平台的依赖准备入口。`--help` 只显示参数，不创建缓存、读取依赖清单或下载文件。

Windows Qt/Libraries 的固定源码、工具链和重编步骤见 [Libraries 重编指南](libraries-build-guide.md)。`libraries-archive.json` 只绑定该指南的本地指纹；本页的使用说明不参与依赖归档校验。已经发布的归档和重编指南资产继续使用各自的固定 SHA-256。

日常准备可复用本机文件属性匹配的哈希缓存。需要重新读取全部文件内容时，给准备入口加 `--verify-full`；首次安装和新候选目录始终完整校验。快速复用只用于本机未修改依赖，不能作为重新验收、发布或抗篡改的完整性证明。

默认自动下载的预编译依赖归档（Qt/Libraries、五端 WebRTC SDK 及可选 H.265 软解运行时）统一托管于 `https://github.com/a980374208/cohavora-archive` Releases（WebRTC 硬编源码分支仍位于 `https://github.com/a980374208/webrtc_hardEncoder`；闭源厂商工具链如 HarmonyOS Command Line Tools 仅存私有存储），由 `webrtc-package.json`（Windows，`python build/prepare/prepare.py`）、`linux-packages.json`（Ubuntu，`python3 build/prepare/prepare.py`）、`webrtc-android-arm64-package.json`（Android，`python build/prepare/prepare.py --android-webrtc-only`）或 `webrtc-ohos-arm64-package.json` / `webrtc-ohos-x86_64-package.json`（HarmonyOS NEXT，`python build/prepare/prepare.py --ohos-webrtc-only` 或单架构 `--ohos-arm64-webrtc-only` / `--ohos-x86_64-webrtc-only`）固定。`webrtc-codecs-profile.json`、`webrtc-android-arm64-profile.json`、`webrtc-ohos-arm64-profile.json`、`webrtc-ohos-x86_64-profile.json`、`e2ee-backend-codecs-profile.json` 是供 CMake 校验的配对包审查配置；默认部署的 m144 v5 SDK 在 CMake 配置时会自动匹配对应审查 profile，使用外部自定义 SDK 或 E2EE overlay 时亦可显式指定 `WEBRTC_ROOT`、`COHAVORA_WEBRTC_PACKAGE_PROFILE`、`COHAVORA_E2EE_BACKEND_PACKAGE_DIR` 和 `COHAVORA_E2EE_BACKEND_PROFILE`。最小化 LGPLv2.1 H.265 软解运行时亦默认自动拉取并校验至 `deps/h265-runtime`（Windows 由 `h265-runtime-package.json` + `h265-runtime-profile.json` 固定，Linux 由 `linux-packages.json["h265_runtime"]` + `h265-runtime-linux-profile.json` 固定，均支持 `--h265-runtime-only` / `--h265-runtime-archive` / `--skip-h265-runtime`）；标准安装包默认仍不捆绑软解运行时（Windows 经 `-IncludeHevc`、Linux 经 `-DCOHAVORA_LINUX_INCLUDE_HEVC=ON` 显式开启）。

Linux 本地构建的 WebRTC SDK 使用其自身的 `metadata/package.json` 作为 `COHAVORA_WEBRTC_PACKAGE_PROFILE`，不能套用 Windows profile。Linux profile 要求 `platform=linux-x86_64`、公开宏 `RTC_ENABLE_H265`，并逐配置校验 libstdc++ ABI1、RTTI、PIC 与 `libwebrtc.a` 的 SHA-256（当前默认发布的 Ubuntu v5 包关闭内置 GPL `x265` 静态库，`rtc_use_x265=false`；仅当 profile 的 `external_static_libraries` 显式声明 `x265` 时才校验并链接 `libx265.a`）。Windows 继续使用原 CRT/STL 和厂商后端配置；H.265 发送仍受产品解码器可用性检查约束。Ubuntu v5 默认包内置 Linux 硬件编码后端（NVENC/CUDA、QSV/VAAPI DRM 及隔离 LGPL VAAPI runtime），产品侧仍须显式开启 `COHAVORA_LINUX_HW_ENCODERS=ON`；原 Windows `rtc_use_nvenc/qsv/amf` 不能直接用于 Linux。Linux 构建与硬件编码边界见 [Ubuntu 构建说明](../../docs/guides/BUILD_zh_CN.md#ubuntu-从源码构建)。

## Native E2EE backend overlay

E2EE 使用独立小型源码包与固定基础 SDK 配套；不替换 vendor 文件，不混用 Flutter 自定义音频 ABI。当前默认 profile 为 `e2ee-backend-codecs-profile.json`，基础 SDK 为 `webrtc-7f7e8b6-cohavora-bssl-dual-v5`。

从已按固定上游源码生成的 repair/guard 输入打包：

```powershell
python build/prepare/package_e2ee_backend.py --patched <reviewed-patched-directory> --guard <reviewed-media-guard-directory> --bsd-license <WebRTC-LICENSE> --apache-license <Apache-2.0-LICENSE> --output <new-output-directory>
cmake -S . -B <build-dir> -DCOHAVORA_E2EE_BACKEND_PACKAGE_DIR=<absolute-extracted-package-directory>
cmake --build <build-dir> --config RelWithDebInfo --target cohavora_app
```

包内保留 WebRTC BSD、Apache-2.0 许可证、原源码版权头、修改说明和固定 profile。输入须与 profile 中的固定上游版本和 SHA-256 匹配。ZIP 使用固定时间戳和排序，输出目录必须不存在，避免覆盖已有产物。此工具只产生本地归档，不上传或发布。

CMake 对照仓库内 profile 验证每个包输入，并验证基础 SDK Debug/Release 库 SHA-256；缺失或不匹配立即停止配置。该入口优先于两个独立输入目录参数。BoringSSL 前缀仍只作用于修复 object，应用 ASIO/OpenSSL 边界保持不变，object 仍直接加入最终链接，避免归档优先解析回原实现。未配置 overlay 的产品不能据此宣称支持 Required 媒体 E2EE；Room 能力准入保持拒绝，不降级明文。


overlay 包含 `cohavora_iv_sequence.h`：发送媒体和数据共享进程级、CSPRNG 初始化的 96 位递增 IV 分配器；Room/cryptor 重建和重装相同密钥不会重置进程分配状态。随机源失败或每进程总计 2^32 次额度耗尽时拒绝产生新的密文，没有明文回退。多个独立进程仍依赖随机起点的概率隔离，不宣称全系统绝对唯一或跨设备总调用次数已被集中管理。该实现保留 12 字节 IV 与接收解析，不改变协议格式。输入须使用当前 profile 对应目录，不把其他 `patched/` 目录自动视为当前输入。
