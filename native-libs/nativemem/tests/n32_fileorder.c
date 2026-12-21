/* Files are big-endian for lifted code: numbers written by it reach the file as an IRIX machine writes them, and come
 * back through read and mmap as the same numbers.  LD and ST are the accesses that lifted code makes. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include "../../../irix-re/recomp/tools/lift64_mem.h"
extern long irix_read(int, void *, size_t), irix_write(int, const void *, size_t);
extern void *irix_mmap(void *, size_t, int, int, int, long);
extern int irix_munmap(void *, size_t);
#define T(x) do { int v_ = !!(x); bad |= !v_; printf("%-4s %s\n", v_ ? "ok" : "BAD", #x); } while (0)
int main(void)
{
    char p[] = "/tmp/orderXXXXXX";
    int fd = mkstemp(p), bad = 0;
    lift_tag t;
    unsigned char raw[24];
    static char buf[4096] __attribute__((aligned(8)));
    uintptr_t b = (uintptr_t)buf, m;
    unlink(p);
    ST4(b, 0x01020304, 0); ST2(b + 4, 0x0506, 0); ST1(b + 6, 7); ST1(b + 7, 8); ST8(b + 8, 0x1112131415161718ull, 0); memcpy(buf + 16, "text", 5);
    T(irix_write(fd, buf, 24) == 24);
    T(pread(fd, raw, 24, 0) == 24 && !memcmp(raw, "\1\2\3\4\5\6\7\10\x11\x12\x13\x14\x15\x16\x17\x18text", 21));
    T(LD4(b, &t) == 0x01020304);                                       /* the buffer itself is as it was */
    lseek(fd, 0, 0);
    T(irix_read(fd, buf + 1024, 24) == 24);
    T(LD4(b + 1024, &t) == 0x01020304 && LD2(b + 1028, &t) == 0x0506 && LD8(b + 1032, &t) == 0x1112131415161718ull);
    T(!strcmp(buf + 1040, "text"));
    ST4(b + 2048, 77, 0); ST4(b + 2052, 99, 0); lseek(fd, 0, 0);
    T(irix_read(fd, buf + 2052, 4) == 4 && LD4(b + 2052, &t) == 0x01020304 && LD4(b + 2048, &t) == 77);
    m = (uintptr_t)irix_mmap(0, 24, 3, 1, fd, 0);
    T(m < 0x80000000u && LD4(m, &t) == 0x01020304 && LD8(m + 8, &t) == 0x1112131415161718ull);
    ST4(m, 0xa1a2a3a4, 0);
    T(!irix_munmap((void *)m, 24) && pread(fd, raw, 8, 0) == 8 && !memcmp(raw, "\xa1\xa2\xa3\xa4\5\6\7\10", 8));
    { void *big = malloc(5 << 20); T((uintptr_t)big < 0x80000000u); }
    return bad;
}
