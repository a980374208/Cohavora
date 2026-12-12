# Packaging & Release Manifests

[中文版](PACKAGING_zh_CN.md) · [Back to README](../../README.md) · [Build Guide](BUILD.md)

Complete the Windows Release build described in [BUILD.md](BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) before packaging on Windows. Packaging commands only wrap existing build outputs and **do not recompile the application**. Whenever source code changes, rebuild first with `cmake --build --preset windows-x64-release` (or `cmake --workflow --preset windows-x64-release`; legacy alias `release` still works).

---

## Portable ZIP Archive (Windows)

```powershell
cpack --config out/build/windows-x64-release/CPackConfig.cmake -C Release -G ZIP
```

Output is written to `out/build/windows-x64-release/packages/` as `Cohavora-<version>-Windows-x64.zip`. Preserve the relative runtime layout inside the archive when extracting or distributing:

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
$Installer = 'out/installer/Cohavora-<version>-x64-Setup.exe'
& $SignTool verify /pa /all /tw $Installer
if ($LASTEXITCODE -ne 0) { throw 'Installer Authenticode verification failed' }
```

After verifying the installer signature, generate the Ed25519-signed `latest.json` with `packaging/updates/update_manifest.py create`. **Do not re-sign or modify the installer after generating `latest.json`.**

### Preprocessor Parameters & Behavior

- Standard packages bundle `Cohavora.exe`, `renderers/*.dll`, application icons, and [LICENSE](../../LICENSE). Pass `-IncludeHevc` to `build-installer.ps1` to verify and bundle the optional HEVC decoder runtime and its licenses.
- `AppBuildDir` defaults to `../Cohavora-private/build-debug/src/app/Release/` when compiling the `.iss` directly; override it to point at `out/build/windows-x64-release/src/app/Release` or a clean `cmake --install` staging directory.
- Installer behavior: supports Simplified Chinese & English, desktop shortcuts, optional auto-launch, per-machine (`/ALLUSERS`) or per-user (`/CURRENTUSER`) installation, in-place upgrades via fixed `AppId`, and silent installation (`/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /LOG="<path>"`). User data/credentials are preserved on uninstall.
- NSIS via CPack (`-G NSIS`) remains an independent legacy entry with separate uninstall metadata; do not mix upgrades between Inno Setup and NSIS.

| Parameter | Default / Purpose |
| --- | --- |
| `AppBuildDir` | Runtime directory containing `Cohavora.exe` and `renderers/`, or a clean `cmake --install` staging tree |
| `OutputDir` | `out/installer/` under the repository root |
| `ChineseMessagesFile` | `Languages/ChineseSimplified.isl` in the Inno Setup installation directory |
| `PackageCompression` | `lzma2/max` (use `lzma2/fast` for rapid local iteration) |
| `IncludeHevc` | Omitted by default; verified and enabled via `-IncludeHevc` on `build-installer.ps1` |

---

## Ubuntu, Android & Update Manifests

- **Ubuntu Packages (`DEB` / `.tar.gz` / debug symbols)**: After building `ubuntu-x64` (`--build-dir out/build/ubuntu-x64`) or `ubuntu-product`, run [packaging/linux/package.py](../../packaging/linux/package.py) to validate source/license materials and package via CPack. See [Ubuntu Packaging Guide](../../packaging/linux/README.md).
- **Android Packages (`APK` / `AAB`)**: Build in `android/` via `:app:assembleDebug` (debug), `:app:assembleLocalRelease` (local R8/ProGuard verification), `:app:assembleRelease` / `:app:bundleRelease` (production signed), or `:app:assembleDirectRelease` (production APK with direct-distribution updater). See [Android Release Guide](../../packaging/README.android-release.md).
- **Multi-Platform Signed Update Manifests & Symbols**: Windows (`update_manifest.py`), Linux (`linux_update_manifest.py`), and Android (`android_update_manifest.py`) each use independent Ed25519 manifests and public-key trust settings; see [Update Tools Guide](../../packaging/updates/README.md) and [Symbol Archiving Guide](../../packaging/README.symbols.md).
