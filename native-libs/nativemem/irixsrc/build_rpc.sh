#!/bin/sh
# build_rpc.sh 32|64 OUTDIR : IRIX's own ONC RPC and XDR (libc/src/rpc) for the libc layer, as OUTDIR/rpc.o
# The sources are copied next to this script (git-ignored) and changed on the way: no underscore aliases, strerror for sys_errlist,
# the loopback address in network byte order (the original is big-endian only: it would become 1.0.0.127).
S=/home/nekron/Projects/irix-657m-src/irix
C=/home/nekron/Projects/irix-work/native-libs/nativemem/irixsrc
mkdir -p $C/src/rpc/include $2/rpc
cp -r $S/include/rpc $C/src/rpc/include/
printf '#include <sys/types.h>\n' > $C/src/rpc/include/bstring.h
mkdir -p $C/src/rpc/include/sys && cp $C/src/rpc/include/bstring.h $C/src/rpc/include/sys/bsd_types.h
rc=0; objs=
for f in auth_none auth_unix authunix_prot clnt_generic clnt_perror clnt_raw clnt_simple clnt_tcp clnt_udp get_myaddress mt_misc pmap_clnt pmap_getmaps pmap_getport pmap_prot pmap_prot2 rpc_callmsg rpc_prot rpccommondata rpcdtablesize svc svc_auth svc_auth_unix svc_lbl svc_raw svc_run svc_simple svc_tcp svc_udp xdr xdr_array xdr_float xdr_mem xdr_rec xdr_reference; do
	sed -e '/pragma[[:space:]]*weak/d' -e 's/s_addr = INADDR_LOOPBACK/s_addr = htonl(INADDR_LOOPBACK)/' -e 's/sys_errlist\[\(.*re_errno\)\]/rpc_errlist_(\1)/' $S/lib/libc/src/rpc/$f.c > $C/src/rpc/$f.c
	# aliases that are more than the underscore form (xdr_uint64 = xdr_u_longlong_t) stay
	sed -n 's/.*pragma[[:space:]]*weak[[:space:]]*\([A-Za-z]\w*\)[[:space:]]*=[[:space:]]*_\(\w*\).*/\1 \2/p' $S/lib/libc/src/rpc/$f.c | awk '$1 != $2 {printf "extern __typeof(%s) %s __attribute__((weak, alias(\"%s\")));\n", $2, $1, $2}' >> $C/src/rpc/$f.c
	gcc -m$1 -std=gnu89 -fpermissive -fPIC -O1 -w -fno-strict-aliasing -D_SGI_SOURCE -Dsgi=1 -I$C/rpc_compat -I$C/src/rpc/include -I$S/lib/libc/src/rpc -I$S/lib/libc/inc -I/home/nekron/Projects/irix-work/userland/compat/include -include $C/rpc_compat/rpc_prelude.h -include $C/include/irix_types.h -c $C/src/rpc/$f.c -o $2/rpc/$f.o 2> $2/rpc/$f.err || { echo "$f: $(grep -m2 error: $2/rpc/$f.err | cut -c1-220)"; rc=1; }
done
[ $rc = 0 ] || exit 1
gcc -m$1 -O1 -w -fPIC -c $C/rpc_compat/rpc_glue.c -o $2/rpc/rpc_glue.o && rm -f $2/rpc/errlist.o
ld -m $([ $1 = 32 ] && echo elf_i386 || echo elf_x86_64) -r $2/rpc/*.o -o $2/rpc.o
