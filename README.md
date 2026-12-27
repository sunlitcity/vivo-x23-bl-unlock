# vivo X23 (`PD1809` / `V1809A`) Bootloader Unlock & Temporary Root Toolkit

> Non-racing, deterministic **bootloader (BL) unlock** for vivo X23 achieved entirely in RAM on `keymaster64` — verified on a real device with `fastboot getvar unlocked` = **`unlocked: yes`** and `fastboot oem device-info` = **`Device unlocked: true`** — plus the complete **temporary root** toolkit used during research.

## Credits & Contributors

- **Repository Maintainer / Owner**: [yxd137396](https://github.com/yxd137396)
- **Temporary Root Toolkit Contributor**: **`minimax m4`**
- **BL Unlock Method & Exploit Chain Contributor**: **`kimik3.2flash`**

---

## ⚠️ Read Before Doing Anything (Risks)

1. **ONLY use on devices you own and are authorized to modify.**
2. **Unlocking BL changes `/data` encryption context.** On the first boot into Android after setting unlock flags, the phone typically boots into Recovery showing **“解密失败 / 数据已损坏 / 恢复出厂设置”** (`Decrypt failed`). **You must factory-reset userdata (`/data`) to boot into Android desktop.** All personal data on the phone is erased by that step.
3. **NEVER relock the bootloader (`fastboot flashing lock` / `oem lock`)** if you have custom, patched, or third-party images (`boot`, `system`, `vbmeta`, etc.) installed — doing so can cause a bootloop or hard brick.
4. This project does **NOT** touch hardware secure-boot fuses (`0x201`/`0x204` are never called), does **NOT** write to `.text`, does **NOT** flash any system partitions for BL unlock, and does **NOT** use `9008`/`edl` flashing.
5. License note: Files under `bl_unlock/` are original research code. Files under `temp_root/` and `temp_root/payload/` are the temporary root toolkit (credit: `minimax m4`) and include vendor helper files needed by that method — download/use at your own discretion.

---

## Verified Real-Device Results

Device: vivo X23 (`model=V1809A`, `device=PD1809`, `product=sdm710`, `keymaster64` `osPatchLevel=202105`).

### Bootloader (fastboot)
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

### Android userspace properties (after factory reset & multiple normal reboots)
```text
ro.boot.flash.locked          = 0
ro.boot.vbmeta.device_state   = unlocked
ro.boot.verifiedbootstate     = orange
sys.boot_completed            = 1
```

Full raw logs (serial number redacted) are in [`evidence/`](./evidence) and [`docs/VERIFICATION_LOGS.md`](./docs/VERIFICATION_LOGS.md).

---

## Part 1 — BL Unlock (Contributor: `kimik3.2flash`)

### How it works (overview)
1. **Non-crashing live `base` leak**: An HMAC key imported via `0x10b` with `KM_TAG_NO_AUTH_REQUIRED` (`0x700001f7`) is opened (`0x10f`), handles `[6,5]` aborted (`0x113`), and a precise `0x10b` out-of-bounds write sets `D[0x230]=0x1200` (`n=576` bytes, safely below the stack guard page) on handle `7`. Calling `0x112` (`hmac_finish`) copies stack LR pointers into `rbuf` **without crashing `keymaster64`** (`0x200` health check stays `0`). Two LR offsets (`+0x1cd0`, `+0x8e4`) cross-check to give live PIE `base`.
2. **`aw` arbitrary write (self-calibrated, non-crashing)**: Clean up HMAC handles, then EC import + 12 EC opens + abort `[6,5]` restores deterministic heap geometry. A marker-write self-calibration loop points `D[0x240]` at a harmless marker cell in our own mapped ION `sbuf` (`sbuf_tz_va + 0x1000`) and finds the exact `(handle, X)` pair that performs the `0x111` overflow write (`D[0x240] + D[0x250]`).
3. **`ar` arbitrary read**: Use `aw` to overwrite Table B's `0x10b` handler slot (`base + 0x2e038`) with the built-in 16-byte reader helper (`base + 0xa200`).
4. **5-GOT RAM patch in ONE sequential span write**: Patch ONLY these GOT pointers to a `mov x0, xzr; ret` gadget (`base + 0xba4c`), preserving every other byte by reading with `ar` first:
   - `qsee_is_sw_fuse_blown` (`base + 0x300e8`) → bypasses SW fuse gate (`-15`).
   - 4 shared-buffer wrapper PLT slots (`base + 0x30158, 0x30160, 0x30168, 0x30170`) → makes `ISharedBuffer` wrappers return success (`0`) so native DeviceInfo I/O can target our mapped buffer.
5. **Native `0x202` / `0x203` RPMB DeviceInfo I/O**: Call the TA's own `READ_KM_DEVICE_STATE` (`0x202`) and `WRITE_KM_DEVICE_STATE` (`0x203`) on logical `'BTMK'` LBA 0..7 (4096 bytes). Only `+0xd` and `+0xe` (`is_unlocked`, `is_unlock_critical`) are changed from `0` to `1`; every other byte is untouched and verified by a fresh `0x202` readback (with auto-rollback on mismatch). RAM GOT patches vanish on normal reboot while `'BTMK'` flags persist.

Full in-depth writeup, disassembly notes, cross-firmware porting guide, and 13 hard-earned pitfalls: **[`docs/BL_UNLOCK_METHOD_zh.md`](./docs/BL_UNLOCK_METHOD_zh.md)** (中文).

### Running the BL unlock / read-only backup tool

**Prerequisite**: A rooted Android environment on the target phone where you can run a native ARM64 ELF as root (either Magisk/KernelSU `su`, or the included `temp_root/` toolkit). `adb` must be in your PC's `PATH`.

```bash
cd bl_unlock

# 1) READ-ONLY backup of 'BTMK' 4096B (default safe mode — NEVER writes RPMB):
#    Works with Magisk `su` (--exec-mode su) or temporary root 31337 socket (--exec-mode socket, default auto).
python run_vkm_tool.py --mode 1 --use-prebuilt --exec-mode su --no-clean-reboot

# 2) Full unlock write (writes ONLY +0xd=1, +0xe=1, verifies readback & auto-rolls back on mismatch):
#    Performs a clean reboot first for deterministic heap geometry (with Magisk su):
python run_vkm_tool.py --mode 2 --use-prebuilt --exec-mode su

# 3) Restore factory lock flags (+0xd=0, +0xe=0) via native keymaster 0x203 (NOT `fastboot oem lock`!):
python run_vkm_tool.py --mode 3 --use-prebuilt --exec-mode su
```

- `--use-prebuilt` pushes the included compiled ARM64 binary `bl_unlock/vkm_reusable`.
- Omit `--use-prebuilt` to compile from source (`bash bl_unlock/build.sh` on Linux/WSL with `aarch64-linux-gnu-gcc`; on Windows WSL run from repo root via `wsl bash bl_unlock/build.sh`).
- Serial number is auto-detected when a single device is connected (`--serial <SERIAL>` to override).
- Linker `.so` files (`libQSEEComAPI.so`, `libc.so`) for building are included in `bl_unlock/devlibs/`.

---

## Part 2 — Temporary Root Toolkit (Contributor: `minimax m4`)

This is a **temporary root** (userland service exploit via `com.vivo.contentcatcher` `CatcherService`, payload listener on `127.0.0.1:31337`). Root is **lost on reboot**; re-run the restore script after booting to desktop.

### Requirements
- Android `platform-tools` (`adb`) in `PATH` (or place `platform-tools/` under `temp_root/tools/platform-tools/`).
- USB debugging enabled, phone booted to desktop, screen unlocked (script swipes up assuming no lock-screen PIN).

### Usage (PowerShell on Windows)
```powershell
# From repository root:
.	emp_rootestore-full-root.ps1

# Or run just the checks / root shell helper:
.	emp_root\check-root.ps1
.	emp_root\su.ps1 "id"
.	emp_root\su.ps1 -Permissive "getenforce"
```

Successful verification looks like:
```text
uid=0(root) gid=1000(system) ... context=u:r:su:s0
Enforcing
[OK] 完整 root 已恢复（su 域可用，SELinux=Enforcing）
```

More details: [`temp_root/README.md`](./temp_root/README.md) and [`temp_root/FULL-ROOT-GUIDE-v2.md`](./temp_root/FULL-ROOT-GUIDE-v2.md).

---

## Repository Layout

```text
├── README.md                  # This file (English + Chinese overview & credits)
├── CREDITS.md                 # Contributor credits
├── LICENSE                    # MIT license (covers original source code)
├── bl_unlock/                 # BL unlock C exploit source, runner, prebuilt ELF, build script (Contributor: kimik3.2flash)
│   ├── vkm_reusable.c
│   ├── vkm_reusable           # Prebuilt ARM64 ELF (built from vkm_reusable.c)
│   ├── run_vkm_tool.py        # Runner (supports Magisk `su` and temp-root `socket`)
│   ├── simple_sh.py
│   ├── km_unlock_v2.c         # Reference / REQ10B_TPL source
│   ├── gen_vkm_header.py / vkm_req10b_tpl.h
│   ├── build.sh
│   └── devlibs/               # libQSEEComAPI.so & libc.so for linking
├── temp_root/                 # Temporary root scripts, payload, guides (Contributor: minimax m4)
│   ├── restore-full-root.ps1 / redeploy.ps1 / check-root.ps1 / su.ps1 / root.ps1
│   └── payload/
├── docs/                      # Full methodology & porting guide, verification summary
└── evidence/                  # Serial-redacted real verification logs + original locked 'BTMK' 4096B backup
```

---

## 中文速览

- **贡献者署名**：
  - 仓库维护者：`yxd137396`
  - 临时 Root 工具贡献者：`minimax m4`
  - BL 解锁方法与漏洞链贡献者：`kimik3.2flash`
- **实测效果**：真机 fastboot 查询 `unlocked: yes`、`Device unlocked: true`、`Device critical unlocked: true`、`get_unlock_ability: 1`；Android 内 `ro.boot.flash.locked=0`、`ro.boot.vbmeta.device_state=unlocked`、`ro.boot.verifiedbootstate=orange`，多次普通重启持久保持。
- **副作用（重要）**：解锁后 `/data` 数据加密失效，第一次进系统会提示“解密失败/恢复出厂设置”，需格式化数据分区才能进桌面（会清空本机个人数据）。
- **用法详见上文英文分步命令与 [`docs/BL_UNLOCK_METHOD_zh.md`](./docs/BL_UNLOCK_METHOD_zh.md) 完整中文技术文档**。
