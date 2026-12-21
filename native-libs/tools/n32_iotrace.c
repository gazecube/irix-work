/* LD_PRELOAD probe: socket and exec traffic of a 32-bit program, short and printable */
extern void *dlsym(void *, const char *); extern int dprintf(int, const char *, ...); extern int getpid(void); extern int *__errno_location(void);
#define NEXT ((void *)-1l)
static int sock[256];
static void show(const char *w, int fd, const unsigned char *b, int n)
{
    char o[420]; int i, k = 0; static const char hx[] = "0123456789abcdef";
    if (fd < 0 || fd > 255 || !sock[fd]) return;
    for (i = 0; i < n && i < 100; i++) if (b[i] >= 32 && b[i] < 127) o[k++] = b[i]; else { o[k++] = '\\'; o[k++] = hx[b[i] >> 4]; o[k++] = hx[b[i] & 15]; }
    o[k] = 0;
    dprintf(2, "IO[%d] %s fd %d = %d: %s\n", getpid(), w, fd, n, o);
}
long read(int fd, void *b, unsigned long n) { long (*p)(int, void *, unsigned long) = dlsym(NEXT, "read"); long r = p(fd, b, n); show("read", fd, b, r); return r; }
long write(int fd, const void *b, unsigned long n) { long (*p)(int, const void *, unsigned long) = dlsym(NEXT, "write"); long r = p(fd, b, n); if (fd != 2) show("write", fd, b, r); return r; }
int connect(int s, void *a, unsigned n)
{
    int (*p)(int, void *, unsigned) = dlsym(NEXT, "connect"); int r, e; const unsigned char *u = a; unsigned short f = *(unsigned short *)a;
    if (f == 2 && u[4] != 127) { dprintf(2, "IO blocked: connect to %d.%d.%d.%d\n", u[4], u[5], u[6], u[7]); *__errno_location() = 101; return -1; }
    r = p(s, a, n); e = *__errno_location();
    if (f == 1) { if (!(u[2] == 0 || (u[2] == '/' && u[6] == '.' && u[7] == 'X'))) { dprintf(2, "IO[%d] connect fd %d unix %s = %d errno %d\n", getpid(), s, u + 2, r, r ? e : 0); if (s < 256) sock[s] = 1; } }
    else { dprintf(2, "IO[%d] connect fd %d port %d = %d errno %d\n", getpid(), s, u[2] << 8 | u[3], r, r ? e : 0); if (s < 256) sock[s] = 1; }
    *__errno_location() = e;
    return r;
}
int sendto(int s, void *b, unsigned l, int f, void *a, unsigned n) { int (*p)(int, void *, unsigned, int, void *, unsigned) = dlsym(NEXT, "sendto"); const unsigned char *u = a; if (u && *(unsigned short *)a == 2 && u[4] != 127) { dprintf(2, "IO blocked: sendto %d.%d.%d.%d\n", u[4], u[5], u[6], u[7]); *__errno_location() = 101; return -1; } return p(s, b, l, f, a, n); }
int execvp(const char *f, char **v) { int (*p)(const char *, char **) = dlsym(NEXT, "execvp"); dprintf(2, "IO[%d] execvp %s %s %s\n", getpid(), f, v[1] ? v[1] : "", v[1] && v[2] ? v[2] : ""); return p(f, v); }
int execv(const char *f, char **v) { int (*p)(const char *, char **) = dlsym(NEXT, "execv"); dprintf(2, "IO[%d] execv %s %s %s\n", getpid(), f, v[1] ? v[1] : "", v[1] && v[2] ? v[2] : ""); return p(f, v); }
int execve(const char *f, char **v, char **e) { int (*p)(const char *, char **, char **) = dlsym(NEXT, "execve"); dprintf(2, "IO[%d] execve %s %s %s\n", getpid(), f, v[1] ? v[1] : "", v[1] && v[2] ? v[2] : ""); return p(f, v, e); }
