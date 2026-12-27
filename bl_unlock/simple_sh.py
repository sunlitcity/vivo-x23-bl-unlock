"""simple_sh.py — Minimal root socket helper for temporary root daemon on 127.0.0.1:31337.
BL unlock contributor: kimik3.2flash · Maintainer: sunlitcity.
For Magisk/KernelSU users (no port 31337), use run_vkm_tool.py --exec-mode su instead.
"""
import shutil, socket, subprocess, time, os
from pathlib import Path

def find_adb() -> str:
    local = Path(__file__).resolve().parent / 'platform-tools' / 'adb.exe'
    if local.exists(): return str(local)
    w = shutil.which('adb')
    if w: return w
    la = os.environ.get('LOCALAPPDATA')
    if la:
        p = Path(la) / 'Android' / 'Sdk' / 'platform-tools' / 'adb.exe'
        if p.exists(): return str(p)
    raise SystemExit('adb not found in PATH. Install Android platform-tools and add adb to PATH.')

ADB = find_adb()

def detect_serial(adb_bin: str = None, serial: str = None) -> str:
    if serial and serial not in ('auto', 'REDACTED_SERIAL'):
        return serial
    ab = adb_bin or ADB
    r = subprocess.run([ab, 'devices'], capture_output=True, timeout=15)
    devs = []
    for ln in (r.stdout or b'').decode('utf-8', errors='replace').splitlines()[1:]:
        parts = ln.split()
        if len(parts) >= 2 and parts[1] == 'device':
            devs.append(parts[0])
    if len(devs) == 1:
        return devs[0]
    if not devs:
        raise SystemExit('No authorized adb device found (adb devices). Check USB debugging.')
    raise SystemExit(f'Multiple devices connected {devs}; specify --serial.')

class SH:
    def __init__(self, port=31337, serial=None, adb_bin=None):
        self.serial = detect_serial(adb_bin, serial)
        ab = adb_bin or ADB
        subprocess.run([ab, '-s', self.serial, 'forward', f'tcp:{port}', f'tcp:{port}'], check=True, capture_output=True)
        self.s = socket.create_connection(('127.0.0.1', port), timeout=5)
        self.s.settimeout(10)
        self.s.sendall(b'echo u:r:su:s0 > /proc/self/attr/current; setenforce 0\n')
        time.sleep(0.2)
        self.s.settimeout(0.3)
        try:
            while True:
                b = self.s.recv(65536)
                if not b: break
        except Exception:
            pass
        self.s.settimeout(10)

    def run(self, c, timeout=30):
        tag = f'ZZQ{int(time.time()*1000000)}ZX'
        self.s.sendall((c + f'\necho {tag}\n').encode())
        mb = tag.encode()
        buf = b''
        t0 = time.time()
        while time.time() - t0 < timeout:
            i = buf.find(mb)
            if i >= 0:
                out = buf[:i]
                self.s.settimeout(0.05)
                try:
                    while True:
                        extra = self.s.recv(65536)
                        if not extra: break
                except Exception:
                    pass
                self.s.settimeout(10)
                nl = out.rfind(b'\n')
                return out[:nl+1 if nl >= 0 else len(out)].decode('utf-8', 'replace')
            self.s.settimeout(max(0.05, min(1.0, timeout - (time.time() - t0))))
            try:
                b = self.s.recv(65536)
            except socket.timeout:
                continue
            if not b:
                raise EOFError('closed')
            buf += b
        raise TimeoutError(f'timeout after {timeout}s, partial={buf[-400:]!r}')

    def close(self):
        try: self.s.close()
        except Exception: pass
