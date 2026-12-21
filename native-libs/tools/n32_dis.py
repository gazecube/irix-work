#!/usr/bin/env python3
"""dis32.py FILE SYMBOL|0xADDR [COUNT] : disassemble a function of an N32 object, with names on the GOT loads"""
import re, subprocess, sys
sys.path.insert(0, '/home/nekron/Projects/irix-work/irix-re/recomp/tools')
from elf_n32 import Elf
e = Elf(sys.argv[1]); a = sys.argv[2]
hit = [x for x in e.dynsyms if x['name'] == a and x['shndx']]
v, n = (hit[0]['value'], hit[0]['size'] // 4) if hit else (int(a, 0), 60)
if len(sys.argv) > 3: n = int(sys.argv[3])
d = e.bytes_at(v, 4 * n)
t = '\n'.join(','.join('0x%02x' % b for b in d[i:i + 4]) for i in range(0, len(d), 4))
o = subprocess.run('llvm-mc --disassemble -triple=mips64-sgi-irix -mcpu=mips4 -target-abi n32'.split(), input=t, capture_output=True, text=True).stdout.splitlines()
o = [l for l in o if l.strip() and not l.strip().startswith('.')]
for k, l in enumerate(o):
    m = re.search(r'(-?\d+)\(\$gp\)', l); c = ''
    if m and '\tlw' in l:
        i = (e.gp + int(m.group(1)) - e.pltgot) // 4
        j = e.gotsym + i - e.local_gotno
        if i >= e.local_gotno and j < len(e.dynsyms): c = '# ' + e.dynsyms[j]['name']
        elif 0 <= i < e.local_gotno: c = '# local %#x' % int.from_bytes(e.bytes_at(e.pltgot + 4 * i, 4), 'big')
    print('%08x  %-40s %s' % (v + 4 * k, ' '.join(l.split()), c))
