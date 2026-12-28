# vivo X23（PD1809 / V1809A）BL 解锁 与 临时 Root 工具包

> **在 vivo X23 真机上实测通过的无竞态、确定性 Bootloader（BL）解锁方案**——全程只在内存中操作安全芯片程序 `keymaster64`，不烧硬件熔丝、不刷写任何系统分区、不用 9008 线刷，解锁后 `fastboot getvar unlocked` 实测返回 **`unlocked: yes`**，`fastboot oem device-info` 实测返回 **`Device unlocked: true`**。同时完整附带研究过程中使用的**临时 Root 工具包**，以及解锁后**刷入第三方系统（LineageOS 18.1 GSI）实测踩坑与完整解决方案**，以及**完全脱离 Android 的裸机原生主线 Linux `7.4.0` + Alpine 3.25 服务器移植源码与完整排障指南**。

---

## 👥 贡献者与署名

| 角色 | 贡献者 | 贡献内容 |
|---|---|---|
| **仓库维护者 / Maintainer** | **[sunlitcity](https://github.com/sunlitcity)** | 真机环境提供与测试、仓库维护与开源整理 |
| **临时 Root 工具包贡献者** | **`minimax m4`** | 用户态临时 Root 提权工具包、`payload` 载荷（`bcall4`、`argvhold` 等）与恢复脚本、文档（位于 `temp_root/`） |
| **BL 解锁方法与漏洞链贡献者** | **`kimik3.2flash`** | 无损 HMAC 栈泄露基址、`aw`/`ar` 内存读写原语链、GOT 熔丝与共享缓冲门禁绕过、原生 `0x202`/`0x203` `'BTMK'` 读写解锁方法与文档（位于 `bl_unlock/` 与 `docs/`） |

> 完整署名信息也可查看 [`CREDITS.md`](./CREDITS.md)。本仓库的提交记录（Commits）中也分别保留了 `minimax m4` 与 `kimik3.2flash` 的作者/共同作者署名。

---

## ⚠️ 动手前必读（重要风险与副作用）

1. **仅限用于你本人所有、或已获明确授权测试的设备。**
2. **解锁 BL 会导致 `/data`（用户数据分区）加密上下文失效**：设置解锁标志后第一次启动 Android 时，手机通常会进入 Recovery 界面提示 **“解密失败 / 您输入的密码正确无误，但您的数据已损坏 / 恢复手机出厂设置”**。**必须执行一次恢复出厂（格式化数据分区）才能正常进入系统桌面**——此操作会清空手机上的个人数据，操作前请自行备份。
3. **绝对不要在刷入非官方/第三方镜像后回锁 BL**（`fastboot flashing lock` / `fastboot oem lock`）——回锁后官方 AVB 验签不通过，极易导致无法开机甚至变砖。
4. 本解锁方案**不触碰物理安全熔丝**（绝不调用 `0x201`/`0x204`）、**不修改 `.text` 代码段**、**不为解锁刷写任何分区镜像**，也不需要 9008（edl）模式。解锁写入的标志存在安全存储 RPMB 的 `'BTMK'` 中，重启后持久保持。
5. **版权说明**：`bl_unlock/` 下的解锁方法与代码为原创研究代码（MIT 许可）。`temp_root/` 与 `temp_root/payload/` 为 `minimax m4` 贡献的临时 Root 工具包，其中包含该提权方法运行所必需的厂商原始应用文件（`com.vivo.contentcatcher` APK 归 vivo 所有），请自行判断是否下载与使用。

---

## ✅ 真机实测验证结果

测试设备：vivo X23（`model=V1809A`，`device=PD1809`，`product=sdm710`，`keymaster64` 安全补丁版本 `osPatchLevel=202105`）。

### 1. Bootloader（fastboot）模式实测回显
```text
$ fastboot getvar unlocked
unlocked: yes

$ fastboot oem device-info
(bootloader) Verity mode: true
(bootloader) Device unlocked: true
(bootloader) Device critical unlocked: true
(bootloader) Charger screen enabled: true
OKAY [  0.001s]

$ fastboot flashing get_unlock_ability
(bootloader) get_unlock_ability: 1
OKAY
```

### 2. Android 系统内部属性实测（恢复出厂后、多次普通重启后均保持）
```text
ro.boot.flash.locked          = 0          (未加锁)
ro.boot.vbmeta.device_state   = unlocked   (AVB 已解锁)
ro.boot.verifiedbootstate     = orange     (AVB 橙色状态)
sys.boot_completed            = 1          (正常开机完成)
```

> 完整的真机原始验证日志见 [`evidence/`](./evidence/) 目录与 [`docs/VERIFICATION_LOGS.md`](./docs/VERIFICATION_LOGS.md)（为保护隐私，日志中的真实设备序列号已替换为 `REDACTED_SERIAL`）。

---

## 第一部分：BL 解锁（贡献者：`kimik3.2flash`）

### 解锁原理（简要四步）
1. **无损泄露安全芯片内存基址（不崩芯片）**：通过带 `KM_TAG_NO_AUTH_REQUIRED`（`0x700001f7`）的 HMAC 密钥导入与句柄编排，利用 RSA 导入 `0x10b` 越界写精确修改 HMAC 句柄内部长度字段 `D[0x230]=0x1200`（泄露长度 `n=576` 字节，特意控制在栈末尾保护页之下），再调用 `0x112`（完成运算）把栈上的函数返回地址拷回普通内存。从两个 LR（`+0x1cd0`、`+0x8e4`）交叉验证算出 `keymaster64` 的运行时真实基址 `base`，且芯片继续健康工作（`0x200` 健康检查返回 `0`）。
2. **自校准拿到任意写（`aw`）**：清理剩余 HMAC 句柄后，导入 EC 密钥并做固定的开/删句柄序列恢复确定堆几何，用“往自己内存格子写标记”的非崩溃自校准循环，精准找出被 `0x111` 溢出写（写到 `D[0x240] + D[0x250]`）控制的句柄与偏移 `X`。
3. **劫持分发表拿到任意读（`ar`）**：用 `aw` 把命令分发表 Table B 中 `0x10b` 的处理函数指针（`base + 0x2e038`）改为安全芯片自带的 16 字节读取函数（`base + 0xa200`），之后发 `0x10b` 即可读取任意内存地址。
4. **一次顺序跨度写改 5 个 GOT 指针 + 调原生官方命令读写**：用 `ar` 读出目标区间原值、只替换 5 个 GOT 槽（熔丝检查 `qsee_is_sw_fuse_blown` 在 `0x300e8`，4 个共享缓冲区注册/解注册包装函数在 `0x30158..0x30170`）为 `mov x0, xzr; ret`（`base + 0xba4c`），其它字节原样写回。然后调用 `keymaster64` **原生的** `0x202`（读）把 `'BTMK'` 4096 字节读出来备份，**只把 `+0xd` 和 `+0xe` 两个字节从 `0` 改成 `1`**（其余 4094 字节一字不动），调原生 `0x203`（写）写回，并换独立缓冲区用 `0x202` 重新读回校验（不一致会自动写回原件回滚）。正常重启后内存补丁自动消失，`'BTMK'` 解锁标志永久保留。

👉 **完整的中文原理剖析、反汇编细节、跨固件/跨机型参数标定指南与 13 条踩坑清单，请阅读：[《BL 解锁完整方法文档》](docs/BL_UNLOCK_METHOD_zh.md)**。

### 怎么运行 BL 工具

**前置条件**：手机处于 **root 环境**（可以用 Magisk / KernelSU 的 `su`，或者用本仓库第二部分 `temp_root/` 提供的临时 root），电脑上安装了 Google `platform-tools` 并确保 `adb` 在 `PATH` 环境变量里。

```bash
cd bl_unlock

# 1) 只读备份 'BTMK' 4096 字节（默认安全模式，绝不写分区）：
#    Magisk/KernelSU 用户用 --exec-mode su；用本仓库临时 root 的用户用 --exec-mode socket（或默认 auto 自动识别）
python run_vkm_tool.py --mode 1 --use-prebuilt --exec-mode su --no-clean-reboot

# 2) 执行解锁写入（只写 +0xd=1, +0xe=1，带回读验证和失败自动回滚；默认先干净重启保证堆状态稳定）：
python run_vkm_tool.py --mode 2 --use-prebuilt --exec-mode su

# 3) 把解锁标志恢复回锁状态（+0xd=0, +0xe=0，通过 keymaster 原生接口写回，不是 fastboot oem lock）：
python run_vkm_tool.py --mode 3 --use-prebuilt --exec-mode su
```

参数说明：
- `--use-prebuilt`：直接使用仓库里已编译好的 ARM64 程序 `bl_unlock/vkm_reusable`（不用装编译器）。去掉它则现场交叉编译（Linux/WSL 下可运行 `bash bl_unlock/build.sh`，需要 `aarch64-linux-gnu-gcc`）。
- 手机序列号在只连接一台设备时自动识别（多台设备时用 `--serial <序列号>` 指定）。
- 编译所需的 `libQSEEComAPI.so` 和 `libc.so` 已放在 `bl_unlock/devlibs/`。

---

## 第二部分：临时 Root 工具包（贡献者：`minimax m4`）

这是通过 `com.vivo.contentcatcher` 的 `CatcherService` 触发的**用户态临时 Root**，监听本机 `127.0.0.1:31337` 端口。
**特点：只要不重启手机，root 一直有效；每次手机重启后 root 会消失，需重新运行恢复脚本一次（无需刷机）。**

### 前置条件
- 电脑安装好 `adb`（`adb` 加入 `PATH`，或者把 `platform-tools` 文件夹放到 `temp_root/tools/platform-tools/`）。
- 手机已正常开机进入桌面，**USB 调试已开启**，数据线连接稳定；**建议不要设锁屏密码**（脚本会自动滑屏解锁，若设了密码请先手动解锁屏幕）。

### 使用方法（Windows PowerShell）
在仓库根目录下执行：
```powershell
# 一键恢复临时 root（自动识别连接的手机，约 30-90 秒）：
.	emp_root
estore-full-root.ps1

# 自检 root 通道与 su 域：
.	emp_root\check-root.ps1

# 执行 root 命令（u:r:su:s0 域，保持 SELinux Enforcing）：
.	emp_root\su.ps1 "id"

# 临时以 Permissive 模式执行单条命令后自动恢复：
.	emp_root\su.ps1 -Permissive "getenforce"
```

恢复成功的标志是输出类似：
```text
uid=0(root) gid=1000(system) ... context=u:r:su:s0
Enforcing
[OK] 完整 root 已恢复（su 域可用，SELinux=Enforcing）
```

更详细的排错说明见 [`temp_root/README.md`](./temp_root/README.md) 与 [`temp_root/FULL-ROOT-GUIDE-v2.md`](./temp_root/FULL-ROOT-GUIDE-v2.md)。

---

## 第三部分：BL 解锁后刷入第三方系统（GSI）踩坑与解决方案

vivo X23 解锁 BL 后，直接按常规 Treble 教程刷 GSI 会连续遇到多道厂商底层限制。我们已在真机上成功刷入并稳定启动 **LineageOS 18.1（Android 11）Vanilla GSI**（冷启动 ~45s，`sys.boot_completed=1`，0 崩溃，Wi-Fi / 基带 / 双摄 / 32 项传感器全正常），并将全流程遇到的关键问题与逆向解法完整整理在：

👉 **[《vivo X23（PD1809 / V1809A）刷入第三方系统（GSI）踩坑记录与完整解决方案》](docs/GSI_FLASHING_TROUBLESHOOTING_zh.md)**

核心踩坑速览：
1. **ABL 验签拒启 & `vbmeta` `flags=2/3` 必报 `Load Error`**：需 `fastboot flash avb_custom_key` 注入自定义 RSA-2048 公钥，并使用 **`flags=1`（`HASHTREE_DISABLED`）** 签名 `vbmeta`（不能用 `flags=2/3` 关闭顶层校验）。
2. **vivo 内核隐藏 PID 1 杀手导致 5 秒重启循环**：原厂 `4.9.112-perf+` 内核在 `emulation_proc_handler` 后埋有反第三方系统 Hook，会拦截 Android 10+ 两阶段 `init` 的第二次 `execve` 并触发 `Attempted to kill init!` Kernel Panic；需对 `Image` 精确打 5 条指令补丁（`0x1bc48` / `0x1bc50..54` / `0x1bf1c..20`）并清理 DTB 中 `/vendor` 的 `,avb` 标志。
3. **高通 Keymaster 3.0 校验 `boot.img` 头 `os_version` 导致卡开机动画**：必须把 `boot.img` 偏移 `0x2c` 处的 `os_version` 改为与目标 GSI 一致的 Android 版本与安全补丁日期（如 LineageOS 18.1 / 2024-01 为 `0x16000181`），否则 `keymaster@3.0` 报 `Configure failed` 导致 `system_server` 崩溃循环。
4. **`fastboot -w` 与 `vendor` 强制加密坑**：`userdata` 实际按 **F2FS** 挂载，不能用 `fastboot -w` 格成 ext4，需刷入干净 F2FS 镜像并移除 `vendor/etc/fstab.qcom` 中的 `forceencrypt=footer`。
5. **Recovery 调试与 Magisk 签名注意**：ABL 裁剪了 `fastboot boot` / `fastboot reboot recovery`，且自制 ADB Recovery 需修正 `init.rc` 中 `mkdir /dev/usb-ffs/adb` 顺序并签名；后续给 `boot.img` 打 Magisk 补丁后也必须重新使用 `avb_custom_key` 签名 AVB Hash Footer。

---

---

## 第四部分：裸机原生主线 Linux 7.4.0 服务器移植（脱离 Android / 非 chroot）

已将 vivo X23（`PD1809`，SDM670 / 8 GB RAM / 128 GB UFS 2.1）成功移植为**裸机原生主线 Linux `7.4.0` + Alpine Linux `3.25.1`（aarch64）高性能无头服务器**，实机完整点亮 **8 核硬件变频、7.4 GB 内存（开机仅占 ~110 MB）、114 GB UFS 2.1（`/` 4.9 GB + `/srv` 109 GB，`HS-G3` 读 `423 MB/s` / 写 `174 MB/s`）、18 路 `tsens` 温控降频、原生 Docker `29.10.2`（`overlay2` + `cgroups v2` + `nftables`）、WCN3990 双频 Wi-Fi（2.4 GHz + 5 GHz 80 MHz `wlan0`）、PM660 硬件充电直通 + FG Gen3 真实电量计（60% 锁直通防鼓包 / 45% 自动补电防饿死）、`chrony` 平滑校时、三星 `SOFEG04` 主线 DRM/MIPI-DSI 面板驱动（电源键短按真亮灭屏 + 0 mW 断电 + 180s 防烧屏），以及 Windows 11 免驱 USB 复合双通道（CDC-NCM 网卡 + CDC-ACM 应急串口 `ttyGS0` 同时在线）**。

👉 完整设备树、内核补丁、打包脚本与 9 大核心踩坑排障实录见：
- **[《vivo X23（PD1809 / V1809A）裸机原生主线 Linux 7.4.0 服务器移植与踩坑实录》](docs/MAINLINE_LINUX_74_PORTING_zh.md)**
- 源码与脚本目录：[`mainline-linux-7.4/`](mainline-linux-7.4/)

核心踩坑速览：
1. **ARM64 `text_offset=0x0` 被 2018 年版 ABL 静默拒载**：必须将 `Image` 头偏移 `0x08` 改回 **`0x80000`**。
2. **ABL 拒载主线 DTB 与空白 DTBO**：保留原厂 `boot` 外壳与 7 个附加 DTB 过 ABL 校验，通过 `arch/arm64/kernel/setup.c` 内嵌主线 `sdm670-vivo-x23.dtb` 并动态复制 ABL `/memory` 节点，配合 `CONFIG_INITRAMFS_FORCE=y` 接管引导。
3. **ABL Gzip 解析器拒载 `FLG=0x04`（`FEXTRA`）且不允许末尾补零**：打包脚本需在压缩前向 `Image` 末尾试探追加 `0..63` 个零字节，使 `gzip -9` 产出的流天然满足 **`FLG=0x00` 且长度 4 字节对齐**并紧贴 `0xd00dfeed`。
4. **24 MB TrustZone 保留区缺口与 SMMU Bypass**：原厂 `tz_mem` 延伸到 `0x8a700000`（比上游多 24 MB），另需保留 `secure_dsp_mem@9fd00000` 并开启 `arm_smmu.disable_bypass=0`、关闭 KASLR 与 EFI。
5. **128 GB UFS 与 8 核变频鸡生蛋死锁**：将 `phy-qcom-qmp-ufs.ko` 和 `icc-osm-l3.ko` 放进 initramfs 加载，瞬间识别全部 UFS 分区与双簇调频。
6. **WCN3990 双频 Wi-Fi 5 级打通**：补齐 `mss_pil`/`smp2p`/`aoss_qmp`/`pdc_reset`/`apss_shared` 节点，避开 TZ 冲突将 `rmtfs_mem` 放在空闲内存 `0x9b800000`，以**只读模式 `rmtfs -P -r`** 消除 40 秒 Modem DSP 崩溃，由内核 `qcom_pd_mapper` + `tqftpserv` 喂入 `wlanmdsp.mbn`，并在设备树加入 **`qcom,snoc-host-cap-8bit-quirk;`** 解决 `host capability request rejected: 1`。
7. **原生 Docker 29 与 USB 应急串口**：补齐 `nft_fib_ipv4`/`xt_MASQUERADE` 模块并开启 `net.ipv4.ip_forward=1`；使用 USB ConfigFS IAD 复合设备（`ncm.usb0` + `acm.ttyGS0`）实现网卡 SSH 与 `COM` 串口同时免驱在线，防止网络配崩失联。
8. **5 GHz Wi-Fi 射频供电轨与三星 SOFEG04 主线 DRM 亮灭屏**：将 `vreg_bob` / `vreg_l19a_3p3` / `vreg_l6a_1p3` 锁定至原厂工作电压（`3.52V` / `3.312V` / `1.304V`）并加载原厂 `bdwlan.bin`，9 ms 一次认证通过 5 GHz 80 MHz；移植主线 `panel-vivo-pd1809-sofeg04` + `CONFIG_DRM_MSM=m`，实现电源键短按真亮灭屏（亮屏显示 `tty1` 实时状态、灭屏彻底切断 `vddio/vci` 至 0 mW）。
9. **电源键防双闪与 SoC 调度/超频/刷机难度复盘**：`x23-pwrkeyd` 通过 `EVIOCGRAB` 独占电源键并配合 `tty1` 预渲染，彻底消除内核 VT 抢占导致的“先亮再黑再亮”闪烁；实测 SDM670 6+2 大小核 EAS 调度与 `1.71 / 2.00 GHz` 睿频全正常（OSM 硬件锁死无法 CPU 超频；`v21` 已修复主线 `ufs-qcom` 将 SDM670 误限 `HS_GEAR2` 的 Bug，解锁 **`HS_GEAR3` 直读 `423.3 MB/s` 翻倍提速**，并完整移植 18 路 `tsens` SoC 核心温区与 `step_wise` 自动温控降频）；并在文档第 8 章详细拆解了**为什么解锁 BL 后刷机依然这么麻烦**（明确区分了“状态位解锁固有边界”与“vivo 原厂 ABL / 4.9 内核反第三方暗桩 / 高通平台限制”的真实责任边界）。

---

## 目录结构

```text
├── README.md                  # 本说明（中文为主，署名与使用指南）
├── CREDITS.md                 # 贡献者详细署名
├── LICENSE                    # MIT 开源许可（原创代码部分）
├── bl_unlock/                 # BL 解锁源码、已编译程序、运行脚本与链接库（贡献者：kimik3.2flash）
│   ├── vkm_reusable.c         # 参数化解锁核心 C 源码
│   ├── vkm_reusable           # 已编译好的 ARM64 可执行程序
│   ├── run_vkm_tool.py        # 运行器（支持 Magisk su 与临时 root socket 双模式）
│   ├── simple_sh.py / build.sh / gen_vkm_header.py / vkm_req10b_tpl.h / km_unlock_v2.c
│   └── devlibs/               # libQSEEComAPI.so 与 libc.so（交叉链接用）
├── temp_root/                 # 临时 Root 脚本、payload 与说明文档（贡献者：minimax m4）
│   ├── restore-full-root.ps1 / redeploy.ps1 / check-root.ps1 / su.ps1 / root.ps1
│   └── payload/
├── docs/                      # 完整中文方法论文档、验证说明与第三方系统（GSI）刷机排障指南
│   ├── BL_UNLOCK_METHOD_zh.md
│   ├── GSI_FLASHING_TROUBLESHOOTING_zh.md
│   ├── MAINLINE_LINUX_74_PORTING_zh.md
│   └── VERIFICATION_LOGS.md
├── mainline-linux-7.4/        # 裸机原生主线 Linux 7.4.0 服务器移植源码（设备树、补丁、配置、打包脚本与 Alpine 脚本）
│   ├── dts/sdm670-vivo-x23.dts
│   ├── patches/0001-arm64-setup-embed-x23-dtb.patch
│   ├── config/server.fragment
│   ├── initramfs/init
│   ├── scripts/pack_x23_boot.py
│   └── alpine/
└── evidence/                  # 序列号脱敏后的真机验证日志 + 解锁前原始锁状态 BTMK 4096B 备份
```

---

## English Summary (for international readers)

**vivo X23 (`PD1809` / `V1809A`, SDM710) non-racing bootloader unlock & temporary root toolkit**, verified on real hardware (`unlocked: yes`, `Device unlocked: true`, `ro.boot.flash.locked=0`, `vbmeta.device_state=unlocked`, `verifiedbootstate=orange`).

- **Maintainer / Owner**: [sunlitcity](https://github.com/sunlitcity)
- **Temporary Root Toolkit Contributor**: **`minimax m4`** (`temp_root/`)
- **BL Unlock Method & Exploit Chain Contributor**: **`kimik3.2flash`** (`bl_unlock/`)

The BL unlock exploits three memory vulnerabilities inside the stock `keymaster64` TA (RSA import `0x10b` OOB write, EC `0x111` sequential OOB write, HMAC `0x112` stack over-read) to obtain live `base`, arbitrary read/write, patch 5 GOT entries in RAM (`qsee_is_sw_fuse_blown` + 4 shared-buffer wrappers → `mov x0, xzr; ret`), and invoke native `0x202`/`0x203` RPMB DeviceInfo commands to set only `+0xd`/`+0xe` to `1` (verified by fresh readback + auto-rollback, zero hardware fuses blown, no partition flashing).

Usage: see Part 1 (`bl_unlock/run_vkm_tool.py`), Part 2 (`temp_root/restore-full-root.ps1`), and Part 3 (`docs/GSI_FLASHING_TROUBLESHOOTING_zh.md`, covering verified LineageOS 18.1 GSI booting fixes: `avb_custom_key` + `flags=1` `vbmeta`, 5-instruction kernel `4.9.112-perf+` PID-1 kill-hook patch, Keymaster 3.0 `boot.img` `os_version` header alignment, F2FS `userdata` & `fstab.qcom` no-FDE) above. **Warning**: unlocking invalidates `/data` encryption keys (factory reset required on next Android boot). Never relock BL with non-stock images. Also includes Part 4 (docs/MAINLINE_LINUX_74_PORTING_zh.md & mainline-linux-7.4/): a verified bare-metal **Mainline Linux 7.4.0 + Alpine 3.25 headless server** port (8-core CPUFreq, 7.4 GB RAM, 114 GB UFS 2.1, native Docker 29 with overlay2/cgroups v2/nftables, WCN3990 dual-band Wi-Fi via mss_pil + read-only `rmtfs` + `tqftpserv` + qcom,snoc-host-cap-8bit-quirk, PM660 charging, and USB ConfigFS composite CDC-NCM Ethernet + CDC-ACM `ttyGS0` serial console). Use only on devices you own.

