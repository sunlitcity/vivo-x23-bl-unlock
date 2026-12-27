# -*- coding: utf-8 -*-
"""Generate vkm_req10b_tpl.h from km_unlock_v2.c (same directory)."""
import re
from pathlib import Path

HERE = Path(__file__).resolve().parent
src = (HERE / 'km_unlock_v2.c').read_text(encoding='utf-8', errors='ignore')
m_len = re.search(r'#define\s+REQ10B_LEN\s+(\d+)', src)
m_xoff = re.search(r'#define\s+X_OFF\s+(\d+)', src)
m_woff = re.search(r'#define\s+W_OFF\s+(\d+)', src)
m_arr = re.search(r'static\s+const\s+u8\s+REQ10B_TPL\[[^\]]*\]\s*=\s*\{([^}]+)\}', src, re.S)
assert m_len and m_xoff and m_woff and m_arr
vals = [int(x, 0) for x in re.findall(r'0x[0-9a-fA-F]+|\d+', m_arr.group(1))]
REQ10B_LEN, X_OFF, W_OFF = int(m_len.group(1)), int(m_xoff.group(1)), int(m_woff.group(1))
assert len(vals) == REQ10B_LEN
out = ['/* Auto-extracted from km_unlock_v2.c — do not hand-edit */',
       f'#define REQ10B_LEN {REQ10B_LEN}', f'#define X_OFF {X_OFF}', f'#define W_OFF {W_OFF}',
       'static const u8 REQ10B_TPL[] = {']
for i in range(0, len(vals), 16):
    out.append('  ' + ', '.join(f'0x{v:02x}' for v in vals[i:i+16]) + ',')
out.append('};')
(HERE / 'vkm_req10b_tpl.h').write_text('\n'.join(out) + '\n', encoding='utf-8')
print(f'Generated vkm_req10b_tpl.h ({REQ10B_LEN} bytes)')
