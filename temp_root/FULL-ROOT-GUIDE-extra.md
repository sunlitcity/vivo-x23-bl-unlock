# vivo X23（PD1809 / V1809A）完整 Root 记录与重启恢复指南

> 记录时间：2026-12-16 00:15–00:50（CST，Asia/Shanghai）
> 设备：vivo X23，型号 V1809A / 产品 PD1809，序列号 `REDACTED_SERIAL`，Android 9（SDK 28），系统 `PD1809_A_7.6.32`，内核 `4.9.112-perf+`（编译于 Wed Sep 3 15:57:17 CST 2025），SPL 2021-05-01。

---

## 0. 一句话结论

- **当前已取得完整 root（临时/会话级）**：
  - root 通道：`tcp 127.0.0.1:31337` → uid 0、SELinux `u:r:vivo_em_svr:s0`；**每次重启后由设备自动恢复**；
  - 进入 `su` 域（完整 root）：**直接 setcon**（`sh -c "echo u:r:su:s0 > /proc/self/attr/current; exec /system/bin/sh"`）；旧 `runcon u:r:su:s0` 在开机初期可能被拒，直接 setcon 一次成功后通常也恢复；
  - su 域内可 `setenforce 0` / `setenforce 1`（可切 permissive，并可恢复 Enforcing；当前为 Enforcing）；
  - 可读写 `/data`、读 `/data/data`、读 `/proc/kallsyms` 等。
- **2026-12-15 深夜与 2026-12-16 01:06 两次重启实证：root 通道自动恢复；su 域用直接 setcon 恢复（已写进新版脚本，无需手工）。**
- **以后每次重启后，先运行 `check-root.ps1` 自检，不要凭感觉判断“root 没了”。**

---

## 1. 重启后标准操作（最重要）

每次手机重启并重新连上 adb 后，在本目录执行：

```powershell
cd <YOUR_REPO_DIR>\root-kit
.\check-root.ps1
```

正常应看到（退出码 0）：
```
[3] root 通道探测...
    root 通道: 在线（uid=0, u:r:vivo_em_svr:s0）
[4] su 域探测...
    su 域: OK | uid=0(root) ... context=u:r:su:s0 ; Enforcing ; u:r:su:s0
结论: 完整 root 可用（su 域）...
```

如果退出码是 1（root 通道在、su 域不可用）：
```powershell
.\check-root.ps1
```
新版 `check-root.ps1` 已用“直接 setcon”探测 su（不依赖 `runcon`）；本次开机约 4 分钟时直接 setcon 一次成功。若重跑仍返回 1，把输出发我。
（旧 `runcon u:r:su:s0` 在开机初期可能 `Permission denied`，这个现象已不再影响新版脚本。）

如果退出码是 2（root 通道不在线）：
```powershell
.\check-root.ps1 -TryRecover
```
它会自动执行 `am startservice -n com.vivo.contentcatcher/.components.CatcherService` 并等 8 秒复测。

若仍不在线（极少见）：
1. 解锁手机屏幕；
2. 执行 `cd <YOUR_REPO_DIR>\root-kit; .\redeploy.ps1`（脚本会走 UI 安装器，必要时自动点“继续安装”；坐标默认 `540,2160`）；
3. 再执行 `.\check-root.ps1` 确认。

> 切忌：刚重启完一两分钟内测到失败就认为 root 丢失、反复重启或乱改文件。先跑 `check-root.ps1`。

---

## 2. 本次重启后的实测记录（2026-12-16）

### 2.1 重启与状态
- 大约 2026-12-15 23:49 重启；2026-12-16 00:11 检查时 `uptime` 约 22 分钟、`sys.boot_completed=1`。
- 开机后自动出现（PIDs 随开机变化）：
  - `vivo_em_svr -socket`（root，`u:r:vivo_em_svr:s0`），当时 PID 3883；
  - `com.vivo.contentcatcher`（uid 1000 system，`u:r:system_app:s0`），当时 PID 5143；
  - `toybox nc -p 31337 -s 127.0.0.1 -L /system/bin/sh`（root，`u:r:vivo_em_svr:s0`），当时 PID 5165，PPID 1；
  - `/dev/socket/vivoEmSvr-service`（radio:system 660，`u:object_r:vivo_em_svr_socket:s0`）由 `vivo_em_svr -socket` 监听；
  - `vivoem-hal-1-0`（`vendor.factory.hardware.vivoem@1.0-service`，`u:r:hal_vivoem_default:s0`）PID 686。
- 关键属性：
  - `persist.sys.is_root=1`（持久属性，重启保留）；
  - `sys.emsvr.opt=1`（开机自动设为 1，普通属性，重启后重新设置）；
  - `init.svc.vivo_em_socket=running`；
  - `init.svc.vivo_em_root` 为空/stopped，`sys.emsvr.root` 为空/0。
- 当前 contentcatcher APK：
  - 路径：`/data/app/com.vivo.contentcatcher-RSMjp_3g0RR3dUTPcp5XcA==/base.apk`（该随机后缀每次重启可能变化）；
  - 大小 305625；SHA256 `3cfbcb4188c5d36e8deb8006efbb861e88d9be7e897b4ad8787da2d47cbd93af`；
  - 与本地 `payload\base_patched_current.apk` 完全一致（重启后 patched APK 仍在，没有被 PM 删除）。
- 本次重启后 `su` 实测：
  - `runcon u:r:su:s0 id` → `uid=0(root) ... context=u:r:su:s0`；
  - `getenforce`=Enforcing；`setenforce 0`→Permissive；`setenforce 1`→Enforcing（随后已恢复 Enforcing）；
  - `ls /data/data | wc -l` = 273；
  - 可读取 `/proc/kallsyms`（重启后 kptr_restrict 回到 2，地址显示 0，但权限可读）。
- 最终 `check-root.ps1` 输出保存在：
  - `artifacts\post-reboot-20261216.txt`。

### 2.2 重启后曾出现的短暂异常
- 重启后最初几次测试中，root 通道已在线（uid 0、`u:r:vivo_em_svr:s0`），但从该通道执行 `runcon u:r:su:s0 id` 曾返回 `Permission denied`，`getenforce` 也被拒。
- 随后复测恢复正常（`runcon` 成功、`getenforce` 正常、`setenforce` 可切换）。后来在 01:06 重启复现时确认：此时直接 setcon 可以成功（`runcon` 在开机初期不可靠）。
- 处置：不要只凭 runcon 判断；用新版 `check-root.ps1`（内部直接 setcon 进入 su）即可；直接 setcon 成功后 runcon 通常也恢复正常。

### 2.3 第三次重启（2026-12-16 01:06）与最终恢复结论
- 01:06 重启后，root 通道同样自动恢复（`vivo_em_svr -socket` PID 3877、`nc -p 31337` PID 5112；contentcatcher 自动运行；当时 base.apk 路径 `/data/app/com.vivo.contentcatcher-CzgQq0EVY1d8mB6TzQLqOg==/base.apk`）。
- 用旧 runcon 探测：仍 `Permission denied`（旧版 check-root 返回 1）。
- **实测开机约 4 分钟时，直接 setcon 可立即成功**：
  ```sh
  sh -c "echo u:r:su:s0 > /proc/self/attr/current; id; getenforce"
  ```
  输出 `wrc=0`、`uid=0(root) ... context=u:r:su:s0`、`Enforcing`；随后 `runcon u:r:su:s0 id` 也恢复正常。
- **最终结论：root 通道=设备自动恢复；su 域=用直接 setcon 恢复。该步骤已写进新版 `check-root.ps1` / `su.ps1` / 设备端 `su`，以后重启不需要手工处理。**
- 本次快照保存在 `artifacts\post-reboot-20261216-0106.txt`。

---

## 3. 原理（简明版）

1. 设备上有 vivo 的 root 桥：`toybox nc -p 31337 -s 127.0.0.1 -L /system/bin/sh`，以 uid 0 运行在 `u:r:vivo_em_svr:s0` 域，由开机自动启动的 patched `com.vivo.contentcatcher` 拉起（`am startservice -n com.vivo.contentcatcher/.components.CatcherService` 也是它的触发器；原部署脚本 `payload\deploy_root.sh` 用的就是这条）。
2. `vivo_em_svr -socket` 作为 root 服务（`/system/bin/vivo_em_svr -socket`）监听 `/dev/socket/vivoEmSvr-service`，由 init 的 `/init.factory.rc` 在 `sys.emsvr.opt=1` 时启动（本次开机自动发生）。
3. `sys.emsvr.root=1` 会触发启动 `vivo_em_svr -root`；该模式会写 `persist.sys.is_root=1`（本次启动前已为 1）。
4. 从 `vivo_em_svr` 域进入 `su` 域：实测**直接写 `/proc/self/attr/current`（setcon）可用**（vendor 策略里有 `allow vivo_em_svr su_28_0 (process (setcurrent))`）；而 `runcon u:r:su:s0` 在刚开机的一段时间会被 `Permission denied`。直接 setcon 成功后 `runcon` 通常也恢复。新版 `su.ps1` / `check-root.ps1` / 设备端 `su` 已全部改为直接 setcon，不再依赖 `runcon`。
5. `su` 域内可写 `/sys/fs/selinux/enforce`，所以 `setenforce 0`/`1` 可用；在 permissive 下还能执行 `/data` 下的自编译 aarch64 程序。
6. 局限（为什么叫“临时”）：未解锁 bootloader、`/system` `/vendor` 为 dm-verity 只读，`devinfo` 分区实测为 16MB 全 0（没有旧 README 里假设的 magic）；没有走刷机/改系统分区。root 实质是“每次开机由 patched APK 自动拉起监听 + SELinux 域切换”，不是 bootloader 解锁意义上的永久修改。

> 重要更正：旧 `README.md` 说“重启后 PM 签名校验会删除被改的 contentcatcher APK、必须重新 UI 安装”，本次（2026-12-15 重启）实测 patched APK 仍在且自动拉起 root 通道。仍不能保证未来每次 OTA/清数据都如此；若某次确实丢失，按第 1 节 `redeploy.ps1` 流程恢复。

---

## 4. 日常使用命令

### 4.1 PC 端完整 root（su 域）
```powershell
cd <YOUR_REPO_DIR>\root-kit
.\su.ps1 "id; getenforce; cat /proc/self/attr/current"
# 预期：uid=0(root) ... context=u:r:su:s0 ; Enforcing ; u:r:su:s0

# 临时切 SELinux permissive 执行，随后自动 setenforce 1 恢复：
.\su.ps1 -Permissive "getenforce; id"
```

> 新版 `su.ps1` 用直接 setcon 进入 su，开机后即可用，不依赖 `runcon`。

### 4.2 仅 root 通道（vivo_em_svr 域，不要用于需要完整 root 的操作）
```powershell
.\root.ps1 "id"
```

### 4.3 设备端 helper（重启后仍保留在 /data/local/tmp）
```powershell
adb -s REDACTED_SERIAL shell "sh /data/local/tmp/su -c 'id; getenforce'"
# 交互式：
adb -s REDACTED_SERIAL shell
# 进入设备 shell 后：
sh /data/local/tmp/su
```
> `/data/local/tmp/su` 不要直接 `./su` 执行（SELinux 会拦），必须用 `sh /data/local/tmp/su`。

### 4.4 自检/恢复
```powershell
.\check-root.ps1               # 自检（0=完整root，1=只有root通道，2=root通道不在）
.\check-root.ps1 -TryRecover   # root通道不在时先尝试拉起 CatcherService
.\redeploy.ps1                 # 最后手段（需解锁屏幕，可能走 UI 安装）
```

---

## 5. 已知坑与禁止事项（务必遵守）

1. **`su.ps1` 参数 bug 已修**：之前被改成 `[int]$Wait = 8` 排在 `$Command` 前面，`.\su.ps1 "id"` 会把 `"id"` 当作 `-Wait` 的数字导致“无法将值 id 转换为类型 System.Int32”。**当前 `su.ps1` 已修好**（参数为 `Command` 位置 0，`Permissive` 开关）；不要再用带 `Wait` 的旧版本。
2. **不要 `adb root`**：production build，`adbd` 直接拒绝 `adbd cannot run as root in production builds`。
3. **不要在 vivo_em_svr 域里试图 `setenforce 0`**：会被 SELinux 拒；必须先进入 su 域（用 `su.ps1`，内部走直接 setcon）。
4. **不要写入 `devinfo`（/dev/block/sde19）**：该分区实测 16MB 全 0；旧 README 的 `ANDROID-BOOT!` / `0x0D` 解锁方案在当前机器上无依据且危险（bootloader 锁定、EDL 被封、无退路）。不要执行任何改 `devinfo` 的命令。
5. **不要试图读/写 boot 分区**：`/dev/block/sde9` 即使 root+permissive 也 `Permission denied`（EACCES）；没有可用的 boot 备份/修改路径。
6. **不要刷 recovery/fastboot、不要 `reboot edl`、不要动 vbmeta/abl/分区**：设备当前 locked、dm-verity 只读，刷机/改分区风险极高。
7. **不要卸载/停用/清除 `com.vivo.contentcatcher` 数据或 APK**：它是开机 root 通道的载体（/data/app 下 patched APK）。不要 `pm uninstall`、不要 `pm clear com.vivo.contentcatcher`、不要“恢复出厂设置”。
8. **`setenforce 0` 结束后一定恢复 1**：用 `su.ps1 -Permissive` 会自动恢复；手动 `setenforce` 后请记得 `setenforce 1`。当前状态应为 Enforcing。
9. **root 通道每个连接会在 nc 下留一个 `[sh]` 僵尸进程**：这是 toybox nc 的已知现象；数量很小，不影响使用，重启会清掉。不要为了清僵尸而盲目 `kill` 31337 监听（失去通道就只能走恢复流程）。
10. **不要依赖“重启后肯定自动恢复”**：本次实证可以自动恢复，但任何 OTA、清数据、应用签名校验变化、系统升级都可能让它失效。重启后先跑 `check-root.ps1`。

---

## 6. 如果 root 真的丢失了怎么恢复

按顺序：
1. `cd <YOUR_REPO_DIR>\root-kit; .\check-root.ps1` — 先确认设备在线、root 通道是否在（很多“没 root”只是 `su.ps1` 坏了或刚开机未就绪）。
2. `.\check-root.ps1 -TryRecover` — root 通道不在时自动 `am startservice -n com.vivo.contentcatcher/.components.CatcherService`，等待 8 秒再测。
3. 仍失败且 `pm path com.vivo.contentcatcher` 输出仍然是 `/data/app/...`：
   - 手动触发：`adb -s REDACTED_SERIAL shell "am startservice -n com.vivo.contentcatcher/.components.CatcherService"`，等 30 秒再 `.\check-root.ps1`；
   - 或直接 `.\redeploy.ps1`（会覆盖 base.apk + 删 stale oat/vdex + 触发；40 秒左右）。
4. 若 `pm path` 显示 `/system/app/...`（说明更新副本没了/被删）：需要解锁屏幕后跑 `.\redeploy.ps1`，脚本会用 UI 安装器装 `orig_base.apk` 为更新（默认自动点 `540,2160`，需屏幕解锁；失败可手动点“继续安装”）。
5. 只有以上全部失败且重试无效时，才考虑重启一次再跑 `check-root.ps1`（重启后大概率仍会自动恢复，但不要在未确认 `check-root`/`pm path` 前乱重启）。

参考文件：`README.md`（旧的通道说明）、`redeploy.ps1`（重建流程）、`payload\deploy_root.sh`（覆盖/触发脚本）、`payload\orig_base.apk`、`payload\base_patched_current.apk`。

---

## 7. 关键文件与备份清单

目录：`<YOUR_REPO_DIR>\root-kit`

| 文件 | 用途 | 备注 |
|---|---|---|
| `su.ps1` | PC 端完整 root（su 域），支持 `-Permissive` | 已改为直接 setcon；1040 字节；sha256 `8fb8725ba8a397356b12db82516644120d67a121a480fb4d1b3f81f8eae316dc` |
| `check-root.ps1` | 重启后自检，`-TryRecover` 可尝试恢复 root 通道 | 直接 setcon 探 su；3538 字节；sha256 `cd4cd6c00fc39bf322438a3975d0bb19107f43958c49d6b7c5389775dfc709b1` |
| `root.ps1` | 仅走 vivo_em_svr root 通道执行命令 | 旧脚本；有输出误报，注意 |
| `redeploy.ps1` | root 通道彻底丢失时重建（可能走 UI 安装） | 需要屏幕解锁 |
| `su-device.sh` | 设备端 `/data/local/tmp/su` 的备份 | 已改为直接 setcon；sha256 `ef7d65f46ea79cb8583cab81a4cf7a13cb325fd0baa35e4106041ee13a8684ed`，930 字节 |
| `payload\base_patched_current.apk` | 当前在用的 patched contentcatcher APK | size 305625，sha256 `3cfbcb4188c5d36e8deb8006efbb861e88d9be7e897b4ad8787da2d47cbd93af` |
| `payload\base_patched2.apk` | 旧 payload | size 305624，sha256 `56148a50312526e2813940fdb8853325f100c432328017ac1307a2a878c860d4` |
| `payload\orig_base.apk` | 原版 8.4.3.0 contentcatcher APK | size 713725，sha256 `77bcc3d4a53b3c6a6eb81ca1fd45d7e0ff48128c5537be3b717700b6aae10642` |
| `payload\system_original_cc.apk` | 系统原版 6.8.6.1 ContentCatcher.apk | size 292358，sha256 `3e56b4738a8e219dffdfabd3e1ed8171ba012634707695ae4d2fb15a86a032f5` |
| `artifacts\build.txt`、`artifacts\getprop.txt` | 设备信息快照 | 2026-12-14 |
| `artifacts\post-reboot-20261216.txt` | 第一次重启后的自检与进程快照 | 2026-12-16 00:39 |
| `artifacts\post-reboot-20261216-0106.txt` | 第三次重启（01:06）恢复后的自检与进程快照 | 2026-12-16 01:09 |
| `artifacts\backup\devinfo.img` | 16MB devinfo 备份（全 0） | sha256 `080acf35a507ac9849cfcba47dc2ad83e01b75663a516279c8b9d243b719643e` |
| `artifacts\backup\vbmeta.img` | 64KB vbmeta 备份 | sha256 `6781cd39fa05041108152a8b39a86666e0cecdd8864e9b6c6f722fae2f2b4b60` |
| `artifacts\backup\abl.img` | 16MB abl 备份 | 不要写；仅留档 |

---

## 8. 附：内核漏洞结论（备用，不用于当前 root 路径）

- 运行内核：`4.9.112-perf+ #1 SMP PREEMPT Wed Sep 3 15:57:17 CST 2025`（7.6.32，2025-09-03 重编）。
- 通过 root 域设 `kptr_restrict=0` 取到了运行中 `/proc/kallsyms`（143,204 行），与 7.6.22 `kernel.bin` 重建的 vmlinux 比对：100,332 个同名符号的相对 `_text` 偏移全部一致；KASLR slide 为 `0x68f200000`。
- 运行内核中不存在 `get_inode_sequence_number`（CVE-2020-14381 修复标志）和 `pi_state_update_owner`（CVE-2021-3347 修复系列函数）→ 两者均未修复（7.6.32 只是 7.6.22 的重新编译）。
- CVE-2020-14381 触发需 inode 逐出；CVE-2021-3347 无公开可用 exploit；两者目前均无需使用，因为已通过 SELinux `setcurrent` + `su` 域获得完整 root。
- 仍不可行：`/dev/mem`、`/proc/kcore` 不存在；`CONFIG_MODULE_SIG_FORCE=y`；`/system` `/vendor` `/oem` dm-verity 只读；boot 分区读取被拒（EACCES）；`devinfo` 全 0。

---

## 9. 变更历史

- 2026-12-14：旧 root-kit 建立会话级 root 通道（vivo_em_svr）。
- 2026-12-15：发现可从 `vivo_em_svr` 进入 `su` 域（后确认可靠方式是直接 setcon）；验证 `setenforce 0/1`；确认运行内核 7.6.32 与 7.6.22 符号表一致、两个 futex CVE 未修；确认 devinfo 全 0、boot 读取 EACCES。
- 2026-12-15 23:49 左右：设备重启；`su.ps1` 被加入 `-Wait` 参数导致参数绑定 bug。
- 2026-12-16 00:11–00:50：复测发现 root 通道、su 域、setenforce 全部自动恢复；修好 `su.ps1`；新增 `check-root.ps1`；备份当前 patched APK、设备 su、devinfo/vbmeta/abl；写入本记录。
- 2026-12-16 01:06：第三次重启；root 通道自动恢复，runcon 仍被拒；实测直接 setcon 可进入 su。随后把 `su.ps1`、`check-root.ps1`、设备端 `su` 全部改为直接 setcon 路径，并更新本记录。
