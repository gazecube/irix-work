/* forced in before IRIX's RPC sources: the few places where the host's libc differs */
#include <sys/types.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <unistd.h>
#include <errno.h>
#include <netdb.h>
#include <sys/time.h>
#include <sgidefs.h>
#define _INITBSS = 0
#define _INITBSSS = {0}
#ifndef __USE_XOPEN
#define fds_bits __fds_bits
#endif
#define gettimeofday(t, ...) gettimeofday(t, 0)              /* IRIX: the second argument is optional */
extern char *rpc_errlist_(int);          /* sys_errlist[n] in the sources becomes rpc_errlist_(n) */
#define sys_nerr 4096
#define cond_t pthread_cond_t
#define _sigdelset sigdelset
#ifndef howmany
#define howmany(x, y) (((x) + ((y) - 1)) / (y))
#endif
#define _BSDgetgroups getgroups
/* IRIX's _r lookups return the entry */
static __inline__ struct hostent *rpc_ghbn_(const char *n, struct hostent *h, char *b, int l, int *e)
{ struct hostent *r = 0; return gethostbyname_r(n, h, b, l, &r, e) ? 0 : r; }
static __inline__ struct hostent *rpc_ghba_(const void *a, int al, int t, struct hostent *h, char *b, int l, int *e)
{ struct hostent *r = 0; return gethostbyaddr_r(a, al, t, h, b, l, &r, e) ? 0 : r; }
static __inline__ struct protoent *rpc_gpbn_(const char *n, struct protoent *p, char *b, int l)
{ struct protoent *r = 0; return getprotobyname_r(n, p, b, l, &r) ? 0 : r; }
#define gethostbyname_r rpc_ghbn_
#define gethostbyaddr_r rpc_ghba_
#define getprotobyname_r rpc_gpbn_
/* IRIX's select leaves the timeout alone; Linux's writes back the time left, which would turn the retry loop into a flood */
#include <sys/select.h>
static __inline__ int rpc_select_(int n, fd_set *r, fd_set *w, fd_set *x, const struct timeval *t)
{ struct timeval c; if (t) c = *t; return select(n, r, w, x, t ? &c : 0); }
#define select rpc_select_
