#!/bin/sh
# rebuild only the libc layer (out/libc.so.1 and out/shimdefs.txt)
cd /home/nekron/opt/claude-work/n32 || exit 1
/home/nekron/Projects/irix-work/native-libs/nativemem/irixsrc/build_rpc.sh 32 /home/nekron/opt/claude-work/n32/out/irixsrc || exit 1
gcc -m32 -g -O1 -w -U_FORTIFY_SOURCE -fPIC -shared -Wl,-soname,libc.so.1 -Wl,-rpath,'$ORIGIN:$ORIGIN/internal:$ORIGIN/../smoke/out' -o out/libc.so.1.new /home/nekron/Projects/irix-work/native-libs/nativemem/shim/irixlibc64.c /home/nekron/Projects/irix-work/irix-re/recomp/runtime/IrixKernelInfo.c /home/nekron/Projects/irix-work/native-libs/nativemem/shim/irixlibc_more.c out/regcmp.o out/regex.o out/irixsrc/getinvent.o out/irixsrc/scaninvent.o out/irixsrc/rpc.o -L/usr/lib -lX11 -ldl -lm -Wl,--no-undefined || exit 1
mv out/libc.so.1.new out/libc.so.1
nm -D --defined-only out/libc.so.1 | awk '$3 ~ /^irix_/ {print substr($3,6)}' | sort > out/shimdefs.txt
python3 /home/nekron/Projects/irix-work/native-libs/tools/n32_rebase.py /home/nekron/opt/claude-work/n32/so_locations /home/nekron/opt/claude-work/n32/out/libc.so.1
