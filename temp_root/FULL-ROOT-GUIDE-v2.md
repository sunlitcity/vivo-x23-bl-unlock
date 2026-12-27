> **Contributor**: `minimax m4` (temporary root toolkit) · **Repo**: https://github.com/sunlitcity/vivo-x23-bl-unlock
>
> Note: Install Google `platform-tools` and make sure `adb` is in your PATH (or place `platform-tools` under `temp_root/tools/platform-tools/`).

# vivo X23（PD1809 / V1809A）完整 Root 恢复指南 v2（实测修订版）

> 修订时间：2026-12-16 01:50（CST，Asia/Shanghai）
> 设备：vivo X23，型号 V1809A / 产品 PD1809，序列号 `REDACTED_SERIAL`，Android 9（SDK 28），系统 `PD1809_A_7.6.32`，内核 `4.9.112-perf+`（Wed Sep 3 15:57:17 CST 2025），SPL 2021-05-01。
> 本文件取代旧 `FULL-ROOT-GUIDE.md` 中“root 通道每次重启都会自动恢复”的结论；旧结论只适用于个别幸运重启，不能作为流程依据。

---

## 0. 一句话结论（本次实测）

- 当前完整 root 是**会话级**的：每次重启后需要重新部署，**不是每次自动恢复**。
- 本次重启（2026-12-16 01:47）后实测：`com.vivo.contentcatcher` 整个包不在（`pm path` 为空）、`127.0.0.1:31337` 拒绝连接、`check-root.ps1` 返回 2、`-TryRecover` 也失败；**必须先跑 `redeploy.ps1` 把原版 APK 用系统 UI 安装器装回去，再覆盖 base.apk 并触发 payload**，root 通道才恢复。
- root 通道恢复后，用 `check-root.ps1` / `su.ps1` 里的“直接 setcon”进入 `u:r:su:s0`，即为完整 root（可 `setenforce 0/1`、读 `/data/data`、读 `/proc/kallsyms` 等）。
- bootloader 仍是锁定状态（`ro.boot.flash.locked=1`、`verifiedbootstate=green`）；这不是持久 root，也没有改系统分区。

---

## 1. 本次重启实测记录（2026-12-16 01:47–01:50）

### 1.1 重启后
- 01:47 执行 `adb reboot`；等待约 40 秒后 `sys.boot_completed=1`。
- 屏幕停在锁屏（`mDreamingLockscreen=true`），无锁屏密码；`input swipe 540 1900 540 500` 滑开后进入桌面。
- 开机后 `vivo_em_svr -socket` 会自动运行；但：
  - `pm path com.vivo.contentcatcher` 输出为空（包不在）；
  - `toybox nc -w 3 127.0.0.1 31337` 返回 `Connection refused`。

### 1.2 自检与尝试
- `01:48:26 .\check-root.ps1`：`[2] contentcatcher:` 为空；`root 通道: 不在线`；**EXIT=2**。
- `01:48:32 .\check-root.ps1 -TryRecover`：尝试 `am startservice CatcherService`（包不存在，无效果）；仍不在线；**EXIT=2**。

### 1.3 redeploy（关键步骤）
- `01:48:5x .\redeploy.ps1`：
  - 推送 `orig_base.apk`、`base_patched2.apk`、`deploy_root.sh`、`argvhold`、`bcall4`、`tiny.bin` 到 `/data/local/tmp`；
  - 因 `/data/app` 下没有 contentcatcher 更新副本，复制原版 APK 到 `/sdcard/cc_update.apk`，拉起系统 UI 安装器，自动点“继续安装”；
  - 安装成功后的路径：`/data/app/com.vivo.contentcatcher-vOqXrtjGulc5Nj4LD6kIgg==/base.apk`；
  - 用 `argvhold` + `bcall4` 把该 `base.apk` 覆盖为 `base_patched2.apk`（305625 字节）；
  - `am startservice -n com.vivo.contentcatcher/.components.CatcherService` 触发 payload；
  - payload 日志出现 `CCPAYLOAD: PROOF_OK`，并输出 `uid=0(root) ... context=u:r:vivo_em_svr:s0`；
  - 脚本末尾：`root 通道已恢复`。

### 1.4 恢复后验证
- `01:49:45 .\check-root.ps1`：
  - `[2] contentcatcher: package:/data/app/com.vivo.contentcatcher-vOqXrtjGulc5Nj4LD6kIgg==/base.apk`
  - `[3] root 通道: 在线（uid=0, u:r:vivo_em_svr:s0）`
  - `[4] su 域: OK | uid=0(root) ... context=u:r:su:s0 ; Enforcing ; u:r:su:s0`
  - **EXIT=0**。
- `su.ps1` 实测：
  - `id` → `uid=0(root) gid=1000(system) groups=1000(system),1005(audio),2001(cache) context=u:r:su:s0`；
  - `getenforce` → `Enforcing` → `setenforce 0` → `Permissive` → `setenforce 1` → `Enforcing`；
  - `ls /data/data | wc -l` → `273`；
  - `head -3 /proc/kallsyms | wc -l` → 3（可读）；
  - `/dev/block/bootdevice/by-name/devinfo` 前 16 字节仍为之前写入的 `41 4e 44 52 4f 49 44 2d 42 4f 4f 54 21 01 01 01`（ABL 未使用该分区，见 §6）；
  - `ro.boot.flash.locked=1`、`ro.boot.verifiedbootstate=green`（未解锁）。

---

## 2. 原理（简明版）

1. 借用的系统应用是 **`com.vivo.contentcatcher`**（vivo 的“内容捕获/智慧识屏”系统组件，版本 8.4.3.0，系统签名，`android.uid.system`）。
2. 重启后 PM 会清掉被修改的更新副本（有时整个包不在）。`redeploy.ps1` 先把**原版 APK**通过系统 UI 安装器装回去（`pm install` 会被拒 `Failure [-200]`，只能走 UI 安装），生成 `/data/app/.../base.apk` 更新副本；
3. 再用 `argvhold` + `bcall4` 把该 `base.apk` 覆盖成 `payload\base_patched2.apk`；
4. 触发 `com.vivo.contentcatcher/.components.CatcherService` 后，payload 通过 `vivo_em_svr` 的 `executeCmd` 以 root 执行：
   `setsid toybox nc -p 31337 -s 127.0.0.1 -L /system/bin/sh`
   从而得到 `uid=0`、`u:r:vivo_em_svr:s0` 的 root 通道；
5. 进入 su 域：**直接 setcon**（新版 `su.ps1` / `check-root.ps1` / 设备端 `su` 已采用）：
   `sh -c "echo u:r:su:s0 > /proc/self/attr/current; exec /system/bin/sh"`
   `runcon u:r:su:s0` 在开机初期可能 `Permission denied`，直接 setcon 通常可用。

> 注意：这不是 Magisk/KingRoot，也没有安装第三方 root 工具；没有改 boot/system 分区，没有解锁 bootloader。

---

## 3. 重启后标准恢复流程（已验证）

```powershell
cd <YOUR_REPO_DIR>\root-kit

# 1) 先解锁手机屏幕（无密码时滑屏即可）
#    adb -s REDACTED_SERIAL shell "input keyevent KEYCODE_WAKEUP; input swipe 540 1900 540 500 200"

# 2) 自检
.\check-root.ps1

# 3) 若 EXIT=2：先试恢复服务（包不在时通常无效）
.\check-root.ps1 -TryRecover

# 4) 仍失败：重建 root 通道（需要屏幕解锁；会走 UI 安装器，约 60–90 秒）
.\redeploy.ps1

# 5) 再自检，直到 EXIT=0
.\check-root.ps1

# 6) 验证完整 root（su 域）
.\su.ps1 "id; getenforce"
```

判断标准：
- `check-root.ps1` 退出码 0 且输出 `su 域: OK ... context=u:r:su:s0`；
- `su.ps1 "id"` 输出 `context=u:r:su:s0`；
- `su.ps1 "getenforce"` 输出 `Enforcing`（或 `-Permissive` 临时切换）。

---

## 4. 常用命令

```powershell
# su 域执行命令（推荐）
.\su.ps1 "id"
.\su.ps1 "getenforce"
.\su.ps1 "ls -la /data/data | head"
.\su.ps1 "head -3 /proc/kallsyms"

# 临时关闭 SELinux 执行，执行完自动恢复 Enforcing
.\su.ps1 -Permissive "getenforce; id; cat /proc/self/attr/current"

# 仅 root 通道（vivo_em_svr 域）
.\root.ps1 "id"

# 自检
.\check-root.ps1
```

说明：
- `su.ps1` 正确用法是 `.\su.ps1 "命令"` 或 `.\su.ps1 -Permissive "命令"`；旧版参数 bug 已修（当前脚本无 `-Wait` 参数）。
- 设备端也有 `/data/local/tmp/su`，用法：`sh /data/local/tmp/su -c "id"`；设备端脚本同样使用直接 setcon。

---

## 5. 排错

| 现象 | 处理 |
|---|---|
| `check-root.ps1` EXIT=2，`[2] contentcatcher` 为空 | `TryRecover` 无效；直接 `redeploy.ps1`（先解锁屏幕） |
| `redeploy.ps1` 安装失败 | 确认屏幕解锁；看安装器是否停在确认页，可试 `-TapX 540 -TapY 2160`；必要时手动点“继续安装”后重新运行 |
| `check-root.ps1` EXIT=1（root 通道在、su 域暂不可用） | 等 10–30 秒再跑；新版脚本用直接 setcon，通常自动恢复 |
| `su.ps1` 无输出/拒绝连接 | 先 `check-root.ps1` 看通道是否还在；不在线则 `redeploy.ps1` |
| 不要做的事 | 不要凭一次失败就判定 root 丢失、不要反复重启、不要乱改分区；先跑 `check-root.ps1` |

---

## 6. bootloader 解锁状态（截至 2026-12-16 01:50）

- `ro.boot.flash.locked=1`、`ro.boot.verifiedbootstate=green`、`ro.boot.vbmeta.device_state=locked`。
- 写 `devinfo` 分区（`/dev/block/sde19`）无效：X23 的 DeviceInfo 实际保存在 **RPMB**，由 TEE 的 `keymaster64` TA 用命令 `0x202/0x203` 读写；`devinfo` 分区不参与解锁判断（目前分区里仍留有之前写入的 4KB 头，无副作用，备份在 `research\vivo_backup\`）。
- Android 侧调用 keymaster TA `0x201/0x202` 返回 **-15**（TA 内 `qsee_is_sw_fuse_blown` 检查失败/已烧），暂时无法读写 RPMB DeviceInfo。
- fastboot 侧：`vivo_bsp unlock_vivo` 需要 vivo 私钥签名（不可伪造）；`bbk unlock_vivo` 仅在已解锁/AT 模式标志存在时成功；`oem bspdebug`、`oem reboot-edl`、`oem update-app` 均先检查 `is_device_unlocked()`，锁定状态拒绝；`oem product-model/op-entry/optr-flag/device-imei/get-info` 等只是只读查询。
- 因此：**当前没有持久 root，也没有解锁 bootloader**；下一步若要继续解锁，方向是查清 XBL 阶段 keymaster 调用为何能过 fuse 检查（或寻找其他 TEE 写 RPMB DeviceInfo 的入口）。

---

## 7. 相关文件

- 脚本：`root-kit\check-root.ps1`、`su.ps1`、`redeploy.ps1`、`root.ps1`
- payload：`root-kit\payload\orig_base.apk`（原版系统 APK）、`base_patched2.apk`（改过的 payload APK）、`deploy_root.sh`、`argvhold`、`bcall4`、`tiny.bin`
- 设备端：`/data/local/tmp/su`、`/data/local/tmp/base_patched2.apk` 等
- devinfo 备份：`research\vivo_backup\devinfo_before_unlock_2026-12-16.img`（全 0 原版）、`devinfo_after_unlock_2026-12-16.img`（写入后）、`devinfo.img`
- 旧文档：`root-kit\FULL-ROOT-GUIDE.md`（2026-12-16 00:50 版；其“root 通道每次重启自动恢复”的结论已被本文件更正）

---

## 8. 变更历史

- 2026-12-14：旧 root-kit 建立会话级 root 通道（vivo_em_svr）。
- 2026-12-15：发现直接 setcon 可进 su 域；验证 setenforce 0/1；确认 devinfo 分区为全 0、boot 读取 EACCES；写 su.ps1/设备端 su。
- 2026-12-16 00:15–00:50：第一次重启后写 FULL-ROOT-GUIDE.md（基于当时 patched APK 仍存活的重启）。
- 2026-12-16 01:47–01:50：再次重启实测：重启后 contentcatcher 包不在、root 通道不在线；必须 `redeploy.ps1` 走 UI 安装原版 APK + 覆盖 base.apk + 触发 payload 才能恢复；恢复后 `check-root.ps1` EXIT=0、su 域 OK、setenforce 可切换、/data/data 273 项、kallsyms 可读、bootloader 仍 locked/green。**据此写本 v2 文档。**
