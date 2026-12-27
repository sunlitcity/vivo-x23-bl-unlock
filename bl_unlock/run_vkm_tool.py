#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
run_vkm_tool.py — Companion runner for vkm_reusable (BL unlock contributor: kimik3.2flash).
Modes:
  --mode 1  READ-ONLY backup of 'BTMK' 4096B (default, NEVER writes RPMB).
  --mode 2  Write unlock flags (+0xd=1, +0xe=1) with live backup + readback verify + auto-rollback on mismatch.
  --mode 3  Restore lock flags (+0xd=0, +0xe=0) with same verification.

Exec modes:
  --exec-mode su       Run C tool via `adb shell su` (for Magisk / KernelSU / user root). Output pulled via `adb exec-out su -c cat`.
  --exec-mode socket   Run via temporary-root socket on port 31337 (use with ../temp_root toolkit; sets u:r:su:s0 & permissive).
  --exec-mode auto     Default: try 31337 socket first; fall back to `su` if not reachable.
"""
import argparse, base64, os, pathlib, shutil, socket, struct, subprocess, sys, time

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from simple_sh import ADB, SH, detect_serial

FB = shutil.which('fastboot') or str(pathlib.Path(ADB).parent / 'fastboot.exe')

KV = {
    'MODE': 1, 'FLAG_D': 2, 'FLAG_E': 3, 'SBUF_TZ_VA': 4,
    'AR_FN_OFF': 10, 'SLOT_10B_OFF': 11, 'TABLE_A_OFF': 12,
    'GOT_FUSE_OFF': 13, 'GOT_SHBUF_FIRST': 14, 'GOT_SHBUF_CNT': 15, 'GADGET_OFF': 16,
    'LR1_RBUF_OFF': 20, 'LR1_CODE_OFF': 21, 'LR2_RBUF_OFF': 22, 'LR2_CODE_OFF': 23,
    'LEAK_HI': 24, 'LEAK_P': 25, 'LEAK_DOFF': 26, 'LEAK_BITS': 27, 'HMAC_KLEN': 28,
    'P_LEAK': 25,
}

def pack_cfg(kv_dict):
    items = [(KV[k], int(v)) for k, v in kv_dict.items()]
    out = bytearray(struct.pack('<II', len(items), 0x564B4D31))
    for k, v in items:
        out += struct.pack('<IIQ', k, 0, v & 0xFFFFFFFFFFFFFFFF)
    return bytes(out)

def win_to_wsl(p: pathlib.Path) -> str:
    s = str(p.resolve())
    if len(s) >= 2 and s[1] == ':':
        return f'/mnt/{s[0].lower()}/' + s[2:].replace('\\', '/').lstrip('/')
    return s.replace('\\', '/')

def build_binary():
    script = HERE / 'build.sh'
    r = subprocess.run(['bash', str(script)], capture_output=True)
    if r.returncode != 0:
        wsl_script = win_to_wsl(script).replace("'", "'\\''")
        r = subprocess.run(['wsl', '-e', 'bash', '-lc', f"bash '{wsl_script}'"], capture_output=True)
    if r.returncode != 0:
        raise SystemExit('Cross compile failed:\n' + (r.stderr or b'').decode('utf-8', errors='replace'))

def socket_available(serial: str, port=31337) -> bool:
    try:
        subprocess.run([ADB, '-s', serial, 'forward', f'tcp:{port}', f'tcp:{port}'], capture_output=True, timeout=8)
        s = socket.create_connection(('127.0.0.1', port), timeout=1.5)
        s.close()
        return True
    except Exception:
        return False

def run_su_script(serial: str, script_text: str, timeout=140) -> str:
    b64 = base64.b64encode(script_text.encode('utf-8')).decode('ascii')
    remote = f"echo {b64} | base64 -d > /data/local/tmp/.vkm_run.sh; su -c 'sh /data/local/tmp/.vkm_run.sh'; rm -f /data/local/tmp/.vkm_run.sh"
    r = subprocess.run([ADB, '-s', serial, 'shell', remote], capture_output=True, timeout=timeout)
    return (r.stdout or b'').decode('utf-8', errors='replace')

def pull_su_binary(serial: str, remote: str) -> bytes:
    # exec-out is raw binary transport; run `cat` under root su so SELinux allows reading root files.
    r = subprocess.run([ADB, '-s', serial, 'exec-out', 'su', '-c', f'cat {remote}'], capture_output=True, timeout=30)
    data = r.stdout or b''
    if not data or data.startswith(b'cat:'):
        # fallback via base64 in su shell if device su wrapping differs
        r2 = subprocess.run([ADB, '-s', serial, 'shell', f"su -c 'base64 {remote}'"], capture_output=True, timeout=30)
        s = (r2.stdout or b'').decode('ascii', errors='ignore')
        clean = ''.join(ch for ch in s if ch in 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=')
        try: data = base64.b64decode(clean) if clean else b''
        except Exception: data = b''
    return data

def clean_boot(serial: str, use_temp_root_restore: bool):
    subprocess.run([ADB, '-s', serial, 'reboot'], capture_output=True, timeout=20)
    time.sleep(6)
    subprocess.run([ADB, '-s', serial, 'wait-for-device'], capture_output=True, timeout=120)
    t0 = time.time()
    while time.time() - t0 < 180:
        r = subprocess.run([ADB, '-s', serial, 'shell', 'getprop sys.boot_completed'], capture_output=True, timeout=10)
        if (r.stdout or b'').strip() == b'1':
            break
        time.sleep(3)
    time.sleep(5)
    if use_temp_root_restore:
        ps1 = HERE.parent / 'temp_root' / 'restore-full-root.ps1'
        if ps1.exists():
            pwsh = shutil.which('pwsh') or 'powershell'
            r = subprocess.run([pwsh, '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', str(ps1), '-Serial', serial],
                               capture_output=True, timeout=240)
            print(((r.stdout or b'') + (r.stderr or b'')).decode('utf-8', errors='replace')[-1200:], flush=True)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--mode', type=int, default=1, choices=[1, 2, 3],
                    help='1=READ-ONLY backup (default, safe) 2=write unlock flags 3=write lock flags')
    ap.add_argument('--serial', default=None, help='Device serial (default: auto-detect single connected device)')
    ap.add_argument('--exec-mode', choices=['auto', 'su', 'socket'], default='auto')
    ap.add_argument('--no-clean-reboot', action='store_true', help='Skip clean reboot (only when keymaster64 is healthy & heap clean)')
    ap.add_argument('--use-prebuilt', action='store_true', help='Use prebuilt ARM64 binary bl_unlock/vkm_reusable (no compiler needed)')
    ap.add_argument('--set', action='append', default=[], metavar='KEY=VAL')
    args = ap.parse_args()

    serial = detect_serial(ADB, args.serial)
    print(f'[+] Target serial: {serial}', flush=True)

    if not args.use_prebuilt:
        build_binary()
        print('[+] Built bl_unlock/vkm_reusable', flush=True)
    else:
        assert (HERE / 'vkm_reusable').exists(), 'Prebuilt bl_unlock/vkm_reusable missing'
        print('[+] Using prebuilt bl_unlock/vkm_reusable', flush=True)

    mode_exec = args.exec_mode
    if mode_exec == 'auto':
        if socket_available(serial):
            mode_exec = 'socket'
        else:
            mode_exec = 'su'
    print(f'[+] Exec mode: {mode_exec}', flush=True)

    if not args.no_clean_reboot:
        clean_boot(serial, use_temp_root_restore=(mode_exec == 'socket'))

    kv = {'MODE': args.mode}
    for item in args.set:
        k, v = item.split('=', 1)
        k = k.strip().upper()
        if k not in KV:
            raise SystemExit(f'Unknown KV key: {k}')
        kv[k] = int(v.strip(), 0)

    ts = time.strftime('%Y%m%d_%H%M%S')
    subprocess.run([ADB, '-s', serial, 'push', str(HERE / 'vkm_reusable'), '/data/local/tmp/vkm_reusable'],
                   check=True, capture_output=True, timeout=30)
    (HERE / 'runs').mkdir(parents=True, exist_ok=True)
    cfg_local = HERE / 'runs' / f'vkm_cfg_{ts}.bin'
    cfg_local.write_bytes(pack_cfg(kv))
    subprocess.run([ADB, '-s', serial, 'push', str(cfg_local), '/data/local/tmp/vkm_cfg.bin'],
                   check=True, capture_output=True, timeout=20)

    cmd_body = ('setenforce 0 2>/dev/null; rm -f /data/local/tmp/vkm_status.txt /data/local/tmp/vkm_btmk_backup.bin /data/local/tmp/vkm_verify_readback.bin; '
                'chmod 755 /data/local/tmp/vkm_reusable; timeout 100 /data/local/tmp/vkm_reusable > /data/local/tmp/vkm.out 2>&1; '
                'chmod 644 /data/local/tmp/vkm.out; cat /data/local/tmp/vkm.out')
    if mode_exec == 'socket':
        s = SH(serial=serial)
        out = s.run(cmd_body, timeout=130)
        def pull(rpath):
            b64s = s.run(f'if [ -f {rpath} ]; then base64 {rpath}; fi', timeout=20)
            clean = ''.join(ch for ch in b64s if ch in 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=')
            return base64.b64decode(clean) if clean else b''
        bk = pull('/data/local/tmp/vkm_btmk_backup.bin')
        vr = pull('/data/local/tmp/vkm_verify_readback.bin')
        st = pull('/data/local/tmp/vkm_status.txt').decode('utf-8', errors='replace').strip()
        s.close()
    else:
        out = run_su_script(serial, cmd_body, timeout=150)
        bk = pull_su_binary(serial, '/data/local/tmp/vkm_btmk_backup.bin')
        vr = pull_su_binary(serial, '/data/local/tmp/vkm_verify_readback.bin')
        st = pull_su_binary(serial, '/data/local/tmp/vkm_status.txt').decode('utf-8', errors='replace').strip()

    print('=== DEVICE STDOUT ===\n' + out, flush=True)
    log_local = HERE / 'runs' / f'vkm_run_{ts}.log'
    log_local.write_text(out + f'\nstatus_file={st!r}\nbackup_bytes={len(bk)} verify_bytes={len(vr)}\n', encoding='utf-8')

    bdir = HERE / 'runs' / 'backups'
    bdir.mkdir(parents=True, exist_ok=True)
    print(f'[+] status={st!r}; backup={len(bk)}B; verify={len(vr)}B', flush=True)
    if len(bk) == 4096 and bk[:13] == b'ANDROID-BOOT!':
        bpath = bdir / f'btmk_backup_{ts}.bin'
        bpath.write_bytes(bk)
        print(f'[+] VERIFIED PC BACKUP: {bpath}', flush=True)
    else:
        print('[!] Backup did NOT pass 4096B + ANDROID-BOOT! magic check!', flush=True)

    if st == 'VKM_WRITE_VERIFIED_OK' and len(bk) == 4096 and len(vr) == 4096:
        diffs = [i for i in range(4096) if bk[i] != vr[i]]
        print(f'[+] PC diff indices between original & readback: {diffs}')
        if len(diffs) == 2 and 0x0d in diffs and 0x0e in diffs:
            print('[+] WRITE VERIFIED OK. Reboot to bootloader manually to confirm:')
            print(f'    adb -s {serial} reboot bootloader')
            print(f'    fastboot -s {serial} getvar unlocked')
            print(f'    fastboot -s {serial} oem device-info')
    elif args.mode == 1 and len(bk) == 4096:
        print('[+] Mode 1 read-only backup complete. RPMB was NOT modified.')

if __name__ == '__main__':
    main()
