# Android 安装包

在 `android` 目录执行构建。普通开发使用 `:app:assembleDebug`。本地验证混淆和资源缩减使用 `:app:assembleLocalRelease`，应用名为 Cohavora Local，包名为 `com.cohavora.android.local`，由 Android 开发调试密钥签名。

正式 APK 使用 `:app:assembleRelease`，正式 AAB 使用 `:app:bundleRelease`。从本机受保护的发布配置注入以下变量：

| 环境变量 | 对应 Gradle 属性 | 内容 |
| --- | --- | --- |
| `COHAVORA_KEYSTORE_PATH` | `cohavoraKeystorePath` | 签名库路径 |
| `COHAVORA_KEYSTORE_PASSWORD` | `cohavoraKeystorePassword` | 签名库密码 |
| `COHAVORA_KEY_ALIAS` | `cohavoraKeyAlias` | 私钥别名 |
| `COHAVORA_KEY_PASSWORD` | `cohavoraKeyPassword` | 私钥密码 |
| `COHAVORA_SIGNER_SHA256` | `cohavoraSignerSha256` | 发布渠道预先约定的证书 SHA-256 |

Gradle 在发行打包前校验私钥、有效期和证书身份。使用 Play App Signing 时，AAB 在上传前核对上传证书；通过渠道取得的 APK 按渠道安装签名核对。

APK 使用 Android SDK 的 `apksigner verify --print-certs` 检查最终签名。AAB 使用 JDK 的 `jarsigner -verify` 校验签名并以 `keytool -printcert -jarfile` 核对证书指纹。验收升级时，在隔离设备上先安装同一渠道的上一版，再安装版本号更高的新包，确认应用数据保留。
