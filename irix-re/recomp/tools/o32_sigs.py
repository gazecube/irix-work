#!/usr/bin/env python3
"""o32_sigs.py FILE OUT.json -I INCLUDE LIB=HEADER[,HEADER] ... : signatures of the outside functions of an O32 file that have floating point or 64 bit arguments or results

The headers are SGI's own; only simple prototypes are read (extern TYPE name(TYPES);).  A name that is a function of a library converted from N32 gets a third
element, "n32": it is called with whole registers.  libc's and libm's are written down here."""
import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from elf_n32 import Elf                                        # noqa: E402

LIBC = {n: ['d', ['d']] for n in 'log10 cosh sinh tanh tan asin acos ceil log exp atan floor sin cos sqrt rint fabs'.split()}
LIBC.update({n: ['d', ['d', 'd']] for n in 'pow hypot atan2 fmod'.split()})
LIBC.update({'atof': ['d', ['i']], 'strtod': ['d', ['i', 'i']], 'drand48': ['d', []], 'ldexp': ['d', ['d', 'i']], 'modf': ['d', ['d', 'i']], 'frexp': ['d', ['d', 'i']], 'difftime': ['d', ['i', 'i']],
             'lseek64': ['q', ['i', 'q', 'i']], 'fseek64': ['i', ['i', 'q', 'i']], 'ftruncate64': ['i', ['i', 'q']], 'mmap64': ['i', ['i', 'i', 'i', 'i', 'i', 'q']], 'dmGetUST': ['i', ['i']]})


def kind(t, defs):
    t = re.sub(r'\b(const|register|volatile|extern)\b', ' ', t).strip()
    if '*' in t or '[' in t or '(' in t:
        return 'i'
    w = t.split()
    if not w or w == ['void']:
        return 'v'
    for x in (w, w[:-1]):                                       # with or without the argument's name
        s = ' '.join(x)
        if s in ('float', 'double'):
            return s[0]
        if s in ('long long', 'unsigned long long', '__int64_t', '__uint64_t', 'stamp_t'):
            return 'q'
        if s in defs:
            return defs[s]
    return 'i'


def main():
    a = sys.argv[1:]
    inc = Path(a[a.index('-I') + 1])
    want = {s['name'] for s in Elf(a[0]).dynsyms if not s['shndx'] and s['name']}
    out = {n: s for n, s in LIBC.items() if n in want}
    for x in a[a.index('-I') + 2:]:
        lib, heads = x.split('=')
        have = {s['name'] for s in Elf(lib).dynsyms if s['shndx'] and s['type'] == 2}
        for h in heads.split(','):
            text = re.sub(r'/\*.*?\*/', ' ', (inc / h).read_text(errors='replace'), flags=re.S)
            defs = {}
            for m in re.finditer(r'typedef\s+([\w\s]+?)\s+(\w+)\s*;', text):
                defs[m[2]] = kind(m[1], defs)
            for m in re.finditer(r'(?:extern\s+)?((?:\w+[\s\*]+)+?)(\w+)\s*\(([^()]*(?:\([^()]*\)[^()]*)*)\)\s*;', text):
                ret, n, args = m.groups()
                if n not in want or n not in have or (not args.strip()):       # f(); is the old style, without types
                    continue
                t = [kind(q, defs) for q in args.split(',')]
                t = [] if t == ['v'] else t
                r = 'i' if '*' in ret else kind(ret + ' _', defs)
                if r in 'fdq' or set(t) & set('fdq'):
                    out[n] = [r, t, 'n32']
    Path(a[1]).write_text(json.dumps(out, indent=0))
    print(len(out), 'signatures')
    for n, s in sorted(out.items()):
        if len(s) > 2:
            print('  %s(%s) -> %s' % (n, ','.join(s[1]), s[0]))


if __name__ == '__main__':
    main()
