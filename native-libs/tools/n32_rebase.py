#!/usr/bin/env python3
"""n32_rebase.py REGISTRY LIB.so... : give lifted i386 libraries fixed addresses below 2 GB.

IRIX keeps every N32 address positive as a signed number, and its libraries rely on it: Xt takes a resource table with
a negative offset field for one that is already compiled.  Linux maps 32-bit libraries near 4 GB.  The dynamic loader
uses the address a library is linked at when it is free, so each one is moved to a slot of its own, like IRIX's
/usr/lib/so_locations.  REGISTRY holds the slots (name address size); a library keeps its slot while it fits.
"""
import os
import struct
import sys

LOW, HIGH, STEP = 0x14000000, 0x54000000, 0x10000       # clear of the original addresses (programs 0x10000000, libraries below and at 0x3ff...), which
                                                            # the lifter takes for code addresses to translate
KEEP = (0x3e000000, 0x2100000)                              # IRIX's own area around 0x3ff00000: nothing goes there
PTR_TAGS = {3, 4, 5, 6, 7, 12, 13, 17, 23, 25, 26, 32, 0x6ffffef5, 0x6ffffff0, 0x6ffffffc, 0x6ffffffe}


def rebase(path, base):
    b = bytearray(open(path, 'rb').read())
    assert b[:5] == b'\x7fELF\x01' and struct.unpack_from('<HH', b, 16) == (3, 3), path
    u4 = lambda o: struct.unpack_from('<I', b, o)[0]

    def add(o):
        struct.pack_into('<I', b, o, (u4(o) + delta) & 0xffffffff)
    phoff, shoff = u4(28), u4(32)
    phnum, shnum = struct.unpack_from('<H', b, 44)[0], struct.unpack_from('<H', b, 48)[0]
    loads = [struct.unpack_from('<8I', b, phoff + 32 * i) for i in range(phnum)]
    loads = [p for p in loads if p[0] == 1]
    delta = base - (min(p[2] for p in loads) & ~0xfff)
    if not delta:
        return
    off = lambda va: next(p[1] + va - p[2] for p in loads if p[2] <= va < p[2] + p[4])
    secs = [struct.unpack_from('<10I', b, shoff + 40 * i) for i in range(shnum)]
    for s in secs:
        if s[1] == 9:                                          # REL
            for o in range(s[4], s[4] + s[5], 8):
                t = u4(o + 4) & 0xff
                if s[2] & 2 and t in (7, 8):                   # JUMP_SLOT (address of the PLT entry), RELATIVE
                    add(off(u4(o)))
                assert t != 42, 'IRELATIVE'
                add(o)
        elif s[1] in (2, 11):                                  # symbol tables
            for o in range(s[4], s[4] + s[5], 16):
                info, shndx = b[o + 12] & 15, struct.unpack_from('<H', b, o + 14)[0]
                if shndx not in (0, 0xfff1) and info != 6:
                    add(o + 4)
        elif s[1] == 6:                                        # dynamic
            for o in range(s[4], s[4] + s[5], 8):
                if u4(o) == 0:
                    break
                if u4(o) in PTR_TAGS:
                    add(o + 4)
            got = next((u4(o + 4) for o in range(s[4], s[4] + s[5], 8) if u4(o) == 3), None)
            if got:
                for p in loads:                                # GOT[0]: address of the dynamic section
                    if p[2] <= got - delta < p[2] + p[4]:
                        add(p[1] + got - delta - p[2])
    for i in range(phnum):
        o = phoff + 32 * i
        if u4(o) != 0x6474e551:                                # (GNU_STACK has no address)
            add(o + 8)
            add(o + 12)
    for i, s in enumerate(secs):
        if s[2] & 2:                                           # allocated
            add(shoff + 40 * i + 12)
    if u4(24):
        add(24)
    tmp = path + '.rebase'
    with open(tmp, 'wb') as w:
        w.write(b)
    os.chmod(tmp, os.stat(path).st_mode)
    os.rename(tmp, path)


def span(path):
    b = open(path, 'rb').read(4096)
    phoff, phnum = struct.unpack_from('<I', b, 28)[0], struct.unpack_from('<H', b, 44)[0]
    l = [p for p in (struct.unpack_from('<8I', b, phoff + 32 * i) for i in range(phnum)) if p[0] == 1]
    lo = min(p[2] for p in l) & ~0xfff
    return lo, max(p[2] + p[5] for p in l) - lo


def main():
    import fcntl
    reg, libs = sys.argv[1], sys.argv[2:]
    with open(reg, 'a+') as r:
        fcntl.flock(r, fcntl.LOCK_EX)
        r.seek(0)
        slots = {}
        for l in r:
            n, a, z = l.split()
            slots[n] = (int(a, 16), int(z, 16))
        for p in libs:
            n = os.path.basename(p)
            if open(p, 'rb').read(4) != b'\x7fELF':
                print('skipped (not a library):', p)
                continue
            size = span(p)[1]
            if n not in slots or slots[n][1] < size:
                slots.pop(n, None)
                need = (size + size // 4 + STEP - 1) & -STEP   # room to grow
                a = LOW
                for s, z in sorted([*slots.values(), KEEP]):
                    if a + need <= s:
                        break
                    a = max(a, s + z)
                if a + need > HIGH:
                    sys.exit('no room for ' + n)
                slots[n] = (a, need)
                r.seek(0)
                r.truncate()
                for k, (a, z) in sorted(slots.items(), key=lambda x: x[1]):
                    r.write('%s %#x %#x\n' % (k, a, z))
                r.flush()
            rebase(p, slots[n][0])


main()
