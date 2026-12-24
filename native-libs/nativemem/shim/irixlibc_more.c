/* More of IRIX's libc and Xlib for lifted programs: what the desktop needs beyond irixlibc64.c.
 * Arenas and locks (usinit(3P) family), device names, NIS answers, SGI's Xlib additions.  Builds for both ABIs. */
#define _GNU_SOURCE
#include <ctype.h>
#include <errno.h>
#include <malloc.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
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
int uspsema(void *s) { while (sem_wait(s)) if (errno != EINTR) return fail(errno); return 1; }
int uscpsema(void *s) { return sem_trywait(s) == 0; }
int usvsema(void *s) { return sem_post(s); }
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
int blockproc(int pid) { (void)pid; return fail(EINVAL); }        /* share-group scheduling: there are no share groups */
int unblockproc(int pid) { (void)pid; return fail(EINVAL); }
int mpin(void *a, size_t n) { (void)a; (void)n; return 0; }
int munpin(void *a, size_t n) { (void)a; (void)n; return 0; }

int __ateachexit(void (*f)(void)) { return atexit(f); }
const double __huge_val = __builtin_huge_val();
int swapctl(int cmd, ...) { (void)cmd; return fail(ENOSYS); }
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
