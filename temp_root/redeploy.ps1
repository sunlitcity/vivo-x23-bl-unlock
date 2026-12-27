<#
  redeploy.ps1 — 重启后重建 root 通道
  ------------------------------------------------------------
  重启会做两件事：1) 杀掉 vivo_em_svr 派生的监听进程；2) PM 签名校验删掉被改过的
  com.vivo.contentcatcher 更新副本。所以要重建，必须先把合法的原版 APK 作为「更新」
  装回去（生成 /data/app/.../base.apk），再用 argvhold + bcall4 覆盖它，
  最后 force-stop + startservice 触发 payload。

  pm install 会被拒（Failure [-200]），只能走 UI 安装器，所以脚本会截图、
  自动点「继续安装」。屏幕必须是解锁状态。

  用法:
    .\redeploy.ps1
    .\redeploy.ps1 -TapX 540 -TapY 2160
#>
param(
    [string]$Serial = '',
    [int]$TapX = 540,
    [int]$TapY = 2160
)

$ErrorActionPreference = 'Continue'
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


function Sh { param([string]$c) & $adb -s $Serial shell $c 2>&1 }

Write-Host '[1/5] 检查设备' -ForegroundColor Cyan
$devs = (& $adb devices 2>&1) -join "`n"
if ($devs -notmatch $Serial) { Write-Host "设备 $Serial 不在线" -ForegroundColor Red; exit 1 }

Write-Host '[2/5] 探测 root 通道' -ForegroundColor Cyan
$probe = Sh "(echo 'id'; sleep 2) | toybox nc -w 5 127.0.0.1 31337"
if (($probe -join "`n") -match 'uid=0') {
    Write-Host '    已在线，无需重建' -ForegroundColor Green
    $probe
    exit 0
}

Write-Host '[3/5] 推送 payload 到 /data/local/tmp' -ForegroundColor Cyan
foreach ($f in @('orig_base.apk', 'base_patched2.apk', 'deploy_root.sh', 'argvhold', 'bcall4', 'tiny.bin')) {
    $src = Join-Path $PSScriptRoot "payload\$f"
    if (-not (Test-Path $src)) { Write-Host "    缺少 payload\$f" -ForegroundColor Red; exit 1 }
    & $adb -s $Serial push $src "/data/local/tmp/$f" 2>&1 | Out-Null
    Write-Host "    $f"
}
Sh 'chmod 755 /data/local/tmp/argvhold /data/local/tmp/bcall4; chmod 644 /data/local/tmp/orig_base.apk /data/local/tmp/base_patched2.apk /data/local/tmp/deploy_root.sh /data/local/tmp/tiny.bin' | Out-Null

Write-Host '[4/5] 确保 /data/app 更新副本存在' -ForegroundColor Cyan
$p = (Sh 'pm path com.vivo.contentcatcher') -join "`n"
Write-Host "    当前: $p"
if ($p -notmatch '/data/app/') {
    Write-Host '    需要装回原版更新（走 UI 安装器）' -ForegroundColor Yellow
    Sh 'cp /data/local/tmp/orig_base.apk /sdcard/cc_update.apk; chmod 666 /sdcard/cc_update.apk' | Out-Null
    Sh 'input keyevent KEYCODE_WAKEUP; input swipe 540 1900 540 500 250' | Out-Null
    Start-Sleep -Seconds 1
    Sh 'am start -a android.intent.action.VIEW -d "file:///sdcard/cc_update.apk" -t application/vnd.android.package-archive' | Out-Null
    Start-Sleep -Seconds 4
    Sh "input tap $TapX $TapY" | Out-Null
    Start-Sleep -Seconds 8
    $p = (Sh 'pm path com.vivo.contentcatcher') -join "`n"
    Write-Host "    安装后: $p"
    if ($p -notmatch '/data/app/') {
        Write-Host '    安装失败。请手动点「继续安装」，或调整 -TapX/-TapY。' -ForegroundColor Red
        exit 1
    }
}

Write-Host '[5/5] 覆盖 base.apk 并触发 payload（约 40 秒）' -ForegroundColor Cyan
Sh 'sh /data/local/tmp/deploy_root.sh'

Write-Host ''
Write-Host '=== 复检 ===' -ForegroundColor Cyan
$final = Sh "(echo 'id'; sleep 2) | toybox nc -w 8 127.0.0.1 31337"
$final
if (($final -join "`n") -match 'uid=0') {
    Write-Host 'root 通道已恢复' -ForegroundColor Green
} else {
    Write-Host '仍未恢复，检查屏幕是否解锁、安装器是否停在确认页' -ForegroundColor Red
}
