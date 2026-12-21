/* LD_PRELOAD guard for lifted 32-bit programs: network calls may only go to 127.0.0.0/8 (and local sockets); the rest fails and is reported */
extern void *dlsym(void *, const char *); extern int dprintf(int, const char *, ...); extern int *__errno_location(void);
#define NEXT ((void *)-1l)
static int bad(const char *w, const unsigned char *a)
{
    unsigned short f;
    if (!a) return 0;
    f = *(const unsigned short *)a;
    if (f == 0 || f == 1) return 0;                       /* unspecified, AF_UNIX */
    if (f == 2 && (a[4] == 127 || !(a[4] | a[5] | a[6] | a[7]))) return 0;
    if (f == 2) dprintf(2, "NETGUARD: %s to %d.%d.%d.%d port %d blocked\n", w, a[4], a[5], a[6], a[7], a[2] << 8 | a[3]);
    else dprintf(2, "NETGUARD: %s with family %d blocked\n", w, f);
    *__errno_location() = 101;
    return 1;
}
int connect(int s, void *a, unsigned n) { int (*p)(int, void *, unsigned) = dlsym(NEXT, "connect"); return bad("connect", a) ? -1 : p(s, a, n); }
int sendto(int s, void *b, unsigned l, int f, void *a, unsigned n) { int (*p)(int, void *, unsigned, int, void *, unsigned) = dlsym(NEXT, "sendto"); return bad("sendto", a) ? -1 : p(s, b, l, f, a, n); }
int sendmsg(int s, void **m, int f) { int (*p)(int, void *, int) = dlsym(NEXT, "sendmsg"); return bad("sendmsg", m[0]) ? -1 : p(s, m, f); }
extern int unsetenv(const char *);
__attribute__((constructor)) static void once(void) { unsetenv("LD_PRELOAD"); }      /* not for the programs it starts */
