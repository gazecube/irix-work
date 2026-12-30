#!/usr/bin/env python3
"""Lift a linked IRIX N64 shared library to native x86_64 C + assembler.

    lift_n64.py LIB.so OUTDIR [--name NAME] [--types FILE] [--like A=B] [--protos FILE] [--wrapped FILE]
                              [--lifted OTHER.so] [--hook FUNCTION=NATIVE]
                              [--replace FUNCTION=NATIVE]

    --types    field layouts of the exported data (n64_types.py)
    --protos   prototypes of the imported functions (n64_protos.py): native functions get narrow results extended,
               floating point passed their way, and the objects their pointer arguments name prepared and marked
    --wrapped  names the libc layer provides itself; it looks after their arguments
    --lifted   another IRIX library that is lifted as well: its functions are lifted functions, not native ones
    --hook     call NATIVE(a0) on entry to the exported FUNCTION
    --replace  the exported FUNCTION is int NATIVE(a0, a1, a2, a3), for the few that look into MIPS files or the like

N64 is LP64 like x86_64, so the lifted code uses the machine's own pointers and struct layouts:
  * every register is a uint64_t local; 32-bit instructions sign-extend their result as on MIPS;
  * a function is `uint64_t f(uint64_t a0 .. a7, ...)`: the eight argument registers in order, then the
    caller's stack arguments, which is where the x86_64 C ABI puts integer and pointer arguments too, so
    native code can call lifted functions and the reverse without stubs;
  * the frame is a local byte array, memory is native little-endian, addresses are real pointers;
  * $gp is a link-time constant: GOT loads become symbol or image addresses, small data is addressed directly;
  * data sections are emitted as one image blob; every relocated word is a `.quad` expression;
  * code addresses that are not function starts (jump tables) stay as their original numbers and `jr` becomes a
    switch over the targets inside the function.
Functions that cannot be lifted become stubs that abort(); the report counts them by reason.

N32 objects (ELF32) go to i386.  There the C calling convention is not the MIPS one: i386 passes 4-byte words on
the stack, lifted code passes 64-bit registers.  So every lifted function f_ADDR (64-bit arguments) gets a second
entry n_ADDR that takes 4-byte words, sign-extends them and calls it.  The rule:
  * a direct call between lifted functions (bal, jal, a known address, a symbol of a library given by --lifted,
    reached as lw_NAME) uses f_ADDR: nothing is lost;
  * every function address that exists as a value (in a register, in data, the GOT, the jump area at the original
    addresses, the exported symbol NAME) is n_ADDR, so native code can call it as an ordinary C function;
  * a call through a pointer, or to a native function without a prototype, passes the low 32 bits of each
    argument and takes a 32-bit result.  64-bit and floating-point arguments reach native functions only when a
    prototype says so (typed call).

Mixed-width access.  Big-endian code reads and writes the same bytes at different widths (the low half of a long
through a 32-bit load of its last four bytes, a bit field through the word that also holds a short and a char,
structures copied eight bytes at a time).  Every load and store of lifted code goes through lift64_mem.h, which
keeps one shadow byte per 8-byte cell saying how the cell was last written and answers a mismatching access the
way the big-endian machine would; see that file.  Frames are cleared on entry, the initial data gets the states
it was converted with, and the libc layer maps the shadow, clears it for freed memory and copies it in memcpy.
Frames are cleared again on return: native frames use the same stack and pass pointers into it.
"""
import json
import os
import re
import struct
import sys
from collections import Counter, defaultdict
from pathlib import Path

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here))
sys.path.insert(0, str(here.parents[2] / 'native-libs' / 'nativemem' / 'tools'))
from elf_n64 import Elf as Elf64, R_MIPS_REL32          # noqa: E402
from elf_n32 import Elf as Elf32                          # noqa: E402

# Pointer width of the object being lifted: 8 for N64 (to x86_64), 4 for N32 (to i386).  Registers are 64 bits
# wide in both ABIs; what differs is the size of an address in memory (GOT slots, relocated data words) and the
# load that fetches one (ld or lw).
PW = 8


def Elf(path):
    """Reader for the object's ELF class; sets the pointer width."""
    global PW
    with open(path, 'rb') as f:
        cls = f.read(5)[4]
    PW = 8 if cls == 2 else 4
    e = Elf64(path) if cls == 2 else Elf32(path)
    e.ptr = e.dword if cls == 2 else e.word
    if cls != 2:                              # same shape as the ELF64 reader: (offset, symbol, [types])
        rd = e.rel_dyn
        e.rel_dyn = lambda: [(o, k, [t]) for o, k, t in rd()]
    return e


def ldp():
    """Opcode of the load that fetches a pointer."""
    return 0x37 if PW == 8 else 0x23

import nm_swap                                           # noqa: E402

NARGS = 8
DYN_RESERVE = 1 << 18        # room below the frame for a function that moves its stack pointer down
VA_SLOTS = 64                # stack arguments copied behind the frame of a function that homes its registers
PROTO = 'uint64_t %s(' + ', '.join('uint64_t a%d' % k for k in range(NARGS)) + ', ...)'
CALLT = '((uint64_t (*)(uint64_t, ...))(uintptr_t)(%s))'
# the second result register (structures of 9 to 16 bytes): places in the generated text, settled when it is complete
R3IN, R3OUT = ' /*r3 in*/', '/*r3 out*/ '
NCALLT = '((uint64_t (*)(int32_t, ...))(uintptr_t)(%s))'     # i386: 4-byte argument words


# functions of the libc / SGI Xlib layer that no host header declares
# (only the result class matters here; 'partial' says the argument list is not the real one)
SHIM_PROTOS = {n: {'ret': 'i4', 'args': ['p'], 'partial': True} for n in (
    '_XQstrcmp', '_XrmBufferToQuark', 'SgiGetNumLockModifiers', '__filbuf', '__semgetc', '__flsbuf', '__semputc',
    'BSDclosedir', 'setoserror', 'oserror')}
SHIM_PROTOS['__dcis'] = {'ret': 'cis', 'args': ['d']}     # libm: cos in $f0 and sin in $f2 of the double in $f12
SHIM_PROTOS['__rcis'] = {'ret': 'cisf', 'args': ['f']}    # the same for a float
# long double of the MIPSpro compilers is a pair of doubles (high part, low part): arguments in $f12/$f13 and
# $f14/$f15, result in $f0/$f2.  The libc helpers for it are computed with 113 bits: in the PC's long double (64 bits) nearly
# equal numbers compared as equal, their difference was 0, and the high part could miss the nearest double.
for _n, _o in (('add', '+'), ('sub', '-'), ('mul', '*'), ('div', '/')):
    SHIM_PROTOS['__q_' + _n] = {'ret': 'quad', 'op': _o, 'args': []}
for _n, _o in (('eq', '=='), ('ge', '>='), ('gt', '>'), ('le', '<='), ('lt', '<')):
    SHIM_PROTOS['__q_' + _n] = {'ret': 'qcmp', 'op': _o, 'args': []}
SHIM_PROTOS['atold'] = {'ret': 'qstr', 'args': []}
SHIM_PROTOS['__q_flotj'] = {'ret': 'qint', 'args': []}
SHIM_PROTOS['__dble_q'] = {'ret': 'qdbl', 'args': []}
SHIM_PROTOS['__q_ext'] = {'ret': 'qextf', 'args': []}
SHIM_PROTOS['__q_extd'] = {'ret': 'qextd', 'args': []}
SHIM_PROTOS['__ji_qint'] = {'ret': 'qtoi', 'args': []}
QUAD_ARGS = "__float128 a_ = (__float128)FD(f[12]) + FD(f[13]), b_ = (__float128)FD(f[14]) + FD(f[15]);"
QUAD_RET = "double h_ = (double)r_; f[0] = DF(h_); f[2] = DF(h_ - h_ == 0 ? (double)(r_ - h_) : 0.0);"      # no low part beside an infinity: it would be NaN
ADDR = '(uint64_t)(uintptr_t)%s'              # set by main() for N32: '(uint64_t)(int64_t)(int32_t)(uintptr_t)%s'
CTYPE = {'i4': 'int32_t', 'u4': 'uint32_t', 'i2': 'int16_t', 'u2': 'uint16_t', 'i1': 'int8_t', 'u1': 'uint8_t'}

# CoreClassPart and XtResource in LP64, for class records that no header declares
CORE_CLASS = {
    'size': 224,
    'fields': [(0, 8), (8, 8), (16, 4), (24, 8), (32, 8), (48, 8), (56, 8), (64, 8), (72, 8), (80, 4), (88, 8), (96, 4), (104, 4)] +
              [(o, 8) for o in range(112, 224, 8)],
    'follow': [{'ptr': 88, 'count': 96, 'count_size': 4, 'elem_size': 48,
                'fields': [(0, 8), (8, 8), (16, 8), (24, 4), (28, 4), (32, 8), (40, 8)]}],
    'ext': [216],
}
# the same in ILP32 (N32)
CORE_CLASS32 = {
    'size': 116,
    'fields': [(o, 4) for o in (0, 4, 8, 12, 16, 24, 28, 32, 36, 40, 44, 48, 52)] + [(o, 4) for o in range(60, 116, 4)],
    'follow': [{'ptr': 44, 'count': 48, 'count_size': 4, 'elem_size': 28, 'fields': [(o, 4) for o in range(0, 28, 4)]}],
    'ext': [112],
}


class Unsupported(Exception):
    pass


def sx16(v):
    return v - 0x10000 if v & 0x8000 else v


class Insn:
    __slots__ = ('addr', 'w', 'op', 'rs', 'rt', 'rd', 'sa', 'fn', 'imm', 'immu', 'ret')

    def __init__(self, addr, w):
        self.addr, self.w = addr, w
        self.op = w >> 26
        self.rs = (w >> 21) & 31
        self.rt = (w >> 16) & 31
        self.rd = (w >> 11) & 31
        self.sa = (w >> 6) & 31
        self.fn = w & 63
        self.immu = w & 0xffff
        self.imm = sx16(self.immu)
        self.ret = w == 0x03e00008            # jr ra; plain_returns finds those that are none


BR = {0x04: 'eq', 0x05: 'ne', 0x06: 'lez', 0x07: 'gtz', 0x14: 'eq', 0x15: 'ne', 0x16: 'lez', 0x17: 'gtz'}


def plain_returns(insns):
    """SGI's later compilers also return through another register: ld a3,24(sp); jr a3; or ra,a3,zero.  Such jumps become jr ra."""
    slots = {i.imm for i in insns if i.op in (0x3f, 0x2b) and i.rs == 29 and i.rt == 31}
    move = lambda i, to: i.op == 0 and i.fn in (0x21, 0x25, 0x2d) and i.rd == to and 0 in (i.rs, i.rt) and i.w
    for k, i in enumerate(insns):
        if i.ret:                                                # and the other way round: short of registers they take ra for the address
            for j in reversed(insns[max(0, k - 40):k]):         # out of the table of a switch
                if j.op in (0x23, 0x37) and j.rt == 31:
                    i.ret = j.rs in (29, 30)
                    break
                if j.op == 0 and j.rd == 31 and j.w and j.fn not in (8, 0x18, 0x19, 0x1a, 0x1b) or is_control(j):
                    break
        if i.op or i.fn != 8 or i.rs in (0, 31):
            continue
        r, d = i.rs, insns[k + 1] if k + 1 < len(insns) else None
        back = bool(d and move(d, 31) and r in (d.rs, d.rt))
        for j in [] if back else reversed(insns[max(0, k - 80):k]):
            if j.op in (0x37, 0x23) and j.rt == r:               # where does the register come from?
                back = j.rs == 29 and j.imm in slots
                break
            if move(j, r):
                back = 31 in (j.rs, j.rt)
                break
            if (j.op == 0 and j.rd == r and j.fn not in (8, 9) and j.w) or (0x08 <= j.op <= 0x0f or 0x18 <= j.op <= 0x27 and j.op != 0x1c) and j.rt == r:
                break
        if back:
            insns[k] = Insn(i.addr, 0x03e00008)
    return insns


def is_branch(i):
    return i.op in BR or (i.op == 1 and i.rt in (0, 1, 2, 3)) or (i.op == 0x11 and i.rs == 8)


def is_bal(i):
    return i.op == 1 and i.rt in (0x10, 0x11, 0x12, 0x13)


def is_control(i):
    return is_branch(i) or is_bal(i) or i.op in (2, 3) or (i.op == 0 and i.fn in (8, 9))


def is_likely(i):
    return i.op in (0x14, 0x15, 0x16, 0x17) or (i.op == 1 and i.rt in (2, 3, 0x12, 0x13)) or \
        (i.op == 0x11 and i.rs == 8 and bool(i.rt & 2))


def btarget(i):
    return i.addr + 4 + (i.imm << 2)


def jtarget(i):
    """Target of j / jal: 26 bits of word address inside the 256 MB region of the delay slot."""
    return ((i.addr + 4) & ~0x0fffffff) | ((i.w & 0x03ffffff) << 2)


def S32(x):
    return '(uint64_t)(int64_t)(int32_t)(%s)' % x


class Image:
    def __init__(self, path, name):
        self.elf = e = Elf(path)
        self.name = name
        self.text = [s for s in e.sec if s['name'] in ('.text', '.init', '.fini') and s['size']]
        self.tlo = min(s['addr'] for s in self.text)
        self.thi = max(s['addr'] + s['size'] for s in self.text)
        data = [s for s in e.allocated() if s['addr'] >= self.thi]
        if not data:                          # a few libraries were laid out with the data segment below the text
            names = ('.rodata', '.data', '.sdata', '.lit4', '.lit8', '.got', '.srdata', '.sbss', '.bss')
            data = [s for s in e.allocated() if s['addr'] < self.tlo and s['name'] in names]
        self.data_lo = min(s['addr'] for s in data)
        self.hi = max(s['addr'] + s['size'] for s in data)
        self.data_first = self.data_lo < self.tlo
        self.a0, self.a1 = min(self.data_lo, self.tlo), max(self.hi, self.thi)      # all of it, whichever comes first
        self.datasecs = data
        self.got_lo = e.pltgot
        self.gots = [(e.pltgot, e.pltgot + PW * (e.local_gotno + e.symtabno - e.gotsym))]
        self.gps = {e.gp}
        if getattr(e, 'aux_gots', None):          # a big library: several GOTs, each with its own $gp
            self.gots = [(lo, hi) for lo, hi, _, _ in e.aux_gots]
            self.gps = {gp for _, _, _, gp in e.aux_gots}
        self.gp_map, self.gp_unsure = None, []
        self.formed = set()                   # data addresses that the code forms
        self.floats = set()                    # addresses that the code loads into floating-point registers
        self.saved_floats = []
        self.width = defaultdict(set)         # link-time data address -> access widths seen in the code
        self.arrays = defaultdict(set)        # (address of a field in row 0, row size) -> access widths
        self.rel = {}                         # offset -> symbol index, for the 64-bit pointer words
        for off, sym, types in e.rel_dyn():
            if types[0] == R_MIPS_REL32:
                self.rel[off] = sym
        starts = {a for a, _ in e.frame_functions() if self.in_text(a)}
        for s in e.dynsyms:
            if s['type'] == 2 and s['shndx'] and self.in_text(s['value']):
                starts.add(s['value'])
        for tag in (12, 13):
            if e.dyn.get(tag):
                starts.add(e.dyn[tag])
        order = sorted(starts)
        self.funcs = []
        for k, a in enumerate(order):
            sec = self.text_sec(a)
            end = min(order[k + 1] if k + 1 < len(order) else self.thi, sec['addr'] + sec['size'])
            self.funcs.append((a, end - a))
        self.fstart = {a: 'f_%08x' % a for a, _ in self.funcs}
        # An endless loop of calls, left by a function that takes the frame of the loop off the stack instead of one of its own (the
        # command interpreter of IRIS GL and its last command, gl_INTERPRET_END, which stands right behind it).  Here that function
        # raises a flag, and the loop returns when it finds it after a call.
        self.popped, self.pops = set(), set()
        for (p, pn), (a, n) in zip(self.funcs, self.funcs[1:]):
            if p + pn != a or n < 12 or e.word(a) >> 16 not in (0x8fbf, 0xdfbf) or e.word(p) >> 16 != 0x27bd or not e.word(p) & 0x8000:
                continue
            if 0x27bd0000 | (0x10000 - (e.word(p) & 0xffff)) in (e.word(a + 4), e.word(a + 8)) and 0x03e00008 in (e.word(a + 4), e.word(a + 8)) and \
                    all(e.word(x) != 0x03e00008 for x in range(p, a, 4)):
                self.popped.add(p)
                self.pops.add(a)
        # A program is linked at a fixed address, so its data pointers carry no relocations.  Every aligned word
        # of the initialised data that holds an address of the program is taken for a pointer.
        if e.etype == 2:
            for sec in data:
                if sec['type'] == 8:              # no contents (bss)
                    continue
                for a in range((sec['addr'] + PW - 1) & -PW, sec['addr'] + sec['size'] - PW + 1, PW):
                    v = e.ptr(a)
                    if self.data_lo <= v < self.hi or (v % 4 == 0 and self.in_text(v)):
                        self.rel.setdefault(a, 0)
        # words in the data that point into the middle of a function: jump table targets
        self.inner = defaultdict(set)         # function start -> target addresses
        import bisect
        for off in self.rel:
            v = e.ptr(off)
            if not v & 0xffff and any(lo <= off < hi for lo, hi in self.gots):
                continue                      # a page address (the upper half of others), though it may lie inside a function
            if self.in_text(v) and v not in self.fstart:
                k = bisect.bisect_right(order, v) - 1
                if k >= 0:
                    self.inner[order[k]].add(v)
        self.syms = {}                        # external name -> C identifier
        self.protos = dict(SHIM_PROTOS)       # imported function -> {'ret': class, 'args': [classes]}
        self.marks = {}                       # field layout -> name of its lm_mark table
        # The GOT itself is data too: code built with large-GOT addressing loads its entries through a computed
        # address.  Every slot becomes a pointer word (key -1 - index); the two reserved slots stay as they are.
        for lo, hi in self.gots:
            for a in range(lo + (2 * PW if lo == self.got_lo else 0), hi, PW):
                self.rel.setdefault(a, -1 - (a - self.got_lo) // PW)
        self.class_recs = []                  # typed class records: (address, size, follow list)
        self.replaced = {}                    # function address -> native function that takes its place
        self.hooks = {}                       # function address -> native function called on entry with a0
        self.nstk = {}                        # function address -> stack argument words it reads (N32 entry)
        self.lifted_names = set()             # functions of libraries given by --lifted
        self.wide_used = set()                # lw_NAME symbols referenced
        self.typed = {}                       # data address -> size of the scalar field that starts there
        self.covered = set()                  # 8-byte-aligned chunks that lie inside typed data

    def gp_of(self):
        """A library with several GOTs has a $gp for each.  -> {function: the one it forms from its address}.  A function that uses $gp without
        forming it relies on its callers; it stands among functions of its own source file, so it has the one of its neighbours."""
        if self.gp_map is None:
            self.gp_map, open_, last = {}, [], None
            for addr, size in self.funcs:
                half, found, uses = {}, set(), False
                for i in (Insn(addr + 4 * k, w) for k, w in enumerate(struct.unpack('>%dI' % (size // 4), self.elf.bytes_at(addr, size)))):
                    uses |= i.op >= 0x20 and i.rs == 28
                    if i.op == 0x0f:
                        half[i.rt] = i.immu << 16
                    elif i.op in (0x09, 0x19) and i.rs in half:
                        half[i.rt] = half[i.rs] + i.imm
                        found |= {(addr + half[i.rt]) & 0xffffffff, half[i.rt] & 0xffffffff} & self.gps
                assert len(found) < 2, '%#x: two global pointers' % addr
                if found:
                    now = found.pop()
                    for a in open_:
                        self.gp_map[a] = last or now
                        if last not in (None, now):
                            self.gp_unsure.append(a)
                    open_, last = [], now
                    self.gp_map[addr] = now
                elif uses:
                    open_.append(addr)
                else:
                    self.gp_map[addr] = self.elf.gp
            self.gp_map.update((a, last or self.elf.gp) for a in open_)
        return self.gp_map

    def in_got(self, a):
        return any(lo <= a < hi for lo, hi in self.gots)

    def syms_wanted(self):
        return {s['name'] for s in self.elf.dynsyms if not s['shndx']}

    def mark_table(self, fields):
        """Name of the field-width table for lm_mark (emitted once per distinct layout)."""
        key = tuple(tuple(f) for f in fields)
        if key not in self.marks:
            self.marks[key] = 'lmf_%d' % len(self.marks)
        return self.marks[key]

    def load_types(self, path, like=()):
        """Field layouts from n64_types.py: exported records, and the counted tables they point to.  `like` gives
        records that no header declares the layout of a declared one (NAME=OTHER)."""
        e = self.elf
        types = json.loads(Path(path).read_text())
        for pair in like:
            a, b = pair.split('=')
            types[a] = types[b]
        CORE = CORE_CLASS if PW == 8 else CORE_CLASS32
        # an extension record starts with next_extension, record_type (a quark), version (long), record_size
        EXT_FIELDS = [(0, 8), (8, 4), (16, 8), (24, 4)] if PW == 8 else [(0, 4), (4, 4), (8, 4), (12, 4)]
        n = 0
        todo = []                             # class records reached through a superclass or class pointer

        def mark(base, size, fields):
            for a in range(base - base % 8, base + size, 8):
                self.covered.add(a)
            for off, sz in fields:
                self.typed[base + off] = sz
        for sym in e.dynsyms:
            t = types.get(sym['name'])
            if not t and sym['name'].endswith('ClassRec') and sym['size'] >= CORE['size']:
                t = CORE                    # a class record the headers do not declare: its Core part at least
            if not t or sym['type'] != 1 or not sym['shndx'] or not (self.data_lo <= sym['value'] < self.hi):
                continue
            base = sym['value']
            if sym['size'] == PW and sym['name'].endswith('Class') and base in self.rel:
                todo.append(e.ptr(base))        # widgetClass and friends: a pointer to a class record
            mark(base, min(t['size'], sym['size'] or t['size']), [f for f in t['fields'] if not sym['size'] or f[0] < sym['size']])
            n += 1
            if sym['name'].endswith('ClassRec'):
                self.class_recs.append((base, min(t['size'], sym['size'] or t['size']), t['follow']))
            if sym['name'].endswith('ClassRec') and base in self.rel:
                todo.append(e.ptr(base))        # the superclass
            for f in t['follow']:
                tgt = e.ptr(base + f['ptr'])
                cnt = int.from_bytes(e.bytes_at(base + f['count'], f['count_size']), 'big')
                if self.data_lo <= tgt < self.hi and 0 < cnt < 4096:
                    for k in range(cnt):
                        mark(tgt + k * f['elem_size'], f['elem_size'], f['fields'])
            # class extension records all start with: next_extension, record_type (quark), version (long),
            # record_size (Cardinal); the rest differs per class and stays untyped
            for off in t.get('ext', ()):
                tgt = e.ptr(base + off)
                for _ in range(8):
                    if not (self.data_lo <= tgt < self.hi) or tgt in self.typed:
                        break
                    mark(tgt, 4 * PW, EXT_FIELDS)
                    tgt = e.ptr(tgt)
        # class records that are not exported: their Core part, their resources, their extension, their superclass
        for sym in e.dynsyms:
            if sym['type'] == 1 and sym['shndx'] and sym['size'] == PW and sym['name'].endswith('Class') and sym['value'] in self.rel:
                todo.append(e.ptr(sym['value']))
        t = CORE
        while todo:
            base = todo.pop()
            if not (self.data_lo <= base < self.hi) or base in self.typed:
                continue
            mark(base, t['size'], t['fields'])
            self.class_recs.append((base, t['size'], t['follow']))
            n += 1
            f = t['follow'][0]
            tgt = e.ptr(base + f['ptr'])
            cnt = int.from_bytes(e.bytes_at(base + f['count'], 4), 'big')
            if self.data_lo <= tgt < self.hi and 0 < cnt < 4096:
                for k in range(cnt):
                    mark(tgt + k * f['elem_size'], f['elem_size'], f['fields'])
            tgt = e.ptr(base + CORE['ext'][0])
            for _ in range(8):
                if not (self.data_lo <= tgt < self.hi) or tgt in self.typed:
                    break
                mark(tgt, 4 * PW, EXT_FIELDS)
                tgt = e.ptr(tgt)
            if base in self.rel:
                todo.append(e.ptr(base))
        return n

    def in_text(self, a):
        return any(s['addr'] <= a < s['addr'] + s['size'] for s in self.text)

    def text_sec(self, a):
        for s in self.text:
            if s['addr'] <= a < s['addr'] + s['size']:
                return s
        return None

    def sym(self, name):
        if name not in self.syms:
            self.syms[name] = 'S%d' % len(self.syms)
        return self.syms[name]

    def addr_c(self, a):
        """C expression (uint64_t) for a link-time address."""
        if a in self.fstart:
            return ADDR % self.entry(a)
        # Any other address of the object, code included, is the image address moved by the same distance.  A GOT
        # page entry inside the code then still reaches the data after it when an offset is added at run time, and
        # a code address formed that way is translated when it is called (XL).
        if self.a0 - 0x10000 <= a < self.a1 + 0x10000:
            self.formed.add(a)
            return ADDR % ('(IMG + %d)' % (a - self.data_lo))
        return '0x%xull' % a

    def entry(self, a):
        """The function as a value: its C-convention entry."""
        return self.fstart[a] if PW == 8 else 'n_%08x' % a

    def direct(self, a):
        """Target of a direct call between lifted functions."""
        return self.addr_c(a) if PW == 8 else self.fstart[a]

    def addr_s(self, a):
        if a in self.fstart:
            return self.entry(a)
        if self.data_lo <= a < self.hi:
            return '__img_%s + %d' % (self.name, a - self.data_lo)
        return '0x%x' % a


class Lifter:
    def __init__(self, img, addr, size):
        self.img, self.addr, self.end = img, addr, addr + size
        e = img.elf
        sec = img.text_sec(addr)
        raw = e.data[sec['off'] + addr - sec['addr']:sec['off'] + addr - sec['addr'] + size]
        self.insns = plain_returns([Insn(addr + 4 * k, w) for k, w in enumerate(struct.unpack('>%dI' % (size // 4), raw))])
        self.by = {i.addr: i for i in self.insns}
        self.name = img.fstart[addr]
        self.dyn = False
        self.const = {}                        # reg -> (value, is_address)
        self.symreg = {}                       # reg -> name of the imported symbol whose address it holds
        self.shifted = {}                      # reg -> shift count of the dsll/sll that made it (an index times a row size)
        self.rowbase = {}                      # reg -> (table address, row size): a row of a static table
        self.tagged = {i.rt for i in self.insns if i.op in (0x37, 0x23, 0x27, 0x21, 0x25, 0x22, 0x1a)} - {0, 28, 29}   # loaded from memory somewhere
        self.fixed = {}                        # callee-saved reg -> the one GOT load that defines it
        self.fixedsym = {}
        self.symflow = {}
        self.at = addr                         # the instruction being written
        self.gp = self.own_gp()
        self.gpafter = self.gp_states()        # only for a function that borrows $gp as an ordinary register
        if self.gpafter is not None:
            self.tagged.add(28)
        self.fp = any(i.op in (0x11, 0x31, 0x35, 0x39, 0x3d) or (i.op == 0 and i.fn == 1 and i.rd) for i in self.insns)

    # ---- helpers ---------------------------------------------------------------------------
    def own_gp(self):
        return self.img.elf.gp if len(self.img.gps) == 1 else self.img.gp_of()[self.addr]

    def gp_states(self):
        """$gp is saved by the callee here, so the compiler may use it as one more register after saving it.  Follow
        what it holds: 'g' the global pointer, 'l' a part of it, 'x' something else.  None: always the pointer."""
        def dest(i):
            if i.op == 0:
                return i.rd
            return i.rt if i.op in self.LD or 0x08 <= i.op <= 0x0f or i.op in (0x18, 0x19, 0x1a, 0x1b, 0x22, 0x26) or i.op == 0x11 and i.rs < 3 else 0
        writes = [i for i in self.insns if dest(i) == 28]
        if not writes:
            return None
        moved = lambda i, a, b: i.op == 0 and i.fn in (0x21, 0x25, 0x2d) and i.rd == a and sorted((i.rs, i.rt)) == sorted((b, 0))
        copies = {q for q in range(1, 28) if any(dest(i) == q for i in self.insns)
                  and all(moved(i, q, 28) for i in self.insns if dest(i) == q)}
        slots = {i.imm for i in self.insns if i.op in self.ST and i.rs in (29, 30) and i.rt == 28}
        slots -= {i.imm for i in self.insns if i.op in self.ST and i.rs in (29, 30) and i.rt != 28}
        if self.K0_upper is None:
            self.K0_upper = {}
            last = {}
            for i in self.insns:                                # the lui that an addiu completes
                if i.op == 0x0f:
                    last[i.rt] = i.immu << 16
                elif i.op in (0x09, 0x19) and i.rs in last:
                    self.K0_upper[i.addr] = (last[i.rs] + i.imm) & 0xffffffff

        def after(i, st):
            if dest(i) != 28:
                return st
            if i.op == 0x0f:
                return 'l'
            if i.op in (0x09, 0x19):
                if i.rs == 28 and st == 'l':
                    return 'l'
                return 'g' if self.K0_upper.get(i.addr) == self.gp & 0xffffffff and i.rs != 28 else 'x'
            if i.op in self.LD and i.rs in (29, 30):
                return 'g' if i.imm in good else 'x'
            if i.op == 0 and i.fn in (0x21, 0x2d) and {i.rs, i.rt} & {25, 31}:
                return 'g' if st == 'l' or 28 not in (i.rs, i.rt) and 0 not in (i.rs, i.rt) else 'x'
            if any(moved(i, 28, q) for q in copies):
                return 'g'
            return 'x'
        good = set(slots)
        while True:
            before = {self.addr: 'g'}
            todo = [self.addr]

            def flow(a, st):
                if a in self.by and before.get(a) != st:
                    new = st if a not in before else 'm'
                    if before.get(a) != new:
                        before[a] = new
                        todo.append(a)
            while todo:
                a = todo.pop()
                i, st = self.by[a], before[a]
                if not is_control(i):
                    flow(a + 4, after(i, st))
                    continue
                d = self.by.get(a + 4)
                out = after(d, st) if d else st
                if d:
                    before[a + 4] = st if before.get(a + 4, st) == st else 'm'
                if is_branch(i):
                    flow(btarget(i), out)
                    if not (i.op == 4 and i.rs == i.rt):
                        flow(a + 8, st if is_likely(i) else out)
                elif i.op == 0 and i.fn == 8:
                    if not i.ret:
                        for t in self.img.inner.get(self.addr, ()):
                            flow(t, out)
                else:
                    flow(a + 8, out)
            bad = {i.imm for i in self.insns if i.op in self.ST and i.rs in (29, 30) and i.rt == 28 and before.get(i.addr, 'g') != 'g'}
            if not bad & good:
                break
            good -= bad
        result = {i.addr: (before.get(i.addr, 'g'), after(i, before.get(i.addr, 'g'))) for i in self.insns}
        return result if any(result[i.addr][1] == 'x' for i in writes) else None

    K0_upper = None

    def is_gp(self, addr):
        """Is $gp the global pointer when this instruction starts?"""
        return self.gpafter is None or self.gpafter[addr][0] == 'g'

    def R(self, n):
        if n == 0:
            return '0ull'
        if n == 28 and self.gpafter is not None:
            return 'r28'
        if n == 28:
            return self.img.addr_c(self.gp)
        if n == 29:
            return 'r29' if self.dyn else ADDR % 'frame'
        return 'r%d' % n

    def setk(self, reg, val):
        self.symreg.pop(reg, None)
        self.shifted.pop(reg, None)
        self.rowbase.pop(reg, None)
        if reg in (0, 28, 29):
            return
        if val is None:
            self.const.pop(reg, None)
        else:
            self.const[reg] = val

    def K(self, reg):
        if reg == 0:
            return (0, False)
        if reg == 28:
            return (self.gp, True) if self.is_gp(self.at) else None
        return self.const.get(reg) or self.fixed.get(reg)

    def symbol_in(self, reg):
        return self.symreg.get(reg) or self.fixedsym.get(reg) or self.symflow.get(self.at, {}).get(reg)

    def sym_flow(self):
        """Which imported function a callee-saved register holds, where it holds different things in turn: hypot and fabs
        kept in registers for a loop, and the registers used for something else before or after.  A call through such a
        register must know the function, or its floating-point arguments get lost.  -> {address: {register: name}}"""
        img, e = self.img, self.img.elf
        kept = (16, 17, 18, 19, 20, 21, 22, 23, 30)
        move = lambda i: i.op == 0 and i.fn in (0x21, 0x25, 0x2d) and 0 in (i.rs, i.rt)
        used = {i.rs for i in self.insns if i.op == 0 and i.fn in (8, 9)} | {i.rs or i.rt for i in self.insns if move(i) and i.rd == 25}
        if not any(q in kept and q not in self.fixedsym for q in used):
            return {}

        def after(i, st):
            if not i.w or is_control(i):
                return st
            if i.op in self.LD or 0x08 <= i.op <= 0x0f or i.op in (0x18, 0x19, 0x1a, 0x1b, 0x22, 0x26) or i.op == 0x11 and i.rs < 3:
                dst = i.rt
            elif i.op == 0:
                dst = i.rd
            else:
                return st
            if dst not in kept:
                return st
            name = None
            if i.op == ldp() and i.rs == 28 and self.is_gp(i.addr) and img.in_got(self.gp + i.imm):
                kind, v = e.got_entry((self.gp + i.imm - img.got_lo) // PW)
                if kind == 'global' and not v['shndx']:
                    name = v['name']
            elif move(i):
                name = st.get(i.rs or i.rt)
            if st.get(dst) == name:
                return st
            st = {q: n for q, n in st.items() if q != dst}
            if name:
                st[dst] = name
            return st
        before, todo = {self.addr: {}}, [self.addr]

        def flow(a, st):
            if a not in self.by:
                return
            old = before.get(a)
            new = st if old is None else {q: n for q, n in old.items() if st.get(q) == n}      # only what is so on every way here
            if new != old:
                before[a] = new
                todo.append(a)
        while todo:
            a = todo.pop()
            i, st = self.by[a], before[a]
            if not is_control(i):
                flow(a + 4, after(i, st))
                continue
            d = self.by.get(a + 4)
            out = after(d, st) if d else st
            if d:
                before[a + 4] = {q: n for q, n in before.get(a + 4, st).items() if st.get(q) == n}
            if is_branch(i):
                flow(btarget(i), out)
                if not (i.op == 4 and i.rs == i.rt):
                    flow(a + 8, st if is_likely(i) else out)
            elif i.op == 0 and i.fn == 8:
                if not i.ret:
                    for t in img.inner.get(self.addr, ()):
                        flow(t, out)
            else:
                flow(a + 8, out)
        return before

    def t9_after(self, j):
        """The imported function that a branch leaves in $t9 by its delay slot, if that is a load from the GOT."""
        d, e = self.by.get(j.addr + 4), self.img.elf
        if d is None or d.op not in (0x23, 0x37) or d.rt != 25 or d.rs != 28 or not self.is_gp(d.addr):
            return None
        if not self.img.in_got(self.gp + d.imm):
            return None
        kind, g = e.got_entry((self.gp + d.imm - e.pltgot) // PW)
        if kind == 'local':
            return None
        return g['name'] if not g['shndx'] else None

    def W(self, reg, expr, k=None):
        """Assignment to a register (writes to $zero, $gp and $sp are dropped)."""
        self.setk(reg, k)
        if reg == 28 and self.gpafter is not None:
            if self.gpafter[self.at][1] == 'g':                 # back to being the pointer
                return 'r28 = %s; t28 = (0);' % self.img.addr_c(self.gp)
            return 'r28 = %s; t28 = 0;' % expr
        if reg in (0, 28):
            return None
        if reg == 29 and not self.dyn:
            raise Unsupported('write to sp')
        return 'r%d = %s;%s' % (reg, expr, ' t%d = 0;' % reg if reg in self.tagged else '')

    def T(self, reg):
        return 't%d' % reg if reg in self.tagged else '0'

    def args(self):
        return ['r%d' % n for n in range(4, 12)] + [self.outarg(k) for k in range(self.out_slots)]

    def typed_call(self, target, proto):
        """A call to a native function that takes or returns floating point: built with its own C type, the
        arguments taken from the N64 positions (integer register k or FP register 12 + k)."""
        ct = {'f': 'float', 'd': 'double', 'v': 'void'}
        types, vals = [], []
        for k, a in enumerate(proto['args']):
            if a == '...' or k >= NARGS:
                return None
            if a in ('f', 'd') and (self.fp or PW == 8):
                types.append(ct[a])
                vals.append(('FS(f[%d])' if a == 'f' else 'FD(f[%d])') % (12 + k))
            elif a in ('f', 'd'):
                return None
            elif PW == 4:                      # i386: pointers and ints are 4-byte words, long long is 8
                types.append('uint64_t' if a == 'q8' else 'uint32_t')
                vals.append('(%s)r%d' % (types[-1], 4 + k))
            else:
                types.append('uint64_t')
                vals.append('r%d' % (4 + k))
        r = proto['ret']
        fn = '((%s (*)(%s))(uintptr_t)(%s))(%s)' % (ct.get(r, 'uint64_t'), ', '.join(types) or 'void', target, ', '.join(vals))
        if r == 'd':
            return 'f[0] = DF(%s);' % fn
        if r == 'f':
            return 'f[0] = SF(0, %s);' % fn
        if r == 'v':
            return '%s;' % fn
        if PW == 4 and r != 'q8':
            fn = fn.replace('((uint64_t (*)(', '((uint32_t (*)(', 1)
            return 'r2 = (uint64_t)(int64_t)(int32_t)%s;%s' % (fn, self.narrow(r) if r not in ('i4', 'u4') else '')
        return 'r2 = %s;%s' % (fn, self.narrow(r))

    def narrow(self, r):
        """A native function returns a narrow integer with the rest of the register undefined."""
        if r not in CTYPE:
            return ''
        # 32-bit values are kept sign-extended whatever their C type; unsigned char and short are zero-extended
        return ' r2 = (uint64_t)(int64_t)(int32_t)r2;' if r in ('i4', 'u4') else ' r2 = (uint64_t)(%s)(%s)r2;' % (
            'int64_t' if r[0] == 'i' else 'uint64_t', CTYPE[r])

    def call(self, target, name=None, wide=False):
        return self.call1(target, name, wide) + (' t2 = 0;' if 2 in self.tagged else '')

    PRINTF = {'printf': 1, 'fprintf': 2, 'sprintf': 2, 'snprintf': 3}      # arguments up to the format

    SAVED = [16, 17, 18, 19, 20, 21, 22, 23, 28, 30]                       # setjmp keeps these, and longjmp brings them back

    def call1(self, target, name=None, wide=False):
        if name in ('setjmp', '_setjmp', 'sigsetjmp') and not self.injmp:
            # it returns twice.  The second time the saved registers have the values of the first: they wait in memory that the compiler
            # leaves alone, and its attribute (where the functions are declared) keeps it from using the rest of the frame twice
            self.injmp = self.jumps = True
            s = self.call1(target, name, wide)
            self.injmp = False
            keep = [('r%d' % r) for r in self.SAVED if r != 28 or self.gpafter is not None] + (['f[%d]' % k for k in range(20, 32)] if self.fp else [])
            return '{ %s %s if ((int32_t)r2) { %s } }' % (' '.join('sj_[%d] = %s;' % (k, r) for k, r in enumerate(keep)), s,
                                                         ' '.join('%s = sj_[%d];' % (r, k) for k, r in enumerate(keep)))
        proto = self.img.protos.get(name) if name else None
        self.wide = wide or PW == 8
        if PW == 4 and proto and name in self.PRINTF and name in self.img.wrapped:
            # the format decides how many words an argument is: libc.so.1 sorts the whole registers
            n = self.PRINTF[name]
            return '{ uint64_t a_[] __attribute__((aligned(16))) = { %s }; r2 = (uint64_t)(int64_t)(int32_t)lift_%s(%s, a_ + %d); }' % (
                ', '.join(self.args()), name, ', '.join('(uint32_t)r%d' % (4 + k) for k in range(n)), n)
        if proto and proto.get('ptr'):
            pre, post = [], []
            for k, size, fields, cnt in proto['ptr']:
                # an object without a field list (a union such as XEvent) is left alone: the libc layer wraps the
                # functions that fill one in
                if k >= 8 + self.out_slots or not fields or cnt >= 8 + self.out_slots:
                    continue
                arg = lambda j: 'r%d' % (4 + j) if j < 8 else self.outarg(j - 8)
                tab = self.img.mark_table(fields)
                pre.append('uintptr_t p%d_ = (uintptr_t)%s; uint64_t n%d_ = %s; lm_conv(p%d_, %s, %d, n%d_);' % (
                    k, arg(k), k, '(uint32_t)%s' % arg(cnt) if cnt >= 0 else '1', k, tab, size, k))
                post.append('lm_mark(p%d_, %s, %d, n%d_);' % (k, tab, size, k))
            return '{ %s %s %s }' % (' '.join(pre), self.call2(target, proto), ' '.join(post))
        return self.call2(target, proto)

    def call2(self, target, proto):
        if proto and proto['ret'] == 'quad':
            return '{ %s __float128 r_ = a_ %s b_; %s }' % (QUAD_ARGS, proto['op'], QUAD_RET)
        if proto and proto['ret'] == 'qcmp':
            return '{ %s r2 = a_ %s b_; }' % (QUAD_ARGS, proto['op'])
        if proto and proto['ret'] == 'qint':
            return 'f[0] = DF((double)(int32_t)r4); f[2] = DF(0.0);'
        if proto and proto['ret'] == 'qextf':
            return 'f[0] = DF((double)FS(f[12])); f[2] = DF(0.0);'
        if proto and proto['ret'] == 'qextd':
            return 'f[0] = DF(FD(f[12])); f[2] = DF(0.0);'
        if proto and proto['ret'] == 'qtoi':
            return 'r2 = (uint64_t)(int64_t)(int32_t)((long double)FD(f[12]) + FD(f[13]));'
        if proto and proto['ret'] == 'qdbl':
            return 'f[0] = DF(FD(f[12]) + FD(f[13]));'
        if proto and proto['ret'] == 'qstr':
            return '{ long double r_ = strtold((const char *)(uintptr_t)r4, 0); %s }' % QUAD_RET
        if proto and proto['ret'] == 'cis':
            return '{ double s_, c_; sincos(FD(f[12]), &s_, &c_); f[0] = DF(c_); f[2] = DF(s_); }'
        if proto and proto['ret'] == 'cisf':
            return '{ float s_, c_; sincosf(FS(f[12]), &s_, &c_); f[0] = SF(0, c_); f[2] = SF(0, s_); }'
        if self.wide and proto and self.fp and (proto['ret'] in ('f', 'd') or 'f' in proto['args'] or 'd' in proto['args']):
            st = self.typed_call(target, proto)
            if st:
                return st
        pre = ' '.join('lift_fpa[%d] = f[%d];' % (k, 12 + k) for k in range(8)) + ' ' if self.fp else ''
        post = ' f[0] = lift_fpr;' if self.fp else ''
        if not self.wide:                      # i386, towards native code or through a pointer
            if proto and not proto.get('partial'):
                st = self.typed_call(target, proto)
                if st:
                    return st
            if proto:
                return '%sr2 = (uint64_t)(int64_t)(int32_t)%s(%s);%s%s' % (
                    pre, NCALLT % target, ', '.join('(int32_t)%s' % a for a in self.args()), post,
                    self.narrow(proto['ret']) if proto['ret'] not in ('i4', 'u4') else '')
            # Through a pointer, to who knows whom.  The words carry the low halves; the whole registers go along in
            # lift_wa, marked with the target's address: a lifted target takes them from there (its n_ entry), and
            # leaves its whole result the same way.  (Structures by value, 64-bit integers, C++ member pointers.)
            args = self.args()
            return '{ uint32_t w_ = (uint32_t)(uintptr_t)(%s); %s%s lift_wt = w_; lift_wrt = 0; r2 = (uint64_t)(int64_t)(int32_t)%s(%s); if (lift_wrt == w_) r2 = lift_wr;%s%s }' % (
                target, pre, ' '.join('lift_wa[%d] = %s;' % (k, a) for k, a in enumerate(args[:16])),
                NCALLT % target, ', '.join('(int32_t)%s' % a for a in args), post, R3IN)
        return '%sr2 = %s(%s);%s%s' % (pre, CALLT % target, ', '.join(self.args()), post, self.narrow(proto['ret']) if proto else R3IN)

    def tail(self, target, name=None, wide=False):
        # The frame is gone by now, so the callee finds this function's own stack arguments, also those it never looked at itself:
        # IRIS GL's functions go through a small one that jumps on (mapw has nine arguments).
        keep, self.out_slots, self.jumping = self.out_slots, 8, True
        self.nstack = max(self.nstack, 8)
        try:
            return self.tail1(target, name, wide)
        finally:
            self.out_slots, self.jumping = keep, False

    def tail1(self, target, name, wide):
        proto = self.img.protos.get(name) if name else None
        if PW == 4:
            return '{ %s %s }' % (self.call(target, name, wide), self.ret())
        if proto and (proto.get('ptr') or proto['ret'] in CTYPE or proto['ret'] in ('f', 'd') or 'f' in proto['args'] or 'd' in proto['args']):
            return '{ %s %s }' % (self.call(target, name), self.ret())
        pre = ' '.join('lift_fpa[%d] = f[%d];' % (k, 12 + k) for k in range(8)) + ' ' if self.fp else ''
        return '{ %sreturn %s(%s); }' % (pre, CALLT % target, ', '.join(self.args()))

    def outarg(self, k):
        if self.jumping:
            return 's%d' % k
        # with a moving stack pointer the slot was filled as memory: often only its last four bytes (sw at +4), in the order of the marks
        return 'lift_slot((uintptr_t)(r29 + %d))' % (8 * k) if self.dyn else ('lift_slot((uintptr_t)(frame + %d))' if k in self.structargs else '*(uint64_t *)(frame + %d)') % (8 * k)

    def second_result(self, body):
        """r3 after a call is the callee's when the code goes on to read it before writing it."""
        writes = any(re.search(r'\br3 = ', l) for l in body)
        out = []
        for n, l in enumerate(body):
            l = l.replace(R3OUT, 'lift_r3 = r3; ' if writes else '')
            while R3IN in l:
                want = False
                for later in [l[l.index(R3IN) + len(R3IN):]] + body[n + 1:n + 40]:
                    m = re.search(r'\br3\b', later.split(R3IN)[0])
                    if m:
                        head = re.match(r'\s*(?:\{ )?r3 = ([^;]*);', later[max(0, later.rfind(';', 0, m.start()) + 1):])
                        want = not head or bool(re.search(r'\br3\b', head.group(1)))
                        break
                    if re.match(r'L_\w+:', later) or 'goto L_' in later or 'return r2;' in later or R3IN in later:
                        break
                l = l.replace(R3IN, ' r3 = lift_r3;' if want else '', 1)
            out.append(l)
        return out

    def ret(self):
        return ('lift_popped = 1; ' if self.addr in self.img.pops else '') + ('lift_fpr = f[0]; ' if self.fp else '') + R3OUT + 'return r2;'

    def goto(self, t):
        if self.addr <= t < self.end:
            self.labels.add(t)
            self.arrive[t].append(self.symreg.get(25))
            return 'goto L_%x;' % t
        if t in self.img.fstart:
            return self.tail(self.img.direct(t), wide=True)
        raise Unsupported('branch leaves the function')

    # ---- memory ----------------------------------------------------------------------------
    LD = {0x20: ('int8_t', 1), 0x24: ('uint8_t', 1), 0x21: ('int16_t', 2), 0x25: ('uint16_t', 2),
          0x23: ('int32_t', 4), 0x27: ('uint32_t', 4), 0x37: ('uint64_t', 8)}
    ST = {0x28: ('uint8_t', 1), 0x29: ('uint16_t', 2), 0x2b: ('uint32_t', 4), 0x3f: ('uint64_t', 8)}

    def ea(self, i, width):
        """Address expression of a load or store; records the access width of link-time data addresses."""
        k = self.K(i.rs)
        if i.rs == 29:
            if self.dyn:
                return '(uintptr_t)(r29 + %d)' % i.imm
            if 0 <= i.imm < self.fsize:
                return '(frame + %d)' % i.imm
            return None                        # incoming argument slot
        if i.rs in self.rowbase:
            base, row = self.rowbase[i.rs]
            if row >= 8 and 0 <= i.imm:
                self.img.arrays[(base + i.imm, row)].add(width)
        if k and k[1]:
            a = k[0] + i.imm
            if self.img.data_lo <= a < self.img.hi:
                self.img.width[a].add(width)
                if i.op in (0x31, 0x39):       # lwc1, swc1
                    self.img.floats.add(a)
                if i.rs == 28 and self.gpafter is None:
                    return '(uintptr_t)(IMG + %d)' % (a - self.img.data_lo)
        return '(uintptr_t)(%s + %d)' % (self.R(i.rs), i.imm)

    def incoming(self, i, ctype, width, store):
        off = i.imm - self.frame
        if off < 0:
            raise Unsupported('access below the stack pointer')
        slot, within = off // 8, off % 8
        self.nstack = max(self.nstack, slot + 1)
        if store:
            if width == 8 and within == 0:
                return 's%d = %s;' % (slot, self.R(i.rt))
            if within + width == 8:            # an int argument rewritten in its lane: the slot holds that value now
                return 's%d = %s;' % (slot, S32(self.R(i.rt)) if width == 4 else '(uint64_t)(%s)%s' % (ctype, self.R(i.rt)))
            raise Unsupported('narrow store to an incoming slot')
        if within + width > 8:
            raise Unsupported('incoming slot access crosses a slot')
        sh = (8 - within - width) * 8          # the big-endian lane of a narrow argument is the end of the slot
        v = '(s%d >> %d)' % (slot, sh) if sh else 's%d' % slot
        return self.W(i.rt, '(uint64_t)(int64_t)(%s)%s' % (ctype, v) if ctype[0] == 'i' else '(uint64_t)(%s)%s' % (ctype, v))

    def mem(self, i):
        op = i.op
        if op in self.LD:
            ctype, width = self.LD[op]
            # GOT load: the slot address is a link-time constant
            k = self.K(i.rs)
            if op == ldp() and k and k[1] and self.img.in_got(k[0] + i.imm):
                return self.got(i, (k[0] + i.imm - self.img.got_lo) // PW)
            a = self.ea(i, width)
            if a is None:
                return self.incoming(i, ctype, width, False)
            a = '(uintptr_t)%s' % a
            tg = '&t%d' % i.rt if i.rt in self.tagged else '&tx'
            if width == 1:
                v = 'LD1(%s)' % a
            else:
                v = 'LD%d(%s, %s)' % (width, a, tg)
            st = self.W(i.rt, '(uint64_t)(int64_t)(%s)%s' % (ctype, v) if ctype[0] == 'i' else '(uint64_t)%s' % v)
            if st and width > 1:
                st = st.replace(' t%d = 0;' % i.rt, '')      # the load set the tag
            return st
        ctype, width = self.ST[op]
        if i.rt == 28 and i.rs == 29 and self.gpafter is None:
            return None                        # saving $gp: it is a constant here
        if i.rs == 29 and width < 8 and 0 <= i.imm < 8 * VA_SLOTS and i.imm // 8 in self.outargs and i.imm % 8 + width == 8:
            v = self.R(i.rt)
            return '*(uint64_t *)(frame + %d) = %s; SH(frame + %d) = ST_Q;' % (
                i.imm - i.imm % 8, S32(v) if width == 4 else '(uint64_t)(%s)%s' % (ctype, v), i.imm - i.imm % 8)
        a = self.ea(i, width)
        if a is None:
            return self.incoming(i, ctype, width, True)
        if width == 1:
            return 'ST1((uintptr_t)%s, (uint8_t)%s);' % (a, self.R(i.rt))
        return 'ST%d((uintptr_t)%s, (%s)%s, %s);' % (width, a, ctype, self.R(i.rt), self.T(i.rt))

    def unaligned(self, i, form):
        st = self.W(i.rt, form % (self.R(i.rs), i.imm, '&t%d' % i.rt if i.rt in self.tagged else '&tx'))
        return st.replace(' t%d = 0;' % i.rt, '') if st else st      # the load set the tag

    def got(self, i, idx):
        e = self.img.elf
        kind, v = e.got_entry(idx)
        if kind == 'local':
            return self.W(i.rt, self.img.addr_c(v), (v, True))
        if v['shndx'] and v['type'] == 2 and v['value'] in self.img.fstart and v['bind'] == 0:
            return self.W(i.rt, self.img.addr_c(v['value']), (v['value'], True))
        name = v['name']
        if not name:
            raise Unsupported('unnamed global GOT entry')
        # __elf_size_NAME / __elf_vaddr_NAME: the IRIX linker's symbols for the section NAME of this object (the C++
        # start-up code walks __cplinit with them).  They are numbers, not addresses to resolve; an object without
        # the section has an empty one.
        m = re.fullmatch(r'__elf_(size|vaddr)_(\w+)', name)
        if m and not v['shndx']:
            sec = e.byname.get(m.group(2))
            if m.group(1) == 'size':
                n = sec['size'] if sec else 0
                return self.W(i.rt, '0x%xull' % n, (n, False))
            if not sec:
                return self.W(i.rt, '0x0ull', (0, False))
            return self.W(i.rt, self.img.addr_c(sec['addr']), (sec['addr'], True))
        k = (v['value'], True) if v['shndx'] and not self.img.in_text(v['value']) else None
        st = self.W(i.rt, ADDR % self.img.sym(name), k)
        if not v['shndx'] and i.rt not in (0, 28, 29):
            self.symreg[i.rt] = name
        return st

    # ---- one non-control instruction -------------------------------------------------------
    def stmt(self, i):
        self.at = i.addr
        op, rs, rt, rd, sa, fn = i.op, i.rs, i.rt, i.rd, i.sa, i.fn
        R, W = self.R, self.W
        if i.w == 0:
            return None
        if op == 0:
            if fn == 1:                        # movf / movt (0x00000001 is padding)
                if rd == 0:
                    return None
                return 'if (fcc[%d] == %d) %s' % ((i.w >> 18) & 7, (i.w >> 16) & 1, W(rd, R(rs)))
            a, b = R(rs), R(rt)
            ka, kb = self.K(rs), self.K(rt)
            if fn in (0x21, 0x2d, 0x25) and (rt == 0 or rs == 0):        # move
                src = rs if rt == 0 else rt
                name = self.symbol_in(src)
                st = W(rd, R(src) if fn != 0x21 else S32(R(src)), self.K(src) if fn != 0x21 else None)
                if name and fn != 0x21 and rd not in (0, 28, 29):
                    self.symreg[rd] = name
                if st and fn != 0x21 and rd in self.tagged and src in self.tagged and rd != src:
                    st = st.replace(' t%d = 0;' % rd, ' t%d = t%d;' % (rd, src))
                return st
            if fn in (0x2d, 0x2f) and rd == 29 and rs == 29 and getattr(self, 'reg_frame', None) == rt:
                return None                    # frame set-up or tear-down through a register
            if fn == (0x2d if PW == 8 else 0x21) and ka and kb and (ka[1] or kb[1]):   # (d)addu of two known values: an address
                v = (ka[0] + kb[0]) & (0xffffffffffffffff if PW == 8 else 0xffffffff)
                return W(rd, self.img.addr_c(v), (v, True))
            if fn in (0x2d, 0x21):                                       # table address + index * row size
                row = None
                for x, y, kx in ((rs, rt, ka), (rt, rs, kb)):
                    if kx and kx[1] and y in self.shifted and self.img.data_lo <= kx[0] < self.img.hi:
                        row = (kx[0], 1 << self.shifted[y])
                    elif x in self.rowbase and y not in self.rowbase and not (self.K(y) and self.K(y)[1]):
                        row = row or self.rowbase[x]
                if row:
                    st = W(rd, '%s + %s' % (a, b) if fn == 0x2d else S32('(uint32_t)%s + (uint32_t)%s' % (a, b)))
                    if rd not in (0, 28, 29):
                        self.rowbase[rd] = row
                    return st
            if fn in (0x38, 0x00) and sa and rd not in (0, 28, 29):      # dsll / sll: remember the scale
                st = W(rd, '%s << %d' % (b, sa) if fn == 0x38 else S32('(uint32_t)%s << %d' % (b, sa)))
                self.shifted[rd] = sa
                return st
            t = {
                0x00: S32('(uint32_t)%s << %d' % (b, sa)), 0x02: S32('(uint32_t)%s >> %d' % (b, sa)),
                0x03: S32('(int32_t)%s >> %d' % (b, sa)),
                0x04: S32('(uint32_t)%s << (%s & 31)' % (b, a)), 0x06: S32('(uint32_t)%s >> (%s & 31)' % (b, a)),
                0x07: S32('(int32_t)%s >> (%s & 31)' % (b, a)),
                0x14: '%s << (%s & 63)' % (b, a), 0x16: '%s >> (%s & 63)' % (b, a),
                0x17: '(uint64_t)((int64_t)%s >> (%s & 63))' % (b, a),
                0x20: S32('(uint32_t)%s + (uint32_t)%s' % (a, b)), 0x21: S32('(uint32_t)%s + (uint32_t)%s' % (a, b)),
                0x22: S32('(uint32_t)%s - (uint32_t)%s' % (a, b)), 0x23: S32('(uint32_t)%s - (uint32_t)%s' % (a, b)),
                0x24: '%s & %s' % (a, b), 0x25: '%s | %s' % (a, b), 0x26: '%s ^ %s' % (a, b), 0x27: '~(%s | %s)' % (a, b),
                0x2a: '(int64_t)%s < (int64_t)%s' % (a, b), 0x2b: '%s < %s' % (a, b),
                0x2c: '%s + %s' % (a, b), 0x2d: '%s + %s' % (a, b), 0x2e: '%s - %s' % (a, b), 0x2f: '%s - %s' % (a, b),
                0x38: '%s << %d' % (b, sa), 0x3a: '%s >> %d' % (b, sa), 0x3b: '(uint64_t)((int64_t)%s >> %d)' % (b, sa),
                0x3c: '%s << %d' % (b, sa + 32), 0x3e: '%s >> %d' % (b, sa + 32),
                0x3f: '(uint64_t)((int64_t)%s >> %d)' % (b, sa + 32),
                0x10: 'hi', 0x12: 'lo',
            }
            if fn in t:
                st = W(rd, t[fn])
                if st and fn in (0x24, 0x25, 0x26, 0x27) and rd in self.tagged and (rs in self.tagged or rt in self.tagged):
                    st = st.replace(' t%d = 0;' % rd, ' t%d = lm_bits(%s, %s);' % (rd, self.T(rs), self.T(rt)))
                return st
            if fn == 0x0a:
                self.setk(rd, None)
                return 'if (%s == 0) r%d = %s;%s' % (b, rd, a, ' t%d = 0;' % rd if rd in self.tagged else '') if rd else None
            if fn == 0x0b:
                self.setk(rd, None)
                return 'if (%s != 0) r%d = %s;%s' % (b, rd, a, ' t%d = 0;' % rd if rd in self.tagged else '') if rd else None
            if fn == 0x11:
                return 'hi = %s;' % a
            if fn == 0x13:
                return 'lo = %s;' % a
            if fn == 0x18:
                return '{ int64_t p_ = (int64_t)(int32_t)%s * (int64_t)(int32_t)%s; lo = %s; hi = %s; }' % (
                    a, b, S32('p_'), S32('p_ >> 32'))
            if fn == 0x19:
                return '{ uint64_t p_ = (uint64_t)(uint32_t)%s * (uint64_t)(uint32_t)%s; lo = %s; hi = %s; }' % (
                    a, b, S32('p_'), S32('p_ >> 32'))
            if fn == 0x1a:
                return ('{ int32_t n_ = (int32_t)%s, d_ = (int32_t)%s; if (d_ == -1) { lo = %s; hi = 0; } '
                        'else if (d_) { lo = %s; hi = %s; } }') % (a, b, S32('0u - (uint32_t)n_'), S32('n_ / d_'), S32('n_ % d_'))
            if fn == 0x1b:
                return '{ uint32_t n_ = (uint32_t)%s, d_ = (uint32_t)%s; if (d_) { lo = %s; hi = %s; } }' % (
                    a, b, S32('n_ / d_'), S32('n_ % d_'))
            if fn == 0x1c:
                return 'lo = lift_mul64(%s, %s, 1, &hi);' % (a, b)
            if fn == 0x1d:
                return 'lo = lift_mul64(%s, %s, 0, &hi);' % (a, b)
            if fn == 0x1e:
                return ('{ int64_t n_ = (int64_t)%s, d_ = (int64_t)%s; if (d_ == -1) { lo = 0ull - (uint64_t)n_; hi = 0; } '
                        'else if (d_) { lo = (uint64_t)(n_ / d_); hi = (uint64_t)(n_ %% d_); } }') % (a, b)
            if fn == 0x1f:
                return '{ uint64_t n_ = %s, d_ = %s; if (d_) { lo = n_ / d_; hi = n_ %% d_; } }' % (a, b)
            if fn in (0x30, 0x31, 0x32, 0x33, 0x34, 0x36):          # traps on a condition (divide checks)
                return None
            if fn in (0x0c, 0x0d):
                return 'abort();'
            if fn == 0x0f:
                return None
            raise Unsupported('SPECIAL fn 0x%x' % fn)
        if op in (0x08, 0x09):
            k = self.K(rs)
            if rs == 29:
                return self.sp_addr(i)
            if PW == 4 and k and k[1]:                  # N32: this is how addresses are built
                v = (k[0] + i.imm) & 0xffffffff
                return W(rt, self.img.addr_c(v), (v, True))
            return W(rt, S32('(uint32_t)%s + %d' % (R(rs), i.imm)), ((k[0] + i.imm) & 0xffffffffffffffff, False) if k and not k[1] else None)
        if op in (0x18, 0x19):
            if rs == 29:
                return self.sp_addr(i)
            k = self.K(rs)
            if k:
                v = (k[0] + i.imm) & 0xffffffffffffffff
                if k[1]:
                    return W(rt, self.img.addr_c(v), (v, True))
                return W(rt, '%s + %d' % (R(rs), i.imm), (v, False))
            return W(rt, '%s + %d' % (R(rs), i.imm))
        if op == 0x0a:
            return W(rt, '(int64_t)%s < %d' % (R(rs), i.imm))
        if op == 0x0b:
            return W(rt, '%s < (uint64_t)(int64_t)%d' % (R(rs), i.imm))
        if op == 0x0c:
            return self.bitop(i, W(rt, '%s & 0x%xull' % (R(rs), i.immu)))
        if op == 0x0d:
            k = self.K(rs)
            return self.bitop(i, W(rt, '%s | 0x%xull' % (R(rs), i.immu), (k[0] | i.immu, False) if k and not k[1] else None))
        if op == 0x0e:
            return self.bitop(i, W(rt, '%s ^ 0x%xull' % (R(rs), i.immu)))
        if op == 0x0f:
            v = (i.immu << 16)
            if self.lui_address(i, v):
                return W(rt, ADDR % ('(IMG + %d)' % (v - self.img.data_lo)), (v, True))
            if self.lui_prda(i, v):
                return W(rt, '(uint64_t)lift_prda()')           # not a known number: ori and load offsets are added to it as they come
            if v & 0x80000000:
                v |= 0xffffffff00000000
            return W(rt, '0x%xull' % v, (v, False))
        if op in self.LD or op in self.ST:
            return self.mem(i)
        if op == 0x1a:                          # ldl: with the ldr that follows, an unaligned doubleword
            return self.unaligned(i, 'LDU8((uintptr_t)(%s + %d), %s)')
        if op == 0x1b:
            return None
        if op == 0x2c:
            return 'STU8((uintptr_t)(%s + %d), %s, %s);' % (R(rs), i.imm, R(rt), self.T(rt))
        if op == 0x2d:
            return None
        if op == 0x22:                          # lwl: with the lwr that follows, an unaligned word
            return self.unaligned(i, '(uint64_t)(int64_t)(int32_t)LDU4((uintptr_t)(%s + %d), %s)')
        if op == 0x2a:
            return 'STU4((uintptr_t)(%s + %d), (uint32_t)%s, %s);' % (R(rs), i.imm, R(rt), self.T(rt))
        if op in (0x26, 0x2e):
            return None
        if op == 0x13:                          # MIPS IV: indexed FP loads and stores, multiply-add
            fn, fr, ft, fs, fd = i.fn, i.rs, i.rt, i.rd, i.sa
            ea = '(uintptr_t)(%s + %s)' % (R(i.rs), R(i.rt))
            if fn == 0:
                return 'f[%d] = LD4(%s, &tx);' % (fd, ea)
            if fn == 1:
                return 'f[%d] = LD8(%s, &tx);' % (fd, ea)
            if fn == 8:
                return 'ST4(%s, (uint32_t)f[%d], 0);' % (ea, fs)
            if fn == 9:
                return 'ST8(%s, f[%d], 0);' % (ea, fs)
            if fn == 15:
                return None                         # prefx
            form = {0x20: '%s * %s + %s', 0x28: '%s * %s - %s', 0x30: '-(%s * %s + %s)', 0x38: '-(%s * %s - %s)'}.get(fn & 0x38)
            if form and fn & 7 in (0, 1):
                d = fn & 1
                G = 'FD(f[%d])' if d else 'FS(f[%d])'
                v = form % (G % fs, G % ft, G % fr)
                return ('f[%d] = DF(%s);' if d else 'f[%d] = SF(0, %s);') % (fd, v)
            raise Unsupported('cop1x funct 0x%x' % fn)
        if op in (0x30, 0x34, 0x38, 0x3c):       # ll, lld, sc, scd: as a plain load and a store that succeeds
            # (not atomic against other threads: the pair becomes two separate accesses)
            plain = {0x30: 0x23, 0x34: 0x37, 0x38: 0x2b, 0x3c: 0x3f}[op]
            st = self.mem(Insn(i.addr, (i.w & 0x03ffffff) | (plain << 26)))
            return st if op in (0x30, 0x34) else '%s %s' % (st, W(rt, '1ull'))
        if op in (0x11, 0x31, 0x35, 0x39, 0x3d):
            return self.fpu(i)
        if op in (0x2f, 0x33):
            return None
        raise Unsupported('op 0x%x' % op)

    def bitop(self, i, st):
        """andi / ori / xori of a value that came from memory keep its layout tag (a bit field being updated)."""
        if st and i.rt in self.tagged and i.rs in self.tagged and i.rt != i.rs:
            st = st.replace(' t%d = 0;' % i.rt, ' t%d = lm_op(t%d);' % (i.rt, i.rs))
        elif st and i.rt in self.tagged and i.rt == i.rs:
            st = st.replace(' t%d = 0;' % i.rt, ' t%d = lm_op(t%d);' % (i.rt, i.rt))
        return st

    def lui_address(self, i, v):
        """lui of a program that is not position-independent: the upper half of an absolute address?  The first use
        of the register tells: an address is completed by addiu or a load or store offset (or by adding an index
        first), an integer constant by ori or by nothing."""
        img = self.img
        if img.elf.etype != 2 or not img.tlo - 0x8000 <= v < img.hi + 0x8000:
            return False
        return self.lui_becomes(i, v, lambda a: img.tlo <= a < img.hi, False)

    def lui_prda(self, i, v):
        """The page at 0x200000 that every IRIX process has for itself (PRDA)?  SGI's programs use the fields from 0xe00 on; with
        anything else 0x200000 is a number."""
        return v == 0x200000 and self.lui_becomes(i, v, lambda a: 0x200e00 <= a < 0x201000, True)

    def lui_becomes(self, i, v, inside, prda):
        img = self.img
        # Every way the code can go on from here counts: one may overwrite the register, another complete the address.
        kills = lambda j: j.op == 0 and j.rd == i.rt or (j.op in self.LD or 0x08 <= j.op <= 0x0f) and j.rt == i.rt
        todo, seen = [i.addr + 4], set()
        before = self.by.get(i.addr - 4)
        if before and is_branch(before):                        # in a delay slot itself
            todo.append(btarget(before))
            if is_likely(before) or before.op == 4 and before.rs == before.rt:
                del todo[0]
        elif before and before.op == 0 and before.fn == 8:
            todo = sorted(img.inner.get(self.addr, ()))
        while todo:
            at, end = todo.pop(0), None
            while at in self.by and at not in seen and at != end:
                seen.add(at)
                j = self.by[at]
                at += 4
                if prda and j.op == 0x0d and j.rs == i.rt and inside(v | j.immu):
                    return True
                if (j.op in self.LD or j.op in self.ST or j.op in (0x08, 0x09, 0x31, 0x35, 0x39, 0x3d)) and j.rs == i.rt:
                    if inside(v + j.imm):
                        return True
                    break
                if not prda and j.op == 0 and j.fn in (0x21, 0x2d) and i.rt in (j.rs, j.rt):
                    if v != 0x10000000 or img.data_lo < 0x10010000:
                        return True
                    break
                if not prda and i.rt in (j.rs, j.rt) and (j.op == 0 or j.op in self.ST or j.op in BR or j.op == 0x0d) or kills(j):
                    break
                slot = self.by.get(at)
                if j.op == 0 and j.fn == 8:                     # a return, or a switch: on to its cases
                    end = at + 4
                    if not j.ret and not (slot and kills(slot)):
                        todo += sorted(img.inner.get(self.addr, ()))
                elif j.op == 3 or j.op == 0 and j.fn == 9 or is_bal(j):     # a call leaves only the saved registers
                    if i.rt < 16 or i.rt in (24, 25):
                        end = at + 4
                elif is_branch(j):
                    if not (slot and kills(slot)):
                        todo.append(btarget(j))
                    if j.op == 4 and j.rs == j.rt:              # b: always taken
                        end = at + 4
        return False

    def sp_addr(self, i):
        if i.rt == 29:
            if i.imm == -self.frame or (i.imm == self.frame and not self.dyn):
                return None                     # frame set-up and tear-down
            if self.dyn:
                return 'r29 = r29 + %d;' % i.imm
            raise Unsupported('write to sp')
        if self.dyn:
            return self.W(i.rt, 'r29 + %d' % i.imm)
        if -64 <= i.imm <= self.fsize:           # (just below the frame: a pointer one element before an array)
            return self.W(i.rt, ADDR % ('(frame + %d)' % i.imm))
        raise Unsupported('address of an incoming slot')

    def fpu(self, i):
        op = i.op
        if op in (0x31, 0x35, 0x39, 0x3d):
            width = 4 if op in (0x31, 0x39) else 8
            a = self.ea(Insn2(i), width)
            ft = i.rt
            if a is None:                      # a floating-point argument the caller passed on the stack
                off = i.imm - self.frame
                slot, within = off // 8, off % 8
                if off < 0 or within + width > 8:
                    raise Unsupported('fp access of an incoming slot')
                self.nstack = max(self.nstack, slot + 1)
                sh = (8 - within - width) * 8
                if op == 0x35:
                    return 'f[%d] = s%d;' % (ft, slot)
                if op == 0x31:
                    return 'f[%d] = (uint32_t)(s%d >> %d);' % (ft, slot, sh)
                if op == 0x3d:
                    return 's%d = f[%d];' % (slot, ft)
                raise Unsupported('fp access of an incoming slot')
            a = '(uintptr_t)%s' % a
            if op == 0x31:
                return 'f[%d] = LD4(%s, &tx);' % (ft, a)
            if op == 0x35:
                return 'f[%d] = LD8(%s, &tx);' % (ft, a)
            if op == 0x39 and i.rs == 29 and i.imm % 8 == 0 and i.imm // 8 in self.floatargs:
                return '*(uint64_t *)(frame + %d) = (uint64_t)(uint32_t)f[%d] << 32; SH(frame + %d) = ST_Q;' % (i.imm, ft, i.imm)
            if op == 0x39:
                return 'ST4(%s, (uint32_t)f[%d], 0);' % (a, ft)
            return 'ST8(%s, f[%d], 0);' % (a, ft)
        fmt, ft, fs, fd, fn = i.rs, i.rt, i.rd, i.sa, i.fn
        if fmt == 0:
            return self.W(i.rt, S32('(uint32_t)f[%d]' % fs))
        if fmt == 1:
            return self.W(i.rt, 'f[%d]' % fs)
        if fmt == 4:
            return 'f[%d] = (uint32_t)%s;' % (fs, self.R(i.rt))
        if fmt == 5:
            return 'f[%d] = %s;' % (fs, self.R(i.rt))
        if fmt in (2, 6):
            if fmt == 2:
                return self.W(i.rt, 'lift_cfc1()' if fs == 31 else '0ull')
            return 'lift_ctc1((uint32_t)%s);' % self.R(i.rt) if fs == 31 else None
        if fmt in (0x10, 0x11):
            d = fmt == 0x11
            G = 'FD(f[%d])' if d else 'FS(f[%d])'
            P = ('f[%d] = DF(%%s);' if d else 'f[%d] = SF(0, %%s);') % fd
            a, b = G % fs, G % ft
            ar = {0: '%s + %s', 1: '%s - %s', 2: '%s * %s', 3: '%s / %s'}
            if fn in ar:
                return P % (ar[fn] % (a, b))
            if fn in (0x15, 0x16):               # recip, rsqrt
                return P % ('1 / %s' % (a if fn == 0x15 else 'sqrt%s(%s)' % ('' if d else 'f', a)))
            one = {4: 'sqrt', 5: 'fabs'}
            if fn in one:
                return P % ('%s%s(%s)' % (one[fn], '' if d else 'f', a))
            if fn == 6:
                return 'f[%d] = f[%d];' % (fd, fs)
            if fn == 7:
                return P % ('-%s' % a)
            rl = {8: 'roundeven', 9: '', 10: 'ceil', 11: 'floor'}         # round.w and round.l: halves go to the even number
            if fn in rl:
                return 'f[%d] = lift_tol(%s(%s));' % (fd, rl[fn], a)
            rw = {12: 'roundeven', 13: '', 14: 'ceil', 15: 'floor'}
            if fn in rw:
                return 'f[%d] = lift_toi(%s(%s));' % (fd, rw[fn], a)
            if fn == 0x11:
                return 'if (fcc[%d] == %d) f[%d] = f[%d];' % ((i.w >> 18) & 7, (i.w >> 16) & 1, fd, fs)
            if fn == 0x12:
                return 'if (%s == 0) f[%d] = f[%d];' % (self.R(ft), fd, fs)
            if fn == 0x13:
                return 'if (%s != 0) f[%d] = f[%d];' % (self.R(ft), fd, fs)
            if fn == 0x20:
                return 'f[%d] = SF(0, (float)%s);' % (fd, a)
            if fn == 0x21:
                return 'f[%d] = DF((double)%s);' % (fd, a)
            if fn == 0x24:
                return 'f[%d] = lift_toi(lift_rint(%s));' % (fd, a)
            if fn == 0x25:
                return 'f[%d] = lift_tol(lift_rint(%s));' % (fd, a)
            if fn >= 0x30:
                return 'fcc[%d] = (%d && %s < %s) || (%d && %s == %s) || (%d && (%s != %s || %s != %s));' % (
                    (i.w >> 8) & 7, (fn >> 2) & 1, a, b, (fn >> 1) & 1, a, b, fn & 1, a, a, b, b)
            raise Unsupported('fp funct 0x%x' % fn)
        if fmt in (0x14, 0x15):
            src = '(int32_t)(uint32_t)f[%d]' % fs if fmt == 0x14 else '(int64_t)f[%d]' % fs
            if fn == 0x20:
                return 'f[%d] = SF(0, (float)%s);' % (fd, src)
            if fn == 0x21:
                return 'f[%d] = DF((double)%s);' % (fd, src)
        raise Unsupported('fp fmt 0x%x funct 0x%x' % (fmt, fn))

    # ---- control ---------------------------------------------------------------------------
    def cond(self, i):
        a, b = self.R(i.rs), self.R(i.rt)
        if i.op in BR:
            k = BR[i.op]
            return {'eq': '%s == %s' % (a, b), 'ne': '%s != %s' % (a, b),
                    'lez': '(int64_t)%s <= 0' % a, 'gtz': '(int64_t)%s > 0' % a}[k]
        if i.op == 1:
            return '(int64_t)%s %s 0' % (a, '<' if i.rt in (0, 2) else '>=')
        return 'fcc[%d] == %d' % ((i.w >> 18) & 7, i.rt & 1)

    injmp = jumps = False

    def lift(self):
        img, insns = self.img, self.insns
        # a system call of the program's own, the way IRIX's libc writes them: li v0,number; syscall; bnez a3 to _cerror; jr ra
        if PW == 4 and len(insns) > 5 and insns[0].w >> 16 == 0x2402 and insns[1].w == 0x0c and insns[2].w >> 16 == 0x14e0 and insns[4].w == 0x03e00008:
            return PROTO % self.name + '\n{\n    return (uint64_t)(int64_t)lift_syscall(%d, %s);\n}' % (insns[0].w & 0xffff, ', '.join('(int32_t)a%d' % k for k in range(6)))
        self.frame = 0
        self.reg_frame = None
        for k, i in enumerate(insns):
            if i.op in (0x19, 0x09) and i.rs == 29 and i.rt == 29 and i.imm < 0:
                self.frame = -i.imm
                break
            if k and i.op == 0 and i.fn == 0x2f and i.rd == 29 and i.rs == 29 and insns[k - 1].op == 0x0d and \
                    insns[k - 1].rs == 0 and insns[k - 1].rt == i.rt:
                self.frame = insns[k - 1].immu
                self.reg_frame = i.rt
                break
        F = self.frame
        # a function that homes its argument registers at the top of the frame walks them with a va_list: the
        # caller's stack arguments have to follow them in memory
        homes = {i.rt for i in insns if i.op == 0x3f and i.rs == 29 and 5 <= i.rt <= 11 and i.imm == F - 8 * (12 - i.rt)}
        # ... and so does one that takes the address of the end of its frame (a frame pointer, alloca)
        beyond = any(i.op in (0x19, 0x09) and i.rs == 29 and i.rt != 29 and i.imm >= F for i in insns)
        # ... and one whose last register argument and the first on the stack are one structure, passed by value: it keeps the register
        # at the end of its frame and reads the structure through its address
        def across():
            at = {}
            for i in insns:
                if i.op in (0x19, 0x09) and i.rs == 29 and F - 64 <= i.imm < F:
                    at[i.rt] = i.imm
                    continue
                if (i.op in self.LD or i.op in (0x31, 0x35)) and i.rs != 29 and i.rs in at and at[i.rs] + i.imm >= F:
                    return True
                at.pop(i.rd if i.op == 0 else i.rt if i.op in self.LD or 0x08 <= i.op <= 0x0f or i.op == 0x19 else None, None)
            return False
        self.va = beyond or F > 0 and ({10, 11} <= homes or 11 in homes and across())
        # the stack pointer moves while the function runs (alloca, or a frame pointer restored into it): then it
        # is a real variable, and the frame sits above a reserve that the function may grow into
        def moves_sp(i):
            if i.op in (0x19, 0x09) and i.rt == 29:
                return not (i.rs == 29 and abs(i.imm) == F)
            if i.op == 0 and i.rd == 29 and i.fn not in (8, 9, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f) and i.w:
                return not (i.rs == 29 and self.reg_frame == i.rt)
            return i.op in self.LD and i.rt == 29
        self.dyn = any(moves_sp(i) for i in insns)
        if self.dyn:
            self.va = F > 0
        self.fsize = F + 8 * VA_SLOTS if self.va else F
        self.nstack = 0
        self.jumping = False
        # Outgoing stack arguments are the slots at the bottom of the frame that the function only stores to: it
        # never loads them back and never takes their address.  A narrow store there (an int written to the last
        # four bytes of its slot, the big-endian lane) is widened to the whole slot, which is what the callee reads.
        # The same for the ninth floating-point argument and those after it (swc1: the first four bytes of the slot; sdc1).
        stored, used, floats, parts = set(), set(), set(), set()
        lim = min(8 * VA_SLOTS, F)
        for i in insns:
            if i.rs != 29 or not 0 <= i.imm < lim:
                continue
            if i.op in self.ST and (i.rt != 28 or self.gpafter is not None):
                stored.add(i.imm // 8)
                if i.imm % 8 + self.ST[i.op][1] != 8:
                    parts.add(i.imm // 8)
            elif i.op == 0x39 and i.imm % 8 == 0 or i.op == 0x3d:
                floats.add(i.imm // 8)
            elif i.op in self.LD or i.op in (0x31, 0x35, 0x39, 0x1a, 0x1b, 0x2c, 0x2d):
                used.add(i.imm // 8)
            elif i.op in (0x19, 0x09) and i.rt != 29:
                used.update(range(i.imm // 8, lim // 8))
        floats = {k for k in floats - used if k < 8}
        self.floatargs = set() if self.dyn else floats
        self.outargs = set() if self.dyn else stored - used
        # a structure passed by value lies there in its own words, not one number to a slot: put in piece by piece, or through its address
        self.structargs = parts | used & stored
        # The first eight slots are passed on whatever else happens to them; further up are locals and saved registers
        # too, so there only the slots that look like arguments count (long XtVaCreateWidget lists).
        self.out_slots = max([k + 1 for k in stored | floats if k < 8] + [k + 1 for k in stored - used], default=0)       # with a frame pointer too: its locals are reached through that
        # A callee-saved register that the function sets once, from the GOT, holds that address for the whole
        # function (a function pointer or a table base kept across a loop); reloading it from the frame on the way
        # out does not count.
        defs = defaultdict(list)
        for i in insns:
            if is_control(i) or not i.w:
                continue
            if i.op in self.LD or i.op in (0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x18, 0x19, 0x1a):
                dst = i.rt
            elif i.op == 0 and i.fn not in (0x08, 0x09, 0x11, 0x13, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f) and i.fn < 0x30 or \
                    (i.op == 0 and i.fn >= 0x38):
                dst = i.rd
            elif i.op == 0x11 and i.rs in (0, 1, 2):
                dst = i.rt
            else:
                continue
            if dst in (16, 17, 18, 19, 20, 21, 22, 23, 30) and not (i.op == 0x37 and i.rs == 29):
                defs[dst].append(i)
        e = img.elf
        for reg, dl in defs.items():
            i = dl[0]
            if len(dl) != 1 or i.op != ldp() or i.rs != 28 or not self.is_gp(i.addr) or not (img.in_got(self.gp + i.imm)):
                continue
            kind, v = e.got_entry((self.gp + i.imm - img.got_lo) // PW)
            if kind == 'local':
                self.fixed[reg] = (v, True)
            elif not v['shndx'] and v['name']:
                self.fixedsym[reg] = v['name']
            elif v['shndx'] and not img.in_text(v['value']):
                self.fixed[reg] = (v['value'], True)
        self.symflow = self.sym_flow()
        self.defs = defs
        self.labels = set(img.inner.get(self.addr, ()))
        self.sources = defaultdict(int)       # label -> branches that go there
        self.arrive = defaultdict(list)       # label -> what $t9 was known to hold at each of them so far
        dead = False                          # the instruction before went elsewhere for good
        for k, i in enumerate(insns):
            if is_control(i) and k + 1 >= len(insns):
                raise Unsupported('control transfer without delay slot')
            if is_branch(i) and self.addr <= btarget(i) < self.end:
                self.labels.add(btarget(i))
                self.sources[btarget(i)] += 1
            if i.op == 2 and self.addr <= jtarget(i) < self.end:
                self.labels.add(jtarget(i))
                self.sources[jtarget(i)] += 1
        body = []
        k = 0
        # PIC entry convention: $t9 holds the function's own address, from which a function without a frame
        # computes the GOT pointer into any register
        self.const = {} if self.addr in self.labels else {25: (self.addr, True)}
        entry_done = self.addr in self.labels
        while k < len(insns):
            i = insns[k]
            if i.addr in self.labels:
                if not entry_done:
                    # the code before the first label runs once, in order: what it leaves in a callee-saved
                    # register that nothing later writes holds for the rest of the function
                    entry_done = True
                    for reg in (16, 17, 18, 19, 20, 21, 22, 23, 30):
                        if all(x.addr < i.addr for x in self.defs.get(reg, ())):
                            if reg in self.const:
                                self.fixed[reg] = self.const[reg]
                            if reg in self.symreg:
                                self.fixedsym[reg] = self.symreg[reg]
                # Which imported function $t9 holds survives where every way in agrees on it: the compiler loads it on
                # both sides of a branch and calls behind it (atof in libwebviewer, whose result was dropped).
                # A branch further down has not been seen yet: its delay slot tells (drand48 in ep).
                later = [self.t9_after(j) for j in insns if j.addr >= i.addr and is_branch(j) and btarget(j) == i.addr]
                ways = self.arrive[i.addr] + later + ([] if dead else [self.symreg.get(25)])
                known = i.addr not in img.inner.get(self.addr, ()) and len(self.arrive[i.addr]) + len(later) == self.sources[i.addr] and \
                    len(set(ways)) == 1 and ways[0]
                dead = False
                self.const = {}
                self.symreg = {25: known} if known else {}
                self.shifted = {}
                self.rowbase = {}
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
                # A short loop that only looks at memory waits for somebody else: a chip, another process.  The compiler must read again.
                if btarget(i) <= i.addr and i.addr - btarget(i) < 64:
                    loop = [self.by[x] for x in range(btarget(i), i.addr + 8, 4) if x in self.by]
                    if any(x.op in self.LD for x in loop) and not any(x.op in self.ST or x.op == 3 or x.op == 0 and x.fn in (8, 9) for x in loop):
                        g = '{ __asm__ __volatile__("" ::: "memory"); %s }' % g
                if always:
                    body.append('    %s %s' % (ds, g))
                    dead = True
                elif is_likely(i):
                    body.append('    if (%s) { %s %s }' % (c, ds, g))
                    self.const, self.symreg = saved, savedsym      # the delay slot did not run on the fall-through path
                else:
                    body.append('    { int c_ = %s; %s if (c_) %s }' % (c, ds, g))
            elif is_bal(i):
                if i.rs != 0:
                    raise Unsupported('conditional branch and link')
                t = btarget(i)
                if t not in img.fstart:
                    raise Unsupported('bal into a function')
                ds = self.stmt(d) or ''
                body.append('    %s %s' % (ds, self.call(img.direct(t), wide=True)))
                self.const = {}
                self.symreg = {}
            elif i.op == 0 and i.fn == 9:        # jalr
                self.at = i.addr
                name = self.symbol_in(i.rs)
                kk = self.K(i.rs)
                tv = self.R(i.rs) if name or (kk and kk[1] and kk[0] in img.fstart) else 'XL(%s)' % self.R(i.rs)
                ds = self.stmt(d) or ''
                if PW == 4 and kk and kk[1] and kk[0] in img.fstart:
                    body.append('    { %s %s }' % (ds, self.call(img.fstart[kk[0]], wide=True)))
                elif PW == 4 and name in img.lifted_names:
                    img.wide_used.add(name)
                    body.append('    { %s %s }' % (ds, self.call('lw_' + name, wide=True)))
                else:
                    if self.addr in img.popped:
                        body.append('    { uint64_t t_ = %s, k_ = r2; %s %s if (lift_popped) { lift_popped = 0; r2 = k_; %s } }' % (tv, ds, self.call('t_', name), self.ret()))
                    else:
                        body.append('    { uint64_t t_ = %s; %s %s }' % (tv, ds, self.call('t_', name)))
                self.const = {}
                self.symreg = {}
            elif i.op == 0 and i.fn == 8:        # jr
                ds = self.stmt(d) or ''
                dead = True
                if i.ret:
                    body.append('    %s %s' % (ds, self.ret()))
                else:
                    self.at = i.addr
                    name = self.symbol_in(i.rs)
                    cases = ''.join(' case 0x%xull: goto L_%x;' % (t, t) for t in sorted(img.inner.get(self.addr, ())))
                    # a return address is always 0 here (nothing ever puts one into r31): a jump to 0 is a return that plain_returns did not see
                    body.append('    { uint64_t t_ = %s; %s if (!(uint32_t)t_) { %s } switch (XO(t_)) {%s default: %s } }' % (
                        self.R(i.rs), ds, self.ret(), cases, self.tail('t_' if name else 'XL(t_)', name)))
            elif i.op == 3:                      # jal: programs call their own functions this way
                t = jtarget(i)
                if t not in img.fstart:
                    raise Unsupported('jal into a function')
                ds = self.stmt(d) or ''
                body.append('    %s %s' % (ds, self.call(img.direct(t), wide=True)))
                self.const = {}
                self.symreg = {}
            else:                                # j
                ds = self.stmt(d) or ''
                body.append('    %s %s' % (ds, self.goto(jtarget(i))))
                dead = True
            k += 2
            if d.addr in self.labels:            # something branches to the delay slot itself
                self.const = {}
                self.symreg = {}
                s = self.stmt(d)
                body.append('    goto N_%x; L_%x:; %s N_%x:;' % (d.addr, d.addr, s or '', d.addr))
        body.append('    ' + self.ret())
        out = [PROTO % self.name, '{']
        out.append('    uint64_t ' + ', '.join('r%d = 0' % n for n in range(1, 32) if n not in (28, 29)) + (', r28 = %s' % self.img.addr_c(self.gp) if self.gpafter is not None else '') + ', lo = 0, hi = 0;')
        if self.jumps:
            out.append('    volatile uint64_t sj_[%d];' % (len(self.SAVED) + 12))
        out.append('    (void)lo; (void)hi; ' + ' '.join('r%d = a%d;' % (4 + k, k) for k in range(NARGS)))
        if self.addr in self.img.hooks:
            out.append('    %s(a0);' % self.img.hooks[self.addr])
        nst = VA_SLOTS if self.va else self.nstack
        self.img.nstk[self.addr] = nst
        if nst:
            out.append('    uint64_t ' + ', '.join('s%d' % k for k in range(nst)) + ';')
            out.append('    { va_list ap_; va_start(ap_, a7); ' + ' '.join('s%d = va_arg(ap_, uint64_t);' % k for k in range(nst)) + ' va_end(ap_); }')
        if self.dyn:
            out.append('    uint8_t fbuf_[%d] __attribute__((aligned(16))); uint8_t *frame = fbuf_ + %d; uint64_t r29 = ' % (
                DYN_RESERVE + max(self.fsize, 16), DYN_RESERVE) + ADDR % 'frame' + ';')
        else:
            out.append('    uint8_t frame[%d] __attribute__((aligned(16))); (void)frame;' % max(self.fsize, 16))
        out.append('    __builtin_memset(&SH(frame), 0, %d);' % ((max(self.fsize, 16) + 7) // 8))
        # and no states left behind: native frames use the same stack and hand out pointers into it
        if self.dyn:
            out.append('    struct lift_fr fr_ __attribute__((cleanup(lift_fr_done))) = {fbuf_, %d}; (void)fr_;' % ((DYN_RESERVE + max(self.fsize, 16) + 7) // 8))
        else:
            out.append('    struct lift_fr fr_ __attribute__((cleanup(lift_fr_done))) = {frame, %d}; (void)fr_;' % ((max(self.fsize, 16) + 7) // 8))
        out.append('    lift_tag tx = 0' + ''.join(', t%d = 0' % n for n in sorted(self.tagged)) + '; (void)tx;')
        if self.va:
            out.append('    ' + ' '.join('*(uint64_t *)(frame + %d) = s%d; SH(frame + %d) = ST_Q;' % (F + 8 * k, k, F + 8 * k) for k in range(VA_SLOTS)))
        if self.fp:
            out.append('    uint64_t f[32] = {0}; int fcc[8] = {0}; (void)fcc; ' +
                       ' '.join('f[%d] = lift_fpa[%d];' % (12 + k, k) for k in range(8)))
        body = self.second_result(body)
        text = '\n'.join(out + body + ['}'])
        missing = [t for t in self.labels if ('L_%x:;' % t) not in text]
        if missing:
            raise Unsupported('branch into a delay slot or between instructions')
        if self.addr in self.img.replaced:
            return PROTO % self.name + '\n{\n    return (uint64_t)(int64_t)%s(a0, a1, a2, a3);\n}' % self.img.replaced[self.addr]
        return text


def Insn2(i):
    """The load/store view of a coprocessor memory instruction (same base and offset fields)."""
    return i


def swap_data(img):
    """Big-endian to little-endian for the bytes that carry no relocation.  The unit is what the code was seen
    to access at that address (8, 4, 2 bytes, or single bytes); strings stay; everything else is taken as
    32-bit words, 64-bit in .lit8."""
    e = img.elf
    blob = bytearray(img.hi - img.data_lo)
    img.states = bytearray((img.hi - img.data_lo + 7) // 8)       # shadow byte of every cell of the initial data

    def state(a, unit):
        c, o = (a - img.data_lo) // 8, (a - img.data_lo) % 8
        h = o // 4
        if unit == 8:
            img.states[c] = 0x0f
        elif unit == 4:
            img.states[c] = (img.states[c] & ~(3 << (2 * h)) & ~(3 << (4 + 2 * h))) | (1 << (2 * h))
        else:                                 # narrower units: a 16-bit value, or single bytes
            img.states[c] = (img.states[c] & ~(3 << (2 * h))) | (2 << (2 * h)) | ((0x10 << (o // 2)) if unit == 2 else 0)
    # Tables indexed by row: the field seen in the code repeats every row.  The table ends where something else is
    # known to start: an exported symbol, typed data, or the end of the section.
    bounds = sorted({s_['value'] for s_ in e.dynsyms if s_['shndx'] and img.data_lo <= s_['value'] < img.hi} |
                    {s_['addr'] + s_['size'] for s_ in img.datasecs})
    import bisect
    for (a0, row), ws in sorted(img.arrays.items()):
        if not (img.data_lo <= a0 < img.hi):
            continue
        end = bounds[bisect.bisect_right(bounds, a0)] if bisect.bisect_right(bounds, a0) < len(bounds) else img.hi
        a = a0
        while a < end and a not in img.typed and (a - a % 8) not in img.covered and (a - a0) // row < 8192:
            if not img.width.get(a) or a == a0:
                img.width[a] |= ws
            a += row
    targets = {e.ptr(a) for a in img.rel} | img.formed
    for s in img.datasecs:
        if s['type'] == 8:
            continue
        b = bytearray(e.data[s['off']:s['off'] + s['size']])
        n = len(b)
        strs = nm_swap.string_mask(b, aligned_start=True) if s['name'] in ('.data', '.rodata', '.srdata', '.sdata') else bytearray(n)
        base = s['addr']
        # Two or three printable bytes at the end of a word, alone between zeros, are a number unless something refers to
        # them: 00002040 in Xt's table of event masks is not the text " @".
        i = 0
        while i < n:
            if not strs[i]:
                i += 1
                continue
            j = i
            while j < n and strs[j]:
                j += 1
            if j - i <= 4 and (base + i) % 4 and base + i not in targets and b[j - 1] == 0 and not any(b[i & -4:i]):
                strs[i:j] = bytes(j - i)
            i = j
        # A short string right behind a number ("3" after 0000000f) looks like another number.  When a pointer or the
        # code refers to its first byte, and nothing loads it as a number, it is a string.
        for a in targets:
            i = a - base
            if 0 <= i < n and not strs[i] and not img.width.get(a) and a not in img.typed and (a - a % 8) not in img.covered:
                j = i
                while j < n and nm_swap.is_text(b, j):
                    j += 1
                if j == i and a % 4 == 0 and b[i] in (7, 8, 0x1b, 0x7f) and b[i + 1:i + 4] == b'\0\0\0':
                    strs[i:i + 4] = b'\1' * 4   # what a key sends: BEL, BS, ESC, DEL on its own
                if i < j < n and b[j] == 0 and (j - i >= 2 or b[i + 1:(i | 3) + 1].count(0) == (i | 3) - i):
                    strs[i:j + 1] = b'\1' * (j + 1 - i)
        # 0.5 is 3f000000, "?" as a text; 0.625 is "? ", 0.125 is ">", 8.0 is "A".  Such a word is a number when the code loads it into a
        # floating-point register, when nothing refers to it and it stands in a row of numbers, or when such a row begins with it.
        def numeric(i):                         # 0: not like a float; 1: could be one, or a text; 2: a float; 3: zero; 4: a word
            if i < 0 or i + 4 > n or base + i in img.rel:
                return 0
            v = b[i:i + 4]
            if v == b'\0\0\0\0':
                return 3
            if not 0x38 <= v[0] & 0x7f <= 0x4a:
                return 0
            letters = next((k for k in range(4) if not nm_swap.is_text(v, k)), 4)
            if letters and not any(v[letters:]):
                return 1 if letters < 3 else 4  # EST, HSV, ELSE: words, unless the code says otherwise
            return 2
        for i in range(-base % 4, n - 3, 4):
            a, kind = base + i, numeric(i) if strs[i] else 0
            sure = a in img.floats
            if kind != 1 and not (kind == 4 and sure and b[i + 3] == 0) or (i and strs[i - 1] and b[i - 1]):
                continue
            if not sure:
                run, k = [], i + 4              # what follows, as long as nothing else begins there
                while base + k not in targets and numeric(k) in (1, 2, 3) and len(run) < 16:
                    run.append(numeric(k))
                    k += 4
                if a in targets:
                    sure = any(r == 2 for r in run) or run.count(1) >= 2
                else:
                    back, k = [], i - 4
                    while numeric(k) in (1, 2, 3) and len(back) < 16:
                        back.append(numeric(k))
                        if base + k in targets:
                            break
                        k -= 4
                    sure = 2 in run + back or (run + back).count(1) >= 2
            if sure:
                strs[i:i + 4] = b'\0' * 4
                img.saved_floats.append((a, bytes(b[i:i + 4])))
        i = 0
        while i < n:
            a = base + i
            if a in img.rel and i + PW <= n:
                state(a, PW)
                i += PW
                continue
            w = img.width.get(a, ())
            if a in img.typed:
                unit = img.typed[a]
            elif (a - a % 8) in img.covered:
                unit = 1                          # inside a typed record, not the start of a field wider than a byte
            elif PW == 8 and a % 8 == 0 and i + 8 <= n and b[i:i + 4] == b'\xff\xff\xff\xff' and b[i + 4] & 0x80 and not w:
                unit = 8                          # a small negative 64-bit value (FAST_QUARKS names are stored like this)
            else:
                unit = 8 if (8 in w or s['name'] == '.lit8') else 4 if 4 in w else 2 if 2 in w else 1 if 1 in w else 4
                if not w and unit == 4 and any(img.width.get(a + k) for k in (1, 2, 3)):
                    unit = 1                      # something narrower starts inside this word: not a 32-bit value
            # What is not at an address for its size is not such a number: the names "x" and "y" behind "window" in XtStrings,
            # single letters, which no rule above takes for text.
            if unit == 8 and a % 8 == 4:
                unit = 4
            elif a % unit:
                unit = 1
            if unit > 1 and i + unit <= n and not any(strs[i:i + unit]) and not any((a + k) in img.rel for k in range(1, unit)):
                b[i:i + unit] = b[i:i + unit][::-1]
                state(a, unit if a % unit == 0 else 1)
                i += unit
            else:
                state(a, 1)
                i += 1
        blob[base - img.data_lo:base - img.data_lo + n] = b
    if img.saved_floats and os.environ.get('LIFT_FLOATS'):
        with open(os.environ['LIFT_FLOATS'], 'a') as f:
            f.write(''.join('%s %x %s %s\n' % (img.name, a, v.hex(), 'loaded' if a in img.floats else 'near') for a, v in img.saved_floats))
    return blob


def emit_data(img, blob, w):
    e = img.elf
    name = img.name
    PTR = '\t.quad ' if PW == 8 else '\t.long '
    # Code addresses of the original are image-relative too (addr_c): the range below the image stands for the
    # original code.  It holds a jump to the lifted function at the place of every function start, so a function
    # address that the code forms at run time (GOT page plus offset) is a real, callable address for everyone,
    # native code included.  One section, so the distance to the image is exact; the libc layer's loader hook is
    # not needed, the constructor in code.c makes the jump area read-only.
    # The code area comes before the data, or after it for the few objects that were laid out that way (IGLOO's libgl).
    label = lambda what: w.write('\t.globl %s_%s\n\t.hidden %s_%s\n%s_%s:\n' % ((what, name) * 3))
    w.write('\t.section .lift_%s,"awx",@progbits\n\t.balign 4096\n' % name)

    def code_area(base):                       # base: place of the address data_lo in the section
        for a, _ in img.funcs:
            w.write('\t.org %d, 0xcc\n\tjmp %s\n' % (base + a - img.data_lo, img.entry(a)))
    if not img.data_first:
        pad = img.data_lo - img.tlo + -(img.data_lo - img.tlo) % 4096
        label('__tramp')
        code_area(pad)
        w.write('\t.org %d, 0xcc\n' % pad)
        label('__tramp_end')
    label('__img')
    off, total = 0, len(blob)
    while off < total:
        a = img.data_lo + off
        if a in img.rel and off + PW <= total:
            v = e.ptr(a)
            k = img.rel[a]
            if k < 0:                              # a GOT slot
                kind, g = e.got_entry(-1 - k)
                if kind == 'global' and not g['shndx']:
                    m = re.fullmatch(r'__elf_(size|vaddr)_(\w+)', g['name'] or '')
                    sec = e.byname.get(m.group(2)) if m else None
                    if m and m.group(1) == 'size':
                        w.write(PTR + '%d\n' % (sec['size'] if sec else 0))
                    elif m:
                        w.write(PTR + '%s\n' % (img.addr_s(sec['addr']) if sec else '0'))
                    else:
                        w.write(PTR + '%s\n' % (g['name'] or '0'))
                else:
                    t = g if kind == 'local' else g['value']
                    if t in img.fstart:
                        w.write(PTR + '%s\n' % img.entry(t))
                    elif img.a0 - 0x10000 <= t < img.a1 + 0x10000:
                        w.write(PTR + '__img_%s + %d\n' % (name, t - img.data_lo))
                    else:
                        w.write(PTR + '0x%x\n' % t)
                off += PW
                continue
            sym = e.dynsyms[k] if k < len(e.dynsyms) else None
            if sym is not None and k >= e.gotsym and not sym['shndx'] and sym['name']:
                # the word holds the address the symbol had when the object was quickstarted
                slot = e.slot_of.get(k) if getattr(e, 'aux_gots', None) else e.pltgot + PW * (e.local_gotno + k - e.gotsym)
                add = (v - (e.ptr(slot) if slot else 0)) & ((1 << 8 * PW) - 1)
                if add & (1 << (8 * PW - 1)):
                    add -= 1 << 8 * PW
                w.write(PTR + '%s + %d\n' % (sym['name'], add))
            else:
                w.write(PTR + '%s\n' % img.addr_s(v))
            off += PW
            continue
        n = 0
        while off + n < total and (img.data_lo + off + n) not in img.rel and n < 16:
            n += 1
        w.write('\t.byte %s\n' % ','.join(str(x) for x in blob[off:off + n]))
        off += n
    if img.data_first:
        page = (img.tlo - img.data_lo) & -4096
        assert page >= total, 'code and data share a page'
        w.write('\t.org %d, 0xcc\n' % page)
        label('__tramp')
        code_area(0)
        w.write('\t.org %d, 0xcc\n' % ((img.thi - img.data_lo + 4095) & -4096))
        label('__tramp_end')
    for s in e.dynsyms:
        if not s['name'] or not s['shndx'] or s['name'].startswith('.'):
            continue
        if s['type'] == 2 and s['value'] in img.fstart:
            continue
        if img.data_lo <= s['value'] < img.hi:
            w.write('\t.globl %s\n\t.set %s, __img_%s + %d\n\t.type %s,@object\n' % (
                s['name'], s['name'], name, s['value'] - img.data_lo, s['name']))
            if s['size']:
                w.write('\t.size %s,%d\n' % (s['name'], s['size']))
    w.write('\t.section .note.GNU-stack,"",@progbits\n')


def main():
    args = sys.argv[1:]
    path, out = args[0], Path(args[1])
    name = args[args.index('--name') + 1] if '--name' in args else re.sub(r'[^A-Za-z0-9]', '_', Path(path).name)
    out.mkdir(parents=True, exist_ok=True)
    (out / 'lift64_mem.h').write_text((here / 'lift64_mem.h').read_text())
    img = Image(path, name)
    if PW == 4:
        global ADDR
        ADDR = '(uint64_t)(int64_t)(int32_t)(uintptr_t)%s'
    if '--protos' in args:
        img.protos.update(json.loads(Path(args[args.index('--protos') + 1]).read_text()))
    if 'inet_ntoa' in img.protos:             # takes a structure by value: the high half of the register
        img.protos['inet_ntoa'] = {'ret': 'p', 'args': ['q8']}
    if PW == 4 and 'dbm_open' in img.syms_wanted():   # ndbm's datum, two words in one register, both ways
        img.protos.update({'dbm_open': {'ret': 'p', 'args': ['p', 'i4', 'i4']}, 'dbm_close': {'ret': 'v', 'args': ['p']}, 'dbm_fetch': {'ret': 'q8', 'args': ['p', 'q8']},
                           'dbm_store': {'ret': 'i4', 'args': ['p', 'q8', 'q8', 'i4']}, 'dbm_delete': {'ret': 'i4', 'args': ['p', 'q8']},
                           'dbm_firstkey': {'ret': 'q8', 'args': ['p']}, 'dbm_nextkey': {'ret': 'q8', 'args': ['p']}})
    for i, a in enumerate(args):
        if a == '--lifted':                   # --lifted LIB.so: an IRIX library that is lifted too; its functions are
            for x in Elf(args[i + 1]).dynsyms:    # called like any lifted function, not like native ones
                if x['shndx'] and x['name']:
                    img.protos.pop(x['name'], None)
                    if x['type'] == 2:
                        img.lifted_names.add(x['name'])
    img.wrapped = set(Path(args[args.index('--wrapped') + 1]).read_text().split()) if '--wrapped' in args else set()
    if '--wrapped' in args:
        # functions the libc layer provides itself take IRIX layouts and look after the memory states themselves
        for n in Path(args[args.index('--wrapped') + 1]).read_text().split():
            img.protos.get(n, {}).pop('ptr', None)
    for i, a in enumerate(args):
        if a == '--hook':                     # --hook FUNCTION=NATIVE: call NATIVE(a0) on entry to the exported FUNCTION
            fn, native = args[i + 1].split('=')
            hit = [x['value'] for x in img.elf.dynsyms if x['name'] == fn and x['shndx']]
            if not hit or hit[0] not in img.fstart:
                sys.exit('--hook: %s is not a function of this object' % fn)
            img.hooks[hit[0]] = native
        if a == '--replace':                  # an absent function is no error: the option goes with the library, not its version
            fn, native = args[i + 1].split('=')
            if fn.startswith('0x'):                   # one without a name
                img.replaced.update({int(fn, 16): native} if int(fn, 16) in img.fstart else {})
            img.replaced.update((x['value'], native) for x in img.elf.dynsyms if x['name'] == fn and x['shndx'] and x['value'] in img.fstart)
    if '--types' in args:
        print('typed records: %d' % img.load_types(args[args.index('--types') + 1], [args[i + 1] for i, a in enumerate(args) if a == '--like']))
    bodies, failed = [], []
    for addr, size in img.funcs:
        try:
            lf = Lifter(img, addr, size)
            body = lf.lift()
            if not lf.fp and re.search(r'\bf\[\d', body):   # no FP instruction, but it calls or returns through FP registers
                lf = Lifter(img, addr, size)
                lf.fp = True
                body = lf.lift()
            bodies.append(body)
        except Unsupported as ex:
            failed.append((img.fstart[addr], str(ex)))
            bodies.append(PROTO % img.fstart[addr] + ' { abort(); } /* %s */' % ex)
    e = img.elf
    with open(out / 'code.c', 'w') as w:
        w.write('#include <stdint.h>\n#include <stdarg.h>\n#include <math.h>\nextern double roundeven(double);\n')
        w.write('extern void abort(void);\n')
        w.write('extern int32_t lift_syscall(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t);\n')
        w.write('extern void sincos(double, double *, double *), sincosf(float, float *, float *);\n')
        w.write('extern long double strtold(const char *, char **);\n')
        w.write('static inline float FS(uint64_t v) { union { uint32_t u; float f; } x; x.u = (uint32_t)v; return x.f; }\n')
        w.write('static inline double FD(uint64_t v) { union { uint64_t u; double d; } x; x.u = v; return x.d; }\n')
        w.write('static inline uint64_t SF(uint64_t o, float v) { union { uint32_t u; float f; } x; x.f = v; return x.u; }\n')
        w.write('static inline uint64_t DF(double v) { union { uint64_t u; double d; } x; x.d = v; return x.u; }\n')
        if PW == 4:                            # printf and its relations with the whole registers of the arguments (libc.so.1)
            w.write('extern int lift_printf(uint32_t, const uint64_t *), lift_fprintf(uint32_t, uint32_t, const uint64_t *), '
                    'lift_sprintf(uint32_t, uint32_t, const uint64_t *), lift_snprintf(uint32_t, uint32_t, uint32_t, const uint64_t *);\n')
        if img.popped:
            w.write('static __thread int lift_popped;\n')
        w.write('#define LTLS __attribute__((weak, tls_model("initial-exec")))\n'
                '__thread uint64_t lift_fpa[8] LTLS; __thread uint64_t lift_fpr LTLS; __thread uint64_t lift_r3 LTLS;\n')
        if PW == 4:
            w.write('__thread uint64_t lift_wa[16] LTLS; __thread uint64_t lift_wr LTLS; __thread uint32_t lift_wt LTLS; __thread uint32_t lift_wrt LTLS;\n'
                    'static __attribute__((noinline)) void lift_take(uint64_t *b, unsigned n) { unsigned k; lift_wt = 0; '
                    'for (k = 0; k < n; k++) if ((uint32_t)lift_wa[k] == (uint32_t)b[k]) b[k] = lift_wa[k]; }\n')
        w.write('extern char __img_%s[] __attribute__((visibility("hidden")));\n#define IMG __img_%s\n' % (name, name))
        w.write('#include "lift64_mem.h"\n')
        # Functions are declared as functions.  Called as data, i386 code would go through the PLT without EBX set to the GOT: that
        # worked only where EBX happened to hold it.
        called = {s['name'] for s in e.dynsyms if s['type'] == 2}
        for n_, c in sorted(img.syms.items(), key=lambda kv: int(kv[1][1:])):
            w.write('extern %s __asm__("%s")%s;\n' % ('void %s(void)' % c if n_ in called else 'char %s[]' % c, n_,
                                                          ' __attribute__((returns_twice))' if n_ in called and n_ in ('setjmp', '_setjmp', 'sigsetjmp') else ''))
        for a, _ in img.funcs:
            w.write(PROTO % img.fstart[a] + ';\n')
            if PW == 4:
                w.write('uint64_t n_%08x();\n' % a)
        for n_ in sorted(img.wide_used):
            w.write('extern void lw_%s(void);\n' % n_)
        # an original code address that reaches a call (a pointer the lifter could not turn into a label)
        w.write('static const struct { uint64_t a; void *f; } xl_tab[] = {\n')
        for a, _ in img.funcs:
            w.write('    { 0x%xull, %s },\n' % (a, img.entry(a)))
        w.write('};\n')
        w.write('static __attribute__((noinline)) uint64_t xl_find(uint64_t t)\n{\n'
                '    unsigned lo = 0, hi = sizeof xl_tab / sizeof xl_tab[0];\n'
                '    while (lo < hi) { unsigned m = (lo + hi) / 2; if (xl_tab[m].a == t) return (uint64_t)(uintptr_t)xl_tab[m].f;'
                ' if (xl_tab[m].a < t) lo = m + 1; else hi = m; }\n    abort();\n}\n')
        w.write('/* a code address formed from an image-relative page: as an address of the original object */\n'
                'static inline uint64_t XO(uint64_t t) { uint64_t o = t - (uint64_t)(uintptr_t)IMG + 0x%xull; return o - 0x%xull < 0x%xull ? o : t; }\n' % (
                    img.data_lo, img.tlo, img.thi - img.tlo))
        w.write('static inline uint64_t XL(uint64_t t) { return t - 0x%xull < 0x%xull ? xl_find(t) : t; }\n' % (img.tlo, img.thi - img.tlo))
        w.write('extern char __tramp_%s[] __attribute__((visibility("hidden"))), __tramp_end_%s[] __attribute__((visibility("hidden")));\n' % (name, name))
        w.write('extern int mprotect(void *, unsigned long, int);\n'
                'static void __attribute__((constructor(102))) lift_tramp_%s(void) { mprotect(__tramp_%s, (unsigned long)(__tramp_end_%s - __tramp_%s), 5); }\n' % (name, name, name, name))
        # the typed class records, for native classes derived from them (lift_native_class in the libc layer)
        rows = []
        for k, (base, size, follow) in enumerate(sorted(img.class_recs)):
            fl = ', '.join('{%d, %d, %d, %d, %s}' % (f['ptr'], f['count'], f['count_size'], f['elem_size'],
                                                      img.mark_table([x for x in f['fields'] if x[1] > 1])) for f in follow)
            rows.append((k, base, size, len(follow), fl))
        for h in sorted(set(img.replaced.values())):
            w.write('extern int %s(uint64_t, uint64_t, uint64_t, uint64_t);\n' % h)
        for h in sorted(set(img.hooks.values())):
            w.write('extern void %s(uint64_t);\n' % h)
        for key, nm in img.marks.items():
            w.write('static const uint16_t %s[] = {%s 0xffff};\n' % (nm, ''.join('%d,%d, ' % f for f in key)))
        for k, base, size, nf, fl in rows:
            if nf:
                w.write('static const struct lift_follow lcf_%d[] = {%s};\n' % (k, fl))
        w.write('static const struct lift_class lc_tab[] = {\n')
        for k, base, size, nf, fl in rows:
            w.write('    {(const char *)(uintptr_t)%s, %d, %s, %d},\n' % (img.addr_c(base), size, 'lcf_%d' % k if nf else '0', nf))
        w.write('    {0, 0, 0, 0}\n};\n')
        w.write('extern void lift_class_register(const struct lift_class *, unsigned) __attribute__((weak));\n'
                'static void __attribute__((constructor(103))) lift_classes_%s(void) { if (lift_class_register) lift_class_register(lc_tab, %d); }\n' % (name, len(rows)))
        for b in bodies:
            w.write(b + '\n\n')
        if PW == 4:                            # the C-convention entries
            for a, _ in img.funcs:
                k = img.nstk.get(a, 0)
                ps = ['int32_t a%d' % j for j in range(NARGS)] + ['int32_t s%d' % j for j in range(k)]
                vs = ['(uint64_t)(int64_t)a%d' % j for j in range(NARGS)] + ['(uint64_t)(int64_t)s%d' % j for j in range(k)]
                w.write('uint64_t n_%08x(%s) { uint64_t b[] = {%s}, r; if (lift_wt == (uint32_t)(uintptr_t)n_%08x) lift_take(b, %d); '
                        'r = %s(%s); lift_wr = r; lift_wrt = (uint32_t)(uintptr_t)n_%08x; return r; }\n' % (
                            a, ', '.join(ps), ', '.join(vs[:16]), a, min(16, len(vs)), img.fstart[a],
                            ', '.join('b[%d]' % j if j < 16 else v for j, v in enumerate(vs)), a))
        for s in e.dynsyms:
            if s['name'] not in ('_init', '_fini') and s['name'] and s['shndx'] and s['type'] == 2 and s['value'] in img.fstart and re.fullmatch(r'[A-Za-z_$][\w$]*', s['name']):
                w.write('extern __typeof(%s) ex_%s __asm__("%s") __attribute__((alias("%s")));\n' % (img.entry(s['value']), s['name'], s['name'], img.entry(s['value'])))
                if PW == 4:
                    w.write('extern __typeof(%s) lw_%s __attribute__((alias("%s")));\n' % (img.fstart[s['value']], s['name'], img.fstart[s['value']]))
        ini, fin = e.dyn.get(12), e.dyn.get(13)
        if ini in img.fstart:
            w.write('static void __attribute__((constructor)) lift_init_%s(void) { %s(0, 0, 0, 0, 0, 0, 0, 0); }\n' % (name, img.fstart[ini]))
        if fin in img.fstart:
            w.write('static void __attribute__((destructor)) lift_fini_%s(void) { %s(0, 0, 0, 0, 0, 0, 0, 0); }\n' % (name, img.fstart[fin]))
    blob = swap_data(img)
    with open(out / 'data.s', 'w') as w:
        emit_data(img, blob, w)
    with open(out / 'code.c', 'a') as w:
        # the shadow of the initial data, in place before any lifted code runs
        w.write('static const uint8_t sh_init[] = {%s};\n' % ','.join(str(x) for x in img.states))
        w.write('static void __attribute__((constructor(102))) lift_shadow_%s(void) { __builtin_memcpy(&SH(IMG), sh_init, sizeof sh_init); }\n' % name)
    undef = sorted({s['name'] for s in e.dynsyms if s['name'] and not s['shndx']})
    (out / 'needed.json').write_text(json.dumps({'needed': e.needed, 'undef': undef, 'failed': failed}, indent=1))
    print('functions=%d lifted=%d unsupported=%d  needed=%s' % (len(img.funcs), len(img.funcs) - len(failed), len(failed), e.needed))
    for r, n in Counter(f[1] for f in failed).most_common(12):
        print('  %5d  %s' % (n, r))


if __name__ == '__main__':
    main()
