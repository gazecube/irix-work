/* o32_libc.c : linked into every program converted from O32: the few calls of libc whose arguments or structures differ from N32's, which the
 * layer (libc.so.1) speaks.  Files have 32 bit sizes and inode numbers here, and a va_list walks 4 byte words with doubles at even places. */
#define _GNU_SOURCE
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/sysmacros.h>
#include <fcntl.h>
#define IMG ((char *)0)
#include "lift64_mem.h"
extern void irix_seterr(void);
extern void *irix_readdir(void *);
extern int lift_printf(const char *, const uint64_t *), lift_fprintf(void *, const char *, const uint64_t *), lift_sprintf(char *, const char *, const uint64_t *), lift_snprintf(char *, size_t, const char *, const uint64_t *);

/* ---- formatted output: the words sorted into one place for each argument, which libc.so.1 takes ---------------------------------------------- */
#define ARGS 64
static uint32_t word(const uint32_t *w, int marked, unsigned k) { lift_tag t; return marked ? (uint32_t)LD4((uintptr_t)(w + k), &t) : w[k]; }
/* w: the words, k: the first one to use.  Doubles stand at even places: of the array for a call, of memory for a va_list. */
static const uint64_t *sorted(uint64_t *out, const char *f, const uint32_t *w, int marked, unsigned k)
{
    unsigned n = 0, odd = marked ? (unsigned)((uintptr_t)w >> 2) & 1 : 0;
    int wide;
    while (*f && n < ARGS - 3) {
        if (*f++ != '%') continue;
        for (wide = 0; *f && !strchr("diouxXcsSCpnfFeEgGaA%", *f); f++) {
            if (*f == '*') out[n++] = (uint64_t)(int64_t)(int32_t)word(w, marked, k++);
            if (*f == 'l') wide++;
            if (*f == 'L') wide = 2;
        }
        if (!*f) break;
        if (*f == '%') { f++; continue; }
        if (strchr("fFeEgGaA", *f) || (wide >= 2 && strchr("diouxXn", *f) && *f != 'n')) {
            if ((k + odd) & 1) k++;
            out[n++] = (uint64_t)word(w, marked, k) << 32 | word(w, marked, k + 1);
            k += 2;
        } else out[n++] = (uint64_t)(int64_t)(int32_t)word(w, marked, k++);
        f++;
    }
    return out;
}
int o32_printf(uint32_t f, const uint32_t *w) { uint64_t a[ARGS]; return lift_printf((char *)(uintptr_t)f, sorted(a, (char *)(uintptr_t)f, w - 1, 0, 1)); }
int o32_fprintf(uint32_t h, uint32_t f, const uint32_t *w) { uint64_t a[ARGS]; return lift_fprintf((void *)(uintptr_t)h, (char *)(uintptr_t)f, sorted(a, (char *)(uintptr_t)f, w - 2, 0, 2)); }
int o32_sprintf(uint32_t s, uint32_t f, const uint32_t *w) { uint64_t a[ARGS]; return lift_sprintf((char *)(uintptr_t)s, (char *)(uintptr_t)f, sorted(a, (char *)(uintptr_t)f, w - 2, 0, 2)); }
int o32_snprintf(uint32_t s, uint32_t n, uint32_t f, const uint32_t *w) { uint64_t a[ARGS]; return lift_snprintf((char *)(uintptr_t)s, n, (char *)(uintptr_t)f, sorted(a, (char *)(uintptr_t)f, w - 3, 0, 3)); }
int o32_syslog(uint32_t p, uint32_t f, const uint32_t *w) { (void)p; (void)f; (void)w; return 0; }
int o32_vprintf(const char *f, const uint32_t *ap) { uint64_t a[ARGS]; return lift_printf(f, sorted(a, f, ap, 1, 0)); }
int o32_vfprintf(void *h, const char *f, const uint32_t *ap) { uint64_t a[ARGS]; return lift_fprintf(h, f, sorted(a, f, ap, 1, 0)); }
int o32_vsprintf(char *s, const char *f, const uint32_t *ap) { uint64_t a[ARGS]; return lift_sprintf(s, f, sorted(a, f, ap, 1, 0)); }

/* ---- files ---------------------------------------------------------------------------------------------------------------------------------- */
/* asked for with statx() and statfs64(): stat64() and its like are taken for the layer's own, which write N32's structure */
static int put(uintptr_t o, int fd, const char *p, int flags)
{
    struct statx s;
    int k, r = statx(fd, p, flags, STATX_BASIC_STATS, &s);
    irix_seterr();
    if (r) return r;
    for (k = 0; k < 136; k += 4) ST4(o + k, 0, 0);
    ST4(o, makedev(s.stx_dev_major, s.stx_dev_minor), 0); ST4(o + 16, (uint32_t)s.stx_ino, 0); ST4(o + 20, s.stx_mode, 0); ST4(o + 24, s.stx_nlink, 0); ST4(o + 28, s.stx_uid, 0); ST4(o + 32, s.stx_gid, 0);
    ST4(o + 36, makedev(s.stx_rdev_major, s.stx_rdev_minor), 0); ST4(o + 48, s.stx_size > 0x7fffffff ? 0x7fffffff : (uint32_t)s.stx_size, 0);
    ST4(o + 56, (uint32_t)s.stx_atime.tv_sec, 0); ST4(o + 60, s.stx_atime.tv_nsec, 0); ST4(o + 64, (uint32_t)s.stx_mtime.tv_sec, 0); ST4(o + 68, s.stx_mtime.tv_nsec, 0);
    ST4(o + 72, (uint32_t)s.stx_ctime.tv_sec, 0); ST4(o + 76, s.stx_ctime.tv_nsec, 0); ST4(o + 80, s.stx_blksize, 0); ST4(o + 84, (uint32_t)s.stx_blocks, 0);
    return 0;
}
int o32_stat(const char *p, uintptr_t o) { return put(o, AT_FDCWD, p, 0); }
int o32_lstat(const char *p, uintptr_t o) { return put(o, AT_FDCWD, p, AT_SYMLINK_NOFOLLOW); }
int o32_fstat(int fd, uintptr_t o) { return put(o, fd, "", AT_EMPTY_PATH); }
static uint32_t few(unsigned long long v) { return v > 0x7fffffff ? 0x7fffffff : (uint32_t)v; }
static int putv(uintptr_t o, int r, const struct statfs64 *v)
{
    int k;
    irix_seterr();
    if (r) return r;
    for (k = 0; k < 156; k += 4) ST4(o + k, 0, 0);
    ST4(o, (uint32_t)v->f_bsize, 0); ST4(o + 4, (uint32_t)v->f_frsize, 0); ST4(o + 8, few(v->f_blocks), 0); ST4(o + 12, few(v->f_bfree), 0); ST4(o + 16, few(v->f_bavail), 0);
    ST4(o + 20, few(v->f_files), 0); ST4(o + 24, few(v->f_ffree), 0); ST4(o + 28, few(v->f_ffree), 0); ST4(o + 56, (uint32_t)v->f_namelen, 0);
    return 0;
}
int o32_statvfs(const char *p, uintptr_t o) { struct statfs64 v; int r = statfs64(p, &v); return putv(o, r, &v); }
int o32_fstatvfs(int fd, uintptr_t o) { struct statfs64 v; int r = fstatfs64(fd, &v); return putv(o, r, &v); }
int o32_statfs(const char *p, uintptr_t o, int len, int type)
{
    struct statfs64 v;
    int r = statfs64(p, &v), k;
    (void)type;
    irix_seterr();
    if (r) return r;
    uint32_t w[7] = { 0, (uint32_t)v.f_bsize, (uint32_t)v.f_frsize, few(v.f_blocks), few(v.f_bfree), few(v.f_files), few(v.f_ffree) };
    for (k = 0; k < 7 && 4 * k + 4 <= len; k++) ST4(o + 4 * k, w[k], 0);
    return 0;
}
/* struct dirent: ino, off (4 bytes each), length of the entry, name at 10; N32 has the name at 18 */
void *o32_readdir(void *d)
{
    static __thread uint32_t e[70];
    unsigned char *p = irix_readdir(d);
    lift_tag t;
    size_t n;
    if (!p) return 0;
    n = strlen((char *)p + 18);
    ST4((uintptr_t)e, (uint32_t)LD8((uintptr_t)p, &t) ? (uint32_t)LD8((uintptr_t)p, &t) : 1, 0);
    ST4((uintptr_t)e + 4, 0, 0);
    ST2((uintptr_t)e + 8, (uint16_t)((10 + n + 1 + 3) & ~3u), 0);
    for (size_t k = 0; k <= n && k < 260; k++) ST1((uintptr_t)e + 10 + k, p[18 + k]);
    return e;
}

/* ---- the compiler's helpers for 64 bit integers: as a rule written out where they are called (lift_o32.py), here for a call through a pointer:
 * high word in the result, low word in lift_o3, floating point in lift_of and lift_or --------------------------------------------------------- */
extern __thread uint64_t lift_of[2] __attribute__((weak, tls_model("initial-exec"))), lift_or[2] __attribute__((weak, tls_model("initial-exec"))), lift_o3 __attribute__((weak, tls_model("initial-exec")));
static uint64_t two(uint64_t v) { lift_o3 = (uint64_t)(int64_t)(int32_t)v; return (uint32_t)(v >> 32); }
#define PAIR(h, l) ((uint64_t)(h) << 32 | (l))
#define W4 uint32_t ah, uint32_t al, uint32_t bh, uint32_t bl
uint64_t __ll_mul(W4) { return two(PAIR(ah, al) * PAIR(bh, bl)); }
uint64_t __ll_div(W4) { int64_t b = (int64_t)PAIR(bh, bl); return two((uint64_t)((int64_t)PAIR(ah, al) / (b ? b : 1))); }
uint64_t __ll_lshift(W4) { (void)bh; return two(PAIR(ah, al) << (bl & 63)); }
uint64_t __ll_rshift(W4) { (void)bh; return two((uint64_t)((int64_t)PAIR(ah, al) >> (bl & 63))); }
uint64_t __ull_rshift(W4) { (void)bh; return two(PAIR(ah, al) >> (bl & 63)); }
static uint64_t bits(double d) { union { double d; uint64_t u; } x = { .d = d }; return x.u; }
static uint32_t bitsf(float f) { union { float f; uint32_t u; } x = { .f = f }; return x.u; }
uint64_t __ll_to_d(uint32_t h, uint32_t l) { lift_or[0] = bits((double)(int64_t)PAIR(h, l)); return 0; }
uint64_t __ull_to_d(uint32_t h, uint32_t l) { lift_or[0] = bits((double)PAIR(h, l)); return 0; }
uint64_t __ll_to_f(uint32_t h, uint32_t l) { lift_or[0] = bitsf((float)(int64_t)PAIR(h, l)); return 0; }
uint64_t __d_to_ll(void) { union { uint64_t u; double d; } x = { lift_of[0] }; return two((uint64_t)(int64_t)x.d); }
uint64_t __f_to_ll(void) { union { uint32_t u; float f; } x = { (uint32_t)lift_of[0] }; return two((uint64_t)(int64_t)x.f); }
extern int irix_fseek(void *, long, int);
int o32_fseek64(void *f, int64_t o, int w) { return irix_fseek(f, (long)o, w); }
