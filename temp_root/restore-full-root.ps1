<#
  restore-full-root.ps1 — vivo X23（PD1809，序列号 REDACTED_SERIAL）重启后一键恢复完整 root

  用法（在 PowerShell 7 中）：
      cd <YOUR_TOOLKIT_DIR>
      .\restore-full-root.ps1

  流程：检查设备 → 唤醒并滑屏解锁（假定无锁屏密码）→ check-root →
        必要时 -TryRecover → 必要时 redeploy（走系统 UI 安装器，约 60–90 秒）→
        再次 check-root → su 域验证（id / getenforce）。

  退出码：0=完整 root 已恢复；1=恢复失败；2=设备不在线；3=屏幕仍锁着需人工解锁。
  注意：屏幕若有密码，请先手动解锁后再运行本脚本。
#>
param([string]$Serial = '')
# Contributor: minimax m4 (temporary root toolkit); repo maintainer: sunlitcity

$ErrorActionPreference = 'Continue'
$root = $PSScriptRoot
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


function Sh([string]$c) { & $adb -s $Serial shell $c 2>&1 | Out-String }

Write-Host '=== 1) 检查设备 ===' -ForegroundColor Cyan
$devs = (& $adb devices 2>&1) -join "`n"
if ($devs -notmatch [regex]::Escape($Serial)) {
    Write-Host "设备 $Serial 不在线。请确认：USB 已连接、手机已开机进入 Android、USB 调试已开启。" -ForegroundColor Red
    exit 2
}
Write-Host '    设备在线' -ForegroundColor Green

Write-Host '=== 2) 唤醒并解锁屏幕 ===' -ForegroundColor Cyan
$unlocked = $false
for ($i = 1; $i -le 3; $i++) {
    & $adb -s $Serial shell 'input keyevent KEYCODE_WAKEUP; sleep 1; input swipe 540 1900 540 500 200; sleep 2' 2>&1 | Out-Null
    $w = Sh "dumpsys window 2>/dev/null | grep -E 'mDreamingLockscreen|mCurrentFocus' | head -3"
    if ($w -notmatch 'mDreamingLockscreen=true') { $unlocked = $true; break }
    Start-Sleep -Seconds 2
}
if (-not $unlocked) {
    Write-Host '    仍处于锁屏。请手动解锁手机屏幕后重新运行本脚本。' -ForegroundColor Red
    exit 3
}
$focus = (Sh "dumpsys window 2>/dev/null | grep -E 'mCurrentFocus' | head -1").Trim()
Write-Host "    屏幕已解锁: $focus" -ForegroundColor Green

$pwsh = Join-Path $PSHOME 'pwsh.exe'
if (-not (Test-Path $pwsh)) { $pwsh = 'powershell.exe' }

function Invoke-Step {
    param([string]$Name, [string[]]$ScriptArgs = @())
    $path = Join-Path $root $Name
    $out = & $pwsh -NoProfile -ExecutionPolicy Bypass -File $path @ScriptArgs 2>&1 | Out-String
    if ($out.Trim().Length -gt 0) { Write-Host $out.TrimEnd() }
    return $LASTEXITCODE
}

$done = $false
$code = 1

Write-Host '=== 3) 自检 root 通道与 su 域 ===' -ForegroundColor Cyan
$code = Invoke-Step -Name 'check-root.ps1'
if ($code -eq 0) { $done = $true }

if (-not $done -and $code -eq 1) {
    Write-Host '    root 通道在线但 su 域暂不可用，等待后重试...' -ForegroundColor Yellow
    for ($i = 1; $i -le 3; $i++) {
        Start-Sleep -Seconds 12
        $code = Invoke-Step -Name 'check-root.ps1'
        if ($code -eq 0) { $done = $true; break }
    }
}

if (-not $done) {
    Write-Host '=== 4) 尝试用 CatcherService 恢复 ===' -ForegroundColor Cyan
    $code = Invoke-Step -Name 'check-root.ps1' -ScriptArgs @('-TryRecover')
    if ($code -eq 0) { $done = $true }
}

if (-not $done) {
    Write-Host '=== 5) 重新部署 root 通道（UI 安装器，约 60–90 秒）===' -ForegroundColor Cyan
    # 安装器需要屏幕处于解锁状态，重新滑一次
    & $adb -s $Serial shell 'input keyevent KEYCODE_WAKEUP; sleep 1; input swipe 540 1900 540 500 200; sleep 1' 2>&1 | Out-Null
    $code = Invoke-Step -Name 'redeploy.ps1'
    Start-Sleep -Seconds 3
    Write-Host '=== 5b) 重新自检 ===' -ForegroundColor Cyan
    $code = Invoke-Step -Name 'check-root.ps1'
    if ($code -eq 0) { $done = $true }
}

if (-not $done) {
    Write-Host '[FAIL] 完整 root 恢复失败。' -ForegroundColor Red
    Write-Host '请按 README.md 的“排错”一节检查：屏幕是否解锁、安装器是否停在确认页、USB 是否稳定；不要反复重启，不要刷机。'
    exit 1
}

Write-Host '=== 6) 验证完整 root（su 域）===' -ForegroundColor Cyan
$suOut = & $pwsh -NoProfile -ExecutionPolicy Bypass -File (Join-Path $root 'su.ps1') 'id; getenforce' 2>&1 | Out-String
Write-Host $suOut.TrimEnd()
if (($suOut -match 'u:r:su:s0') -and ($suOut -match 'Enforcing')) {
    Write-Host '[OK] 完整 root 已恢复（su 域可用，SELinux=Enforcing）' -ForegroundColor Green
    exit 0
} else {
    Write-Host '[FAIL] su 域验证未通过：上面输出里没有 u:r:su:s0 / Enforcing。' -ForegroundColor Red
    exit 1
}