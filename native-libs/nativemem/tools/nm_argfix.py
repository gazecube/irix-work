#!/usr/bin/env python3
"""Fix narrow reads of stack-passed arguments in translated N32 code.

N32 passes the ninth and later integer arguments in 8-byte stack slots; a 32-bit
argument sits in the low word, bytes +4..+7 of its slot.  A callee whose parameter is
a short or char reads it with lhu/lh at slot+6 or lbu/lb at slot+7, because on a
big-endian target those are the low bytes of the word the caller stored with sw.
The native memory model is little-endian, so the caller's word store puts the low half
at slot+4 and the byte at slot+4: the callee would read the zero high half instead.
Rewrite those accesses (reads and writes, so both stay consistent) to slot+4.

Incoming arguments are what lies above the callee's frame, so each function's frame
size is taken from its leading `addiu sp,sp,-N`.

usage: nm_argfix.py GEN_C_DIR      (rewrites recomp_*.c in place)
"""
import glob, os, re, sys

FUNC = re.compile(r'^void irix_recomp_\w+\(IrixGuestRuntime \*rt, IrixGuestCpu \*cpu\)', re.M)
ADDI_SP = re.compile(r'/\* 0x[0-9a-f]{8}: 0x27bd([0-9a-f]{4}) \*/')
ACCESS = re.compile(r'(irix_guest_(?:read|write)(16be|8)\(rt, \(IrixGuestAddr\)\(\(uint32_t\)\(cpu->gpr\[29\] /\* sp \*/\) \+ \(uint32_t\)\(int32_t\))(\d+)\)')


def frame_size(body):
    m = ADDI_SP.search(body[:20000])
    if not m:
        return 0
    imm = int(m.group(1), 16)
    return -(imm - 0x10000) if imm >= 0x8000 else 0


def fix_function(body):
    n = frame_size(body)
    count = 0

    def sub(m):
        nonlocal count
        off = int(m.group(3))
        if off < n:
            return m.group(0)
        rel = (off - n) % 8
        want = 6 if m.group(2) == '16be' else 7
        if rel != want:
            return m.group(0)
        count += 1
        return '%s%d)' % (m.group(1), off - (rel - 4))

    return ACCESS.sub(sub, body), count


def fix_file(path):
    text = open(path).read()
    starts = [m.start() for m in FUNC.finditer(text)] + [len(text)]
    out, total = [text[:starts[0]]] if starts[0] else [], 0
    for a, b in zip(starts, starts[1:]):
        body, c = fix_function(text[a:b])
        out.append(body)
        total += c
    if total:
        open(path, 'w').write(''.join(out))
    return total


def fix_tree(root):
    total = 0
    for f in glob.glob(os.path.join(root, '**', 'recomp_*.c'), recursive=True):
        total += fix_file(f)
    return total


if __name__ == '__main__':
    if os.environ.get('NM_ARGFIX') == '0':
        print('nm_argfix: skipped'); sys.exit(0)
    print('nm_argfix: rewrote %d narrow stack-argument accesses' % fix_tree(sys.argv[1]))
