#!/bin/bash
set -eu
usage() { echo "Usage: UW7_SRC=~/uw7-src native-libs/build-xt.sh [ -m32 | -m64 ] [ builddir ]"; }
here="$(cd "$(dirname "$0")" && pwd)"
ARCH=-m32
[ "${1:-}" = "-m64" ] && { ARCH=-m64; shift; } || { [ "${1:-}" = "-m32" ] && shift; }
OUT="${1:-$here/build/xt${ARCH#-m}}"
SRC="${UW7_SRC:-$HOME/uw7-src}/usr/src/common/X11R5/lib/Xt"
[ -d "$SRC" ] || { usage; echo "no Xt source at $SRC" >&2; exit 1; }
rm -rf "$OUT"; mkdir -p "$OUT/src" "$OUT/obj" "$OUT/inc/X11"
cp "$SRC"/* "$OUT/src/"
cp "$here"/patches/Xt/* "$OUT/src/"
sed -i 's/wc->core_class.version != XtVersion &&/nm_xt_version_mismatch(wc->core_class.version) \&\&/' "$OUT/src/Create.c"
# Varargs resource names (XtVaGetValues/XtVaSetValues/XtVaCreateWidget ...) arrive as SGI fast quarks
# too: decode attribute names and typed-argument names/types before they are compared or stored.
sed -i -E 's/attr = va_arg ?\((var|var_args), String\)/attr = nm_fq_decode(va_arg(\1, String))/g; s/\.(name|type) = va_arg ?\((var|var_args), String\)/.\1 = nm_fq_decode(va_arg(\2, String))/g' "$OUT/src/Varargs.c" "$OUT/src/VarGet.c" "$OUT/src/VarCreate.c"
# SGI's Motif was built against X11R6 Xt: its CompositeClassExtension record has version 2
# and an extra field (a larger record_size), where this X11R5 Xt wants version 1 and its own size.
sed -i 's/(ext->version != XtCompositeExtensionVersion/((ext->version < XtCompositeExtensionVersion || ext->version > 2L)/; s/|| ext->record_size != sizeof(CompositeClassExtensionRec))) {/|| ext->record_size < sizeof(CompositeClassExtensionRec))) {/' "$OUT/src/Create.c"
for h in "$OUT"/src/*.h; do ln -sf "$h" "$OUT/inc/X11/$(basename "$h")"; done
LIBDIR=; [ "$ARCH" = -m32 ] && LIBDIR=-L/usr/lib32
for f in "$OUT"/src/*.c; do
    gcc $ARCH -c -w -std=gnu89 -fPIC -g -O1 -I"$OUT/inc" -I"$OUT/src" -DXTHREADS=0 -include "$OUT/src/nm_fq.h" "$f" -o "$OUT/obj/$(basename "$f" .c).o"
done
gcc $ARCH -shared -Wl,-soname,libXt.so.6 -o "$OUT/libXt.so.6" "$OUT"/obj/*.o $LIBDIR -lX11 -lSM -lICE
echo "built $OUT/libXt.so.6 (headers in $OUT/inc)"
