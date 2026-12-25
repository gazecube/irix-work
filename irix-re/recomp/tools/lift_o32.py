#!/usr/bin/env python3
"""Lift an O32 program or library of IRIX to C for i386: SGI's older format (before IRIX 6), read here on top of lift_n64.py.

    lift_o32.py FILE OUTDIR --name NAME [--sigs FILE.json]

O32 hands arguments over as four byte words: the first four in $a0-$a3, the rest at 16($sp), and the callee may put the first four
back into the room below them.  i386 does the same, all of them on the stack.  So every function becomes an ordinary C function of
such words, on the ordinary stack: native code calls it and is called by it without anything in between.  What does differ:
  * floating point: a function whose first arguments are floating point gets up to two in $f12 and $f14.  Between lifted functions they
    travel in lift_of; towards native ones the signature decides (--sigs: {name: [result, [arguments]]}, f d and i, q for 64 bit)
  * a double or a 64 bit integer in the words is high word first, at an even place
  * the FPU has 16 registers of 64 bits; an odd number means the high half of the one before
"""
import json
import re
import struct
import sys
from collections import Counter
from pathlib import Path

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here))
import lift_n64 as L                                          # noqa: E402
from lift_n64 import S32, Insn, Unsupported, btarget, is_bal, is_branch, is_control, is_likely, jtarget          # noqa: E402

WORDS = 48            # words of arguments at most
HOME = 16             # room for $a0-$a3 below the others
PROTO = 'uint64_t %s(uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, ...)'


class Stray(Exception):
    """labels that no instruction has"""


class Image(L.Image):
    def __init__(self, path, name):
        super().__init__(path, name)
        self.sigs = {}
        self.add_static()

    def add_static(self):
        """The functions without a name (static ones): they begin after the end of another one, most with setting up $gp."""
        e, starts = self.elf, {a for a, _ in self.funcs}
        for s in self.text:
            W = struct.unpack('>%dI' % (s['size'] // 4), e.data[s['off']:s['off'] + s['size'] // 4 * 4])
            for k, w in enumerate(W):
                a = s['addr'] + 4 * k
                if w >> 16 == 0x3c1c and k + 2 < len(W) and W[k + 1] >> 16 == 0x279c and W[k + 2] == 0x0399e021:
                    starts.add(a)
            for k in range(2, len(W)):
                a = s['addr'] + 4 * k
                # jr ra and its delay slot before it, and something that takes this address or sets up a frame
                if W[k - 2] == 0x03e00008 and W[k] and (W[k] >> 16 == 0x27bd and W[k] & 0x8000):
                    starts.add(a)
            # an address in the code put together from a page out of the GOT and an offset: a static function that is called or handed on
            page = {}
            for k, w in enumerate(W):
                op, rs, rt, im = w >> 26, w >> 21 & 31, w >> 16 & 31, (w & 0xffff) - ((w & 0x8000) << 1)
                if op == 0x23 and rs == 28 and self.in_got(e.gp + im) and (e.gp + im - e.pltgot) // 4 < e.local_gotno:
                    page[rt] = e.word(e.gp + im)
                    continue
                if op == 9 and rs in page:
                    v = (page[rs] + im) & 0xffffffff
                    if self.in_text(v) and v % 4 == 0:
                        starts.add(v)
                if op in (0x23, 9, 0x0f, 0x24, 0x20, 0x21, 0x25, 0x0c, 0x0d):
                    page.pop(rt, None)
                elif op == 0:
                    page.pop(w >> 11 & 31, None)
        for a in {e.ptr(x) for x in self.rel if self.rel[x] >= 0} | {e.word(self.got_lo + 4 * k) for k in range(2, e.local_gotno)}:
            if self.in_text(a) and a % 4 == 0 and a not in starts and e.word(a - 8) == 0x03e00008:
                starts.add(a)
        order = sorted(starts)
        self.funcs = [(a, min(order[k + 1] if k + 1 < len(order) else self.thi, self.text_sec(a)['addr'] + self.text_sec(a)['size']) - a)
                      for k, a in enumerate(order)]
        self.fstart = {a: 'f_%08x' % a for a, _ in self.funcs}
        self.inner.clear()
        import bisect
        for off in self.rel:
            v = e.ptr(off)
            if not v & 0xffff and any(lo <= off < hi for lo, hi in self.gots):
                continue                      # a page address, no jump target
            if self.in_text(v) and v not in self.fstart:
                k = bisect.bisect_right(order, v) - 1
                if k >= 0:
                    self.inner[order[k]].add(v)
        # The tables of switches hold the distance from $gp (.gpword); the code adds $gp before it jumps.
        self.tables = 0
        for s in self.datasecs:
            if s['type'] == 8 or s['name'] == '.got':
                continue
            for off in range(0, s['size'] - 3, 4):
                v = (e.gp + struct.unpack_from('>I', e.data, s['off'] + off)[0]) & 0xffffffff
                if v % 4 == 0 and self.in_text(v) and v not in self.fstart:
                    k = bisect.bisect_right(order, v) - 1
                    if k >= 0:
                        self.inner[order[k]].add(v)
                        self.tables += 1

    def addr_c(self, a):
        """Code and data lie far apart here.  A place in the code that is not the start of a function stays the number it was; XL knows it when it is called."""
        if a not in self.fstart and self.in_text(a):
            return '0x%xull' % a
        return super().addr_c(a)

    def entry(self, a):
        return self.fstart[a]                               # one entry for all: they are C functions as they are


class Lifter(L.Lifter):
    """One function.  $sp is a variable that points into the function's part of the native stack; the words of its arguments lie above
    its frame, where the code looks for them."""

    def gp_states(self):
        return None                                         # $gp comes back from the frame after every call: always the same here

    def args(self):
        return ['r%d' % n for n in range(4, 8)] + ['LD4((uintptr_t)(r29 + %d), &tx)' % (HOME + 4 * k) for k in range(self.out_words)]

    # ---- floating point registers: the odd ones are high halves ------------------------------------------------------------
    def lo(self, n, v):
        """Write 32 bits into FP register n."""
        if n & 1:
            return 'f[%d] = (f[%d] & 0xffffffffull) | (uint64_t)(uint32_t)(%s) << 32;' % (n - 1, n - 1, v)
        return 'f[%d] = (f[%d] & ~0xffffffffull) | (uint32_t)(%s);' % (n, n, v)

    def half(self, n):
        return '(uint32_t)(f[%d] >> 32)' % (n - 1) if n & 1 else '(uint32_t)f[%d]' % n

    def fpu(self, i):
        op = i.op
        if op in (0x31, 0x39, 0x35, 0x3d):
            a = '(uintptr_t)%s' % self.ea(i, 4 if op in (0x31, 0x39) else 8)
            if op == 0x31:
                return self.lo(i.rt, 'LD4(%s, &tx)' % a)
            if op == 0x39:
                return 'ST4(%s, %s, 0);' % (a, self.half(i.rt))
            if op == 0x35:
                return 'f[%d] = LD8(%s, &tx);' % (i.rt, a)
            return 'ST8(%s, f[%d], 0);' % (a, i.rt)
        if i.rs == 0:
            return self.W(i.rt, S32(self.half(i.rd)))
        if i.rs == 4:
            return self.lo(i.rd, self.R(i.rt))
        if i.rs in (0x10, 0x11, 0x14) and (i.rd | i.sa | (i.rt if i.fn < 4 or i.fn >= 0x30 else 0)) & 1:
            raise Unsupported('odd FP register')
        return super().fpu(i)

    # ---- the stack pointer -------------------------------------------------------------------------------------------------
    def sp_addr(self, i):
        if i.rt == 29:
            return None if abs(i.imm) == self.frame else 'r29 = r29 + %d;' % i.imm
        return self.W(i.rt, S32('(uint32_t)r29 + %d' % i.imm))

    def stmt(self, i):
        # $gp is a constant here; its saving, restoring and setting up are nothing
        if i.op in (0x23, 0x2b) and i.rt == 28 and i.rs in (29, 30):
            return None
        if i.op == 0x0f and i.rt == 28 or i.op == 0x09 and i.rt == 28 and i.rs == 28 or i.op == 0 and i.rd == 28 and i.fn == 0x21 and 25 in (i.rs, i.rt):
            return None
        if i.op == 0 and i.rd == 29 and i.fn in (0x21, 0x25):                      # move sp,fp
            return 'r29 = %s;' % self.R(i.rs or i.rt)
        return super().stmt(i)

    # ---- calls -------------------------------------------------------------------------------------------------------------
    def places(self, types):
        """Where O32 puts arguments of these types: for each ('f', register), ('d', register) or ('w', number of its first word)."""
        out, word, fp = [], 0, 0
        for k, t in enumerate(types):
            if t in ('d', 'q') and word & 1:
                word += 1
            if t in ('f', 'd') and fp == k and k < 2 and word < 4:
                out.append((t, 12 + 2 * k))
                fp += 1
            else:
                out.append(('w', word))
            word += 2 if t in ('d', 'q') else 1
        return out, word

    def word(self, k):
        return '(uint32_t)r%d' % (4 + k) if k < 4 else 'LD4((uintptr_t)(r29 + %d), &tx)' % (4 * k)

    def signed_call(self, target, sig):
        ret, types = sig[:2]
        if len(sig) > 2:
            return self.wide_call(sig, target)
        ct = {'f': 'float', 'd': 'double', 'q': 'uint64_t', 'i': 'uint32_t'}
        vals = []
        for t, (kind, n) in zip(types, self.places(types)[0]):
            two = lambda: '((uint64_t)%s << 32 | %s)' % (self.word(n), self.word(n + 1))
            if kind == 'f':
                vals.append('FS(f[%d])' % n)
            elif kind == 'd':
                vals.append('FD(f[%d])' % n)
            elif t == 'f':
                vals.append('FS(%s)' % self.word(n))
            elif t == 'd':
                vals.append('FD(%s)' % two())
            elif t == 'q':
                vals.append(two())
            else:
                vals.append(self.word(n))
        rt = {'v': 'void', 'f': 'float', 'd': 'double', 'q': 'uint64_t'}.get(ret, 'uint32_t')
        fn = '((%s (*)(%s))(uintptr_t)(%s))(%s)' % (rt, ', '.join(ct[t] for t in types) or 'void', target, ', '.join(vals))
        if ret == 'v':
            return fn + ';'
        if ret == 'f':
            return 'f[0] = SF(0, %s);' % fn
        if ret == 'd':
            return 'f[0] = DF(%s);' % fn
        if ret == 'q':
            return '{ uint64_t q_ = %s; r2 = %s; r3 = %s; }' % (fn, S32('(uint32_t)(q_ >> 32)'), S32('(uint32_t)q_'))
        return 'r2 = %s;' % S32(fn)

    def wide_call(self, sig, target):
        """A function of a library converted from N32: one whole register or 8 byte place for each argument, floating point in lift_fpa by position."""
        ret, types = sig[:2]
        pre, vals = [], []
        for k, (t, (kind, n)) in enumerate(zip(types, self.places(types)[0])):
            two = lambda: '((uint64_t)%s << 32 | %s)' % (self.word(n), self.word(n + 1))
            v = {'f': '(uint32_t)f[%d]' % n, 'd': 'f[%d]' % n}[kind] if kind in 'fd' else two() if t in 'dq' else '(uint32_t)' + self.word(n)
            if t in 'fd' and k < 8:
                pre.append('lift_fpa[%d] = %s;' % (k, v))
                v = '0ull'
            elif t == 'f':
                v = '(uint64_t)%s << 32' % v
            elif t == 'i':
                v = S32(v)
            vals.append(v)
        vals += ['0ull'] * (8 - len(vals))
        fn = '((uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, ...))(uintptr_t)(lw_%s))(%s)' % (self.wname, ', '.join(vals))
        self.img.wide_used.add(self.wname)
        after = {'f': 'f[0] = lift_fpr;', 'd': 'f[0] = lift_fpr;', 'q': 'r2 = %s; r3 = %s;' % (S32('(uint32_t)(q_ >> 32)'), S32('(uint32_t)q_'))}.get(ret, 'r2 = %s;' % S32('(uint32_t)q_'))
        return '{ %s uint64_t q_ = %s; (void)q_; %s }' % (' '.join(pre), fn, after)

    VPRINT = {'printf': 1, 'fprintf': 2, 'sprintf': 2, 'syslog': 2, 'snprintf': 3}
    LONG = {'__ll_mul': '{0} * {1}', '__ll_div': '(uint64_t)((int64_t){0} / ((int64_t){1} ? (int64_t){1} : 1))', '__ll_rem': '(uint64_t)((int64_t){0} % ((int64_t){1} ? (int64_t){1} : 1))',
            '__ull_div': '{0} / ({1} ? {1} : 1)', '__ull_rem': '{0} % ({1} ? {1} : 1)', '__ll_lshift': '{0} << ({1} & 63)', '__ll_rshift': '(uint64_t)((int64_t){0} >> ({1} & 63))',
            '__ull_rshift': '{0} >> ({1} & 63)'}

    def call1(self, target, name=None, wide=False):
        if name in ('setjmp', '_setjmp', 'sigsetjmp') and not self.injmp:
            return super().call1(target, name, wide)
        pair = lambda k: '((uint64_t)%s << 32 | %s)' % (self.word(k), self.word(k + 1))
        put = lambda v: '{ uint64_t q_ = %s; r2 = %s; r3 = %s; }' % (v, S32('(uint32_t)(q_ >> 32)'), S32('(uint32_t)q_'))
        if name in self.LONG:                                                       # the compiler's helpers for 64 bit integers
            return put(self.LONG[name].format(pair(0), pair(2)))
        if name in ('__ll_to_d', '__ull_to_d'):
            return 'f[0] = DF((double)(%s)%s);' % ('int64_t' if name[2:4] == 'll' else 'uint64_t', pair(0))
        if name in ('__ll_to_f', '__ull_to_f'):
            return 'f[0] = SF(0, (float)(%s)%s);' % ('int64_t' if name[2:4] == 'll' else 'uint64_t', pair(0))
        if name in ('__d_to_ll', '__d_to_ull'):
            return put('(uint64_t)(int64_t)FD(f[12])')
        if name in ('__f_to_ll', '__f_to_ull'):
            return put('(uint64_t)(int64_t)FS(f[12])')
        sig = self.img.sigs.get(name) if name else None
        if name in self.VPRINT:                                                     # the words of a va_list as O32 has them: libc.so.1 sorts them
            n = self.VPRINT[name]
            return '{ uint32_t w_[] = { %s }; r2 = %s; }' % (', '.join(self.word(k) for k in range(4 + self.out_words)), S32('o32_%s(%s, w_ + %d)' % (name, ', '.join('w_[%d]' % k for k in range(n)), n)))
        if sig:
            self.wname = name
            return self.signed_call(target, sig)
        own = wide or (name and name in self.img.elf_names)
        pre, post = ('lift_of[0] = f[12]; lift_of[1] = f[14]; ', ' f[0] = lift_or[0]; f[2] = lift_or[1];') if self.fp else ('', '')
        if name and not own:
            pre, post = '', ''
        return '{ %suint64_t q_ = ((uint64_t (*)(uint32_t, uint32_t, uint32_t, uint32_t, ...))(uintptr_t)(%s))(%s); r2 = %s;%s%s }' % (
            pre, target, ', '.join('(uint32_t)' + a for a in self.args()), S32('(uint32_t)q_'), '' if name and not own else ' r3 = lift_o3;', post)

    def tail(self, target, name=None, wide=False):
        """A jump to another function: with the words this one was called with, which lie above the frame again by now."""
        keep = self.out_words
        self.out_words = max(self.in_words, 8)
        try:
            return '{ %s %s }' % (self.call(target, name, wide), self.ret())
        finally:
            self.out_words = keep

    def ret(self):
        return ('lift_or[0] = f[0]; lift_or[1] = f[2]; ' if self.fp else '') + 'lift_o3 = r3; return (uint32_t)r2;'

    def goto(self, t):
        if self.addr <= t < self.end:
            return super().goto(t)
        if t in self.img.fstart:
            return self.tail(self.img.fstart[t], wide=True)
        raise Unsupported('branch leaves the function')

    # ---- the function ------------------------------------------------------------------------------------------------------
    def measure(self):
        """Size of the frame, words of arguments it looks at, words it hands on."""
        F = 0
        for i in self.insns:
            if i.op == 0x09 and i.rs == 29 and i.rt == 29 and i.imm < 0:
                F = -i.imm
                break
        self.frame, used, stored = F, 0, set()
        read = set()
        for i in self.insns:
            if i.rs != 29:
                continue
            w = (i.imm - F) // 4
            if i.op in self.LD or i.op in self.ST or i.op in (0x31, 0x35, 0x39, 0x3d, 0x22, 0x26, 0x2a, 0x2e):
                size = 8 if i.op in (0x35, 0x3d) else 4
                if i.imm >= F:
                    used = max(used, w + size // 4)
                elif i.op in self.ST or i.op in (0x39, 0x3d):
                    stored.update(range(i.imm // 4, i.imm // 4 + size // 4))
                else:
                    read.add(i.imm // 4)
            elif i.op == 0x09 and i.rt != 29 and i.imm >= F:
                used = max(used, WORDS)                       # takes the address of an argument: varargs, or a structure
        self.in_words = min(max(used - 4, 0), WORDS)
        # Arguments of calls: from 16($sp) up, as long as something is stored there that is not read back.  A slot more does no harm.
        k = HOME // 4
        top = k
        while k < min(F // 4, 4 + WORDS):
            if k in stored and k not in read:
                top = k + 1
            elif k in read:
                break
            elif k - top > 3:
                break
            k += 1
        self.out_words = top - 4
        self.dyn, self.va, self.fsize, self.nstack, self.reg_frame = True, False, F, 0, None
        self.outargs, self.floatargs, self.out_slots = set(), set(), 0

    def lift(self):
        img, insns = self.img, self.insns
        if len(insns) > 3 and insns[0].w >> 16 == 0x2402 and insns[1].w == 0x0c:
            raise Unsupported('system call')
        self.measure()
        while insns and insns[-1].w == 0 and len(insns) > 2 and not is_control(insns[-2]):
            insns.pop()
        self.symflow = {}
        self.defs = {}
        self.calls_kept()
        self.labels = set(img.inner.get(self.addr, ()))
        self.sources, self.arrive = L.defaultdict(int), L.defaultdict(list)
        for k, i in enumerate(insns):
            if is_control(i) and k + 1 >= len(insns):
                raise Unsupported('control transfer without delay slot')
            if is_branch(i) and self.addr <= btarget(i) < self.end:
                self.labels.add(btarget(i))
                self.sources[btarget(i)] += 1
            if i.op == 2 and self.addr <= jtarget(i) < self.end:
                self.labels.add(jtarget(i))
        body, k, dead = [], 0, False
        self.const = {25: (self.addr, True)}
        while k < len(insns):
            i = insns[k]
            if i.addr in self.labels:
                later = [self.t9_after(j) for j in insns if j.addr >= i.addr and is_branch(j) and btarget(j) == i.addr]
                ways = self.arrive[i.addr] + later + ([] if dead else [self.symreg.get(25)])
                known = i.addr not in img.inner.get(self.addr, ()) and len(set(ways)) == 1 and ways[0]
                dead = False
                self.const, self.symreg, self.shifted, self.rowbase = {}, {25: known} if known else {}, {}, {}
                body.append('L_%x:;' % i.addr)
            if not is_control(i):
                s = self.stmt(i)
                if s:
                    body.append('    ' + s)
                k += 1
                continue
            d = insns[k + 1]
            if is_control(d):
                raise Unsupported('control transfer in a delay slot')
            saved, savedsym = dict(self.const), dict(self.symreg)
            if is_branch(i):
                c = self.cond(i)
                always = i.op in (0x04, 0x14) and i.rs == i.rt
                ds = self.stmt(d) or ''
                g = self.goto(btarget(i))
                if btarget(i) <= i.addr and i.addr - btarget(i) < 64:
                    g = '{ __asm__ __volatile__("" ::: "memory"); %s }' % g
                if always:
                    body.append('    %s %s' % (ds, g))
                    dead = True
                elif is_likely(i):
                    body.append('    if (%s) { %s %s }' % (c, ds, g))
                    self.const, self.symreg = saved, savedsym
                else:
                    body.append('    { int c_ = %s; %s if (c_) %s }' % (c, ds, g))
            elif is_bal(i) or i.op == 3 or i.op == 0 and i.fn == 9:
                self.at = i.addr
                if i.op == 0:
                    name, kk = self.symbol_in(i.rs), self.K(i.rs)
                    tv = self.R(i.rs) if name or (kk and kk[1] and kk[0] in img.fstart) else 'XL(%s)' % self.R(i.rs)
                    known = kk[0] if kk and kk[1] and kk[0] in img.fstart else None
                else:
                    name, known, tv = None, btarget(i) if is_bal(i) else jtarget(i), ''
                    if known not in img.fstart:
                        raise Unsupported('call into a function')
                ds = self.stmt(d) or ''
                if known is not None:
                    body.append('    { %s %s }' % (ds, self.call(img.fstart[known], wide=True)))
                elif name and name in self.img.elf_names:
                    body.append('    { %s %s }' % (ds, self.call(img.fstart[self.img.elf_names[name]], wide=True)))
                else:
                    body.append('    { uint64_t t_ = %s; %s %s }' % (tv, ds, self.call('t_', name)))
                self.const, self.symreg = {}, {}
            elif i.op == 0 and i.fn == 8:
                ds = self.stmt(d) or ''
                dead = True
                if i.ret:
                    body.append('    %s %s' % (ds, self.ret()))
                else:
                    self.at = i.addr
                    name = self.symbol_in(i.rs)
                    cases = ''.join(' case 0x%xull: goto L_%x;' % (t, t) for t in sorted(img.inner.get(self.addr, ())))
                    body.append('    { uint64_t t_ = %s; %s switch (XO(t_)) {%s default: %s } }' % (self.R(i.rs), ds, cases, self.tail('t_' if name else 'XL(t_)', name)))
            else:
                ds = self.stmt(d) or ''
                body.append('    %s %s' % (ds, self.goto(jtarget(i))))
                dead = True
            k += 2
            if d.addr in self.labels:
                self.const, self.symreg = {}, {}
                s = self.stmt(d)
                body.append('    goto N_%x; L_%x:; %s N_%x:;' % (d.addr, d.addr, s or '', d.addr))
        body.append('    ' + self.ret())
        F, n = self.frame, self.in_words
        out = [PROTO % self.name, '{', '    uint64_t ' + ', '.join('r%d = 0' % q for q in range(1, 32) if q not in (28, 29)) + ', lo = 0, hi = 0; (void)lo; (void)hi;']
        if self.jumps:
            out.append('    volatile uint64_t sj_[%d];' % (len(self.SAVED) + 12))
        cells = F + HOME + 4 * max(n, 1)
        out.append('    uint8_t frame[%d] __attribute__((aligned(16))); uint64_t r29 = %s;' % ((cells + 15) & ~15, L.ADDR % 'frame'))
        out.append('    __builtin_memset(&SH(frame), 0, %d); struct lift_fr fr_ __attribute__((cleanup(lift_fr_done))) = {frame, %d}; (void)fr_;' % (((cells + 15) & ~15) // 8, ((cells + 15) & ~15) // 8))
        out.append('    lift_tag tx = 0' + ''.join(', t%d = 0' % q for q in sorted(self.tagged)) + '; (void)tx;')
        out.append('    ' + ' '.join('r%d = %s; ST4((uintptr_t)(frame + %d), a%d, 0);' % (4 + q, S32('a%d' % q), F + 4 * q, q) for q in range(4)))
        if n:
            out.append('    { va_list ap_; int k_; va_start(ap_, a3); for (k_ = 0; k_ < %d; k_++) ST4((uintptr_t)(frame + %d + 4 * k_), va_arg(ap_, uint32_t), 0); va_end(ap_); }' % (n, F + HOME))
        if self.fp:
            out.append('    uint64_t f[32] = {0}; int fcc[8] = {0}; (void)fcc; f[12] = lift_of[0]; f[14] = lift_of[1];')
        text = '\n'.join(out + body + ['}'])
        lost = {t for t in self.labels if ('L_%x:;' % t) not in text}
        if lost & img.inner.get(self.addr, set()):             # a number in the data that only looks like a place in the code
            raise Stray(lost)
        if lost:
            raise Unsupported('branch into a delay slot or between instructions')
        return text

    def calls_kept(self):
        """What a callee-saved register holds for the whole function, when it is set once from the GOT."""
        defs = L.defaultdict(list)
        for i in self.insns:
            if i.w and (i.op in self.LD or 0x08 <= i.op <= 0x0f) and 16 <= i.rt <= 23 and not (i.op == 0x23 and i.rs == 29):
                defs[i.rt].append(i)
            elif i.op == 0 and i.w and 16 <= i.rd <= 23 and i.fn not in (8, 9, 0x11, 0x13, 0x18, 0x19, 0x1a, 0x1b):
                defs[i.rd].append(i)
        e, img = self.img.elf, self.img
        for r, dl in defs.items():
            i = dl[0]
            if len(dl) == 1 and i.op == 0x23 and i.rs == 28 and img.in_got(e.gp + i.imm):
                kind, v = e.got_entry((e.gp + i.imm - e.pltgot) // 4)
                if kind == 'global' and not v['shndx'] and v['name']:
                    self.fixedsym[r] = v['name']


def main():
    args = sys.argv[1:]
    path, out = args[0], Path(args[1])
    name = args[args.index('--name') + 1]
    out.mkdir(parents=True, exist_ok=True)
    (out / 'lift64_mem.h').write_text((here / 'lift64_mem.h').read_text())
    L.Elf(path)                                             # sets the width of pointers
    L.ADDR = '(uint64_t)(int64_t)(int32_t)(uintptr_t)%s'
    img = Image(path, name)
    e = img.elf
    img.elf_names = {s['name']: s['value'] for s in e.dynsyms if s['shndx'] and s['name'] and s['value'] in img.fstart}
    if '--sigs' in args:
        img.sigs = {k: v for k, v in json.loads(Path(args[args.index('--sigs') + 1]).read_text()).items() if k not in img.elf_names}
    bodies, failed = [], []
    for addr, size in img.funcs:
        try:
            try:
                lf = Lifter(img, addr, size)
                body = lf.lift()
            except Stray as ex:
                img.inner[addr] = img.inner[addr] - ex.args[0]
                lf = Lifter(img, addr, size)
                body = lf.lift()
            if not lf.fp and re.search(r'\bf\[\d', body):
                lf = Lifter(img, addr, size)
                lf.fp = True
                body = lf.lift()
            bodies.append(body)
        except Unsupported as ex:
            failed.append((img.fstart[addr], str(ex)))
            bodies.append(PROTO % img.fstart[addr] + ' { abort(); } /* %s */' % ex)
    called = {s['name'] for s in e.dynsyms if s['type'] == 2}
    with open(out / 'code.c', 'w') as w:
        w.write('#include <stdint.h>\n#include <stdarg.h>\n#include <math.h>\nextern double roundeven(double);\nextern void abort(void);\n')
        w.write('static inline float FS(uint64_t v) { union { uint32_t u; float f; } x; x.u = (uint32_t)v; return x.f; }\n'
                'static inline double FD(uint64_t v) { union { uint64_t u; double d; } x; x.u = v; return x.d; }\n'
                'static inline uint64_t SF(uint64_t o, float v) { union { uint32_t u; float f; } x; x.f = v; return x.u; }\n'
                'static inline uint64_t DF(double v) { union { uint64_t u; double d; } x; x.d = v; return x.u; }\n')
        w.write('/* between lifted O32 functions: $f12 and $f14 in, $f0, $f2 and $v1 out */\n'
                '__thread uint64_t lift_of[2] __attribute__((weak, tls_model("initial-exec"))), lift_or[2] __attribute__((weak, tls_model("initial-exec"))); __thread uint64_t lift_o3 __attribute__((weak, tls_model("initial-exec")));\n')
        for n, k in Lifter.VPRINT.items():
            w.write('extern int o32_%s(%s, const uint32_t *);\n' % (n, ', '.join(['uint32_t'] * k)))
        w.write('extern char __img_%s[] __attribute__((visibility("hidden")));\n#define IMG __img_%s\n#include "lift64_mem.h"\n' % (name, name))
        for n_, c in sorted(img.syms.items(), key=lambda kv: int(kv[1][1:])):
            w.write('extern %s __asm__("%s")%s;\n' % ('void %s(void)' % c if n_ in called else 'char %s[]' % c, n_,
                                                          ' __attribute__((returns_twice))' if n_ in called and n_ in ('setjmp', '_setjmp', 'sigsetjmp') else ''))
        for a, _ in img.funcs:
            w.write(PROTO % img.fstart[a] + ';\n')
        w.write('__thread uint64_t lift_fpa[8] __attribute__((weak, tls_model("initial-exec"))), lift_fpr __attribute__((weak, tls_model("initial-exec")));\n')
        for n_ in sorted(img.wide_used):
            w.write('extern void lw_%s(void);\n' % n_)
        w.write('static const struct { uint64_t a; void *f; } xl_tab[] = {\n' + ''.join('    { 0x%xull, %s },\n' % (a, img.entry(a)) for a, _ in img.funcs) + '};\n')
        w.write('static __attribute__((noinline)) uint64_t xl_find(uint64_t t)\n{\n    unsigned lo = 0, hi = sizeof xl_tab / sizeof xl_tab[0];\n'
                '    while (lo < hi) { unsigned m = (lo + hi) / 2; if (xl_tab[m].a == t) return (uint64_t)(uintptr_t)xl_tab[m].f; if (xl_tab[m].a < t) lo = m + 1; else hi = m; }\n    abort();\n}\n')
        w.write('static inline uint64_t XO(uint64_t t) { uint64_t o = t - (uint64_t)(uintptr_t)IMG + 0x%xull; return o - 0x%xull < 0x%xull ? o : t; }\n' % (img.data_lo, img.tlo, img.thi - img.tlo))
        w.write('static inline uint64_t XL(uint64_t t) { return t - 0x%xull < 0x%xull ? xl_find(t) : t; }\n' % (img.tlo, img.thi - img.tlo))
        w.write('extern char __tramp_%s[] __attribute__((visibility("hidden"))), __tramp_end_%s[] __attribute__((visibility("hidden")));\nextern int mprotect(void *, unsigned long, int);\n'
                'static void __attribute__((constructor(102))) lift_tramp_%s(void) { mprotect(__tramp_%s, (unsigned long)(__tramp_end_%s - __tramp_%s), 5); }\n' % ((name,) * 6))
        w.write('\n\n'.join(bodies) + '\n\n')
        for s in e.dynsyms:
            if s['name'] not in ('_init', '_fini') and s['name'] and s['shndx'] and s['type'] == 2 and s['value'] in img.fstart and re.fullmatch(r'[A-Za-z_$][\w$]*', s['name']):
                w.write('extern __typeof(%s) ex_%s __asm__("%s") __attribute__((alias("%s")));\n' % (img.fstart[s['value']], s['name'], s['name'], img.fstart[s['value']]))
        if '__istart' in img.elf_names:                        # start.c of the builder calls it so
            w.write('extern __typeof(%s) lw___istart __attribute__((alias("%s")));\n' % ((img.fstart[img.elf_names['__istart']],) * 2))
        for tag, kind in ((12, 'constructor'), (13, 'destructor')):
            if e.dyn.get(tag) in img.fstart:
                w.write('static void __attribute__((%s)) lift_%s_%s(void) { %s(0, 0, 0, 0); }\n' % (kind, 'init' if tag == 12 else 'fini', name, img.fstart[e.dyn[tag]]))
        blob = L.swap_data(img)
        w.write('static const uint8_t sh_init[] = {%s};\n' % ','.join(str(x) for x in img.states))
        w.write('static void __attribute__((constructor(102))) lift_shadow_%s(void) { __builtin_memcpy(&SH(IMG), sh_init, sizeof sh_init); }\n' % name)
    with open(out / 'data.s', 'w') as w:
        keep = img.funcs, img.tlo
        img.funcs, img.tlo = [], img.data_lo                # no room for jumps at the places of the code before the data
        L.emit_data(img, blob, w)
        img.funcs, img.tlo = keep
    undef = sorted({s['name'] for s in e.dynsyms if s['name'] and not s['shndx']})
    (out / 'needed.json').write_text(json.dumps({'needed': e.needed, 'undef': undef, 'failed': failed}, indent=1))
    print('functions=%d lifted=%d unsupported=%d  needed=%s' % (len(img.funcs), len(img.funcs) - len(failed), len(failed), e.needed))
    for r, n in Counter(f[1] for f in failed).most_common(12):
        print('  %5d  %s' % (n, r))


if __name__ == '__main__':
    main()
