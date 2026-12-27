<#
  root.ps1 — vivo PD1809 / V1809A root 通道
  ------------------------------------------------------------
  原理:
    adb shell  →  toybox nc 127.0.0.1:31337  →  vivo_em_svr 的 system()
    vivo_em_svr 是 vendor.factory.hardware.vivoem@1.0-service（root 进程）
    命令用 base64 传输，因此管道、重定向、分号、引号都可以直接写，
    不需要纠结嵌套转义。

  结果:
    uid=0(root) gid=1000(system) groups=1000(system),1005(audio),2001(cache)
    context=u:r:vivo_em_svr:s0

  用法:
    .\root.ps1 "id"
    .\root.ps1 "ls -l /persist"
    .\root.ps1 "getprop sys.usb.config" 15     # 第二个参数是等待秒数，默认 10

  注意:
    * 这是 SELinux 受限 root：uid 0 是真的，但没有 capability 规则、无域转换。
    * 写不了 /dev/block/sde19（devinfo），解 BL 还需要内核层一步。
    * root 是会话级的，设备一重启就没了 → 用 .\redeploy.ps1 重建。
#>
param(
    [Parameter(Position = 0)][string]$Cmd,
    [Parameter(Position = 1)][int]$Wait = 10,
    [string]$Serial = ''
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


if (-not $Cmd) {
    Write-Host '用法: .\root.ps1 "命令" [等待秒数]' -ForegroundColor Cyan
    Write-Host '示例: .\root.ps1 "id"' -ForegroundColor Gray
    Write-Host '      .\root.ps1 "ls -l /persist" 15' -ForegroundColor Gray
    exit 1
}

$b64 = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($Cmd))
$remote = "( echo '$b64' | base64 -d; sleep 2 ) | toybox nc -w $Wait 127.0.0.1 31337"
$out = & $adb -s $Serial shell $remote 2>&1
$text = ($out | Out-String)

if ($text -match 'Connection refused|Address already in use') {
    Write-Host '[root 通道无响应] 设备可能重启过。先运行 .\check-root.ps1；确实不在线时按 FULL-ROOT-GUIDE.md 处理（可先试 .\check-root.ps1 -TryRecover）。' -ForegroundColor Red
    exit 2
}

$out
