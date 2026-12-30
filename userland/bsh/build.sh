#!/bin/sh
# build.sh WORKDIR : SGI's Bourne shell (/sbin/bsh) from the IRIX 6.5.7 source, for Linux, as WORKDIR/bsh.
# The source is copied from the IRIX source tree (IRIX_SOURCE) and never kept here.
H=$(cd "$(dirname "$0")/.." && pwd)
S=${IRIX_SOURCE:-$H/../irix-re/evidence/irix-657m-src}/eoe
[ -n "$1" ] || { echo "usage: build.sh WORKDIR"; exit 2; }
mkdir -p "$1" && cd "$1" || exit 1
[ -e src ] && { echo "$1/src is in the way"; exit 1; }
cp -r $S/cmd/sh src && cp $S/lib/libgen/src/gmatch.c src/ && cp -r $H/bsh/compat compat && cp $S/include/pfmt.h $H/compat/include/sgidefs.h $H/../native-libs/irix-compat/src/pfmt_print.inc compat/ && cp $H/bsh/compat.c . || exit 1
sed -i '/pragma weak/d' src/gmatch.c
chmod -R u+w src && patch -s -d src -p1 < $H/bsh/linux.patch || exit 1
mkdir -p obj; bad=0
for f in args blok cmd ctype defs echo error expand fault func hash hashserv io macro main msg name print pwd service setbrk stak string test word xec bltin jobs ulimit resource gmatch; do
	gcc -m32 -std=gnu89 -fpermissive -w -g -O1 -fno-strict-aliasing -fcommon -fwrapv -U_FORTIFY_SOURCE -D_GNU_SOURCE -D_LARGEFILE64_SOURCE -D_SGI_SOURCE -Dsgi=1 -include compat/pre.h -Icompat -Isrc -c src/$f.c -o obj/$f.o || bad=1
done
[ $bad = 0 ] && gcc -m32 -g -O1 -w -c compat.c -o obj/compat.o && gcc -m32 -o bsh obj/*.o -lcrypt
