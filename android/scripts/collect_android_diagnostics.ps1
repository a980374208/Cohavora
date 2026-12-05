# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

[CmdletBinding()]
param(
    [string]$Serial = "",
    [string]$PackageName = "com.cohavora.android",
    [string]$OutputDir = "",
    [int]$LogcatLines = 2000
)

$ErrorActionPreference = "Stop"

function Invoke-Adb {
    param([string[]]$AdbArgs)
    $fullArgs = @()
    if (-not [string]::IsNullOrWhiteSpace($Serial)) {
        $fullArgs += @("-s", $Serial)
    }
    $fullArgs += $AdbArgs
    $out = & adb @fullArgs 2>&1
    return [pscustomobject]@{
        ExitCode = $LASTEXITCODE
        Output   = ($out -join "`n")
    }
}

function Protect-RedactedText {
    param([string]$Text)
    if ([string]::IsNullOrEmpty($Text)) { return "" }
    $s = $Text
    $s = [regex]::Replace($s, '(?im)^[^\r\n]*(?:\ba=(?:candidate|ice-pwd|ice-ufrag|fingerprint|rtpmap|ssrc):|\bcandidate:\s*\S+\s+\d+\s+|"(?:sdp|candidate)"\s*:|\bv=0\b|\bo=\S+\s+\d+\s+\d+\s+IN\b|\bc=IN\s+IP[46]\b|\bm=(?:audio|video|application)\s+\d+)[^\r\n]*', '<signaling-redacted>')
    $s = [regex]::Replace($s, '(?im)^[ \t]*[a-z]=[^\r\n]*', '<signaling-redacted>')
    $s = [regex]::Replace($s, '(?i)("(?:password|token|accessToken|access_token|refreshToken|refresh_token|roomToken|secret|clientSecret|apiKey|sharedKey|meetingKey|passcode)"\s*:\s*")(?:\\.|[^"\\])*(")', '$1***$2')
    $s = [regex]::Replace($s, '(?i)(Bearer\s+)[A-Za-z0-9._\-+=/]+', '$1***')
    $s = [regex]::Replace($s, '(?im)((?:Authorization|Cookie|Set-Cookie)\s*:\s*)[^\r\n]+', '$1<redacted>')
    $s = [regex]::Replace($s, '\beyJ[A-Za-z0-9_-]{4,}\.eyJ[A-Za-z0-9_-]{4,}\.[A-Za-z0-9_-]{4,}\b', '<jwt-redacted>')
    $s = [regex]::Replace($s, '((?:https?|wss?)://[^\s"''<>?#]+)([?#](?!<redacted>)[^\s"''<>]+)', '$1?<redacted>')
    $s = [regex]::Replace($s, '(?i)(\b(?:access_token|refresh_token|token|password|credential|secret|api_key|meetingKey|sharedKey)\s*=\s*)(?:"(?:\\.|[^"\\])*"|''[^'']*''|[^\s,;&<>{}]+)', '$1***')
    return $s
}

function Protect-ReportValue {
    param($Value)
    if ($Value -is [string]) { return (Protect-RedactedText $Value) }
    if ($Value -is [array]) { return ,@($Value | ForEach-Object { Protect-ReportValue $_ }) }
    if ($Value -is [pscustomobject]) {
        $safe = [ordered]@{}
        foreach ($property in $Value.PSObject.Properties) {
            $safe[$property.Name] = if ($property.Name -match '^(sdp|candidate|password|token|access_?token|refresh_?token|roomToken|secret|clientSecret|apiKey|sharedKey|meetingKey|passcode)$') {
                '<redacted>'
            } else {
                Protect-ReportValue $property.Value
            }
        }
        return $safe
    }
    return $Value
}

$adbCmd = Get-Command adb -ErrorAction SilentlyContinue
if (-not $adbCmd) {
    Write-Error "adb 未找到，请将 Android platform-tools 加入 PATH 后重试。"
    exit 1
}

$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
if ([string]::IsNullOrWhiteSpace($OutputDir)) {
    $OutputDir = Join-Path (Join-Path "out" "android-diagnostics") $stamp
}
New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null

$devModel = (Invoke-Adb @("shell", "getprop", "ro.product.model")).Output.Trim()
$androidRel = (Invoke-Adb @("shell", "getprop", "ro.build.version.release")).Output.Trim()
$cpuAbi = (Invoke-Adb @("shell", "getprop", "ro.product.cpu.abi")).Output.Trim()

$logcatRes = Invoke-Adb @("logcat", "-d", "-t", "$LogcatLines", "-s", "CohavoraE2E:*", "AndroidRuntime:E", "*:S")
$redactedLog = Protect-RedactedText $logcatRes.Output
Set-Content -Path (Join-Path $OutputDir "logcat_redacted.txt") -Value $redactedLog -Encoding UTF8

$audioDump = Invoke-Adb @("shell", "dumpsys", "media.audio_flinger")
Set-Content -Path (Join-Path $OutputDir "audio_flinger.txt") -Value (Protect-RedactedText $audioDump.Output) -Encoding UTF8

$displayDump = Invoke-Adb @("shell", "dumpsys", "display")
$displayLines = ($displayDump.Output -split "`n") | Select-Object -First 120
Set-Content -Path (Join-Path $OutputDir "display_head.txt") -Value (Protect-RedactedText ($displayLines -join "`n")) -Encoding UTF8

$latestAppDiagFile = (Invoke-Adb @("shell", "run-as", $PackageName, "ls", "-t", "cache/diagnostics")).Output -split "`r?`n" |
    Where-Object { $_ -match '^cohavora-diag-.*\.json$' } |
    Select-Object -First 1

$pulledDiagPath = $null
if (-not [string]::IsNullOrWhiteSpace($latestAppDiagFile)) {
    $cleanName = $latestAppDiagFile.Trim()
    $appDiag = Invoke-Adb @("shell", "run-as", $PackageName, "cat", "cache/diagnostics/$cleanName")
    if ($appDiag.ExitCode -eq 0 -and -not [string]::IsNullOrWhiteSpace($appDiag.Output)) {
        try {
            $report = ConvertFrom-Json -InputObject $appDiag.Output -ErrorAction Stop
            if ($report -is [pscustomobject]) {
                $safeJson = ConvertTo-Json -InputObject (Protect-ReportValue $report) -Depth 32
                $targetPath = Join-Path $OutputDir $cleanName
                Set-Content -LiteralPath $targetPath -Value $safeJson -Encoding UTF8
                $pulledDiagPath = $targetPath
            }
        } catch {
            Write-Warning "The app report could not be collected as structured JSON."
        }
    }
}

$summary = [ordered]@{
    collectedAt      = (Get-Date).ToString("o")
    serial           = $Serial
    packageName      = $PackageName
    deviceModel      = $devModel
    androidRelease   = $androidRel
    cpuAbi           = $cpuAbi
    redactedLogLines = ($redactedLog -split "`r?`n").Count
    appReportAccess  = if ($pulledDiagPath) { "debug-run-as" } else { "unavailable-run-as" }
    pulledAppReport  = if ($pulledDiagPath) { Split-Path -Leaf $pulledDiagPath } else { $null }
}

$summaryJson = $summary | ConvertTo-Json -Depth 4
Set-Content -Path (Join-Path $OutputDir "summary.json") -Value $summaryJson -Encoding UTF8
Write-Output "Android 脱敏诊断采集完成: $OutputDir"
