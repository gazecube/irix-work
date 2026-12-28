/* IRIX libc and SGI Xlib layer for N64 code lifted to x86_64 (lift_n64.py), over glibc and the host libX11.
 *
 * Lifted code keeps the IRIX struct layouts and constants it was compiled with.  N64 is LP64, so most of libc
 * can be called directly; this file holds what differs:
 *   - stdio: the IRIX FILE (32 bytes, getc/putc are macros over its fields) and __iob;
 *   - errno as a variable, __oserror();
 *   - struct stat, struct passwd, BSD struct dirent;
 *   - the ctype table behind __libc_attr;
 *   - SGI Xlib entry points: FAST_QUARKS names (resource names passed as small negative numbers), the fast atom
 *     table, the NumLock modifier query.
 * The build renames the lifted objects' references to the wrapped libc functions to irix_<name>
 * (objcopy --redefine-syms), so native code in the same process keeps the real ones.
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <malloc.h>
#include <sys/mman.h>
#include <pthread.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <shadow.h>
#include <grp.h>
#include <signal.h>
#include <sys/wait.h>
#include <time.h>
#include <wchar.h>
#include <sys/sysmacros.h>
#include <sched.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/Xresource.h>
#include <X11/Xutil.h>
#include <wchar.h>
#include <X11/keysym.h>

/* ---- width shadow: one byte per 8-byte memory cell, set while the cell holds one 64-bit value written by lifted code
 *      (see lift_n64.py).  The whole user address space maps into 16 TB of lazily allocated memory. ------------------------- */
#include "../../../irix-re/recomp/tools/lift64_mem.h"

/* This file serves both ABIs: built for x86_64 it is the libc of lifted N64 code, built with -m32 that of lifted
 * N32 code.  Layouts that differ between the two are under ILP32. */
#if __SIZEOF_POINTER__ == 4
#define ILP32 1
uint8_t *lift_sh_base;                              /* 512 MB of lazily allocated memory, wherever there is room */
#define STP(p, v) ST4((uintptr_t)(p), (uint32_t)(v), 0)     /* store a long or a pointer */
#define LDP(p, t) LD4((uintptr_t)(p), t)
#else
#define ILP32 0
#define STP(p, v) ST8((uintptr_t)(p), (uint64_t)(v), 0)
#define LDP(p, t) LD8((uintptr_t)(p), t)
#endif

static void sh_ready_set(void);
__attribute__((constructor(101))) static void shadow_init(void)
{
#if ILP32
    void *p = mmap(0, 1u << 29, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    lift_sh_base = p == MAP_FAILED ? 0 : p;
#else
    void *p = mmap(SH_BASE, 1ull << 44, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
#endif
#if ILP32                                           /* the heap comes from brk, as on IRIX: large blocks stay below 2 GB */
    mallopt(M_MMAP_MAX, 0);
    mallopt(M_ARENA_MAX, 1);
#endif
    if (p != (void *)SH_BASE) {
        fprintf(stderr, "libc.so.1: cannot map the width shadow at %p\n", (void *)SH_BASE);
        abort();
    }
    sh_ready_set();
}
static void sh_clear(const void *p, size_t n)
{
    if (p && n) memset(&SH(p), 0, ((uintptr_t)p + n + 7) / 8 - (uintptr_t)p / 8);
}

/* The allocator of the whole process, native libraries included: a block starts without marks.  Xlib frees and reuses
 * memory that lifted code wrote; a window title in a block that held numbers was read as numbers ("looTsehc"). */
extern void *__libc_malloc(size_t), *__libc_calloc(size_t, size_t), *__libc_realloc(void *, size_t), *__libc_memalign(size_t, size_t);
extern void __libc_free(void *);
static int sh_ready;                                /* the shadow is mapped (shadow_init) */
static void sh_ready_set(void) { sh_ready = 1; }
static void *unmarked(void *p) { if (p && sh_ready) sh_clear(p, malloc_usable_size(p)); return p; }
void *malloc(size_t n) { return unmarked(__libc_malloc(n)); }
void *calloc(size_t a, size_t b) { return unmarked(__libc_calloc(a, b)); }
void *realloc(void *p, size_t n) { return unmarked(__libc_realloc(p, n)); }
void *memalign(size_t a, size_t n) { return unmarked(__libc_memalign(a, n)); }
void *aligned_alloc(size_t a, size_t n) { return unmarked(__libc_memalign(a, n)); }
int posix_memalign(void **o, size_t a, size_t n) { void *p = unmarked(__libc_memalign(a, n)); if (!p) return ENOMEM; *o = p; return 0; }
void free(void *p) { __libc_free(p); }

/* memory handed out to lifted code starts unmarked, and marks do not outlive the block */
/* A few bytes behind every block are free, as on IRIX, whose blocks were multiples of eight with a zero byte behind them: SGI's
 * NEdit writes the end of a menu label one byte too far, which here destroyed the size of the next block. */
#define SPARE 8
/* And a block starts as zeros.  IRIX promises that as little as the host, but a program there has a heap of its own and gets fresh pages at
 * its start, while here the host's libraries have used and freed plenty before: SGI's dtUtilities frees a field that it never set.  Large
 * blocks come fresh from the kernel anyway. */
#define ZEROED (64 << 10)
void *irix_malloc(size_t n)
{
    void *p = malloc(n > (size_t)-1 - SPARE ? n : n + SPARE);
    size_t u;
    if (p) { u = malloc_usable_size(p); if (u <= ZEROED) memset(p, 0, u); sh_clear(p, u); }
    return p;
}
void *irix_calloc(size_t a, size_t b) { size_t n; void *p = __builtin_mul_overflow(a, b, &n) || n > (size_t)-1 - SPARE ? NULL : calloc(1, n + SPARE); if (p) sh_clear(p, malloc_usable_size(p)); return p; }
void irix_free(void *p) { if (p) sh_clear(p, malloc_usable_size(p)); free(p); }
void *irix_realloc(void *p, size_t n)
{
    size_t old = p ? (malloc_usable_size(p) + 7) / 8 : 0, keep;
    unsigned char *save = old ? malloc(old) : 0;
    void *q;
    if (save) { memcpy(save, &SH(p), old); memset(&SH(p), 0, old); }
    q = realloc(p, n && n <= (size_t)-1 - SPARE ? n + SPARE : n);
    if (q) {
        sh_clear(q, malloc_usable_size(q));
        keep = (malloc_usable_size(q) + 7) / 8;
        if (keep > old) keep = old;
        if (save && !((uintptr_t)q & 7)) memcpy(&SH(q), save, keep);
    } else if (save && n) {
        memcpy(&SH(p), save, old);              /* the old block is still there */
    }
    free(save);
    return q;
}
/* Block operations follow the states.  Whole cells move with their shadow when source and destination are aligned
 * alike (a structure keeps its native layout); anything else is copied unit by unit (units_fwd).  Memory that lifted
 * code never wrote takes the native path. */
static int sh_clean(const void *p, size_t n)
{
    const unsigned char *a = &SH(p), *e = &SH((const char *)p + n - 1) + 1;
    if (!n) return 1;
    if (e - a <= 16) { while (a < e) if (*a++) return 0; return 1; }
    return a[0] == 0 && !memcmp(a, a + 1, (size_t)(e - a) - 1);
}
/* Copy unit by unit: a native 64-, 32- or 16-bit value of the source stays one in the destination when the
 * destination is aligned for it, memory lifted code never wrote is copied as it is and stays unmarked, and the rest
 * goes byte by byte through the accessors (the big-endian machine's view). */
static void units_fwd(unsigned char *d, const unsigned char *s, size_t n)
{
    while (n) {
        uintptr_t sa = (uintptr_t)s, da = (uintptr_t)d;
        unsigned st = SH(sa), h = (sa >> 2) & 1, code = (st >> (2 * h)) & 3, u = 1;
        if (!(sa & 7) && n >= 8 && (st == 0 || (st & 0x0f) == ST_Q)) {
            if (!(da & 7)) {
                LM64(da) = LM64(sa);
                SH(da) = (uint8_t)st;
                u = 8;
            } else if (st == 0 && !(da & 3)) {
                code = ST_U;                                   /* as two unmarked halves, below */
            }
        }
        if (u == 1 && !(sa & 3) && n >= 4 && !(da & 3) && (st & 0x0f) != ST_Q && code != ST_N) {
            uintptr_t c = da & ~(uintptr_t)7;
            unsigned dh = (da >> 2) & 1;
            if (code == ST_W) {
                ST4(da, LM32(sa), 0);
            } else {
                if ((SH(c) & 0x0f) == ST_Q) lm_split_q(c);
                LM32(da) = LM32(sa);
                SH(c) = (uint8_t)(SH(c) & ~((3u << (2 * dh)) | (3u << (4 + 2 * dh))));
            }
            u = 4;
        }
        if (u == 1 && !(sa & 1) && n >= 2 && !(da & 1) && (st & 0x0f) != ST_Q && code == ST_N && (st & (0x10u << ((sa >> 1) & 3)))) {
            ST2(da, LM16(sa), 0);
            u = 2;
        }
        if (u == 1)
            ST1(da, LD1(sa));
        d += u; s += u; n -= u;
    }
}
static void units_move(unsigned char *d, const unsigned char *s, size_t n)
{
    if (d < s || d >= s + n) {
        units_fwd(d, s, n);
    } else {                                                   /* overlapping upwards: through a copy laid out like the source */
        size_t lead = (uintptr_t)s & 7, cells = (lead + n + 7) / 8;
        unsigned char *raw = 0, *t;
        if (posix_memalign((void **)&raw, 8, cells * 8)) abort();
        t = raw + lead;
        memcpy(raw, s - lead, cells * 8);
        memcpy(&SH(raw), &SH(s), cells);
        units_fwd(d, t, n);
        memset(&SH(raw), 0, cells);
        free(raw);
    }
}
static void *lm_move(void *dv, const void *sv, size_t n)
{
    unsigned char *d = dv;
    const unsigned char *s = sv;
    size_t head, mid;
    if (!n || d == s) return dv;
    if (sh_clean(s, n) && sh_clean(d, n)) return memmove(dv, sv, n);
    if ((((uintptr_t)d ^ (uintptr_t)s) & 7) || n < 8) {
        units_move(d, s, n);
        return dv;
    }
    /* aligned alike: whole cells move with their shadow */
    head = (size_t)(-(uintptr_t)d & 7);
    mid = (n - head) & ~(size_t)7;
    if (d < s || d >= s + n) {
        units_fwd(d, s, head);
        memmove(d + head, s + head, mid);
        memmove(&SH(d + head), &SH(s + head), mid / 8);
        units_fwd(d + head + mid, s + head + mid, n - head - mid);
    } else {
        units_move(d + head + mid, s + head + mid, n - head - mid);
        memmove(d + head, s + head, mid);
        memmove(&SH(d + head), &SH(s + head), mid / 8);
        units_move(d, s, head);
    }
    return dv;
}
/* A native function has just put n plain bytes at p (read, sprintf): the states become "single bytes", so a wider load
 * composes them the big-endian way, which is right for text and for IRIX's binary files alike.  The bytes around them
 * in the first and last cell keep their values. */
#define ST_BYTES ((uint8_t)(ST_N | ST_N << 2))
static void lm_raw(void *p, long n)
{
    unsigned char keep[16], *b = p;
    uintptr_t a = (uintptr_t)p, e = a + (uintptr_t)n, h;
    long head, tail;
    if (!p || n <= 0) return;
    if (!sh_clean(p, (size_t)n)) {
        head = n < 8 ? n : 8;
        tail = n < 16 ? n - head : 8;
        memcpy(keep, b, (size_t)head);
        memcpy(keep + 8, b + n - tail, (size_t)tail);
        lm_native((uintptr_t)p, (uint64_t)n);
        memcpy(b, keep, (size_t)head);
        memcpy(b + n - tail, keep + 8, (size_t)tail);
    }
    for (h = a & ~(uintptr_t)3; h < e; ) {
        if (!(h & 7) && h >= a && h + 8 <= e) {                      /* whole cells */
            size_t cells = (e - h) / 8;
            memset(&SH(h), ST_BYTES, cells);
            h += 8 * cells;
        } else {
            unsigned k = (h >> 2) & 1, q;
            uint8_t v = (uint8_t)((SH(h) & ~(3u << (2 * k))) | (ST_N << (2 * k)));
            for (q = 0; q < 2; q++) if (h + 2 * q + 2 > a && h + 2 * q < e) v &= (uint8_t)~(0x10u << (2 * k + q));
            SH(h) = v;
            h += 4;
        }
    }
}
/* The other way: what a file or a socket gets of memory written by lifted code are the bytes a big-endian machine has
 * there.  Returns b itself when it holds nothing but bytes, else a copy to free. */
static int lm_isbytes(const void *b, size_t n)
{
    const uint8_t *a = &SH(b), *e = &SH((const char *)b + n - 1) + 1;
    for (; n && a < e; a++) if (*a && ((*a & 5) || (*a & 0xf0))) return 0;
    return 1;
}
static const void *lm_wire(const void *b, size_t n, void **copy)
{
    size_t k;
    uint8_t *c;
    *copy = 0;
    if (!b || lm_isbytes(b, n) || !(c = malloc(n))) return b;
    for (k = 0; k < n; ) {
        uintptr_t a = (uintptr_t)b + k;
        if (!(a & 7) && k + 8 <= n) {
            uint8_t s = SH(a);
            uint64_t v = LM64(a);
            if ((s & 0x0f) == ST_Q) v = __builtin_bswap64(v);
            else if (s == (ST_W | ST_W << 2)) v = __builtin_bswap64(v << 32 | v >> 32);
            else if (s && s != ST_BYTES) goto bytes;
            memcpy(c + k, &v, 8);
            k += 8;
            continue;
        }
    bytes:
        c[k] = LD1(a);
        k++;
    }
    return *copy = c;
}
static void lm_tobytes(void *b, size_t n)                             /* the same in place, for a shared file mapping */
{
    void *c;
    if (n && lm_wire(b, n, &c) != b) { sh_clear(b, n); memcpy(b, c, n); lm_raw(b, (long)n); free(c); }
}
void *irix_memcpy(void *d, const void *s, size_t n) { return lm_move(d, s, n); }
void *irix_memmove(void *d, const void *s, size_t n) { return lm_move(d, s, n); }
void irix_bcopy(const void *s, void *d, size_t n) { lm_move(d, s, n); }
void *irix_memset(void *dv, int c, size_t n)
{
    unsigned char *d = dv;
    size_t head, mid, i;
    if (sh_clean(d, n)) return memset(dv, c, n);
    head = (size_t)(-(uintptr_t)d & 7);
    if (head > n) head = n;
    mid = (n - head) & ~(size_t)7;
    for (i = 0; i < head; i++) ST1((uintptr_t)(d + i), (uint8_t)c);
    memset(d + head, c, mid);
    memset(&SH(d + head), 0, mid / 8);
    for (i = head + mid; i < n; i++) ST1((uintptr_t)(d + i), (uint8_t)c);
    return dv;
}
void irix_bzero(void *d, size_t n) { irix_memset(d, 0, n); }
int irix_memcmp(const void *av, const void *bv, size_t n)
{
    const unsigned char *a = av, *b = bv;
    size_t i;
    if (sh_clean(a, n) && sh_clean(b, n)) return memcmp(av, bv, n);
    for (i = 0; i < n; i++) {
        int x = LD1((uintptr_t)(a + i)), y = LD1((uintptr_t)(b + i));
        if (x != y) return x - y;
    }
    return 0;
}
int irix_bcmp(const void *a, const void *b, size_t n) { return irix_memcmp(a, b, n) != 0; }

/* String functions: a string is bytes, but its storage may have been written in wider units (a byte table that the
 * data conversion took for words, a buffer filled by word stores).  Read through the states when the shadow says so. */
static size_t lm_strlen(const char *p)
{
    size_t n = 0;
    for (;;) {
        if (SH(p + n) == 0) {                       /* the rest of this cell is plain bytes */
            do { if (!p[n]) return n; n++; } while ((uintptr_t)(p + n) & 7);
        } else {
            if (!LD1((uintptr_t)(p + n))) return n;
            n++;
        }
    }
}
static const char *lm_plain(const char *p, size_t n, char **tmp)      /* n bytes of p as plain bytes */
{
    size_t i;
    *tmp = 0;
    if (sh_clean(p, n)) return p;
    *tmp = malloc(n + 1);
    for (i = 0; i < n; i++) (*tmp)[i] = (char)LD1((uintptr_t)(p + i));
    (*tmp)[n] = 0;
    return *tmp;
}
size_t irix_strlen(const char *p) { return lm_strlen(p); }
int irix_strcmp(const char *a, const char *b)
{
    char *ta, *tb;
    int r = strcmp(lm_plain(a, lm_strlen(a) + 1, &ta), lm_plain(b, lm_strlen(b) + 1, &tb));
    free(ta); free(tb);
    return r;
}
int irix_strncmp(const char *a, const char *b, size_t n)
{
    char *ta, *tb;
    size_t la = lm_strlen(a) + 1, lb = lm_strlen(b) + 1;
    int r = strncmp(lm_plain(a, la < n ? la : n, &ta), lm_plain(b, lb < n ? lb : n, &tb), n);
    free(ta); free(tb);
    return r;
}
char *irix_strcpy(char *d, const char *s) { lm_move(d, s, lm_strlen(s) + 1); return d; }
char *irix_strcat(char *d, const char *s) { lm_move(d + lm_strlen(d), s, lm_strlen(s) + 1); return d; }
char *irix_strncpy(char *d, const char *s, size_t n)
{
    size_t l = lm_strlen(s);
    if (l >= n) { lm_move(d, s, n); return d; }
    lm_move(d, s, l + 1);
    irix_memset(d + l + 1, 0, n - l - 1);
    return d;
}
char *irix_strchr(const char *p, int c)
{
    size_t i, n = lm_strlen(p);
    for (i = 0; i <= n; i++) if (LD1((uintptr_t)(p + i)) == (uint8_t)c) return (char *)p + i;
    return 0;
}
char *irix_strrchr(const char *p, int c)
{
    size_t n = lm_strlen(p) + 1;
    while (n--) if (LD1((uintptr_t)(p + n)) == (uint8_t)c) return (char *)p + n;
    return 0;
}

/* ---- errno --------------------------------------------------------------------------------------------------------- */
int irix_errno;                                     /* the `errno` variable of code that was built without threads */
/* error numbers: the host's to IRIX's and back (the kernel's IRIX personality has the same table) */
static const unsigned short e_map[] = {
	/* 1..34 (EPERM..ERANGE) are the same on both */
	[1] = 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17,
	18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34,
	[EDEADLK]	= 45,	[ENAMETOOLONG]	= 78,	[ENOLCK]	= 46,
	[ENOSYS]	= 89,	[ENOTEMPTY]	= 93,	[ELOOP]		= 90,
	[ENOMSG]	= 35,	[EIDRM]		= 36,	[ECHRNG]	= 37,
	[EL2NSYNC]	= 38,	[EL3HLT]	= 39,	[EL3RST]	= 40,
	[ELNRNG]	= 41,	[EUNATCH]	= 42,	[ENOCSI]	= 43,
	[EL2HLT]	= 44,	[EBADE]		= 50,	[EBADR]		= 51,
	[EXFULL]	= 52,	[ENOANO]	= 53,	[EBADRQC]	= 54,
	[EBADSLT]	= 55,	[EBFONT]	= 57,	[ENOSTR]	= 60,
	[ENODATA]	= 61,	[ETIME]		= 62,	[ENOSR]		= 63,
	[ENONET]	= 64,	[ENOPKG]	= 65,	[EREMOTE]	= 66,
	[ENOLINK]	= 67,	[EADV]		= 68,	[ESRMNT]	= 69,
	[ECOMM]		= 70,	[EPROTO]	= 71,	[EMULTIHOP]	= 74,
	[EDOTDOT]	= 22,	[EBADMSG]	= 77,	[EOVERFLOW]	= 79,
	[ENOTUNIQ]	= 80,	[EBADFD]	= 81,	[EREMCHG]	= 82,
	[ELIBACC]	= 83,	[ELIBBAD]	= 84,	[ELIBSCN]	= 85,
	[ELIBMAX]	= 86,	[ELIBEXEC]	= 87,	[EILSEQ]	= 88,
	[ERESTART]	= 91,	[ESTRPIPE]	= 92,	[EUSERS]	= 94,
	[ENOTSOCK]	= 95,	[EDESTADDRREQ]	= 96,	[EMSGSIZE]	= 97,
	[EPROTOTYPE]	= 98,	[ENOPROTOOPT]	= 99,	[EPROTONOSUPPORT] = 120,
	[ESOCKTNOSUPPORT] = 121, [EOPNOTSUPP]	= 122,	[EPFNOSUPPORT]	= 123,
	[EAFNOSUPPORT]	= 124,	[EADDRINUSE]	= 125,	[EADDRNOTAVAIL]	= 126,
	[ENETDOWN]	= 127,	[ENETUNREACH]	= 128,	[ENETRESET]	= 129,
	[ECONNABORTED]	= 130,	[ECONNRESET]	= 131,	[ENOBUFS]	= 132,
	[EISCONN]	= 133,	[ENOTCONN]	= 134,	[ESHUTDOWN]	= 143,
	[ETOOMANYREFS]	= 144,	[ETIMEDOUT]	= 145,	[ECONNREFUSED]	= 146,
	[EHOSTDOWN]	= 147,	[EHOSTUNREACH]	= 148,	[EALREADY]	= 149,
	[EINPROGRESS]	= 150,	[ESTALE]	= 151,	[EUCLEAN]	= 135,
	[ENOTNAM]	= 137,	[ENAVAIL]	= 138,	[EISNAM]	= 139,
	[EREMOTEIO]	= 140,	[EDQUOT]	= 1133,	[ENOMEDIUM]	= 19,
	[EMEDIUMTYPE]	= 19,	[ECANCELED]	= 158,
	/* ENOKEY..EKEYREJECTED, EOWNERDEAD, ENOTRECOVERABLE: no IRIX value, EINVAL */
};
static int e_irix(int h) { return h > 0 && h < (int)(sizeof e_map / sizeof *e_map) && e_map[h] ? e_map[h] : h > 34 ? 22 : h; }
static int e_host(int i)
{
    int h;
    if (i <= 34) return i;
    for (h = 35; h < (int)(sizeof e_map / sizeof *e_map); h++) if (e_map[h] == i) return h;
    return i;
}
/* After a host call: hand an error on, once.  The program may have set its errno to 0 and look at it after a success. */
#define SETERR() do { if (errno) { irix_errno = e_irix(errno); errno = 0; } } while (0)
void irix_seterr(void) { SETERR(); }
int *__oserror(void) { return &irix_errno; }        /* threaded code asks for its address */
int setoserror(int e) { irix_errno = e; errno = 0; return e; }
int oserror(void) { return errno; }

/* ---- ctype: __libc_attr._ctype_tbl->_class[c + 1], then the lower and upper tables ---------------------------------- */
struct ictype {
    unsigned int _class[257];
    short _lower[257];
    short _upper[257];
    char _cswidth[7];
    char _fill[1];
};
static struct ictype ictype_tbl;
struct { struct ictype *_ctype_tbl; unsigned char _eucwidth[3], _scrwidth[3], _mb_cur_max; int _is_euc; void *_isset2, *_isset3, *_iscodeset;
         unsigned char _coll_as_cmp; void *_fill[15]; } __libc_attr;
int __us_rsthread_stdio;

__attribute__((constructor(101))) static void irixlibc_init(void)
{
    int c;
    for (c = 0; c < 256; c++) {
        unsigned f = 0;
        if (c >= 'A' && c <= 'Z') f = 0x1 | 0x4000 | 0x8000 | 0x40000000;
        else if (c >= 'a' && c <= 'z') f = 0x2 | 0x4000 | 0x8000 | 0x40000000;
        else if (c >= '0' && c <= '9') f = 0x4 | 0x8000 | 0x40000000;
        else if (c == ' ') f = 0x8 | 0x80000000u | 0x8000;
        else if (c == '\t') f = 0x8 | 0x80000000u | 0x20;
        else if (c == '\n' || c == '\v' || c == '\f' || c == '\r') f = 0x8 | 0x20;
        else if (c < 32 || c == 127) f = 0x20;
        else if (c < 127) f = 0x10 | 0x8000 | 0x40000000;
        if ((c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f') || (c >= '0' && c <= '9')) f |= 0x80;
        ictype_tbl._class[c + 1] = f;
        ictype_tbl._lower[c + 1] = (short)((c >= 'A' && c <= 'Z') ? c + 32 : c);
        ictype_tbl._upper[c + 1] = (short)((c >= 'a' && c <= 'z') ? c - 32 : c);
    }
    ictype_tbl._lower[0] = ictype_tbl._upper[0] = -1;
    ictype_tbl._cswidth[0] = 1;
    __libc_attr._ctype_tbl = &ictype_tbl;
    __libc_attr._mb_cur_max = 1;
}

void __assert(const char *expr, const char *file, int line)
{
    fprintf(stderr, "Assertion failed: %s, file %s, line %d\n", expr, file, line);
    abort();
}

/* ---- stdio: the N64 FILE ---------------------------------------------------------------------------------------------- */
#if ILP32                                       /* N32: 16 bytes */
struct ifile { int _cnt; unsigned char *_ptr; unsigned char *_base; unsigned char _flag; unsigned char _o_file; unsigned short _file; };
#else                                           /* N64: 32 bytes */
struct ifile { long _cnt; unsigned char *_ptr; unsigned char *_base; unsigned char _reserved[2]; unsigned short _flag; unsigned int _file; };
#endif
#define I_READ 0001
#define I_WRT 0002
#define I_EOF 0020
#define I_ERR 0040
struct ifile __iob[100] = { { 0, 0, 0, { 0, 0 }, I_READ, 0 }, { 0, 0, 0, { 0, 0 }, I_WRT, 1 }, { 0, 0, 0, { 0, 0 }, I_WRT | 0004, 2 } };
struct ifile_x { struct ifile f; FILE *host; };      /* allocated by fopen: the host stream follows the IRIX fields */

static FILE *host_of(struct ifile *f)
{
    if (f >= __iob && f < __iob + 3)
        return f == &__iob[0] ? stdin : f == &__iob[1] ? stdout : stderr;
    return ((struct ifile_x *)f)->host;
}

static void sync_flags(struct ifile *f, FILE *h)
{
    f->_cnt = 0;
    f->_flag &= ~(I_EOF | I_ERR);
    if (feof(h)) f->_flag |= I_EOF;
    if (ferror(h)) f->_flag |= I_ERR;
}

static struct ifile *wrap(FILE *h, const char *mode)
{
    struct ifile_x *x;
    if (!h) { SETERR(); return 0; }
    x = calloc(1, sizeof *x);
    x->host = h;
    x->f._file = (unsigned)fileno(h);
    x->f._flag = (mode[0] == 'r' ? I_READ : I_WRT);
    return &x->f;
}

struct ifile *irix_fopen(const char *path, const char *mode) { return wrap(fopen(path, mode), mode); }
struct ifile *irix_fdopen(int fd, const char *mode) { return wrap(fdopen(fd, mode), mode); }
struct ifile *irix_popen(const char *cmd, const char *mode) { return wrap(popen(cmd, mode), mode); }

int irix_fclose(struct ifile *f)
{
    int r;
    if (!f) return -1;
    if (f >= __iob && f < __iob + 3) return fflush(host_of(f));
    r = fclose(host_of(f));
    SETERR();
    free(f);
    return r;
}
int irix_pclose(struct ifile *f) { int r = pclose(host_of(f)); SETERR(); free(f); return r; }

int __filbuf(struct ifile *f) { FILE *h = host_of(f); int c = fgetc(h); sync_flags(f, h); return c; }
int __semgetc(struct ifile *f) { return __filbuf(f); }
int __flsbuf(int c, struct ifile *f) { FILE *h = host_of(f); int r = fputc(c & 0xff, h); sync_flags(f, h); return r == EOF ? EOF : (c & 0xff); }
int __semputc(int c, struct ifile *f) { return __flsbuf(c, f); }

int irix_fgetc(struct ifile *f) { return __filbuf(f); }
int irix_getc(struct ifile *f) { return __filbuf(f); }
int irix_fputc(int c, struct ifile *f) { return __flsbuf(c, f); }
int irix_putc(int c, struct ifile *f) { return __flsbuf(c, f); }
int irix_ungetc(int c, struct ifile *f) { FILE *h = host_of(f); int r = ungetc(c, h); sync_flags(f, h); return r; }
char *irix_fgets(char *b, int n, struct ifile *f) { FILE *h = host_of(f); char *r = fgets(b, n, h); sync_flags(f, h); if (r) lm_raw(b, (long)strlen(b) + 1); return r; }
int irix_fputs(const char *s, struct ifile *f) { FILE *h = host_of(f); int r = fputs(s, h); sync_flags(f, h); return r; }
int irix_fflush(struct ifile *f) { FILE *h; int r; if (!f) return fflush(0); h = host_of(f); r = fflush(h); sync_flags(f, h); return r; }
size_t irix_fread(void *b, size_t sz, size_t n, struct ifile *f) { FILE *h = host_of(f); size_t r = fread(b, sz, n, h); sync_flags(f, h); lm_raw(b, (long)(r * sz)); return r; }
size_t irix_fwrite(const void *b, size_t sz, size_t n, struct ifile *f) { FILE *h = host_of(f); void *c; size_t r = fwrite(lm_wire(b, sz * n, &c), sz, n, h); free(c); sync_flags(f, h); return r; }
int irix_fseek(struct ifile *f, long off, int wh) { FILE *h = host_of(f); int r = fseek(h, off, wh); sync_flags(f, h); return r; }
long irix_ftell(struct ifile *f) { return ftell(host_of(f)); }
void irix_rewind(struct ifile *f) { FILE *h = host_of(f); rewind(h); sync_flags(f, h); }
int irix_feof(struct ifile *f) { return feof(host_of(f)); }
int irix_ferror(struct ifile *f) { return ferror(host_of(f)); }
int irix_fileno(struct ifile *f) { return fileno(host_of(f)); }
int irix_fprintf(struct ifile *f, const char *fmt, ...)
{
    FILE *h = host_of(f);
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vfprintf(h, fmt, ap);
    va_end(ap);
    sync_flags(f, h);
    return r;
}
/* An IRIX va_list is the address of the next argument, eight bytes apart in N32 and N64 alike.  The host's holds words
 * of the host's sizes: the format says which.  `scan` 1: every conversion takes a pointer; 2: the arguments are a plain
 * array of whole registers, not lifted memory. */
#define VA_BYTES 1024
static void va_build(va_list *out, char *buf)
{
#if ILP32
    *(char **)out = buf;
#else
    struct { unsigned gp, fp; void *over, *save; } *v = (void *)out;     /* everything from the overflow area */
    v->gp = 48; v->fp = 176; v->over = buf; v->save = 0;
#endif
}
static void va_conv(va_list *out, char *buf, const char *fmt, uintptr_t ap, int scan)
{
    char *o = buf;
    lift_tag t;
    const char *f = fmt;
#define SLOT() (ap = (ap + 7) & ~(uintptr_t)7, ap += 8, scan & 2 ? *(uint64_t *)(ap - 8) : LD8(ap - 8, &t))
#define WORD() do { uint64_t v_ = SLOT(); if (o < buf + VA_BYTES - 16) { if (ILP32) { *(uint32_t *)o = (uint32_t)v_; o += 4; } else { *(uint64_t *)o = v_; o += 8; } } } while (0)
    while (f && *f) {
        int wide = 0, big = 0, skip = 0;
        if (*f++ != '%') continue;
        for (; *f && !strchr("diouxXcCsSpneEfFgGaA%[", *f); f++) {
            if (*f == '*') { if (scan & 1) skip = 1; else WORD(); }
            else if (*f == 'l') wide++;
            else if (*f == 'L') big = 1;
            else if (*f == 'j') wide = 2;
        }
        if (!*f) break;
        if (*f == '%') { f++; continue; }
        if (scan & 1) {
            int set = *f == '[';
            if (!skip) WORD();
            f++;
            if (set) { if (*f == '^') f++; if (*f == ']') f++; while (*f && *f != ']') f++; if (*f) f++; }
            continue;
        }
        if (strchr("eEfFgGaA", *f) && big) {                /* long double: a pair of doubles on a 16-byte boundary */
            double hi, lo;
            uint64_t v;
            ap = (ap + 15) & ~(uintptr_t)15;
            v = SLOT(); memcpy(&hi, &v, 8);
            v = SLOT(); memcpy(&lo, &v, 8);
            if (o < buf + VA_BYTES - 32) {
                if (!ILP32) o = (char *)(((uintptr_t)o + 15) & ~(uintptr_t)15);
                *(long double *)o = (long double)hi + lo;
                o += sizeof(long double);
            }
        } else if (strchr("eEfFgGaA", *f) || (ILP32 && wide >= 2 && strchr("diouxX", *f))) {
            uint64_t v = SLOT();
            if (o < buf + VA_BYTES - 16) { memcpy(o, &v, 8); o += 8; }
        } else
            WORD();
        f++;
    }
#undef WORD
#undef SLOT
    va_build(out, buf);
}
#define VA(fmt, scan) char vab_[VA_BYTES] __attribute__((aligned(16))); va_list ap; va_conv(&ap, vab_, fmt, iap, scan)
int irix_vfprintf(struct ifile *f, const char *fmt, uintptr_t iap) { VA(fmt, 0); FILE *h = host_of(f); int r = vfprintf(h, fmt, ap); sync_flags(f, h); return r; }
int irix_vprintf(const char *fmt, uintptr_t iap) { VA(fmt, 0); return vprintf(fmt, ap); }
int irix_vsprintf(char *s, const char *fmt, uintptr_t iap) { VA(fmt, 0); int n = vsprintf(s, fmt, ap); lm_raw(s, (long)n + 1); return n; }
int irix_vsnprintf(char *s, size_t n, const char *fmt, uintptr_t iap) { VA(fmt, 0); int w = vsnprintf(s, n, fmt, ap); if (n) lm_raw(s, w < 0 ? 1 : (size_t)w < n ? (long)w + 1 : (long)n); return w; }
void irix_vsyslog(int pri, const char *fmt, uintptr_t iap)
{
    extern void vsyslog(int, const char *, va_list);
    VA(fmt, 0);
    vsyslog(pri, fmt, ap);
}
/* printf and its relations called from lifted code: `r` is the whole register, or stack slot, of every argument behind the
 * format.  A double or a long long is one of those, and two words of an i386 call. */
int lift_printf(const char *fmt, const uint64_t *r) { uintptr_t iap = (uintptr_t)r; VA(fmt, 2); return vprintf(fmt, ap); }
int lift_fprintf(struct ifile *f, const char *fmt, const uint64_t *r) { uintptr_t iap = (uintptr_t)r; VA(fmt, 2); FILE *h = host_of(f); int n = vfprintf(h, fmt, ap); sync_flags(f, h); return n; }
int lift_sprintf(char *s, const char *fmt, const uint64_t *r) { uintptr_t iap = (uintptr_t)r; VA(fmt, 2); int n = vsprintf(s, fmt, ap); lm_raw(s, (long)n + 1); return n; }
int lift_snprintf(char *s, size_t n, const char *fmt, const uint64_t *r) { uintptr_t iap = (uintptr_t)r; VA(fmt, 2); int w = vsnprintf(s, n, fmt, ap); if (n) lm_raw(s, w < 0 ? 1 : (size_t)w < n ? (long)w + 1 : (long)n); return w; }
#include "irixlibc_marks.inc"
int irix_fscanf(struct ifile *f, const char *fmt, ...)
{
    FILE *h = host_of(f);
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = scan_marks(scan_file, h, fmt, ap);
    va_end(ap);
    sync_flags(f, h);
    return r;
}
void irix_perror(const char *s) { SETERR(); errno = e_host(irix_errno); perror(s); errno = 0; }
char *irix_strerror(int e) { return strerror(e_host(e)); }

/* ---- calls after which the program looks at the errno variable ----------------------------------------------------------- */
long irix_read(int fd, void *b, size_t n) { long r = read(fd, b, n); SETERR(); lm_raw(b, r); return r; }
long irix_write(int fd, const void *b, size_t n) { void *c; long r = write(fd, lm_wire(b, n, &c), n); SETERR(); free(c); return r; }
#if ILP32
typedef uint32_t ioff_t;                    /* off_t arguments arrive as the low word, off64_t ones whole */
#else
typedef int64_t ioff_t;
#endif
long irix_pread(int fd, void *b, size_t n, ioff_t o) { long r = pread64(fd, b, n, o); SETERR(); lm_raw(b, r); return r; }
long irix_pwrite(int fd, const void *b, size_t n, ioff_t o) { void *c; long r = pwrite64(fd, lm_wire(b, n, &c), n, o); SETERR(); free(c); return r; }
long irix_pread64(int fd, void *b, size_t n, int64_t o) { long r = pread64(fd, b, n, o); SETERR(); lm_raw(b, r); return r; }
long irix_pwrite64(int fd, const void *b, size_t n, int64_t o) { void *c; long r = pwrite64(fd, lm_wire(b, n, &c), n, o); SETERR(); free(c); return r; }
#include <sys/uio.h>
long irix_readv(int fd, const struct iovec *v, int n)
{
    long all = 0, r;
    int k;
    lift_tag t;
    for (k = 0; k < n; k++) {
        size_t len = LDP(&v[k].iov_len, &t);
        r = irix_read(fd, (void *)(uintptr_t)LDP(&v[k].iov_base, &t), len);
        if (r < 0) return all ? all : r;
        all += r;
        if ((size_t)r < len) break;
    }
    return all;
}
long irix_writev(int fd, const struct iovec *v, int n)                /* one write: it may be a message */
{
    size_t all = 0, o = 0;
    int k;
    lift_tag t;
    char *b;
    long r;
    for (k = 0; k < n; k++) all += LDP(&v[k].iov_len, &t);
    if (!(b = malloc(all + 1))) return -1;
    for (k = 0; k < n; k++) {
        void *c;
        size_t len = LDP(&v[k].iov_len, &t);
        memcpy(b + o, lm_wire((void *)(uintptr_t)LDP(&v[k].iov_base, &t), len, &c), len);
        free(c);
        o += len;
    }
    r = write(fd, b, all);
    SETERR();
    free(b);
    return r;
}

/* ---- mapped files: the bytes of the file.  In N32 below 2 GB, like all addresses of an IRIX process (see n32_rebase.py) */
static struct { char *p; size_t n; } shared_map[64];                  /* writable shared mappings: put back as bytes */
void *irix_mmap64(void *a, size_t n, int prot, int fl, int fd, int64_t off)
{
    static uintptr_t next = 0x68000000;
    int h = fl & 0x13, k;                                             /* SHARED, PRIVATE and FIXED agree; the rest is advice */
    size_t room = (n + 0xfff) & ~(size_t)0xfff;
    struct stat st, dev;
    int file = fd >= 0 && !fstat(fd, &st) && !(S_ISCHR(st.st_mode) && st.st_rdev == makedev(1, 5));      /* /dev/zero */
    char *p;
    if (fd < 0) h |= MAP_ANONYMOUS;
    if (ILP32 && !a && room < 0x10000000) {
        if (next + room > 0x7e000000) next = 0x68000000;
        a = (void *)next;
    }
    if (fl & 0x40 && prot & 2 && fd >= 0) {                      /* MAP_AUTOGROW: a store behind the end makes the file longer.  Here it is long enough at once */
        struct stat64 st;
        if (!fstat64(fd, &st) && S_ISREG(st.st_mode) && st.st_size < off + (int64_t)n) (void)!ftruncate64(fd, off + (int64_t)n);
    }
    p = mmap64(a, n, prot & 7, h, fd, off);
    SETERR();
    if (p == MAP_FAILED) return p;
    if (ILP32 && (uintptr_t)p == next) next += room + 0x1000;
    sh_clear(p, room);
    if (file) memset(&SH(p), ST_BYTES, room / 8);
    if (file && S_ISCHR(st.st_mode) && !stat("/dev/mmem", &dev) && dev.st_rdev == st.st_rdev) memset(&SH(p), ST_Q, room / 8);   /* 64-bit registers of this machine */
    if (file && (fl & 1) && (prot & 2))
        for (k = 0; k < 64; k++) if (!shared_map[k].p) { shared_map[k].p = p; shared_map[k].n = n; break; }
    return p;
}
void *irix_mmap(void *a, size_t n, int prot, int fl, int fd, ioff_t off) { return irix_mmap64(a, n, prot, fl, fd, off); }
int irix_msync(void *a, size_t n, int f)                              /* MS_ASYNC 1, INVALIDATE 2 agree; MS_SYNC is 0 or 4 */
{
    int k, r;
    for (k = 0; k < 64; k++) if (shared_map[k].p) lm_tobytes(shared_map[k].p, shared_map[k].n);
    r = msync(a, n, f & 1 ? MS_ASYNC : MS_SYNC);
    SETERR();
    return r;
}
int irix_munmap(void *a, size_t n)
{
    int k, r;
    for (k = 0; k < 64; k++)
        if (shared_map[k].p && (char *)a <= shared_map[k].p && shared_map[k].p < (char *)a + n) { lm_tobytes(shared_map[k].p, shared_map[k].n); shared_map[k].p = 0; }
    r = munmap(a, n);
    SETERR();
    if (!r) sh_clear(a, n);
    return r;
}
int irix_close(int fd) { int r = close(fd); SETERR(); return r; }
int irix_access(const char *p, int m)      /* IRIX adds EFF_ONLY_OK 010, by the effective ids, and EX_OK 020, a file that can be run */
{
    struct stat st;
    int r = faccessat(AT_FDCWD, p, (m & 7) | (m & 020 ? X_OK : 0), m & 010 ? AT_EACCESS : 0);
    if (!r && m & 020 && !stat(p, &st) && !S_ISREG(st.st_mode)) { errno = EACCES; r = -1; }
    SETERR();
    return r;
}
int irix_unlink(const char *p) { int r = unlink(p); SETERR(); return r; }

/* ---- struct timeval (N64): 32 bits of padding, the 32-bit tv_sec, then the 64-bit tv_usec.  Sixteen bytes like the
 *      host's, but the seconds are an int in the second half of the first cell. ------------------------------------------- */
#if ILP32
struct itimeval { long tv_sec; long tv_usec; };     /* N32: two longs, as on the host */
#else
struct itimeval { int pad; int tv_sec; long tv_usec; };
#endif
static void put_timeval(struct itimeval *o, const struct timeval *h)
{
#if ILP32
    STP(&o->tv_sec, h->tv_sec);
    STP(&o->tv_usec, h->tv_usec);
#else
    o->pad = 0;
    o->tv_sec = (int)h->tv_sec;
    o->tv_usec = h->tv_usec;
    SH(o) = 0x05;                                   /* two 32-bit values */
    SH(&o->tv_usec) = 0x0f;                         /* one 64-bit value */
#endif
}
static void fdset_native(fd_set *s, int n)
{
    static const uint16_t word[] = {0, 4, 0xffff};
    if (s && n > 0) lm_conv((uintptr_t)s, word, 4, (unsigned)(n + 31) / 32);
}
/* Is there something for this descriptor that was read already?  The host's OpenGL reads the connection to the X server to hear when a
 * picture was shown, and leaves the events it meets in Xlib's queue; IRIS GL asks only the descriptor.  Set by libGL.so. */
int (*irix_fd_waiting)(int fd);
int irix_select(int n, fd_set *r, fd_set *w, fd_set *e, struct itimeval *t)
{
    struct timeval h;
    int x;
    lift_tag tg;
    if (t) {                                        /* read the way lifted code would: it may have written wider units */
        h.tv_sec = (int)LD4((uintptr_t)&t->tv_sec, &tg);
        h.tv_usec = (long)LDP(&t->tv_usec, &tg);
    }
    /* the descriptor sets are arrays of 32-bit words; lifted code may have set a bit with a byte store */
    fdset_native(r, n); fdset_native(w, n); fdset_native(e, n);
    if (irix_fd_waiting && r) {
        fd_set here;
        int fd, k = 0;
        FD_ZERO(&here);
        for (fd = 0; fd < n && fd < FD_SETSIZE; fd++)
            if (FD_ISSET(fd, r) && irix_fd_waiting(fd)) { FD_SET(fd, &here); k++; }
        if (k) {                                    /* no waiting then, only a look at the others */
            h.tv_sec = h.tv_usec = 0;
            x = select(n, r, w, e, &h);
            if (x < 0) x = 0;
            for (fd = 0; fd < n && fd < FD_SETSIZE; fd++)
                if (FD_ISSET(fd, &here) && !FD_ISSET(fd, r)) { FD_SET(fd, r); x++; }
            return x;
        }
    }
    x = select(n, r, w, e, t ? &h : 0);
    SETERR();
    return x;
}
int irix_gettimeofday(struct itimeval *t, void *tz)
{
    struct timeval h;
    int x = gettimeofday(&h, 0);
    (void)tz;
    if (t) put_timeval(t, &h);
    return x;
}

/* ---- struct stat (N64): dev 0, ino 32, mode 40, nlink 44, uid 48, gid 52, rdev 56, size 80, atim 96, mtim 112, ctim 128,
 *      blksize 144, blocks 152, fstype 160; 240 bytes ------------------------------------------------------------------------ */
#if ILP32
/* struct stat (N32): dev 0, ino 16 (64 bits), mode 24, nlink 28, uid 32, gid 36, rdev 40, size 56 (64 bits),
 * atim 68, mtim 76, ctim 84, blksize 92, blocks 96 (64 bits), fstype 104; 152 bytes */
static int fill_stat(unsigned char *o, const struct stat *st)
{
    static const uint16_t f[] = {0,4, 16,8, 24,4, 28,4, 32,4, 36,4, 40,4, 56,8, 68,4, 72,4, 76,4, 80,4, 84,4, 88,4, 92,4, 96,8, 0xffff};
    memset(o, 0, 152);
    sh_clear(o, 152);
    *(uint32_t *)(o + 0) = (uint32_t)st->st_dev;
    *(uint64_t *)(o + 16) = st->st_ino;
    *(uint32_t *)(o + 24) = st->st_mode;
    *(uint32_t *)(o + 28) = st->st_nlink;
    *(uint32_t *)(o + 32) = st->st_uid;
    *(uint32_t *)(o + 36) = st->st_gid;
    *(uint32_t *)(o + 40) = (uint32_t)st->st_rdev;
    *(uint64_t *)(o + 56) = (uint64_t)st->st_size;
    *(uint32_t *)(o + 68) = (uint32_t)st->st_atim.tv_sec; *(uint32_t *)(o + 72) = (uint32_t)st->st_atim.tv_nsec;
    *(uint32_t *)(o + 76) = (uint32_t)st->st_mtim.tv_sec; *(uint32_t *)(o + 80) = (uint32_t)st->st_mtim.tv_nsec;
    *(uint32_t *)(o + 84) = (uint32_t)st->st_ctim.tv_sec; *(uint32_t *)(o + 88) = (uint32_t)st->st_ctim.tv_nsec;
    *(uint32_t *)(o + 92) = (uint32_t)st->st_blksize;
    *(uint64_t *)(o + 96) = (uint64_t)st->st_blocks;
    memcpy(o + 104, "xfs", 4);
    lm_mark((uintptr_t)o, f, 0, 1);               /* 64-bit fields are read in halves too */
    return 0;
}
#else
static int fill_stat(unsigned char *b, const struct stat *st)
{
    memset(b, 0, 240);
    *(uint32_t *)(b + 0) = (uint32_t)st->st_dev;
    *(uint64_t *)(b + 32) = st->st_ino;
    *(uint32_t *)(b + 40) = st->st_mode;            /* the S_IF bits have the same values */
    *(uint32_t *)(b + 44) = (uint32_t)st->st_nlink;
    *(int32_t *)(b + 48) = (int32_t)st->st_uid;
    *(int32_t *)(b + 52) = (int32_t)st->st_gid;
    *(uint32_t *)(b + 56) = (uint32_t)st->st_rdev;
    *(int64_t *)(b + 80) = st->st_size;
    *(int64_t *)(b + 96) = st->st_atim.tv_sec;   *(int64_t *)(b + 104) = st->st_atim.tv_nsec;
    *(int64_t *)(b + 112) = st->st_mtim.tv_sec;  *(int64_t *)(b + 120) = st->st_mtim.tv_nsec;
    *(int64_t *)(b + 128) = st->st_ctim.tv_sec;  *(int64_t *)(b + 136) = st->st_ctim.tv_nsec;
    *(int64_t *)(b + 144) = st->st_blksize;
    *(int64_t *)(b + 152) = st->st_blocks;
    strcpy((char *)b + 160, "xfs");
    return 0;
}
#endif
int irix_stat(const char *p, unsigned char *buf) { struct stat st; int r = stat(p, &st); SETERR(); return r ? r : fill_stat(buf, &st); }
int irix_lstat(const char *p, unsigned char *buf) { struct stat st; int r = lstat(p, &st); SETERR(); return r ? r : fill_stat(buf, &st); }
int irix_fstat(int fd, unsigned char *buf) { struct stat st; int r = fstat(fd, &st); SETERR(); return r ? r : fill_stat(buf, &st); }

/* ---- struct passwd: IRIX has pw_age and pw_comment between pw_gid and pw_gecos.  The functions with a buffer of their own return
 *      a struct xpasswd, which goes on after pw_shell: where the entry comes from (0: this machine) and its NIS fields (none). ---- */
struct ipasswd { char *pw_name, *pw_passwd; int pw_uid, pw_gid; char *pw_age, *pw_comment, *pw_gecos, *pw_dir, *pw_shell; };
struct ixpasswd { struct ipasswd p; int pw_origin; char *pw_yp_passwd, *pw_yp_gecos, *pw_yp_dir, *pw_yp_shell, *pw_yp_netgroup; };
static struct ipasswd *conv_pw(struct ipasswd *o, const struct passwd *p)
{
    static char empty[1];
    if (!p) return 0;
    o->pw_name = p->pw_name; o->pw_passwd = p->pw_passwd; o->pw_uid = (int)p->pw_uid; o->pw_gid = (int)p->pw_gid;
    o->pw_age = empty; o->pw_comment = empty; o->pw_gecos = p->pw_gecos; o->pw_dir = p->pw_dir; o->pw_shell = p->pw_shell;
    return o;
}
/* with root's rights the password of the entry is the one in the shadow file (superimpose_shadow in IRIX's getpwent.c), unless the
 * program has set the switch */
int _getpwent_no_shadow, _getpwent_no_yp, _pw_stayopen;     /* the other two have nothing to switch here */
static struct ipasswd *with_shadow(struct ipasswd *o)
{
    struct spwd *s;
    if (o && !_getpwent_no_shadow && geteuid() == 0 && (s = getspnam(o->pw_name)) && s->sp_pwdp) o->pw_passwd = s->sp_pwdp;
    return o;
}
struct ipasswd *irix_getpwnam(const char *n) { static __thread struct ixpasswd o; return with_shadow(conv_pw(&o.p, getpwnam(n))); }
struct ipasswd *irix_getpwuid(int u) { static __thread struct ixpasswd o; return with_shadow(conv_pw(&o.p, getpwuid((uid_t)u))); }
struct ipasswd *irix_getpwent(void) { static __thread struct ixpasswd o; return with_shadow(conv_pw(&o.p, getpwent())); }
/* reading and writing files in the format of /etc/passwd, /etc/shadow and /etc/group: the stream is an IRIX one */
struct ipasswd *irix_fgetpwent(struct ifile *f)
{
    static __thread struct ixpasswd o;
    FILE *h = host_of(f);
    struct ipasswd *r = conv_pw(&o.p, fgetpwent(h));
    sync_flags(f, h);
    return r;
}
int irix_putpwent(const struct ipasswd *p, struct ifile *f)           /* as SGI's: the age goes behind the password */
{
#define S_(x) ((x) ? (x) : "")
    FILE *h;
    if (!p || !p->pw_name) return -1;
    h = host_of(f);
    fprintf(h, "%s:%s", p->pw_name, S_(p->pw_passwd));
    if (p->pw_age && *p->pw_age) fprintf(h, ",%s", p->pw_age);
    if (p->pw_uid == -2) fprintf(h, ":-2"); else fprintf(h, ":%u", (unsigned)p->pw_uid);
    if (p->pw_gid == -2) fprintf(h, ":-2"); else fprintf(h, ":%u", (unsigned)p->pw_gid);
    fprintf(h, ":%s:%s:%s\n", S_(p->pw_gecos), S_(p->pw_dir), S_(p->pw_shell));
    fflush(h);
    SETERR();
    sync_flags(f, h);
    return ferror(h);
#undef S_
}
struct spwd *irix_fgetspent(struct ifile *f) { FILE *h = host_of(f); struct spwd *r = fgetspent(h); sync_flags(f, h); return r; }
int irix_putspent(const struct spwd *p, struct ifile *f) { FILE *h = host_of(f); int r = putspent(p, h); fflush(h); SETERR(); sync_flags(f, h); return r; }
struct group *irix_fgetgrent(struct ifile *f) { FILE *h = host_of(f); struct group *r = fgetgrent(h); sync_flags(f, h); return r; }
void irix_setpwent(void) { setpwent(); }
void irix_endpwent(void) { endpwent(); }
int irix_getpwnam_r(const char *n, struct ipasswd *o, char *buf, size_t len, struct ipasswd **res)
{
    struct passwd p, *r = 0;
    int e = getpwnam_r(n, &p, buf, len, &r);
    *res = e ? 0 : conv_pw(o, r);
    return e;
}
int irix_getpwuid_r(int u, struct ipasswd *o, char *buf, size_t len, struct ipasswd **res)
{
    struct passwd p, *r = 0;
    int e = getpwuid_r((uid_t)u, &p, buf, len, &r);
    *res = e ? 0 : conv_pw(o, r);
    return e;
}

/* ---- BSD directory reading: ino 8, off 8, reclen 2, name at 18 --------------------------------------------------------------- */
/* struct direct of <sys/dir.h> (BSD): inode, record length, name length, name */
struct irix_direct { uint64_t d_ino; unsigned short d_reclen, d_namlen; char d_name[256]; };
void *BSDopendir(const char *p) { return opendir(p); }
int BSDclosedir(void *d) { return closedir(d); }
struct irix_direct *BSDreaddir(void *d)
{
    static __thread struct irix_direct e;
    struct dirent *h = readdir(d);
    if (!h) return 0;
    e.d_ino = h->d_ino;
    strncpy(e.d_name, h->d_name, sizeof e.d_name - 1);
    e.d_name[sizeof e.d_name - 1] = 0;
    e.d_namlen = (unsigned short)strlen(e.d_name);
    e.d_reclen = (unsigned short)((12 + e.d_namlen + 1 + 7) & ~7);
    return &e;
}

/* ---- SGI Xlib: FAST_QUARKS.  IRIX headers define XmNfoo / XtNfoo as (char *)~index into the name table of libX11 when
 *      FAST_QUARKS is set; the Xrm string functions accept such names.  Bit 63 marks one in the 64-bit ABI. ------------------- */
#include "../../patches/Xt/nm_fq_table.inc"
#define FQ_COUNT (sizeof irix_fast_quark_names / sizeof irix_fast_quark_names[0])

static const char *fq(const char *s)
{
    uintptr_t v = (uintptr_t)s;                 /* the top bit marks one: bit 63 in N64, bit 31 in N32 */
    if ((intptr_t)v < 0 && ~v < FQ_COUNT)
        return irix_fast_quark_names[~v];
    return s;
}
const char *_XQstring(const char *s) { return fq(s); }
int _XQstrcmp(const char *a, const char *b) { return a == b ? 0 : strcmp(fq(a), fq(b)); }

#define NEXT(ret, name, params, args) \
    { static ret (*next) params; if (!next) next = (ret (*) params)dlsym(RTLD_NEXT, #name); return next args; }
XrmQuark XrmStringToQuark(const char *s) NEXT(XrmQuark, XrmStringToQuark, (const char *), (fq(s)))
XrmQuark XrmPermStringToQuark(const char *s) NEXT(XrmQuark, XrmPermStringToQuark, (const char *), (fq(s)))
void XrmStringToQuarkList(const char *s, XrmQuarkList q) NEXT(void, XrmStringToQuarkList, (const char *, XrmQuarkList), (fq(s), q))
void XrmStringToBindingQuarkList(const char *s, XrmBindingList b, XrmQuarkList q)
    NEXT(void, XrmStringToBindingQuarkList, (const char *, XrmBindingList, XrmQuarkList), (fq(s), b, q))
XrmQuark _XrmBufferToQuark(const char *buf, int len)
{
    char tmp[512], *p = len < (int)sizeof tmp ? tmp : malloc((size_t)len + 1);
    XrmQuark q;
    memcpy(p, buf, (size_t)len);
    p[len] = 0;
    q = XrmStringToQuark(p);
    if (p != tmp) free(p);
    return q;
}

#include "sgi_fast_atoms.inc"
Atom _XSGIFastInternAtom(Display *dpy, int fast_name, Bool only_if_exists)
{
    unsigned n = (unsigned)fast_name;
    if (n < 69u || n > 200u || n - 69u >= sizeof sgi_fast_atom_names / sizeof *sgi_fast_atom_names)
        return 0;
    return XInternAtom(dpy, sgi_fast_atom_names[n - 69u], only_if_exists);
}

unsigned int SgiGetNumLockModifiers(Display *dpy)
{
    unsigned int mask = 0;
    KeyCode nl = XKeysymToKeycode(dpy, XK_Num_Lock);
    XModifierKeymap *map = XGetModifierMapping(dpy);
    if (map && nl) {
        int mod, k;
        for (mod = 3; mod < 8; mod++)           /* Mod1..Mod5 */
            for (k = 0; k < map->max_keypermod; k++)
                if (map->modifiermap[mod * map->max_keypermod + k] == nl)
                    mask |= 1u << mod;
    }
    if (map) XFreeModifiermap(map);
    return mask;
}

/* ---- Property data.  Format 8 is a byte stream: what lifted code built from wider units goes out in the byte order
 *      the big-endian machine would have sent, and what comes back is marked as single bytes, so that a 16- or 32-bit
 *      value copied out of it reads the way that machine read it.  (Motif's drag and drop tables carry their own byte
 *      order mark and are built and parsed this way.)  Results are stored through the accessors: the cells the caller
 *      passes may hold other values of its own. ------------------------------------------------------------------- */
int irix_XChangeProperty(Display *dpy, Window w, Atom prop, Atom type, int format, int mode, const unsigned char *data, int n)
{
    char *tmp = 0;
    int r;
    if (format == 8 && data && n > 0)
        data = (const unsigned char *)lm_plain((const char *)data, (size_t)n, &tmp);
    r = XChangeProperty(dpy, w, prop, type, format, mode, data, n);
    free(tmp);
    return r;
}
int irix_XGetWindowProperty(Display *dpy, Window w, Atom prop, long off, long len, Bool del, Atom req, Atom *type, int *format,
                            unsigned long *nitems, unsigned long *after, unsigned char **data)
{
    Atom t = 0;
    int f = 0, r;
    unsigned long n = 0, a = 0;
    unsigned char *p = 0;
    r = XGetWindowProperty(dpy, w, prop, off, len, del, req, &t, &f, &n, &a, &p);
    if (r == Success && f == 8 && p && !((uintptr_t)p & 7))
        memset(&SH(p), ST_N | (ST_N << 2), malloc_usable_size(p) / 8);
    if (type) STP(type, t);
    if (format) ST4((uintptr_t)format, (uint32_t)f, 0);
    if (nitems) STP(nitems, n);
    if (after) STP(after, a);
    if (data) STP(data, (uintptr_t)p);
    return r;
}
int irix_XFree(void *p)
{
    if (p && !((uintptr_t)p & 7) && !sh_clean(p, 8)) sh_clear(p, malloc_usable_size(p));
    return XFree(p);
}

/* ---- Native functions that fill a caller's buffer with bytes ---------------------------------------------------- */
int irix_sprintf(char *b, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vsprintf(b, fmt, ap);
    va_end(ap);
    lm_raw(b, (long)r + 1);
    return r;
}
int irix_snprintf(char *b, size_t n, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vsnprintf(b, n, fmt, ap);
    va_end(ap);
    if (n) lm_raw(b, (long)strlen(b) + 1);
    return r;
}
char *irix_getcwd(char *b, size_t n) { char *r = getcwd(b, n); if (r && b) lm_raw(b, (long)strlen(b) + 1); return r; }
int irix_gethostname(char *b, size_t n) { int r = gethostname(b, n); if (!r) lm_raw(b, (long)strnlen(b, n) + 1); return r; }
size_t irix_wcstombs(char *b, const wchar_t *w, size_t n) { size_t r = wcstombs(b, w, n); if (b && r != (size_t)-1) lm_raw(b, (long)(r < n ? r + 1 : n)); return r; }
int irix_XLookupString(XKeyEvent *ev, char *b, int n, KeySym *ks, XComposeStatus *cs)
{
    KeySym k = 0;
    int r = XLookupString(ev, b, n, &k, cs);
    lm_raw(b, r);
    if (ks) STP(ks, k);
    return r;
}
int irix_XmbLookupString(XIC ic, XKeyPressedEvent *ev, char *b, int n, KeySym *ks, Status *st)
{
    KeySym k = 0;
    Status t = 0;
    int r = XmbLookupString(ic, ev, b, n, &k, &t);
    if (t == XLookupChars || t == XLookupBoth) lm_raw(b, r);
    if (ks) STP(ks, k);
    if (st) ST4((uintptr_t)st, (uint32_t)t, 0);
    return r;
}

/* ---- Events.  Xlib fills in the event; its fields get their widths recorded by event type, because lifted code
 *      reads parts of them (the low 16 bits of x and y by 16-bit loads). ------------------------------------------- */
#if ILP32
#include "xevent_fields32.inc"
#else
#include "xevent_fields.inc"
#endif
static void lm_event(XEvent *ev)
{
#if ILP32                                           /* the data union starts at 28: five longs or ten shorts */
    static const uint16_t l5[] = {28,4, 32,4, 36,4, 40,4, 44,4, 0xffff};
    static const uint16_t s10[] = {28,2, 30,2, 32,2, 34,2, 36,2, 38,2, 40,2, 42,2, 44,2, 46,2, 0xffff};
#else
    static const uint16_t l5[] = {56,8, 64,8, 72,8, 80,8, 88,8, 0xffff};
    static const uint16_t s10[] = {56,2, 58,2, 60,2, 62,2, 64,2, 66,2, 68,2, 70,2, 72,2, 74,2, 0xffff};
#endif
    int t = ev->type & 0x7f;
    if (getenv("LIFT_NOEV")) return;
    memset(&SH(ev), 0, sizeof *ev / 8);
    lm_mark((uintptr_t)ev, t < 36 ? ev_fields[t] : ev_fields[0], 0, 1);
    if (t == ClientMessage && ev->xclient.format != 8)
        lm_mark((uintptr_t)ev, ev->xclient.format == 32 ? l5 : s10, 0, 1);
}
int irix_XNextEvent(Display *d, XEvent *ev) { int r = XNextEvent(d, ev); lm_event(ev); return r; }
int irix_XPeekEvent(Display *d, XEvent *ev) { int r = XPeekEvent(d, ev); lm_event(ev); return r; }
int irix_XWindowEvent(Display *d, Window w, long m, XEvent *ev) { int r = XWindowEvent(d, w, m, ev); lm_event(ev); return r; }
int irix_XIfEvent(Display *d, XEvent *ev, Bool (*p)(Display *, XEvent *, XPointer), XPointer a) { int r = XIfEvent(d, ev, p, a); lm_event(ev); return r; }
Bool irix_XCheckIfEvent(Display *d, XEvent *ev, Bool (*p)(Display *, XEvent *, XPointer), XPointer a) { Bool r = XCheckIfEvent(d, ev, p, a); if (r) lm_event(ev); return r; }
Bool irix_XCheckMaskEvent(Display *d, long m, XEvent *ev) { Bool r = XCheckMaskEvent(d, m, ev); if (r) lm_event(ev); return r; }
Bool irix_XCheckWindowEvent(Display *d, Window w, long m, XEvent *ev) { Bool r = XCheckWindowEvent(d, w, m, ev); if (r) lm_event(ev); return r; }
Bool irix_XCheckTypedEvent(Display *d, int t, XEvent *ev) { Bool r = XCheckTypedEvent(d, t, ev); if (r) lm_event(ev); return r; }
Bool irix_XCheckTypedWindowEvent(Display *d, Window w, int t, XEvent *ev) { Bool r = XCheckTypedWindowEvent(d, w, t, ev); if (r) lm_event(ev); return r; }
int irix_XMaskEvent(Display *d, long m, XEvent *ev) { int r = XMaskEvent(d, m, ev); lm_event(ev); return r; }
int irix_XPeekIfEvent(Display *d, XEvent *ev, Bool (*p)(Display *, XEvent *, XPointer), XPointer a) { int r = XPeekIfEvent(d, ev, p, a); lm_event(ev); return r; }

/* ---- Class records that native code defines (a widget class compiled from source and linked with the lifted Xt).
 *      Lifted code reads parts of their fields (the low half of num_actions by a 16-bit load), so they need the
 *      field widths that the lifted libraries' own records have from their typed initial data.  A class record starts
 *      with the layout of its superclass's record: the widths are copied from there, and the resource tables get
 *      theirs.  The lifted XtInitializeWidgetClass calls this on entry (lift_n64.py --hook). ------------------------ */
static struct lift_class *lc_all;
static unsigned lc_n, lc_cap;
static void lc_add(const struct lift_class *c)
{
    if (lc_n == lc_cap) lc_all = realloc(lc_all, (lc_cap = lc_cap ? 2 * lc_cap : 512) * sizeof *lc_all);
    lc_all[lc_n++] = *c;
}
void lift_class_register(const struct lift_class *t, unsigned n) { while (n--) lc_add(t++); }
static const struct lift_class *lc_find(const char *rec)
{
    unsigned i;
    for (i = 0; i < lc_n; i++) if (lc_all[i].rec == rec) return &lc_all[i];
    return 0;
}
void lift_native_class(uint64_t wc)
{
    char *rec = (char *)(uintptr_t)wc, *super;
    const struct lift_class *sc;
    struct lift_class me;
    unsigned i, k;
    if (!rec || ((uintptr_t)rec & 7) || SH(rec) || lc_find(rec)) return;
    super = *(char **)rec;
    if (!super) return;
    if (!lc_find(super)) lift_native_class((uint64_t)(uintptr_t)super);
    if (!(sc = lc_find(super))) return;
    memcpy(&SH(rec), &SH(super), sc->size / 8);
    for (i = 0; i < sc->nfollow; i++) {
        const struct lift_follow *f = &sc->follow[i];
        char *tab = *(char **)(rec + f->ptr);
        unsigned n = f->count_size == 4 ? *(unsigned *)(rec + f->count) : *(unsigned short *)(rec + f->count);
        if (!tab || n >= 4096 || SH(tab)) continue;
        lm_mark((uintptr_t)tab, f->fields, f->elem_size, n);
    }
    me = *sc;
    me.rec = rec;
    lc_add(&me);
}

/* ---- Bitmap data is a byte stream: taken through the states like a format 8 property ---------------------------- */
Pixmap irix_XCreateBitmapFromData(Display *d, Drawable w, const char *data, unsigned wd, unsigned ht)
{
    char *tmp;
    Pixmap p = XCreateBitmapFromData(d, w, lm_plain(data, (size_t)((wd + 7) / 8) * ht, &tmp), wd, ht);
    free(tmp);
    return p;
}
Pixmap irix_XCreatePixmapFromBitmapData(Display *d, Drawable w, char *data, unsigned wd, unsigned ht, unsigned long fg, unsigned long bg, unsigned depth)
{
    char *tmp;
    Pixmap p = XCreatePixmapFromBitmapData(d, w, (char *)lm_plain(data, (size_t)((wd + 7) / 8) * ht, &tmp), wd, ht, fg, bg, depth);
    free(tmp);
    return p;
}

/* ---- What the C++ runtime (libC.so.2) takes from libc ------------------------------------------------------------ */
/* the SVR4 character table: [0] EOF, [1..256] class bits, [257] EOF, [258..513] the other case, then the code set
 * widths (irix/lib/libc/src/locale/_ctype.c) */
unsigned char __ctype[521];
static void __attribute__((constructor)) ctype_init(void)
{
    static const unsigned char widths[7] = {1, 0, 0, 1, 0, 0, 1};
    int c;
    for (c = 0; c < 256; c++) {
        int ascii = c < 128;
        __ctype[1 + c] = (unsigned char)(!ascii ? 0 : (isupper(c) ? 01 : 0) | (islower(c) ? 02 : 0) | (isdigit(c) ? 04 : 0) | (isspace(c) ? 010 : 0) |
                         (ispunct(c) ? 020 : 0) | (iscntrl(c) ? 040 : 0) | (c == ' ' ? 0100 : 0) | (isxdigit(c) ? 0200 : 0));
        __ctype[258 + c] = (unsigned char)(!ascii ? c : isupper(c) ? tolower(c) : islower(c) ? toupper(c) : c);
    }
    memcpy(__ctype + 514, widths, 7);
}
static unsigned long tas(unsigned long *p, unsigned long v)
{
    lift_tag t;
    unsigned long old = LDP(p, &t);
    STP(p, v);
    return old;
}
unsigned long (*__test_and_set)(unsigned long *, unsigned long) = tas;
/* the MP runtime and the rld interface: not provided; a program that gets here says so and stops (sproc: irixlibc_sproc.inc) */
#define NOT_HERE(name) long name(void) { fprintf(stderr, "libc.so.1: %s is not provided\n", #name); abort(); }
NOT_HERE(__mp_parallel_do) NOT_HERE(__mp_parallel_do_64) NOT_HERE(__mp_region) NOT_HERE(_mplib_get_thread_id)
void _dsm_crt_init(void) { }                 /* start-up hook of distributed shared memory: nothing to set up */
NOT_HERE(_rld_new_interface) NOT_HERE(_sigtramp)
void _exithandle(void) { }
void *__rld_obj_head;
/* the long double helpers: the lifter computes direct calls in place (lift_n64.py); these stand behind the GOT
 * slots only, for a call through a pointer, which nothing is known to make */
NOT_HERE(__q_add) NOT_HERE(__q_sub) NOT_HERE(__q_mul) NOT_HERE(__q_div) NOT_HERE(__q_eq) NOT_HERE(__q_ge)
NOT_HERE(__q_flotj) NOT_HERE(__dble_q) NOT_HERE(__q_ext) NOT_HERE(__q_extd) NOT_HERE(__ji_qint) NOT_HERE(__q_gt) NOT_HERE(__q_le) NOT_HERE(__q_lt) NOT_HERE(atold) NOT_HERE(__dcis) NOT_HERE(__rcis)

/* sgidladd: dlopen that adds the object's symbols to the global scope; sginap: sleep for a number of clock ticks */
/* dlopen as rld does it: the name as it is, then with the version behind it (libfile.so is libfile.so.1 on disk), and
 * then both among our own libraries, for a fixed path such as /usr/lib32/internal that holds no native file */
void *irix_dlopen(const char *name, int mode)
{
    void *h;
    int m = (mode & 2 ? RTLD_NOW : RTLD_LAZY) | (mode & 4 ? RTLD_GLOBAL : 0);      /* IRIX: LAZY 1, NOW 2, GLOBAL 4 */
    const char *base = name ? strrchr(name, '/') : 0;
    char b[1024];
    if (name && (h = strrchr(name, '/') ? strrchr(name, '/') + 1 : name) && !strcmp(h, "libGLcore.so")) name = "libGL.so";      /* the driver's part: here in one library */
    h = dlopen(name, m);
    if (h || !name) return h;
    snprintf(b, sizeof b, "%s.1", name);
    if ((h = dlopen(b, m)) || !base) return h;
    if ((h = dlopen(base + 1, m))) return h;
    snprintf(b, sizeof b, "%s.1", base + 1);
    return dlopen(b, m);
}
void *sgidladd(const char *path, int mode) { return irix_dlopen(path, mode | 4); }
long sginap(long ticks) { if (ticks > 0) usleep((useconds_t)ticks * 10000); else sched_yield(); return 0; }

/* what the start-up code of a program asks for: floating-point trap setup from the environment (none here), and
 * the rest of the BSD directory functions */
void __readenv_sigfpe(void) { }
void BSDseekdir(void *d, long pos) { seekdir(d, pos); }
long BSDtelldir(void *d) { return telldir(d); }

/* ---- Smaller pieces programs ask for ----------------------------------------------------------------------------- */
int _mplib_get_thread_type(void) { return 0; }                 /* not an MP library thread */
char *gettxt(const char *id, const char *dflt) { (void)id; return (char *)dflt; }   /* no message catalogues */
int _doscan(struct ifile *f, const char *fmt, uintptr_t iap) { VA(fmt, 1); FILE *h = host_of(f); int r = scan_marks(scan_file, h, fmt, ap); sync_flags(f, h); return r; }
int _daemonize(int flags, int fd1, int fd2, int fd3) { (void)flags; (void)fd1; (void)fd2; (void)fd3; return daemon(1, 1); }
/* sys_errlist: the host's messages; the numbers are not translated yet (IRIX and Linux agree up to 34) */
/* (under irix_ names: the host libc still carries symbols of the plain names) */
char *irix_sys_errlist[152];
int irix_sys_nerr = 152;
static void __attribute__((constructor)) errlist_init(void) { int i; for (i = 0; i < 152; i++) irix_sys_errlist[i] = strdup(strerror(e_host(i))); }
/* IRIX system calls that the kernel provides (irix-on-gentoo, numbers in irix_syscalls.h).  Until the running kernel
 * has one it fails with ENOSYS; IRIX_KTRACE=1 in the environment reports each such call once.  The hardware
 * inventory (getinvent, scaninvent) is IRIX's own libc source on top of syssgi (../irixsrc). */
#include "irix_syscalls.h"
#include <sys/syscall.h>
static long kcall(int nr, const char *name, long a, long b, long c, long d, long e, long f)
{
    long r = syscall(nr, a, b, c, d, e, f);
    if (r == -1 && errno == ENOSYS && getenv("IRIX_KTRACE")) {
        static unsigned said;
        unsigned bit = 1u << (nr - IRIX_NR_syssgi);
        if (!(said & bit)) { said |= bit; fprintf(stderr, "libc.so.1: %s(%ld, ...): the kernel has no IRIX %s yet\n", name, a, name); }
    }
    SETERR();
    return r;
}
/* the host id is the machine's IP address (network.options sets it to the primary interface's) */
#include <ifaddrs.h>
#include <net/if.h>
long irix_gethostid(void)
{
    struct ifaddrs *all = 0, *i;
    uint32_t id = 0x7f000001;
    if (!getifaddrs(&all)) {
        for (i = all; i; i = i->ifa_next)
            if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && (i->ifa_flags & IFF_UP) && !(i->ifa_flags & IFF_LOOPBACK)) {
                memcpy(&id, (char *)i->ifa_addr + 4, 4);
                id = __builtin_bswap32(id);
                break;
            }
        freeifaddrs(all);
    }
    errno = 0;
    return (long)(int32_t)id;
}
/* The hardware inventory (syssgi SGI_INVENT) while the kernel does not answer it: what Linux knows about the machine, collected
 * by the old runtime's IrixKernelInfo.c, as inventory_t records. */
#include "../../../irix-re/recomp/runtime/IrixKernelInfo.h"
struct irix_invent { void *next; int cls, type, controller, unit, state; };
static long host_inventory(long what, struct irix_invent *to, size_t bytes)
{
    IrixKinfoInvent r[256];
    size_t i, n;
    if (what == 1) return sizeof(struct irix_invent);                              /* SGI_INV_SIZEOF */
    if (what != 2) { errno = EINVAL; SETERR(); return -1; }                        /* SGI_INV_READ */
    n = irix_kinfo_inventory(r, 256);
    if (n > bytes / sizeof *to) n = bytes / sizeof *to;
    for (i = 0; i < n; i++)
        to[i] = (struct irix_invent){ 0, r[i].inv_class, r[i].inv_type, r[i].inv_controller, r[i].inv_unit, r[i].inv_state };
    return (long)(n * sizeof *to);
}
/* SGI_SYSID while the kernel does not answer it: this machine's own number, from its network card's address, as SGI's desktop
 * machines had it (the last four bytes).  64 bytes, the number first. */
#include <dirent.h>
static int host_sysid(uintptr_t to)
{
    DIR *d = opendir("/sys/class/net");
    struct dirent *e;
    char best[256] = "", p[600];
    unsigned m[6];
    FILE *f;
    int k, ok = 0;
    while (d && (e = readdir(d))) {                                    /* a real card, not a tunnel; always the same one */
        snprintf(p, sizeof p, "/sys/class/net/%.255s/device", e->d_name);
        if (e->d_name[0] != '.' && !access(p, F_OK) && (!*best || strcmp(e->d_name, best) < 0)) snprintf(best, sizeof best, "%.255s", e->d_name);
    }
    if (d) closedir(d);
    snprintf(p, sizeof p, "/sys/class/net/%.255s/address", best);
    if (*best && (f = fopen(p, "r"))) { ok = fscanf(f, "%x:%x:%x:%x:%x:%x", m, m + 1, m + 2, m + 3, m + 4, m + 5) == 6; fclose(f); }
    if (!ok) return -1;
    for (k = 0; k < 64; k += 4) ST4(to + (uintptr_t)k, k ? 0 : m[2] << 24 | m[3] << 16 | m[4] << 8 | m[5], 0);
    return 0;
}
static long mmem_says(const char *what)
{
    char p[80];
    long v = -1;
    FILE *f;
    snprintf(p, sizeof p, "/sys/class/misc/mmem/cycle_%s", what);
    if ((f = fopen(p, "r"))) { if (fscanf(f, "%ld", &v) != 1) v = -1; fclose(f); }
    return v;
}
long syssgi(long a, long b, long c, long d, long e, long f)
{
    if (a == 1 && b && syscall(IRIX_NR_syssgi, a, b, c, d, e, f) == -1 && errno == ENOSYS) {      /* SGI_SYSID */
        errno = 0;
        if (!host_sysid((uintptr_t)b)) return 0;
    }
    if (a == 13 || a == 165) {                           /* SGI_QUERY_CYCLECNTR, SGI_CYCLECNTR_SIZE: the counter in /dev/mmem (kernel module mmem) */
        long r = syscall(IRIX_NR_syssgi, a, b, c, d, e, f);
        if (r != -1) return r;
        if ((r = mmem_says(a == 13 ? "address" : "bits")) >= 0) {
            errno = 0;
            if (a == 13 && b) ST4((uintptr_t)b, (uint32_t)mmem_says("period"), 0);
            return r;
        }
        errno = ENODEV; SETERR();
        return -1;
    }
    if (a == 5 && syscall(IRIX_NR_syssgi, a, b, c, d, e, f) == -1 && errno == ENOSYS) {      /* SGI_INVENT */
        errno = 0;
        return host_inventory(b, (struct irix_invent *)c, (size_t)d);
    }
    return kcall(IRIX_NR_syssgi, "syssgi", a, b, c, d, e, f);
}
long _syssgi(long a, long b, long c, long d, long e, long f) __attribute__((alias("syssgi")));
/* where IRIX's system calls end up when they fail: the number of the error is kept, the result is -1 */
long _cerror(long e) { irix_errno = (int)e; return -1; }
/* a system call that a program makes itself instead of through libc; the converter turns the whole stub into this */
int32_t lift_syscall(int32_t nr, int32_t a, int32_t b, int32_t c, int32_t d, int32_t e, int32_t f)
{
    if (nr == 1040) return (int32_t)syssgi(a, b, c, d, e, f);
    if (getenv("IRIX_KTRACE")) fprintf(stderr, "libc.so.1: system call %d of the program itself is not provided\n", nr);
    return (int32_t)_cerror(89);                                       /* IRIX's ENOSYS */
}
/*
 * sysmp(MP_SAGET) while the kernel does not answer it, from /proc/meminfo: struct rminfo (in pages) and the kernel's heap in struct minfo;
 * the other tables are zero.  As in IRIX, free memory is what no program has, with the clean part of the file cache but not the files that are
 * mapped (they belong to those programs), the buffers and what is still to be written; what neither the programs nor the cache have is the
 * kernel's.
 */
static long host_saget(int what, uintptr_t to, long size)
{
    enum { FREE, TOTAL, BUFFERS, SWAPFREE, DIRTY, WRITEBACK, TABLES, CACHED, SRECLAIM, SUNRECLAIM, SHMEM, MAPPED, ANON, N };
    static const char *const names[N] = { "MemFree:", "MemTotal:", "Buffers:", "SwapFree:", "Dirty:", "Writeback:", "PageTables:", "Cached:",
        "SReclaimable:", "SUnreclaim:", "Shmem:", "Mapped:", "AnonPages:" };
    long long v[N] = { 0 }, page = getpagesize() / 1024, avail, dirty, kernel;
    char l[128];
    long k, i;
    FILE *f;
    if (size < 0 || !to) { errno = EINVAL; SETERR(); return -1; }
    for (k = 0; k + 4 <= size; k += 4) ST4(to + (uintptr_t)k, 0, 0);
    if (what != 8 && what != 2) return 0;
    if (!(f = fopen("/proc/meminfo", "r"))) { SETERR(); return -1; }
    while (fgets(l, sizeof l, f)) for (i = 0; i < N; i++) if (!strncmp(l, names[i], strlen(names[i]))) v[i] = atoll(l + strlen(names[i])) / page;
    fclose(f);
    errno = 0;
    if (what == 2) { if (size >= 104) ST4(to + 100, (uint32_t)(v[SUNRECLAIM] * page * 1024), 0); return 0; }      /* MPSA_MINFO: heapmem, bytes */
    dirty = v[DIRTY] + v[WRITEBACK];
    avail = v[FREE] + v[CACHED] + v[SRECLAIM] - v[SHMEM] - v[MAPPED] - dirty;
    if (avail < v[FREE]) avail = v[FREE];
    kernel = v[TOTAL] - v[FREE] - v[BUFFERS] - v[CACHED] - v[SRECLAIM] - v[ANON];
    if (kernel < 0) kernel = 0;
    {   /* free, swappable, real, buffers, all of it, delayed writes, page tables, streams, chunks, dirty, empty, unlocked */
        const long long r[12] = { avail, avail + v[SWAPFREE], v[TOTAL] - kernel - v[BUFFERS], v[BUFFERS], v[TOTAL], 0, v[TABLES], 0, 0, dirty, v[FREE], avail };
        for (i = 0; i < 12 && 4 * i + 4 <= size; i++) ST4(to + 4 * (uintptr_t)i, (uint32_t)r[i], 0);
    }
    return 0;
}
long sysmp(long a, long b, long c, long d, long e, long f)
{
    if ((a == 1 || a == 2) && syscall(IRIX_NR_sysmp, a, b, c, d, e, f) == -1 && errno == ENOSYS) {      /* MP_NPROCS, MP_NAPROCS */
        errno = 0;
        return irix_kinfo_nprocs();
    }
    if (a == 10 && syscall(IRIX_NR_sysmp, a, b, c, d, e, f) == -1 && errno == ENOSYS) {      /* MP_SAGET */
        errno = 0;
        return host_saget((int)b, (uintptr_t)c, d);
    }
    if (a == 9 && syscall(IRIX_NR_sysmp, a, b, c, d, e, f) == -1 && errno == ENOSYS) {      /* MP_SASZ: size of a table of MP_SAGET */
        errno = b == 1 || b == 2 || b == 8 ? 0 : EINVAL;
        if (errno) { SETERR(); return -1; }
        return b == 1 ? 276 : b == 2 ? 192 : 48;
    }
    if (a == 8 && syscall(IRIX_NR_sysmp, a, b, c, d, e, f) == -1 && errno == ENOSYS) { errno = 0; return 0; }     /* MP_KERNADDR: there is no /dev/kmem to use one with */
    return kcall(IRIX_NR_sysmp, "sysmp", a, b, c, d, e, f);
}
/* swapctl: the swap areas and their sums from /proc/swaps and /proc/meminfo.  The sums are blocks of 512 bytes (off_t); SC_LIST fills
 * { int n; struct { char *path; off_t start, length; long pages, free, flags, vpages, maxpages; short number; signed char pri; } [n]; } */
int swapctl(int cmd, uintptr_t to)
{
    long long total = 0, left = 0, memory = 0, promised = 0, size, used, blocks;
    long page = getpagesize() / 1024;
    char l[4400], name[4096], *t;
    int n = 0, pri, room = 0, list = cmd == 2;
    FILE *f;
    if (cmd == 1 || cmd == 3 || (cmd >= 100 && cmd <= 102)) { errno = geteuid() ? EPERM : ENOSYS; SETERR(); return -1; }       /* adding, removing: swapon, swapoff */
    if (cmd != 2 && cmd != 4 && (cmd < 103 || cmd > 108)) { errno = EINVAL; SETERR(); return -1; }
    if (cmd != 4 && !to) { errno = EFAULT; SETERR(); return -1; }
    if (list) room = (int)LD4(to, &(lift_tag){0});
    if ((f = fopen("/proc/swaps", "r"))) {
        fgets(l, sizeof l, f);
        while (fgets(l, sizeof l, f)) if (sscanf(l, "%4095s %*s %lld %lld %d", name, &size, &used, &pri) == 4) {
            if (list && n < room) {
                uintptr_t e = to + 8 + 48 * (uintptr_t)n;
                if ((t = (char *)(uintptr_t)(uint32_t)LD4(e, &(lift_tag){0}))) irix_strcpy(t, name);
                ST8(e + 8, 0, 0); ST8(e + 16, (uint64_t)size * 2, 0);
                ST4(e + 24, (uint32_t)(size / page), 0); ST4(e + 28, (uint32_t)((size - used) / page), 0); ST4(e + 32, 0, 0); ST4(e + 36, 0, 0);
                ST4(e + 40, (uint32_t)(size / page), 0); ST2(e + 44, (uint16_t)n, 0); ST1(e + 46, (uint8_t)pri);
            }
            n++; total += size; left += size - used;
        }
        fclose(f);
    }
    if (list && n > room) { errno = ENOMEM; SETERR(); return -1; }
    if (cmd == 2 || cmd == 4) return n;
    if (cmd >= 106 && (f = fopen("/proc/meminfo", "r"))) {
        while (fgets(l, sizeof l, f)) { sscanf(l, "MemTotal: %lld", &memory); sscanf(l, "Committed_AS: %lld", &promised); }
        fclose(f);
    }
    /* free, largest possible, virtual (Linux has none), promised to programs, swap space, memory and swap together */
    blocks = 2 * (cmd == 103 ? left : cmd == 104 || cmd == 107 ? total : cmd == 105 ? 0 : cmd == 106 ? promised : memory + total);
    ST8(to, (uint64_t)blocks, 0);
    return 0;
}
long schedctl(long a, long b, long c, long d, long e, long f) { return kcall(IRIX_NR_schedctl, "schedctl", a, b, c, d, e, f); }
/* prctl: irixlibc_calls.inc */
long sysctl(long a, long b, long c, long d) { (void)a; (void)b; (void)c; (void)d; errno = ENOSYS; return -1; }

/* getdtablehi: one more than the highest open descriptor; mkdirp (libgen): mkdir with the missing parents */
int getdtablehi(void)
{
    int fd, hi = 0, n = getdtablesize();
    if (n > 4096) n = 4096;
    for (fd = 0; fd < n; fd++) if (fcntl(fd, F_GETFD) != -1) hi = fd + 1;
    return hi;
}
int mkdirp(const char *path, int mode)
{
    char buf[4096], *p;
    size_t n = strlen(path);
    if (n >= sizeof buf) { errno = ENAMETOOLONG; return -1; }
    memcpy(buf, path, n + 1);
    for (p = buf + 1; *p; p++)
        if (*p == '/') { *p = 0; if (mkdir(buf, (mode_t)mode) && errno != EEXIST) return -1; *p = '/'; }
    return mkdir(buf, (mode_t)mode) && errno != EEXIST ? -1 : 0;
}

/* ---- More of stdio: buffering, error state, reopening, positions ------------------------------------------------- */
void irix_setbuf(struct ifile *f, char *b) { setbuf(host_of(f), b); }
void irix_setbuffer(struct ifile *f, char *b, int n) { setbuffer(host_of(f), b, (size_t)n); }
void irix_setlinebuf(struct ifile *f) { setlinebuf(host_of(f)); }
int irix_setvbuf(struct ifile *f, char *b, int mode, size_t n)
{
    /* IRIX _IOFBF 0, _IOLBF 0100, _IONBF 04 */
    int m = mode == 0100 ? _IOLBF : mode == 04 ? _IONBF : _IOFBF;
    return setvbuf(host_of(f), b, m, n);
}
void irix_clearerr(struct ifile *f) { FILE *h = host_of(f); clearerr(h); sync_flags(f, h); }
struct ifile *irix_freopen(const char *path, const char *mode, struct ifile *f)
{
    FILE *h = freopen(path, mode, host_of(f));
    if (!h) { SETERR(); return 0; }
    if (!(f >= __iob && f < __iob + 3)) ((struct ifile_x *)f)->host = h;
    f->_file = (unsigned short)fileno(h);
    f->_flag = (unsigned char)(mode[0] == 'r' ? I_READ : I_WRT);
    return f;
}
struct ifile *irix_tmpfile(void) { return wrap(tmpfile(), "w+"); }
int irix_fgetpos(struct ifile *f, long long *pos) { long long p = ftello(host_of(f)); if (p < 0) return -1; *pos = p; return 0; }
int irix_fsetpos(struct ifile *f, const long long *pos) { return fseeko(host_of(f), (off_t)*pos, SEEK_SET); }
int irix_vfscanf(struct ifile *f, const char *fmt, uintptr_t iap) { VA(fmt, 1); FILE *h = host_of(f); int r = scan_marks(scan_file, h, fmt, ap); sync_flags(f, h); return r; }
int irix_getw(struct ifile *f) { FILE *h = host_of(f); int r = getw(h); sync_flags(f, h); return r; }
int irix_putw(int w, struct ifile *f) { return putw(w, host_of(f)); }

/* ---- Directories: IRIX DIR and struct dirent (d_ino 64 bits, d_off 64 bits, d_reclen, d_name at 18 in both ABIs) */
struct idir { int dd_fd; int dd_loc; int dd_size; int dd_pad; DIR *host; unsigned char ent[8 + 8 + 2 + 256 + 6] __attribute__((aligned(8))); };
struct idir *irix_opendir(const char *p)
{
    DIR *h = opendir(p);
    struct idir *d;
    if (!h) { SETERR(); return 0; }
    d = calloc(1, sizeof *d);
    d->host = h;
    d->dd_fd = dirfd(h);
    return d;
}
void *irix_readdir(struct idir *d)
{
    static const uint16_t f[] = {0,8, 8,8, 16,2, 0xffff};
    struct dirent *h = readdir(d->host);
    size_t n;
    if (!h) return 0;
    n = strlen(h->d_name);
    if (n > 255) n = 255;
    *(uint64_t *)d->ent = h->d_ino;
    *(int64_t *)(d->ent + 8) = (int64_t)h->d_off;
    *(uint16_t *)(d->ent + 16) = (uint16_t)((18 + n + 1 + 7) & ~7u);
    memcpy(d->ent + 18, h->d_name, n);
    d->ent[18 + n] = 0;
    memset(&SH(d->ent), 0, sizeof d->ent / 8);
    lm_mark((uintptr_t)d->ent, f, 0, 1);
    return d->ent;
}
int irix_closedir(struct idir *d) { int r = closedir(d->host); free(d); return r; }
void irix_rewinddir(struct idir *d) { rewinddir(d->host); }
long irix_telldir(struct idir *d) { return telldir(d->host); }
void irix_seekdir(struct idir *d, long pos) { seekdir(d->host, pos); }

/* ---- Message catalogues and labelled messages (pfmt): no catalogues, so the default text is used ---------------- */
static char pfmt_label[64];
char *setcat(const char *cat) { static char c[64]; if (cat) snprintf(c, sizeof c, "%s", cat); return c; }
int setlabel(const char *label) { snprintf(pfmt_label, sizeof pfmt_label, "%s", label ? label : ""); return 0; }
static const char *msgtext(const char *fmt)
{
    /* "catalog:number:text" -> text */
    const char *a = strchr(fmt, ':'), *b = a ? strchr(a + 1, ':') : 0;
    if (a && b && a > fmt && b > a + 1 && strspn(a + 1, "0123456789") == (size_t)(b - a - 1)) return b + 1;
    return fmt;
}
int pfmt(struct ifile *f, long flags, const char *fmt, ...)
{
    static const char *sev[] = {"", "HALT", "ERROR", "WARNING", "INFO"};
    FILE *h = host_of(f);
    va_list ap;
    int n = 0, s = (int)(flags & 0xf);
    if (!(flags & 0x100) && pfmt_label[0]) n += fprintf(h, "%s: ", pfmt_label);       /* MM_NOSTD 0x100 */
    if (s > 0 && s < 5) n += fprintf(h, "%s: ", sev[s]);
    va_start(ap, fmt);
    n += vfprintf(h, msgtext(fmt), ap);
    va_end(ap);
    return n;
}
char *gettxt_irix_unused(void) { return 0; }

/* ---- Time ---------------------------------------------------------------------------------------------------------- */
/* SGI's own %KC: the date as date(1) prints it ("K" for keep: System V had that as %C, which is the century now) */
static const char *keep_c(const char *f, char *b, size_t n)
{
    char *o = b;
    if (!f || !strstr(f, "%KC")) return f;
    while (*f && (size_t)(o - b) + 32 < n)
        if (!strncmp(f, "%KC", 3)) { o = stpcpy(o, "%a %b %e %H:%M:%S %Z %Y"); f += 3; }
        else { if (*f == '%' && f[1]) *o++ = *f++; *o++ = *f++; }
    *o = 0;
    return b;
}
int cftime(char *buf, const char *fmt, const long *clock)
{
    char k[256];
    lift_tag g;
    time_t t = ILP32 ? (time_t)(int32_t)LD4((uintptr_t)clock, &g) : (time_t)LD8((uintptr_t)clock, &g);
    const char *e = getenv("CFTIME");
    return (int)strftime(buf, 128, fmt && *fmt ? keep_c(fmt, k, sizeof k) : e && *e ? keep_c(e, k, sizeof k) : "%a %b %e %H:%M:%S %Z %Y", localtime(&t));
}
int ascftime(char *buf, const char *fmt, const struct tm *tm) { char k[256]; return (int)strftime(buf, 128, keep_c(fmt, k, sizeof k), tm); }
long irix_timezone;
static void __attribute__((constructor)) tz_init(void) { tzset(); irix_timezone = timezone; }
int BSDgettimeofday(void *t, void *tz) { return irix_gettimeofday(t, tz); }

/* ---- Wide strings (IRIX ws* = wcs*; wchar_t is 4 bytes on both sides) ------------------------------------------- */
wchar_t *wscpy(wchar_t *d, const wchar_t *s) { return wcscpy(d, s); }
wchar_t *wsncpy(wchar_t *d, const wchar_t *s, size_t n) { return wcsncpy(d, s, n); }
wchar_t *wscat(wchar_t *d, const wchar_t *s) { return wcscat(d, s); }
size_t wslen(const wchar_t *s) { return wcslen(s); }
int wscmp(const wchar_t *a, const wchar_t *b) { return wcscmp(a, b); }
int wsncmp(const wchar_t *a, const wchar_t *b, size_t n) { return wcsncmp(a, b, n); }
wchar_t *wspbrk(const wchar_t *s, const wchar_t *a) { return wcspbrk(s, a); }
size_t wsspn(const wchar_t *s, const wchar_t *a) { return wcsspn(s, a); }
size_t wscspn(const wchar_t *s, const wchar_t *a) { return wcscspn(s, a); }
wchar_t *wschr(const wchar_t *s, wchar_t c) { return wcschr(s, c); }
wchar_t *wsrchr(const wchar_t *s, wchar_t c) { return wcsrchr(s, c); }

/* ---- Capabilities: the state handed back is opaque to the program ----------------------------------------------- */
/*
 * Capabilities.  A program that SGI installs setuid root (gmemusage) puts together the rights it needs, gives root up at once, and raises them
 * only around the calls that need them.  Of those rights Linux has: looking into other processes (CAP_DAC_READ_SEARCH in IRIX's /proc,
 * CAP_SYS_PTRACE and CAP_DAC_READ_SEARCH here).  Everything else that such a program asks for is let go.
 */
#include <linux/capability.h>
#include <sys/prctl.h>
static int cap_have, cap_raised;                                        /* the right is there; is it on? */
static void cap_put(int on)
{
    struct __user_cap_header_struct h = { _LINUX_CAPABILITY_VERSION_3, 0 };
    struct __user_cap_data_struct d[2] = { { 0 } };
    int e = errno;
    d[0].permitted = 1u << CAP_SYS_PTRACE | 1u << CAP_DAC_READ_SEARCH;
    d[0].effective = on ? d[0].permitted : 0;
    syscall(SYS_capset, &h, d);
    errno = e;
}
static void cap_on(void) { if (cap_have && !cap_raised++) cap_put(1); }
static void cap_off(void) { if (cap_have && cap_raised && !--cap_raised) cap_put(0); }
struct irix_cap { int read; };
void *cap_from_text(const char *t) { struct irix_cap *c = calloc(1, 64); if (c && t) c->read = strstr(t, "CAP_DAC_READ_SEARCH") != 0; return c; }
int cap_free(void *c) { free(c); return 0; }
int cap_set_proc(void *v)
{
    struct irix_cap *c = v;
    uid_t u = getuid();
    if (!c || !c->read || geteuid() || !u) return 0;                    /* only for a setuid root program that somebody else runs */
    prctl(PR_SET_KEEPCAPS, 1, 0, 0, 0);
    if (setresuid(u, u, u)) { perror("setresuid"); _exit(1); }
    cap_have = 1;
    cap_put(0);
    prctl(PR_SET_KEEPCAPS, 0, 0, 0, 0);
    return 0;
}
int cap_set_proc_flags(int f) { (void)f; return 0; }                     /* a program started from here gets none of it: so it is on Linux */
void *cap_acquire(int n, const void *caps) { (void)n; (void)caps; cap_on(); return calloc(1, 64); }
void cap_surrender(void *c) { cap_off(); free(c); }

/* ---- glob (IRIX glob_t: gl_pathc, gl_pathv, gl_offs, 8 pad words) ----------------------------------------------- */
#include <glob.h>
struct iglob { size_t gl_pathc; char **gl_pathv; size_t gl_offs; void *gl_pad[8]; };
int __nglob(const char *pat, int flags, int (*err)(const char *, int), struct iglob *g)
{
    glob_t h;
    int r, i;
    /* IRIX GLOB_APPEND 01? its flag values follow X/Open: ERR 1, MARK 2, NOSORT 4, DOOFFS 8, NOCHECK 16, APPEND 32, NOESCAPE 64 */
    int hf = (flags & 1 ? GLOB_ERR : 0) | (flags & 2 ? GLOB_MARK : 0) | (flags & 4 ? GLOB_NOSORT : 0) | (flags & 8 ? GLOB_DOOFFS : 0) |
             (flags & 16 ? GLOB_NOCHECK : 0) | (flags & 64 ? GLOB_NOESCAPE : 0);
    memset(&h, 0, sizeof h);
    h.gl_offs = flags & 8 ? g->gl_offs : 0;
    r = glob(pat, hf, err, &h);
    if (r == 0 || r == GLOB_NOMATCH) {
        STP(&g->gl_pathc, h.gl_pathc);
        STP(&g->gl_pathv, (uintptr_t)h.gl_pathv);
        for (i = 0; i < 8; i++) g->gl_pad[i] = 0;
    }
    return r == 0 ? 0 : r == GLOB_NOMATCH ? 3 : r == GLOB_NOSPACE ? 1 : 2;     /* IRIX: NOSPACE 1, ABORTED 2, NOMATCH 3 */
}
void __nglobfree(struct iglob *g)
{
    glob_t h;
    memset(&h, 0, sizeof h);
    h.gl_pathc = g->gl_pathc; h.gl_pathv = g->gl_pathv; h.gl_offs = g->gl_offs;
    globfree(&h);
    g->gl_pathv = 0;
}

/* ---- Odds and ends ---------------------------------------------------------------------------------------------- */
void irix_cfree(void *p) { irix_free(p); }
char *pathfind(const char *path, const char *name, const char *mode)
{
    static char buf[4096];
    const char *p = path ? path : "";
    if (strchr(name, '/')) return access(name, F_OK) ? 0 : (char *)name;
    while (1) {
        const char *e = strchr(p, ':');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        struct stat st;
        snprintf(buf, sizeof buf, "%.*s%s%s", (int)n, n ? p : ".", "/", name);
        if (!stat(buf, &st)) {
            const char *m = mode ? mode : "";
            int ok = 1;
            if (strchr(m, 'r') && access(buf, R_OK)) ok = 0;
            if (strchr(m, 'w') && access(buf, W_OK)) ok = 0;
            if (strchr(m, 'x') && access(buf, X_OK)) ok = 0;
            if (strchr(m, 'f') && !S_ISREG(st.st_mode)) ok = 0;
            if (strchr(m, 'd') && !S_ISDIR(st.st_mode)) ok = 0;
            if (ok) return buf;
        }
        if (!e) return 0;
        p = e + 1;
    }
}
void *sgidlopen_version(const char *name, int mode, const char *version, int flags) { (void)version; (void)flags; return irix_dlopen(name, mode); }
int attr_get(const char *path, const char *name, char *value, int *len, int flags) { (void)path; (void)name; (void)value; (void)len; (void)flags; errno = ENODATA; return -1; }
char *_getpty(int *fd, int oflag, int mode, int nofork)
{
    int m = posix_openpt(oflag | O_RDWR | O_NOCTTY);
    (void)mode; (void)nofork;
    if (m < 0 || grantpt(m) || unlockpt(m)) { SETERR(); if (m >= 0) close(m); return 0; }
    *fd = m;
    return ptsname(m);
}
/* A program without root's rights sees "x" for a password and compares it with crypt(typed, "x"), as xlock does (on IRIX it ran
 * as root).  PAM's helper answers for the user who asks, and only for that one: "x" comes back if the password is right. */
static int own_password(const char *key)
{
    struct sigaction dfl = { .sa_handler = SIG_DFL }, ign = { .sa_handler = SIG_IGN }, chld, pip;
    struct passwd *pw = getpwuid(getuid());
    int fd[2], st = -1, r = -1;
    pid_t p;
    if (!pw || pipe(fd)) return 0;
    sigaction(SIGCHLD, &dfl, &chld);
    sigaction(SIGPIPE, &ign, &pip);
    if ((p = fork()) == 0) {
        int null = open("/dev/null", O_RDWR);
        dup2(fd[0], 0); dup2(null, 1); dup2(null, 2);
        closefrom(3);
        execl("/sbin/unix_chkpwd", "unix_chkpwd", pw->pw_name, "nonull", (char *)0);
        _exit(127);
    }
    close(fd[0]);
    if (p > 0) {
        size_t n = strlen(key) + 1;
        st = write(fd[1], key, n) == (ssize_t)n ? 0 : -1;
    }
    close(fd[1]);
    while (p > 0 && waitpid(p, &r, 0) < 0 && errno == EINTR) ;
    sigaction(SIGCHLD, &chld, 0);
    sigaction(SIGPIPE, &pip, 0);
    return p > 0 && st == 0 && WIFEXITED(r) && WEXITSTATUS(r) == 0;
}
char *irix_crypt(const char *key, const char *salt)
{
    if (salt && !strcmp(salt, "x")) return key && geteuid() && own_password(key) ? "x" : "*0";
    static char *(*c)(const char *, const char *);
    if (!c) { void *h = dlopen("libcrypt.so.2", RTLD_NOW); if (!h) h = dlopen("libcrypt.so.1", RTLD_NOW); if (h) c = (char *(*)(const char *, const char *))dlsym(h, "crypt"); }
    return c ? c(key, salt) : 0;
}
const char *irix_sys_siglist[65];
static void __attribute__((constructor)) siglist_init(void) { int i; for (i = 1; i < 65; i++) irix_sys_siglist[i] = strsignal(i); }
int irix_h_errno;
int __major(int ver, unsigned long dev) { (void)ver; return (int)major(dev); }
int __minor(int ver, unsigned long dev) { (void)ver; return (int)minor(dev); }
unsigned get_fpc_csr(void) { return 0; }
unsigned set_fpc_csr(unsigned v) { (void)v; return 0; }
int plock(int op) { (void)op; return 0; }

/* ---- Signals.  IRIX and Linux agree on 1-6, 9, 11, 13-15; the rest are numbered differently.  The program's handler
 *      is called with the IRIX number. ------------------------------------------------------------------------------- */
static const int sig_i2h[33] = {
    0, SIGHUP, SIGINT, SIGQUIT, SIGILL, SIGTRAP, SIGABRT, 0 /* EMT */, SIGFPE, SIGKILL, SIGBUS, SIGSEGV, SIGSYS, SIGPIPE,
    SIGALRM, SIGTERM, SIGUSR1, SIGUSR2, SIGCHLD, SIGPWR, SIGWINCH, SIGURG, SIGIO, SIGSTOP, SIGTSTP, SIGCONT, SIGTTIN,
    SIGTTOU, SIGVTALRM, SIGPROF, SIGXCPU, SIGXFSZ, 0 };
static int sig_h2i(int h) { int i; for (i = 1; i < 33; i++) if (sig_i2h[i] == h) return i; return h; }
static int sig_host(int i) { return i > 0 && i < 33 ? sig_i2h[i] : -1; }
static void (*sig_prog[65])(int);
static void sig_relay(int h) { void (*f)(int) = sig_prog[h]; if (f) f(sig_h2i(h)); }
/* IRIX SIG_DFL 0, SIG_IGN 1, SIG_ERR -1, SIG_HOLD 2 */
static void (*sig_set(int i, void (*fn)(int), int restart))(int)
{
    int h = sig_host(i);
    struct sigaction a, o;
    void (*old)(int);
    if (h <= 0) { errno = EINVAL; return (void (*)(int))-1L; }
    memset(&a, 0, sizeof a);
    sigemptyset(&a.sa_mask);
    a.sa_flags = restart ? SA_RESTART : SA_RESETHAND | SA_NODEFER;
    if ((uintptr_t)fn == 0) a.sa_handler = SIG_DFL;
    else if ((uintptr_t)fn == 1 || (uintptr_t)fn == 2) a.sa_handler = SIG_IGN;
    else a.sa_handler = sig_relay;
    old = sig_prog[h];
    if (sigaction(h, &a, &o)) { SETERR(); return (void (*)(int))-1L; }
    sig_prog[h] = a.sa_handler == sig_relay ? fn : 0;
    if (o.sa_handler == SIG_IGN) return (void (*)(int))1L;
    return o.sa_handler == sig_relay ? old : 0;
}
void (*irix_signal(int i, void (*fn)(int)))(int) { return sig_set(i, fn, 0); }
void (*irix_sigset(int i, void (*fn)(int)))(int) { return sig_set(i, fn, 1); }
void (*BSDsignal(int i, void (*fn)(int)))(int) { return sig_set(i, fn, 1); }
int irix_kill(int pid, int i) { int r = kill(pid, i ? sig_host(i) : 0); SETERR(); return r; }
int irix_raise(int i) { return raise(sig_host(i)); }
int irix_sighold(int i) { sigset_t s; sigemptyset(&s); sigaddset(&s, sig_host(i)); return sigprocmask(SIG_BLOCK, &s, 0); }
int irix_sigrelse(int i) { sigset_t s; sigemptyset(&s); sigaddset(&s, sig_host(i)); return sigprocmask(SIG_UNBLOCK, &s, 0); }
int irix_sigignore(int i) { return sig_set(i, (void (*)(int))1L, 1) == (void (*)(int))-1L ? -1 : 0; }
int irix_killpg(int pg, int i) { return killpg(pg, sig_host(i)); }

#include "irixlibc_proc.inc"
#include "irixlibc_small.inc"
#include "irixlibc_term.inc"
#include "irixlibc_sys.inc"
#include "irixlibc_calls.inc"
#include "irixlibc_x.inc"
#include "irixlibc_sproc.inc"
#include "irixlibc_misc.inc"
#include "irixlibc_gl.inc"
