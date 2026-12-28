/* Smaller parts of IRIX's libc (included by irixlibc64.c): ndbm, lfmt and vpfmt, odds and ends of the desktop libraries. */
#include <sys/file.h>

/* ---- ndbm: a datum is { char *dptr; int dsize }, which N32 passes and returns in one register (lift_n64.py: 'q8').
 * The records are kept in memory and written to NAME.pag at the close, in a layout of our own: the only user is the
 * web browser's cache, which makes its files itself.  A file in IRIX's layout (the X server's colour names) is read, but
 * never written. */
struct dbm_rec { struct dbm_rec *next; int klen, vlen; char *k, *v; };
struct dbm_file { struct dbm_rec *rec, *walk; int dirty, wr, mode, fd; char *path; };
#define DBM_MAGIC "irixdbm1"
static uint64_t datum(const char *p, int n) { return (uint64_t)(uint32_t)(uintptr_t)p << 32 | (uint32_t)n; }
static char *datum_copy(uint64_t d, int *n)
{
    int k;
    char *r;
    *n = (int)(uint32_t)d;
    if (*n < 0) *n = 0;
    r = malloc((size_t)*n + 1);
    for (k = 0; k < *n; k++) r[k] = (char)LD1((uintptr_t)(uint32_t)(d >> 32) + (uintptr_t)k);
    return r;
}
static struct dbm_rec **dbm_at(struct dbm_file *f, const char *k, int n)
{
    struct dbm_rec **r = &f->rec;
    while (*r && ((*r)->klen != n || memcmp((*r)->k, k, (size_t)n))) r = &(*r)->next;
    return r;
}
static void dbm_add(struct dbm_file *f, const char *k, int kn, const char *v, int vn)
{
    struct dbm_rec *r = calloc(1, sizeof *r);
    r->klen = kn; r->vlen = vn;
    r->k = malloc((size_t)kn + 1); r->v = malloc((size_t)vn + 1);
    memcpy(r->k, k, (size_t)kn); memcpy(r->v, v, (size_t)vn);
    r->next = f->rec; f->rec = r;
}
/* IRIX's layout: pages of 1024 bytes, each { short n, offset[n] } big-endian; the items are filled in from the end of the
 * page, a key and its value in turn, and an item reaches from its offset to that of the one before. */
static int dbm_irix(struct dbm_file *f)
{
    unsigned char b[1024];
    int found = 0;
    lseek(f->fd, 0, SEEK_SET);
    while (read(f->fd, b, sizeof b) == (ssize_t)sizeof b) {
        int n = b[0] << 8 | b[1], i, end = sizeof b;
        if (n > 511 || n & 1) return found;
        for (i = 0; i < n; i += 2) {
            int k = b[2 * i + 2] << 8 | b[2 * i + 3], v = b[2 * i + 4] << 8 | b[2 * i + 5];
            if (k > end || v > k || v < 2 * n + 2) return found;
            dbm_add(f, (char *)b + k, end - k, (char *)b + v, k - v);
            end = v; found = 1;
        }
    }
    return found;
}
struct dbm_file *dbm_open(const char *name, int flags, int mode)
{
    struct dbm_file *f = calloc(1, sizeof *f);
    int n[2], fl = o_host(flags);
    char m[8];
    if (asprintf(&f->path, "%s.pag", name) < 0) return 0;
    f->wr = (fl & 3) != O_RDONLY;
    if ((fl & 3) == O_WRONLY) fl = (fl & ~3) | O_RDWR;
    f->fd = open(f->path, fl | O_CLOEXEC, mode);
    if (f->fd < 0) { SETERR(); free(f->path); free(f); return 0; }
    if (read(f->fd, m, 8) == 8 && !memcmp(m, DBM_MAGIC, 8))
        while (read(f->fd, n, 8) == 8 && n[0] >= 0 && n[1] >= 0 && n[0] < 1 << 20 && n[1] < 1 << 20) {
            struct dbm_rec *r = calloc(1, sizeof *r);
            r->klen = n[0]; r->vlen = n[1];
            r->k = malloc((size_t)n[0] + 1); r->v = malloc((size_t)n[1] + 1);
            if (read(f->fd, r->k, (size_t)n[0]) != n[0] || read(f->fd, r->v, (size_t)n[1]) != n[1]) { free(r->k); free(r->v); free(r); break; }
            r->next = f->rec; f->rec = r;
        }
    else if (dbm_irix(f))
        f->wr = 0;
    errno = 0;
    return f;
}
void dbm_close(struct dbm_file *f)
{
    struct dbm_rec *r, *next;
    if (!f) return;
    if (f->dirty && !ftruncate(f->fd, 0) && !lseek(f->fd, 0, SEEK_SET)) {
        FILE *o = fdopen(dup(f->fd), "wb");
        if (o) {
            fwrite(DBM_MAGIC, 1, 8, o);
            for (r = f->rec; r; r = r->next) { int n[2] = { r->klen, r->vlen }; fwrite(n, 4, 2, o); fwrite(r->k, 1, (size_t)r->klen, o); fwrite(r->v, 1, (size_t)r->vlen, o); }
            fclose(o);
        }
    }
    for (r = f->rec; r; r = next) { next = r->next; free(r->k); free(r->v); free(r); }
    close(f->fd); free(f->path); free(f);
    errno = 0;
}
uint64_t dbm_fetch(struct dbm_file *f, uint64_t key)
{
    int n;
    char *k = datum_copy(key, &n);
    struct dbm_rec *r = *dbm_at(f, k, n);
    free(k);
    if (!r) return 0;
    lm_raw(r->v, r->vlen);
    return datum(r->v, r->vlen);
}
int dbm_store(struct dbm_file *f, uint64_t key, uint64_t val, int how)             /* DBM_INSERT 0, DBM_REPLACE 1 */
{
    int n;
    char *k = datum_copy(key, &n);
    struct dbm_rec **at = dbm_at(f, k, n), *r = *at;
    if (!f->wr) { free(k); return -1; }
    if (r && !how) { free(k); return 1; }
    if (!r) { r = *at = calloc(1, sizeof *r); r->k = k; r->klen = n; } else { free(k); free(r->v); }
    r->v = datum_copy(val, &r->vlen);
    f->dirty = 1;
    return 0;
}
int dbm_delete(struct dbm_file *f, uint64_t key)
{
    int n;
    char *k = datum_copy(key, &n);
    struct dbm_rec **at = dbm_at(f, k, n), *r = *at;
    free(k);
    if (!r || !f->wr) return -1;
    if (f->walk == r) f->walk = r->next;
    *at = r->next; free(r->k); free(r->v); free(r);
    f->dirty = 1;
    return 0;
}
uint64_t dbm_nextkey(struct dbm_file *f)
{
    struct dbm_rec *r = f->walk;
    if (!r) return 0;
    f->walk = r->next;
    lm_raw(r->k, r->klen);
    return datum(r->k, r->klen);
}
uint64_t dbm_firstkey(struct dbm_file *f) { f->walk = f->rec; return dbm_nextkey(f); }

/* ---- lfmt, vpfmt: messages with a severity, their text as "catalogue:number:text" -------------------------------- */
static const char *msg_text(const char *f)
{
    const char *c = strchr(f, ':'), *d;
    if (!c) return f;
    for (d = c + 1; *d >= '0' && *d <= '9'; d++);
    return d > c + 1 && *d == ':' ? d + 1 : f;
}
static void msg_head(FILE *h, long flags)
{
    static const char *const sev[] = { "HALT", "ERROR", "WARNING", "INFO" };
    if (!(flags & 0x100) && (flags & 0xff) < 4) fprintf(h, "%s: ", sev[flags & 0xff]);             /* MM_NOSTD */
}
int vpfmt(struct ifile *f, long flags, const char *fmt, uintptr_t iap)
{
    FILE *h = host_of(f);
    const char *t = msg_text(fmt);
    int r;
    msg_head(h, flags);
    { VA(t, 0); r = vfprintf(h, t, ap); }
    sync_flags(f, h);
    return r;
}
int lfmt(struct ifile *f, long flags, const char *fmt, ...)
{
    FILE *h = host_of(f);
    va_list ap;
    int r;
    msg_head(h, flags);
    va_start(ap, fmt);
    r = vfprintf(h, msg_text(fmt), ap);
    va_end(ap);
    sync_flags(f, h);
    return r;
}

int isnumber(int c) { return c >= '0' && c <= '9'; }
int __us_rsthread_malloc;                                             /* threads that share malloc: it always locks here */
long altzone;
static void __attribute__((constructor)) altzone_init(void) { tzset(); altzone = timezone - (daylight ? 3600 : 0); }
const char *sgigetdsoversion(const char *name) { (void)name; return ""; }
/* libwebviewer refers to these, and no library of IRIX 6.5 has them; there the call would end in rld */
NOT_HERE(setCookieVerifier__13CookieManagerSGRCQ2_17VkWebViewerCookie14CookieVerifier)
NOT_HERE(setFileChangedNotifier__13CookieManagerSGRCQ2_17VkWebViewerCookie19FileChangedNotifier)

/* ---- the cache is the hardware's business here; floating-point classes and traps (libfpe) ------------------------ */
int cacheflush(void *a, int n, int which) { (void)a; (void)n; (void)which; return 0; }
int cachectl(void *a, int n, int op) { (void)a; (void)n; (void)op; return 0; }
int __trap_fpe_override;
#include <math.h>
static int fp_class(double d, uint64_t quiet, uint64_t bits)
{
    int neg = signbit(d) != 0;
    switch (fpclassify(d)) {
    case FP_NAN: return bits & quiet ? 1 : 0;                         /* FP_QNAN 1, FP_SNAN 0 */
    case FP_INFINITE: return 2 + neg;
    case FP_NORMAL: return 4 + neg;
    case FP_SUBNORMAL: return 6 + neg;
    }
    return 8 + neg;
}
int fp_class_d(double d) { uint64_t b; memcpy(&b, &d, 8); return fp_class(d, 1ull << 51, b); }
int fp_class_f(float f) { uint32_t b; memcpy(&b, &f, 4); return fpclassify(f) == FP_SUBNORMAL ? 6 + (signbit(f) != 0) : fp_class(f, 1u << 22, b); }

/* where a file is read next, as a call of its own (the GIF, SGI and TIFF readers of libifl use it) */
long tell(int fd) { return irix_lseek(fd, 0, SEEK_CUR); }
/* the parts of an Origin; the kernel says no on every other machine */
int get_num_modules(void) { return (int)syssgi(191 /* SGI_NUM_MODULES */, 0, 0, 0, 0, 0); }
int get_module_info(int index, void *info, size_t size) { return (int)syssgi(192 /* SGI_MODULE_INFO */, index, (long)info, size, 0, 0); }
/* libsaNetwork: what comes after a successful yp_bind, which there is not (irixlibc64.c), and the exports file */
struct timeval _ypserv_timeout = { 5, 0 };
/* shmctl: other numbers and another record (sys/ipc.h, sys/shm.h).  Untranslated, IPC_STAT was Linux's SHM_UNLOCK: "fine", and the X server
 * took every shared block for empty: no picture of any program came through MIT-SHM. */
#include <sys/ipc.h>
#include <sys/shm.h>
int irix_shmctl(int id, int cmd, uintptr_t b)
{
    struct shmid_ds h; int r, w = sizeof(void *) == 8; memset(&h, 0, sizeof h);
    if (cmd == 11 && b) { h.shm_perm.uid = LD4(b, &(lift_tag){0}); h.shm_perm.gid = LD4(b + 4, &(lift_tag){0}); h.shm_perm.mode = LD4(b + 16, &(lift_tag){0}); }
    r = shmctl(id, cmd == 10 ? IPC_RMID : cmd == 11 ? IPC_SET : cmd == 12 ? IPC_STAT : cmd == 3 ? SHM_LOCK : cmd == 4 ? SHM_UNLOCK : -1, &h);
    if (r < 0) { irix_errno = e_irix(errno); errno = 0; return -1; }
    if (cmd == 12 && b) {
        memset((void *)b, 0, w ? 200 : 112); if (!w) for (r = 0; r < 112; r += 4) ST4(b + r, 0, 0);
        ST4(b, h.shm_perm.uid, 0); ST4(b + 4, h.shm_perm.gid, 0); ST4(b + 8, h.shm_perm.cuid, 0); ST4(b + 12, h.shm_perm.cgid, 0); ST4(b + 16, h.shm_perm.mode, 0);
        if (w) { ST4(b + 32, h.shm_perm.__key, 0); ST4(b + 72, h.shm_segsz, 0); ST8(b + 80, h.shm_segsz, 0); ST4(b + 92, h.shm_lpid, 0); ST4(b + 96, h.shm_cpid, 0); ST8(b + 104, h.shm_nattch, 0); ST4(b + 120, h.shm_atime, 0); ST4(b + 136, h.shm_dtime, 0); ST4(b + 152, h.shm_ctime, 0); }
        else { ST4(b + 24, h.shm_perm.__key, 0); ST4(b + 44, h.shm_segsz, 0); ST4(b + 56, h.shm_lpid, 0); ST4(b + 60, h.shm_cpid, 0); ST4(b + 64, h.shm_nattch, 0); ST4(b + 72, h.shm_atime, 0); ST4(b + 80, h.shm_dtime, 0); ST4(b + 88, h.shm_ctime, 0); }
    }
    return 0;
}
/* XDR over a file: glibc's reads its own FILE, and what the program hands over is IRIX's record of one (Xsgi's timing files).
 * glibc keeps the function for old programs only, so it is found by its version. */
void irix_xdrstdio_create(void *x, struct ifile *f, int op)
{
    static void (*real)(void *, FILE *, int);
    if (!real && !(real = dlvsym(RTLD_DEFAULT, "xdrstdio_create", sizeof(void *) == 4 ? "GLIBC_2.0" : "GLIBC_2.2.5"))) abort();
    real(x, host_of(f), op);
}
NOT_HERE(clnt_broadcast) NOT_HERE(xdr_ypdomain_wrap_string) NOT_HERE(xdr_ypreq_nokey) NOT_HERE(xdr_ypresp_master)
NOT_HERE(setexportent) NOT_HERE(getexportent) NOT_HERE(addexportent) NOT_HERE(remexportent) NOT_HERE(endexportent) NOT_HERE(issubdir)
NOT_HERE(_sgi_nl_error)
/* libgen's strcadd and strccpy: copy with C's backslash escapes resolved; strcadd returns the end */
char *strcadd(char *to, const char *f)
{
    static const char esc[] = "abfnrtv", val[] = "\a\b\f\n\r\t\v";
    const char *e;
    int c, k;
    while ((c = *f++)) {
        if (c != '\\') { *to++ = (char)c; continue; }
        if (!(c = *f)) { *to++ = '\\'; break; }
        f++;
        if ((e = strchr(esc, c))) *to++ = val[e - esc];
        else if (c >= '0' && c <= '7') { for (k = 1, c -= '0'; k < 3 && *f >= '0' && *f <= '7'; k++) c = c * 8 + *f++ - '0'; *to++ = (char)c; }
        else *to++ = (char)c;
    }
    *to = 0;
    return to;
}
char *strccpy(char *to, const char *f) { char *s = to; strcadd(to, f); lm_raw(s, (long)strlen(s) + 1); return s; }
