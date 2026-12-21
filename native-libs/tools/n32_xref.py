#!/usr/bin/env python3
"""xref32.py FILE TEXT|0xADDR : functions of an N32 object that form the address of a string (or an address)"""
import struct, sys
sys.path.insert(0, '/home/nekron/Projects/irix-work/irix-re/recomp/tools')
from elf_n32 import Elf
e = Elf(sys.argv[1]); a = sys.argv[2]
if a.startswith('0x'): v = [int(a, 0)]
else:
    v = []
    for s in e.sec:
        if s['type'] == 1 and s['size'] and s['addr']:
            d = e.data[s['off']:s['off'] + s['size']]; k = d.find(a.encode())
            while k >= 0:
                j = d.rfind(b'\0', 0, k) + 1; v.append(s['addr'] + j); k = d.find(a.encode(), k + 1)
print('at', [hex(x) for x in v])
fn = sorted((s['value'], s['name']) for s in e.dynsyms if s['shndx'] and s['type'] == 2)
import bisect
sx = lambda x: (x & 0x7fff) - (x & 0x8000)
for s in e.sec:
    if s['name'] != '.text': continue
    w = struct.unpack('>%dI' % (s['size'] // 4), e.data[s['off']:s['off'] + s['size']])
    reg = {}
    for i, x in enumerate(w):
        op, rs, rt, im = x >> 26, x >> 21 & 31, x >> 16 & 31, sx(x)
        if op == 0x23 and rs == 28:
            g = e.gp + im; q = (g - e.pltgot) // 4
            reg[rt] = struct.unpack('>I', e.bytes_at(g, 4))[0] if 0 <= q < e.local_gotno else None
        elif op == 9:
            t = e.gp + im if rs == 28 else reg[rs] + im if reg.get(rs) is not None else None
            if t in v:
                p = s['addr'] + 4 * i; k = bisect.bisect_right(fn, (p, '~')) - 1
                print(hex(p), 'in', fn[k][1], '+%#x' % (p - fn[k][0]))
            if rs != rt and t is not None: reg[rt] = t
