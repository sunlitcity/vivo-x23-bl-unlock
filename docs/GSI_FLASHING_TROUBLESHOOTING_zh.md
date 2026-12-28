> **Maintainer**: [sunlitcity](https://github.com/sunlitcity)
>
> 本文基于 **vivo X23 标准版（`V1809A` / `PD1809`，高通骁龙 670 / `sdm710` 平台，8GB + 128GB，原厂内核 `4.9.112-perf+`、`PD1809_A_7.6.32`）** 在 BL 解锁后实际刷入 **LineageOS 18.1（Android 11）Vanilla GSI** 并成功开机的全过程整理而成。所有设备序列号等敏感信息均已脱敏。

# vivo X23（PD1809 / V1809A）刷入第三方系统（GSI）踩坑记录与完整解决方案

> **结论先行**：vivo X23 解锁 BL（`unlocked: yes`、`verifiedbootstate=orange`）只是第一步，**直接照常规 Treble 教程刷 GSI + 空 `vbmeta` 会连续撞上 5 道高墙**（ABL 拒启、`flags=2/3` 报错、vivo 隐藏内核杀 PID 1 导致 5 秒重启、Recovery 无法进/无 ADB、高通 Keymaster 3.0 校验 `boot.img` 头 `os_version` 导致无限卡开机动画、以及 `fastboot -w` 把 F2FS `userdata` 格成 ext4）。
>
> 按本文方案逐项处理后，实测 **LineageOS 18.1（`lineage-18.1-20240121-UNOFFICIAL-arm64_bvS.img`）** 可在约 45 秒内冷启动进入系统桌面（`sys.boot_completed=1`，`logcat -b crash` 为 0 崩溃），Wi-Fi、双卡基带、前后双摄、音频、32 项硬件传感器均正常工作。

---

## 0. 设备分区与 Project Treble 架构速查

在动手前，先确认 X23（`PD1809`）的底层约束，避免一开始就选错包：

| 项目 | 实测参数 / 结论 |
|---|---|
| 平台 / SoC | 高通骁龙 670（`sdm710` 平台，`androidboot.hardware=qcom`） |
| 分区架构 | **A-only + System-as-Root (SAR)**（`ro.build.system_root_image=true`），静态分区（无动态分区 `super`） |
| 关键分区大小 | `system` = 5.0 GB，`vendor` = 1.25 GB，`userdata` = 111.33 GB（**实际挂载为 F2FS**） |
| Treble / VNDK | 原厂 Android 9 `vendor`，**完整 VNDK 28**（非 VNDKLite） |
| 原厂内核版本 | `4.9.112-perf+`（`CONFIG_BPF=y`、`CONFIG_CGROUP_BPF=y`、`CONFIG_F2FS_FS=y`、`CONFIG_DM_CRYPT=y`；缺少 `CONFIG_F2FS_FS_ENCRYPTION`、`CONFIG_OVERLAY_FS`、`CONFIG_MEMCG`、`CONFIG_USER_NS`、`CONFIG_NET_CLS_BPF`） |
| 推荐 GSI 类型 | `arm64_bvS` / `arm64_bvN`（A/B / SAR 镜像命名，非 `a` 镜像，非 `vndklite`） |
| 推荐安卓版本 | **Android 11（如 AndyYan LineageOS 18.1 Vanilla）**——对 4.9 内核与 VNDK 28 兼容性最稳、内存占用极低；更高版本（Android 13/14+）在 4.9 缺 BPF/OverlayFS 特性下更容易遇到网络/权限兼容性问题 |

---

## 1. 踩坑与解决方案全景汇总

| 序号 | 阶段 | 报错 / 故障现象 | 底层根因 | 解决关键 |
|---|---|---|---|---|
| **坑 1** | Bootloader（ABL） | 刷完自定义 `vbmeta` / `boot` 后 3.6 秒弹回 Fastboot；`fastboot continue` 报 `Load Error`；刷空 `vbmeta`（`flags=2/3`）同样失败 | ① `abl.img` 在 `flags=2/3`（`VERIFICATION_DISABLED`）下会触发全分区读取 5GB `system` 导致 `EFI_LOAD_ERROR`；② 即使 BL 已解锁，`avb_slot_verify` 遇到未受信任公钥仍会拒启 | `fastboot flash avb_custom_key <pk.bin>` 注入自定义公钥 + `vbmeta` 必须用 **`flags=1`（`HASHTREE_DISABLED`）** 并用配套私钥签名 |
| **坑 2** | 内核早期启动 | 通过 ABL 验签后，在 vivo Logo 处每 5 秒无限重启 | vivo 在 `4.9.112-perf+` 内核 `emulation_proc_handler` 后植入隐藏 Hook，拦截 PID 1 的第二次 `execve`（Android 10+ 两阶段 `init`）并直接调用 `do_group_exit(0)` 导致 `Attempted to kill init!` Kernel Panic | 对内核 `Image` 精确打 5 条指令补丁（废除 `0x1bc44` / `0x1bc50` / `0x1bf1c` 处杀进程逻辑）+ 去掉 DTB 中 `/vendor` 的 `,avb` 标志 |
| **坑 3** | Recovery 调试 | `fastboot boot` / `fastboot reboot recovery` 失效；改了原厂 Recovery 开 ADB 却连不上电脑 | ① ABL 裁剪了上述 fastboot 命令；② Recovery `init.rc` 中 `mount functionfs` 写在 `mkdir /dev/usb-ffs/adb` 之前导致挂载失败 | 手动从 Fastboot 菜单选 Recovery（或写 `misc`）；修正 `init.rc` 顺序先 `mkdir` 后 `mount`，并用同一把 `avb_custom_key` 签名 Recovery |
| **坑 4** | 系统启动动画 | 顺利出现 LineageOS 开机动画，但一直转圈卡死无法进桌面 | 高通 `keymaster@3.0-service-qti` 校验 `boot.img` 头 `os_version` 与运行系统 `release/security_patch` 不匹配，触发 `Abort: 'Configure failed'` → `keystore` 起不来 → `system_server` 崩溃死循环 | 将 `boot.img` 头部偏移 `0x2c`（44）的 `os_version` 改为与目标 GSI 一致（如 Android 11 / 2024-01 为 `0x16000181`），重算 SHA1 与 AVB 签名 |
| **坑 5** | 数据分区挂载 | 执行常规 `fastboot -w` 清数据后无法挂载 `/data` 或被强制加密 | fastboot 上报 `userdata` 类型为 `ext4`，`fastboot -w` 会格成 ext4；但 `/vendor/etc/fstab.qcom` 要求 **F2FS** 挂载且带 `forceencrypt=footer` | 刷入干净的 **F2FS** 稀疏镜像代替 `fastboot -w`，并去掉 `vendor` 中 `fstab.qcom` 的 `forceencrypt=footer` |
| **坑 6** | 首次开机收尾 | 系统底层的时区/时间改对了，但状态栏/锁屏时钟仍停在 `GMT-11` | 先 `setprop persist.sys.timezone` 再调 `AlarmManagerService.setTimeZone` 时，系统因属性值已相同而跳过 `ACTION_TIMEZONE_CHANGED` 广播 | 先切一个临时时区（如 `UTC`）再设 `Asia/Shanghai` 触发完整广播，并更换国内 NTP 服务器 |

---

## 2. 逐项深度剖析与操作指南

### 坑 1：ABL（Bootloader）解锁后依然拒启自定义镜像，且 `vbmeta` `flags=2/3` 必报 `Load Error`

#### 现象
1. 刷入常见的「关闭校验空 `vbmeta`」（`--disable-verity --disable-verification`，即 `flags=2` 或 `flags=3`），或者刷入自定义签名的 `vbmeta` 后，手机开机 3.6 秒直接退回 Fastboot。
2. 在 Fastboot 下执行 `fastboot continue` 立即报错：
   ```text
   FAILED (remote: 'Failed to load image from partition: Load Error')
   ```
   > **排障技巧**：`fastboot continue` 会直接调用 ABL 的 `LoadImageAndAuth()`，0.2 秒就能立刻告诉你镜像验签和加载是否通过，比反复等重启高效得多。

#### 逆向根因（反汇编原厂 `abl.img` 解压后的 `LinuxLoader.efi`）
1. **`flags=2` / `flags=3`（`AVB_VBMETA_IMAGE_FLAGS_VERIFICATION_DISABLED`）不可用**：
   当 `vbmeta` 置位了 `VERIFICATION_DISABLED` 标志时，vivo 这版 ABL 的 `LoadImageAndAuthVB2` 会退回将 `RequestedAllPartitions`（包含 5 GB 的 `system` 分区）整区拉入加载路径，进而触发内存/分区加载异常返回 `EFI_LOAD_ERROR`。
2. **解锁状态下依然拒绝未知公钥签名的 `vbmeta`**：
   在 `avb_slot_verify` 路径（偏移约 `0x08394`）中，当 `vbmeta` 的签名公钥校验返回 `ERROR_PUBLIC_KEY_REJECTED` 时，即便设备处于 `unlocked` 状态，代码仍会释放 `slot_data` 并中止启动。

#### 解决方案
1. **生成并刷入自定义 AVB 公钥（`avb_custom_key`）**：
   生成一对 RSA-2048 密钥（如 `avb_custom_key.pem`），使用 `avbtool extract_public_key` 导出 `avb_custom_pk.bin`，刷入 `devinfo` 的 UserKey 槽位：
   ```bash
   fastboot flash avb_custom_key avb_custom_pk.bin
   ```
   （将来如要恢复纯原厂系统，只需执行 `fastboot erase avb_custom_key` 即可无痕清除。）
2. **用 `flags=1` 构造并签名自定义 `vbmeta`**：
   - `flags` **必须为 `1`**（仅 `AVB_VBMETA_IMAGE_FLAGS_HASHTREE_DISABLED`，关闭 `system`/`vendor` dm-verity 哈希树校验，但保持 AVB 顶层验签链正常走通）；
   - 使用上述 `avb_custom_key.pem` 签名；
   - 将 `boot`、`recovery` 的链式描述符（Chain Partition Descriptor）指向自定义公钥 `avb_custom_pk.bin`，`survival`、`dtbo` 保持指向原厂公钥；
   - 保留原厂 `vbmeta` 中的 `KERNEL_CMDLINE` 描述符（特别是 `root=PARTUUID=6d3e7710-56c2-de93-e5c2-2d3140b4dede`，请以本机原厂 `vbmeta` 解析值为准）。
3. **验证结果**：刷入后执行 `fastboot continue` 立即返回 `OKAY [0.211s]`，ABL 验证通过。

---

### 坑 2：过 ABL 后 vivo Logo 无限 5 秒重启（vivo 内核隐藏 PID 1 杀手）

#### 现象
ABL 校验顺利通过，屏幕显示 vivo Logo，但约 3～5 秒后立即黑屏重启并无限循环。
使用 `secilc -m -M true -G -N -c 30` 分别在 PC（WSL2）和机端测试 `system` 与 `vendor` 的 SELinux CIL 策略合并，均以退出码 `0` 通过，排除了 SELinux 策略冲突。

#### 逆向根因（提取 `apanic` 崩溃日志 + 反汇编原厂内核 `Image`）
通过带 ADB 的 Recovery 导出 `apanic` 分区并解压其中的分块 LZO1X `SYS_KERNEL_LOG`，在启动第 `3.338` 秒、刚成功挂载 `/vendor` 后抓到了致命的 Kernel Panic 现场：

```text
[    3.337219] init: [libfs_mgr]__mount(source=/dev/block/platform/soc/1d84000.ufshc/by-name/vendor,target=/vendor,type=ext4)=0: Success
[    3.337624] init: Skipped setting INIT_AVB_VERSION (not in recovery mode)
[    3.338707] Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000
[    3.338713] CPU: 6 PID: 1 Comm: init Tainted: G        W       4.9.112-perf+ #1
[    3.338716] Hardware name: Qualcomm Technologies, Inc. SDM670 PM660 + PM660L MTP PD1809 (DT)
[    3.338718] Call trace:
[    3.338728] [<ffffff935f28a7c0>] dump_backtrace+0x0/0x278
[    3.338732] [<ffffff935f28acb4>] show_stack+0x14/0x1c
[    3.338737] [<ffffff935f6716ac>] dump_stack+0x94/0xb4
[    3.338741] [<ffffff935f3d51ac>] panic+0x1e4/0x3c8
[    3.338746] [<ffffff935f2b1fe4>] complete_and_exit+0x0/0x20
[    3.338748] [<ffffff935f2b3218>] do_group_exit+0x50/0xb4
[    3.338752] [<ffffff935f29bd38>] emulation_proc_handler+0x132c/0x1694
```

对原厂 `boot.img` 解压出的内核 `Image`（35,426,312 字节）进行反汇编后发现：
vivo 在 `emulation_proc_handler`（`0x01aa0c`）与 `__dma_update_pte`（`0x01c0a0`）之间塞入了未导出符号的**反 Root / 反第三方系统 syscall Hook**。其中 `0x01bc50` / `0x01bd98`～`0x01bf18` 逻辑会监视 PID 1 的 `execve`（系统调用号 `0xdd`）：首次执行时置位全局标记，当 **Android 10+ 两阶段 `init`** 挂载完早期分区准备执行第二次 `execve` 切入二阶段 `init` 时，该 Hook 会跳转到 `0x01bc44 -> do_group_exit(0)` 直接杀死 PID 1，瞬间引发 `Attempted to kill init!` 内核崩溃。

#### 解决方案
1. **内核 `Image` 最小外科手术补丁**（针对 `PD1809_A_7.6.32` 原厂 `4.9.112-perf+` 内核 `Image`，仅修改 5 条 AArch64 指令 / 20 字节，将 3 个相关钩子函数直接改为 `mov x0, #0; ret`）：

   | 解压后 `Image` 文件偏移 | 原指令（小端 uint32） | 补丁后指令（小端 uint32） | 对应汇编含义 |
   |---|---|---|---|
   | `0x01bc44` | `0xd2800000`（原已是 `mov x0, #0`） | 保持不变 | `mov x0, #0` |
   | `0x01bc48` | `0x14005d60`（`b do_group_exit`） | `0xd65f03c0` | `ret` |
   | `0x01bc50` | `0xaa0003e2` | `0xd2800000` | `mov x0, #0` |
   | `0x01bc54` | `0xf9435400` | `0xd65f03c0` | `ret` |
   | `0x01bf1c` | `0xaa0003e2` | `0xd2800000` | `mov x0, #0` |
   | `0x01bf20` | `0xb2409be1` | `0xd65f03c0` | `ret` |

   > 不同固件版本的 `4.9.112-perf+` 偏移可能略有平移，可用 `aarch64-linux-gnu-objdump` 在 `emulation_proc_handler` 后搜索调用 `do_group_exit` 及比较 syscall 号 `0xdd` 的代码块重新定位。

2. **清理 DTB 中的 `/vendor` AVB 标志**：
   原厂 `Image.gz-dtb` 末尾拼接的 DTB 中，`/firmware/android/fstab/vendor` 节点的 `fsmgr_flags` 包含 `,avb`，由于我们修改了 `vendor`（移除了强制加密），需在 DTB 中把 `/vendor` 节点的 `,avb` 移除后再重新拼接到重新 gzip 压缩的 `Image.gz` 后。

---

### 坑 3：ABL 裁剪了 Recovery 命令 & 自制 ADB Recovery 无法枚举 USB

#### 现象
1. `fastboot boot <img.img>` 提示 `unknown command`；`fastboot reboot recovery` 只会正常重启。
2. 解包原厂 `recovery.img` 开启 `adbd` 后，刷入并进入 Recovery 界面，电脑端 `adb devices` 仍然看不到设备。

#### 根因与解决方案
1. **进入 Recovery 的可靠方式**：
   - 方式 A：在 Fastboot 界面通过音量键手动选中 **Recovery Mode** 按电源键确认；
   - 方式 B：向 `misc` 分区写入 `boot-recovery` BCB 标志后重启（**重要**：调试结束后务必向 `misc` 刷回全零镜像，否则每次开机都会重新进 Recovery）。
2. **修复 Recovery `init.rc` 中的 FunctionFS 挂载顺序**：
   实测发现原厂/修改后的 Recovery `init.rc` 里，`mount functionfs adb /dev/usb-ffs/adb` 写在 `mkdir /dev/usb-ffs/adb` 之前，导致挂载点不存在而静默失败。在 `mount functionfs` 之前明确补上：
   ```text
   mkdir /dev/usb-ffs 0770 shell shell
   mkdir /dev/usb-ffs/adb 0770 shell shell
   mount functionfs adb /dev/usb-ffs/adb uid=2000,gid=2000
   ```
   重打包后**务必用 `avb_custom_key.pem` 重做 AVB 哈希尾签名**，否则会被 ABL 拒启。
3. **Recovery Shell 小坑**：
   原厂 Recovery 环境里缺少 `dd`、`sync`、`umount`、`awk` 的软链接，操作块设备时可直接用 `cat src > /dev/block/bootdevice/by-name/<part>` 写入，并用 `/sbin/toybox sync`、`/sbin/toybox sha256sum` 做落盘与校验。

---

### 坑 4：无限卡在第三方系统开机动画——高通 Keymaster 3.0 校验 `boot.img` 头 `os_version` 崩溃

#### 现象
解决内核 Panic 后，手机顺利越过 vivo Logo，出现 LineageOS 18.1 的蓝绿弧线开机动画，但持续十几分钟都进不去系统桌面。

#### 根因（通过 ADB Recovery 挂载 `/data` 排查日志）
挂载 `/data` 后检查 `/data/tombstones/tombstone_00` 和 `/data/system/dropbox/system_server_crash*`，定位到完整连锁崩溃：
1. `/vendor/lib64/hw/android.hardware.keymaster@3.0-impl-qti.so` 在启动时读取 GSI 系统的 `ro.build.version.release` 和 `ro.build.version.security_patch`，向高通 TrustZone 发起 `KM_CONFIGURE`；
2. TrustZone 会将其与 Bootloader 从 `boot.img` 头部偏移 `0x2c`（44）读取并传入的 `os_version` 字段进行比对；
3. 原厂 `boot.img` 的 `os_version` 为 `0x12000155`（Android **9.0.0** / 补丁 **2021-05**），而 LineageOS 18.1 为 Android **11.0.0** / 补丁 **2024-01**，TrustZone 校验失败，导致 `android.hardware.keymaster@3.0-service-qti` 抛出 `Abort: 'Configure failed'` 反复重启；
4. Keymaster 崩溃导致 `keystore` 无法就绪，`system_server` 在 `TrustManagerService` 阶段对 `IKeystoreService` 报空指针（NPE）循环重启，画面一直停在开机动画。

#### 解决方案
按 Android Boot Header v0 规范编码 `os_version`（32 位小端整数，位于 `boot.img` 文件偏移 `0x2c` / 44）：
```text
os_version = (A << 25) | (B << 18) | (C << 11) | ((year - 2000) << 4) | month
```
- 原厂 Android 9.0.0 / 2021-05：`A=9, B=0, C=0, year=2021, month=5` → `0x12000155`
- LineageOS 18.1（2024-01-05）：`A=11, B=0, C=0, year=2024, month=1` → **`0x16000181`**

将 `boot.img` 偏移 `0x2c` 改为 `0x16000181` 后，**重算 Android Boot Header SHA1 校验摘要，并用 `avb_custom_key.pem` 重新签发 AVB Hash Footer**。
> **顺手技巧**：如果首次开机想直接用 ADB 观察 `logcat`，可在 Recovery 里挂载 `/data` 后把电脑的 `~/.android/adbkey.pub` 复制到 `/data/misc/adb/adb_keys`，设置权限 `0640`、属主 `1000:2000`、SELinux 上下文 `u:object_r:adb_keys_file:s0`，即可免点击弹窗授权直接调试。

---

### 坑 5：`fastboot -w` 把 F2FS `userdata` 格成 ext4 + 原厂 `vendor` 强制加密

#### 现象与根因
1. vivo X23 在 Fastboot 下向主机报告 `partition-type:userdata:ext4`，导致执行常规教程里的 `fastboot -w` 会创建 ext4 文件系统；但 `/vendor/etc/fstab.qcom` 中明确按 **F2FS** 挂载 `userdata`，直接导致 `/data` 挂载失败。
2. 原厂 `/vendor/etc/fstab.qcom` 带有 `forceencrypt=footer`，在无配套密钥/跨版本 GSI 环境下容易触发加密失败卡死。

#### 解决方案
1. **移除 `vendor` 强制加密**：解包/挂载原厂 `vendor.img`，删除 `/vendor/etc/fstab.qcom` 中 `userdata` 挂载项的 `forceencrypt=footer`（改为 `encryptable=footer` 或直接移除加密选项），再转换为稀疏镜像（`img2simg`）刷回 `vendor` 分区。
2. **用干净 F2FS 镜像替代 `fastboot -w`**：不要依赖 `fastboot -w` 格式化 `userdata`，而是刷入一份干净创建的 F2FS 稀疏镜像（或格式化 `cache` 为 ext4，并确保 `userdata` 为 F2FS）。

---

### 坑 6：首次开机状态栏时钟停在 `GMT-11` 的小坑

刷完首次开机时系统默认时区可能为 `Pacific/Midway`（GMT-11）。如果通过 ADB 直接先跑 `setprop persist.sys.timezone Asia/Shanghai` 再调 `service call alarm 3 s16 Asia/Shanghai`，由于 `AlarmManagerService.setTimeZoneImpl()` 检测到 `persist.sys.timezone` 已经是目标值，会直接 `return` 而不发送 `ACTION_TIMEZONE_CHANGED` 广播，导致 `date` 命令正常但 SystemUI 左上角仍显示错乱时区时间。

**正确做法**：先切换一次临时时区再切回北京时间，同时改用国内可达的 NTP 服务器：
```bash
adb root
adb shell "service call alarm 3 s16 UTC"
adb shell "service call alarm 3 s16 Asia/Shanghai"
adb shell "settings put system time_12_24 24"
adb shell "settings put global auto_time 1; settings put global auto_time_zone 1"
adb shell "settings put global ntp_server ntp.aliyun.com"
```

---

## 3. 真机实测验证结果（LineageOS 18.1 Vanilla GSI）

刷入以下组合后的完整真机验证结果：
- `avb_custom_key`：自定义 RSA-2048 公钥（`avb_custom_pk.bin`）
- `vbmeta`：`flags=1`（`HASHTREE_DISABLED`）、自定义签名、链式绑定 `boot`/`recovery`
- `boot`：基于原厂 `4.9.112-perf+`，含 **5 指令内核防杀补丁 + DTB 去 `,avb` + `os_version=0x16000181` + 自定义 AVB 签名**
- `recovery`：修复 `mkdir /dev/usb-ffs/adb` 顺序 + 自定义 AVB 签名
- `vendor`：原厂 Android 9 `vendor` 移除 `fstab.qcom` `forceencrypt=footer`
- `system`：`lineage-18.1-20240121-UNOFFICIAL-arm64_bvS.img`（解压 `.xz` 后本身已是 Android sparse v1.0 格式，可直接刷写）
- `userdata`：干净 F2FS 稀疏镜像；`cache`：ext4；`misc`：全零 1 MB

实测状态：
- **冷启动耗时**：约 45 秒到达桌面，`sys.boot_completed=1`，`init.svc.bootanim=stopped`。
- **关键系统服务**：`keymaster-3-0`、`keystore`、`surfaceflinger`（1080×2340 @ 480dpi）、`audioserver`、`cameraserver`、`media` 全部 `running`。
- **硬件可用性**：Wi-Fi 正常扫描并连接、双卡基带在线（`710_GEN_PACK-1.399493.1.403126.1`）、前后双摄识别正常、32/32 硬件传感器运行正常、充电与电池温度读数正常。
- **资源与稳定性**：内存 `7.4 GB` 中可用约 `4.9 GB`，`/data` 空间 `111 GB` 中可用 `110 GB`，`adb logcat -b crash` **0 崩溃**。

---

## 4. 后续刷 Magisk / 换其他 GSI / 恢复原厂注意事项

1. **刷入 Magisk Root 时切记重新签名**：
   必须基于上述**已打补丁的 `boot.img`** 去修补 Magisk，且 Magisk 修补完成后的镜像**必须重新补签 AVB Hash Footer（使用同一把 `avb_custom_key.pem`）**，否则 ABL 会再次报 `Load Error` 拒绝启动。
2. **更换其他安卓版本 / 其他日期的 GSI 时**：
   按本文「坑 4」中的公式同步修改 `boot.img` 偏移 `0x2c` 处的 `os_version` 字段并重算 SHA1 与 AVB 签名，避免再次触发高通 Keymaster 3.0 `Configure failed`。
3. **保存好你的 `avb_custom_key.pem` 与全量原厂备份**：
   `avb_custom_key.pem` 是后续更新 `boot`/`recovery`/`vbmeta` 的必备私钥（切勿公开上传）。
4. **恢复原厂系统时**：
   刷回全部原厂备份分区后，执行 `fastboot erase avb_custom_key` 清除自定义公钥槽位。**任何时候切勿触碰 `xbl`/`abl`/`tz`/`keymaster`/`modemst1`/`modemst2`/`fsg`/`fsc`/`persist`/`devinfo` 等关键底层分区，也绝对不要在刷有非原厂镜像的情况下回锁 BL！**

---

> **延伸阅读**：关于“为什么解了 BL 锁之后刷 GSI 和主线 Linux 依然如此麻烦——哪些与 BL 解锁方式有关，哪些源于 vivo 原厂 ABL、4.9 内核暗桩与高通平台限制”，详见 [《裸机主线 Linux 7.4 移植与踩坑实录》第 8 章](MAINLINE_LINUX_74_PORTING_zh.md#8-深度复盘为什么-vivo-x23-解了-bl-锁后刷机依然这么麻烦)。
