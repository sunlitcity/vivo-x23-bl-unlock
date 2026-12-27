> **Contributor**: `minimax m4` (temporary root toolkit) · **Repo**: https://github.com/sunlitcity/vivo-x23-bl-unlock
>
> Note: Install Google `platform-tools` and make sure `adb` is in your PATH (or place `platform-tools` under `temp_root/tools/platform-tools/`).

# vivo X23 重启后恢复完整 Root —— 操作手册（README）

> 更新时间：2026-12-16 01:55（CST）
> 适用设备：vivo X23 / V1809A / PD1809，序列号 `REDACTED_SERIAL`。
> 给 AI 的说明：先读完本文件，然后执行 `restore-full-root.ps1`。不需要任何额外背景知识；如脚本失败，按第 3 节手动步骤和第 7 节排错处理。

---

## 0. 目标与成功标准

手机重启后，把**会话级完整 root**（`u:r:su:s0` 域）恢复出来。成功标准：

1. `.\check-root.ps1` 退出码为 **0**，输出中有 `su 域: OK | uid=0(root) ... context=u:r:su:s0 ; Enforcing`；
2. `.\su.ps1 "id; getenforce"` 输出包含 `context=u:r:su:s0` 和 `Enforcing`。

注意：这不是持久 root；**每次重启后都要重新执行本流程**。Bootloader 仍是锁定状态，本流程不刷机、不写系统分区、不清数据。

---

## 1. 前提条件

- Windows 电脑，PowerShell（推荐 PowerShell 7：`pwsh`；若只有 Windows PowerShell 也可以，脚本会自动回退）。
- 手机已开机进入 Android 系统，USB 连接电脑；USB 调试已开启（设备已授权，`adb devices` 能看到 `REDACTED_SERIAL`）。
- 手机**没有锁屏密码**；脚本会自动唤醒并上滑解锁。如果手机设置了密码/图案，请先人工解锁屏幕再运行脚本。
- 如果手机当前停在 fastboot 界面：在目录里运行
  ` .\tools\platform-tools\fastboot.exe -s REDACTED_SERIAL reboot `，等待 30–60 秒回到 Android，再继续。

---

## 2. 最简单：一键脚本（推荐）

```powershell
cd <YOUR_TOOLKIT_DIR>
.\restore-full-root.ps1
```

脚本流程：检查设备 → 唤醒并滑屏解锁 → `check-root.ps1` → 必要时 `check-root.ps1 -TryRecover` → 必要时 `redeploy.ps1`（走系统 UI 安装器，约 60–90 秒）→ 再次 `check-root.ps1` → 用 `su.ps1` 验证。

> 本目录的一键脚本已于 2026-12-16 01:52–01:55 实测：在 root 在线状态、以及重启后（`contentcatcher` 包不存在、root 通道离线）两种情况下均执行成功，退出码 0。

退出码含义：

| 退出码 | 含义 |
|---|---|
| 0 | 成功；输出末尾为 `[OK] 完整 root 已恢复（su 域可用，SELinux=Enforcing）` |
| 1 | 恢复失败；看第 7 节排错 |
| 2 | 设备不在线（USB/调试/未开机） |
| 3 | 屏幕仍锁着，需要人工解锁后重跑 |

---

## 3. 手动步骤（一键脚本失败时）

在本目录（`<YOUR_TOOLKIT_DIR>`）打开 PowerShell：

### 3.1 运行自检
```powershell
.\check-root.ps1
```
- 退出码 **0**：已成功，跳到 3.5 验证。
- 退出码 **2**（`root 通道: 不在线`）：继续 3.2。
- 退出码 **1**（root 通道在、su 域暂不可用）：等 10–30 秒重跑 `check-root.ps1`；通常会自动恢复。若一直 1，也可以直接做 3.3。

### 3.2 尝试拉起 CatcherService
```powershell
.\check-root.ps1 -TryRecover
```
- 退出码 **0**：成功，跳到 3.5。
- 仍然 **2**：正常（重启后 `com.vivo.contentcatcher` 包通常不在，这一步会失败）；继续 3.3。

### 3.3 重建 root 通道（关键）
```powershell
.\redeploy.ps1
```
- 需要屏幕处于**解锁状态**（脚本会自己滑屏一次）。
- 脚本会：推送 payload → 复制 `orig_base.apk` 到 `/sdcard/cc_update.apk` → 拉起系统 UI 安装器并自动点「继续安装」→ 覆盖 `/data/app/.../base.apk` 为 `base_patched2.apk` → 触发 `CatcherService` → payload 拉起 `127.0.0.1:31337`。
- 成功标志：输出末尾出现 **`root 通道已恢复`**（以及 payload 日志中的 `CCPAYLOAD: PROOF_OK`）。
- 需要等待约 **60–90 秒**。
- 如果安装失败：确认屏幕已解锁、安装器没有停在确认页；必要时手动点「继续安装」，或运行 `.\redeploy.ps1 -TapX 540 -TapY 2160` 调整点击坐标。

### 3.4 再次自检
```powershell
.\check-root.ps1
```
期望：退出码 **0**，输出 `root 通道: 在线（uid=0, u:r:vivo_em_svr:s0）`、`su 域: OK | ... context=u:r:su:s0 ; Enforcing ; u:r:su:s0`。

### 3.5 验证完整 root
```powershell
.\su.ps1 "id; getenforce"
```
期望输出：
```
uid=0(root) gid=1000(system) groups=1000(system),1005(audio),2001(cache) context=u:r:su:s0
Enforcing
```

其他常用命令：
```powershell
.\su.ps1 "ls /data/data | head"
.\su.ps1 "head -3 /proc/kallsyms"
.\su.ps1 -Permissive "getenforce; id; cat /proc/self/attr/current"   # 临时 Permissive，结束后自动恢复 Enforcing
.\root.ps1 "id"                                                     # 仅 vivo_em_svr 域（root 通道），一般不需要
```

---

## 4. 预期输出样例（2026-12-16 01:47–01:50 实测）

重启后：
```
pm path com.vivo.contentcatcher  → （空）
toybox nc -w 3 127.0.0.1 31337    → nc: connect: Connection refused
.\check-root.ps1                  → [2] contentcatcher:（空）；root 通道: 不在线；EXIT=2
.\check-root.ps1 -TryRecover      → 仍不在线；EXIT=2
.\redeploy.ps1                    → 安装原版 → 覆盖 base.apk → 触发 → “root 通道已恢复”
.\check-root.ps1                  → [2] contentcatcher: package:/data/app/.../base.apk；
                                     root 通道: 在线（uid=0, u:r:vivo_em_svr:s0）；
                                     su 域: OK | ... context=u:r:su:s0 ; Enforcing；EXIT=0
.\su.ps1 "id; getenforce"         → uid=0(root) ... context=u:r:su:s0 / Enforcing
```

---

## 5. 原理：那个“安装的软件”是什么

- 安装的是 vivo 系统自带应用 **`com.vivo.contentcatcher`**（ContentCatcher，内容捕获/智慧识屏组件，版本 8.4.3.0，系统签名，`android.uid.system`）。
- 重启后系统会清掉被改过的更新副本（通常整个包不在），所以 `redeploy.ps1` 必须先用**系统 UI 安装器**把原版 APK 装回去（`pm install` 会被拒 `Failure [-200]`），生成 `/data/app/com.vivo.contentcatcher-.../base.apk`。
- 然后用 `argvhold` + `bcall4` 把该 `base.apk` 覆盖为 payload 版 `payload\base_patched2.apk`。
- 触发 `com.vivo.contentcatcher/.components.CatcherService` 后，payload 通过 `vivo_em_svr` 的 `executeCmd` 以 root 执行：`setsid toybox nc -p 31337 -s 127.0.0.1 -L /system/bin/sh`，得到 `uid=0`、`u:r:vivo_em_svr:s0` 的 root 通道。
- 再用**直接 setcon** 进入完整 root：`sh -c "echo u:r:su:s0 > /proc/self/attr/current; exec /system/bin/sh"`（`runcon` 在开机初期可能失败，直接 setcon 更可靠）。
- 不是 Magisk/KingRoot；没有解锁 bootloader；没有改 boot/system/vendor；重启后再次失效。

---

## 6. 禁止事项（务必遵守）

- **不要**运行 `fastboot flash` / `fastboot erase` / `fastboot oem unlock` / `fastboot oem reboot-edl` / `adb reboot edl`。
- **不要**写 `devinfo` 分区，不要清数据/恢复出厂设置，不要改 `/system`、`/vendor`、`/boot`。
- **不要**运行本目录以外的脚本，不要套用旧的 `_旧文档参考\README.md` 或旧 `FULL-ROOT-GUIDE.md` 里“重启自动恢复”的说法（已被实测否定）。
- **不要**因为一次 `runcon` 失败就认定 root 没了：以 `check-root.ps1` 为准。
- 脚本失败时不要反复重启手机；先按第 7 节排查。

---

## 7. 排错

| 现象 | 处理 |
|---|---|
| `adb devices` 看不到 `REDACTED_SERIAL` | 检查 USB 线/口、手机是否开机、USB 调试是否开启、是否授权了电脑；若手机在 fastboot：`tools\platform-tools\fastboot.exe -s REDACTED_SERIAL reboot` 等 30–60 秒再试 |
| `check-root.ps1` EXIT=2，`[2] contentcatcher` 为空 | 这是重启后的正常现象；`-TryRecover` 通常无效，直接运行 `redeploy.ps1`（先解锁屏幕） |
| `redeploy.ps1` 安装失败 | 确认屏幕解锁；看安装器是否停在确认页（可手动点“继续安装”）；重跑 `redeploy.ps1`；仍失败可试 `-TapX/-TapY`（默认 540/2160） |
| `check-root.ps1` EXIT=1（root 通道在、su 域暂不可用） | 等 10–30 秒再跑；新版脚本用直接 setcon，通常自动恢复 |
| `su.ps1` 无输出 / `Connection refused` | 先 `check-root.ps1` 看通道；不在线就 `redeploy.ps1` |
| 屏幕有密码/图案 | 脚本无法自动解锁；请人工解锁后重跑 `restore-full-root.ps1`，或直接跑 `check-root.ps1` |
| 一键脚本退出码 3 | 屏幕未解锁：人工解锁后重跑 |

---

## 8. 目录文件说明

```
重启恢复完整root权限\
  README.md                    ← 本文件（先读这个）
  restore-full-root.ps1        ← 一键恢复脚本
  check-root.ps1               ← 自检（root 通道 + su 域）
  su.ps1                       ← 在 su 域执行命令
  redeploy.ps1                 ← 重启后重建 root 通道（含 UI 安装原版 APK）
  root.ps1                     ← 仅 root 通道（vivo_em_svr 域）执行命令
  su-device.sh                 ← 设备端 /data/local/tmp/su 的源码（备用）
  FULL-ROOT-GUIDE-v2.md        ← 详细记录与实测（2026-12-16）
  payload\                     ← 重建所需全部设备侧文件
    orig_base.apk              ← vivo 原版 ContentCatcher APK（UI 安装器安装用）
    base_patched2.apk          ← 改过的 payload APK（覆盖 base.apk 用）
    base_patched_current.apk   ← 线上使用的 patched APK 备份
    deploy_root.sh             ← 覆盖 + 触发脚本（redeploy.ps1 调用）
    argvhold / bcall4          ← 改写 /proc/<pid>/cmdline 的 binder 工具
    tiny.bin                   ← 占位小文件
    system_original_cc.apk     ← 系统原始 APK 备份
  tools\platform-tools\        ← adb.exe / fastboot.exe / DLL 等
  _旧文档参考\                 ← 旧 README/KERNEL-NOTES/旧 FULL-ROOT-GUIDE.md（仅历史参考，有已被否定的结论）
```

---

## 9. 设备与已验证状态

- 设备：vivo X23，V1809A / PD1809，序列号 `REDACTED_SERIAL`；Android 9；系统 `PD1809_A_7.6.32`；内核 `4.9.112-perf+`（2025-09-03）；SPL 2021-05-01。
- 2026-12-16 01:47 重启实测：`com.vivo.contentcatcher` 包不在，`31337` 拒绝连接，`check-root.ps1` EXIT=2，`-TryRecover` 无效；`redeploy.ps1` 安装原版并覆盖后恢复。
- 恢复后实测：`check-root.ps1` EXIT=0；su 域 `uid=0`、`context=u:r:su:s0`、`Enforcing`；`setenforce 0/1` 切换正常（测试后已恢复 Enforcing）；`ls /data/data | wc -l`=273；`/proc/kallsyms` 可读。
- bootloader 仍锁定：`ro.boot.flash.locked=1`、`ro.boot.verifiedbootstate=green`、`vbmeta.device_state=locked`。
- 之前尝试过写 `devinfo` 分区无效（X23 的 DeviceInfo 实际在 RPMB，由 `keymaster64` TA 的 `0x202/0x203` 命令读写；Android 侧调用返回 -15 fuse 检查），详见 `FULL-ROOT-GUIDE-v2.md` 第 6 节。**不要重复尝试写 devinfo。**

---

## 10. 如果全部失败

1. 保存以下输出并交给人工：`adb devices -l`、`.\check-root.ps1` 的完整输出、手机屏幕截图。
2. 不要继续刷机、清数据或反复重启。
3. 设备上 `/data/local/tmp/su` 若还在，可用 `adb shell "sh /data/local/tmp/su -c id"` 检查（它同样依赖 31337 通道）。
