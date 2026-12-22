/* irixlibc_calls.inc: structures, numbers and errors as lifted code sees them */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>
#include "../../../irix-re/recomp/tools/lift64_mem.h"
extern int irix_errno, irix_mkdir(const char *, unsigned), irix_rmdir(const char *), irix_lstat64(const char *, void *), irix_statvfs64(const char *, void *),
    irix_getrlimit(int, void *), irix_poll(void *, unsigned long, int), irix_pipe(int *), irix_scandir(const char *, void ***, int (*)(void *), int (*)(const void *, const void *)),
    irix_alphasort(const void *, const void *), irix_socket(int, int, int), irix_connect(int, void *, int), irix_readlink(const char *, char *, size_t);
extern long irix_sysinfo(int, char *, long), irix_prctl(int, ...), irix_mktime(int *), irix_strtol(const char *, char **, int);
extern int *irix_localtime_r(const void *, int *);
extern char *irix_strerror(int);
#define T(x) do { int v_ = !!(x); bad |= !v_; printf("%-4s %s\n", v_ ? "ok" : "BAD", #x); } while (0)
#define L4(p) LD4((uintptr_t)(p), &t)
int main(void)
{
    int bad = 0, fd[2];
    lift_tag t;
    static char b[512] __attribute__((aligned(8)));
    irix_errno = 0;
    T(irix_mkdir("/", 0755) == -1 && irix_errno == 17);
    T(irix_rmdir("/usr") == -1 && irix_errno != 0);
    irix_errno = 0; T(irix_lstat64("/usr", b) == 0 && (L4(b + 24) & 0xf000) == 0x4000 && irix_errno == 0);
    T(irix_statvfs64("/", b) == 0 && L4(b) >= 512 && LD8((uintptr_t)b + 8, &t) > LD8((uintptr_t)b + 16, &t) && !strcmp(b + 60, "xfs"));
    T(irix_getrlimit(5, b) == 0 && LD8((uintptr_t)b, &t) == (unsigned long long)sysconf(_SC_OPEN_MAX));
    { struct { uint16_t f, p; uint32_t a, z[2]; } a = { 2, 1, 0x7f000001 }; int s = irix_socket(2, 2, 0); T(irix_connect(s, &a, 16) == -1 && irix_errno == 146); }
    T(!strcmp(irix_strerror(146), "Connection refused") && !strcmp(irix_strerror(2), "No such file or directory"));
    irix_errno = 0; T(irix_strtol("12", 0, 10) == 12 && irix_errno == 0);
    T(irix_strtol("99999999999", 0, 10) == 0x7fffffff && irix_errno == 34);
    { int m[10]; time_t c = 1000000000; m[9] = 777; irix_localtime_r(&c, m); T(m[9] == 777 && m[5] == 101 && irix_mktime(m) == 1000000000 && m[9] == 777); }
    irix_pipe(fd); write(fd[1], "x", 1);
    { struct { int fd; short e, r; } p = { fd[0], 1, 0 }; T(irix_poll(&p, 1, 1000) == 1 && p.r == 1); }
    { void **l; int n = irix_scandir("/", &l, 0, irix_alphasort), k, seen = 0; for (k = 0; k < n; k++) seen |= !strcmp((char *)l[k] + 18, "usr"); T(n > 5 && seen && !strcmp((char *)l[0] + 18, ".")); }
    T(irix_sysinfo(2, b, 100) == (long)strlen(b) + 1 && b[0]);
    T(irix_prctl(5) >= 1 && irix_prctl(14) == 0);
    T(irix_readlink("/proc/self/exe", b, 200) > 5 && b[0] == '/' && LD4((uintptr_t)b, &t) >> 24 == '/');
    {   /* a double and a long long are one IRIX register and two words of an i386 call */
        extern int lift_sprintf(char *, const char *, const uint64_t *), lift_snprintf(char *, size_t, const char *, const uint64_t *);
        extern long irix_gethostid(void);
        union { double d; uint64_t u; } x = { 15.6 };
        uint64_t r[] = { x.u, (uintptr_t)"GB", 123456789012345ull, (uint64_t)-7ll };
        T(lift_sprintf(b, "%5.1f %s %lld %d", r) == 27 && !strcmp(b, " 15.6 GB 123456789012345 -7"  ) || (puts(b), 0));
        T(lift_snprintf(b, 5, "%5.1f %s", r) == 8 && !strcmp(b, " 15."));
        T((unsigned long)irix_gethostid() >> 24 != 0);
    }
    { extern int irix_access(const char *, int); T(!irix_access("/bin/sh", 16) && irix_access("/usr", 16) == -1 && irix_access("/etc/passwd", 16) == -1 && !irix_access("/etc/passwd", 4) && !irix_access("/usr", 0)); }
    { extern char *irix_basename(char *); char x[] = "/a/pages/Applications/", y[] = "/a/b", z[] = "/";
      T(!strcmp(irix_basename(x), "Applications") && !strcmp(irix_basename(y), "b") && !strcmp(irix_basename(z), "/") && !strcmp(irix_basename(0), ".")); }
    return bad;
}
