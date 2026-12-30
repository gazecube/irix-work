#!/bin/sh
# build.sh 32|64 OUTDIR : compile the IRIX libc sources listed here for the libc layer.  IRIX_SOURCE: the IRIX source tree.
# The sources are copied to OUTDIR/src, never into this repository.
set -e
C=$(cd "$(dirname "$0")" && pwd)
S=${IRIX_SOURCE:-$C/../../../irix-re/evidence/irix-657m-src}
O=${2:?usage: build.sh 32|64 OUTDIR}
mkdir -p "$O/src/include/sys"
cp "$S/irix/lib/libc/inc/synonyms.h" "$S/eoe/include/invent.h" "$O/src/include/"
cp "$S/irix/kern/sys/invent.h" "$O/src/include/sys/"
cp "$S/irix/lib/libc/src/gen/getinvent.c" "$S/irix/lib/libc/src/gen/scaninvent.c" "$O/src/"
for f in getinvent scaninvent; do
	gcc -m$1 -std=gnu89 -fPIC -O1 -w -fno-strict-aliasing -I"$O/src/include" -I"$C/include" -include "$C/include/irix_types.h" -Dmalloc=irix_malloc -Dcalloc=irix_calloc -Dfree=irix_free -c "$O/src/$f.c" -o "$O/$f.o"
done
# regcmp and regex of libgen, with a single-byte view of libc's private headers (libgen_compat)
mkdir -p "$O/src/libgen"
cp "$S/eoe/lib/libgen/src/regcmp.c" "$S/eoe/lib/libgen/src/regex.c" "$S/eoe/lib/libgen/src/_range.h" "$S/eoe/lib/libgen/src/libgen.h" "$C/libgen_compat/synonyms.h" "$C/libgen_compat/_wchar.h" "$O/src/libgen/"
cp "$S/eoe/lib/libgen/src/reg_compile.c" "$S/eoe/lib/libgen/src/reg_step.c" "$S/eoe/lib/libgen/src/_regexp.h" "$O/src/libgen/"
for f in regcmp regex reg_compile reg_step; do
	gcc -m$1 -std=gnu89 -fpermissive -funsigned-char -fcommon -fno-strict-aliasing -fwrapv -fno-builtin -fPIC -O1 -w -I"$O/src/libgen" -c "$O/src/libgen/$f.c" -o "$O/$f.o"
done
