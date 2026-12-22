#!/usr/bin/env python3
"""Lower audited SGI Motif 1.2 XmString accesses to native representations.

Usage: lower_xmstring_headers.py INPUT OUTPUT
INPUT/OUTPUT may be single C files or directories containing recomp_*.c.
This is partial typed coverage, not a claim that the whole library is native.
Instruction words and unique access sites must match before output is written.
"""
import json
import re
import sys
from pathlib import Path
from nm_bitfields import XM_STRING_OPT

helpers='''
#include "IrixGuest.h"
static uint32_t nm_opt_decode(uint32_t v) {return DECODE;}
static uint32_t nm_opt_encode(uint32_t v) {return ENCODE;}
static uint32_t nm_opt_read(IrixGuestRuntime *rt,IrixGuestAddr a) {return nm_opt_decode(irix_guest_read32be(rt,a));}
static void nm_opt_write(IrixGuestRuntime *rt,IrixGuestAddr a,uint32_t v) {irix_guest_write32be(rt,a,nm_opt_encode(v));}
/* N32 narrow arguments occupy a 32-bit slot; on native little-endian stack
   storage, the byte is at the slot base rather than the BE lane at +3. */
static uint8_t nm_stack_u8(IrixGuestRuntime *rt,IrixGuestAddr a) {return irix_guest_read8(rt,a-3u);}
static uint32_t nm_opt_header(IrixGuestRuntime *rt,IrixGuestAddr a) {
 uint32_t v=irix_guest_read32be(rt,a);
 return v&1u ? nm_opt_decode(v) : ((v>>1&0x7fffu)<<16);
}
'''.replace('DECODE',XM_STRING_OPT.expression('v',False)).replace('ENCODE',XM_STRING_OPT.expression('v',True))


def lower(text, declarations):
    sites = {int(row['pc'], 0): row for row in declarations}
    seen = set()
    pc = None
    out = []
    for line in text.splitlines(True):
        match = re.search(r'/\* 0x([0-9a-f]+): 0x([0-9a-f]+)', line)
        if match:
            pc = int(match[1], 16)
            if pc in sites and int(match[2], 16) != int(sites[pc]['instruction'], 0):
                raise ValueError('Instruction mismatch at %08x' % pc)
        if pc in sites:
            access = sites[pc]['access']
            if access not in ('read', 'write', 'header', 'stack_u8'):
                raise ValueError('Unsupported typed access')
            old = ('irix_guest_read8' if access == 'stack_u8' else
                   'irix_guest_write32be' if access == 'write' else
                   'irix_guest_read32be')
            if old+'(' in line:
                if pc in seen:
                    raise ValueError('Repeated access at %08x' % pc)
                line = line.replace(old, 'nm_stack_u8' if access == 'stack_u8' else 'nm_opt_' + access)
                seen.add(pc)
        out.append(line)
    return (helpers + ''.join(out) if seen else text), seen


def main():
    source, destination = map(Path, sys.argv[1:3])
    profile = Path(__file__).resolve().parents[1]/'profiles'/'sgi-motif12-xmstring.json'
    declarations = json.loads(profile.read_text())['sites']
    inputs = sorted(source.glob('recomp_*.c')) if source.is_dir() else [source]
    pending = []
    seen = set()
    for path in inputs:
        text, hits = lower(path.read_text(), declarations)
        if seen & hits:
            raise ValueError('A profile access occurs in multiple input files')
        seen |= hits
        pending.append((destination/path.name if source.is_dir() else destination, text))
    expected = {int(row['pc'], 0) for row in declarations}
    if seen != expected:
        raise ValueError('Missing profile accesses: ' + ', '.join(hex(pc) for pc in expected-seen))
    for path, text in pending:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
    print('Lowered %d audited typed header accesses' % len(seen))


if __name__ == '__main__':
    main()
