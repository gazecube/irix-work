/* More of IRIX's libc and Xlib for lifted programs: what the desktop needs beyond irixlibc64.c.
 * Arenas and locks (usinit(3P) family), device names, NIS answers, SGI's Xlib additions.  Builds for both ABIs. */
#define _GNU_SOURCE
#include <ctype.h>
#include <dlfcn.h>
#include <errno.h>
#include <malloc.h>
#include <pthread.h>
#include <semaphore.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wchar.h>
#include <X11/Xlib.h>

extern int irix_errno;
extern void irix_seterr(void);
static int fail(int e) { errno = e; irix_seterr(); return -1; }

/* ---- arenas: one process, so an arena is the heap --------------------------------------------------------- */
struct arena { char name[256]; void *info; };
void *usinit(const char *file)
{
    struct arena *a = calloc(1, sizeof *a);
    if (a && file) strncpy(a->name, file, sizeof a->name - 1);
    return a;
}
void usdetach(void *a) { free(a); }
int usconfig(int cmd, ...) { (void)cmd; return 0; }
void *usmalloc(size_t n, void *a) { (void)a; return malloc(n); }
void *uscalloc(size_t n, size_t s, void *a) { (void)a; return calloc(n, s); }
void *usrealloc(void *p, size_t n, void *a) { (void)a; return realloc(p, n); }
void usfree(void *p, void *a) { (void)a; free(p); }
/* returns a structure: to the MIPS code that is a pointer in front of the arguments (ten words, as the host's) */
void *usmallinfo(void *out, void *a) { struct mallinfo m = mallinfo(); (void)a; memcpy(out, &m, sizeof m); return out; }
void usputinfo(void *a, void *i) { ((struct arena *)a)->info = i; }
void *usgetinfo(void *a) { return ((struct arena *)a)->info; }

/* semaphores: opaque to the caller */
void *usnewsema(void *a, int v) { sem_t *s = malloc(sizeof *s); (void)a; if (s) sem_init(s, 0, (unsigned)v); return s; }
void usfreesema(void *s, void *a) { (void)a; if (s) { sem_destroy(s); free(s); } }
int usinitsema(void *s, int v) { return sem_init(s, 0, (unsigned)v); }
struct psema;
static struct psema *poll_sema(void *s); static int ps_take(struct psema *p), ps_give(struct psema *p);
int uspsema(void *s) { struct psema *p = poll_sema(s); if (p) return ps_take(p); while (sem_wait(s)) if (errno != EINTR) return fail(errno); return 1; }
int uscpsema(void *s) { struct psema *p = poll_sema(s); if (p) return ps_take(p); return sem_trywait(s) == 0; }
int usvsema(void *s) { struct psema *p = poll_sema(s); if (p) return ps_give(p); return sem_post(s); }
int ustestsema(void *s) { int v = 0; sem_getvalue(s, &v); return v; }

/* locks: a word; 0 free, 1 held.  IRIX reaches the functions through pointers, chosen for the machine */
static int lk_try(int *l) { return __sync_lock_test_and_set(l, 1) == 0; }
static int lk_set(int *l) { while (!lk_try(l)) usleep(50); return 1; }
static int lk_cset(int *l, unsigned spin) { do if (lk_try(l)) return 1; while (spin--); return 0; }
static int lk_unset(int *l) { __sync_lock_release(l); return 0; }
static int lk_test(int *l) { return *l != 0; }
static int lk_init(int *l) { *l = 0; return 0; }
static void *lk_new(void *a) { (void)a; return calloc(1, 64); }
static void lk_free(void *l, void *a) { (void)a; free(l); }
int (*_lock)(int *) = lk_set;
int (*_clock)(int *, unsigned) = lk_cset;
int (*_ulock)(int *) = lk_unset;
static int lk_wait(int *l, unsigned spin) { (void)spin; return lk_set(l); }
int (*_wlock)(int *, unsigned) = lk_wait;
int (*_ctlock)(int *) = lk_test;
int (*_ilock)(int *) = lk_init;
void *(*_nlock)(void *) = lk_new;
void (*_freelock)(void *, void *) = lk_free;
void init_lock(int *l) { *l = 0; }
void spin_lock(int *l) { lk_set(l); }
int acquire_lock(int *l) { return !lk_try(l); }
int release_lock(int *l) { return lk_unset(l); }
void spin_unlock(int *l) { lk_unset(l); }
int stat_lock(int *l) { return *l != 0; }
static uint32_t tas32(uint32_t *p, uint32_t v) { return __sync_lock_test_and_set(p, v); }
static uint32_t taa32(uint32_t *p, uint32_t v) { return __sync_fetch_and_add(p, v); }
static uint32_t aat32(uint32_t *p, uint32_t v) { return __sync_add_and_fetch(p, v); }
uint32_t (*__test_and_set32)(uint32_t *, uint32_t) = tas32;
uint32_t (*__test_then_add32)(uint32_t *, uint32_t) = taa32;
uint32_t (*__add_then_test32)(uint32_t *, uint32_t) = aat32;
int mpin(void *a, size_t n) { (void)a; (void)n; return 0; }
int munpin(void *a, size_t n) { (void)a; (void)n; return 0; }

int __ateachexit(void (*f)(void)) { return atexit(f); }
const double __huge_val = __builtin_huge_val();
int sysget(int name, char *buf, int len, int flags, void *c) { (void)name; (void)buf; (void)len; (void)flags; (void)c; return fail(ENOSYS); }
int sgikopt(const char *name, char *buf, int len) { (void)name; (void)buf; (void)len; return fail(EINVAL); }   /* PROM variables */
int sethostresorder(const char *order) { (void)order; return 0; }
int uuid_is_nil(const void *u, uint32_t *st)
{
    static const char nil[16];
    if (st) *st = 0;
    return memcmp(u, nil, 16) == 0;
}

/* ---- device names: IRIX asks its hardware graph, here /sys and /proc/devices know ------------------------- */
static char *give(const char *s, char *out, int *len)
{
    int have = *len;
    *len = (int)strlen(s) + 1;
    if (have < *len) return 0;
    return strcpy(out, s);
}
static char *name_of(int block, dev_t dev, char *out, int *len)
{
    char p[96], l[256];
    FILE *f;
    snprintf(p, sizeof p, "/sys/dev/%s/%u:%u/uevent", block ? "block" : "char", major(dev), minor(dev));
    if (!(f = fopen(p, "r"))) return 0;
    while (fgets(l, sizeof l, f))
        if (!strncmp(l, "DEVNAME=", 8)) {
            char q[270];
            fclose(f);
            l[strcspn(l, "\n")] = 0;
            snprintf(q, sizeof q, "/dev/%s", l + 8);
            return give(q, out, len);
        }
    fclose(f);
    return 0;
}
static char *driver_of(int block, dev_t dev, char *out, int *len)
{
    char l[128], n[100];
    unsigned m;
    int inblock = 0;
    FILE *f = fopen("/proc/devices", "r");
    if (!f) return 0;
    while (fgets(l, sizeof l, f)) {
        if (!strncmp(l, "Block", 5)) inblock = 1;
        if (inblock == block && sscanf(l, "%u %99s", &m, n) == 2 && m == major(dev)) { fclose(f); return give(n, out, len); }
    }
    fclose(f);
    return 0;
}
char *dev_to_devname(uint32_t d, char *o, int *l) { char *r = name_of(1, d, o, l); return r ? r : name_of(0, d, o, l); }
char *dev_to_drivername(uint32_t d, char *o, int *l) { char *r = driver_of(1, d, o, l); return r ? r : driver_of(0, d, o, l); }
#define ISDEV(s) (S_ISBLK((s).st_mode) || S_ISCHR((s).st_mode))
char *filename_to_devname(const char *f, char *o, int *l) { struct stat s; return stat(f, &s) || !ISDEV(s) ? 0 : name_of(S_ISBLK(s.st_mode), s.st_rdev, o, l); }
char *filename_to_drivername(const char *f, char *o, int *l) { struct stat s; return stat(f, &s) || !ISDEV(s) ? 0 : driver_of(S_ISBLK(s.st_mode), s.st_rdev, o, l); }
char *fdes_to_devname(int f, char *o, int *l) { struct stat s; return fstat(f, &s) || !ISDEV(s) ? 0 : name_of(S_ISBLK(s.st_mode), s.st_rdev, o, l); }
char *fdes_to_drivername(int f, char *o, int *l) { struct stat s; return fstat(f, &s) || !ISDEV(s) ? 0 : driver_of(S_ISBLK(s.st_mode), s.st_rdev, o, l); }

/* ---- /etc/exports options, NIS (never bound here), wide character classes ---------------------------------- */
struct exportent { char *xent_dirname, *xent_options; };
char *getexportopt(struct exportent *x, char *opt)
{
    static char val[1024];
    size_t n = strlen(opt);
    const char *p = x->xent_options;
    while (p && *p) {
        size_t w = strcspn(p, ",");
        if (w >= n && !strncmp(p, opt, n) && (w == n || p[n] == '=')) {
            size_t k = w > n ? w - n - 1 : 0;
            if (k >= sizeof val) k = sizeof val - 1;
            memcpy(val, p + n + (w > n), k);
            val[k] = 0;
            return val;
        }
        p += w + (p[w] == ',');
    }
    return 0;
}
#define YPERR_YPBIND 10
int yp_bind(const char *d) { (void)d; return YPERR_YPBIND; }
void yp_unbind(const char *d) { (void)d; }
int yp_match(const char *d, const char *m, const char *k, int kl, char **v, int *vl) { (void)d; (void)m; (void)k; (void)kl; if (v) *v = 0; if (vl) *vl = 0; return YPERR_YPBIND; }
int yp_first(const char *d, const char *m, char **k, int *kl, char **v, int *vl) { (void)d; (void)m; (void)k; (void)kl; (void)v; (void)vl; return YPERR_YPBIND; }
int yp_next(const char *d, const char *m, const char *ik, int il, char **k, int *kl, char **v, int *vl) { (void)d; (void)m; (void)ik; (void)il; (void)k; (void)kl; (void)v; (void)vl; return YPERR_YPBIND; }
int yp_master(const char *d, const char *m, char **o) { (void)d; (void)m; (void)o; return YPERR_YPBIND; }
int yp_get_default_domain(char **d) { static char none[1]; *d = none; return 0; }
char *yperr_string(int e) { static char s[] = "can't communicate with ypbind", o[] = "NIS error"; return e == YPERR_YPBIND ? s : o; }
int isphonogram(wint_t c) { return (c >= 0x3041 && c <= 0x30ff) || (c >= 0x3105 && c <= 0x312f) || (c >= 0xac00 && c <= 0xd7a3); }
int isideogram(wint_t c) { return (c >= 0x3400 && c <= 0x9fff) || (c >= 0xf900 && c <= 0xfaff); }
int isspecial(wint_t c) { return (c >= 0x2000 && c <= 0x303f) || (c >= 0xff00 && c <= 0xff0f); }

/* ---- SGI's additions to Xlib and Xext ---------------------------------------------------------------------- */
/* The SGI-Misc and stereo extensions: the servers here have neither. */
Bool XSGIMiscQueryExtension(Display *d, int *ev, int *er) { (void)d; (void)ev; (void)er; return False; }
Status XSGIMiscGetAutoRepeatRate(Display *d, unsigned dev, unsigned *t, unsigned *i) { (void)d; (void)dev; (void)t; (void)i; return 0; }
Status XSGIMiscSetAutoRepeatRate(Display *d, unsigned dev, unsigned t, unsigned i) { (void)d; (void)dev; (void)t; (void)i; return 0; }
Bool XSGIStereoQueryExtension(Display *d, int *ev, int *er) { (void)d; (void)ev; (void)er; return False; }
int XSGIQueryStereoMode(Display *d, Window w) { (void)d; (void)w; return 0; }
int XSGISetStereoMode(Display *d, Window w, int h, int o, int m) { (void)d; (void)w; (void)h; (void)o; (void)m; return 0; }
int XSGISetStereoBuffer(Display *d, Window w, int b) { (void)d; (void)w; (void)b; return 0; }
void _XSGIAddToPreloadAtomList(const char *const *names, int n) { (void)names; (void)n; }      /* a round-trip saver; atoms are interned on use */

/* The X character sets the locale's fonts need ("iso8859-1"), in lower case; returns their number or -1.  At most 16. */
int _sgiGetLocaleCodesets(char ***list)
{
    static char *low[16];
    static int n = -1;
    if (n < 0) {
        XOM om = XSupportsLocale() ? XOpenOM(NULL, NULL, NULL, NULL) : 0;       /* (the original uses display 0 as well) */
        Display *d = 0;
        XOMCharSetList cs;
        int k;
        if (!om && (d = XOpenDisplay(0))) om = XOpenOM(d, NULL, NULL, NULL);
        if (!om || XGetOMValues(om, XNRequiredCharSet, &cs, NULL)) { if (d) XCloseDisplay(d); return -1; }
        for (k = 0; k < cs.charset_count && k < 16; k++) {
            char *p = low[k] = strdup(cs.charset_list[k]);
            for (; p && *p; p++) *p = (char)tolower((unsigned char)*p);
        }
        n = k;
        XCloseOM(om);
        if (d) XCloseDisplay(d);
    }
    *list = low;
    return n;
}

/* ---- odds and ends of libc and libgen --------------------------------------------------------------------- */
#undef assert
void assert(int ok) { if (!ok) { fputs("Assertion failed\n", stderr); abort(); } }     /* code that called assert without its header */
#include <fnmatch.h>
int gmatch(const char *s, const char *p) { return fnmatch(p, s, 0) == 0; }
#include <sys/statvfs.h>
#include <mntent.h>
int ustat(uint32_t dev, unsigned char *o)               /* N32/N64: free blocks and inodes in 64 bits, two 6-byte names */
{
    struct mntent *m;
    FILE *f = setmntent("/proc/self/mounts", "r");
    while (f && (m = getmntent(f))) {
        struct stat s;
        struct statvfs v;
        if (stat(m->mnt_dir, &s) || (uint32_t)s.st_dev != dev || statvfs(m->mnt_dir, &v)) continue;
        memset(o, 0, 28);
        *(uint64_t *)o = (uint64_t)v.f_bfree * (v.f_frsize / 512);
        *(uint64_t *)(o + 8) = v.f_ffree;
        strncpy((char *)o + 16, m->mnt_dir, 6);
        endmntent(f);
        return 0;
    }
    if (f) endmntent(f);
    return fail(EINVAL);
}
extern int optind, optopt;
extern char *optarg;
void getoptreset(void) { optind = 1; optarg = 0; optopt = 0; }
/* rand: 0 to 32767 and SGI's sequence.  Programs divide by 32767; the host's numbers go up to 2147483647. */
static unsigned rand_now = 1;
int irix_rand(void) { rand_now = rand_now * 1103515245u + 12345; return rand_now >> 16 & 32767; }
void irix_srand(unsigned n) { rand_now = n; }
int irix_rand_r(unsigned *n) { *n = *n * 1103515245u + 12345; return *n >> 16 & 32767; }
long irix_sysconf(int n)                                /* IRIX's _SC_ numbers */
{
    static const short map[] = { -1, _SC_ARG_MAX, _SC_CHILD_MAX, _SC_CLK_TCK, _SC_NGROUPS_MAX, _SC_OPEN_MAX, _SC_JOB_CONTROL, _SC_SAVED_IDS,
        _SC_VERSION, _SC_PASS_MAX, _SC_LOGIN_NAME_MAX, _SC_PAGESIZE, _SC_XOPEN_VERSION, -1, _SC_NPROCESSORS_CONF, _SC_NPROCESSORS_ONLN,
        _SC_STREAM_MAX, _SC_TZNAME_MAX, -1, -1, _SC_RTSIG_MAX, _SC_SIGQUEUE_MAX, -1, _SC_REALTIME_SIGNALS, _SC_PRIORITIZED_IO };
    long r;
    if (n >= 38 && n <= 47) return 1;                   /* fsync, mapped files, memlock ... shared memory: all there */
    if (n == 13 || (n >= 25 && n <= 31)) return 0;      /* ACL, audit, MAC, capabilities: not configured */
    if (n < 1 || n >= (int)(sizeof map / sizeof *map) || map[n] < 0) return fail(EINVAL);
    errno = 0;
    r = sysconf(map[n]);
    irix_seterr();
    return r;
}

/* ---- what Maya asks for ---------------------------------------------------------------------------------------- */
#include <fcntl.h>
#include <fenv.h>
#include <math.h>
#include <regex.h>
#include <sys/eventfd.h>
#include <sys/random.h>
#include "../../../irix-re/recomp/tools/lift64_mem.h"
extern int irix_errno;
extern __thread uint64_t lift_fpa[8] __attribute__((weak)), lift_fpr __attribute__((weak));       /* each thread its own, as in the converted code */
int *__errnoaddr(void) { return &irix_errno; }
int _getpid(void) { return getpid(); }
int _sys_nsig = 65;
const double __libm_qnan_d = __builtin_nan("");
int fexpm1(void) { uint32_t u = (uint32_t)lift_fpa[0]; float x, r; memcpy(&x, &u, 4); r = expm1f(x); memcpy(&u, &r, 4); lift_fpr = u; return 0; }
int swapRM(int mode)                                   /* rounding: nearest, to zero, up, down */
{
    static const int m[4] = { FE_TONEAREST, FE_TOWARDZERO, FE_UPWARD, FE_DOWNWARD };
    int was = fegetround(), k;
    if (mode >= 0 && mode < 4) fesetround(m[mode]);
    for (k = 0; k < 4 && m[k] != was; k++) ;
    return k & 3;
}
int pcreatevp(const char *file, char *const *argv) { int p = fork(); if (!p) { execvp(file, argv); _exit(127); } return p < 0 ? fail(errno) : p; }
int uuid_create(void *u, uint32_t *st) { unsigned char b[16]; int k; if (getrandom(b, 16, 0) != 16) { if (st) *st = 1; return -1; } b[6] = (b[6] & 15) | 64; b[8] = (b[8] & 63) | 128; for (k = 0; k < 16; k++) ST1((uintptr_t)u + k, b[k]); if (st) *st = 0; return 0; }
int uuid_compare(const void *a, const void *b, uint32_t *st) { int k, x, y; if (st) *st = 0; for (k = 0; k < 16; k++) { x = (uint8_t)LD1((uintptr_t)a + k); y = (uint8_t)LD1((uintptr_t)b + k); if (x != y) return x < y ? -1 : 1; } return 0; }

/* regular expressions: the host's regex_t is larger or smaller than IRIX's (40 bytes), so the caller's holds a pointer to it.
 * IRIX numbers its flags and errors differently, and positions have 64 bits in N32 */
int __nregcomp(void *p, const char *pattern, int flags)
{
    static const int err[] = { 0, 024, 002, 025, 030, 026, 031, 061, 052, 055, 003, 027, 062, 032 };
    regex_t *r = calloc(1, sizeof *r);
    int e;
    if (!r) return 062;
    e = regcomp(r, pattern, (flags & 1 ? REG_EXTENDED : 0) | (flags & 2 ? REG_NEWLINE : 0) | (flags & 4 ? REG_ICASE : 0) | (flags & 8 ? REG_NOSUB : 0));
    if (e) { free(r); return e > 0 && e < 14 ? err[e] : 002; }
    ST4((uintptr_t)p, (uint32_t)r->re_nsub, 0); ST4((uintptr_t)p + 4, (uint32_t)(uintptr_t)r, 0);
    return 0;
}
int __nregexec(const void *p, const char *s, size_t n, void *m, int flags)
{
    lift_tag t;
    regex_t *r = (regex_t *)(uintptr_t)LD4((uintptr_t)p + 4, &t);
    regmatch_t *h = n ? calloc(n, sizeof *h) : 0;
    size_t k;
    int e;
    if (!r || (n && !h)) { free(h); return 062; }
    e = regexec(r, s, n, h, (flags & 1 ? REG_NOTBOL : 0) | (flags & 2 ? REG_NOTEOL : 0));
    if (!e && m) for (k = 0; k < n; k++) { ST8((uintptr_t)m + 16 * k, (uint64_t)(int64_t)h[k].rm_so, 0); ST8((uintptr_t)m + 16 * k + 8, (uint64_t)(int64_t)h[k].rm_eo, 0); }
    free(h);
    return e == REG_NOMATCH ? 024 : e ? 062 : 0;
}
void __nregfree(void *p) { lift_tag t; regex_t *r = (regex_t *)(uintptr_t)LD4((uintptr_t)p + 4, &t); if (r) { regfree(r); free(r); ST4((uintptr_t)p + 4, 0, 0); } }

/* semaphores that select() can wait for.  uspsema gives 0 when there is nothing to take; the descriptor becomes readable when
 * there is, and then it counts as taken: the mark is removed at the next call */
struct psema { sem_t none; unsigned magic; int fd, waiting; };
#define PSEMA 0x70736d61u
static pthread_mutex_t pm = PTHREAD_MUTEX_INITIALIZER;
static void *ps[64];
static struct psema *poll_sema(void *s) { int k; for (k = 0; k < 64; k++) if (ps[k] == s && s) return ((struct psema *)s)->magic == PSEMA ? s : 0; return 0; }
void *usnewpollsema(void *a, int v)
{
    struct psema *s = calloc(1, sizeof *s);
    int k;
    (void)a;
    if (!s) return 0;
    if ((s->fd = eventfd((unsigned)(v > 0 ? v : 0), EFD_SEMAPHORE | EFD_NONBLOCK)) < 0) { free(s); return 0; }
    s->magic = PSEMA;
    pthread_mutex_lock(&pm); for (k = 0; k < 64 && ps[k]; k++) ; if (k < 64) ps[k] = s; pthread_mutex_unlock(&pm);
    if (k == 64) { close(s->fd); free(s); fail(ENOSPC); return 0; }
    return s;
}
int usfreepollsema(void *s, void *a) { struct psema *p = poll_sema(s); int k; (void)a; if (!p) return fail(EINVAL); pthread_mutex_lock(&pm); for (k = 0; k < 64; k++) if (ps[k] == s) ps[k] = 0; pthread_mutex_unlock(&pm); close(p->fd); free(p); return 0; }
int usopenpollsema(void *s, int mode) { struct psema *p = poll_sema(s); (void)mode; return p ? p->fd : fail(EINVAL); }
int usclosepollsema(void *s) { return poll_sema(s) ? 0 : fail(EINVAL); }
static int ps_take(struct psema *p) { uint64_t v; if (p->waiting && read(p->fd, &v, 8) == 8) p->waiting = 0; if (read(p->fd, &v, 8) == 8) return 1; p->waiting = 1; return 0; }
static int ps_give(struct psema *p) { uint64_t v = 1; return write(p->fd, &v, 8) == 8 ? 0 : fail(errno); }

/* libgen: a string with its unprintable characters written as C does; those in `except` stay.  strecpy gives the start back, streadd the end */
char *streadd(char *to, const char *s, const char *except)
{
    static const char from[] = "\n\t\b\r\f\v\a\\", sign[] = "ntbrfva\\";
    unsigned c;
    const char *q;
    for (; (c = (unsigned char)*s); s++) {
        if ((c >= ' ' && c < 127 && c != '\\') || (except && strchr(except, (int)c))) *to++ = (char)c;
        else if ((q = strchr(from, (int)c))) { *to++ = '\\'; *to++ = sign[q - from]; }
        else { *to++ = '\\'; *to++ = (char)('0' + (c >> 6)); *to++ = (char)('0' + (c >> 3 & 7)); *to++ = (char)('0' + (c & 7)); }
    }
    *to = 0;
    return to;
}
char *strecpy(char *to, const char *s, const char *except) { streadd(to, s, except); return to; }

/* the names of the signals in IRIX's order, as its libc words them (psignal, Maya) */
const char *_sys_siglist[65] = {
    "Signal 0",
    "Hangup",
    "Interrupt",
    "Quit",
    "Illegal instruction",
    "Trace/BPT trap",
    "Abort",
    "EMT trap",
    "Floating point exception",
    "Killed",
    "Bus error",
    "Segmentation fault",
    "Bad system call",
    "Broken pipe",
    "Alarm clock",
    "Terminated",
    "User defined signal 1",
    "User defined signal 2",
    "Child exited",
    "Power-fail restart",
    "Window size changes",
    "Urgent I/O condition",
    "Pollable event occured",
    "Stop signal (not from tty)",
    "Stop signal from tty",
    "Continued",
    "Stopped (tty input)",
    "Stopped (tty output)",
    "Virtual time alarm",
    "Profiling alarm",
    "Cputime limit exceeded",
    "Filesize limit exceeded",
    "Signal 32",
    "System reserved signal 33",
    "System reserved signal 34",
    "System reserved signal 35",
    "System reserved signal 36",
    "System reserved signal 37",
    "System reserved signal 38",
    "System reserved signal 39",
    "System reserved signal 40",
    "System reserved signal 41",
    "System reserved signal 42",
    "System reserved signal 43",
    "System reserved signal 44",
    "System reserved signal 45",
    "System reserved signal 46",
    "System reserved signal 47",
    "System reserved signal 48",
    "Real-time signal RTMIN",
    "Real-time signal RTMIN+1",
    "Real-time signal RTMIN+2",
    "Real-time signal RTMIN+3",
    "Real-time signal RTMIN+4",
    "Real-time signal RTMIN+5",
    "Real-time signal RTMIN+6",
    "Real-time signal RTMIN+7",
    "Real-time signal RTMIN+8",
    "Real-time signal RTMIN+9",
    "Real-time signal RTMIN+10",
    "Real-time signal RTMIN+11",
    "Real-time signal RTMIN+12",
    "Real-time signal RTMIN+13",
    "Real-time signal RTMIN+14",
    "Real-time signal RTMAX",
};

/*
 * Message catalogs as IRIX's gencat makes them (.cat and .cat.m), which the host's reader does not know.  NAME: the number of sets, then for
 * each set its first message and how many there are; NAME.m: the number of messages, where each begins, the texts.  All numbers big-endian.
 * Anything else goes to the host's own functions.
 */
#include <sys/mman.h>
#include <sys/stat.h>
struct catalog { unsigned magic; const unsigned char *index, *text; size_t ilen, tlen; struct catalog *next; };
static struct catalog *catalogs;
static unsigned cat_be(const unsigned char *p) { return (unsigned)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static const unsigned char *cat_map(const char *name, size_t *len)
{
    struct stat st;
    int f = open(name, O_RDONLY | O_CLOEXEC);
    void *m = MAP_FAILED;
    if (f < 0) return 0;
    if (!fstat(f, &st) && S_ISREG(st.st_mode) && st.st_size >= 12) m = mmap(0, *len = (size_t)st.st_size, PROT_READ, MAP_PRIVATE, f, 0);
    close(f);
    return m == MAP_FAILED ? 0 : m;
}
static struct catalog *cat_try(const char *file)
{
    char m[1100];
    struct catalog c = { 0 }, *r = 0;
    unsigned sets, n;
    if ((size_t)snprintf(m, sizeof m, "%s.m", file) >= sizeof m || !(c.index = cat_map(file, &c.ilen))) return 0;
    c.text = cat_map(m, &c.tlen);
    sets = cat_be(c.index);
    if (c.text && c.ilen == 4 + 8 * (size_t)sets && (n = cat_be(c.text)) < c.tlen / 4 && 4 + 4 * (size_t)n <= c.tlen && (r = malloc(sizeof *r))) {
        *r = c; r->magic = 0x63617431; r->next = catalogs; catalogs = r;
        return r;
    }
    munmap((void *)c.index, c.ilen);
    if (c.text) munmap((void *)c.text, c.tlen);
    return 0;
}
static struct catalog *cat_ours(void *d) { struct catalog *c; for (c = catalogs; c && c != d; c = c->next) ; return c; }
void *catopen(const char *name, int flag)
{
    static void *(*host)(const char *, int);
    const char *path = getenv("NLSPATH"), *lang = getenv("LC_ALL"), *s;
    struct catalog *c;
    char f[1024];
    size_t k = 0;
    int first = 1;
    if (!name || !*name) { errno = ENOENT; return (void *)-1; }
    if (!lang || !*lang) lang = getenv("LC_MESSAGES");
    if (!lang || !*lang) lang = getenv("LANG");
    if (!lang || !*lang) lang = "C";
    if (strchr(name, '/')) { if ((c = cat_try(name))) return c; }
    else for (s = path && *path ? path : "/usr/lib/locale/%L/LC_MESSAGES/%N:/usr/lib/locale/%L/LC_MESSAGES/%N.cat"; ; s++) {
        const char *add = 0;
        size_t n = 1;
        if (!*s || *s == ':') {
            f[k] = 0;
            if ((c = cat_try(k ? f : name))) return c;
            k = 0;
            if (*s) continue;
            if (!first || !path || !*path) break;                       /* and then the usual place */
            first = 0; s = "x/usr/lib/locale/%L/LC_MESSAGES/%N:/usr/lib/locale/%L/LC_MESSAGES/%N.cat";
            continue;
        }
        if (*s == '%' && s[1]) {
            s++; add = *s == 'N' ? name : *s == 'L' || *s == 'l' ? lang : *s == '%' ? "%" : "";
            n = *s == 'l' ? strcspn(add, "_.") : strlen(add);
        } else add = s;
        if (k + n >= sizeof f - 1) n = sizeof f - 1 - k;
        memcpy(f + k, add, n); k += n;
    }
    if (!host) *(void **)&host = dlsym(RTLD_NEXT, "catopen");
    return host ? host(name, flag) : (void *)-1;
}
char *catgets(void *d, int set, int msg, const char *otherwise)
{
    static char *(*host)(void *, int, int, const char *);
    struct catalog *c = cat_ours(d);
    unsigned first, n, at;
    if (!c) {
        if (d == (void *)-1 || !d) return (char *)otherwise;
        if (!host) *(void **)&host = dlsym(RTLD_NEXT, "catgets");
        return host ? host(d, set, msg, otherwise) : (char *)otherwise;
    }
    if (set < 1 || msg < 1 || (unsigned)set > cat_be(c->index)) return (char *)otherwise;
    first = cat_be(c->index + 8 * set - 4); n = cat_be(c->index + 8 * set);
    if (!first || (unsigned)msg > n || first + (unsigned)msg - 1 > cat_be(c->text)) return (char *)otherwise;
    at = cat_be(c->text + 4 * (first + (unsigned)msg - 1));
    if (at >= c->tlen || !memchr(c->text + at, 0, c->tlen - at)) return (char *)otherwise;
    return !strcmp((const char *)c->text + at, "\01") ? (char *)otherwise : (char *)c->text + at;           /* a gap in the numbers */
}
int catclose(void *d)
{
    static int (*host)(void *);
    struct catalog *c = cat_ours(d), **p;
    if (!c) { if (d == (void *)-1 || !d) return -1; if (!host) *(void **)&host = dlsym(RTLD_NEXT, "catclose"); return host ? host(d) : -1; }
    for (p = &catalogs; *p != c; p = &(*p)->next) ;
    *p = c->next;
    munmap((void *)c->index, c->ilen); munmap((void *)c->text, c->tlen); free(c);
    return 0;
}

/* ---- for SGI's packaging tools (inst, showprods, showfiles, gendist) ---- */
uint32_t __makedev(int ver, uint32_t major_, uint32_t minor_) { (void)ver; return (uint32_t)makedev(major_, minor_); }      /* as __major and __minor take it apart */

/* starts a program; like SGI's, it returns only when the exec has worked, or -1 with the reason */
int pcreatel(const char *path, const char *arg0, ...)
{
    const char *argv[256];
    int n = 0, p, e = 0, go[2];
    va_list ap;
    va_start(ap, arg0);
    for (argv[0] = arg0; argv[n] && n < 254; ) argv[++n] = va_arg(ap, const char *);
    va_end(ap);
    argv[n] = NULL;
    if (pipe2(go, O_CLOEXEC)) return fail(errno);
    if (!(p = fork())) { execv(path, (char *const *)argv); e = errno; if (write(go[1], &e, sizeof e)) { } _exit(127); }
    if (p < 0) e = errno;
    close(go[1]);
    if (p > 0 && read(go[0], &e, sizeof e) == sizeof e) waitpid(p, NULL, 0); else if (p > 0) e = 0;
    close(go[0]);
    return e ? fail(e) : p;
}

/* utssys: a system call of several uses; here UTS_FUSERS (3), who is using a file (fuser, and inst before it replaces a running program).
 * Mainline kernels have no such call, /proc knows it.  Processes that may not be looked into are left out. */
static int same_file(const char *name, const struct stat *want, int all)
{
    struct stat st;
    return !stat(name, &st) && st.st_dev == want->st_dev && (all || st.st_ino == want->st_ino);
}
int utssys(const char *path, int flags, int what, uint32_t *to)
{
    struct stat want, st;
    struct dirent *e, *f;
    DIR *d, *fds;
    int n = 0, all = flags & 2 /* F_CONTAINED */;
    char p[300], line[600];
    if (what != 3) return fail(EINVAL);
    if (stat(path, &want)) return fail(errno);
    if (!(d = opendir("/proc"))) return fail(errno);
    while ((e = readdir(d)) && n < 87000) {
        int pid = atoi(e->d_name), use = 0;
        FILE *m;
        if (pid <= 0) continue;
        snprintf(p, sizeof p, "/proc/%d/cwd", pid); if (same_file(p, &want, all)) use |= 1;
        snprintf(p, sizeof p, "/proc/%d/root", pid); if (same_file(p, &want, all)) use |= 2;
        snprintf(p, sizeof p, "/proc/%d/exe", pid); if (same_file(p, &want, all)) use |= 4;
        snprintf(p, sizeof p, "/proc/%d/fd", pid);
        if ((fds = opendir(p))) {
            while (!(use & 16) && (f = readdir(fds))) {
                if (f->d_name[0] == '.') continue;
                snprintf(p, sizeof p, "/proc/%d/fd/%.40s", pid, f->d_name);
                if (same_file(p, &want, all)) use |= 16;
            }
            closedir(fds);
        }
        snprintf(p, sizeof p, "/proc/%d/maps", pid);
        if (!(use & 4) && (m = fopen(p, "r"))) {
            while (!(use & 8) && fgets(line, sizeof line, m)) {
                unsigned a, b; unsigned long long ino;
                if (sscanf(line, "%*s %*s %*s %x:%x %llu", &a, &b, &ino) == 3 && ino && makedev(a, b) == want.st_dev && (all || ino == want.st_ino)) use |= 8;
            }
            fclose(m);
        }
        if (!use) continue;
        snprintf(p, sizeof p, "/proc/%d", pid);
        ST4((uintptr_t)(to + 3 * n), pid, 0); ST4((uintptr_t)(to + 3 * n + 1), use, 0); ST4((uintptr_t)(to + 3 * n + 2), stat(p, &st) ? 0 : st.st_uid, 0);
        n++;
    }
    closedir(d);
    return n;
}

/* the resolver's state, which programs on IRIX reach into (512 bytes); the host's resolver keeps its own */
char irix_res_state[512] __asm__("_res");

/* libds, raw commands to SCSI devices: there is no /dev/scsi here, so no device opens.  libdisk and gendist (tapes) name these. */
void *dsopen(const char *name, int flags) { (void)name; (void)flags; fail(ENXIO); return NULL; }
#define NOSCSI(f) int f(void) { return fail(ENXIO); }
NOSCSI(doscsireq) NOSCSI(filldsreq) NOSCSI(fillg0cmd) NOSCSI(inquiry12) NOSCSI(modesense1a) NOSCSI(testunitready00)
