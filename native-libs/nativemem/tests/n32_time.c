/* times that lie in memory as the bytes of a file, and as numbers */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../../../irix-re/recomp/tools/lift64_mem.h"
extern char *irix_ctime(const void *); extern struct tm *irix_localtime(const void *), *irix_gmtime(const void *); extern int cftime(char *, const char *, const void *), irix_utime(const char *, const void *), irix_utimes(const char *, const void *);
int main(void)
{
    static uint8_t m[32] __attribute__((aligned(16))), n[32] __attribute__((aligned(16))); static const uint8_t b[8] = { 0x6b, 0x30, 0xf2, 0xae, 0x6b, 0x30, 0xf2, 0xaf };
    char t[128]; struct stat st; int bad = 0, i; uint8_t *p; char f[] = "/var/tmp/n32timeXXXXXX";
#define T(x) do { int v_ = !!(x); bad |= !v_; printf("%-4s %s %s\n", v_ ? "ok" : "BAD", p == m ? "bytes " : "number", #x); } while (0)
    setenv("TZ", "MST7", 1); close(mkstemp(f));
    for (i = 0; i < 8; i++) ST1((uintptr_t)m + i, b[i]);
    ST4((uintptr_t)n, 0x6b30f2ae, 0); ST4((uintptr_t)n + 4, 0x6b30f2af, 0);
    for (i = 0; i < 2; i++) { p = i ? n : m;
        T(!strcmp(irix_ctime(p), "Sun Dec 27 04:12:46 2026\n")); T(irix_localtime(p)->tm_hour == 4); T(irix_gmtime(p)->tm_hour == 11);
        cftime(t, "%H:%M:%S", p); T(!strcmp(t, "04:12:46"));
        T(irix_utime(f, p) == 0 && !stat(f, &st) && st.st_atime == 0x6b30f2ae && st.st_mtime == 0x6b30f2af);
    }
    unlink(f); return bad;
}
