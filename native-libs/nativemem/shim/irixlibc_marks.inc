/* Linux functions that write into the program's memory and know nothing of the marks (lift64_mem.h).  Memory that a program cleared or
 * held numbers in is marked as numbers; text that such a function puts there would be read back word by word turned round ("1naj--0" for
 * "1-jan-0"), and a number in one half of a cleared cell from the other half.  Text goes through memory of our own and is moved with its
 * marks; a place for a number is made one beforehand. */
static void sh_num(void *p, int w)
{
    uintptr_t a = (uintptr_t)p;
    lift_tag t;
    if (!p || !sh_ready || (a & (uintptr_t)(w - 1))) return;
    if (w == 8) ST8(a, LD8(a, &t), 0);
    else if (w == 4) ST4(a, LD4(a, &t), 0);
    else if (w == 2) ST2(a, LD2(a, &t), 0);
}
typedef int scan_go(void *from, const char *fmt, va_list ap);
static int scan_marks(scan_go *go, void *from, const char *fmt, va_list in)
{
    enum { MOST = 60 };
    struct { char *text; void *to; long n; int item; } t[MOST];
    struct { long double v; void *to; } q[8];
    void *arg[MOST];
    const char *f = fmt;
    char *mine = malloc(2 * strlen(fmt) + 1), *o = mine;
    int nt = 0, na = 0, nq = 0, items = 0, i, r, e;
    va_list out;
    if (!mine) return -1;
    while (*f) {
        const char *b = f, *mod;
        int skip = 0, h = 0, l = 0, big = 0, text;
        long width = 0;
        if (*f != '%') { *o++ = *f++; continue; }
        if (*++f == '%') { *o++ = '%'; *o++ = *f++; continue; }
        if (*f == '*') { skip = 1; f++; }
        while (*f >= '0' && *f <= '9') width = width * 10 + *f++ - '0';
        for (mod = f; *f && strchr("hlLqjzt", *f); f++) { h += *f == 'h'; l += *f == 'l' || *f == 'j'; big |= *f == 'L' || *f == 'q'; }
        if (!*f) { while (b < f) *o++ = *b++; break; }
        text = !l && strchr("sc[", *f) != 0;
        *o++ = *b++;
        if (text && !skip && *f != 'c') {                          /* glibc makes the room; not for %5c, that is done here.  %79[ -> %79m[ */
            while (b < mod) *o++ = *b++;
            *o++ = 'm';
        }
        if (*f == '[') { const char *s = f + 1; if (*s == '^') s++; if (*s == ']') s++; while (*s && *s != ']') s++; f = s; }
        if (*f) f++;
        while (b < f) *o++ = *b++;
        if (skip) continue;
        if (na >= MOST || nt >= MOST) break;
        {
            void *p = va_arg(in, void *);
            char c = text ? 's' : f[-1];
            if (text) {
                t[nt].to = p; t[nt].n = *mod == 'c' ? width ? width : 1 : -1; t[nt].item = items;
                t[nt].text = t[nt].n > 0 ? calloc(1, (size_t)t[nt].n) : 0;
                arg[na++] = t[nt].n > 0 ? (void *)t[nt].text : (void *)&t[nt].text;
                nt++;
            }
            else if (strchr("eEfFgGaA", c) && big && nq < 8) { q[nq].v = 0; q[nq].to = p; arg[na++] = &q[nq++].v; }      /* long double: a pair of doubles */
            else { sh_num(p, strchr("eEfFgGaA", c) ? l ? 8 : 4 : big || l > 1 ? 8 : h ? 2 : 4); arg[na++] = p; }
            items += c != 'n';
        }
    }
    *o = 0;
    for (i = 0; i < nq; i++) { double d; memcpy(&d, q[i].to, 8); q[i].v = d; }
#if ILP32
    *(void ***)&out = arg;
#else
    va_build(&out, (char *)arg);
#endif
    r = go(from, mine, out);
    e = errno;
    for (i = 0; i < nt; i++) if (t[i].text) {
        if (t[i].item < r) lm_move(t[i].to, t[i].text, t[i].n > 0 ? (size_t)t[i].n : strlen(t[i].text) + 1);
        free(t[i].text);
    }
    for (i = 0; i < nq; i++) { double d = (double)q[i].v, k = (double)(q[i].v - d); uint64_t w; memcpy(&w, &d, 8); ST8((uintptr_t)q[i].to, w, 0); memcpy(&w, &k, 8); ST8((uintptr_t)q[i].to + 8, w, 0); }
    free(mine);
    errno = e;
    return r;
}
static int scan_string(void *s, const char *fmt, va_list ap) { return vsscanf(s, fmt, ap); }
static int scan_file(void *f, const char *fmt, va_list ap) { return vfscanf(f, fmt, ap); }
int irix_sscanf(const char *s, const char *fmt, ...) { va_list ap; int r; va_start(ap, fmt); r = scan_marks(scan_string, (void *)s, fmt, ap); va_end(ap); return r; }
int irix_vsscanf(const char *s, const char *fmt, uintptr_t iap) { VA(fmt, 1); return scan_marks(scan_string, (void *)s, fmt, ap); }
int irix_scanf(const char *fmt, ...) { va_list ap; int r; va_start(ap, fmt); r = scan_marks(scan_file, stdin, fmt, ap); va_end(ap); return r; }

static char *give_text(char *to, const char *text, size_t n) { lm_move(to, text, n); return to; }
time_t irix_time(time_t *t) { sh_num(t, sizeof *t); return time(t); }
long irix_times(int *t) { extern clock_t times(void *); int i; if (t) for (i = 0; i < 4; i++) sh_num(t + i, 4); return times(t); }
double irix_frexp(double x, int *e) { sh_num(e, 4); return __builtin_frexp(x, e); }
double irix_modf(double x, double *whole) { sh_num(whole, 8); return __builtin_modf(x, whole); }
int irix_getgroups(int n, gid_t *g) { int i; for (i = 0; i < n && i < 1024; i++) sh_num(g + i, 4); return getgroups(n, g); }
int irix_getdomainname(char *d, int n) { char b[256] = ""; size_t k; if (getdomainname(b, sizeof b - 1)) return -1; k = strlen(b) + 1; if (n > 0) give_text(d, b, k < (size_t)n ? k : (size_t)n); return 0; }
size_t irix_mbstowcs(wchar_t *d, const char *s, size_t n) { size_t i, k = d ? strlen(s) + 1 : 0; for (i = 0; i < n && i < k; i++) sh_num(d + i, 4); return mbstowcs(d, s, n); }
int irix_mbtowc(wchar_t *d, const char *s, size_t n) { sh_num(d, 4); return mbtowc(d, s, n); }
int irix_wctomb(char *d, wchar_t c) { char b[32]; int r = wctomb(d ? b : 0, c); if (d && r > 0) give_text(d, b, (size_t)r); return r; }
size_t irix_strxfrm(char *d, const char *s, size_t n)
{
    size_t k = strxfrm(0, s, 0);
    char *b = n ? malloc(k + 1) : 0;
    if (b) { strxfrm(b, s, k + 1); if (k >= n) b[n - 1] = 0; give_text(d, b, k < n ? k + 1 : n); free(b); }
    return k;
}
char *irix_strtok_r(char *s, const char *sep, char **save) { sh_num(save, sizeof *save); return strtok_r(s, sep, save); }
char *irix_cuserid(char *d) { char b[64] = "", *r = cuserid(b); return !d ? cuserid(0) : give_text(d, r ? b : "", r ? strlen(b) + 1 : 1); }
void irix_swab(const void *s, void *d, long n) { char *b = n > 1 ? malloc((size_t)n) : 0; if (b) { swab(s, b, n & ~1l); lm_move(d, b, (size_t)(n & ~1l)); free(b); } }
void *irix_memccpy(void *d, const void *s, int c, size_t n) { const char *e = memchr(s, c, n); lm_move(d, s, e ? (size_t)(e + 1 - (const char *)s) : n); return e ? (char *)d + (e + 1 - (const char *)s) : 0; }

/* sorted by their addresses in a copy, so that every element takes its marks along */
static __thread int (*sort_by)(const void *, const void *);
static int sort_at(const void *a, const void *b) { return sort_by(*(void *const *)a, *(void *const *)b); }
void irix_qsort(void *base, size_t n, size_t w, int (*by)(const void *, const void *))
{
    int (*before)(const void *, const void *) = sort_by;
    char *c, **p;
    size_t i;
    if (n < 2 || !w) return;
    c = memalign(16, n * w + 16);
    p = malloc(n * sizeof *p);
    if (!c || !p) { free(c); free(p); qsort(base, n, w, by); return; }
    c += (uintptr_t)base & 7;                                     /* the marks go by cells of eight bytes */
    lm_move(c, base, n * w);
    for (i = 0; i < n; i++) p[i] = c + i * w;
    sort_by = by;
    qsort(p, n, sizeof *p, sort_at);
    sort_by = before;
    for (i = 0; i < n; i++) lm_move((char *)base + i * w, p[i], w);
    free(c - ((uintptr_t)base & 7));
    free(p);
}
