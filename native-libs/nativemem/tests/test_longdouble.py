# long double helpers as lift_n64.py writes them, against exact fractions: is the high part the nearest double?  how far is the whole?
import random, re, struct, subprocess, sys
from fractions import Fraction as Q
from pathlib import Path
import tempfile
REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / 'irix-re/recomp/tools'))
import lift_n64 as L
random.seed(4); D = tempfile.TemporaryDirectory(dir=str(Path.home() / 'opt')); H = D.name + '/'
def pair():
    h = random.choice([1, -1]) * random.uniform(1, 2) * 2.0 ** random.randint(-30, 30); return h, h * random.uniform(-1, 1) * 2.0 ** -54
V = [(pair(), pair()) for _ in range(4000)] + [((1.0, 0.0), (3.0, 0.0)), ((6.5, 0.0), (6.5, 0.0)), ((1.0, 2.0 ** -60), (1.0, 0.0)), ((1.0, 0.0), (1.0, 2.0 ** -80))]
b = lambda d: '0x%xull' % struct.unpack('>Q', struct.pack('>d', d))[0]
lft = L.Lifter.__new__(L.Lifter); fns = ''
ops = ['add', 'sub', 'mul', 'div', 'eq', 'lt', 'le', 'gt', 'ge']
for k, o in enumerate(ops):
    pr = L.SHIM_PROTOS['__q_' + o]; fns += 'static __attribute__((noinline)) void q%d(uint64_t *f) { uint64_t r2 = 0; %s %s }\n' % (k, lft.call2('x', pr), 'f[0] = r2; f[2] = 0;' if pr['ret'] == 'qcmp' else '')
src = '''#include <stdio.h>
#include <stdint.h>
static double FD(uint64_t v) { union { uint64_t u; double d; } x; x.u = v; return x.d; }
static uint64_t DF(double v) { union { uint64_t u; double d; } x; x.d = v; return x.u; }
''' + fns + 'static volatile const uint64_t v[][4] = {%s};\nint main(void) { unsigned i, k; for (i = 0; i < sizeof v / sizeof *v; i++) { %s puts(""); } }' % (
 ','.join('{%s}' % ','.join(map(b, x + y)) for x, y in V), ' '.join('{ uint64_t f[32] = {0}; for (k = 0; k < 4; k++) f[12 + k] = v[i][k]; q%d(f); printf("%%llx %%llx ", (unsigned long long)f[0], (unsigned long long)f[2]); }' % k for k in range(len(ops))))
open(H + 'quad.c', 'w').write(src)
subprocess.run(['gcc', '-m32', '-msse2', '-mfpmath=sse', '-O1', '-w', H + 'quad.c', '-o', H + 'quad'], check=True)
d = lambda s: struct.unpack('>d', struct.pack('>Q', int(s, 16)))[0]
st = {o: [0, 0, Q(0)] for o in ops}; ex = {}
for (x, y), line in zip(V, subprocess.run([H + 'quad'], capture_output=True, text=True, check=True).stdout.splitlines()):
    p = line.split(); a, c = Q(x[0]) + Q(x[1]), Q(y[0]) + Q(y[1])
    for k, o in enumerate(ops):
        if k > 3:
            w = {'eq': a == c, 'lt': a < c, 'le': a <= c, 'gt': a > c, 'ge': a >= c}[o]
            if int(p[2 * k], 16) != w: st[o][0] += 1; ex.setdefault(o, (x, y, int(p[2 * k], 16)))
            continue
        w = {'add': a + c, 'sub': a - c, 'mul': a * c, 'div': a / c if c else Q(0)}[o]; hi, lo = d(p[2 * k]), d(p[2 * k + 1])
        if hi != float(w):
            st[o][0] += 1; ex.setdefault(o, (x, y, hi, float(w)))
            u = abs(Q(hi) - w) / abs(Q(float(w)) or 1) * 2 ** 53; st[o][1] = max(st[o][1], float(u))
        if w: st[o][2] = max(st[o][2], abs(Q(hi) + Q(lo) - w) / abs(w))
for o in ops: print(o, 'high part not nearest / wrong answer:', st[o][0], 'of', len(V), '| worst high-part miss in half units: %.6f' % st[o][1], '| worst relative error: %.2g' % float(st[o][2]), ex.get(o, ''))
sys.exit(any(st[o][0] for o in ops))
