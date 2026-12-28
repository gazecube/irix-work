/* The remaining libc calls whose structures, numbers or error reporting differ (included by irixlibc64.c). */
#include <ctype.h>
#include <dirent.h>
#include <grp.h>
#include <locale.h>
#include <poll.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <sys/file.h>
#include <syslog.h>
#include <time.h>
#include <utime.h>

/* ---- calls that agree in everything but the error number ------------------------------------------------------- */
#define E1(R, f, A) R irix_##f(A a) { R r = f(a); SETERR(); return r; }
#define E2(R, f, A, B) R irix_##f(A a, B b) { R r = f(a, b); SETERR(); return r; }
#define E3(R, f, A, B, C) R irix_##f(A a, B b, C c) { R r = f(a, b, c); SETERR(); return r; }
typedef const char *cstr;
E2(int, mkdir, cstr, mode_t) E1(int, rmdir, cstr) E2(int, rename, cstr, cstr) E2(int, link, cstr, cstr) E2(int, symlink, cstr, cstr)
E2(int, chmod, cstr, mode_t) E2(int, fchmod, int, mode_t) E3(int, chown, cstr, uid_t, gid_t) E3(int, lchown, cstr, uid_t, gid_t)
E3(int, fchown, int, uid_t, gid_t) E1(int, chdir, cstr) E1(int, fchdir, int) E1(int, chroot, cstr) E1(int, dup, int) E2(int, dup2, int, int)
E1(int, remove, cstr) E2(int, mkfifo, cstr, mode_t) E3(int, mknod, cstr, mode_t, dev_t) E1(int, fsync, int) E2(int, flock, int, int)
E3(int, lockf, int, int, off_t) E1(int, setuid, uid_t) E1(int, setgid, gid_t) E1(int, seteuid, uid_t) E1(int, setegid, gid_t)
E2(int, setreuid, uid_t, uid_t) E2(int, setregid, gid_t, gid_t) E2(int, setpgid, pid_t, pid_t) E1(int, nice, int) E2(int, listen, int, int)
E2(int, shutdown, int, int) E1(int, mkstemp, char *) E2(int, execv, cstr, char *const *)
E3(int, execve, cstr, char *const *, char *const *) E2(int, execvp, cstr, char *const *) E1(int, system, cstr)
int irix_fork(void) { int r = fork(); SETERR(); return r; }
int irix_setsid(void) { int r = setsid(); SETERR(); return r; }
int irix_pipe(int *v) { int h[2], r = pipe(h); SETERR(); if (!r) { ST4(W32(v, 0), (uint32_t)h[0], 0); ST4(W32(v, 1), (uint32_t)h[1], 0); } return r; }
#if ILP32
typedef int32_t soff_t;                     /* the low word of an off_t argument */
#else
typedef int64_t soff_t;
#endif
int64_t irix_lseek64(int fd, int64_t o, int w) { int64_t r = lseek64(fd, o, w); SETERR(); return r; }
long irix_lseek(int fd, soff_t o, int w) { return (long)irix_lseek64(fd, o, w); }
int irix_ftruncate64(int fd, int64_t n) { int r = ftruncate64(fd, n); SETERR(); return r; }
int irix_ftruncate(int fd, soff_t n) { return irix_ftruncate64(fd, n); }
int irix_truncate64(const char *p, int64_t n) { int r = truncate64(p, n); SETERR(); return r; }
int irix_truncate(const char *p, soff_t n) { return irix_truncate64(p, n); }
#define ENUM(R, f, ...) { char *e_ = 0; R r_; errno = 0; r_ = f(s, &e_, ##__VA_ARGS__); SETERR(); if (e) STP(e, (uintptr_t)e_); return r_; }
/* the C library's functions without the 0b numbers of C23, which its headers would choose here */
extern long strtol_old(const char *, char **, int) __asm__("strtol");
extern unsigned long strtoul_old(const char *, char **, int) __asm__("strtoul");
extern long long strtoll_old(const char *, char **, int) __asm__("strtoll");
extern unsigned long long strtoull_old(const char *, char **, int) __asm__("strtoull");
long irix_strtol(const char *s, char **e, int b) ENUM(long, strtol_old, b)
unsigned long irix_strtoul(const char *s, char **e, int b) ENUM(unsigned long, strtoul_old, b)
long long irix_strtoll(const char *s, char **e, int b) ENUM(long long, strtoll_old, b)
unsigned long long irix_strtoull(const char *s, char **e, int b) ENUM(unsigned long long, strtoull_old, b)
/* IRIX's strtod knows decimal numbers only (lib/libc/src/math/atof.c): no "0x10", "inf" or "nan", which the C library takes too */
static double decimal(const char *s, char **e)
{
    const char *p = s;
    char dot = *localeconv()->decimal_point;
    while (isspace((unsigned char)*p)) p++;
    if (*p == '+' || *p == '-') p++;
    if (p[0] == '0' && (p[1] | 32) == 'x') { *e = (char *)p + 1; return p > s && p[-1] == '-' ? -0.0 : 0; }
    if (!isdigit((unsigned char)*p) && !(*p == dot && isdigit((unsigned char)p[1]))) { *e = (char *)s; return 0; }
    return strtod(s, e);
}
double irix_strtod(const char *s, char **e) ENUM(double, decimal)
double irix_atof(const char *s) { char *e; int was = errno; double r = decimal(s, &e); errno = was; return r; }
void irix_syslog(int pri, const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    errno = e_host(irix_errno);                                         /* for %m */
    vsyslog(pri, fmt, a);
    errno = 0;
    va_end(a);
}

/* ---- text that a native call writes into the caller's buffer --------------------------------------------------- */
static char *textout(char *b) { if (b) lm_raw(b, (long)strlen(b) + 1); return b; }
int irix_readlink(const char *p, char *b, size_t n) { int r = (int)readlink(p, b, n); SETERR(); if (r > 0) lm_raw(b, r); return r; }
char *irix_realpath(const char *p, char *b) { char *r = realpath(p, b); SETERR(); return r ? textout(r) : 0; }
char *irix_getwd(char *b) { return getcwd(b, 1024) ? textout(b) : 0; }
char *irix_gets(char *b) { return irix_fgets(b, 1 << 16, &__iob[0]) ? (b[strcspn(b, "\n")] = 0, b) : 0; }
char *irix_tmpnam(char *b) { return textout(tmpnam(b)); }
char *irix_mktemp(char *b) { return textout(mktemp(b)); }
char *irix_strncat(char *d, const char *s, size_t n) { size_t o = strlen(d); strncat(d, s, n); lm_raw(d + o, (long)strlen(d + o) + 1); return d; }

/* ---- struct tm: nine ints, the host's has two more fields -------------------------------------------------------- */
static void tm_in(struct tm *h, const int *t) { int k; lift_tag g; memset(h, 0, sizeof *h); for (k = 0; k < 9; k++) ((int *)h)[k] = (int)LD4(W32(t, k), &g); }
static void tm_out(int *t, const struct tm *h) { int k; for (k = 0; k < 9; k++) ST4(W32(t, k), (uint32_t)((const int *)h)[k], 0); }
#if ILP32
#define TIMEVAL(p) ({ lift_tag g_; (time_t)(int32_t)LD4((uintptr_t)(p), &g_); })
#else
#define TIMEVAL(p) ({ lift_tag g_; (time_t)LD8((uintptr_t)(p), &g_); })
#endif
long irix_mktime(int *t) { struct tm h; long r; tm_in(&h, t); r = (long)mktime(&h); tm_out(t, &h); return r; }
int *irix_localtime_r(const void *c, int *t) { struct tm h; time_t v = TIMEVAL(c); if (!localtime_r(&v, &h)) return 0; tm_out(t, &h); return t; }
int *irix_gmtime_r(const void *c, int *t) { struct tm h; time_t v = TIMEVAL(c); if (!gmtime_r(&v, &h)) return 0; tm_out(t, &h); return t; }
/* the time may lie there as the bytes of a file (xdm: /var/adm/lastlog); the host's functions would read it the wrong way round */
struct tm *irix_localtime(const void *c) { time_t v = TIMEVAL(c); return localtime(&v); }
struct tm *irix_gmtime(const void *c) { time_t v = TIMEVAL(c); return gmtime(&v); }
char *irix_ctime(const void *c) { time_t v = TIMEVAL(c); return ctime(&v); }
int irix_utime(const char *f, const void *t)
{
    struct utimbuf u;
    int r;
    if (t) { u.actime = TIMEVAL(t); u.modtime = TIMEVAL((const char *)t + sizeof(long)); }
    r = utime(f, t ? &u : 0); SETERR();
    return r;
}
int irix_utimes(const char *f, const void *t)
{
    struct timeval u[2];
    const char *p = t;
    int i, r;
    for (i = 0; p && i < 2; i++) { u[i].tv_sec = TIMEVAL(p + 2 * i * sizeof(long)); u[i].tv_usec = TIMEVAL(p + (2 * i + 1) * sizeof(long)); }
    r = utimes(f, t ? u : 0); SETERR();
    return r;
}
char *irix_asctime(const int *t) { struct tm h; tm_in(&h, t); return asctime(&h); }
char *irix_strptime(const char *s, const char *f, int *t) { struct tm h; char *r; tm_in(&h, t); r = strptime(s, f, &h); if (r) tm_out(t, &h); return r; }
size_t irix_strftime(char *b, size_t n, const char *f, const int *t)
{
    struct tm h, z;
    size_t r;
    tm_in(&h, t);
    z = h;
    mktime(&z);
    h.tm_gmtoff = z.tm_gmtoff; h.tm_zone = z.tm_zone;                   /* for %Z */
    { char k[256]; r = strftime(b, n, keep_c(f, k, sizeof k), &h); }
    if (r) lm_raw(b, (long)r + 1);
    return r;
}

/* ---- files: the 64-bit names, statvfs, directories ---------------------------------------------------------------- */
int irix_stat64(const char *p, unsigned char *b) { return irix_stat(p, b); }
int irix_lstat64(const char *p, unsigned char *b) { return irix_lstat(p, b); }
int irix_fstat64(int fd, unsigned char *b) { return irix_fstat(fd, b); }
static int sv_out(uintptr_t o, const struct statvfs64 *v)
{
    const unsigned w = ILP32 ? 4 : 8;
    const uint64_t n[6] = { v->f_blocks, v->f_bfree, v->f_bavail, v->f_files, v->f_ffree, v->f_favail };
    unsigned k, size = ILP32 ? 180 : 264;
    sh_clear((void *)o, size);
    memset((void *)o, 0, size);
#define UL(at, x) do { if (ILP32) ST4(o + (at), (uint32_t)(x), 0); else ST8(o + (at), (uint64_t)(x), 0); } while (0)
    UL(0, v->f_bsize); UL(w, v->f_frsize);
    for (k = 0; k < 6; k++) ST8(o + 2 * w + 8 * k, n[k], 0);
    k = 2 * w + 48;
    UL(k, v->f_fsid);
    memcpy((void *)(o + k + w), "xfs", 4);
    UL(k + w + 16, (v->f_flag & ST_RDONLY ? 1 : 0) | (v->f_flag & ST_NOSUID ? 2 : 0));
    UL(k + 2 * w + 16, v->f_namemax);
#undef UL
    return 0;
}
int irix_statvfs(const char *p, uintptr_t o) { struct statvfs64 v; int r = statvfs64(p, &v); SETERR(); return r ? r : sv_out(o, &v); }
int irix_fstatvfs(int fd, uintptr_t o) { struct statvfs64 v; int r = fstatvfs64(fd, &v); SETERR(); return r ? r : sv_out(o, &v); }
int irix_statvfs64(const char *p, uintptr_t o) { return irix_statvfs(p, o); }
int irix_fstatvfs64(int fd, uintptr_t o) { return irix_fstatvfs(fd, o); }
void *irix_readdir64(struct idir *d) { return irix_readdir(d); }
void *irix_readdir64_r(struct idir *d, void *e, void **res)
{
    unsigned char *p = irix_readdir(d);
    if (p) { memcpy(e, p, 18 + strlen((char *)p + 18) + 1); sh_clear(e, 18 + strlen((char *)p + 18) + 1); memcpy(&SH(e), &SH(p), 3); }
    if (res) STP(res, p ? (uintptr_t)e : 0);
    return 0;
}
int irix_alphasort(const void *const *a, const void *const *b)
{
    lift_tag t;
    return strcmp((char *)(uintptr_t)LDP(a, &t) + 18, (char *)(uintptr_t)LDP(b, &t) + 18);
}
int irix_scandir(const char *p, void ***out, int (*sel)(void *), int (*cmp)(const void *, const void *))
{
    struct idir *d = irix_opendir(p);
    uintptr_t *v = 0;
    int n = 0, cap = 0;
    unsigned char *e;
    if (!d) return -1;
    while ((e = irix_readdir(d))) {
        size_t len = 18 + strlen((char *)e + 18) + 1;
        void *c;
        if (sel && !sel(e)) continue;
        if (n == cap) v = realloc(v, (size_t)(cap = cap ? 2 * cap : 64) * sizeof *v);
        c = irix_malloc((len + 7) & ~(size_t)7);
        v[n++] = (uintptr_t)irix_memcpy(c, e, len);
    }
    irix_closedir(d);
    if (cmp && n) qsort(v, (size_t)n, sizeof *v, cmp);
    STP(out, (uintptr_t)(v ? v : malloc(8)));
    return n;
}

/* ---- limits, sysinfo, prctl, poll ------------------------------------------------------------------------------------ */
static const int rl_map[] = { RLIMIT_CPU, RLIMIT_FSIZE, RLIMIT_DATA, RLIMIT_STACK, RLIMIT_CORE, RLIMIT_NOFILE, RLIMIT_AS, RLIMIT_RSS, RLIMIT_NPROC };
#define RL_INF 0x7fffffffffffffffull
int irix_getrlimit(int w, uintptr_t o)                                /* rlim_t has 64 bits in N32 and N64 */
{
    struct rlimit64 l;
    int r;
    if (w < 0 || w > 8) { errno = EINVAL; r = -1; } else r = getrlimit64(rl_map[w], &l);
    SETERR();
    if (r) return r;
    ST8(o, l.rlim_cur == RLIM64_INFINITY ? RL_INF : l.rlim_cur, 0);
    ST8(o + 8, l.rlim_max == RLIM64_INFINITY ? RL_INF : l.rlim_max, 0);
    return 0;
}
int irix_setrlimit(int w, uintptr_t o)
{
    struct rlimit64 l;
    lift_tag t;
    int r;
    if (w < 0 || w > 8) { errno = EINVAL; SETERR(); return -1; }
    l.rlim_cur = LD8(o, &t); l.rlim_max = LD8(o + 8, &t);
    if (l.rlim_cur >= RL_INF - 2) l.rlim_cur = RLIM64_INFINITY;
    if (l.rlim_max >= RL_INF - 2) l.rlim_max = RLIM64_INFINITY;
    r = setrlimit64(rl_map[w], &l);
    SETERR();
    return r;
}
int irix_getrlimit64(int w, uintptr_t o) { return irix_getrlimit(w, o); }
int irix_setrlimit64(int w, uintptr_t o) { return irix_setrlimit(w, o); }
long irix_sysinfo(int c, char *b, long n)
{
    struct utsname u;
    char id[24];
    const char *s;
    uname(&u);
    snprintf(id, sizeof id, "%lu", (unsigned long)(uint32_t)gethostid());
    s = c == 1 ? u.sysname : c == 2 ? u.nodename : c == 3 ? u.release : c == 4 ? u.version : c == 5 || c == 6 ? u.machine
        : c == 7 ? id : c == 8 ? "sgi" : c == 9 ? "" : c == 10 ? "/etc/inittab" : 0;
    if (!s) { errno = EINVAL; SETERR(); return -1; }
    if (b && n > 0) { snprintf(b, (size_t)n, "%s", s); textout(b); }
    return (long)strlen(s) + 1;
}
long irix_prctl(int op, ...)                                          /* the kernel first; answers for one that has no share groups */
{
    va_list a;
    uintptr_t v, w;
    long r;
    va_start(a, op); v = va_arg(a, uintptr_t); w = va_arg(a, uintptr_t); va_end(a);
    r = syscall(IRIX_NR_prctl, (long)op, (long)v, (long)w, 0L, 0L, 0L);
    if (r != -1 || errno != ENOSYS) { SETERR(); return r; }
    errno = 0;
    switch (op) {
    case 1: return sysconf(_SC_CHILD_MAX);                            /* PR_MAXPROCS */
    case 3: return (long)v;                                           /* PR_SETSTACKSIZE */
    case 4: return 8 << 20;                                           /* PR_GETSTACKSIZE: see the stack of n32 programs */
    case 5: return sysconf(_SC_NPROCESSORS_ONLN);                     /* PR_MAXPPROCS */
    case 12: { int r = prctl(PR_SET_PDEATHSIG, SIGHUP); SETERR(); return r; }                   /* PR_TERMCHILD */
    case 2: case 6: case 8: case 9: case 13: case 14: case 15: case 18: return 0;               /* share groups: there are none */
    case 22: return 1;                                                /* PR_LASTSHEXIT */
    }
    errno = EINVAL;
    SETERR();
    return -1;
}
int irix_poll(uintptr_t f, unsigned long n, int ms)                   /* the event bits agree up to POLLNVAL */
{
    struct pollfd *h = malloc((n + 1) * sizeof *h);
    unsigned long k;
    lift_tag t;
    int r;
    for (k = 0; k < n; k++) { h[k].fd = (int)LD4(f + 8 * k, &t); h[k].events = (short)LD2(f + 8 * k + 4, &t); h[k].revents = 0; }
    r = poll(h, n, ms);
    SETERR();
    if (r >= 0) for (k = 0; k < n; k++) ST2(f + 8 * k + 6, (uint16_t)h[k].revents, 0);
    free(h);
    return r;
}
int irix_sigpause(int i) { sigset_t s; int r; sigprocmask(SIG_BLOCK, 0, &s); sigdelset(&s, sig_host(i)); r = sigsuspend(&s); SETERR(); return r; }
static int bsdmask(int how, uint32_t m)
{
    sigset_t s, o;
    int n;
    uint32_t r = 0;
    sigemptyset(&s);
    for (n = 1; n <= 32; n++) if (m >> (n - 1) & 1 && sig_host(n) > 0) sigaddset(&s, sig_host(n));
    sigprocmask(how, &s, &o);
    for (n = 1; n <= 32; n++) if (sig_host(n) > 0 && sigismember(&o, sig_host(n)) == 1) r |= 1u << (n - 1);
    return (int)r;
}
int irix_sigblock(int m) { return bsdmask(SIG_BLOCK, (uint32_t)m); }
int irix_sigsetmask(int m) { return bsdmask(SIG_SETMASK, (uint32_t)m); }
