#!/usr/bin/env python3
"""test_insns.py: every arithmetic instruction form of lift_n64.py against a model written from the MIPS IV manual.
Only made-up instructions; no program or library is read.  Work files stay in ~/opt/insns.* when something is wrong."""
import math, struct, subprocess, sys, random
from fractions import Fraction
from pathlib import Path
import tempfile
repo, here = str(Path(__file__).resolve().parents[3]), tempfile.mkdtemp(prefix='insns.', dir=str(Path.home() / 'opt'))
sys.path.insert(0, repo + '/irix-re/recomp/tools')
import lift_n64 as L
L.PW = 4
M = (1 << 64) - 1
def s64(v): v &= M; return v - (1 << 64) if v >> 63 else v
def s32(v): v &= 0xffffffff; return v - (1 << 32) if v >> 31 else v
def x32(v): return s32(v) & M
def u32(v): return v & 0xffffffff
def fb(x): return struct.unpack('>I', struct.pack('>f', x))[0]
def db(x): return struct.unpack('>Q', struct.pack('>d', x))[0]
def bf(v): return struct.unpack('>f', struct.pack('>I', v & 0xffffffff))[0]
def bd(v): return struct.unpack('>d', struct.pack('>Q', v & M))[0]
def rnd(x, mode, bits):
    big = (1 << (bits - 1)) - 1
    if math.isnan(x) or math.isinf(x): return big
    f = Fraction(x)
    n = {'n': round(f), 'z': math.trunc(f), 'c': math.ceil(f), 'f': math.floor(f)}[mode]
    return n if -big - 1 <= n <= big else big
def tdiv(a, b): q = abs(a) // abs(b); return q if (a < 0) == (b < 0) else -q
W32 = [0, 1, 2, 5, 31, 32, 33, 0x7fff, 0x8000, 0xffff, 0x7fffffff, 0x80000000, 0x80000001, 0xffffffff, 0xfffffff9, 0x12345678]
A32 = [x32(v) for v in W32]
A64 = sorted(set(A32 + [1 << 32, (1 << 63) - 1, 1 << 63, M, 0x0123456789abcdef, 0xfedcba9876543210, 0x1ffffffff, 0x8000000000000001]))
random.seed(1)
A32 += [x32(random.getrandbits(32)) for _ in range(10)]; A64 += [random.getrandbits(64) for _ in range(10)]
FV = [0.0, -0.0, .5, 1.5, 2.5, 3.5, -.5, -1.5, -2.5, .75, -.75, 1e9, 2147483647.0, 2147483648.0, -2147483648.0, -2147483649.0, 3e9, -3e9, 6.5, 6.4999, 1e18, 1e19, -1e19, 1e30, math.inf, -math.inf, math.nan, 1/3, 1e-40]
T = []          # (name, word, inputs[(rs, rt, hi, lo)], model -> dict of outputs)
def R(fn, sa=0): return 5 << 21 | 6 << 16 | 7 << 11 | sa << 6 | fn
def add(n, w, vals, m, out='rd'): T.append((n, w, vals, m, out))
P32 = [(a, b) for a in A32 for b in A32]; P64 = [(a, b) for a in A64 for b in A64]
for n, fn, m in (('addu', 0x21, lambda a, b: x32(a + b)), ('add', 0x20, lambda a, b: x32(a + b)), ('subu', 0x23, lambda a, b: x32(a - b)), ('sub', 0x22, lambda a, b: x32(a - b)),
                 ('sllv', 4, lambda a, b: x32(b << (a & 31))), ('srlv', 6, lambda a, b: x32(u32(b) >> (a & 31))), ('srav', 7, lambda a, b: x32(s32(b) >> (a & 31)))): add(n, R(fn), P32, m)
for n, fn, m in (('and', 0x24, lambda a, b: a & b), ('or', 0x25, lambda a, b: a | b), ('xor', 0x26, lambda a, b: a ^ b), ('nor', 0x27, lambda a, b: ~(a | b) & M),
                 ('slt', 0x2a, lambda a, b: int(s64(a) < s64(b))), ('sltu', 0x2b, lambda a, b: int(a < b)), ('daddu', 0x2d, lambda a, b: (a + b) & M), ('dsubu', 0x2f, lambda a, b: (a - b) & M),
                 ('dsllv', 0x14, lambda a, b: b << (a & 63) & M), ('dsrlv', 0x16, lambda a, b: b >> (a & 63)), ('dsrav', 0x17, lambda a, b: s64(b) >> (a & 63) & M),
                 ('movz', 0x0a, lambda a, b: a if b == 0 else 0x77), ('movn', 0x0b, lambda a, b: a if b else 0x77)): add(n, R(fn), P64, m)
for sa in (0, 1, 15, 16, 31):
    for n, fn, v, m in (('sll', 0, P32, lambda a, b, s: x32(b << s)), ('srl', 2, P32, lambda a, b, s: x32(u32(b) >> s)), ('sra', 3, P32, lambda a, b, s: x32(s32(b) >> s)),
                     ('dsll', 0x38, P64, lambda a, b, s: b << s & M), ('dsrl', 0x3a, P64, lambda a, b, s: b >> s), ('dsra', 0x3b, P64, lambda a, b, s: s64(b) >> s & M),
                     ('dsll32', 0x3c, P64, lambda a, b, s: b << (s + 32) & M), ('dsrl32', 0x3e, P64, lambda a, b, s: b >> (s + 32)), ('dsra32', 0x3f, P64, lambda a, b, s: s64(b) >> (s + 32) & M)):
        add('%s %d' % (n, sa), R(fn, sa), v, lambda a, b, m=m, s=sa: m(a, b, s))
for n, fn, v, m in (('mult', 0x18, P32, lambda a, b: (x32(s32(a) * s32(b)), x32(s32(a) * s32(b) >> 32))), ('multu', 0x19, P32, lambda a, b: (x32(u32(a) * u32(b)), x32(u32(a) * u32(b) >> 32))),
                    ('div', 0x1a, P32, lambda a, b: (x32(tdiv(s32(a), s32(b))), x32(s32(a) - tdiv(s32(a), s32(b)) * s32(b))) if u32(b) else None),
                    ('divu', 0x1b, P32, lambda a, b: (x32(u32(a) // u32(b)), x32(u32(a) % u32(b))) if u32(b) else None),
                    ('dmult', 0x1c, P64, lambda a, b: (s64(a) * s64(b) & M, s64(a) * s64(b) >> 64 & M)), ('dmultu', 0x1d, P64, lambda a, b: (a * b & M, a * b >> 64)),
                    ('ddiv', 0x1e, P64, lambda a, b: (tdiv(s64(a), s64(b)) & M, (s64(a) - tdiv(s64(a), s64(b)) * s64(b)) & M) if b else None),
                    ('ddivu', 0x1f, P64, lambda a, b: (a // b, a % b) if b else None)): add(n, R(fn), v, m, 'hilo')
for im in (0, 1, 0x7fff, 0x8000, 0xffff):
    si = L.sx16(im)
    for n, op, v, m in (('addiu', 9, A32, lambda a, s, u: x32(a + s)), ('daddiu', 0x19, A64, lambda a, s, u: (a + s) & M), ('slti', 0xa, A64, lambda a, s, u: int(s64(a) < s)), ('sltiu', 0xb, A64, lambda a, s, u: int(a < s & M)),
                     ('andi', 0xc, A64, lambda a, s, u: a & u), ('ori', 0xd, A64, lambda a, s, u: a | u), ('xori', 0xe, A64, lambda a, s, u: a ^ u)):
        add('%s %x' % (n, im), op << 26 | 5 << 21 | 7 << 16 | im, [(a, 0) for a in v], lambda a, b, m=m, s=si, u=im: m(a, s, u))
def F(fmt, fn, fd=7): return 0x11 << 26 | fmt << 21 | 6 << 16 | 5 << 11 | fd << 6 | fn
for f, enc, dec, nm in ((0x10, fb, bf, 's'), (0x11, db, bd, 'd')):
    V = []
    for x in FV:
        try: V.append(enc(x))
        except OverflowError: pass
    one = [(a, 0) for a in V]; two = [(a, b) for a in V for b in V]
    for n, fn, mode, bits in (('round.w', 12, 'n', 32), ('trunc.w', 13, 'z', 32), ('ceil.w', 14, 'c', 32), ('floor.w', 15, 'f', 32), ('cvt.w', 0x24, 'n', 32),
                              ('round.l', 8, 'n', 64), ('trunc.l', 9, 'z', 64), ('ceil.l', 10, 'c', 64), ('floor.l', 11, 'f', 64), ('cvt.l', 0x25, 'n', 64)):
        add(n + '.' + nm, F(f, fn), one, lambda a, b, mo=mode, bi=bits, d=dec: rnd(d(a), mo, bi) & ((1 << bi) - 1), 'fd')
    for c in range(16):
        def cmp(a, b, c=c, d=dec):
            x, y = d(a), d(b); un = x != x or y != y
            return int((c & 1 and un) or (c & 2 and x == y) or (c & 4 and x < y) and 1 or 0) if not un else c & 1
        add('c.%d.%s' % (c, nm), F(f, 0x30 + c, 0), two, cmp, 'cc')
lft = L.Lifter.__new__(L.Lifter)
class E: etype = 3
class Img:
    elf = E; data_lo = 0; hi = 0; tlo = thi = 0; arrays = None
    def in_text(self, a): return False
src = ['#include <stdio.h>\n#include <math.h>\nextern double roundeven(double);\n#include <stdint.h>\n#include <stdlib.h>',
 'static inline float FS(uint64_t v) { union { uint32_t u; float f; } x; x.u = (uint32_t)v; return x.f; }', 'static inline double FD(uint64_t v) { union { uint64_t u; double d; } x; x.u = v; return x.d; }',
 'uint8_t *lift_sh_base;\n#include "lift64_mem.h"']
src += [l.split("w.write('")[1].rsplit("\\n')", 1)[0] for l in open(repo + '/irix-re/recomp/tools/lift_n64.py') if l.strip().startswith("w.write('static inline") and any(k in l for k in (' SF(', ' DF(', ' lift_f2'))]
for k, (n, w, vals, m, out) in enumerate(T):
    lft.__dict__.update(img=Img(), addr=0, end=4, insns=[], by={}, dyn=False, const={}, symreg={}, shifted={}, rowbase={}, tagged=set(), fixed={}, fixedsym={}, symflow={}, at=0, gp=0, gpafter=None, frame=0, reg_frame=None, fsize=16)
    st = lft.stmt(L.Insn(0, w)) or ''
    src.append('static volatile const uint64_t v%d[][2] = {%s};' % (k, ','.join('{0x%xull,0x%xull}' % p for p in vals)))
    src.append('__attribute__((noinline)) static void t%d(uint64_t r5, uint64_t r6) { uint64_t r7 = 0x77, hi = 0, lo = 0, f[32] = {0}; int fcc[8] = {0}; f[5] = r5; f[6] = r6; %s printf("%%llx %%llx\\n", (unsigned long long)%s, (unsigned long long)%s); }'
               % (k, st, {'rd': 'r7', 'hilo': 'lo', 'fd': 'f[7]', 'cc': 'fcc[0]'}[out], 'hi' if out == 'hilo' else '0'))
src.append('int main(void) { unsigned i;' + ''.join('for (i = 0; i < %d; i++) t%d(v%d[i][0], v%d[i][1]);' % (len(t[2]), k, k, k) for k, t in enumerate(T)) + ' return 0; }')
open(here + '/t.c', 'w').write('\n'.join(src))
CF = '-m32 -msse2 -mfpmath=sse -malign-double -std=gnu11 -O1 -fno-strict-aliasing -fwrapv -w'.split()
subprocess.run(['gcc'] + CF + ['-I' + repo + '/irix-re/recomp/tools', here + '/t.c', '-o', here + '/t', '-lm'], check=True)
got = iter(subprocess.run([here + '/t'], capture_output=True, text=True, check=True).stdout.split('\n'))
total = bad = 0
for n, w, vals, m, out in T:
    fails = []
    for v in vals:
        g = tuple(int(x, 16) for x in next(got).split()); want = m(*v)
        if want is None: continue
        want = want if isinstance(want, tuple) else (want, 0); total += 1
        if g != want: fails.append((v, g, want))
    if fails:
        bad += len(fails)
        d = bd if n.endswith('.d') else bf if n.endswith('.s') else hex
        print('%-10s %3d of %3d wrong:' % (n, len(fails), len(vals)), '; '.join('%s -> %x, should be %x' % (d(v[0]), g[0], q[0]) for v, g, q in fails[:12]))
print('%d instruction forms, %d cases, %d wrong' % (len(T), total, bad))
if not bad:
    import shutil
    shutil.rmtree(here)
sys.exit(bad != 0)
