# Code Signing Policy

> **Free code signing provided by [SignPath.io](https://signpath.io/), certificate by [SignPath Foundation](https://signpath.org/).**

## 1. Overview

This policy describes how official Windows release binaries for **Cohavora** (`https://github.com/a980374208/Cohavora`) are built, reviewed, and Authenticode code-signed through **SignPath Foundation**.

## 2. Signed Artifacts and Exclusions

### Covered by SignPath signing

Only official artifacts built from the public GitHub repository are signed:

- `Cohavora.exe` — the native Windows x64 desktop application executable (packaged inside the Windows installer).
- Pre-signed Inno Setup uninstaller stub (`uninst-*.e32` / `.e64`, staged as `uninstaller.exe` during signing and restored into `SignedUninstallerDir` before installer compilation), ensuring the installed `unins000.exe` carries a valid Authenticode signature.
- Optional standalone renderer modules (`renderers/cohavora-render-dx11.dll`, `renderers/cohavora-render-opengl.dll`) when built with `-DCOHAVORA_BUILTIN_RENDER_BACKENDS=OFF`.
- `Cohavora-<version>-windows-x64-Setup.exe` — the final Inno Setup installer wrapping the already-signed payload and pre-signed uninstaller stub.

### Explicitly excluded

- **Third-party libraries and runtimes** (such as the optional LGPLv2.1 FFmpeg HEVC decoder DLLs `avcodec-61.dll` and `avutil-59.dll`) are never submitted to SignPath or re-signed with the project certificate.
- **Locally built developer binaries** are never signed with the SignPath Foundation production certificate. Local development builds use a separate non-trusted self-signed certificate managed by `packaging/windows/build-installer.ps1`.

## 3. Build and Signing Provenance

- All production signing requests run strictly on **GitHub-hosted runners** (`windows-2025`) via the public workflow [`.github/workflows/windows-release-signpath.yml`](../.github/workflows/windows-release-signpath.yml).
- Prebuilt dependencies (`WebRTC`, `Qt`, and optional `h265-runtime`) and `Inno Setup 7.1.0` are pinned and SHA-256 verified before compilation.
- Two SignPath Artifact Configurations govern the two-pass workflow and enforce PE file metadata restrictions (`ProductName="Cohavora"`, `CompanyName="Cohavora"`, and a consistent `ProductVersion="${version}"` across each build):
  - `windows-payload`: [`packaging/windows/signpath/artifact-config-windows-payload.xml`](../packaging/windows/signpath/artifact-config-windows-payload.xml)
  - `windows-installer`: [`packaging/windows/signpath/artifact-config-windows-installer.xml`](../packaging/windows/signpath/artifact-config-windows-installer.xml)
- SignPath validates artifact origin via GitHub Origin Verification and signs inside a Hardware Security Module (HSM). Maintainers never have direct access to the production signing private key.

## 4. Team Roles and Access Control

- **Committers and reviewers**: `@a980374208` and explicitly authorized repository maintainers. Pull requests from external contributors must be reviewed by a team member before merging into release branches or tags.
- **Approvers**: `@a980374208`. Every official release requires manual approval in SignPath before production signing proceeds.
- **MFA Requirement**: All team members with repository push/admin rights or SignPath accounts must use multi-factor authentication (MFA) for both GitHub and SignPath access.

## 5. Privacy Policy Statement

> This program will not transfer any information to other networked systems unless specifically requested by the user or the person installing or operating it.

Cohavora is an open-source, self-hosted conferencing client. It does not transmit personal data, telemetry, or meeting media to any third-party service without explicit user or administrator configuration. Connections to LiveKit media servers, Cohavora Server business backends, or optional AI/ASR providers are initiated only when explicitly configured by the user or deployer, and any data sent to those endpoints is governed by the privacy policy of the operator or third-party provider chosen by the user.

## 6. Verifying Signatures and Update Manifests

1. Right-click the downloaded `Cohavora-<version>-windows-x64-Setup.exe` or `Cohavora.exe`, open **Properties → Digital Signatures**, and verify the signer is **SignPath Foundation**.
2. Or run Microsoft `signtool.exe` from the Windows SDK:
   ```powershell
   signtool verify /pa /all /tw Cohavora-<version>-windows-x64-Setup.exe
   ```
3. Windows Authenticode signing and Cohavora's Ed25519 update manifest (`latest.json`) are complementary:
   - **SignPath** authenticates the Windows PE executables and installer binaries (`WinVerifyTrust` enforced before launching updates, optionally pinned via `COHAVORA_UPDATE_TRUSTED_PUBLISHER_NAMES="SignPath Foundation"`).
   - **Ed25519** signs `latest.json` offline *after* SignPath signing completes; installers are never re-signed or modified after `latest.json` is generated. See [`packaging/updates/README.md`](../packaging/updates/README.md).
