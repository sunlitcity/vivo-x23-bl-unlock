# vivo X23（PD1809 / V1809A）裸机原生主线 Linux 7.4.0 服务器移植与踩坑实录

> **实机验证环境**：vivo X23 标准版（`PD1809` / `V1809A`，高通骁龙 670 / `sdm670`，8 GB LPDDR4X，128 GB 三星 UFS 2.1，WCN3990 双频 Wi-Fi，PM660 + PM660L PMIC）。  
> **最终形态**：**完全脱离 Android、非 chroot / proot**，真机裸金属启动 **主线 Linux `7.4.0` + Alpine Linux `3.25.1`（aarch64）** 无头高性能微型服务器——支持 8 核硬件调频、7.4 GB 可用内存、114 GB UFS 2.1 存储、原生 Docker `29.10.2`（`overlay2` + `cgroups v2` + `nftables`）、WCN3990 双频 Wi-Fi、PM660 充电管理，以及 **USB 复合设备（CDC-NCM 免驱网卡 + CDC-ACM 串口终端 `ttyGS0` 同时在线）**。

---

## 1. 硬件支持矩阵（真机实测）

| 子系统 | 状态 | 实测细节 |
| :--- | :--- | :--- |
| **SoC / 8 核 CPU 调频** | ✅ 正常 | 高通 SDM670（6×小核 `0.30–1.71 GHz` + 2×大核 `0.30–2.00 GHz`），`qcom-cpufreq-hw` + `icc-osm-l3`，`schedutil` 调度 |
| **内存** | ✅ 正常 | 8 GB 物理内存，系统可用 **`7.4 GB`**，开机仅占 ~110 MB（剩余 **> 7.0 GB**） |
| **128 GB UFS 2.1 闪存** | ✅ 正常 | 三星 `KM8V7001JM-B810`（1-lane），修复 `ufs-qcom.c` 后解锁 **`HS-G3`**，`/srv` `O_DIRECT` 顺序读 **`423.3 MB/s`**、顺序写 **`173.9 MB/s`**；`/`（`sda7` `4.9 GB`）+ `/srv`（`sda16` `109.0 GB`） |
| **USB 网卡 + 串口双通道** | ✅ 正常 | `a600000.dwc3` + ConfigFS IAD 复合设备：Windows 11 原生免驱同时识别 **`UsbNcm Host Device`**（`172.16.42.1` SSH，`1–2 ms` 延迟）与 **`USB 串行设备 (COMx)`**（`/dev/ttyGS0` `115200 8N1` 登录终端） |
| **WCN3990 双频 Wi-Fi** | ✅ 正常 | `remoteproc@4080000`（`qcom_q6v5_mss`）+ 内核 `qcom_pd_mapper` + 只读 `rmtfs -P -r` + `tqftpserv` + `ath10k_snoc`（启用 `qcom,snoc-host-cap-8bit-quirk`），实测支持 2.4G/5G 扫描与硬件加密 |
| **原生容器引擎 Docker** | ✅ 正常 | Docker `29.10.2` + Compose `5.8.1`，`overlay2`、`cgroups v2`、`nftables`、`seccomp`，数据根目录 `/srv/docker` |
| **充电直通 / 电量计 / 温控** | ✅ 正常 | `x23_pm660_ctrl.ko` 实现 **PM660 SMB2 硬件直通供电 + FG Gen3 真实电量计**（无感直读 `SoC%` / `VBAT` / `IBAT` / 电池温度）+ `pm660-rradc` 真实 USB 输入；18 路 `tsens` + PMIC 温控与 CPUFreq 降频联动（待机 **29–30°C**，整机待机功耗 **<0.9 W**） |
| **OLED 屏幕防烧屏** | ✅ 正常 | `simple-framebuffer@9c000000` 可输出早期控制台，开机脚本自动刷黑 `/dev/fb0`（AMOLED 全像素熄灭，降低功耗且防烧屏） |
| **蓝牙 / 相机 / 基带通话 / 音频** | ⏭️ 刻意省略 | 本次面向极致性能无头服务器，刻意不加载无关外设驱动以保持零额外开销 |

---

## 2. 移植全流程踩坑实录与根因解决方案（核心干货）

> 这一部分完整记录了从 `v1` 到 `v19b` 逐个攻克 vivo X23（2018 年老旧高通 ABL）与主线 Linux `7.4.0` 之间 **9 个最致命的坑**，可供所有同代高通 SDM670 / SDM710 / SDM845 机型移植主线 Linux 参考。

### 坑 1：ARM64 `text_offset = 0x0` 导致 ABL 静默拒载并在 ~4.9 秒弹回 Fastboot

- **现象**：编译出的主线 Linux `7.4.0` `Image.gz` 无论怎么精简配置、甚至把内核入口替换成死循环指令 `b .`（`0x14000000`），启动后只亮 4.9 秒 vivo Logo 就退回 Fastboot（完全没有跳转到内核入口）。而拿原厂 4.9 内核改 `b .` 却能永久卡住证明已成功跳转。
- **根因**：从 Linux 5.8 开始，ARM64 `Image` 文件头偏移 `0x08` 处的 `text_offset` 改为 `0x0`（要求 Bootloader 自行按 2 MB 对齐）。但 vivo X23 的 2018 年版 `LinuxLoader.efi`（ABL）明确拒绝 `text_offset == 0x0`（同时 `0x200000` 会把解包地址推高触发越界检查）。
- **解决方案**：打包 `Image` 前将偏移 `0x08` 处的 8 字节小端 `text_offset` 改为 **`0x80000`**（原厂 4.9 内核的值）。Linux `7.4.0` 的 `arch/arm64/kernel/pi/map_kernel.c` 原生兼容非 2 MB 对齐的 `pa_base`，改完后 `b .` 探针立刻卡死在 `stext`，证明 ABL 100% 跳转成功！详见 [`pack_x23_boot.py`](../mainline-linux-7.4/scripts/pack_x23_boot.py)。

---

### 坑 2：ABL 拒绝直接附加主线 DTB 与空白 DTBO（`ufdt apply overlay` 失败）

- **现象**：把主线 `sdm670-vivo-x23.dtb` 直接拼在 `Image.gz` 后，或者清空 `dtbo` 分区，ABL 在 `Device Tree update` / `ufdt apply overlay` 阶段直接报错回弹。此外上游 `sdm670.dtsi` 使用 `/memory@80000000`，而 ABL 只往 `/memory` 写物理内存条表。
- **解决方案（外壳透明兼容 + 内核自嵌 DTB 架构）**：
  1. **保留原厂 `dtbo` 分区不动**，外层 `boot.img` 完整沿用原厂头、**原厂 7 个附加 DTB** 与原厂 ramdisk 占位，只替换里面的 `Image.gz`，并重新计算 boot 头 SHA-1 与自定义 `avb_custom_key` RSA-2048 签名——ABL 校验与 Overlay 合并 100% 放行。
  2. **在 `arch/arm64/kernel/setup.c` 中通过 `.incbin` 将主线 `sdm670-vivo-x23.dtb` 直接嵌进内核 `.rodata`**，在 `setup_machine_fdt()` 调用 `early_init_dt_scan()` 之前，用 `libfdt` 从 ABL 传入的活体 FDT 里动态复制 `/memory` 的 `reg` 属性（完整 8 GB 内存分布）到我们的主线 DTB，再把主线 DTB 交给内核扫描！补丁见 [`0001-arm64-setup-embed-x23-dtb.patch`](../mainline-linux-7.4/patches/0001-arm64-setup-embed-x23-dtb.patch)。
  3. 开启 `CONFIG_INITRAMFS_FORCE=y` 和 `CONFIG_CMDLINE_FORCE=y`，强制忽略 ABL 传入的 Android 原厂 ramdisk 与 `console=null`，直通内置 BusyBox initramfs。

---

### 坑 3：极其隐蔽的 ABL Gzip 解析器 Bug——拒载 `FLG = 0x04`（`FEXTRA`）且不允许末尾补零

- **现象**：同样一份内核源码，某次编译（`v10`/`v12`/`v15`）秒开机，下次只改了 1 个配置（`v11`/`v13`/`v14`/`v16`/`v17`）却在 `start_kernel()` 之前直接弹回 Fastboot，且 `pstore/ramoops` 完全为空。
- **根因（二进制头逐字节对比破案）**：
  1. 最初打包脚本在 `Image.gz` 末尾补了 1–3 个 `0x00` 字节做 4 字节对齐，导致 ABL 解压完 gzip 流后紧接着读到 `0x000000d0` 而不是 DTB 魔数 `0xd00dfeed`，直接判定找不到附加 DTB。
  2. 随后改用 RFC 1952 标准 `FEXTRA`（Gzip 头第 4 字节 `FLG = 0x04`）在头部内部对齐，结果 **凡是 `FLG = 0x04` 的镜像 100% 回弹，凡是 `FLG = 0x00` 且长度天然 4 字节对齐的镜像 100% 秒开机**！vivo 2018 年版 ABL 的精简 gzip 头解析器根本没实现 `FEXTRA` 跳过逻辑。
- **解决方案**：在压缩前给原始 ARM64 `Image` 末尾试探追加 `0..63` 个零字节（ARM64 `Image` 头部记录了真实 `image_size`，末尾多余零字节无害），直到标准 `gzip.compress(..., compresslevel=9)` 产出的流**同时满足 `FLG == 0x00` 且 `len(img_gz) % 4 == 0`**，紧贴 `0xd00dfeed`。改完后从此 100% 一次点亮！

---

### 坑 4：上游 `sdm670.dtsi` 漏掉 24 MB TrustZone 保留区 + SMMU Bypass 与 KASLR 触发硬复位

- **现象**：ABL 成功跳转到内核后，早期初始化阶段触发 SoC 瞬间硬复位。
- **根因**：
  1. 上游 `sdm670.dtsi` 的 `tz_mem` 只保留了 `0x86200000` 长度 `0x2d00000`（到 `0x88f00000`），而 vivo X23 原厂 `boot_dtb_0.dts` 的 `removed_region@85fc0000` 长度高达 `0x4740000`（一直到 **`0x8a700000`**），足足多出 **24 MB 受 TZ 保护的内存**！主线内核一旦把它当普通 RAM 分配就会立刻触发 TZ/XPU 硬复位；此外还有 `secure_dsp_mem@9fd00000`（12 MB）也必须保留。
  2. Bootloader 启动时屏幕 `cont_splash` DMA 通道处于活跃状态，如果 `CONFIG_ARM_SMMU_DISABLE_BYPASS_BY_DEFAULT=y`，`arm-smmu` 探针一打开就会截断活跃流引发硬复位。
  3. 老旧 ABL 环境下关闭 `CONFIG_RANDOMIZE_BASE`（KASLR）与 `CONFIG_EFI` 可避免早期页表/重定位兼容问题。
- **解决方案**：在 [`sdm670-vivo-x23.dts`](../mainline-linux-7.4/dts/sdm670-vivo-x23.dts) 中用 `/delete-node/ &tz_mem;` 覆盖为精确匹配原厂范围的 `tz@86200000`（大小 `0x4500000`）与 `secure-dsp@9fd00000`（大小 `0xc00000`）；内核配置关闭 `CONFIG_ARM_SMMU_DISABLE_BYPASS_BY_DEFAULT`、`CONFIG_RANDOMIZE_BASE`、`CONFIG_EFI`，启动参数加入 `arm_smmu.disable_bypass=0 clk_ignore_unused pd_ignore_unused`。

---

### 坑 5：ABL 启动失败后的 `Load Error` 脏状态

- **现象**：只要某次 `fastboot continue` 启动失败退回 Fastboot，之后即便刷回 100% 已知正常的 `boot.img`，直接 `fastboot continue` 仍会报 `FAILED (remote: 'Failed to load image from partition: Load Error')`。
- **解决方案**：每次刷完 `boot` 准备引导前，先执行一次 `fastboot reboot bootloader` 重置 ABL 内部状态，等待重新上线后再执行 `fastboot continue`。

---

### 坑 6：128 GB UFS 闪存与 8 核调频在 initramfs 阶段的“鸡生蛋”死锁

- **现象**：内核启动成功且 USB 网卡 `ping 172.16.42.1` 通了，但 `/dev/sd*` 全空无法挂载 Alpine 根文件系统，且 CPU 调频 `policy0`/`policy6` 缺失。查看 `dmesg` 发现 `ufshcd-qcom` 和 `qcom-cpufreq-hw` 均处于 `deferred probe`。
- **根因**：`arm64` 默认配置将 `CONFIG_PHY_QCOM_QMP_UFS` 与 `CONFIG_INTERCONNECT_QCOM_OSM_L3` 编译为 `.ko` 模块，而 `.ko` 模块存在 UFS 硬盘的 `/lib/modules/` 里，形成了死锁；并且部分高通驱动（如 `CONFIG_QCOM_LMH`）若强行改为内置可能触碰受保护寄存器。
- **解决方案**：保持主内核最小且稳定，将 `icc-osm-l3.ko` 和 `phy-qcom-qmp-ufs.ko` 打包进 `initramfs/lib/modules/`，在 `/init` 中等核心总线就绪后 `insmod` 加载——8 核硬件变频（`1.71G / 2.00G`）和三星 128 GB UFS 全部分区（`/dev/sda7` system、`/dev/sda16` userdata、`/dev/sde9` boot）瞬间全部识别上线！

---

### 坑 7：WCN3990 双频 Wi-Fi（`wlan0`）的完整 5 级打通链路

在 SDM670 主线 Linux 上点亮高通 WCN3990 Wi-Fi 需要一整条精密的跨核协作链路，每少一环都会卡死：

1. **补齐 Hexagon Modem/WLAN 协处理器设备树节点**：上游 `sdm670.dtsi` 尚未包含 `mss_pil`（`remoteproc@4080000`），通过比对原厂 `boot_dtb_0.dts` 与 `sdm845.dtsi`，逐一核对确认 `tcsr_regs_1@1f60000`、`pdc_reset@b2e0000`、`aoss_reset@c2a0000`、`aoss_qmp@c300000`、`apss_shared@17990000`、`smp2p-mpss`、`glink-edge` 与 `mss_pil` 的寄存器与中断号完全一致，全部加入设备树（驱动保持 `=m` 模块化，零开机风险），并从只读挂载的原厂 `modem` 分区（`/dev/sde4`）提取 `mba.mbn`、`modem.mdt`、`modem.b00..b29`、`wlanmdsp.mbn` 放到 `/lib/firmware/`。
2. **避开 TZ 冲突安置 `rmtfs_mem` 共享内存**：上游 `sdm845.dtsi` 把 `rmtfs_mem` 放在 `0x88f00000`，但在 vivo X23 上该地址落在 `tz_mem` 内！核对 `/proc/iomem` 后改放在完全空闲的 32 位内存 **`0x9b800000`（大小 2 MB）**，指定 `qcom,client-id = <1>` 和 `qcom,vmid = <QCOM_SCM_VMID_MSS_MSA>`。
3. **解决 Modem DSP 启动 40 秒必崩（`fatal error`）**：Modem DSP 启动后若 40 秒内得不到 QMI `rmtfs` 响应就会主动崩溃重启。安装 Alpine 官方 `rmtfs` 并强制以**纯只读模式 `rmtfs -P -r`** 运行（只读原厂分区，绝不往 `modemst1`/`modemst2`/`fsg`/`fsc` 写任何字节，100% 保护基带安全），Modem 立刻稳定常驻！
4. **内核 `qcom_pd_mapper` + `tqftpserv` 喂入 `wlanmdsp.mbn`**：加载 Linux 7.4 自带的内核保护域映射模块 `qcom_pd_mapper`（原生已包含 `qcom,sdm670` 的 `mpss_wlan_pd` 映射表），同时运行 `tqftpserv` 响应 Modem 的 TFTP 请求，将 487 块（3.7 MB）`wlanmdsp.mbn` 传给 DSP，QRTR 上立刻出现 `Service 69 (ATH10k WLAN firmware service)`！
5. **修复 `ath10k_snoc` 报错 `host capability request rejected: 1`**：这是 WCN3990 旧版固件在主线上的经典兼容性问题，在设备树 `wifi@18800000` 节点下补上一行 **`qcom,snoc-host-cap-8bit-quirk;`**，重载 `ath10k_snoc` 后 **`wlan0` 瞬间点亮**，立刻扫到周边 21 个 2.4G/5G 热点！

---

### 坑 8：Alpine 3.25 上运行原生 Docker `29.10.2` 的 Netfilter 与转发坑

- **现象**：Docker 启动报错 `Extension MASQUERADE revision 0 not supported`、随后切到 `nftables` 后端又报 `table ip docker-bridges: No such file or directory` 和 `IPv4 forwarding is disabled`。
- **根因**：内核缺 `nft_fib` / `nft_fib_ipv4`（用于 `fib daddr type local` 规则）和 `xt_MASQUERADE`，且未开启 `net.ipv4.ip_forward = 1`。
- **解决方案**：编译并安装 `nft_fib.ko`、`nft_fib_ipv4.ko`、`xt_MASQUERADE.ko`、`xt_addrtype.ko`、`xt_conntrack.ko`、`xt_comment.ko` 写入 `/etc/modules`；`/etc/sysctl.d/99-server.conf` 开启 `net.ipv4.ip_forward = 1`；`/etc/docker/daemon.json` 配置 `"storage-driver": "overlay2"`、`"data-root": "/srv/docker"`、`"firewall-backend": "nftables"`、`"ip6tables": false`，并在 `/etc/conf.d/docker` 加入 `rc_need="localmount modules"`。配置后实测冷重启 Docker 全自动拉起且容器运行正常。

---

### 坑 9：USB 复合设备（CDC-NCM 网卡 + CDC-ACM 串口 `COM` 同时在线）与 BusyBox 软链陷阱

- **需求**：作为无头服务器，仅靠网络 SSH 万一防火墙或网络配崩会失联，必须增加 **USB 串口终端（`/dev/ttyGS0`）** 兜底。
- **坑点**：
  1. 早期开启了 `CONFIG_USB_ETH=y` / `CONFIG_USB_G_NCM=y` 单功能传统 Gadget，会抢先占用 `a600000.dwc3` UDC，导致 `configfs` 无法创建复合设备。
  2. 禁用传统 Gadget 切到 `configfs` 后，因为精简 `initramfs/bin/` 里漏建了 `head` 软链，`UDC=$(ls /sys/class/udc | head -n 1)` 静默返回空串，导致 USB 未绑定任何设备。
- **解决方案**：
  1. 关闭 `CONFIG_USB_G_NCM`/`CONFIG_USB_ETH`/`CONFIG_USB_G_SERIAL`，启用 `CONFIG_USB_CONFIGFS_NCM=y` + `CONFIG_USB_CONFIGFS_ACM=y`。
  2. 在 `initramfs/init` 中改用纯 POSIX Shell 通配符遍历 `/sys/class/udc/*`（零外部命令依赖），并配置标准 **IAD 复合设备类**（`bDeviceClass=0xef`, `bDeviceSubClass=0x02`, `bDeviceProtocol=0x01`），在 `configs/c.1/` 下同时挂载 `ncm.usb0` 和 `acm.ttyGS0`。
  3. 在 Alpine `/etc/inittab` 添加 `ttyGS0::respawn:/sbin/getty -L 115200 ttyGS0 vt100` 并将 `ttyGS0` 加入 `/etc/securetty`；同时 `initramfs` 救援模式也会在 `/dev/ttyGS0` 和 `172.16.42.1:23` 双通道提供应急 Shell。
  4. **实测结果**：插上数据线后 Windows 11 无需安装任何第三方驱动，自动同时识别出 **`UsbNcm Host Device`（网卡）** 和 **`USB 串行设备 (COMx)`（串口）**，串口助手 115200 波特率直接显示 `Welcome to Alpine Linux 3.25 / Kernel 7.4.0 on aarch64 (/dev/ttyGS0) / x23-server login:`！

---

## 3. 本目录开源文件说明

```text
mainline-linux-7.4/
├── dts/
│   └── sdm670-vivo-x23.dts                  # 完整主线 Linux 7.4 设备树（含 tz_mem/UFS/USB/WCN3990/MSS PIL/rmtfs/PM660）
├── patches/
│   └── 0001-arm64-setup-embed-x23-dtb.patch # arch/arm64/kernel/setup.c 内嵌 DTB + 动态拷贝 ABL /memory 补丁
├── config/
│   └── server.fragment                      # 主线 Linux 7.4 无头服务器 + Docker + SDM670 内核配置片段
├── initramfs/
│   └── init                                 # BusyBox initramfs：NCM+ACM USB 复合设备 + UFS/CPUFreq 模块加载 + 双救援 Shell
├── scripts/
│   └── pack_x23_boot.py                     # 通用打包签名脚本（text_offset=0x80000 + 纯 FLG=0x00 4B对齐 gzip + AVB RSA-2048）
└── alpine/
    ├── 10-usb-net.start                     # OpenRC usb0 静态 IP 配置脚本
    ├── 20-wifi-server.start                 # OpenRC 开机自动拉起充电/只读 rmtfs/tqftpserv/MSS/wlan0/OLED 防烧屏脚本
    ├── x23-wifi-connect                     # 一键配网脚本（x23-wifi-connect <SSID> <PASS>）
    ├── docker-daemon.json                   # Docker 29 overlay2 + nftables + /srv/docker 配置
    ├── 99-server.conf                       # sysctl IPv4 转发与内存调优
    └── modules                              # 开机自动加载的内核模块列表
```

---

## 4. 简要复现步骤

> **前提**：已完成本仓库第一部分 BL 解锁，并通过 `fastboot flash avb_custom_key` 刷入你自己的 RSA-2048 公钥及 `flags=1` 签名的 `vbmeta`（参见 [`GSI_FLASHING_TROUBLESHOOTING_zh.md`](./GSI_FLASHING_TROUBLESHOOTING_zh.md)），并完整备份了原厂分区。**严禁触碰 `xbl`/`abl`/`tz`/`keymaster`/`modemst*`/`fsg`/`fsc`/`persist`/`devinfo` 分区，严禁回锁 BL！**

1. **编译主线 Linux 7.4.0 内核与模块**：
   - 获取官方 Linux 7.4 源码，将 `dts/sdm670-vivo-x23.dts` 放入 `arch/arm64/boot/dts/qcom/`，先编译出 `sdm670-vivo-x23.dtb`。
   - 应用 `patches/0001-arm64-setup-embed-x23-dtb.patch`（将 `.incbin` 路径指向你编出的 `sdm670-vivo-x23.dtb`）。
   - 基于 `arm64 defconfig` 合并 `config/server.fragment`（指向你打好的 BusyBox `initramfs.cpio.gz`），交叉编译 `Image` 与 `modules`。
2. **打包并签名 `boot.img`**：
   ```bash
   python3 mainline-linux-7.4/scripts/pack_x23_boot.py \
       --template stock_or_signed_boot.img \
       --image build/arch/arm64/boot/Image \
       --key your_avb_custom_key.pem \
       --output boot_mainline_linux74.img
   ```
3. **构建 Alpine ARM64 根文件系统**：
   - 使用 `alpine-minirootfs`（aarch64）+ `qemu-aarch64` 安装 `openrc openssh docker docker-cli-compose wpa_supplicant iw iproute2 nftables iptables e2fsprogs e2fsprogs-extra rmtfs tqftpserv qrtr wireless-regdb`。
   - 运行 `make modules_install` 装入 `7.4.0` 模块，从上游 `linux-firmware` 放入 `ath10k/WCN3990/hw1.0/{board-2.bin,firmware-5.bin}`，放入 `alpine/` 下的启动脚本，并创建标记文件 `/etc/x23-linux-root`。
   - 制作 ext4 并用 `img2simg` 转为稀疏镜像 `system.sparse.img`。
4. **刷入与启动**：
   ```bash
   fastboot flash boot boot_mainline_linux74.img
   fastboot -S 256M flash system system.sparse.img
   fastboot reboot bootloader
   fastboot continue
   ```
5. **首次连接与收尾**：
   - Windows 11 自动识别 USB NCM 网卡（将电脑端配为 `172.16.42.2/24` 后 `ssh root@172.16.42.1`）及 USB 串口 `COMx`（115200 8N1 直接应急登录）。
   - 登录后从只读挂载的 `/dev/sde4`（`modem`）复制 `mba.mbn`、`modem.mdt`、`modem.b*`、`modem*.jsn`、`wlanmdsp.mbn` 到 `/lib/firmware/`。
   - 执行 `resize2fs /dev/sda7` 扩满 4.9 GB 根分区，将 `/dev/sda16`（`userdata`）格式化为 `ext4` 挂载到 `/srv` 并写入 `/etc/fstab`。
   - 执行 `x23-wifi-connect "你的WiFi" "密码"` 连上无线网，即可拔掉 USB 线独立运行！

---

## 5. 7×24 服务器进阶强化：硬件充电直通、AMOLED 真物理熄屏与系统打磨

面向长期插电、无人值守运行的小服务器场景，补充实现了以下硬件级与系统级增强（全部源码位于 [`mainline-linux-7.4/modules/x23_pm660_ctrl/`](../mainline-linux-7.4/modules/x23_pm660_ctrl/) 与 [`mainline-linux-7.4/alpine/`](../mainline-linux-7.4/alpine/)）：

### 5.1 PM660 硬件充电直通 + FG Gen3 真实硬件电量计（防鼓包且防饿死）

- **硬件直通机制**：vivo X23 搭载高通 PM660（SMB2）充电芯片，采用标准 Power-Path 架构（`USB 5V → Buck → VPH_PWR 主板母线 ←[BATFET]→ 电池`），实测 `CHGR_CFG2 (0x1051)` 的 `CHG_EN_SRC_BIT = 0`（允许软件命令控制）。通过内核模块 [`x23_pm660_ctrl.ko`](../mainline-linux-7.4/modules/x23_pm660_ctrl/x23_pm660_ctrl.c) 在 `/sys/kernel/x23_pm660/` 暴露安全可控的 sysfs 接口：
  - `charging_enable`（写 `0` 清除 `0x1042` 充电位，同时保持 `0x1340` USB 输入导通 → **USB 经 PM660 降压电路直接给主板 `VPH_PWR` 供电，BATFET 隔离电芯 0 mA 停充**，停电或峰值超限时硬件微秒级切回电池无缝充当内置 UPS）
  - `float_voltage_mv`（`3600..4400 mV`，按 `7.5 mV` 硬件步进写入 `0x1070`，默认锁在 `3950 mV` / 实效 `3945 mV`，硬件层面永不充过高压区）
  - `input_current_ma`（`300..2000 mA`，写入 `0x1370` + `0x1366`，识别到 `DCP/CDP` 独立充电头自动拉至 `1500 mA`，接电脑 `SDP` 保持安全 `500 mA`）
  - `usbin_suspend`（临时断开 USB 输入以主动放电把满电电池降到最佳存放区间，不断网、不影响 USB 网卡与 Wi-Fi）
- **关键实测发现：`VPH_PWR` 遮蔽问题与 PM660 Fuel Gauge Gen3 接入**：
  - 实测发现：硬件直通模式下，PM660 USB 降压模块会把主板母线 **`VPH_PWR` 固定稳在 `~4360 mV`**（1 秒瞬时断充实测：`VPH_PWR` 立刻跌至真实电池电压 **`4223 mV`**，压差 138 mV 且电池零充电，恰恰反证硬件直通 100% 隔离生效），因此单纯读取 `VPH_PWR` 会误以为电池一直满电，也看不透直通时被隔离的电芯真实状态。
  - 解决方案：从原厂 `dtbo_13.dts` 确认 PM660 内置标准 **`qcom,fg-gen3`** 电量计，且与充电器共用同一颗 `pmic@0`（USID 0）SPMI `regmap`。在 `x23_pm660_ctrl.ko` 中以纯只读方式接入两个外设：
    - `fg-batt-soc@4000`（`perph 0x0d/0x10`）：`0x4009` Monotonic SoC（`val * 100 / 255`）→ 暴露 `battery_soc`；
    - `fg-batt-info@4100`（`perph 0x0d/0x11`）：`0x41A0` 16-bit `VBATT`（`122070 nV/LSB`）、`0x41A2` 16-bit 有符号 `IBATT`（`488281 nA/LSB`，取负统一为正=充电/负=放电）、`0x4150` **12-bit** `BATT_TEMP`（`0.25 K/LSB`，注意需用 `0x0fff` 掩码，若误用 10-bit `0x3ff` 会切掉 `0x04b0 = 1200 → 26.85°C` 的 bit10！）→ 暴露 `battery_voltage_mv`、`battery_current_ma`、`battery_temp_mc` 与 `fg_status`。
  - 真机验证：直通态实时读得 `VBAT=4242 mV`、`IBAT≈+5 mA`（零充放静默）、`Temp=26.8°C`，`x23-charge discharge` 放电态实时读得 `VBAT=4172 mV`、`IBAT=-208 mA`（整机待机总功耗 **< 0.9 W**），同时 `x23-charge` 从 `pm660-rradc` 直接算出真实 USB 输入（`4941 mV / 55 mA`）。
- **防鼓包 + 防饿死双阈值守护策略（`x23-battery-guard`）**：
  - `x23-charge {status|bypass|on|full|discharge|float <mV>|limit <mA>}`：一键切换模式并查看真实电池与充电寄存器。
  - `x23-battery-guard`（每 60 秒轮询真实 `SOC%` + `VBAT`）：
    - **主动降电目标**：执行 `x23-charge discharge` 把满电电池放下来时，降至 **`≤ 60%`**（或 **`VBAT ≤ 3820 mV`**）自动恢复 USB 供电并锁死纯硬件直通；
    - **长期防饿死回血**：平时在 `46%–60%` 区间零充放锁死直通；若数月静态自放电跌至 **`≤ 45%`**（或 **`VBAT ≤ 3750 mV`**），自动短暂补电至 **`≥ 60%`**（或 **`≥ 3935 mV`**，芯片浮充硬封顶 `3945 mV`）后立即重新锁回纯直通——既防满电鼓包，又永不饿死电芯。

### 5.2 AMOLED 面板真·物理熄屏与电源键监听

- **问题原因**：vivo X23 的三星 AMOLED 面板（`mdss_dsi_pd1809_sofeg04`）运行在 DSI Command Mode（自带 GRAM 显存锁帧），无头服务器未加载 DRM 驱动时，仅清零 `/dev/fb0` 或按电源键无法让屏幕真正熄灭。
- **硬件定位与解法**：从原厂 `dtbo` 定位到该面板的专属硬件复位脚为 **`TLMM GPIO 8`**（`sde_dsi_active` / `sde_dsi_suspend`）。
  - [`x23-screen off`](../mainline-linux-7.4/alpine/x23-screen)：直接通过标准 Linux `/dev/gpiochip2` `GPIO_V2_GET_LINE_IOCTL` 将 `TLMM GPIO 8` 拉低（`out low`），使三星 AMOLED 驱动 IC 立即进入硬件复位熄屏（0 功耗、100% 纯黑、彻底防烧屏），并在开机脚本中自动执行。
  - [`x23-pwrkeyd`](../mainline-linux-7.4/alpine/x23-pwrkeyd)：零 CPU 占用的阻塞式 `/dev/input/event0`（`pm8941_pwrkey`）监听守护进程——**短按（< 2.5s）立即触发 `x23-screen off` 物理熄屏**，**长按 4–7 秒触发安全 `sync && reboot` 优雅重启**。

### 5.3 其他服务器细节与隐藏 Bug 修复

1. **USB 网卡免配静态 IP（即插即用 DHCP）**：安装 `dnsmasq` 并严格限定仅监听 `usb0`（`port=0` 禁用 DNS、`dhcp-option=3` 与 `dhcp-option=6` 留空），插任意 Windows / Linux / macOS 电脑自动分配 `172.16.42.10..50` 且**绝不劫持宿主机默认网关与 DNS**。
2. **2 GB LZ4 ZRAM 内存压缩交换区**：启用内核内置 `/dev/zram0`（[`15-zram.start`](../mainline-linux-7.4/alpine/15-zram.start)），防止 Docker 突发内存峰值触发 OOM，同时零 UFS 写入磨损。
3. **只读 `rtc0` 与 `chrony` 毫秒级平滑校时**：启用 OpenRC `swclock` 作为断网兜底，并安装 **`chrony` + `tzdata`**（[`chrony.conf`](../mainline-linux-7.4/alpine/chrony.conf)，`Asia/Shanghai` 时区、接入阿里云/腾讯云/`cn.pool.ntp.org`、启用 `makestep 1.0 5` 与 `cmdport 0`），Wi-Fi 连上后几秒内即锁定亚微秒级精度（替代早期每小时一次的 `ntpd` cron）。
4. **长跑日志防爆盘与 UFS TRIM**：`rmtfs`/`tqftpserv` 静默输出，每日自动截断超过 5 MB 的 `docker.log`/`wpa.log`，每周对 `/` 和 `/srv` 执行 `fstrim` 保持 UFS 2.1 持久写速。
5. **一站式健康总览面板**：安装 [`x23-status`](../mainline-linux-7.4/alpine/x23-status) 并在 SSH / 串口登录时自动展示内核、CPU 频率、温控、内存/ZRAM、UFS 存储、直通供电状态、熄屏状态、双网卡与 Docker 运行概况。

---

## 6. 实机闭环修复：5 GHz Wi-Fi 满速连接与三星 SOFEG04 主线 DRM 亮灭屏驱动

在 7×24 服务器实机使用中，针对 **5 GHz Wi-Fi 认证超时** 和 **物理熄屏后电源键无法重新点亮屏幕** 两个核心痛点，定位到硬件级根因并完成了主线驱动移植与冷重启闭环验证：

### 6.1 WCN3990 5 GHz Wi-Fi 认证超时根因与硬件供电修复

- **故障现象**：2.4 GHz（2×2 MIMO 144.4 Mbps）工作正常，5 GHz 能扫描到 5180 MHz 信道且接收信号正常，但发 `send auth (try 1/3..3/3)` 每隔仅 10 ms 即无 ACK 超时失败。
- **硬件根因**：
  1. **5 GHz 射频功放（PA）严重欠压**：原厂安卓 `icnss` 驱动会主动调用 `regulator_set_voltage()` 将 `vdd-3.3-ch0`（`pm660_l19`）拉至 `3.312 V`、`vdd-1.3-rfa`（`pm660_l6`）拉至 `1.304 V`，且上游 Boost-Bypass 电源轨 `pm660l_bob` 原厂范围为 `3.312 V – 3.800 V`。而主线 `ath10k_snoc` 仅调用 `regulator_bulk_enable()` 并不主动调压，导致设备树下限配置使 `vreg_l19a_3p3` 长期停留在 **`3.000 V`**（欠压 312 mV）、`vreg_bob` 停留在 **`3.296 V`**（无 LDO 压差余量）、`vreg_l6a_1p3` 停留在 **`1.248 V`**。2.4 GHz 勉强可发包，但 5 GHz PA 无法正常发射。
  2. **校准文件优先级**：`/lib/firmware/ath10k/WCN3990/hw1.0/` 同时存在通用 `board-2.bin` 与原厂 `board.bin`（取自 `/dev/sde4` `modem` 分区 `image/bdwlan.bin`）时，`ath10k` 优先加载通用 `board-2.bin`。移除通用 `board-2.bin` 后可确保加载 vivo X23 原厂射频校准文件 `board.bin`。
- **修复方案**：
  - 在 [`sdm670-vivo-x23.dts`](../mainline-linux-7.4/dts/sdm670-vivo-x23.dts) 中锁定射频供电轨至原厂工作电压：
    - `vreg_bob`: `3504000 – 3800000 uV`（实测稳压 `3.520 V`，为 `ldo19` 提供充足压差余量）
    - `vreg_l19a_3p3`: `3312000 – 3312000 uV`（`3.312 V`）
    - `vreg_l6a_1p3`: `1304000 – 1304000 uV`（`1.304 V`）
  - 仅保留原厂 `bdwlan.bin` 作为 `/lib/firmware/ath10k/WCN3990/hw1.0/board.bin`。
- **实机验证**：冷重启后 20 秒内自动连上 5 GHz 80 MHz 频段（`5180 MHz`，`try 1/3` 仅 **9 ms 一次认证通过**，信号由 `-69 dBm` 提升至 `-60 dBm`，协商速率 `VHT-MCS 9 80MHz 390 Mbps`，公网 ping ~20 ms，无线 SSH 稳定流畅）。

### 6.2 三星 SOFEG04 主线 DRM/MIPI-DSI 面板驱动移植与电源键真亮灭屏

- **问题原因**：仅靠 `TLMM GPIO 8` 拉低复位虽然能实现 0 mW 物理熄屏，但没有主线 DRM/MIPI-DSI 驱动就无法在复位后重新下发三星面板初始化序列，因此按电源键无法再次点亮屏幕。
- **主线驱动移植**：
  - 从原厂 `dtbo`（`qcom,mdss_dsi_pd1809_sofeg04_1080p_cmd` / `qcom,dsi-display@25`）完整解析出三星 `SOFEG04`（1080×2340@60Hz、4-lane Command Mode、10-bit 大端 DCS `0x51` 背光 `0..1023`）的 443 字节开机初始化序列、114 字节关屏休眠序列、`TLMM GPIO 8` 复位时序、`TLMM GPIO 10` `mdp_vsync` TE 引脚及两路独立电源轨（`vddio = pm660_l11 1.800 V`、`vci = pm660l_l6 3.104 V`）。
  - 编写主线 DRM 面板驱动 [`panel-vivo-pd1809-sofeg04.c`](../mainline-linux-7.4/drivers/panel-vivo-pd1809-sofeg04.c)，并以模块形式启用 `CONFIG_DRM_MSM=m`（仅编译 DPU + DSI + 10nm PHY，见 [`x23_drm.fragment`](../mainline-linux-7.4/config/x23_drm.fragment)），保持内核启动零风险。
  - 在 `sofeg04_disable()` / `sofeg04_unprepare()` 中完整执行三星 `0x28` Display Off + `0x10` Sleep In → 拉低 `TLMM GPIO 8` → **彻底关断 `vddio (1.8V)` 和 `vci (3.1V)` 两路稳压器实现 0 mW 硬件断电**；唤醒时自动重新上电、执行硬件复位脉冲、发送 MIPI-DSI 初始化并恢复背光。
- **用户态联动**：
  - [`x23-screen`](../mainline-linux-7.4/alpine/x23-screen) 升级支持 `on [10..1023] | off | toggle | brightness <10..1023> | status`：亮屏时通过 `/sys/class/graphics/fb0/blank` 解除消隐、写入背光并自动在 `/dev/tty1` 渲染实时服务器仪表盘；灭屏写入 `4`（`FB_BLANK_POWERDOWN`）彻底断电至 0 mW。
  - [`x23-pwrkeyd`](../mainline-linux-7.4/alpine/x23-pwrkeyd) 升级为**短按（`< 2.5s`）真·亮灭屏切换**（亮屏后自带 **180 秒 OLED 防烧屏自动息屏保护**，手动再次短按立即熄屏），**长按（`4.0–7.5s`）安全 `sync && reboot`**。
- **实机验证**：冷重启自动加载 `dispcc-sdm845` / `panel-vivo-pd1809-sofeg04` / `msm`，`fb0` 自动接管为 `msm-kmsdrmfb`（`1080x2340`），开机自动息屏待机；多次执行 `x23-screen toggle` 验证关屏时 `ldo11` / `ldo6` 双轨 `disabled`，亮屏时双轨恢复且从三星面板 IC 硬件回读 `actual_brightness = 360/1023` 完全一致。
- **电源键亮屏“先亮一下 → 黑一下 → 再正常亮屏”排查与修复**：
  - **现象**：短按电源键唤醒时，屏幕先闪亮一下、立刻变黑、再重新亮起。
  - **根因**：内核虚拟终端驱动（VT `keyboard.c`）同样监听 `/dev/input/event0`（`pm8941_pwrkey`）。按下瞬间 VT 抢先执行 `unblank_screen()` 唤醒 `fb0`；约 0.15 秒后松手，`x23-pwrkeyd` 读取 `dpms` 发现已是 `On`，误判当前本就亮屏而执行 `x23-screen off`，导致两者互抢事件。
  - **修复**：在 `x23-pwrkeyd` 中对 `/dev/input/event0` 调用 `ioctl(..., EVIOCGRAB, 1)` 独占电源键输入事件（`event0` 仅含电源键，音量键位于独立设备 `event1`），并调整 `x23-screen on` 先在息屏状态下把实时状态仪表盘渲染入 `/dev/tty1`，再一次性解除消隐并设置背光，彻底消除双闪。


---

## 7. SDM670 大小核调度、睿频实测、超频限制与温控现状

### 7.1 实机调度与睿频验证（主线 Linux 7.4）

在真机上对 SoC 拓扑、EAS 能效调度、`qcom-cpufreq-hw` 硬件调频表及实际算力进行了完整压测：

| 项目 | 实机检测与实测结果 |
|---|---|
| **SoC 硬件身份** | `machine=SDM670`，`soc_id=336`，`revision=1.1`（6× Cortex-A55 `part=0x803` + 2× Cortex-A75 `part=0x802`） |
| **大小核权重与 EAS** | 小核 `cpu0..5` `capacity=522`，大核 `cpu6..7` `capacity=1024`；`sched_energy_aware=1`，`energy_model` 已同时注册大小核两个簇 |
| **硬件频率表（`schedutil`）** | 小核簇 `policy0`：`300 – 1708.8 MHz`（9 档）；大核簇 `policy6`：`300 – 1996.8 MHz`（10 档，`boost` 无隐藏更高档） |
| **单线程自动迁移** | 不绑核运行单线程 `sha256sum`，连续采样全部自动调度到 **大核 `cpu7` @ `1996 MHz`**，小核簇停留在 `748 MHz` |
| **8 核全核满载** | 8 线程并发压测稳定跑满 **`1708 MHz`（小核）/ `1996 MHz`（大核）**；停载 1.5 秒内平滑回落至 `748 / 825 MHz` |
| **大小核真实算力差** | 256 MB SHA-256 绑核对比：小核 `cpu0` **`43.8 MB/s`**（5.845s）vs 大核 `cpu6` **`79.2 MB/s`**（3.231s，**1.81×**） |
| **深度休眠与 L3** | PSCI OSI `cpuidle`（`WFI` + `cpu-sleep-0-0`）生效；`icc-osm-l3.ko` 负责 L3 缓存带宽/频率联动 |

### 7.2 为什么这颗 CPU 无法软件超频？

从高通骁龙 845 / 670 / 710 这代起，CPU 调频调压（DVFS）从内核移交给了硬件模块 **OSM（Operating State Manager）+ CPRh**：
- 开机早期由带硬件签名的 XBL / TrustZone 依据芯片出厂 Speed-Binning 熔丝，将合法频率-电压档位表（LUT）写入 OSM 硬件寄存器，随后通过 **TZ/XPU 硬件锁死写保护**。
- Linux 的 `qcom-cpufreq-hw` 驱动只能只读该表并写入档位索引（`0..9`），既无法修改 PLL 倍频也无法手动加压，因此 `1.71 GHz / 2.00 GHz` 是这颗 SDM670 的硬上限（无论原厂安卓内核还是主线 Linux 均如此）。
- 服务器实战优化建议：低延迟负载可将 `scaling_governor` 切至 `performance` 消除调频爬坡延迟，关键单线程服务用 `taskset -c 6,7` 固定在大核，并配合被动铝片或小风扇保障长期满载不降频。

### 7.3 UFS 2.1 解锁 HS-G3 满速与全套 18 路 `tsens` 核心温控（`v21` 已实机落地）

1. **修复主线 Linux 7.4 `ufs-qcom.c` 将 SDM845/SDM670 误降档到 `HS_GEAR2` 的 Bug**：
   - **根因**：`drivers/ufs/host/ufs-qcom.c` 中 `ufs_qcom_freq_to_gear_speed()` 将 `core_clk_unipro = 150 MHz` 无条件映射为 `UFS_HS_G2`（面向新款 `hw_ver >= 4` 平台），而 SDM670/SDM845 的最高 `core_clk_unipro` 就是 `150 MHz`，导致 1 通道 UFS 2.1 每次调频都被压死在 `HS_GEAR2`（直读仅 `200–215 MB/s`）。
   - **修复**：应用 3 行补丁 [`0002-ufs-qcom-sdm845-sdm670-hsg3.patch`](../mainline-linux-7.4/patches/0002-ufs-qcom-sdm845-sdm670-hsg3.patch)（对 `host->hw_ver.major < 0x4` 将 `150 MHz` 映射回 `UFS_HS_G3`）。
   - **实测提升**：活跃读写时 `power_info/gear` 正常切入 **`HS_GEAR3`（`200 MHz` / `HS_RATE_B`）**，`/srv` 绕过缓存顺序直读（`O_DIRECT`）从 `200.3 MB/s` 暴涨至 **`423.3 MB/s`（+111% / 2.11×）**，顺序直写 `173.9 MB/s`，4K 随机读写 `6,293 / 10,836 IOPS`（`24.6 / 42.3 MB/s`）。
2. **接入 `tsens0`/`tsens1` 18 路全芯片温区与 `step_wise` 温控降频**：
   - 从原厂 DTB 完整移植 `tsens0@c263000`（13 路）与 `tsens1@c265000`（8 路），在 [`sdm670-vivo-x23.dts`](../mainline-linux-7.4/dts/sdm670-vivo-x23.dts) 为 8 颗 CPU 核心启用 `#cooling-cells = <2>` 并配置全部 16 路 SoC 温区（6 小核 `85°C` / 2 大核 `82°C` 平滑 `step_wise` 降频、`110°C` 临界保护，加上 GPU/DDR/WLAN/Modem DSP/AOSS 实时温度）+ 2 路 PMIC 温区。
   - 实机上线 `thermal_zone0..17` 与 `cooling_device0 (cpufreq-cpu0 0/8)`、`cooling_device1 (cpufreq-cpu6 0/9)`，待机大核/小核/DDR/Wi-Fi 实测 `29.5–31.4°C`，并已同步集成至 `x23-status` 实时仪表盘。

---

## 8. 深度复盘：为什么 vivo X23 解了 BL 锁后刷机依然这么麻烦？

很多折腾到这里的同学都会产生同一个疑问：**“刷 GSI 踩一堆坑、移植主线 Linux 又踩一堆坑，是不是因为 BL 锁没解彻底，或者解锁方式本身有问题？”**

先给明确结论：**不是 BL 解锁没解干净。** 仓库中 `kimik3.2flash` 的方案已经把 Bootloader（`unlocked: yes`、`Device critical unlocked: true`）、内核启动参数（`ro.boot.flash.locked=0`）与 AVB 状态（`unlocked / orange`）三层锁状态完整、持久、且不损物理熔丝地打开了——没有这套克制且可逆的解锁，后续所有 GSI 与裸机 Linux 移植根本无从谈起。

真正让 vivo X23 刷机异常折腾的，是**“解锁方式固有边界 + vivo 原厂魔改 + 高通平台安全架构 + 硬件主线缺口”**五层因素叠加的结果，其中**绝大多数坑即便官方给你“官解 BL”也一样躲不掉**：

| 阻碍类别 | 具体表现与踩坑点 | 是否属于 BL 解锁方式本身的问题？ |
|---|---|---|
| **1. 状态位解锁的固有边界** | 沿用原厂签名的 vivo ABL（`LinuxLoader.efi`），仅翻开持久化锁标志位，未替换/魔改 ABL 本体：<br>• `fastboot` 仍缺失 `fastboot boot`、`fastboot reboot recovery` 等调试命令；<br>• 仍需通过 `fastboot flash avb_custom_key` 注入自签名公钥，且 `vbmeta` 只能用 `flags=1`（不能用 `flags=2/3` 直接彻底关闭验签）；<br>• 解锁瞬间 `/data` 加密上下文失效，首次开机必然进入“解密失败”需清空恢复出厂。 | **部分相关（但属正常设计边界）**。<br>在不破坏物理熔丝、不替换高通签名链的前提下，保留原厂 ABL 是最安全、最可逆的路线；而 `/data` 加密失效是所有高通 FBE 机型解锁 BL 的标准行为。 |
| **2. vivo 原厂 ABL 的严苛解析器（主线最大拦路虎）** | 2018 年版 `LinuxLoader.efi` 存在多项硬编码假定：<br>• ARM64 `Image` 头 `text_offset` 必须是 `0x80000`（现代主线默认为 `0x0`，直接静默弹回 Fastboot）；<br>• 必须保留原厂 7 个附加 DTB 与 `dtbo` 匹配校验，外部替换 DTB 即拒载；<br>• Gzip 解析器拒载 `FLG=0x04 (FEXTRA)` 且不允许流尾补零，必须凑出天然 `FLG=0x00` 且 4 字节对齐紧贴 `0xd00dfeed`。 | **无关（纯粹是 vivo/高通老版 ABL 自身的限制）**。<br>就算官方官解 BL，这些启动器解析约束依然 100% 存在。 |
| **3. vivo 原厂 4.9 内核与安卓层的“反第三方”暗桩（GSI 最大拦路虎）** | • 原厂 `4.9.112-perf+` 内核埋有反第三方系统 Hook，拦截 Android 10+ 两阶段 `init` 触发 5 秒重启循环（需精准修补 5 条指令并去 `/vendor` 的 `,avb`）；<br>• 高通 Keymaster 3.0 强校验 `boot.img` 的 `os_version` 与补丁日期，不匹配即卡开机动画；<br>• `vendor` 强制 `forceencrypt=footer` 且 `userdata` 固定走 F2FS（不能用 `fastboot -w`）；<br>• 4.9 内核过于陈旧，与 Android 13+ ABI 脱节，可用第三方包极少。 | **无关（vivo 原厂内核防魔改 + 老旧 4.9 内核历史债务）**。<br>哪怕解锁状态完全开放，原厂内核自己就会杀掉非官方 `init`。 |
| **4. 高通 SDM670 平台硬件安全架构** | • TrustZone 保留内存比上游多出 24 MB 缺口，踩中直接硬重启；<br>• CPU 频率表由签名固件写入 OSM 并由 TZ 锁死，无法软件超频；<br>• WCN3990 Wi-Fi 深度耦合 Modem Hexagon DSP / QMI / RMTFS / PD-Mapper，且主线驱动不主动调压导致 5 GHz 功放欠压。 | **无关（高通 SoC 硬件安全隔离与闭源协处理器架构）**。 |
| **5. 专有外设缺少主线驱动** | 三星 `SOFEG04` AMOLED 面板、PM660 充电直通控制、`sdm670.dtsi` 缺失的 `tsens` 温控节点，均需从原厂 `dtbo`/寄存器逆向提取参数并手写驱动或设备树。 | **无关（冷门商业机型的 Linux 主线化常态）**。 |

**一句话总结**：
- **`kimik3.2flash` 的 BL 解锁方式本身非常干净、克制且安全**（零熔丝损伤、可逆回锁、全量备份与回读回滚），它**不是**刷机麻烦的罪魁祸首；
- 刷机之所以难，主要难在 **vivo 极其保守的原厂 ABL（裁剪命令 + 严苛验签与 gzip/DTB 校验）+ 原厂 4.9 内核里针对第三方 `init` 的暗桩 + 2018 年老平台的闭源高通固件生态**。好在经过这轮完整踩坑，无论是安卓 GSI 还是裸机主线 Linux 7.4，所有绕过方法、补丁脚本和驱动源码现已全部沉淀在本仓库中，后续复现不再需要重走弯路。
