/* what IRIX's RPC code expects from the rest of its libc */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <syslog.h>
#include <unistd.h>
int _using_syslog;
char *rpc_errlist_(int n) { return strerror(n); }
int (*_mtlib_ctl)(int, ...);          /* the thread library's hooks: null, there is none */
int BSDgetgroups(int n, int *g) { return getgroups(n, (gid_t *)g); }
void _rpc_errorhandler(int level, const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    if (_using_syslog) vsyslog(level, fmt, a);
    else { vfprintf(stderr, fmt, a); fputc('\n', stderr); }
    va_end(a);
}
