param(
  [switch]$TryRecover,
  [string]$Serial = ""
)
$ErrorActionPreference = "Continue"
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

function RunSh([string]$c) { return (& $adb -s $Serial shell $c 2>&1 | Out-String) }
function SendRoot([string]$script, [int]$wait = 2) {
  $b64 = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($script + "`n"))
  $remote = "echo $b64 | base64 -d > /data/local/tmp/.rc_probe; ( cat /data/local/tmp/.rc_probe; sleep $wait ) | toybox nc -w $wait 127.0.0.1 31337"
  return RunSh $remote
}
$devs = ((& $adb devices 2>&1) -join "`n")
if ($devs -notmatch $Serial) { Write-Host "设备 $Serial 不在线" -ForegroundColor Red; exit 2 }
Write-Host "=== vivo X23 root 自检 $(Get-Date -Format "yyyy-MM-dd HH:mm:ss") ===" -ForegroundColor Cyan
Write-Host ("[1] 属性/服务: " + ((RunSh "getprop persist.sys.is_root; getprop sys.emsvr.opt; getprop init.svc.vivo_em_socket; getprop init.svc.vivo_em_root; getprop sys.emsvr.root") -replace "`r?`n", " | ").Trim())
Write-Host ("[2] contentcatcher: " + (RunSh "pm path com.vivo.contentcatcher").Trim())
Write-Host "[3] root 通道探测..."
$root = SendRoot "id; cat /proc/self/attr/current" 2
$rootOk = ($root -match "uid=0\(root\)") -and ($root -match "u:r:vivo_em_svr:s0")
if (-not $rootOk -and $TryRecover) {
  Write-Host "    root 通道不在线，尝试恢复：am startservice CatcherService ..." -ForegroundColor Yellow
  RunSh "am startservice -n com.vivo.contentcatcher/.components.CatcherService" | Out-Null
  Start-Sleep -Seconds 8
  $root = SendRoot "id; cat /proc/self/attr/current" 2
  $rootOk = ($root -match "uid=0\(root\)") -and ($root -match "u:r:vivo_em_svr:s0")
}
if ($rootOk) { Write-Host "    root 通道: 在线（uid=0, u:r:vivo_em_svr:s0）" -ForegroundColor Green } else { Write-Host "    root 通道: 不在线" -ForegroundColor Red }
$suOk = $false
if ($rootOk) {
  Write-Host "[4] su 域探测..."
  $su = SendRoot 'sh -c "echo u:r:su:s0 > /proc/self/attr/current; id; getenforce; cat /proc/self/attr/current"' 2
  $suOk = ($su -match "uid=0\(root\)") -and ($su -match "u:r:su:s0")
  if (-not $suOk) {
    $su2 = SendRoot 'runcon u:r:su:s0 /system/bin/sh -c "id; getenforce; cat /proc/self/attr/current"' 2
    if (($su2 -match "uid=0\(root\)") -and ($su2 -match "u:r:su:s0")) { $suOk = $true; $su = $su2 }
  }
  $suOk = ($su -match "uid=0\(root\)") -and ($su -match "u:r:su:s0")
  if ($suOk) { Write-Host ("    su 域: OK | " + (($su -replace "`r?`n", " ; ").Trim())) -ForegroundColor Green }
  else { Write-Host "    su 域: 暂不可用（直接 setcon 与 runcon 均失败）" -ForegroundColor Yellow; Write-Host $su.Trim() }
}
RunSh "rm -f /data/local/tmp/.rc_probe" | Out-Null
if ($suOk) {
  Write-Host "结论: 完整 root 可用（su 域）。常用: .\su.ps1 后接命令，例如 .\su.ps1 id；permissive 用 .\su.ps1 -Permissive getenforce" -ForegroundColor Green
  exit 0
} elseif ($rootOk) {
  Write-Host "结论: root 通道在线（uid=0 vivo_em_svr），但 su 域暂不可用。稍等 10-30 秒重跑本脚本；仍不行可尝试重启或看 FULL-ROOT-GUIDE.md。" -ForegroundColor Yellow
  exit 1
} else {
  Write-Host "结论: root 通道不在线。" -ForegroundColor Red
  Write-Host "  1) 先运行 .\check-root.ps1 -TryRecover 再试"
  Write-Host "  2) 仍失败：解锁屏幕运行 .\redeploy.ps1（走 UI 安装流程）"
  Write-Host "  3) 详见 FULL-ROOT-GUIDE.md"
  exit 2
}