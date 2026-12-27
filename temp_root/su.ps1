param(
  [Parameter(Position=0, ValueFromRemainingArguments=$true)][string[]]$Command,
  [switch]$Permissive,
  [string]$Serial = ""
)
$ErrorActionPreference = "Stop"
$adb = $null
if (Test-Path (Join-Path $PSScriptRoot "tools\platform-tools\adb.exe")) { $adb = Join-Path $PSScriptRoot "tools\platform-tools\adb.exe" }
elseif (Get-Command adb -ErrorAction SilentlyContinue) { $adb = (Get-Command adb).Source }
elseif ($env:LOCALAPPDATA -and (Test-Path "$env:LOCALAPPDATA\Android\Sdk\platform-tools\adb.exe")) { $adb = "$env:LOCALAPPDATA\Android\Sdk\platform-tools\adb.exe" }
if (-not $adb) { Write-Host "adb not found. Install Google platform-tools and add adb to PATH (or put platform-tools under temp_root/tools/platform-tools/)." -ForegroundColor Red; exit 1 }
if (-not $Serial -or $Serial -eq "auto") {
    $online = @()
    foreach ($ln in ((& $adb devices 2>&1) -join "`n") -split "`n") {
        if ($ln -match '^([A-Za-z0-9_.:\-]+)\s+device\s*$') { $online += $Matches[1] }
    }
    if ($online.Count -eq 1) { $Serial = $online[0] }
    else { Write-Host "Cannot auto-select single device (found: $($online -join ', ')). Specify -Serial <SERIAL>." -ForegroundColor Red; exit 2 }
}

$dev = $Serial
if (-not $Command -or $Command.Count -eq 0) { Write-Host "usage: .\su.ps1 [-Permissive] <command>"; exit 2 }
$LF = [string][char]10
$cmdText = ($Command -join " ")
if ($Permissive) { $script = "setenforce 0" + $LF + $cmdText + $LF + "setenforce 1" + $LF } else { $script = $cmdText + $LF }
$b64 = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($script))
$line = 'echo ' + $b64 + ' | base64 -d | sh -c "echo u:r:su:s0 > /proc/self/attr/current; exec /system/bin/sh"'
$outer = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($line))
$remote = "( echo '$outer' | base64 -d ) | toybox nc -w 20 127.0.0.1 31337"
& $adb -s $dev shell $remote 2>&1 | ForEach-Object { $_ -replace "\r$", "" }
