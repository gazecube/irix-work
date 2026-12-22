#!/bin/bash
set -eu
usage() { echo "Usage: X11R6_SRC=~/Projects/x11r6-src native-libs/build-xt-r6.sh [ -m32 | -m64 ] [ builddir ]"; }
here="$(cd "$(dirname "$0")" && pwd)"
ARCH=-m32
[ "${1:-}" = "-m64" ] && { ARCH=-m64; shift; } || { [ "${1:-}" = "-m32" ] && shift; }
OUT="${1:-$here/build/xt6-${ARCH#-m}}"
SRC="${X11R6_SRC:-$HOME/Projects/x11r6-src}/xc/lib/Xt"
[ -d "$SRC" ] || { usage; echo "no Xt source at $SRC" >&2; exit 1; }
rm -rf "$OUT"; mkdir -p "$OUT/src" "$OUT/obj" "$OUT/inc/X11"
cp "$SRC"/*.[ch] "$SRC"/*.in "$OUT/src/" 2>/dev/null || cp "$SRC"/*.[ch] "$OUT/src/"
rm -f "$OUT/src/sharedlib.c"
cp "$here"/patches/Xt-r6/*.c "$OUT/src/"
cp "$here"/patches/Xt/* "$OUT/src/"
sed -i 's/wc->core_class.version != XtVersion &&/nm_xt_version_mismatch(wc->core_class.version) \&\&/' "$OUT/src/Create.c"
# Varargs resource names (XtVaGetValues/XtVaSetValues/XtVaCreateWidget ...) arrive as SGI fast quarks
# too: decode attribute names and typed-argument names/types before they are compared or stored.
sed -i -E 's/attr = va_arg ?\((var|var_args), String\)/attr = nm_fq_decode(va_arg(\1, String))/g; s/\.(name|type) = va_arg ?\((var|var_args), String\)/.\1 = nm_fq_decode(va_arg(\2, String))/g' "$OUT/src/Varargs.c" "$OUT/src/VarGet.c" "$OUT/src/VarCreate.c"
# the system Xthreads.h pw-wrapper macros do not apply here; use the plain libc calls
sed -i -E 's/_XGetpwuid ?\(([^,]*),[ a-z]*\)/getpwuid(\1)/g; s/_XGetpwnam ?\(([^,]*),[ a-z]*\)/getpwnam(\1)/g; s/^( *)_Xgetpwparams +[a-z]+;/\1/' "$OUT/src/Initialize.c" "$OUT/src/Destroy.c" 2>/dev/null || true
# decode fast-quark names in the caller's arg lists before hooks/Initialize methods can strcmp them
python3 - "$OUT/src" <<'PY'
import re, sys
d = sys.argv[1]
def patch(fn, pat, call):
    t = open(d + '/' + fn).read()
    m = re.search(pat, t)
    if not m:
        raise SystemExit('no ' + pat + ' in ' + fn)
    t = t[:m.end()] + '\n    ' + call + '\n' + t[m.end():]
    open(d + '/' + fn, 'w').write(t)
patch('GetValues.c', r'void XtGetValues\([^)]*\)[^{]*\{', 'nm_fq_decode_args(args, num_args);')
patch('SetValues.c', r'void XtSetValues\([^)]*\)[^{]*\{', 'nm_fq_decode_args(args, num_args);')
# SGI schemes: SGI's _XtDisplayInitialize loads the scheme into the screen databases at its end
t = open(d + '/Initialize.c').read()
k = t.index('void _XtDisplayInitialize(dpy')
m = t.index('\tXtFree( (XtPointer)options );', k)
t = t[:m] + '\t{ extern void SgiLoadScheme(Display *) __attribute__((weak)); if (SgiLoadScheme) SgiLoadScheme(dpy); }\n' + t[m:]
open(d + '/Initialize.c', 'w').write(t)
patch('Create.c', r'\nxtCreate\([^)]*\)[^{]*\{', 'nm_fq_decode_args(args, num_args);')
# SGI scheme symbols (colour and font names such as ObliqueLabelFont) are resolved by the string converters
for fn in ('XtCvtStringToPixel', 'XtCvtStringToFont', 'XtCvtStringToFontStruct'):
    patch('Converters.c', r'\n(?:Boolean )?' + fn + r'\([^)]*\)[^{]*\{',
          'XrmValue _sgi_from; { extern char *_XtSGILookupSchemeSymbol(const char *) __attribute__((weak)); char *_s; '
          'if (_XtSGILookupSchemeSymbol && fromVal->addr && (_s = _XtSGILookupSchemeSymbol((const char *)fromVal->addr))) '
          '{ _sgi_from.addr = (XPointer)_s; _sgi_from.size = strlen(_s) + 1; fromVal = &_sgi_from; } }')
PY
for h in "$OUT"/src/*.h; do ln -sf "$h" "$OUT/inc/X11/$(basename "$h")"; done
LIBDIR=; [ "$ARCH" = -m32 ] && LIBDIR=-L/usr/lib32
for f in "$OUT"/src/*.c; do
    gcc $ARCH -c -w -std=gnu89 -fPIC -g -O1 -I"$OUT/inc" -I"$OUT/src" -DXTHREADS=0 -include "$OUT/src/nm_fq.h" "$f" -o "$OUT/obj/$(basename "$f" .c).o"
done
gcc $ARCH -shared -Wl,-soname,libXt.so.6 -o "$OUT/libXt.so.6" "$OUT"/obj/*.o $LIBDIR -lX11 -lSM -lICE
echo "built $OUT/libXt.so.6 (headers in $OUT/inc)"
