#requires -Version 5.1
# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

<#
Two-pass Inno Setup orchestration for external/cloud Authenticode signing
(e.g. SignPath) including pre-signed uninstaller stubs.

Actions:
  PreparePayload  Pass 1 ISCC invocation generating the unsigned uninstaller
                  stub (uninst-*.e32 / .e64), staged as uninstaller.exe with
                  Cohavora.exe (and optional renderers/*.dll). Third-party
                  LGPL HEVC DLLs are never staged for re-signing.
  BuildInstaller  Verifies signed payload binaries, restores the signed
                  uninstaller stub into SignedUninstallerDir, optionally
                  builds a signed portable ZIP (when -IncludePortableZip is
                  set), and runs Pass 2 ISCC to produce the unsigned final
                  Setup EXE embedding the signed uninstaller.
  VerifyFinal     Verifies the signed final Setup EXE, copies it to
                  FinalOutputDir, and writes <artifact>-sha256sums.txt for
                  each final artifact.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('PreparePayload', 'BuildInstaller', 'VerifyFinal')]
    [string]$Action,

    [string]$Iscc,
    [string]$AppBuildDir,
    [Parameter(Mandatory = $true)]
    [string]$WorkDir,
    [string]$SignedPayloadDir,
    [string]$SignedInstallerDir,
    [string]$OutputDir,
    [string]$FinalOutputDir,
    [switch]$IncludeHevc,
    [switch]$ExternalRenderers,
    [switch]$IncludePortableZip,
    [string]$Compression,
    [string]$ChineseMessagesFile,
    [switch]$RequirePublicTrust,
    [string]$SignTool,
    [string]$ExpectedPublisherName
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$InstallerScript = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot 'CohavoraInstaller.iss')).Path
$HevcProfilePath = Join-Path $PSScriptRoot '..\..\build\prepare\h265-runtime-profile.json'
$StateSchema = 'cohavora-signpath-installer-v1'

function Resolve-FullPath([string]$PathValue) {
    return $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($PathValue)
}

function Reset-Directory([string]$DirPath) {
    if (Test-Path -LiteralPath $DirPath) {
        Remove-Item -LiteralPath $DirPath -Recurse -Force
    }
    [void](New-Item -ItemType Directory -Path $DirPath -Force)
}

function Require-NonEmptyParam([string]$Name, [string]$Value) {
    if ([string]::IsNullOrWhiteSpace($Value)) {
        throw "Action '$Action' requires parameter -$Name."
    }
}

function Format-ProcessArgument([string]$Argument) {
    if ($Argument.Length -eq 0) {
        return '""'
    }
    if ($Argument -notmatch '[\s"]') {
        return $Argument
    }
    $builder = New-Object System.Text.StringBuilder
    [void]$builder.Append('"')
    $backslashes = 0
    foreach ($ch in $Argument.ToCharArray()) {
        if ($ch -eq '\') {
            $backslashes++
        } elseif ($ch -eq '"') {
            [void]$builder.Append('\', $backslashes * 2 + 1)
            [void]$builder.Append('"')
            $backslashes = 0
        } else {
            if ($backslashes -gt 0) {
                [void]$builder.Append('\', $backslashes)
                $backslashes = 0
            }
            [void]$builder.Append($ch)
        }
    }
    if ($backslashes -gt 0) {
        [void]$builder.Append('\', $backslashes * 2)
    }
    [void]$builder.Append('"')
    return $builder.ToString()
}

function Invoke-NativeCapture([string]$FilePath, [string[]]$Arguments) {
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $FilePath
    $psi.Arguments = (($Arguments | ForEach-Object { Format-ProcessArgument $_ }) -join ' ')
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.CreateNoWindow = $true

    $proc = New-Object System.Diagnostics.Process
    $proc.StartInfo = $psi
    [void]$proc.Start()
    $stdoutTask = $proc.StandardOutput.ReadToEndAsync()
    $stderrTask = $proc.StandardError.ReadToEndAsync()
    $proc.WaitForExit()
    $stdout = $stdoutTask.GetAwaiter().GetResult()
    $stderr = $stderrTask.GetAwaiter().GetResult()
    $exitCode = $proc.ExitCode
    $proc.Dispose()

    return [pscustomobject]@{
        ExitCode = $exitCode
        StdOut   = $stdout
        StdErr   = $stderr
        Combined = ($stdout + "`n" + $stderr).Trim()
    }
}

function Get-HevcRelativeAssets {
    if (-not (Test-Path -LiteralPath $HevcProfilePath -PathType Leaf)) {
        throw "Missing HEVC runtime profile: $HevcProfilePath"
    }
    $profile = Get-Content -LiteralPath $HevcProfilePath -Raw | ConvertFrom-Json
    $assets = @()
    foreach ($asset in $profile.files.PSObject.Properties) {
        if ($asset.Name -match '^bin/([A-Za-z0-9._-]+\.dll)$') {
            $relative = 'media-codecs/' + $Matches[1]
        } elseif ($asset.Name -match '^licenses/[A-Za-z0-9_-]+/[A-Za-z0-9._-]+$') {
            $relative = 'media-codecs/' + $asset.Name
        } else {
            continue
        }
        $assets += [pscustomobject]@{
            Relative = $relative
            Sha256   = [string]$asset.Value
        }
    }
    if ($assets.Count -eq 0) {
        throw "No packagable HEVC assets found in profile: $HevcProfilePath"
    }
    return $assets
}

function Assert-HevcRuntime([string]$SourceAppDir, [string]$CopyTargetDir) {
    $assets = Get-HevcRelativeAssets
    foreach ($asset in $assets) {
        $srcFile = Join-Path $SourceAppDir ($asset.Relative.Replace('/', '\'))
        if (-not (Test-Path -LiteralPath $srcFile -PathType Leaf)) {
            throw "Missing HEVC packaging input: $($asset.Relative)"
        }
        $actualHash = (Get-FileHash -LiteralPath $srcFile -Algorithm SHA256).Hash
        if ($actualHash -ne $asset.Sha256.ToUpperInvariant()) {
            throw "Mismatched HEVC packaging input SHA-256: $($asset.Relative)"
        }
        if ($CopyTargetDir) {
            $dstFile = Join-Path $CopyTargetDir ($asset.Relative.Replace('/', '\'))
            $dstParent = Split-Path -Parent $dstFile
            [void](New-Item -ItemType Directory -Path $dstParent -Force)
            Copy-Item -LiteralPath $srcFile -Destination $dstFile -Force
        }
    }
}

function Write-Utf8NoBom([string]$PathValue, [string]$Content) {
    $utf8NoBom = New-Object System.Text.UTF8Encoding($false)
    [System.IO.File]::WriteAllText($PathValue, $Content, $utf8NoBom)
}

function Get-FileSha256Lower([string]$FilePath) {
    return (Get-FileHash -LiteralPath $FilePath -Algorithm SHA256).Hash.ToLowerInvariant()
}

function Resolve-ArtifactDirectory([string]$InputDir, [string]$ExtractDir) {
    $resolvedInput = (Resolve-Path -LiteralPath $InputDir).Path
    $zipFiles = @(Get-ChildItem -LiteralPath $resolvedInput -Filter '*.zip' -File)
    if ($zipFiles.Count -gt 1) {
        $names = ($zipFiles | ForEach-Object { $_.Name }) -join ', '
        throw "Expected at most one ZIP archive in '$resolvedInput', found multiple: $names"
    }
    if ($zipFiles.Count -eq 1) {
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        Reset-Directory $ExtractDir
        [System.IO.Compression.ZipFile]::ExtractToDirectory($zipFiles[0].FullName, $ExtractDir)
        return $ExtractDir
    }
    return $resolvedInput
}

function Format-DirectoryContents([string]$DirPath) {
    if (-not (Test-Path -LiteralPath $DirPath)) {
        return '(directory does not exist)'
    }
    $items = @(Get-ChildItem -LiteralPath $DirPath -Recurse -File | ForEach-Object {
        $_.FullName.Substring($DirPath.Length).TrimStart('\', '/')
    })
    if ($items.Count -eq 0) {
        return '(empty)'
    }
    return ($items -join ', ')
}

function Assert-AuthenticodeSigned(
    [string]$FilePath,
    [switch]$PublicTrustRequired,
    [string]$SignToolPath,
    [string]$PublisherCn
) {
    if (-not (Test-Path -LiteralPath $FilePath -PathType Leaf)) {
        throw "Cannot verify signature; file not found: $FilePath"
    }
    $sig = Get-AuthenticodeSignature -LiteralPath $FilePath
    if (-not $sig.SignerCertificate) {
        throw "Missing Authenticode signer certificate on: $FilePath (status=$($sig.Status))"
    }
    if ($sig.Status -in @('NotSigned', 'HashMismatch', 'NotSupported', 'Incompatible')) {
        throw "Invalid Authenticode signature on: $FilePath (status=$($sig.Status), message=$($sig.StatusMessage))"
    }
    if (-not [string]::IsNullOrWhiteSpace($PublisherCn)) {
        $actualCn = $sig.SignerCertificate.GetNameInfo(
            [System.Security.Cryptography.X509Certificates.X509NameType]::SimpleName,
            $false
        )
        if ($actualCn -ne $PublisherCn) {
            throw "Unexpected Authenticode publisher CN on '$FilePath': expected '$PublisherCn', got '$actualCn'."
        }
    }
    if ($PublicTrustRequired) {
        if ([string]::IsNullOrWhiteSpace($SignToolPath)) {
            throw 'SignTool path is required when -RequirePublicTrust is specified.'
        }
        $verify = Invoke-NativeCapture -FilePath $SignToolPath -Arguments @('verify', '/pa', '/all', '/tw', $FilePath)
        if ($verify.ExitCode -ne 0) {
            throw "signtool verify /pa /all /tw failed for '$FilePath' (exit=$($verify.ExitCode)): $($verify.Combined)"
        }
    }
    return $sig
}

function New-CommonIsccArgs(
    [string]$UninstallerCacheDir,
    [string]$TargetAppDir,
    [string]$TargetOutputDir,
    [bool]$UseIncludeHevc,
    [bool]$UseExternalRenderers,
    [string]$PackageCompression,
    [string]$MessagesFile
) {
    $argsList = @(
        '-ni',
        '/DExternalSign=1',
        "/DSignedUninstallerDir=$UninstallerCacheDir",
        "/DAppBuildDir=$TargetAppDir",
        "/DOutputDir=$TargetOutputDir"
    )
    if ($UseIncludeHevc) {
        $argsList += '/DIncludeHevc=1'
    }
    if ($UseExternalRenderers) {
        $argsList += '/DExternalRenderers=1'
    }
    if (-not [string]::IsNullOrWhiteSpace($PackageCompression)) {
        $argsList += "/DPackageCompression=$PackageCompression"
    }
    if (-not [string]::IsNullOrWhiteSpace($MessagesFile)) {
        $resolvedMessages = (Resolve-Path -LiteralPath $MessagesFile).Path
        $argsList += "/DChineseMessagesFile=$resolvedMessages"
    }
    $argsList += $InstallerScript
    return $argsList
}

function Get-ValidatedState([string]$WorkRoot) {
    $statePath = Join-Path $WorkRoot 'state.json'
    if (-not (Test-Path -LiteralPath $statePath -PathType Leaf)) {
        throw "Missing state file '$statePath'. Run -Action PreparePayload first."
    }
    $state = Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json
    if ($state.schema -ne $StateSchema) {
        throw "Unexpected state schema in '$statePath': $($state.schema)"
    }
    if (-not $state.app_version -or $state.app_version -notmatch '^\d+\.\d+\.\d+(\.\d+)?$') {
        throw "Invalid app_version in '$statePath': $($state.app_version)"
    }
    if (-not $state.uninstaller_stub_name -or $state.uninstaller_stub_name -notmatch '^uninst-.+\.e(32|64)$') {
        throw "Invalid uninstaller_stub_name in '$statePath': $($state.uninstaller_stub_name)"
    }
    return $state
}

$WorkDir = Resolve-FullPath $WorkDir
$UninstallerCacheDir = Join-Path $WorkDir 'uninstaller-cache'
$Pass1OutputDir = Join-Path $WorkDir 'pass1-output'
$PayloadUnsignedDir = Join-Path $WorkDir 'payload-unsigned'
$PayloadExtractedDir = Join-Path $WorkDir 'payload-signed-extracted'
$SignedAppStageDir = Join-Path $WorkDir 'signed-app-stage'
$InstallerUnsignedDir = Join-Path $WorkDir 'installer-unsigned'
$InstallerExtractedDir = Join-Path $WorkDir 'installer-signed-extracted'
$StatePath = Join-Path $WorkDir 'state.json'

if ($Action -eq 'PreparePayload') {
    Require-NonEmptyParam 'Iscc' $Iscc
    Require-NonEmptyParam 'AppBuildDir' $AppBuildDir
    $Iscc = (Resolve-Path -LiteralPath $Iscc).Path
    $AppBuildDir = (Resolve-Path -LiteralPath $AppBuildDir).Path

    $appExe = Join-Path $AppBuildDir 'Cohavora.exe'
    $requiredFiles = @('Cohavora.exe')
    if ($ExternalRenderers) {
        $requiredFiles += @('renderers\cohavora-render-dx11.dll', 'renderers\cohavora-render-opengl.dll')
    }
    foreach ($relative in $requiredFiles) {
        $candidate = Join-Path $AppBuildDir $relative
        if (-not (Test-Path -LiteralPath $candidate -PathType Leaf)) {
            throw "Missing packaging input: $relative"
        }
    }
    if ($IncludeHevc) {
        Assert-HevcRuntime -SourceAppDir $AppBuildDir -CopyTargetDir $null
    }

    $appVersion = (Get-Item -LiteralPath $appExe).VersionInfo.ProductVersion
    if (-not $appVersion -or $appVersion -notmatch '^\d+\.\d+\.\d+(\.\d+)?$') {
        throw "Application ProductVersion must be a numeric version, got '$appVersion'."
    }

    [void](New-Item -ItemType Directory -Path $WorkDir -Force)
    Reset-Directory $UninstallerCacheDir
    Reset-Directory $Pass1OutputDir
    Reset-Directory $PayloadUnsignedDir

    $isccArgs = New-CommonIsccArgs `
        -UninstallerCacheDir $UninstallerCacheDir `
        -TargetAppDir $AppBuildDir `
        -TargetOutputDir $Pass1OutputDir `
        -UseIncludeHevc ([bool]$IncludeHevc) `
        -UseExternalRenderers ([bool]$ExternalRenderers) `
        -PackageCompression $Compression `
        -MessagesFile $ChineseMessagesFile

    $pass1 = Invoke-NativeCapture -FilePath $Iscc -Arguments $isccArgs
    if ($pass1.ExitCode -eq 0) {
        throw "ISCC Pass 1 unexpectedly succeeded (exit 0). ExternalSign pre-sign uninstaller generation must fail before signing: $($pass1.Combined)"
    }
    if ($pass1.Combined -notmatch 'Signed uninstaller mode is enabled|Creating new signed uninstaller file') {
        throw "ISCC Pass 1 failed without emitting the expected pre-signed uninstaller prompt (exit=$($pass1.ExitCode)): $($pass1.Combined)"
    }

    $stubs = @(Get-ChildItem -LiteralPath $UninstallerCacheDir -File | Where-Object {
        $_.Name -match '^uninst-.+\.e(32|64)$'
    })
    if ($stubs.Count -ne 1) {
        $found = Format-DirectoryContents $UninstallerCacheDir
        throw "Expected exactly one uninst-*.e32/.e64 stub in '$UninstallerCacheDir', found $($stubs.Count): $found"
    }
    $stub = $stubs[0]
    $stubHashUnsigned = Get-FileSha256Lower $stub.FullName

    # Stage only first-party binaries for SignPath; never include third-party LGPL HEVC DLLs.
    Copy-Item -LiteralPath $appExe -Destination (Join-Path $PayloadUnsignedDir 'Cohavora.exe') -Force
    Copy-Item -LiteralPath $stub.FullName -Destination (Join-Path $PayloadUnsignedDir 'uninstaller.exe') -Force
    if ($ExternalRenderers) {
        $dstRenderers = Join-Path $PayloadUnsignedDir 'renderers'
        [void](New-Item -ItemType Directory -Path $dstRenderers -Force)
        Copy-Item -LiteralPath (Join-Path $AppBuildDir 'renderers\cohavora-render-dx11.dll') -Destination (Join-Path $dstRenderers 'cohavora-render-dx11.dll') -Force
        Copy-Item -LiteralPath (Join-Path $AppBuildDir 'renderers\cohavora-render-opengl.dll') -Destination (Join-Path $dstRenderers 'cohavora-render-opengl.dll') -Force
    }

    $state = [ordered]@{
        schema                        = $StateSchema
        app_version                   = $appVersion
        uninstaller_stub_name         = $stub.Name
        uninstaller_stub_sha256_unsigned = $stubHashUnsigned
        external_renderers            = [bool]$ExternalRenderers
        include_hevc                  = [bool]$IncludeHevc
    }
    Write-Utf8NoBom -PathValue $StatePath -Content ($state | ConvertTo-Json -Depth 4)

    [ordered]@{
        action                = 'PreparePayload'
        app_version           = $appVersion
        payload_unsigned_dir  = $PayloadUnsignedDir
        uninstaller_stub_name = $stub.Name
        uninstaller_stub_sha256_unsigned = $stubHashUnsigned
        external_renderers    = [bool]$ExternalRenderers
        include_hevc          = [bool]$IncludeHevc
        state_file            = $StatePath
    } | ConvertTo-Json
    return
}

if ($Action -eq 'BuildInstaller') {
    Require-NonEmptyParam 'Iscc' $Iscc
    Require-NonEmptyParam 'AppBuildDir' $AppBuildDir
    Require-NonEmptyParam 'SignedPayloadDir' $SignedPayloadDir
    if ($IncludePortableZip) {
        Require-NonEmptyParam 'OutputDir' $OutputDir
    }
    if ($RequirePublicTrust) {
        Require-NonEmptyParam 'SignTool' $SignTool
        $SignTool = (Resolve-Path -LiteralPath $SignTool).Path
    }

    $Iscc = (Resolve-Path -LiteralPath $Iscc).Path
    $AppBuildDir = (Resolve-Path -LiteralPath $AppBuildDir).Path
    if ($IncludePortableZip) {
        $OutputDir = Resolve-FullPath $OutputDir
    }

    $state = Get-ValidatedState $WorkDir
    if ([bool]$state.external_renderers -ne [bool]$ExternalRenderers) {
        throw "ExternalRenderers flag mismatch with state.json (state=$([bool]$state.external_renderers), arg=$([bool]$ExternalRenderers))."
    }
    if ([bool]$state.include_hevc -ne [bool]$IncludeHevc) {
        throw "IncludeHevc flag mismatch with state.json (state=$([bool]$state.include_hevc), arg=$([bool]$IncludeHevc))."
    }

    $payloadRoot = Resolve-ArtifactDirectory -InputDir $SignedPayloadDir -ExtractDir $PayloadExtractedDir
    $signedAppExe = Join-Path $payloadRoot 'Cohavora.exe'
    $signedUninstallerExe = Join-Path $payloadRoot 'uninstaller.exe'
    foreach ($expected in @($signedAppExe, $signedUninstallerExe)) {
        if (-not (Test-Path -LiteralPath $expected -PathType Leaf)) {
            $listing = Format-DirectoryContents $payloadRoot
            throw "Missing signed payload file '$expected'. Contents of '$payloadRoot': $listing"
        }
    }

    $toVerify = @($signedAppExe, $signedUninstallerExe)
    if ($ExternalRenderers) {
        foreach ($rel in @('renderers\cohavora-render-dx11.dll', 'renderers\cohavora-render-opengl.dll')) {
            $dllPath = Join-Path $payloadRoot $rel
            if (-not (Test-Path -LiteralPath $dllPath -PathType Leaf)) {
                $listing = Format-DirectoryContents $payloadRoot
                throw "Missing signed renderer DLL '$dllPath'. Contents of '$payloadRoot': $listing"
            }
            $toVerify += $dllPath
        }
    }

    foreach ($binPath in $toVerify) {
        [void](Assert-AuthenticodeSigned `
            -FilePath $binPath `
            -PublicTrustRequired:$RequirePublicTrust `
            -SignToolPath $SignTool `
            -PublisherCn $ExpectedPublisherName)
    }

    [void](New-Item -ItemType Directory -Path $UninstallerCacheDir -Force)
    $cachedStubPath = Join-Path $UninstallerCacheDir $state.uninstaller_stub_name
    Copy-Item -LiteralPath $signedUninstallerExe -Destination $cachedStubPath -Force
    $stubHashSigned = Get-FileSha256Lower $cachedStubPath
    if ($stubHashSigned -eq [string]$state.uninstaller_stub_sha256_unsigned) {
        throw "Signed uninstaller stub SHA-256 matches the unsigned stub; refusing to package unsigned uninstaller."
    }

    Reset-Directory $SignedAppStageDir
    Copy-Item -LiteralPath $signedAppExe -Destination (Join-Path $SignedAppStageDir 'Cohavora.exe') -Force
    if ($ExternalRenderers) {
        $stageRenderers = Join-Path $SignedAppStageDir 'renderers'
        [void](New-Item -ItemType Directory -Path $stageRenderers -Force)
        Copy-Item -LiteralPath (Join-Path $payloadRoot 'renderers\cohavora-render-dx11.dll') -Destination (Join-Path $stageRenderers 'cohavora-render-dx11.dll') -Force
        Copy-Item -LiteralPath (Join-Path $payloadRoot 'renderers\cohavora-render-opengl.dll') -Destination (Join-Path $stageRenderers 'cohavora-render-opengl.dll') -Force
    }
    if ($IncludeHevc) {
        Assert-HevcRuntime -SourceAppDir $AppBuildDir -CopyTargetDir $SignedAppStageDir
    }

    $portableZip = $null
    if ($IncludePortableZip) {
        [void](New-Item -ItemType Directory -Path $OutputDir -Force)
        $portableZip = Join-Path $OutputDir "Cohavora-$($state.app_version)-Windows-x64.zip"
        if (Test-Path -LiteralPath $portableZip) {
            Remove-Item -LiteralPath $portableZip -Force
        }
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        [System.IO.Compression.ZipFile]::CreateFromDirectory(
            $SignedAppStageDir,
            $portableZip,
            [System.IO.Compression.CompressionLevel]::Optimal,
            $false
        )
    }

    Reset-Directory $InstallerUnsignedDir
    $isccArgs = New-CommonIsccArgs `
        -UninstallerCacheDir $UninstallerCacheDir `
        -TargetAppDir $SignedAppStageDir `
        -TargetOutputDir $InstallerUnsignedDir `
        -UseIncludeHevc ([bool]$IncludeHevc) `
        -UseExternalRenderers ([bool]$ExternalRenderers) `
        -PackageCompression $Compression `
        -MessagesFile $ChineseMessagesFile

    $pass2 = Invoke-NativeCapture -FilePath $Iscc -Arguments $isccArgs
    if ($pass2.ExitCode -ne 0) {
        throw "ISCC Pass 2 failed (exit=$($pass2.ExitCode)): $($pass2.Combined)"
    }
    if ($pass2.Combined -notmatch 'Using existing signed uninstaller file:') {
        throw "ISCC Pass 2 did not report reusing the pre-signed uninstaller file: $($pass2.Combined)"
    }

    $unsignedInstaller = Join-Path $InstallerUnsignedDir "Cohavora-$($state.app_version)-windows-x64-Setup.exe"
    if (-not (Test-Path -LiteralPath $unsignedInstaller -PathType Leaf)) {
        $listing = Format-DirectoryContents $InstallerUnsignedDir
        throw "Expected installer '$unsignedInstaller' was not created. Contents: $listing"
    }

    [ordered]@{
        action                    = 'BuildInstaller'
        app_version               = [string]$state.app_version
        unsigned_installer        = $unsignedInstaller
        portable_zip              = $portableZip
        signed_uninstaller_cache  = $cachedStubPath
        uninstaller_stub_sha256_signed = $stubHashSigned
        public_trust_verified     = [bool]$RequirePublicTrust
    } | ConvertTo-Json
    return
}

if ($Action -eq 'VerifyFinal') {
    Require-NonEmptyParam 'SignedInstallerDir' $SignedInstallerDir
    Require-NonEmptyParam 'FinalOutputDir' $FinalOutputDir
    if ($RequirePublicTrust) {
        Require-NonEmptyParam 'SignTool' $SignTool
        $SignTool = (Resolve-Path -LiteralPath $SignTool).Path
    }

    $FinalOutputDir = Resolve-FullPath $FinalOutputDir
    $state = Get-ValidatedState $WorkDir
    $installerName = "Cohavora-$($state.app_version)-windows-x64-Setup.exe"
    $portableZipName = "Cohavora-$($state.app_version)-Windows-x64.zip"

    $installerRoot = Resolve-ArtifactDirectory -InputDir $SignedInstallerDir -ExtractDir $InstallerExtractedDir
    $signedInstaller = Join-Path $installerRoot $installerName
    if (-not (Test-Path -LiteralPath $signedInstaller -PathType Leaf)) {
        $listing = Format-DirectoryContents $installerRoot
        throw "Missing signed installer '$signedInstaller'. Contents of '$installerRoot': $listing"
    }

    $sig = Assert-AuthenticodeSigned `
        -FilePath $signedInstaller `
        -PublicTrustRequired:$RequirePublicTrust `
        -SignToolPath $SignTool `
        -PublisherCn $ExpectedPublisherName

    [void](New-Item -ItemType Directory -Path $FinalOutputDir -Force)
    $finalInstaller = Join-Path $FinalOutputDir $installerName
    if ([System.IO.Path]::GetFullPath($signedInstaller) -ne [System.IO.Path]::GetFullPath($finalInstaller)) {
        Copy-Item -LiteralPath $signedInstaller -Destination $finalInstaller -Force
    }

    $utf8NoBom = New-Object System.Text.UTF8Encoding($false)
    $checksumFiles = @()
    $installerChecksumPath = Join-Path $FinalOutputDir "$installerName-sha256sums.txt"
    [System.IO.File]::WriteAllText($installerChecksumPath, "$(Get-FileSha256Lower $finalInstaller)  $installerName`n", $utf8NoBom)
    $checksumFiles += $installerChecksumPath
    $finalPortableZip = Join-Path $FinalOutputDir $portableZipName
    $hasPortableZip = Test-Path -LiteralPath $finalPortableZip -PathType Leaf
    if ($hasPortableZip) {
        $zipChecksumPath = Join-Path $FinalOutputDir "$portableZipName-sha256sums.txt"
        [System.IO.File]::WriteAllText($zipChecksumPath, "$(Get-FileSha256Lower $finalPortableZip)  $portableZipName`n", $utf8NoBom)
        $checksumFiles += $zipChecksumPath
    }

    $signerCn = $sig.SignerCertificate.GetNameInfo(
        [System.Security.Cryptography.X509Certificates.X509NameType]::SimpleName,
        $false
    )
    [ordered]@{
        action                   = 'VerifyFinal'
        app_version              = [string]$state.app_version
        installer                = $finalInstaller
        portable_zip             = $(if ($hasPortableZip) { $finalPortableZip } else { $null })
        checksums                = $installerChecksumPath
        checksum_files           = $checksumFiles
        signer_cn                = $signerCn
        certificate_thumbprint   = [string]$sig.SignerCertificate.Thumbprint
        windows_signature_status = [string]$sig.Status
        public_trust_verified    = [bool]$RequirePublicTrust
    } | ConvertTo-Json
    return
}
