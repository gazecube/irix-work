#!/bin/sh
# build_rpc.sh 32|64 OUTDIR : IRIX's own ONC RPC and XDR (libc/src/rpc) for the libc layer, as OUTDIR/rpc.o.  IRIX_SOURCE: the source tree.
# The sources are copied to OUTDIR/rpc and changed on the way: no underscore aliases, strerror for sys_errlist,
# the loopback address in network byte order (the original is big-endian only: it would become 1.0.0.127).
C=$(cd "$(dirname "$0")" && pwd)
S=${IRIX_SOURCE:-$C/../../../irix-re/evidence/irix-657m-src}/irix
O=${2:?usage: build_rpc.sh 32|64 OUTDIR}
I=$O/rpc/include
mkdir -p "$I/sys"
cp -r "$S/include/rpc" "$I/"
printf '#include <sys/types.h>\n' > "$I/bstring.h"
cp "$I/bstring.h" "$I/sys/bsd_types.h"
rc=0
for f in auth_none auth_unix authunix_prot clnt_generic clnt_perror clnt_raw clnt_simple clnt_tcp clnt_udp get_myaddress mt_misc pmap_clnt pmap_getmaps pmap_getport pmap_prot pmap_prot2 rpc_callmsg rpc_prot rpccommondata rpcdtablesize svc svc_auth svc_auth_unix svc_lbl svc_raw svc_run svc_simple svc_tcp svc_udp xdr xdr_array xdr_float xdr_mem xdr_rec xdr_reference; do
	sed -e '/pragma[[:space:]]*weak/d' -e 's/s_addr = INADDR_LOOPBACK/s_addr = htonl(INADDR_LOOPBACK)/' -e 's/sys_errlist\[\(.*re_errno\)\]/rpc_errlist_(\1)/' "$S/lib/libc/src/rpc/$f.c" > "$O/rpc/$f.c"
	# aliases that are more than the underscore form (xdr_uint64 = xdr_u_longlong_t) stay
	sed -n 's/.*pragma[[:space:]]*weak[[:space:]]*\([A-Za-z]\w*\)[[:space:]]*=[[:space:]]*_\(\w*\).*/\1 \2/p' "$S/lib/libc/src/rpc/$f.c" | awk '$1 != $2 {printf "extern __typeof(%s) %s __attribute__((weak, alias(\"%s\")));\n", $2, $1, $2}' >> "$O/rpc/$f.c"
	gcc -m$1 -std=gnu89 -fpermissive -fPIC -O1 -w -fno-strict-aliasing -D_SGI_SOURCE -Dsgi=1 -I"$C/rpc_compat" -I"$I" -I"$S/lib/libc/src/rpc" -I"$S/lib/libc/inc" -I"$C/../../../userland/compat/include" -include "$C/rpc_compat/rpc_prelude.h" -include "$C/include/irix_types.h" -c "$O/rpc/$f.c" -o "$O/rpc/$f.o" 2> "$O/rpc/$f.err" || { echo "$f: $(grep -m2 error: "$O/rpc/$f.err" | cut -c1-220)"; rc=1; }
done
[ $rc = 0 ] || exit 1
# the numbers and bytes of a converted program lie in its memory by its own rules: the layer reads and writes them (irixlibc_sys.inc: XDR), and
# calls SGI's functions under these names for the stream
if [ $1 = 32 ]; then
	R=; for x in int u_int long u_long enum bool int32 uint32 time_t short u_short char u_char longlong_t u_longlong_t float double opaque string bytes; do R="$R --redefine-sym xdr_$x=wire_xdr_$x"; done
	objcopy $R "$O/rpc/xdr.o"; objcopy $R "$O/rpc/xdr_float.o"
fi
gcc -m$1 -O1 -w -fPIC -c "$C/rpc_compat/rpc_glue.c" -o "$O/rpc/rpc_glue.o"
ld -m $([ $1 = 32 ] && echo elf_i386 || echo elf_x86_64) -r "$O"/rpc/*.o -o "$O/rpc.o"
