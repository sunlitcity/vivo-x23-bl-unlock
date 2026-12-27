> **BL Unlock Contributor**: `kimik3.2flash` · **Maintainer**: [sunlitcity](https://github.com/sunlitcity)
>
> Device serial numbers in this document are redacted (`REDACTED_SERIAL`) for privacy.

# vivo Keymaster64 非竞态解锁 BL（`keymaster64` RAM 内原语 → 原生 `0x202`/`0x203` 读写 `'BTMK'` DeviceInfo）方法文档

> **验证状态声明**：本文所述方法已在 **vivo X23（PD1809 / V1809A，骁龙 SDM710，`keymaster64` TA `osPatchLevel=202105`）** 真机上完整实测打通：无损泄露 `keymaster64` 基址（芯片不崩、后续指令健康）→ 任意写 `aw` → 任意读 `ar` → RAM 内 GOT 绕过软件熔丝门禁与共享缓冲区注册检查 → 原生读取并 4096 字节完整备份 `'BTMK'` → 只改 `+0xd`、`+0xe` 两个字节写入并逐字节回读核验 → 重启进 fastboot 实测 `unlocked: yes`、`Device unlocked: true`。全程**无竞态、未写任何熔丝、未刷任何分区镜像、未用 9008/edl**。

---

## 0. 先回答核心问题：只能在这台手机上用吗？

**不是只能这一台物理手机用，但也不能不加区分地直接刷到所有 vivo 机型上。** 复用性分三档：

| 复用范围 | 能否直接复用 | 需要做什么 |
|---|---|---|
| **这台同一台机器**（已经解过一次，想备份/恢复回锁或演示） | **直接可用** | 用配套参数化工具 `bl_unlock/vkm_reusable` 选 Mode 1（只读备份）/ Mode 3（把 `+0xd/+0xe` 写回 `0` 恢复锁标志）/ Mode 2（重新写解锁标志）即可。 |
| **同型号、同固件/同 `keymaster64` 固件二进制**的其他 vivo X23（`PD1809`/`V1809A`，SDM710，`keymaster64` 与本文 ELF 哈希一致） | **几乎原样直接可用** | 代码内 `base` 是**每次运行时通过栈泄露实时获取**的，不受 PIE/ASLR 随机基址影响。只需重跑前干净重启机器（保证堆状态干净）并核对 `sbuf_tz_va` 等运行时参数。 |
| **不同型号或不同固件版本**（换固件版 X23、X27/S1/iQOO/其它 vivo，或其它高通 Keymaster 机型） | **方法与链式框架可移植，参数必须重新标定** | ① 确认目标 TA 里存在**同样的三个漏洞原语**与原生 `0x202`/`0x203`；② 确认该机 ABL 解锁标志**确实存放在 `'BTMK'` DeviceInfo**（而不是 UFS `devinfo` 分区或 `vivokeymaster` TA）；③ 重算全部 ELF 偏移（GOT、Table B、Table A、`ar` helper、`ret0` gadget、LR 代码偏移）；④ 重新标定泄露位置 `P_leak`、泄露长度 `leak_bits`、EC `aw` 堆偏移候选中心、`sbuf_tz_va`。**第 6 章给出了完整的移植与标定流程。** |

### 0.1 适用前提（跨机型复用前必须逐条满足的 5 个条件）
1. **目标命令处理 TA 是 `keymaster64`**（本方法通过 `/dev/qseecom` 加载 `keymaster64` 会话发 SMC 命令），并且实现 `0x202`（`READ_KM_DEVICE_STATE`）与 `0x203`（`WRITE_KM_DEVICE_STATE`）逻辑分区读写命令。部分 vivo 新机型解锁逻辑在 **`vivokeymaster`** 或 **`provisioning`/`devinfo` 直读分区** 里，那一套不直接适用。
2. 目标 ABL（Bootloader）的 `fastboot getvar unlocked` 与 `oem device-info` **读取的就是这份 `'BTMK'` DeviceInfo（`ANDROID-BOOT!` 头、`+0xd`/`+0xe` 标志）**。X23 已实测证明这一点（只改 `'BTMK'` 这两个字节后 fastboot 两个查询同时翻转）。
3. 目标 `keymaster64` TA 存在 **RSA 导入 `0x10b` 越界写**（`rsa_import` 中 `dst = B + X` 的 `mincopy`）。
4. 目标存在 **EC `0x111`（`UPDATE`）越界顺序写（`aw`）** 和 **`0x10b` 的 16 字节任意读函数（`ar` helper）**，或者你有其它等价任意读/写原语可以替换第 4 步之后的“读写后端”（后面改 GOT + 调原生 `0x202`/`0x203` 的部分只依赖“任意读 + 顺序任意写”，与前端漏洞解耦！）。
5. 目标可用 root shell 访问 `/dev/qseecom` 并能设置 `setenforce 0`（SELinux Permissive），能在 **BL 尚未解锁时的正常 Android 系统**里运行。⚠️ **不要在 BL 解锁后的第一次正常开机里去跑它**——BL 解锁会触发 `/data` 加密失效，手机会卡在 Recovery“解密失败”页进不了桌面！

---

## 1. 真机已验证的成果与证据锚点（原样记录，不夸大）

### 1.1 机型与固件指纹
- 设备：vivo X23，序列号 `REDACTED_SERIAL`，USB 正常系统产品名 `V1809A`（开发代号 `PD1809`），SoC SDM710（`androidboot.hardware=qcom`）。
- 安全芯片侧 TA：`keymaster64`，`qsee_log` 显示 `osVersion: 90000`、`osPatchLevel: 202105`。
- QSEECom ION 缓冲物理基址（本机）：`ion_phys_base = 0x9e800000`（大小 `0x41000`）。
  - NS 侧 `g_h` 句柄结构首指针 `*(u8**)g_h` 指向 ION 缓冲起始 `g_P`。
  - `g_sbuf = g_P + 0x2000`，`g_rbuf = g_P + 0x10000`（间距 `0xe000`）。
  - `g_sbuf` 对应的 **TA 侧虚拟地址（TZ VA）** 为 `0x9e802000`（`sbuf_tz_va`），与 `g_rbuf` 的 TZ VA `0x9e810000` 相距同为 `0xe000`。这些地址在泄露的栈内存里也能交叉验证（泄露 `rbuf+0x78` 处即 `0x9e802000`）。

### 1.2 fastboot 实测原样输出（解锁生效）
执行 `adb reboot bootloader` 干净重启进 fastboot（清掉全部内存补丁，只留下持久化在 `'BTMK'` 里的两个字节），实测：

```text
$ fastboot -s REDACTED_SERIAL getvar unlocked
unlocked: yes
Finished. Total time: 0.001s

$ fastboot -s REDACTED_SERIAL oem device-info
(bootloader) Verity mode: true
(bootloader) Device unlocked: true
(bootloader) Device critical unlocked: true
(bootloader) Charger screen enabled: true
OKAY [  0.001s]
```

随后由用户**手动按键断电重启进入 fastboot** 后再次复核：
- `fastboot getvar unlocked` → **`unlocked: yes`**
- `fastboot oem device-info` → **`Device unlocked: true`、`Device critical unlocked: true`**

这证明解锁标志真实写入 RPMB 持久化存储，**跨多次完整断电重启仍然保持**，不依赖 `keymaster64` 内存里的临时 GOT 补丁。完整日志保存于 `runs/stageB_final_verification_20261227_181836.log`。

### 1.3 真机 `'BTMK'` 原始 4096B 永久 PC 备份
- 永久备份文件：`research/btmk_4096_backup_REAL_20261227_181533.bin`（另有副本 `research/btmk_4096_backup_REAL_latest.bin`）
- 长度：**4096 字节**；SHA-256：`6bb408ee37b93e9e0a197e40150a8e71d86c9bc8ac69d1767d180094fe680743`
- 魔数：`ANDROID-BOOT!` 精确位于偏移 `0`（`0x00..0x0c` 共 13 字节）。
- 备份块内全部 15 个非零字节分布：
  - `[0x00 .. 0x0d)`（13B）：`'ANDROID-BOOT!'`
  - `[0x0d] = 0x00`、`[0x0e] = 0x00`（解锁前两个标志均为锁状态 `0`）
  - `[0x0f] = 0x01`（`Charger screen enabled: true`）
  - `[0x90] = 0x01`（保留字段，不动）
  - 其余 4081 个字节全部为 `0x00`。
- 第二次写解锁前的实时 `0x202` 读出块与上述 PC 备份**逐字节 100% 一致**（`live_orig_matches_pc_backup = 1`）。

### 1.4 写入精确性验证
- 写前只把 `live_orig[0x0d]`、`live_orig[0x0e]` 改为 `1`（`mod_diff_cnt = 2`，`mod_diff_only_de = 1`）。
- 写入返回 `QSEECom ret = 0`，`qsee_log` 显示 `WRITE_KM_DEVICE_STATE done with ret: 0`。
- 换全新独立缓冲区再次调原生 `0x202` 回读 RPMB：`verify_byte_0d = 1`、`verify_byte_0e = 1`、`verify_byte_0f = 1`、`verify_byte_90 = 1`，与原始块比较差异字节数严格为 2，PC 端独立复核差异下标恰为 `['0xd', '0xe']`。

### 1.5 恢复出厂后补测的最终持久性验证（已全部实测通过）
解锁标志写入后第一次启动 Android 曾因 `/data` 加密上下文失效进入 Recovery 的“解密失败”页面（属预期解锁副作用）。在机主完成**恢复出厂设置、重新打开 USB 调试**后，于 `2026-12-27 18:51` 完成了**全部正常启动与持久性复测**（完整日志：`runs/verify_after_factory_reset_20261227_185125.log`）：

1. **普通 `adb reboot` 回 Android（进正常桌面）**：
   - `sys.boot_completed = 1`，`adb` 自动恢复连接，`adb_enabled = 1`，`persist.sys.usb.config = adb`。
   - 启动属性实测：
     - **`ro.boot.flash.locked = 0`**（未加锁！）
     - **`ro.boot.vbmeta.device_state = unlocked`**（AVB 状态为解锁！）
     - **`ro.boot.verifiedbootstate = orange`**（AVB 橙色状态，对应解锁后可启动非官方/修改镜像的标准状态）
     - `ro.secure = 1`（Android 系统安全属性，非 BL 锁标志）
2. **从正常桌面执行干净 `adb reboot bootloader` 进 fastboot**：
   - `fastboot getvar unlocked` → **`unlocked: yes`**
   - `fastboot oem device-info` → **`Device unlocked: true`、`Device critical unlocked: true`**（`Verity mode: true` 为 dm-verity 模式字段，非锁状态）
   - `fastboot getvar secure` → `secure: yes`（这是高通硬件 secure boot 熔丝状态，物理熔丝从未改动，与 BL 解锁互不冲突）
3. **随后 `fastboot reboot` 再次正常启动回 Android**：
   - `boot_completed = True`，`adb` 自动恢复连接（`device` 状态，无需手动重新开 USB 调试）；
   - 属性保持 **`ro.boot.flash.locked = 0`、`ro.boot.vbmeta.device_state = unlocked`、`ro.boot.verifiedbootstate = orange`** 不变。

至此，从 BL bootloader 到 Android 内核启动参数再到 AVB 状态，三层均一致处于**已解锁**状态，且跨多次普通 `adb reboot` / `fastboot reboot` 持久保持。

> 仍然保留的客观提醒：BL 已解锁且 AVB 已处 `orange` 状态，但 vivo 固件在具体刷写/启动第三方镜像时是否有额外签名检查未做全面刷机实测，刷机仍建议使用与 X23（PD1809/V1809A）严格匹配的包并事先备份原厂 `boot`/`vbmeta`。

---

## 2. 核心原理

### 2.1 为什么不直接硬改 UFS `devinfo`，而走原生 `0x202`/`0x203`？
本机 ABL fastboot 查询的 DeviceInfo 存放在 **`'BTMK'` 逻辑分区 LBA 0..7（8 个扇区 = 4096 字节）**，由 `keymaster64` TA 里的 `qsee_stor` 存储栈负责读写（反汇编调用 `0x1c770` 读、`0x1c8a8` 写）。直接走 TA **自带的原生命令 `0x202`/`0x203`** 有三大好处：
1. RPMB/存储鉴权、分区寻址、扇区加密由 TA 和 TZ `qsee_stor` 原生逻辑自己处理，完全不用外部碰存储密钥；
2. 一次固定读写整块 `0x1000`（4096B），写前在 PC/内存里准备好完整原块、只改目标字节，不会破坏同块其它字段；
3. 绕过它前面两道纯软件门禁（SW fuse 标志位检查、`ISharedBuffer` 缓冲区注册包装函数）只需在 **RAM 中临时改 5 个 GOT 函数指针** 指向一个现成的 `mov x0, xzr; ret` gadget——不写 `.text` 代码段，不改持久化代码，重启手机后 RAM 补丁自动清零，留下的只有 `'BTMK'` 里那两个字节的变化。

### 2.2 `'BTMK'` DeviceInfo（4096B）字段布局（本机实测）

| 字节偏移 | 长度 | 锁定时原值 | 含义 | 本方法是否修改 |
|---|---|---|---|---|
| `0x000` | 13 | `ANDROID-BOOT!` | 魔数，读回校验必须匹配 | 不改 |
| `0x00d` | 1 | `0x00` | `is_unlocked`（普通解锁标志） | 改为 `0x01` |
| `0x00e` | 1 | `0x00` | `is_unlock_critical`（关键分区解锁标志） | 改为 `0x01` |
| `0x00f` | 1 | `0x01` | `charger_screen_enabled` | 不改 |
| `0x090` | 1 | `0x01` | 其它特性标志位 | 不改 |

（跨固件/跨机型时 `0x0d`/`0x0e` 这两个偏移也应通过 ABL 反汇编二次核对，工具的 `FLAG_D`/`FLAG_E` 参数支持外部修改。）

### 2.3 原生 `0x202` / `0x203` 请求格式与两道门禁（反汇编实测精确结论）

> 注：早期静态分析报告 `research/subtz_stor_rpmb_va_report.txt` 中关于 `req+4`/`req+8` 字节序与 `< 0xfff` 的文字描述有误。以下结论均经过 `0x15040..0x154d0` 真实指令流与真机 `qsee_log` 实测验证。

请求头放在 `g_sbuf` 起始处，长度传 `clen = 0x40`（64 字节）：

| 请求偏移 | 类型/字节序 | 字段 | 要求 |
|---|---|---|---|
| `+0` | `u32` 小端 | 命令号 | `0x202` = `READ_KM_DEVICE_STATE`（读）；`0x203` = `WRITE_KM_DEVICE_STATE`（写） |
| `+4` | `u32` 小端 | `buf_ptr` | **TA 侧 32 位虚拟地址**（指令流 `bfi` 组装时高 32 位清零，故范围 `0..0xffffffff`）。指向的 4096 字节必须在 keymaster64 地址空间内已映射且可读/可写。 |
| `+8` | `u32` 小端 | `len_check` | **必须严格 `> 0xfff`**（`0x150ec: cmp w2, #0xfff; b.hi #0x151cc`）。传 `0x1000` 即可；传 `<= 0xfff` 会走错误分支返回 `-12`。实际固定搬运字节数为 `0x1000`。 |

- **响应状态码位置**：`0x202`/`0x203` 把执行结果写成 **4 字节大端状态值放在 `rsp` 的 `+8..+12`**（即 `g_rbuf + 8`），**不是 `rbuf[0..4]`**！成功时 `g_rbuf[8..11]` 全为 0（小端读作 `*(u32*)(g_rbuf+8) == 0`），且 `g_rbuf[0..4]` 仍保持你预填的 `0xAA` 不变——千万不要把 `rbuf[0]` 是 `0xAA` 当成失败。同时 `QSEECom_send_cmd` 的返回值 `ret` 应为 `0`，并与 `qsee_log` 中 `cmd_id=READ_KM_DEVICE_STATE done with ret: 0`（或 `WRITE_...`）一致。

**两道原生门禁**：
1. **软件熔丝（SW fuse）门禁**：`0x202`/`0x203` 入口先调 `0x1c9e0`。该函数在 `0x1ca10` 处先执行 `strb wzr, [sp, #4]`（把输出标志预清零为 `0`），随后调用 PLT `0x1a0` = `qsee_is_sw_fuse_blown(1, &flag, 1)`（对应 **GOT 槽 `base + 0x300e8`**）。锁机状态下 SW fuse 烧断返回 `1`，于是拒绝操作（正常系统里报 `-15`）。
   - **绕过**：把 `GOT[0x300e8]`（RAM 中的函数指针）临时改为 `base + 0xba4c`（指令为 `mov x0, xzr; ret`）。因为它直接返回 `0` 且不写 `flag`，而 `flag` 早已被调用者预清零，结果 fuse 状态变为“未熔断”且返回成功！
2. **共享缓冲区注册包装检查**：随后调用 `km_register_shared_buffer(buf_ptr, 0x1000)`（内部函数 `0x1bdec`）。实测直接把 QSEECom 会话已映射的 ION 地址（如 `0x9e830000` 或重叠的 `0x9e808000`）传给它，会被 QSEE/cmnlib 的 `ISharedBuffer` 拒绝，报 `ISharedBuffer_registerSharedBuffer returned = 1`、`km_register_shared_buffer:220:-1`。
   - **绕过**：把这条链上调用的 4 个 PLT 包装函数在 **GOT 里的函数指针** 也一并改为同一个 `mov x0, xzr; ret`（返回 `0`）：

| PLT 地址 | 函数名 | GOT 槽相对 `base` 偏移 |
|---|---|---|
| `0x280` | `qsee_register_shared_buffer` | `0x30158` |
| `0x290` | `qsee_prepare_shared_buf_for_secure_read` | `0x30160` |
| `0x2a0` | `qsee_deregister_shared_buffer` | `0x30168` |
| `0x2b0` | `qsee_prepare_shared_buf_for_nosecure_read` | `0x30170` |

这 4 个 GOT 槽在内存中是 **4 个紧挨着的连续 qword**（`0x30158`、`0x30160`、`0x30168`、`0x30170`），全部指向 `mov x0, xzr; ret` 后均返回 `0`，包装函数直接视为成功通过。随后原生 `0x202`/`0x203` 直接进入 `0x1c770` / `0x1c8a8` 执行真正的 `'BTMK'` LBA 0..7 存储读写。

---

## 3. 漏洞原语与链式组合（5 步全链路）

整条链全部在 **同一个 QSEECom `keymaster64` 会话进程（单个 ELF C 程序内）** 完成，无需重启，避免跨进程堆状态变化。

### 原语 A：`0x10b` RSA 导入越界写（写任意位置 144 字节）
- 位置：`rsa_import` 中 `0xe60c` 处调用 `mincopy`（`0x239c0`）。
- 几何关系：
  - 设目标 4096B 缓冲块（下称 `B` 块）起点为 `B`，句柄 `i` 的 `D` 对象（保存 keymaster 上下文结构）地址为 `VD_i`，令 **`P_i = VD_i - B`**。
  - 在 `0x10b` 导入请求模板的固定偏移 `X_OFF = 1077` 放 `u32` 小端 `X`，在 `X_OFF + 4` 放 `u32 0`，则导入代码算出 `X = u32(B+0x30) + u32(B+0x34)`，目的地址 **`dst = B + X`**，从请求的 `W_OFF = 1088` 偏移处拷贝 **`LW = 144` 字节** `W` 到 `dst`。
  - 令 `doff = X - P_i`，则 **`W[k]` 被写入到 `D_i` 的第 `doff + k` 字节**。
- 关键约束：写窗口 `doff .. doff+143` 必须只覆盖目标 `D_i` 内部的安全字段，不踩坏相邻堆块元数据或其它句柄的指针，否则 `free` 时会崩。实测安全窗口 **`doff = 0x1d0`**（`b = 0x1d0`，`W` 覆盖 `D` 的 `0x1d0..0x260` 字段区，正好覆盖下面要用的全部字段且不破坏指针结构）。

### 原语 B：EC `0x111`（`UPDATE`）溢出顺序任意写（`aw`）
- 触发点：命令 `0x111` → 内部 `0xf9e0` 处的函数指针 `ops[0x18]` → `0xfa68..0xfb20` 的 `mincopy` 分支。
- 命中 `aw` 分支需满足 `D` 中四个条件：
  1. `D[0x240]`（8 字节指针）`!= 0`；
  2. `(D[0x1dc] & ~1) == 2`（`u32` purpose 为 `2` 或 `3`，我们写 `3`）；
  3. `D[0x1f4] == 0`（`u32` digest 为 `0`，让它跳过 hash 更新分支直达 `0xfa68`）；
  4. `D[0x248]`（8 字节 `cap`）设为较大值 `0x100000`，`D[0x250]`（8 字节 `off`）设为 `0`。
- 效果：发 `0x111` 携带 `n` 字节 `data`，`mincopy` 会把 `data` 写到 **`D[0x240] + D[0x250]`**，然后把 **`D[0x250]` 累加 `n`**！
  - 给 `D[0x240]` 设 `ptr` 后第一次发 8 字节 → 写到 `ptr`；
  - 接着再发任意长度 → 写到 `ptr+8`、`ptr+8+n1`…… 形成**连续递增顺序写**（可写大跨度区间，只要每次内容把我们不想改的区间先用 `ar` 读出来原样填回）。

### 原语 C：`ar` 任意读（劫持 Table B `0x10b` 处理函数槽）
- Table B 命令表里 `cmd = 0x10b` 的表项位于 **`base + 0x2e030`**：偏移 `+0`（`0x2e030`）是 `u32 cmd = 0x10b`，偏移 `+8`（**`base + 0x2e038`**）是 `u64` 函数指针。
- 用 `aw` 把 **`AR_FN = base + 0xa200`** 写进 `base + 0x2e038` 后，每次向 TA 发送 `cmd = 0x10b`（长度 `0x40`）就会调用 `0xa200` 的 `ar` 读取函数。
- `ar` 的参数读取约定（`in_buf` 放在 `g_rbuf`）：
  - `in_buf + 0x208`（即 `rbuf + 0x208`）：存放要读取的 64 位目标地址 `T`；
  - `in_buf + 0x210`（即 `rbuf + 0x210`）：存放读取长度（我们固定传 `16`）；
  - 读取出的 16 字节结果被写到 **`g_sbuf + 0x14`**。
- 封装 `read_ar16(T, out16)`（已在 `bl_unlock/vkm_reusable.c` 实现）每次可从任意 TA 地址读 16 字节。**自验证技巧**：劫持完成后，直接用 `read_ar16` 去读 `SLOT_VA` 本身，读出的前 8 字节应当等于刚刚写进去的 `AR_FN_VA`——完全自洽，不需要硬编码某个 `.text` 地址的期望值。

---

## 4. 五步实战流程详解（与 `bl_unlock/vkm_reusable.c` 一一对应）

### Step 1：无损 HMAC `0x112` 栈泄露拿到 `base`（不崩芯片）
这是整条链最精巧的一步——用 HMAC 完成操作（`0x112`）里的栈缓冲区拷贝把栈上的返回地址拷进 `rbuf`，并严格控制拷贝长度停在栈顶保护页之下。

1. **导入一个 HMAC 密钥（`0x10b`）**：
   - `u32` 请求头：
     - `req[0] = 0x10b`（`cmd`）
     - `req[4] = 3`（**`key_format` 必须 `= 3`**，HMAC 原始密钥格式；写 `2` 会报 `Unsupported key import format in hmac_import` 返回 `-17`）
     - `req[8] = 0x40`（`tag_off`），`req[12] = 4`（`tag_count = 4`）
     - `req[16] = 0x100`（`keymat_off`），`req[20] = 124`（`keymat_len = 124`）
   - `req + 0x40` 处放 **4 个 tag 三元组**，每个 12 字节 `(u32 tag_id, u32 val, u32 extra=0)`：

     | tag_id（宏名） | val | 说明 |
     |---|---|---|
     | `0x10000002`（`TAG_ALGORITHM`） | `128` | HMAC 算法号 `128` |
     | `0x20000001`（`TAG_PURPOSE`） | `3` | purpose `3`（打开时用 `purpose=3`） |
     | `0x20000005`（`TAG_DIGEST`） | `4` | SHA-256 |
     | **`0x700001f7`（`KM_TAG_NO_AUTH_REQUIRED`）** | `1` | **关键 tag**：使 keyblob 写入 `noAuthRequired: 1`，`D[0x128]` 自动变成 `1`，免去鉴权绕过和第二发补丁！ |

   - 原始密钥 `req + 0x100` 处填 124 字节测试数据（`0x31 + (j % 47)`）。`clen = 0x17c` 发送 `0x10b` → `r0 = 0`，`rbuf+8` 处 `kbo = 0x20`，`rbuf+12` 处 `kbl = 0x207`（固定值）。**在下次 `send_raw` 覆盖 `rbuf` 前**立即把 keyblob 从 `g_rbuf + kbo` 拷出来。
2. **打开 12 个 HMAC 句柄（`0x10f`）**：对每个句柄：
   - `req[0]=0x10f, req[4]=3 (purpose), req[8]=0x20 (kb_off), req[12]=kbl (0x207), req[16]=toff, req[20]=1`（`toff = (0x20 + kbl + 7) & ~7`）；
   - keyblob 放 `req+0x20`，`toff` 处放一个 tag `(0x20000005, 4)`（DIGEST=4），`clen = toff + 12 + 0x40`；
   - 返回 `r0=0`，句柄 token 为 `g_rbuf+8` 的 `u64`。
3. **删除索引 `[6, 5]` 两个句柄**（顺序先 6 后 5，用 `0x113` abort，`clen=0x20` 返回 `rc=0`）：在堆上留出位置，使随后 `0x10b` 的 `B` 块与目标句柄 `7` 的 `D_7` 距离固定为 **`P_7 = 0xc30`**。
4. **发一次 `0x10b`（Shot A）写 `D_7` 字段**（模板 `REQ10B_TPL`，长度 `1234` 字节，`X_OFF=1077, W_OFF=1088`）：
   - `X = P_7 + 0x1d0 = 0xc30 + 0x1d0 = 0xe00`（写入 `X_OFF` 小端 `u32`，`X_OFF+4` 写 `0`）；
   - 144 字节 `wA` 全零，除了（对应 `ldoff = 0x1d0`）：
     - `wA + 0x0c`（落点 `D[0x1dc]`）写 `u32 2`（purpose = 2）
     - `wA + 0x24`（落点 `D[0x1f4]`）写 `u32 4`（digest = 4）
     - `wA + 0x60`（落点 `D[0x230]`）写 `u64 0x1200`（`keySize` 位长度字段 → `n = 0x1200 >> 3 = 0x240 = 576` 字节）
   - 把 `wA` 放 `W_OFF` 后发送 `send_raw(g_req10b, 1234, 0x2000, 0)`，确认 `ret == 0` 且 `r0 == 0`。
5. **发 `0x112` 触发栈拷贝**（`q[0]=0x112`（`u32`），`q+4` 放句柄 `toks[7]` 的 `u64`，`clen=0x40`）：
   - **为什么是 `D[0x230] = 0x1200`（576 字节）而不是更大的值**：实测 `n=0x800` 时栈拷贝越过当前栈映射末尾约 `0x180` 字节处（共拷到第 `0x3c0` 字节）撞未映射页触发 fault，TA 崩溃（`QSEECom_send_cmd` 返回 `-1`，`r11 = -1`）；改为 `0x1200`（576B）时停在栈上界之下 `0x180` 字节处，安全覆盖 `0xb0`、`0x130`、`0x218` 等全部 LR/指针槽位。
   - 成功后：`r11 = 0`、`r0 = 0`、`qsee_log` 打印 `output_length: 576` 与 `cmd_id=FINISH done with ret: 0`。
   - **立刻提取 `base`**（在发下一条命令覆盖 `g_rbuf` 之前）：
     - `LR1 = *(u64*)(g_rbuf + 0xb0)` = `base + 0x1cd0`
     - `LR2 = *(u64*)(g_rbuf + 0x130)` = `base + 0x8e4`
     - （额外交叉验证：本固件 `*(u64*)(g_rbuf + 0x218)` 为 `base` 字面指针）
     - 校验：`b1 = LR1 - 0x1cd0` 与 `b2 = LR2 - 0x8e4` **完全相等**，且 `b1` 页对齐（`b1 & 0xfff == 0`）、范围在 `0x100000 < b1 < 0x100000000`。实测三次成功基址样例：`0x49ee5000`、`0x3b6e5000`、`0x266e5000`、`0x5f4e5000`。
6. **清理剩余 HMAC 句柄并确认芯片健康**：
   - `0x112` 正常结束时**会自己关闭 `toks[7]`**，所以先把 `g_open[7]` 标记为 `0`（对已关闭 token 再发 `0x113` 只会多一条无害的 `close_hm_warn_idx7` 日志）；
   - 对其余还开着的 HMAC 句柄全部发 `0x113` 关闭（这步把堆块释放干净，恢复后续 EC 的堆几何！）；
   - 发 `0x200`（`GET_VERSION`）做健康检查，确认 `ret == 0` 且 `r0 == 0`（实测每次均健康存活）。

### Step 2 & 3：切换到 EC `aw` 并用“非崩溃标记写”自校准精确句柄与 `X`
1. **导入 EC 密钥（`0x10b`）**：`req[4] = 1`（EC key_format=1），`req[8]=0x40, req[12]=1, req[16]=0x80, req[20]=124`，tag `(0x10000002, 3)`（ALG = EC 3），`req+0x80` 放 124 字节原始结构（`u32 hdr[7] = {0x100,28,32,60,32,92,32}` + 3 段 32 字节公钥分量）。导入返回 `r0=0, kbl=0x207`。
2. **打开 12 个 EC 句柄（`0x10f`）**：`req[4]=3`（purpose），`tag_count=2`：
   - tag1 `(0x10000001, 3)`（`0x10000001` 在此固件 tag 名表中是 `INVALID`，会被忽略，沿用已验证模板格式）
   - tag2 `(0x20000005, 1)`（`DIGEST=1`）
   - 打开成功后 `abort113` 删除 `[6, 5]`（`[6,5]` 顺序）。这套“**关光剩余 HMAC → EC import → 12 EC open → abort `[6,5]`**”流程在仿真与真机上稳定把 `aw` 目标几何恢复到 **`i=7, X=0xce0`** 命中。
3. **非崩溃 `aw` 标记自校准（强烈推荐，零破坏寻找 `aw` 句柄）**：
   - 候选 `X` 列表：围绕中心 `{0xce0, 0x11e0, 0x16e0, 0x1be0, 0x20e0}` 生成（首中心半径 `0x200`、其余半径 `0x100`，步长 `0x10`，去重，最多 512 个候选）。
   - 选定标记内存位置：TA 侧地址 `marker_addr = sbuf_tz_va + 0x1000`（X23 上为 `0x9e802000 + 0x1000 = 0x9e803000`，正好对应 NS 自己的 `g_sbuf + 0x1000` 处内存）。
   - 对每个候选 `X`：
     1. 用 `fill_10b_aw(X, b=0x1d0, target_ptr=marker_addr)` 填好 `g_req10b` 并发一次 `0x10b`（把某个 `D` 的 `0x240..0x250` 字段设为指向标记地址的 `aw` 配置，**不碰任何代码指针或堆元数据**）；
     2. 把 NS `*(volatile u64*)(g_sbuf + 0x1000)` 清零并 `flush_range`；
     3. 遍历所有仍开着的句柄 `i`，向每个句柄发一次 `0x111`（8 字节载荷 `marker = 0xcafe000000000000ULL | i`）；
     4. 每次发完 `flush_range` 后检查 `g_sbuf + 0x1000` 处的 8 字节是否等于 `marker`：
        - **相等** → 立即锁定 `(hit_ec_i = i, hit_ec_X = X)`！既知道哪个句柄被武装成了 `aw`，也知道 `aw` 写的落点正好受本次 `X` 控制，后续可直接重设 `D[0x240]` 指向任意目标（这里 `hit_tok` 这次 `0x111` 已经把标记写到了我们自己的 `g_sbuf+0x1000`，后续重设 `D[0x240]` 即可精确改写目标位置）；
        - 若某句柄 `0x111` 返回 `r0 != 0`，说明本次 `0x10b` 恰好改到了该句柄的其它非关键字段导致它报错，将其标记为关闭跳过即可；
        - 若 `QSEECom_send_cmd` 传输层直接返回非 0（TA 崩），立即停止，绝不继续乱发。

### Step 4：劫持 `ar` 并用“顺序跨度写”一次改完 5 个 GOT 槽
1. **重设 `hit_ec` 句柄目标并 bootstrap `ar`**：
   - 用 `hit_ec_X` 再发一次 `fill_10b_aw(hit_ec_X, 0x1d0, target_ptr = SLOT_VA)`（`SLOT_VA = base + 0x2e038`），把 `hit_tok` 的 `D[0x240]` 设为 `SLOT_VA`、`D[0x250]` 重置为 `0`；
   - 用 `send_111(hit_tok, &AR_FN_VA, 8)` 把 `AR_FN_VA = base + 0xa200` 写入 `SLOT_VA`（Table B 的 `0x10b` 处理函数槽）。
   - ⚠️ **关键陷阱**：从这一刻起，`0x10b` 已经变成 `ar` 读函数了！**再调用 `fill_10b_aw` + 发 `0x10b` 都不会执行原 RSA 导入，也就无法再用 `0x10b` 重新武装 `D[0x240]`！**
2. **`ar` 自测与定位 `VD`**：
   - `read_ar16(SLOT_VA)` 读回前 8 字节验证等于 `AR_FN_VA`；
   - 通过 `read_ar16` 读取 **Table A**（`base + 0x2e8f0`，共 16 槽、每槽 **24 字节**：`slot+0` 为 `u64 tok`，`slot+16` 为 `u64 D*`），遍历找到 `tok == hit_tok` 的槽，读出 `vd_hit`。
3. **一次顺序跨度写同时改完 5 个 GOT 槽**：
   - 用 `ar` 读 `vd_hit + 0x240`（当前 `D[0x240]` 指针）与 `vd_hit + 0x250`（当前 `D[0x250]` 偏移，bootstrap 写完 8 字节后应为 `8`），算出 `cur_wr = D[0x240] + D[0x250]`（X23 实测恰为 `base + 0x2e040`）。
   - 目标终点设为 `span_end = base + 0x30178`（覆盖 `0x300e8` 与 `0x30158..0x30170` 全部 5 个 GOT 槽），跨度长度 `span_len = span_end - cur_wr`（X23 为 `0x2138` 字节 = 8504B，远小于 `hit` 句柄缓冲能力）。
   - 用 `read_ar16` 逐 16 字节把 `[cur_wr, span_end)` **完整原样读出**存入 `span_buf` → 复制到 `patch_buf` → 在 `patch_buf` 中**只替换这 5 个 GOT 槽对应的 8 字节为 `GADGET = base + 0xba4c`**，其它字节一律保持从设备原样读出的值！
   - 发一次 `send_111(hit_tok, patch_buf, span_len)` → 用 `ar` 回读 5 个 GOT 槽确认**全部等于 `GADGET`**，并抽查中间未改的相邻 GOT 槽（如 `0x300f0`）与 `span_buf` 完全一致（证明没有误伤相邻数据）。
   - 实测这一步 `big111_ret = 0`、`big111_r0 = 0`，相邻槽校验相等。

### Step 5：原生 `0x202` 备份 → （可选）`0x203` 精准写两字节 → 独立回读验证与自动回滚
1. **选择安全缓冲区 `buf_ptr`（最重要的防清零细节）**：
   - 因为工具里的 `send_raw()` 在每次发命令前会执行 `memset(g_sbuf, 0, 0x4000)`（把 `g_sbuf` 前 `0x4000` 字节，即 TZ `0x9e802000..0x9e806000` 全部清零！），**绝对不能把 `buf_ptr` 放在 `sbuf_tz_va + 0x4000` 以内**（否则写源会被清成全零，把 `'BTMK'` 写成全零块！）。
   - 安全区间：取相对 `g_sbuf` 偏移 **`0x5000`、`0x7000`、`0x9000`、`0xb000`**（对应 TZ `buf_ptr = sbuf_tz_va + off`，X23 为 `0x9e807000`、`0x9e809000`、`0x9e80b000`、`0x9e80d000`）。它们满足：
     - 完全高于 `0x4000` 清零区（`send_raw` 不会碰）；
     - 远低于 `g_rbuf`（NS 在 `+0xe000` 起，TZ `0x9e810000`），不会与响应缓冲重叠；
     - 完全落在已映射 QSEECom ION 窗口（`sbuf_tz_va .. sbuf_tz_va + 0x10000`）内，地址 `< 4GB` 满足 `u32 buf_ptr`。
   - NS 侧对应直接读写指针就是 **`g_sbuf + off`**。
2. **缓存一致性**：在 SMC 前对 `[nsp, 0x2000)` 调 `flush_range`（`dc civac` + `dsb ish`，把缓存写回物理 DDR 并失效缓存行）；SMC 返回后再次对 `[nsp, 0x2000)` 调 `flush_range` 再读 `nsp`（确保 NS CPU 读到的是 TZ DMA 刚写入的最新物理内存，而非脏缓存）。
3. **备份门禁**：先发一次 `0x202`（`buf_ptr = sbuf_tz_va + 0x5000`），检查 `ret == 0`、`u32(rbuf+8) == 0` 且读回块前 13 字节等于 `'ANDROID-BOOT!'`。立即保存到 `/data/local/tmp/vkm_btmk_backup.bin`。若模式为 Mode 1（纯备份），到此直接干净 `return 0` 退出（**RPMB 零写入**）。
4. **写入 + 独立回读 + 自动回滚**（Mode 2 解锁 / Mode 3 回锁）：
   - `mod4k` 复制 `live_orig`，只把 `flag_d`（`0x0d`）、`flag_e`（`0x0e`）两字节设为目标值（Mode 2 为 `1/1`，Mode 3 为 `0/0`）。先验证与 `live_orig` 差异严格为 2 处且就是这两个位置（若原本已经是目标值导致差异数为 0，直接报错退出，不重复写）。
   - 把 `mod4k` 拷到 `g_sbuf + 0x5000` 并刷缓存后发一次 `0x203`。
   - **换另一个干净偏移 `g_sbuf + 0x7000` 发 `0x202` 重新从 RPMB 读回**（避免同缓冲区假象）：
     - 必须 `+0xd == 1`、`+0xe == 1`，与 `live_orig` 差异恰为 2 处且只在这两字节，其它 4094 字节全部一致 → 判 `VKM_WRITE_VERIFIED_OK`；
     - 一旦不一致：**自动**把 `live_orig` 拷到第三个偏移 `0x9000` 发 `0x203` 回滚原文，再用第四个偏移 `0xb000` 发 `0x202` 回读验证已逐字节恢复原样，记录 `ROLLBACK_DONE`。
5. **干净退出**：C 的 `main_entry` 用 `return` 返回，`_start` 汇编执行系统调用 `94`（`exit`）退出进程。**绝不调用 `QSEECom_shutdown_app`**（实测在活会话上调用会导致 keymaster 异常），C 本身也绝不重启手机（重启交给 PC 端核验完证据后控制）。

---

## 5. 工具文件与真机操作指南

### 5.1 交付文件清单（均在 `<YOUR_REPO_DIR>\` 下）

| 路径 | 作用 | 状态 |
|---|---|---|
| `VIVO_keymaster_BL_unlock_reusable.md` | 本文档 | 已完成 |
| `bl_unlock/vkm_reusable.c` | 参数化通用 C 源码（Mode 1/2/3，GOT 偏移、`P_leak`、`sbuf_tz_va` 等全部支持运行时 KV 覆盖） | 已写好并交叉编译通过 |
| `bl_unlock/vkm_req10b_tpl.h` | 从 `km_unlock_v2.c` 自动提取的 1234B `REQ10B_TPL` 模板及 `X_OFF/W_OFF` 宏 | 自动生成 |
| `bl_unlock/gen_vkm_header.py` | 从 `km_unlock_v2.c` 重新生成 `vkm_req10b_tpl.h` 的脚本 | 可运行 |
| `bl_unlock/vkm_reusable` | 编译好的 ARM64 ELF 可执行文件 | 已编译（SHA-256 `fabbf9e8cdfbb32509c05640fb19efea64e4c950cb172a277e10ef13f321cf9e`） |
| `bl_unlock/run_vkm_tool.py` | PC 端一键编译、配置打包、推送执行、root base64 拉回文件并做 PC 端魔数/逐字节差异核验的脚本 | 已写好 |
| `research/btmk_4096_backup_REAL_20261227_181533.bin` | **解锁前原始真机 4096B 永久备份** | 已真机实测校验 |
| `run_stage_b_write_verify.py` / `km_oneboot_A2.c` | 真机实测 Stage A / Stage B 成功的历史脚本（完整单次实战过程参考） | 已真机验证成功 |

### 5.2 交叉编译方法（Windows 上通过 WSL `aarch64-linux-gnu-gcc`）
C 程序不依赖 bionic 头文件，直接链系统的 `libQSEEComAPI.so` 和 `libc.so`（`-nostdlib` + 自带 `_start` 汇编退出）：

```bash
wsl -e bash -lc "cd /mnt/c/Users/Administrator/Desktop/vivo && \
  aarch64-linux-gnu-gcc -nostdlib -fno-builtin -O2 -fno-stack-protector -Wno-unused-function \
  -Wl,--allow-shlib-undefined -Wl,--unresolved-symbols=ignore-all \
  -Wl,-dynamic-linker,/system/bin/linker64 \
  bl_unlock/vkm_reusable.c bl_unlock/devlibs/libQSEEComAPI.so bl_unlock/devlibs/libc.so \
  -o bl_unlock/vkm_reusable"
```

**编译注意事项（全是踩过的坑）**：
- **必须加 `-fno-builtin`**（且代码里的 `memcpy/memset` 用 `volatile` 字节指针循环实现）：否则 GCC `-O2` 会把你自己写的 `memcpy`/`memset` 循环“优化”成调用标准库 `memcpy/memset`，造成无 libc 链接环境下的死循环或调用未定义符号。
- `QSEECom_start_app` 的原型必须是 `int QSEECom_start_app(void **handle, const char *filepath, const char *app_name, u32 sb_size)`（返回 `int` 状态码 `0` 为成功，不是指针）。ION 缓冲区起点从句柄结构里取：`g_P = *(u8**)g_h; g_sbuf = g_P + 0x2000; g_rbuf = g_P + 0x10000;`。
- `adb push` 到手机后**必须 `chmod 755`** 才能执行。

### 5.3 运行时 KV 配置文件（不改代码即可适配新偏移）
工具启动时先使用内置的 **X23 已验证默认值**；如果手机存在 `/data/local/tmp/vkm_cfg.bin`，则按 KV 键值对覆盖对应参数（`MODE` 默认值 `1` 是**只读安全模式**，即使不传配置也绝不会写 RPMB）。

文件二进制格式（全小端）：
- 头部 8 字节：`u32 count`（键值对条数）+ `u32 magic`（固定 `0x564B4D31`，即 `'VKM1'`）
- 随后 `count` 条记录，每条 16 字节：`<u32 key_id, u32 reserved=0, u64 value>`

Python 打包函数（已内置于 `bl_unlock/run_vkm_tool.py`）：

```python
import struct
def pack_cfg(kv_dict, kv_map):
    items = [(kv_map[k], int(v)) for k, v in kv_dict.items()]
    out = bytearray(struct.pack('<II', len(items), 0x564B4D31))
    for k, v in items:
        out += struct.pack('<IIQ', k, 0, v & 0xFFFFFFFFFFFFFFFF)
    return bytes(out)
```

支持的 `key_id` 与 X23 默认值对照表：

| 名称 | `key_id` | X23 默认值 | 含义 |
|---|---|---|---|
| `MODE` | `1` | `1`（默认只读） | `1` = 只读备份 4096B；`2` = 把 `flag_d/flag_e` 写为 `1/1`；`3` = 把 `flag_d/flag_e` 写回 `0/0`（回锁标志） |
| `FLAG_D` | `2` | `0x0d` | `is_unlocked` 字节偏移 |
| `FLAG_E` | `3` | `0x0e` | `is_unlock_critical` 字节偏移 |
| `SBUF_TZ_VA` | `4` | `0x9e802000` | `g_sbuf` 在 TA 侧的虚拟地址（用于计算标记写地址与 `buf_ptr`） |
| `AR_FN_OFF` | `10` | `0xa200` | `ar` 读函数相对 `base` 偏移 |
| `SLOT_10B_OFF` | `11` | `0x2e038` | Table B 中 `0x10b` 表项处理函数指针的偏移 |
| `TABLE_A_OFF` | `12` | `0x2e8f0` | Table A 起始偏移（16 槽 × 24B） |
| `GOT_FUSE_OFF` | `13` | `0x300e8` | `qsee_is_sw_fuse_blown` 的 GOT 偏移 |
| `GOT_SHBUF_FIRST` | `14` | `0x30158` | 共享缓冲区注册包装函数第一个 GOT 偏移 |
| `GOT_SHBUF_CNT` | `15` | `4` | 从 `GOT_SHBUF_FIRST` 起连续覆盖的 GOT qword 个数（默认 4 个正好覆盖 `0x30158..0x30170`） |
| `GADGET_OFF` | `16` | `0xba4c` | `mov x0, xzr; ret` 指令相对 `base` 偏移（返回 `x0=0` 且不写参数指针） |
| `LR1_RBUF_OFF` | `20` | `0xb0` | 泄露结果中第 1 个 LR 距 `rbuf` 的字节偏移 |
| `LR1_CODE_OFF` | `21` | `0x1cd0` | 第 1 个 LR 相对 `base` 的代码偏移 |
| `LR2_RBUF_OFF` | `22` | `0x130` | 泄露结果中第 2 个 LR 距 `rbuf` 的字节偏移 |
| `LR2_CODE_OFF` | `23` | `0x8e4` | 第 2 个 LR 相对 `base` 的代码偏移 |
| `LEAK_HI` | `24` | `7` | 用于发 `0x112` 泄露的 HMAC 句柄下标 |
| `LEAK_P` | `25` | `0xc30` | 泄露用 `P_leak`（`D_{LEAK_HI} - B` 偏移） |
| `LEAK_DOFF` | `26` | `0x1d0` | 泄露写入窗口偏移 `doff`（工具会自动按 `0x1dc-ldoff` 等相对关系摆放 `wA` 字段，要求 `wA` 144B 能覆盖到 `0x230`） |
| `LEAK_BITS` | `27` | `0x1200` | 写入 `D[0x230]` 的位长度（`n = val >> 3` 字节泄露长度） |
| `HMAC_KLEN` | `28` | `124` | HMAC 导入密钥字节数（`kbl = klen + 0x18b = 0x207`） |

> 注意：`vkm_reusable` 的 EC `aw` 自校准中心列表目前内置为 `{0xce0, 0x11e0, 0x16e0, 0x1be0, 0x20e0}`（源码 `centers[5]`），如移植的机型堆几何差异很大，可在源码中修改 `centers` 数组后重新编译（1 秒钟的事）。

### 5.4 运行前提与一键命令

**运行前提（非常重要）**：
1. 手机必须能进入**正常 Android 系统**并且有 **`adb` + root shell**（本工作区通过 `simple_sh.SH()` 建立持久 root shell；在 BL 还没解锁的正常系统里运行）；
2. 手机 root shell 里能执行 `setenforce 0`（SELinux 临时切 Permissive，让 root 进程能访问 `/dev/qseecom` 与 `/sys/kernel/debug/ion`）；
3. 执行前**强烈建议干净重启一次**（`clean_reboot_and_root.py`，约 99 秒），保证 `keymaster64` 没被之前失败的尝试污染、堆状态干净。
   - 如果上一次运行在本步之前就干净退出了（返回码 10/11 前的非崩溃错误除外），`keymaster64` 一般仍然健康；但凡只要出现过 `QSEECom_send_cmd` 返回 `-1` 或 `keymaster64` 崩溃，**下一次测试前必须干净重启手机**，不要热重试（脏堆几何必错）。

**一键运行命令**：

```bash
# ① 纯只读备份（默认模式，安全不写 RPMB）：
#    自动 WSL 编译 -> clean_reboot_and_root -> push 二进制与配置 -> root 运行 -> 拉回 4096B 并做 PC 魔数校验与永久归档
python -u bl_unlock/run_vkm_tool.py --mode 1

# ② 解锁写入（写 +0xd=1, +0xe=1，带回读验证与失败自动回滚，C 程序不重启手机）：
python -u bl_unlock/run_vkm_tool.py --mode 2

# ③ 恢复原始锁标志（把 +0xd=0, +0xe=0 写回）：
python -u bl_unlock/run_vkm_tool.py --mode 3
```

**手动查看关键产出与日志（在 root `SH()` 会话里）**：
- `/data/local/tmp/vkm.out`：工具完整标准输出（含 `LIVE_BASE_LEAKED_OK`、`AR_ARBITRARY_READ_LIVE_OK`、`GOT_ALL_PATCHED_OK`、`verify_flag_d`、`VKM_WRITE_VERIFIED_OK` 等里程碑标记）。
- `/data/local/tmp/vkm_btmk_backup.bin`：本次从活设备 `0x202` 实时读出的 4096B 原始备份。
- `/data/local/tmp/vkm_verify_readback.bin`：写入后独立缓冲区回读验证通过的 4096B 块。
- `/data/local/tmp/vkm_status.txt`：`VKM_WRITE_VERIFIED_OK` 或 `ROLLBACK_DONE`。
- `/sys/kernel/debug/tzdbg/qsee_log`：安全芯片侧日志（root 下用 `timeout 4 cat ... | grep keymaster64 | tail -30` 查看；只看关键行，不要直接读满阻塞 ring buffer）。

**拉二进制文件的大坑（SELinux 权限）**：
工具以 root 身份在 `/data/local/tmp/` 创建的文件，在 `setenforce 0` 或 `ls` 模式下，**如果用 `adb exec-out cat /data/local/tmp/xxx.bin`（它由非 root 的 `shell` 用户执行）去拉，会被 SELinux 拒绝，返回一个 53 字节左右的 `"cat: ...: Permission denied"` 文本**——早期我们两次误把这个 53 字节文本当成了拉回来的二进制文件！
**正确做法**：在 `SH()` 的 **root shell** 里执行 `base64 /data/local/tmp/xxx.bin`，然后在 Python 里过滤标准 base64 字符集并 `base64.b64decode`（`bl_unlock/run_vkm_tool.py` 中的 `pull_root_b64()` 已经实现好）。

### 5.5 解锁后的验收与 `/data` 解密失败处理流程
当 `run_vkm_tool.py --mode 2` 在 PC 端报告 `VKM_WRITE_VERIFIED_OK`、PC 拉回 `verify_readback` 且差异索引严格只有 `[0xd, 0xe]` 后：

```bash
# 1) 干净重启进 bootloader（清掉内存补丁，只留持久化标志）
adb -s REDACTED_SERIAL reboot bootloader

# 2) fastboot 只读核验解锁状态（绝不跑 fastboot flashing unlock / oem unlock！）
fastboot -s REDACTED_SERIAL getvar unlocked        # 预期: unlocked: yes
fastboot -s REDACTED_SERIAL oem device-info        # 预期: Device unlocked: true, Device critical unlocked: true
```

**第一次启动 Android 进桌面前，几乎必然遇到 `/data` 解密失败**（屏幕显示“解密失败 / 您输入的密码正确无误，但您的数据已损坏 / 恢复手机出厂设置”）：
- 这是加密用户数据区密钥上下文失效的预期副作用，手机没有变砖，解锁状态也保持正常。
- 处理方式（**先征得机主明确同意清空 `/data` 个人数据**）：
  - 直接在手机屏幕上点“恢复手机出厂设置”，或
  - 手动进 fastboot 后从电脑执行只格式化数据分区的命令（**不擦除系统分区**）：
    `fastboot -s REDACTED_SERIAL format userdata`（视 fastboot 实现也可能需先 `fastboot -s REDACTED_SERIAL erase userdata` 再 `format userdata`，按目标 fastboot 支持的命令来），然后 `fastboot -s REDACTED_SERIAL reboot`。
- 进入全新桌面后，打开系统的“USB 调试”，即可补做最后的正常 `adb reboot` 持久性检查与 `getprop ro.boot.flash.locked` / `getprop ro.boot.vbmeta.device_state` 读取。

---

## 6. 跨固件 / 跨机型移植与标定指南（How to Port）

换固件版本或换型号时，按下面 4 步走，**不要盲猜堆偏移**。

### 6.1 静态反汇编核对（针对目标 `keymaster64` ELF）
用 IDA / Ghidra / capstone 分析从手机 `vendor` 分区提取的 `keymaster64` ELF（`research/keymaster.img` 或设备 `/vendor/firmware_mnt/image/keymaster64.b*`，注意区分带外层容器头的分区镜像与纯 ELF）：

1. **确认命令分发 Table B**：在 `.data` 找到按 `u32 cmd` + 对齐填充 + `u64 handler` 排列的命令分发表（本固件 stride 16 字节，`0x10b` 项 cmd 字段在 `base+0x2e030`，handler 指针在 `base+0x2e038`）。确认表中是否有 `0x202` 与 `0x203`（并记录其 handler 函数地址 `0x15040`/`0x152d4` 用于核对请求格式）。
2. **核对 `0x202`/`0x203` 请求字段与 fuse 调用**：反汇编 handler：
   - 核对 `buf_ptr` 读取位置（`req+4`）及是否 32 位截断；
   - 核对长度比较指令（本固件 `cmp w2, #0xfff; b.hi` 要求 `> 0xfff`）；
   - 找出它调用的 fuse 检查包装函数与 `ISharedBuffer` 注册包装链（本固件 `0x1bdec` 与 `0x1be78`），并在 `.rela.plt`（重定位类型 `1026` = `R_AARCH64_JUMP_SLOT`）中按符号名精确查出以下符号的 **GOT 槽偏移**（不要用死偏移！用重定位表按符号名查最稳）：
     - `qsee_is_sw_fuse_blown` → `GOT_FUSE_OFF`
     - `qsee_register_shared_buffer` → `GOT_SHBUF_FIRST`（核对其它三个 `prepare/deregister` 是否紧挨连续占满随后的 `cnt` 个 qword；若不连续且都在写入跨度内，可扩展代码中的槽位列表）
3. **找 `GADGET`（`mov x0, xzr; ret`）**：在 `.text` 可执行段搜索字节序列：
   - `00 00 80 d2 c0 03 5f d6`（`mov x0, xzr` 的 `d2800000` 编码）或 `e0 03 1f aa c0 03 5f d6`（`mov x0, xzr` 的 `aa1f03e0` `mov x0, xzr` 别名 `orr x0, xzr, xzr` 编码）。用 capstone 反汇编候选偏移确认第一条是 `mov x0, xzr` 第二条是 `ret`，且前面没有其他指令顺序执行会滑进来。本固件 `0xba4c` 已验证可用。
4. **核对三个原语偏移**：
   - **原语 A（`0x10b` RSA import OOB 写）**：找 `rsa_import` 里从请求 `+0x30/+0x34` 拼出偏移并 `mincopy` 的指令位置（本固件 `0xe60c`），确认目的地址 `dst` 与请求 `B` 的关系、模板 `REQ10B_TPL` 中 `X` 和 `W` 的偏移（不同 RSA 密钥长度/ASN.1 包装可能使 `keymat` 偏移变化，若固件 RSA keyblob 封装一致则 `REQ10B_TPL` 不变）。
   - **原语 B（`0x111` `aw` 顺序写）**：定位 `0x111` 处理函数 `0xf9e0` 中检查 `D[0x240]`、`(D[0x1dc] & ~1)`、`D[0x1f4]` 后调用 `mincopy` 的路径（本固件 `0xfa68..0xfb20`），确认 `D` 内 `0x240/0x248/0x250` 指针/长度偏移未变。
   - **原语 C（`ar` helper）**：找读取 `in_buf + 0x208`（源地址）与 `+0x210`（长度）并把数据拷到输出缓冲的 16 字节读取函数（本固件 `0xa200`）。定位 **Table A**（本固件 `0x2e8f0`，16 槽 × 24B，`tok` 在 `+0`、`D*` 在 `+16`）的位置。
5. **确认解锁标志存储位置**：交叉比对 ABL（`abl.img`）中 `getvar unlocked` / `oem device-info` 的字符串交叉引用。若 ABL 调用 `0x202`（读 keymaster DeviceInfo）且带 `ANDROID-BOOT!` 魔数解析 → 适用本方法；若 ABL 直接读 UFS `devinfo` 分区或调 `vivokeymaster` → **不要硬套 `'BTMK'` 写入**，否则改了也不解锁或损坏其它分区！

### 6.2 标定 `sbuf_tz_va` 与 `P_leak`（两个最关键的堆/映射参数）
1. **`sbuf_tz_va`**（`g_sbuf` 的 TA 虚拟地址）：
   - 方法 A：看内核 `dmesg` / `/sys/kernel/debug/tzdbg/log` 中 QSEECom 应用加载映射记录（记录里 `sbuf` 起始 TZ VA 与 `rbuf` TZ VA 相差 `0xe000`）。X23 为 `0x9e802000`。
   - 方法 B：在 Step 1 成功泄露栈数据后，在 `rbuf` 泄露段里搜索值（本固件泄露 `rbuf+0x78` 处即 `0x9e802000`，且 `rbuf+0x98` 为 `rbuf` TZ VA `0x9e810000`），交叉确认 `sbuf_tz_va`。
   - 确认 ION 映射窗口大小（通常至少 `0x10000` 字节）≥ `0xd000 + 0x1000`，确保我们选用的 `buf_ptr` 偏移（`0x5000..0xc000`）全部落在有效映射内。

2. **标定泄露位置 `P_leak`**（目标句柄 `D_{LEAK_HI}` 相对泄露写入 `B` 块的距离，X23 为 `0xc30`）：
   - **第一步（PC 端确定性计算，严禁 fork 风暴）**：
     - 用 `LEmu3` 仿真器**严格单实例串行**运行（一次只创建 1 个 `em`，用完立刻 `del em; gc.collect()`；**绝不要用 `multiprocessing.Pool` 并发 fork**——本工作区曾因此爆内存/卡死）。
     - 取干净 HMAC `D` 结构快照（参考 `runs/clean_hmac_D7.bin`），叠加 Shot A 的 144 字节 `wA` 覆盖后，按 `0x112` 内部“条件判断 → 输出长度计算 → `mincopy` 源地址/长度”的精确逻辑写一个小型代数约束筛选器（以前脚本 `bg_leak_exact_shortlist.py` 就是干这个的）；
     - 候选 `P` 先在 PC 端筛到少数几个短名单（通常个位数到几十个）。
   - **第二步（真机单发只读试探，每次用干净启动或只发非破坏性泄露）**：
     - 对短名单里的 `P_leak` 逐个在干净开机上试 Shot A + `0x112`（**只发 `0x112`，后面什么都不写**！若 `r11 == 0` 且 `rbuf` 中出现看起来像代码段 LR 的成对指针（相差固定偏移、低 20 位呈 `0xe5...` 等典型代码页内偏移），即找到正确 `P_leak` 与 `lr1/lr2` 代码偏移）。
     - **若某次试探导致 `keymaster64` 崩溃，必须先干净重启手机再试下一个候选**（TA 崩了之后 `/dev/qseecom` 会话和堆已经脏了，继续在同一 boot 里测出来的结果不可信）。

3. **确定安全的泄露长度 `LEAK_BITS`**：
   - 原则：覆盖两个 LR 槽位（本固件最远读 `rbuf + 0x130 + 8` 字节即可，甚至只需前 `0x140` 字节！）的同时，**不触及栈顶未映射保护页**。
   - X23 经验：栈拷贝允许的安全长度上界在 `0x3c0` 字节左右；我们取 `n = 0x240`（`LEAK_BITS = 0x1200`），既覆盖到 `0x218` 处的额外校验指针，又留足 `0x180` 字节栈顶余量，实测多次 100% 存活。如果其它机型栈帧布局更紧凑，可把 LR 槽位或长度微调到 `n = 0x200`（覆盖 `0x130` 即可）更安全。

4. **标定 EC `aw` 候选中心 `centers`**：
   - 在非崩溃自校准循环里，候选 `X` 范围可以开宽（反正标记写只写我们自己的 `g_sbuf+0x1000`，不会写坏指针）。如果默认的 5 个中心（覆盖 `0xce0±0x200` 到 `0x20e0±0x100`）没扫到，可在 `0x800..0x2400` 范围以 `0x10` 步长扫描，并更换 HMAC 关闭顺序或 EC 打开数量微调堆几何。

---

## 7. 血泪踩坑清单（每一条都是真机实测换来的教训，移植时先看一遍）

1. **覆盖 `0x10b` 槽之后，`0x10b` 就不能再当导入写用了**：很多失败源于劫持 Table B 后还想发 `0x10b` 重新武装 `D[0x240]`。解决：劫持前算好所有需求，用“一次连续顺序跨度写”把所有要改的 GOT 一次写完（本文 Step 4 单次跨度写就是为此设计的）。
2. **`send_raw` 会清零 `g_sbuf` 前 `0x4000` 字节**：`0x203` 写源若放在 `sbuf + 0x800` 会被 `send_raw` 清成全零 → **把 `'BTMK'` 写成全零块**！解决：`buf_ptr` 一律放在相对 `sbuf` 偏移 ≥ `0x5000` 处，并在 SMC 前后手动 `flush_range`。
3. **`0x202`/`0x203` 状态码在 `rbuf+8`，不在 `rbuf[0]`**：`rbuf[0]` 是预填的 `0xAA`（小端读出 `0xaaaaaaaa`）！判成功看 `QSEECom ret == 0` 且 `u32(rbuf+8) == 0`，并对照 `qsee_log` 的 `done with ret: 0`。
4. **`0x202` 的 `len` 字段比较方向是 `> 0xfff`（不是 `< 0x1000`）**：传 `0x1000` 才能走主逻辑；传 `0x100` 等小于 `0x1000` 的值会落入 `-12` 错误分支。且 `req+4` 的 `buf_ptr` 是**小端** `u32`（早期报告写大端是错的，`qsee_log` 里回显的地址与 `req+4` 小端完全对应）。
5. **泄露长度 `n` 不能超过栈映射剩余空间**：`D[0x230] = 0x4000`（`n = 0x800`）在真机上会拷到栈末尾第 `0x3c0` 字节时触发源地址读 fault，导致 `r11 = -1`、TA 死亡、`QSEECom_send_cmd` 返回 `-1`（`rbuf` 里虽然能看到部分已拷入的数据，但芯片已崩，后续命令全部失败）。所以必须设 `0x1200`（`n = 0x240`）。
6. **`0x112` 正常完成会自动关闭传入的 HMAC handle**：泄露成功后记得把该下标的 `g_open[]` 清为 `0`，避免清理阶段对已释放句柄再发 `0x113` 产生无意义的 `-31` 日志噪声（虽然实测不崩，但保持日志干净便于排障）。
7. **`aw` 位置写错时千万不要做盲目大跨度写入**：在非校准状态下乱写 `D[0x240]` 会把其它活动句柄的指针字段覆盖掉，随后 `0x111` 触发野指针写导致 immediate 崩溃。所以必须先做“指向自己 `g_sbuf` 标记格子的非崩溃 marker 自校准”确认 `i` 与 `X` 完全对应，再 bootstrap `ar`。
8. **`QSEECom_send_cmd` 返回 `-1` 的含义**：表示 TA 侧崩溃或 monitor 中止（而非普通应用层返回码），这时 `rbuf` 里可能有崩溃前拷贝的部分残留，**只能作为取证线索，绝不能作为正常成功结果继续后续写操作**。普通业务失败时 `QSEECom` 返回 `0` 而 `rbuf` 里写非零 `r0`。
9. **SELinux 下用 `adb exec-out cat` 拉 root 文件会拉到权限错误文本**：返回长度几十字节、内容以 `cat:` 开头时立刻检查文件大小和魔数，不要当真数据。统一走 root `SH()` + `base64`。
10. **编译陷阱**：
    - 不加 `-fno-builtin` / 不用 `volatile` 手写内存循环 → `memcpy`/`memset` 被 GCC 优化成自递归调用；
    - `QSEECom_start_app` 声明成返回 `void*` → `int` 返回值（0）被当成空指针判失败（`int sr = QSEECom_start_app(...)` 必须收 `int`）；
    - `adb push` 后忘了 `chmod 755` → `Permission denied`；
    - `pwsh` 环境变量 `PATH` 里没有 `adb` → 在 Python 里 `from simple_sh import ADB` 拿 `adb.exe` 完整路径（`fastboot.exe` 与 `adb.exe` 同目录）；
    - capstone 输出的立即数带 `#` 号（如 `'#0x1cd0'`），`int()` 前先 `.lstrip('#')`；
    - 用 Python 字符串替换改 C 代码时，字符串字面量里不能插进真实换行（用原始字符串 `r'''...'''` 或 `\\n`）；
    - 自写日志函数 `log_hex`/`log_dec` 统一格式为 `tag=0x...` / `tag=123` 带等号分隔，否则多行输出拼接起来分不出哪个数字属于哪个字段（本工作区早期 `log_sdec` 不带等号导致 `orig_202_ret0` 这种粘连日志）。
11. **PC 资源纪律**：`LEmu3` 模拟测试**严格串行单实例**（`del em; gc.collect()`），禁止 `mp.Pool` 并发 fork（会耗尽宿主机内存/卡死系统）。仿真结果只做筛选参考，**最终以真机实测为准**（用户明确要求真机结果）。
12. **绝对禁止调用的危险命令（熔丝/SFS/密钥毁灭类）**：
    - `0x201`：**烧物理熔丝**（不可逆毁机！）
    - `0x204`：写软件熔丝值（同样不可逆）
    - `0x209`、`0x20a`、`0x20b`、`0x20c`：安全文件存储（SFS）删除/写/GateKeeper 存储写（实测破坏性）
    - `0x10d`/`0x10e`（`deleteKey`/`clear`）、`0x115`/`0x116`、`0x1001..0x1004`、`0x10001..0x10004`：批量/强制清除密钥或配置
    - `0x208`：`req_rel_write`（SFS 写，且受 SW fuse 保护）
    - 任何时候**不写 `.text` 代码段**（RX 段只读），**不在活 keymaster 会话上调用 `QSEECom_shutdown_app`**，**不在手机没解锁前跑 9008/edl 刷写**，**不回锁（`fastboot oem lock`/`lock_vivo`）**（锁机状态一旦恢复但分区签名状态变动会导致直接变砖 9008）。
13. **解锁后数据加密与刷机风险**（写给实际操作者的最后提醒）：
    - 解锁标志写入 `'BTMK'` 后，`/data` 加密失效是**预期副作用**而非漏洞利用出错。不要反复重启指望“数据自己恢复”，原 `/data` 密钥已无法重建，只能按系统提示恢复出厂格式化（除非事先备份过个人数据）。
    - `unlocked: yes` 只代表 bootloader 锁状态位已开。若 vivo AVB / `dm-verity`（`Verity mode: true`）在启动阶段继续强制校验官方签名，刷入非官方镜像仍可能无法启动。刷机前先确认包兼容性，随时保留**回退官方完整 `boot` / `vbmeta` 分区**的能力。

---

## 附录 A：本固件（X23 `keymaster64`）偏移与地址速查表

| 符号/用途 | 相对 `base` 偏移 | 备注 |
|---|---|---|
| Step 1 LR1 代码位置 | `0x1cd0` | 泄露在 `rbuf+0xb0` |
| Step 1 LR2 代码位置 | `0x8e4` | 泄露在 `rbuf+0x130` |
| 栈上 `base` 字面指针位置 | `rbuf+0x218` | 额外交叉校验用 |
| `ar` 函数实现 `0xa200` | `0xa200` | 输入 `rbuf+0x208` 地址、`rbuf+0x210` 长度(16)，输出 `sbuf+0x14` |
| `mov x0, xzr; ret` gadget | `0xba4c` | 补丁 GOT 用，返回 0 |
| RSA import OOB `mincopy` 调用点 | `0xe60c` | `mincopy` 函数 `0x239c0` |
| EC `0x111` 处理与 `aw` 分支 | `0xf9e0` / `0xfa68` / `0xfb20` | `D[0x240]` 写指针、`D[0x248]` cap、`D[0x250]` offset |
| `hmac_finish` `0x112` 实现 | `0x13034` | 读 `D[0x230] >> 3` 字节做栈拷贝 |
| `0x202` 读 handler | `0x15040` | `cmd_id = READ_KM_DEVICE_STATE` |
| `0x203` 写 handler | `0x152d4` | `cmd_id = WRITE_KM_DEVICE_STATE` |
| `km_register_shared_buffer` | `0x1bdec` | 包装 `qsee_register_shared_buffer` 等 |
| SW fuse 检查包装 | `0x1c9e0`（调用点 `0x1ca10`） | `strb wzr, [sp, #4]` 预清零 flag |
| RPMB 读实现（TA 内） | `0x1c770` | `0x202` 最终调用，固定 `0x1000` 字节 |
| RPMB 写实现（TA 内） | `0x1c8a8` | `0x203` 最终调用 |
| Table B `0x10b` 表项 cmd / handler | `0x2e030` / `0x2e038` | handler 槽改为 `base+0xa200` 获得 `ar` |
| Table A 句柄表 | `0x2e8f0` | 16 槽 × 24B，`tok` 在 `+0`、`D*` 在 `+16` |
| GOT `qsee_is_sw_fuse_blown` | `0x300e8` | PLT `0x1a0` |
| GOT `qsee_register_shared_buffer` | `0x30158` | PLT `0x280` |
| GOT `qsee_prepare_shared_buf_for_secure_read` | `0x30160` | PLT `0x290` |
| GOT `qsee_deregister_shared_buffer` | `0x30168` | PLT `0x2a0` |
| GOT `qsee_prepare_shared_buf_for_nosecure_read` | `0x30170` | PLT `0x2b0` |

**几何与运行时参数速查**：
- `REQ10B_LEN = 1234`，`X_OFF = 1077`，`W_OFF = 1088`，`TILE_LW = 144`。
- HMAC 泄露：`P_leak = 0xc30`，`ldoff = 0x1d0`（`X = 0xe00`），`D[0x230] = 0x1200`（泄露 `0x240 = 576B`），句柄索引 `hi = 7`，预 abort `[6, 5]`。
- EC `aw`：Option B 后首次自校准命中 `i = 7`、`X = 0xce0`，`b = 0x1d0`。
- `sbuf_tz_va = 0x9e802000`；`aw` marker 格子 `marker_addr = sbuf_tz_va + 0x1000`（NS 对应 `g_sbuf + 0x1000`）。
- 原生 `0x202`/`0x203` 缓冲区 `buf_ptr`：`sbuf_tz_va + 0x5000 / 0x7000 / 0x9000 / 0xb000`（均避开 `send_raw` 的 `0x4000` 清零区及 `g_rbuf`）。
