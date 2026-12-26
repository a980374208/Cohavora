# Packaging & Release Manifests

[中文版](PACKAGING_zh_CN.md) · [Back to README](../../README.md) · [Build Guide](BUILD.md)

Complete the Windows Release build described in [BUILD.md](BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) before packaging on Windows. Packaging commands only wrap existing build outputs and **do not recompile the application**. Whenever source code changes, rebuild first with `cmake --build --preset windows-x64-release` (or `cmake --workflow --preset windows-x64-release`; legacy alias `release` still works).

---

## Portable ZIP Archive (Windows)

```powershell
cpack --config out/build/windows-x64-release/CPackConfig.cmake -C Release -G ZIP
```

Output is written to `out/build/windows-x64-release/packages/` as `Cohavora-<version>-Windows-x64.zip`. With the default `COHAVORA_BUILTIN_RENDER_BACKENDS=ON`, DX11 and OpenGL render backends are statically linked into `Cohavora.exe`, so the default ZIP ships `Cohavora.exe` directly with no `renderers/` directory.

If you explicitly configured with `-DCOHAVORA_BUILTIN_RENDER_BACKENDS=OFF`, CPack also bundles the standalone override modules and you must preserve the relative layout when extracting or distributing:

```text
Cohavora.exe
renderers/
  cohavora-render-dx11.dll
  cohavora-render-opengl.dll
```

---

## Inno Setup Installer

Install [Inno Setup](https://jrsoftware.org/isinfo.php) and compile with [CohavoraInstaller.iss](../../packaging/windows/CohavoraInstaller.iss). **Inno Setup 7** (tested with 7.1) is recommended; Inno Setup 6.x requires at least 6.3 and a matching `ChineseSimplified.isl` language file (English uses the bundled `Default.isl`).

Both the installer and uninstaller require Authenticode signing. For local development builds, [build-installer.ps1](../../packaging/windows/build-installer.ps1) creates and reuses a `Cohavora Self-Signed` certificate in the current user certificate store with a non-exportable RSA private key, writing the public certificate and thumbprint config to `%LOCALAPPDATA%\Cohavora\signing\authenticode-selfsigned.cer` and `authenticode-selfsigned.json`. Corrupted configs, missing certificates, or expired certificates fail explicitly rather than silently rotating keys.

Run from the repository root with your local ISCC and Windows SDK `signtool.exe` paths. Both `AppBuildDir` and `OutputDir` are required, and `OutputDir` should be a fresh or empty directory so stale uninstaller signature caches from another certificate are not reused:

```powershell
$AppBuildDir = (Resolve-Path 'out/build/windows-x64-release/src/app/Release').Path
& .\packaging\windows\build-installer.ps1 `
    -Iscc 'C:\Program Files (x86)\Inno Setup 7\ISCC.exe' `
    -SignTool 'C:\Program Files (x86)\Windows Kits\10\bin\<SDK-version>\x64\signtool.exe' `
    -AppBuildDir $AppBuildDir `
    -OutputDir 'C:\packages\selfsigned-output'
```

> **Note on self-signed installers**: `build-installer.ps1` does not install the self-signed certificate into Trusted Root CAs, so Windows may still display an "Unknown Publisher" prompt. Self-signed mode does not accept `-TimestampUrl`. The existing Ed25519 PEM key signs update manifests (`latest.json`) only and cannot replace an Authenticode code-signing certificate.

The ISS script invokes a signing tool named `cohavora` passed via `/Scohavora=<cmd>`; missing tools or signing failures stop compilation without falling back to unsigned binaries. For production releases with a trusted certificate, pass `-Production`, `-CertificateThumbprint`, and an RFC 3161 `-TimestampUrl`, or invoke `ISCC.exe` directly:

```powershell
# Optional: register the local self-signed tool in Inno Setup IDE once (does not package)
& .\packaging\windows\build-installer.ps1 -ConfigureIdeSignToolOnly `
    -Iscc 'C:\Program Files (x86)\Inno Setup 7\ISCC.exe' `
    -SignTool 'C:\Program Files (x86)\Windows Kits\10\bin\<SDK-version>\x64\signtool.exe'
```

Direct `ISCC.exe` invocation with a trusted certificate in the current user `My` store (`$q` and `$f` are Inno Setup placeholders):

```powershell
$iscc = 'C:\Program Files (x86)\Inno Setup 7\ISCC.exe'
$SignTool = 'C:\Program Files (x86)\Windows Kits\10\bin\<SDK-version>\x64\signtool.exe'
$CertificateThumbprint = '<40-hex-thumbprint>'
$TimestampUrl = '<RFC3161-timestamp-url>'
$SignCommand = '$q{0}$q sign /sha1 {1} /s My /fd SHA256 /tr $q{2}$q /td SHA256 $f' -f `
    $SignTool, $CertificateThumbprint, $TimestampUrl
$AppBuildDir = (Resolve-Path 'out/build/windows-x64-release/src/app/Release').Path
& $iscc "/Scohavora=$SignCommand" "/DAppBuildDir=$AppBuildDir" packaging/windows/CohavoraInstaller.iss
if ($LASTEXITCODE -ne 0) { throw 'Inno Setup build failed' }
```

Verify a production-signed installer (non-zero exit codes including warnings must be resolved):

```powershell
$Installer = 'out/installer/Cohavora-<version>-windows-x64-Setup.exe'
& $SignTool verify /pa /all /tw $Installer
if ($LASTEXITCODE -ne 0) { throw 'Installer Authenticode verification failed' }
```

After verifying the installer signature, generate the Ed25519-signed `latest.json` with `packaging/updates/update_manifest.py create`. **Do not re-sign or modify the installer after generating `latest.json`.** Windows update checks default to HTTPS (`COHAVORA_UPDATE_ALLOW_HTTP_ORIGIN=OFF`) and enforce `WinVerifyTrust` Authenticode verification before launching the installer (supporting optional `COHAVORA_UPDATE_TRUSTED_SIGNER_SHA256S` / `COHAVORA_UPDATE_TRUSTED_PUBLISHER_NAMES` certificate pinning and optional manifest `expires_at` freshness).

### Preprocessor Parameters & Behavior

- Standard packages bundle `Cohavora.exe`, application icon (`cohavora.ico`), and [LICENSE](../../LICENSE) (DX11/OpenGL renderers are statically linked by default, and upgrades automatically remove legacy `renderers/*.dll`). Pass `-ExternalRenderers` to `build-installer.ps1` (or `/DExternalRenderers=1` to `ISCC.exe`) only when packaging a build configured with `-DCOHAVORA_BUILTIN_RENDER_BACKENDS=OFF`. Pass `-IncludeHevc` to `build-installer.ps1` to verify against [h265-runtime-profile.json](../../build/prepare/h265-runtime-profile.json) and bundle the minimal LGPLv2.1 HEVC decoder runtime (`avcodec-61.dll`, `avutil-59.dll`, `licenses/ffmpeg/COPYING.LGPLv2.1`); legacy GPL/x264/swresample/zlib extras are retired unconditionally on upgrade.
- `AppBuildDir` defaults to `../Cohavora-test/build-debug/src/app/Release/` when compiling the `.iss` directly; override it to point at `out/build/windows-x64-release/src/app/Release` or a clean `cmake --install` staging directory.
- Installer behavior: supports Simplified Chinese & English, desktop shortcuts, optional auto-launch, per-machine (`/ALLUSERS`) or per-user (`/CURRENTUSER`) installation, in-place upgrades via fixed `AppId`, and silent installation (`/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /LOG="<path>"`). User data/credentials are preserved on uninstall.
- NSIS via CPack (`-G NSIS`) remains an independent legacy entry with separate uninstall metadata; do not mix upgrades between Inno Setup and NSIS.

### SignPath Cloud Signing (Pre-Signed Uninstaller)

For official Windows code signing via **SignPath.io / SignPath Foundation** (no local private key), the repository provides a two-pass external pre-signing workflow so `Cohavora.exe`, the installed uninstaller (`unins000.exe`), and `Cohavora-<version>-windows-x64-Setup.exe` are all Authenticode-signed without re-signing third-party LGPL FFmpeg DLLs (`avcodec-61.dll` / `avutil-59.dll`). See [CODE_SIGNING_POLICY.md](../CODE_SIGNING_POLICY.md).

1. **SignPath & GitHub Setup**:
   - Under the `cohavora` project's **Artifact Configurations**, create:
     - slug `windows-payload` from [artifact-config-windows-payload.xml](../../packaging/windows/signpath/artifact-config-windows-payload.xml) (`Cohavora.exe`, `uninstaller.exe`, and optional `renderers/cohavora-render-*.dll`);
     - slug `windows-installer` from [artifact-config-windows-installer.xml](../../packaging/windows/signpath/artifact-config-windows-installer.xml) (`Cohavora-*-windows-x64-Setup.exe`).
   - Ensure the SignPath GitHub App is installed for Origin Verification, and add repository Secret `SIGNPATH_API_TOKEN` and Variable `SIGNPATH_ORGANIZATION_ID`.
2. **Two-Pass Workflow**:
   - [windows-release-signpath.yml](../../.github/workflows/windows-release-signpath.yml) runs on GitHub-hosted `windows-2025` runners and invokes [signpath-installer.ps1](../../packaging/windows/signpath-installer.ps1):
     - **Pass 1 (`PreparePayload`)**: runs `ISCC.exe -ni /DExternalSign=1 /DSignedUninstallerDir=<dir>` to emit the unsigned `uninst-*.e32`/`.e64` stub, stages it as `uninstaller.exe` (matching SignPath `<pe-file>` extension rules), and submits it with `Cohavora.exe` to `windows-payload`.
     - **Pass 2 (`BuildInstaller`)**: verifies the signed payload, restores the signed `uninstaller.exe` back to its original stub filename in `SignedUninstallerDir`, runs Pass 2 `ISCC.exe` to embed the pre-signed uninstaller, and submits the resulting Setup EXE to `windows-installer`.
     - **Final Verification (`VerifyFinal`)**: for `release-signing`, enforces `signtool verify /pa /all /tw` and publisher CN verification, then writes `<artifact>-sha256sums.txt`.
3. **Update Manifests & Publisher Pinning**:
   - Release workflow runs configure `-DCOHAVORA_UPDATE_TRUSTED_PUBLISHER_NAMES="SignPath Foundation"` (preferring publisher CN pinning over a single leaf SHA-256 so certificate rotation does not break upgrades).
   - After downloading the signed installer from SignPath/GitHub, run `packaging/updates/update_manifest.py create` and `verify` offline to produce the Ed25519-signed `latest.json` and attach it to the release. Never modify or re-sign the installer afterward.
   - **Pre-approval cloud dry run**: Before SignPath Foundation approval and secret configuration, trigger the workflow manually with `dry_run_self_signed: true` and `signing_policy: test-signing` to exercise cloud compilation, PE metadata checks, and two-pass pre-signed packaging using an ephemeral runner self-signed certificate (uploads `cohavora-windows-x64-dry-run-self-signed` only; cannot publish a Release).
   - **Unsigned community release mode**: Manual runs default to `signing_policy: unsigned`, which compiles a single-pass installer via `/DAllowUnsigned=1`, outputs `Cohavora-<version>-windows-x64-unsigned-Setup.exe` + `Cohavora-<version>-windows-x64-unsigned-Setup.exe-sha256sums.txt` (`cohavora-windows-x64-unsigned`), and supports `publish_draft_release: true`. To publish unsigned `v*.*.*` tag releases before SignPath approval, set repository Variable `COHAVORA_WINDOWS_RELEASE_SIGNING_MODE=unsigned`. Because the Windows in-app auto-updater keeps `requireAuthenticode = true` (`WinVerifyTrust`), do **not** publish `latest.json` for unsigned installers; leaving `COHAVORA_UPDATE_TRUSTED_PUBLISHER_NAMES` empty in unsigned builds lets those clients upgrade seamlessly once a publicly trusted certificate is active.
   - **Draft Release safety guards**: On Windows, `publish_draft_release: true` is restricted to `release-signing` or `unsigned` (`test-signing` and `dry_run_self_signed` are rejected). Across all four platform release workflows (Windows, Linux, Android, HarmonyOS), both the preflight step and the publish step verify that the target `release_tag` already exists on `origin` and matches the current build commit SHA, pass `--verify-tag` to `gh release create`, and strictly require any existing target release to remain a Draft (`isDraft == true`, including after a concurrent create failure) rather than overwriting an already-published Release.

| Parameter | Default / Purpose |
| --- | --- |
| `AppBuildDir` | Runtime directory containing `Cohavora.exe` (plus `renderers/` only when `ExternalRenderers` is enabled), or a clean `cmake --install` staging tree |
| `OutputDir` | `out/installer/` under the repository root |
| `ChineseMessagesFile` | `Languages/ChineseSimplified.isl` in the Inno Setup installation directory |
| `PackageCompression` | `lzma2/ultra64` (with `LZMADictionarySize=65536` and `SolidCompression=yes`; pass `-Compression lzma2/fast` or `/DPackageCompression=lzma2/fast` for rapid local iteration) |
| `ExternalRenderers` | Omitted by default (static builtin renderers); pass `-ExternalRenderers` to `build-installer.ps1` or `/DExternalRenderers=1` for `-DCOHAVORA_BUILTIN_RENDER_BACKENDS=OFF` builds |
| `IncludeHevc` | Omitted by default; verified and enabled via `-IncludeHevc` on `build-installer.ps1` (minimal LGPLv2.1 `avcodec-61.dll` + `avutil-59.dll` + `COPYING.LGPLv2.1`) |

---

## Ubuntu, Android, HarmonyOS & Update Manifests

- **Ubuntu Packages (`DEB` / `.tar.xz` / debug symbols / VAAPI companion archive)**: After building `ubuntu-x64` (`--build-dir out/build/ubuntu-x64`) or `ubuntu-product`, run [packaging/linux/package.py](../../packaging/linux/package.py) to validate source/license materials and package via CPack. `--generator all` defaults to `DEB` (`zstd` compression) + `TXZ` (`.tar.xz`; `TGZ` remains selectable via `--generator TGZ`) and emits the LGPLv2.1 VAAPI companion source/relink archive (`cohavora-vaapi-source-relink-<version>.tar.xz` + `-sha256sums.txt`) unless `COHAVORA_LINUX_EMBED_VAAPI_SOURCE=ON`. See [Ubuntu Packaging Guide](../../packaging/linux/README.md). Cloud CI is provided by [linux-release.yml](../../.github/workflows/linux-release.yml) (runs on `ubuntu-24.04` and builds inside an `ubuntu:22.04` baseline container for `GLIBC <= 2.35` / `GLIBCXX <= 3.4.30`; triggered on `v*.*.*` tags or `workflow_dispatch` with `include_hevc`, `external_renderers`, `debian_revision`, `publish_draft_release`, and `release_tag`).
- **Android Packages (`APK` / `AAB` / Optional Plugin APKs)**: Build in `android/` via `:app:assembleDebug` (debug), `:app:assembleLocalRelease` (local R8/ProGuard verification), `:app:assembleRelease` / `:app:bundleRelease` (production signed; pass `-PcohavoraBundlePackaging=true` for AAB non-legacy `jniLibs` packaging), or `:app:assembleDirectRelease` (production APK with direct-distribution updater), plus optional companion plugin APKs (`:plugin-ai-litert`, `:plugin-ai-qnn` with `v68` / `v69` / `v73` / `v75` / `v79` HTP flavors, and `:plugin-asr`). See [Android Release Guide](../../packaging/README.android-release.md). Cloud CI is provided by [android-release.yml](../../.github/workflows/android-release.yml) (triggered on `v*.*.*` tags or `workflow_dispatch`; `local-release` and `debug` require no secrets for dry runs, while `release` and `direct-release` require Secrets `COHAVORA_ANDROID_KEYSTORE_BASE64`, `COHAVORA_KEYSTORE_PASSWORD`, `COHAVORA_KEY_ALIAS`, `COHAVORA_KEY_PASSWORD`, and `COHAVORA_SIGNER_SHA256`, plus Variables `COHAVORA_ANDROID_UPDATE_PRIMARY_URL` and `COHAVORA_ANDROID_UPDATE_PUBLIC_KEY_HEX` for `direct-release`; signed modes support Draft Release attachment).
- **HarmonyOS NEXT Packages (Signed Release HAP & Verification)**: Build `kernel-ohos-arm64-release` (`OHOS_STL=c++_static`, `COHAVORA_ENABLE_AUTOMATION_WS=OFF`), stage native libs via `python harmony/scripts/stage_native_libs.py --build-type release --arch arm64-v8a`, build the signed Release HAP via Hvigor (requires signing env vars + 64-hex `COHAVORA_OHOS_UPDATE_PUBLIC_KEY_HEX`; `harmony/entry/build-profile.json5` strips debug symbols and excludes `x86_64`), and verify with [harmony/scripts/verify_ohos_release.py](../../harmony/scripts/verify_ohos_release.py). Cloud CI is provided by [harmony-release.yml](../../.github/workflows/harmony-release.yml) (runs on `ubuntu-24.04` and fetches Linux HarmonyOS Command Line Tools directly from private storage on every run with mandatory SHA-256 verification and no shared GitHub Actions Cache: either Mode 1 private GitHub Release via Variables `COHAVORA_OHOS_SDK_GH_REPO` / `COHAVORA_OHOS_SDK_GH_TAG` / `COHAVORA_OHOS_SDK_GH_ASSET` + Secret `COHAVORA_OHOS_SDK_GH_TOKEN`, or Mode 2 private HTTPS/OSS URL via Secret `COHAVORA_OHOS_CLI_URL` + optional Secret `COHAVORA_OHOS_CLI_AUTH_HEADER`; **required** Variable `COHAVORA_OHOS_CLI_SHA256` must be a 64-hex SHA-256 digest in both modes; default `unsigned-release` requires no signing cert, while `release` requires Secrets `COHAVORA_OHOS_STORE_FILE_BASE64`, `COHAVORA_OHOS_STORE_PASSWORD`, `COHAVORA_OHOS_KEY_ALIAS`, `COHAVORA_OHOS_KEY_PASSWORD`, `COHAVORA_OHOS_PROFILE_BASE64`, `COHAVORA_OHOS_CERTPATH_BASE64`, and Variable `COHAVORA_OHOS_UPDATE_PUBLIC_KEY_HEX`).
- **Multi-Platform Signed Update Manifests & Symbols**: Windows (`update_manifest.py`, `schema 1`), Linux (`linux_update_manifest.py`, `schema 2`), Android (`android_update_manifest.py`, `schema 3`), and HarmonyOS ([ohos_update_manifest.py](../../packaging/updates/ohos_update_manifest.py), `schema 3` + bounded HAP Central-Directory verification) each use independent Ed25519 manifests and public-key trust settings, all supporting optional `expires_at` anti-replay freshness. See [Update Tools Guide](../../packaging/updates/README.md) and [Symbol Archiving Guide](../../packaging/README.symbols.md).
