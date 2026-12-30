#!/usr/bin/env python3
"""The native IRIX desktop: IRIX's own programs and libraries as i386 Linux ones.  The Makefile at the top calls this.

    native.py check          is everything in its place?
    native.py build          the libc layer, the libraries, the programs
    native.py lift FILE...   only these N32 libraries or programs of IRIX, and the libraries they need
    native.py install [...]  see n32_install.py; needs root
    native.py status         what was built, and what misses what
    native.py test           the libc layer's own tests
    native.py clean          remove what was built

Where things are looked for, unless these variables say otherwise:
    IRIX_TREE     IRIX-TREE                          an unpacked IRIX 6.5 root (usr, lib32, sbin, ...)
    IRIX_SOURCE   irix-re/evidence/irix-657m-src     the source of IRIX 6.5.7 (a submodule)
    NATIVE_BUILD  build/native                       everything that is made

A library or program is lifted again when it, the lifter or the set of libc layer functions it calls changes, and linked
again when its object or the names of the layer do.  A long run can be stopped and goes on where it was.
"""
import fcntl
import hashlib
import json
import os
import re
import resource
import shutil
import struct
import subprocess
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
TREE = Path(os.environ.get('IRIX_TREE') or REPO / 'IRIX-TREE').absolute()
SOURCE = Path(os.environ.get('IRIX_SOURCE') or REPO / 'irix-re/evidence/irix-657m-src').absolute()
BUILD = Path(os.environ.get('NATIVE_BUILD') or REPO / 'build/native').absolute()
LIFT = REPO / 'irix-re/recomp/tools'
MEM = REPO / 'native-libs/nativemem'
OUT, BASE, WORK, BIN = BUILD / 'lib', BUILD / 'base', BUILD / 'work', BUILD / 'bin'
SLOTS = BUILD / 'so_locations'
sys.path[:0] = [str(LIFT), str(REPO / 'native-libs/tools')]
from elf_n32 import Elf                                    # noqa: E402
import n32_install as inst                                 # noqa: E402

# IGLOO is SGI's own IRIS GL on top of OpenGL, for machines without hardware for it
LIBDIRS = ['usr/gfx/arch/IGLOO32', 'usr/lib32', 'lib32', 'usr/lib32/mips3', 'usr/lib32/internal', 'usr/lib32/imdModels', 'usr/lib/devicelib', 'usr/lib32/mips3/dmedia/audioconverters', 'usr/sysadm/adminclass',
           'usr/sysadm/catalogdso', 'usr/sysadm/paneldso', 'usr/sysadm/taskdso', 'usr/sysadm/authdso', 'usr/lib32/savers/modules']
# the host's own, or ours from source
NATIVE = {'libX11.so.1': ['-lX11'], 'libXext.so': ['-lXext'], 'libm.so': ['-lm'], 'libc.so.1': [], 'libgen.so': [], 'libdl.so': ['-ldl'],
          'libpthread.so': ['-lpthread'],
          'libmalloc.so': []}      # SGI's faster malloc: beside ours there would be two, each with blocks that the other does not know
OURS = {'libaudio.so.1', 'libGL.so'}
CF = '-m32 -msse2 -mfpmath=sse -malign-double -std=gnu11 -O1 -fPIC -fno-strict-aliasing -fwrapv -w'.split()
HEADERS = ('stdio.h stdlib.h string.h strings.h unistd.h fcntl.h errno.h signal.h setjmp.h time.h ctype.h locale.h '
           'math.h pwd.h grp.h dirent.h netdb.h dlfcn.h wchar.h sys/stat.h sys/time.h sys/wait.h sys/select.h '
           'sys/socket.h sys/ioctl.h sys/mman.h netinet/in.h arpa/inet.h X11/Xlib.h X11/Xutil.h X11/Xresource.h '
           'X11/Xatom.h X11/extensions/shape.h GL/gl.h GL/glx.h GL/glu.h').split()
XHEADERS = ('stdio.h stdlib.h string.h strings.h unistd.h fcntl.h errno.h signal.h setjmp.h time.h ctype.h locale.h math.h pwd.h dirent.h '
            'netdb.h dlfcn.h wchar.h sys/stat.h sys/time.h sys/select.h sys/socket.h sys/ioctl.h sys/mman.h X11/Xlib.h X11/Xutil.h '
            'X11/Xresource.h X11/Xatom.h X11/Xlibint.h X11/Xlocale.h X11/extensions/shape.h').split()
# the base: class records of Xt and Motif are typed (nativemem/types), the C++ runtime stands alone
SPECIAL = {
    'libXt.so': {'name': 'Xt', 'headers': XHEADERS, 'types': MEM / 'types/Xt.types.json', 'lifted': [], 'args': ['--hook', 'XtInitializeWidgetClass=lift_native_class']},
    'libXm.so.1': {'name': 'Xm', 'headers': XHEADERS, 'types': MEM / 'types/Xm.types.json', 'lifted': ['libXt.so']},
    'libC.so.2': {'name': 'C', 'headers': XHEADERS, 'lifted': [], 'defsym': ('clog', 'irix_clog')},     # its clog is a stream, not libm's
    'libCsup.so': {'name': 'Csup', 'headers': [], 'lifted': []},
    # reads the tags of programs, of which there are now two kinds
    'libimdFtrDB.so': {'args': ['--replace', '_imdFtrGetElf32Tag=lift_elf_tag']},
    # goes into the background with the first window: see lift_gl_fork
    'libgl.so': {'rename': {'fork': 'lift_gl_fork'}},
    # wants to know which MIPS chip this is, and ends the program if it cannot find out; the inventory has only what is there
    'libfpe.so': {'rename': {'getinvent_r': 'lift_fpe_getinvent_r'}},
    # is the screen saver an N32 or an O32 program?
    'bin/haven': {'args': ['--replace', '0x10003bbc=lift_elf_n32']},
    # they call into plug-ins that they load themselves (IRIX's linker let that pass)
    'bin/sabgicons': {'with': ['SaDiskClass.so']},
    'bin/sharefinder': {'with': ['SaRemotePrinterClass.so', 'SaRemoteDirectoryClass.so']},
    # The hardware page of the System Manager puts "MIPS" in front of every processor and looks for that word in hinv's answer.
    # Its buffers have 16 characters.
    'bin/ghinvMain': {'text': [('CPU: MIPS', 'CPU: '), ('CPU: MIPS %s ', 'CPU: %15s '), ('FPU: MIPS', 'FPU: '), ('FPU: MIPS %s ', 'FPU: %15s '),
                               ('MHz MIPS ', 'MHz '), ('Unknown\0(', 'Unknown\0 '), (') Processor with MIPS ', 'Processor with '), (') Processor', 'Processor'),
                               (' with MIPS ', ' with '), ('%d %s MHZ %s Processor', '%d %s MHZ %*s %15[^P]')]},
}
def reworded(path, text):
    """The program with other words in it: whole strings, none longer than before."""
    b = bytearray(path.read_bytes())
    for old, new in text:
        o, n = b'\0' + old.encode() + b'\0', b'\0' + new.encode() + b'\0'
        if len(n) > len(o) or b.count(o) != 1:
            raise Failed('cannot change the text "%s"' % old)
        i = b.index(o)
        b[i:i + len(o)] = n.ljust(len(o), b'\0')
    return bytes(b)


def libc_names():
    """IRIX's libc has most functions under a second name with an underscore; its libraries use that one.  The host's own names."""
    global _libc
    if not _libc:
        lib = must(['gcc', '-m32', '-print-file-name=libc.so.6']).stdout.strip()
        _libc = {l.split()[-1].split('@')[0] for l in must(['nm', '-D', '--defined-only', lib]).stdout.splitlines()}
    return _libc


_libc = set()
RPATH = '%s:%s:%s' % (OUT, BASE, inst.PAD)                 # n32_install.py puts IRIX's directories in its place

# One compile of a large lifted library takes gigabytes.  Compiles share a budget of one unit per 2.5 GB of memory; one costs a unit
# per 12 MB of C, at least one, at most all of them, so the big ones run alone.
CPUS = os.cpu_count() or 2
BUDGET = max(1, min(CPUS, os.sysconf('SC_PAGE_SIZE') * os.sysconf('SC_PHYS_PAGES') // (5 << 29)))
_cv, _used = threading.Condition(), 0


class Failed(Exception):
    pass


def run(cmd, log=None, **kw):
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True, preexec_fn=lambda: (os.nice(10), resource.setrlimit(resource.RLIMIT_AS, (6 << 30, 6 << 30))) and None, **kw)
    if log:
        log.write('$ %s\n%s%s\n' % (' '.join(map(str, cmd)), r.stdout[-3000:], r.stderr[-6000:]))
        log.flush()
    return r


def must(cmd, **kw):
    r = run(cmd, **kw)
    if r.returncode:
        raise Failed('%s\n%s' % (' '.join(map(str, cmd))[:300], (r.stderr or r.stdout)[-1500:]))
    return r


def digest(*parts):
    h = hashlib.sha256()
    for p in parts:
        h.update(p.read_bytes() if isinstance(p, Path) else repr(p).encode())
        h.update(b'\0')
    return h.hexdigest()


def fresh(stamp, key, *files):
    return stamp.exists() and stamp.read_text() == key and all(f.exists() for f in files)


# ---- the IRIX tree -----------------------------------------------------------------------------------------------------------
def find_lib(name):
    for d in LIBDIRS:
        p = TREE / d / name
        if p.is_file():
            return p
    if name.endswith('.so'):                               # a development link that the tree lacks: libwio.so -> libwio.so.1
        for d in LIBDIRS:
            v = sorted((TREE / d).glob(name + '.[0-9]*'))
            if v:
                return v[-1]
    return None


def real(name):
    p = find_lib(name)
    return p.resolve().name if p else name


def needs(elf):
    """the libraries a file needs; for one that is nothing but a list of others (libmovie.so), those"""
    out = []
    for n in elf.needed:
        p = find_lib(n)
        e = Elf(str(p)) if p and is_n32(p) else None
        out += needs(e) if e and e.needed and not any(s['flags'] & 4 and s['size'] for s in e.sec) else [n]
    return list(dict.fromkeys(out))


def is_n32(p):
    try:
        b = open(p, 'rb').read(52)
    except OSError:
        return False
    return len(b) == 52 and b[:4] == b'\x7fELF' and b[4] == 1 and b[5] == 2 and struct.unpack('>H', b[18:20])[0] == 8 and struct.unpack('>I', b[36:40])[0] & 0x20 != 0


def plan():
    """programs {name: path} and libraries {file name: path}, with everything the libraries need or open by name"""
    progs = {n: (TREE / p.lstrip('/')).resolve() for n, p in inst.PROGS.items() if n not in inst.SOURCE}
    todo = list(SPECIAL)
    for n, p in progs.items():
        if p.is_file():
            todo += Elf(str(p)).needed + inst.BY_NAME.get(n, []) + SPECIAL.get('bin/' + n, {}).get('with', [])
    return progs, needed_by({}, todo)


def needed_by(libs, todo):
    """libs, and the libraries of these names with all that they need in turn"""
    while todo:
        p = find_lib(todo.pop())
        if not p:
            continue
        n = p.resolve().name
        if n in libs or n in NATIVE or n in OURS or not is_n32(p):
            continue
        libs[n] = p.resolve()
        todo += needs(Elf(str(p))) + inst.BY_NAME.get(n, [])
    return libs


# ---- check -------------------------------------------------------------------------------------------------------------------
def fetch_source():
    """the submodule, on the first run"""
    if not (SOURCE / 'irix').exists() and not os.environ.get('IRIX_SOURCE') and (REPO / '.git').exists():
        print('  fetching the submodule (170 MB, once)')
        run(['git', '-C', REPO, 'submodule', 'update', '--init', '--depth', '1', SOURCE.relative_to(REPO)])


def check():
    bad = []
    say = lambda ok, what, help='': (print('  %-4s %s' % ('ok' if ok else 'MISS', what)), ok or bad.append(help or what))
    print('IRIX files in', TREE)
    for f in ('usr/lib32/libXm.so.1', 'lib32/libc.so.1', 'usr/bin/X11/4Dwm', 'usr/sbin/fm', 'usr/lib32/internal/libimdIconPanel.so', 'usr/gfx/arch/IP32CRM32/libGL.so', 'usr/gfx/arch/IGLOO32/libgl.so'):
        say((TREE / f).exists(), f, '%s is missing. With the IRIX 6.5 CDs: make tree DIST=/where/they/are' % (TREE / f))
    if TREE.exists():
        progs, _ = plan()
        gone = [str(inst.PROGS[n]) for n, p in progs.items() if not p.is_file()]
        say(not gone, 'the %d programs to convert' % len(progs), 'Not in the tree: ' + ' '.join(gone))
    print('IRIX source in', SOURCE)
    fetch_source()
    for f in ('irix/lib/libc/src/gen/getinvent.c', 'eoe/lib/libgen/src/regcmp.c', 'eoe/cmd/sh/main.c', 'eoe/cmd/chkconfig/chkconfig.c'):
        say((SOURCE / f).exists(), f, 'Run: git submodule update --init %s' % SOURCE)
    print('tools')
    for t in ('gcc', 'ld', 'objcopy', 'nm', 'readelf', 'llvm-mc', 'patch', 'pkg-config'):
        say(shutil.which(t) is not None, t, 'Install %s.' % t)
    BUILD.mkdir(parents=True, exist_ok=True)
    t = BUILD / 'try.c'
    for lib, inc in (('c', 'stdio.h'), ('X11', 'X11/Xlib.h'), ('Xext', 'X11/extensions/shape.h'), ('crypt', 'crypt.h'), ('GL', 'GL/glx.h')):
        t.write_text('#include <stdio.h>\n#include <%s>\nint main(void) { return 0; }\n' % inc)
        link = ['-l' + lib] if lib != 'GL' else []          # only its header; the library is found when a program runs
        say(run(['gcc', '-m32', '-o', BUILD / 'try', t] + link).returncode == 0, '32-bit lib%s and <%s>' % (lib, inc),
            'A 32-bit (i386) lib%s with its headers is needed.' % lib)
    for lib, inc, pkg in (('png', 'png.h', 'libpng'), ('drm', 'xf86drm.h', 'libdrm')):
        t.write_text('#include <stdio.h>\n#include <%s>\nint main(void) { return 0; }\n' % inc)
        say(run(['gcc', '-I/usr/include/libdrm', '-o', BUILD / 'try', t, '-l' + lib]).returncode == 0, '%s and <%s>' % (pkg, inc), '%s with its headers is needed.' % pkg)
    for f in ('try', 'try.c'):
        (BUILD / f).unlink(missing_ok=True)
    if bad:
        print('\nNot yet:')
        for b in dict.fromkeys(bad):
            print('  -', b)
        raise Failed('%d things are missing' % len(set(bad)))
    print('Everything is in its place.')


# ---- the libc layer, the stand-ins for GL and audio -----------------------------------------------------------------------------
def rebase(*libs):
    if not SLOTS.exists():
        shutil.copy(REPO / 'native-libs/tools/so_locations', SLOTS)
    must(['python3', REPO / 'native-libs/tools/n32_rebase.py', SLOTS] + list(libs))


def newer(target, *sources):
    """Is the target older than one of the sources (files, or directories of files)?"""
    if not target.exists():
        return True
    t = target.stat().st_mtime
    return any(f.stat().st_mtime > t for s in sources for f in ([s] if s.is_file() else [x for x in s.rglob('*') if x.is_file()]))


def layer():
    BASE.mkdir(parents=True, exist_ok=True)
    src, lib = MEM / 'irixsrc', BASE / 'libc.so.1'
    env = dict(os.environ, IRIX_SOURCE=str(SOURCE))
    parts = [BASE / 'irixsrc' / f for f in ('getinvent.o', 'scaninvent.o', 'regcmp.o', 'regex.o', 'reg_compile.o', 'reg_step.o', 'rpc.o')]
    if any(newer(p, src) for p in parts):
        print('libc layer: parts from the IRIX source', flush=True)
        must([src / 'build.sh', '32', BASE / 'irixsrc'], env=env)
        must([src / 'build_rpc.sh', '32', BASE / 'irixsrc'], env=env)
    if newer(lib, MEM / 'shim', LIFT / 'lift64_mem.h', REPO / 'irix-re/recomp/runtime/IrixKernelInfo.c', REPO / 'irix-re/recomp/runtime/IrixKernelInfo.h',
             REPO / 'native-libs/patches/Xt/nm_fq_table.inc', *parts):
        print('libc layer: libc.so.1', flush=True)
        # plug-ins are opened by IRIX paths; here and once installed they are found next to this library
        must(['gcc', '-m32', '-g', '-O1', '-w', '-U_FORTIFY_SOURCE', '-fPIC', '-shared', '-Wl,-soname,libc.so.1', '-Wl,-rpath,$ORIGIN:$ORIGIN/internal:$ORIGIN/../lib',
              '-o', BASE / 'libc.so.1.new', MEM / 'shim/irixlibc64.c', REPO / 'irix-re/recomp/runtime/IrixKernelInfo.c', MEM / 'shim/irixlibc_more.c', MEM / 'shim/irixlibc_xext.c'] + parts
             + ['-lX11', '-ldl', '-lm', '-Wl,--no-undefined'])
        (BASE / 'libc.so.1.new').rename(lib)
        names = [l.split()[2][5:] for l in must(['nm', '-D', '--defined-only', lib]).stdout.splitlines() if len(l.split()) == 3 and l.split()[2].startswith('irix_')]
        (BASE / 'shimdefs.txt').write_text(''.join(n + '\n' for n in sorted(names)))
        rebase(lib)
    gfx = TREE / 'usr/gfx/arch'
    (BASE / 'libgl.so').unlink(missing_ok=True)             # the empty IRIS GL of earlier builds
    for name, files in (('libGL.so', ['IP32CRM32/libGL.so', 'IP32CRM32/libGLcore.so']),):
        if not all((gfx / f).is_file() for f in files):
            print('no', name, '- the tree has no usr/gfx/arch/IP32CRM32', flush=True)
        elif newer(BASE / name, MEM / 'gl'):
            print('stand-in:', name, flush=True)
            c = BASE / ('gen_%s.c' % name[:-3])
            must(['python3', MEM / 'gl/gen_libgl.py'] + [gfx / f for f in files] + [c])
            must(['gcc', '-m32', '-O1', '-fPIC', '-w', '-fno-builtin', '-shared', '-Wl,-soname,' + name, '-o', BASE / name, c, MEM / 'gl/index.c', '-lX11', '-ldl', '-lm'])
            rebase(BASE / name)
    if newer(BASE / 'libaudio.so.1', MEM / 'audio', LIFT / 'lift64_mem.h'):
        print('stand-in: libaudio.so.1', flush=True)
        must(['gcc', '-m32', '-O1', '-fPIC', '-w', '-shared', '-Wl,-soname,libaudio.so.1', '-Wl,-rpath,' + RPATH, '-o', BASE / 'libaudio.so.1', MEM / 'audio/libaudio.c',
              '-L' + str(BASE), '-l:libc.so.1', '-lm'])
        rebase(BASE / 'libaudio.so.1')


# ---- lift and link --------------------------------------------------------------------------------------------------------------
PIECE = int(os.environ.get('PIECE_MB', 48)) << 20      # so much C at a time: the compiler takes some 40 bytes of memory for each byte of it


def cut(code):
    """code.c of a big file in pieces that compile on their own: each has the declarations, some of the functions, and those functions' entries and
    names (an alias has to be where its function is); what is there once (tables' constructors, the states of the data) goes into the last."""
    if code.stat().st_size <= PIECE * 3 // 2:
        return [code]
    lines = code.read_text().split('\n')
    body = re.compile(r'uint64_t f_([0-9a-f]+)\((?:.*\)$|[^;]*\) \{ abort\(\); \} /\*)')      # the second kind: one that was not lifted
    first = next(k for k, l in enumerate(lines) if body.match(l))
    once = lambda l: l.startswith('static void __attribute__((constructor')
    head, rest = [l for l in lines[:first] if not once(l)], [l for l in lines[:first] if once(l)]
    k, funcs, extra = first, {}, {}
    while k < len(lines):
        m = body.match(lines[k])
        if m:
            e = k
            while lines[k][-1] == ')' and lines[e] != '}':
                e += 1
            funcs[m[1]] = lines[k:e + 1]
            k = e + 1
            continue
        m = re.match(r'uint64_t n_([0-9a-f]+)\(', lines[k]) or re.match(r'extern .*__attribute__\(\(alias\("[fn]_([0-9a-f]+)"\)\)\);$', lines[k])
        if m and m[1] in funcs:
            extra.setdefault(m[1], []).append(lines[k])
        elif lines[k]:
            rest.append(lines[k])
        k += 1
    out, now, size, h = [], [], 0, '\n'.join(head) + '\n'

    def put(tail=()):
        f = code.with_name('code%d.c' % len(out))
        f.write_text(h + '\n'.join([*now, *tail]) + '\n')
        out.append(f)
    for a, b in funcs.items():
        t = '\n'.join(b + extra.get(a, []))
        if size and size + len(t) > PIECE:
            put()
            now, size = [], 0
        now.append(t)
        size += len(t)
    put(rest)
    return out


class Item:
    """One library or program on its way from MIPS to i386."""
    def __init__(self, name, path, prog):
        self.name, self.path, self.prog = name, path, prog
        self.elf = Elf(str(path))
        self.needed = [real(n) for n in needs(self.elf)]
        self.dir = WORK / (('prog/' if prog else 'lib/') + re.sub(r'\W', '_', name))
        self.dir.mkdir(parents=True, exist_ok=True)
        self.sp = SPECIAL.get('bin/' + name if prog else name, {})
        self.needed += [n for n in self.sp.get('with', []) if n not in self.needed]
        self.out = (BIN if prog else OUT) / name
        self.source = path                              # what is converted
        if 'text' in self.sp:
            self.source = self.dir / 'reworded'
            b = reworded(path, self.sp['text'])
            if not self.source.exists() or self.source.read_bytes() != b:
                self.source.write_bytes(b)
        self.funcs = self.error = ''
        self.missing = []

    def lift(self, libs, tools, shimdefs):
        global _used
        d = self.dir
        self.lifted = [libs[n] for n in (self.sp['lifted'] if 'lifted' in self.sp else self.needed) if n in libs and n != self.name]
        wrapped = sorted(set(shimdefs.split()) & {s['name'] for s in self.elf.dynsyms if not s['shndx']})      # the layer's functions it calls
        self.key = digest(self.source, tools, wrapped, [str(p.relative_to(TREE.resolve())) for p in self.lifted], self.sp.get('args', []), CF,
                          self.sp['types'].read_text() if 'types' in self.sp else '')
        if fresh(d / 'lifted', self.key, d / 'all.o'):
            self.funcs = (d / 'funcs').read_text() if (d / 'funcs').exists() else ''
            return False
        with open(d / 'log.txt', 'w') as log:
            (d / 'protos.json').unlink(missing_ok=True)
            hl = [x for h in self.sp.get('headers', HEADERS) for x in ('-h', h)]
            if hl:
                run(['python3', LIFT / 'n64_protos.py', self.source, d / 'protos.json', '--m32'] + hl, log)
            if not (d / 'protos.json').exists():
                (d / 'protos.json').write_text('{}')
            (d / 'types.json').write_text(self.sp['types'].read_text() if 'types' in self.sp else '{}')
            name = 'app' if self.prog else self.sp.get('name') or re.sub(r'\W', '_', re.sub(r'^lib|\.so.*$', '', self.name))
            cmd = ['python3', LIFT / 'lift_n64.py', self.source, d, '--name', name] + self.sp.get('args', [])
            for p in self.lifted:
                cmd += ['--lifted', p]
            r = run(cmd + ['--types', d / 'types.json', '--protos', d / 'protos.json', '--wrapped', BASE / 'shimdefs.txt'], log)
            m = re.search(r'functions=(\d+) lifted=(\d+)', r.stdout)
            if not m:
                raise Failed('not lifted: ' + (r.stderr.strip().splitlines() or ['?'])[-1][:200])
            self.funcs = '%s/%s' % (m[2], m[1])
            pieces = cut(d / 'code.c')

            def compiled(c):
                global _used
                cost = min(BUDGET, 1 + c.stat().st_size // (24 << 20))
                with _cv:
                    while _used + cost > BUDGET:
                        _cv.wait()
                    _used += cost
                try:
                    with open(c.with_suffix('.txt'), 'w') as l:
                        return run(['gcc'] + CF + ['-c', c, '-o', c.with_suffix('.o')], l).returncode
                finally:
                    with _cv:
                        _used -= cost
                        _cv.notify_all()
            with ThreadPoolExecutor(len(pieces)) as ex:
                bad = any([*ex.map(compiled, pieces)])
            if not bad and len(pieces) > 1:
                bad = run(['ld', '-m', 'elf_i386', '-r', *[c.with_suffix('.o') for c in pieces], '-o', d / 'code.o'], log).returncode
            for c in pieces:
                log.write(c.with_suffix('.txt').read_text())
                for f in (c.with_suffix('.txt'),) + ((c, c.with_suffix('.o')) if len(pieces) > 1 and not bad else ()):
                    f.unlink(missing_ok=True)
            if bad or run(['gcc', '-m32', '-c', d / 'data.s', '-o', d / 'data.o'], log).returncode:
                raise Failed('not compiled, see %s' % (d / 'log.txt'))
            if run(['ld', '-m', 'elf_i386', '-r', d / 'code.o', d / 'data.o', '-o', d / 'all.o'], log).returncode:
                raise Failed('not joined, see %s' % (d / 'log.txt'))
            for f in ('code.c', 'code.o', 'data.s', 'data.o'):
                (d / f).unlink(missing_ok=True)
        (d / 'funcs').write_text(self.funcs)
        (d / 'lifted').write_text(self.key)
        return True

    def flags(self, items):
        fl = ['-L' + str(OUT), '-L' + str(BASE), '-l:libc.so.1']      # the libc layer first: it stands in front of the host's Xlib for a few functions
        for n in self.needed:
            fl += ['-l:' + n] if n in items or n in OURS else NATIVE.get(n, [])
        return fl + ['-l:libc.so.1', '-lX11', '-lm', '-Wl,-z,notext', '-Wl,-z,noexecstack', '-Wl,-rpath,' + RPATH]

    def link(self, items, shimdefs):
        # what the modules that a program opens by name call in the program itself (screensaver: setSaver)
        own = {s['name'] for s in self.elf.dynsyms if s['shndx']}
        shown = sorted(own & {s['name'] for m in inst.BY_NAME.get(self.name, []) if self.prog and m in items for s in items[m].elf.dynsyms if not s['shndx']})
        d, key = self.dir, digest(self.key, [n for n in shimdefs.split()], RPATH, self.needed, LOWSTACK, OWN_STRDUP, TAG, sorted(libc_names()), shown, sorted(self.sp.get('rename', {}).items()))
        if fresh(d / 'linked', key, self.out):
            self.missing = (d / 'missing').read_text().split() if (d / 'missing').exists() else []
            return False
        with open(d / 'link.txt', 'w') as log:
            # the object's libc calls go to the layer's functions
            und = set(run(['nm', '-u', d / 'all.o'], log).stdout.split()) - {'U', 'w'}
            shim = set(shimdefs.split())
            other = {'sigsetjmp': '__sigsetjmp', '_setoserror': 'setoserror', **self.sp.get('rename', {})}
            pairs = ['%s %s' % (u, other.get(u, 'irix_' + u)) for u in sorted(und & (shim | set(other)))]
            pairs += ['%s %s%s' % (u, 'irix_' if u[1:] in shim else '', u[1:]) for u in sorted(und - shim - set(other))
                      if re.fullmatch(r'_[a-z]\w+', u) and u not in libc_names() and u != '_clock'      # that is no clock, but the c-lock of <ulocks.h>
                      and (u[1:] in shim or u[1:] in libc_names())] if 'headers' not in self.sp else []
            first = {p.split()[1]: p for p in reversed(pairs)}      # sysconf and _sysconf become one: objcopy takes that in two steps only
            again = [p for p in pairs if first[p.split()[1]] != p]
            pairs = [p for p in pairs if p not in again]
            (d / 'libc.map').write_text(''.join(p + '\n' for p in pairs))
            obj, extra = d / 'renamed.o', []
            must(['objcopy', '--redefine-syms=%s' % (d / 'libc.map'), d / 'all.o', obj])
            # A memory manager of its own (Xsgi) is for the program alone: under the names of libc the whole process would get it,
            # the loader first of all, before the layer is ready.
            have = {l.split()[-1] for l in run(['nm', '--defined-only', obj], log).stdout.splitlines()} if self.prog else set()
            mine = have & {'malloc', 'free', 'calloc', 'realloc', 'memalign', 'valloc', 'cfree', 'mallopt', 'mallinfo'}
            if mine:
                must(['objcopy'] + [x for m in sorted(mine) for x in ('--redefine-sym', '%s=own_%s' % (m, m))]
                     + (['--redefine-sym', 'strdup=own_strdup'] if 'malloc' in mine else []) + [obj])
            if again:
                (d / 'libc2.map').write_text(''.join(p + '\n' for p in again))
                must(['objcopy', '--redefine-syms=%s' % (d / 'libc2.map'), obj])
            if 'defsym' in self.sp:
                a, b = self.sp['defsym']
                must(['objcopy', '--redefine-sym', '%s=%s' % (a, b), obj])
                extra = ['-Wl,--defsym=%s=%s' % (a, b)]
            new = WORK / 'new' / self.name                 # under its own name: the slot of a library goes by it
            if self.prog:
                syms = {s['name'] for s in self.elf.dynsyms if s['shndx']}
                if 'main' not in syms:
                    raise Failed('has no main symbol')
                body = ' '.join(t for n, t in (('__Argc', '__Argc = argc;'), ('__Argv', '__Argv = argv;'), ('__istart', 'lw___istart();')) if n in syms)
                (d / 'start.c').write_text(LOWSTACK % body + program_tag(self.path) + (OWN_STRDUP if 'malloc' in mine else ''))
                must(['gcc', '-m32', '-fPIC', '-w', '-c', d / 'start.c', '-o', d / 'start.o'])
                cmd = ['gcc', '-m32', '-Wl,--wrap=main', '-o', new, obj, d / 'start.o'] + self.flags(items)
                if shown:
                    (d / 'shown').write_text('{ %s };\n' % ' '.join(n + ';' for n in shown))
                    cmd.append('-Wl,--dynamic-list=%s' % (d / 'shown'))
            else:
                cmd = ['gcc', '-m32', '-shared', '-Wl,-soname,' + self.name, '-o', new, obj] + extra + self.flags(items)
            r = run(cmd + ([] if self.prog else ['-Wl,--no-undefined']), log)
            if r.returncode and 'DSO missing from command line' in r.stderr:      # IRIX's linker also looks into the libraries of the libraries
                r = run(cmd[:2] + ['-Wl,--copy-dt-needed-entries'] + cmd[2:], log)
            self.missing = sorted(set(re.findall(r"undefined reference to `([^']+)'", r.stderr)))
            if r.returncode and (self.prog or not self.missing):
                obj.unlink()
                raise Failed('not linked: %s' % (' '.join(self.missing[:12]) or 'see %s' % (d / 'link.txt')))
            if r.returncode:                                # with the gaps, so that others can still link against it
                must(cmd)
            obj.unlink()
        if not self.prog:
            rebase(new)
        new.rename(self.out)
        (d / 'missing').write_text(' '.join(self.missing))
        (d / 'linked').write_text(key)
        return True


# IRIX's file type rules, and with them the icons, know a program by the number that tag(1) put into it.  The converted one has it in
# the same kind of section (lift_elf_tag in irixlibc_small.inc reads it).
TAG = '''__asm__(".section .reginfo,\\"\\",@0x70000006\\n\\t.byte %s\\n\\t.previous");
'''


def program_tag(path):
    b = path.read_bytes()
    shoff, (size, n) = struct.unpack('>I', b[32:36])[0], struct.unpack('>HH', b[46:50])
    for k in range(n):
        s = struct.unpack('>10I', b[shoff + k * size:shoff + k * size + 40])
        if s[1] == 0x70000006 and struct.unpack('>I', b[s[4] + 4:s[4] + 8])[0]:
            return TAG % ','.join(map(str, bytes(4) + b[s[4] + 4:s[4] + 12] + bytes(12)))
    return ''


# IRIX's stack ends just below 2 GB; code takes the sign of an address for a flag (Xt resource tables on the stack).
# main runs on a stack in that place.
# strdup for a program with its own malloc: IRIX's would call that one, and the program gives the copy back to its own free
OWN_STRDUP = """
extern void *own_malloc(unsigned), *irix_memcpy(void *, const void *, unsigned);
extern unsigned strlen(const char *);
char *own_strdup(const char *s) { unsigned n = strlen(s) + 1; char *p = own_malloc(n); return p ? irix_memcpy(p, s, n) : p; }
"""
LOWSTACK = r'''#include <stddef.h>
extern void *mmap(void *, size_t, int, int, int, long);
extern int __real_main(int, char **, char **);
int __wrap_main(int argc, char **argv, char **envp)
{
    char *top = (char *)0x7fff8000, *lo = top - (8 << 20);
    int r;
    if (mmap(lo, 8 << 20, 3, 0x2 | 0x20 | 0x4000 | 0x20000 | 0x100000, -1, 0) != lo)
        return __real_main(argc, argv, envp);
    __asm__ volatile ("movl %%%%esp, %%%%ebx\n\tmovl %%1, %%%%esp\n\tsubl $4, %%%%esp\n\tpushl %%4\n\tpushl %%3\n\tpushl %%2\n\tcall *%%5\n\tmovl %%%%ebx, %%%%esp"
        : "=a"(r) : "c"(top - 64), "S"(argc), "D"(argv), "d"(envp), "a"(__real_main) : "ebx", "memory", "cc");
    return r;
}
extern int __Argc; extern char **__Argv; extern unsigned long long lw___istart(void);
static void __attribute__((constructor(65000))) irix_start(int argc, char **argv, char **envp) { %s }
'''


# ---- programs from source ---------------------------------------------------------------------------------------------------------
def from_source():
    di = REPO / 'desktop-integration'
    jobs = {                                                # name: (sources, command)
        'chkconfig': ([SOURCE / 'eoe/cmd/chkconfig/chkconfig.c'], ['gcc', '-O2', '-w', '-std=gnu89', '-D_GNU_SOURCE', '-D_PATH_CONFIG="/etc/config"']),
        'gfxinfo': ([di / 'native/gfxinfo/gfxinfo.c'], ['gcc', '-O2', '-w', '-I/usr/include/libdrm']),
        'repaint-fm': ([di / 'xsession/repaint-fm.c'], ['gcc', '-O2', '-w']),
        'iconkinds': ([di / 'xsession/iconkinds.c'], ['gcc', '-O2', '-w']),
        'ewmhd': ([di / 'ewmhd/ewmhd.c'], ['gcc', '-O2', '-w']),
        'screenshot': ([di / 'native/screenshot/screenshot.c'], ['gcc', '-O2', '-w']),
        'xdnd-motif': ([di / 'native/xdnd-motif/xdnd-motif.c'], ['gcc', '-O2', '-w']),
    }
    ln = {'gfxinfo': ['-ldrm'], 'repaint-fm': ['-lX11'], 'iconkinds': ['-lX11', '-lXext'], 'ewmhd': ['-lX11'], 'screenshot': ['-lX11', '-lXext', '-lpng'], 'xdnd-motif': ['-lX11', '-lXfixes']}
    for n, (src, cmd) in jobs.items():
        if newer(BIN / n, *src):
            print('from source:', n, flush=True)
            must(cmd + ['-o', BIN / (n + '.new')] + src + ln.get(n, []))
            (BIN / (n + '.new')).rename(BIN / n)
    font, theme = TREE / 'usr/lib/X11/fonts/misc/cursor.pcf', BUILD / 'x-red'
    if font.exists() and newer(theme / 'index.theme', di / 'cursors/mkxcursors-pcf.py'):
        print('from the cursor font: the x-red pointer theme', flush=True)
        must(['python3', di / 'cursors/mkxcursors-pcf.py', font, theme])
    if newer(BIN / 'bsh', REPO / 'userland/bsh'):
        print('from source: bsh', flush=True)
        w = WORK / 'bsh'
        if w.exists():
            shutil.rmtree(w)
        must([REPO / 'userland/bsh/build.sh', w], env=dict(os.environ, IRIX_SOURCE=str(SOURCE)))
        shutil.copy(w / 'bsh', BIN / 'bsh')


# ---- build -------------------------------------------------------------------------------------------------------------------------
def build():
    parts(plan, True)


def lift(files):
    """Any N32 library or program, with the libraries it needs from the tree."""
    def chosen():
        progs, libs, todo = {}, {}, []
        for f in files:
            p = Path(f).resolve()
            if not is_n32(p):
                raise Failed('%s is not an N32 program or library' % f)
            e = Elf(str(p))
            (progs if e.etype == 2 else libs)[p.name] = p
            todo += e.needed + inst.BY_NAME.get(p.name, [])
        return progs, needed_by(libs, todo)
    fetch_source()
    bad = parts(chosen, False)
    for f in files:
        n = Path(f).resolve().name
        for d in (OUT, BIN):
            if (d / n).exists() and n not in bad:
                print('done:', d / n)


def parts(plan, all_of_it):
    t0 = time.time()
    BUILD.mkdir(parents=True, exist_ok=True)
    lock_file = open(BUILD / '.lock', 'w')                  # held until this process ends
    try:
        fcntl.flock(lock_file, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        print('another make is at work in', BUILD, '- waiting for it', flush=True)
        fcntl.flock(lock_file, fcntl.LOCK_EX)
    for d in (OUT, BIN, WORK, WORK / 'new'):
        d.mkdir(parents=True, exist_ok=True)
    layer()
    if all_of_it:
        from_source()
    progs, libs = plan()
    items = {n: Item(n, p, False) for n, p in libs.items()}
    apps = [Item(n, p, True) for n, p in progs.items()]
    shimdefs = (BASE / 'shimdefs.txt').read_text()
    tools = digest(*[LIFT / f for f in ('lift_n64.py', 'lift64_mem.h', 'n64_protos.py', 'elf_n32.py')])
    todo = sorted([*items.values(), *apps], key=lambda i: -i.path.stat().st_size)      # the big ones first
    print('%d libraries and %d programs to look at, %d at a time' % (len(items), len(apps), BUDGET), flush=True)
    done, lock = [0], threading.Lock()

    def lift(i):
        t = time.time()
        try:
            new = i.lift(libs, tools, shimdefs)
        except Failed as ex:
            i.error, new = str(ex), True
        with lock:
            done[0] += 1
            if new:
                print('[%3d/%d] %-34s %-12s %4.0f s  %s' % (done[0], len(todo), i.name, i.funcs, time.time() - t, i.error), flush=True)
    ex = ThreadPoolExecutor(BUDGET)
    try:
        list(ex.map(lift, todo))
    except KeyboardInterrupt:                               # do not wait for what is queued or running
        print('\nstopped; make goes on from here', flush=True)
        for p in subprocess.run(['pgrep', '-P', str(os.getpid())], capture_output=True, text=True).stdout.split():
            subprocess.run(['kill', p], stderr=subprocess.DEVNULL)
        os._exit(130)
    ex.shutdown()
    # libraries link in the order they need each other; a circle is cut anywhere
    order, seen = [], set()

    def visit(n):
        if n in seen or n not in items:
            return
        seen.add(n)
        for m in items[n].needed:
            visit(m)
        order.append(items[n])
    for n in items:
        visit(n)
    for i in order + apps:
        if i.error:
            continue
        try:
            if i.link(items, shimdefs) or i.missing:
                print('link    %-34s %s' % (i.name, 'without ' + ' '.join(i.missing[:8]) if i.missing else ''), flush=True)
        except Failed as ex:
            i.error = str(ex)
            print('link    %-34s %s' % (i.name, i.error), flush=True)
    bad = [i for i in order + apps if i.error]
    if not all_of_it:
        return {i.name for i in bad}
    (BUILD / 'status.json').write_text(json.dumps({i.name: {'program': i.prog, 'functions': i.funcs, 'error': i.error, 'missing': i.missing} for i in order + apps}, indent=1))
    print('\n%d libraries, %d programs, %d from source; %.0f minutes. Now, as root: make install' % (
        len(order) - sum(not i.prog for i in bad), len(apps) - sum(i.prog for i in bad), len(inst.SOURCE), (time.time() - t0) / 60) if not bad else
        '\nFAILED: ' + ', '.join(i.name for i in bad), flush=True)
    if bad:
        raise Failed('%d of %d failed' % (len(bad), len(order) + len(apps)))


def status():
    s = json.loads((BUILD / 'status.json').read_text())
    for n, r in sorted(s.items()):
        print('%-8s %-34s %-12s %s' % ('program' if r['program'] else 'library', n, r['functions'], r['error'] or ('without ' + ' '.join(r['missing']) if r['missing'] else 'ok')))


def test():
    """The libc layer against what lifted code expects of it."""
    bad = 0
    for c in sorted((MEM / 'tests').glob('n32_*.c')):
        exe = WORK / c.stem
        must(['gcc', '-m32', '-msse2', '-mfpmath=sse', '-malign-double', '-O1', '-w', '-o', exe, c, '-L' + str(BASE), '-l:libc.so.1', '-lm', '-lX11', '-lpthread', '-Wl,-rpath,' + str(BASE)])
        r = subprocess.run([str(exe), str(exe) + ".out"], capture_output=True, text=True, timeout=60)     # a file to write, for those that want one
        fails = [l for l in (r.stdout + r.stderr).splitlines() if l.startswith('BAD')]
        print('%-4s %s' % ('ok' if not r.returncode and not fails else 'BAD', c.name), *fails[:5], sep='\n     ' if fails else ' ')
        bad += bool(r.returncode or fails)
    if bad:
        raise Failed('%d tests failed' % bad)


def clean():
    if not SLOTS.exists() and not BASE.exists():
        raise Failed('%s does not look like a build of mine; nothing removed' % BUILD)
    for d in (OUT, BASE, WORK, BIN):
        if d.exists():
            shutil.rmtree(d)
    for f in (SLOTS, BUILD / 'status.json'):
        f.unlink(missing_ok=True)
    print('removed what was built in', BUILD)


def main():
    a = sys.argv[1:]
    what = a[0] if a else ''
    try:
        if what == 'check':
            check()
        elif what == 'build':
            check()
            build()
        elif what == 'lift' and a[1:]:
            lift(a[1:])
        elif what == 'status':
            status()
        elif what == 'test':
            test()
        elif what == 'clean':
            clean()
        elif what == 'install':
            inst.main(a[1:])
        else:
            sys.exit(__doc__)
    except Failed as ex:
        sys.exit('native.py: %s' % ex)
    except KeyboardInterrupt:
        sys.exit('stopped; make goes on from here')


if __name__ == '__main__':
    main()
