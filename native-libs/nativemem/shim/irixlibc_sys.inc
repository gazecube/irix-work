/* The system-call boundary where IRIX's numbers and structures differ from Linux's (included by irixlibc64.c):
 * open and fcntl flags, wait options and status, signal sets and sigaction, uname, sockets and network addresses.
 * All of it is what the IRIX personality in the kernel answers by itself (irix-on-gentoo); an unmarked process needs it here. */
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/utsname.h>
#include <sys/wait.h>

/* ---- open, fcntl ---------------------------------------------------------------------------------------------- */
static const struct { int i, h; } o_map[] = {
    {0x04, O_NONBLOCK}, {0x80, O_NONBLOCK}, {0x08, O_APPEND}, {0x10, O_SYNC}, {0x20, O_DSYNC}, {0x40, O_RSYNC},
    {0x100, O_CREAT}, {0x200, O_TRUNC}, {0x400, O_EXCL}, {0x800, O_NOCTTY}, {0x8000, O_DIRECT} };
static int o_host(int f)
{
    int h = f & 3;
    unsigned k;
    for (k = 0; k < sizeof o_map / sizeof *o_map; k++) if (f & o_map[k].i) h |= o_map[k].h;
    return h;
}
int irix_open(const char *p, int f, ...)
{
    va_list a;
    int m, r;
    va_start(a, f); m = va_arg(a, int); va_end(a);
    r = open(p, o_host(f) | (ILP32 ? 0x8000 : 0), m);                /* 0x8000: O_LARGEFILE, N32's off_t has 64 bits */
    SETERR();
    return r;
}
int irix_open64(const char *p, int f, ...) { va_list a; int m; va_start(a, f); m = va_arg(a, int); va_end(a); return irix_open(p, f, m); }
int irix_creat(const char *p, int m) { return irix_open(p, 0x301, m); }
struct iflock { short type, whence; int64_t start, len; intptr_t sysid; int pid; };
int irix_fcntl(int fd, int c, ...)
{
    va_list a;
    uintptr_t v;
    int r, get = c == 14 || c == 33;
    va_start(a, c); v = va_arg(a, uintptr_t); va_end(a);
    if (c <= 2) r = fcntl(fd, c, (int)v);
    else if (c == 3) {
        int h = fcntl(fd, F_GETFL);
        r = h < 0 ? h : h & 3;
        if (h >= 0) {
            if (h & O_NONBLOCK) r |= 0x80;
            if (h & O_APPEND) r |= 0x08;
            if ((h & O_SYNC) == O_SYNC) r |= 0x10; else if (h & O_DSYNC) r |= 0x20;
        }
    } else if (c == 4) r = fcntl(fd, F_SETFL, o_host((int)v));
    else if (get || c == 6 || c == 7 || c == 34 || c == 35) {        /* record locks; types 1 2 3 are read, write, unlock */
        struct flock64 l;
        struct iflock *i = (struct iflock *)v;
        lift_tag t;
        memset(&l, 0, sizeof l);
        l.l_type = (short)(LD2((uintptr_t)&i->type, &t) == 1 ? F_RDLCK : LD2((uintptr_t)&i->type, &t) == 2 ? F_WRLCK : F_UNLCK);
        l.l_whence = (short)LD2((uintptr_t)&i->whence, &t);
        l.l_start = (int64_t)LD8((uintptr_t)&i->start, &t);
        l.l_len = (int64_t)LD8((uintptr_t)&i->len, &t);
        r = fcntl(fd, get ? F_GETLK64 : c == 6 || c == 34 ? F_SETLK64 : F_SETLKW64, &l);
        if (get && !r) {
            ST2((uintptr_t)&i->type, l.l_type == F_RDLCK ? 1 : l.l_type == F_WRLCK ? 2 : 3, 0);
            ST4((uintptr_t)&i->pid, (uint32_t)l.l_pid, 0);
        }
    } else if (c == 23) r = fcntl(fd, F_GETOWN);
    else if (c == 24) r = fcntl(fd, F_SETOWN, (int)v);
    else { errno = EINVAL; r = -1; }
    SETERR();
    return r;
}

/* ---- wait: the status has IRIX's signal numbers ---------------------------------------------------------------- */
static int w_opt(int o) { return (o & 0100 ? WNOHANG : 0) | (o & 4 ? WUNTRACED : 0) | (o & 010 ? WCONTINUED : 0); }
static int w_stat(int s)
{
    if (WIFSIGNALED(s)) return sig_h2i(WTERMSIG(s)) | (s & 0200);
    if (WIFSTOPPED(s)) return 0177 | sig_h2i(WSTOPSIG(s)) << 8;
    return s;
}
int irix_waitpid(int pid, int *st, int o)
{
    int s = 0, r = waitpid(pid, &s, w_opt(o));
    SETERR();
    if (r > 0 && st) ST4((uintptr_t)st, (uint32_t)w_stat(s), 0);
    return r;
}
int irix_wait(int *st) { return irix_waitpid(-1, st, 0); }
int irix_wait3(int *st, int o, void *ru) { (void)ru; return irix_waitpid(-1, st, o); }

/* ---- signal sets: four words, bit n-1 for signal n ------------------------------------------------------------- */
#define W32(p, k) ((uintptr_t)(p) + 4u * (unsigned)(k))
int irix_sigemptyset(uint32_t *s) { int k; for (k = 0; k < 4; k++) ST4(W32(s, k), 0, 0); return 0; }
int irix_sigfillset(uint32_t *s) { int k; for (k = 0; k < 4; k++) ST4(W32(s, k), k < 2 ? 0xffffffffu : 0, 0); return 0; }
static int ss_bad(int n) { if (n >= 1 && n <= 64) return 0; errno = EINVAL; SETERR(); return 1; }
int irix_sigaddset(uint32_t *s, int n) { lift_tag t; if (ss_bad(n)) return -1; n--; ST4(W32(s, n / 32), LD4(W32(s, n / 32), &t) | 1u << n % 32, 0); return 0; }
int irix_sigdelset(uint32_t *s, int n) { lift_tag t; if (ss_bad(n)) return -1; n--; ST4(W32(s, n / 32), LD4(W32(s, n / 32), &t) & ~(1u << n % 32), 0); return 0; }
int irix_sigismember(const uint32_t *s, int n) { lift_tag t; if (ss_bad(n)) return -1; n--; return LD4(W32(s, n / 32), &t) >> n % 32 & 1; }
static void ss_in(sigset_t *h, const uint32_t *s)
{
    int n;
    sigemptyset(h);
    for (n = 1; n <= 64; n++) if (irix_sigismember(s, n) && sig_host(n) > 0) sigaddset(h, sig_host(n));
}
static void ss_out(uint32_t *s, const sigset_t *h)
{
    int n;
    irix_sigemptyset(s);
    for (n = 1; n <= 64; n++) if (sig_host(n) > 0 && sigismember(h, sig_host(n)) == 1) irix_sigaddset(s, n);
}
int irix_sigprocmask(int how, const uint32_t *set, uint32_t *old)       /* SIG_BLOCK 1, UNBLOCK 2, SETMASK 3 (SETMASK32 256) */
{
    sigset_t n, o;
    int r;
    if (set) ss_in(&n, set);
    r = sigprocmask(how == 1 ? SIG_BLOCK : how == 2 ? SIG_UNBLOCK : SIG_SETMASK, set ? &n : 0, &o);
    SETERR();
    if (!r && old) ss_out(old, &o);
    return r;
}
int irix_sigpending(uint32_t *s) { sigset_t h; int r = sigpending(&h); SETERR(); if (!r) ss_out(s, &h); return r; }
int irix_sigsuspend(const uint32_t *s) { sigset_t h; int r; ss_in(&h, s); r = sigsuspend(&h); SETERR(); return r; }
struct isigaction { int flags; void (*fn)(int); uint32_t mask[4]; int resv[2]; };
int irix_sigaction(int i, const struct isigaction *n, struct isigaction *o)
{
    int h = sig_host(i), r;
    struct sigaction a, old;
    void (*prev)(int) = h > 0 ? sig_prog[h] : 0;
    void (*fn)(int) = 0;
    lift_tag t;
    if (h <= 0) { errno = EINVAL; SETERR(); return -1; }
    if (n) {
        int f = (int)LD4((uintptr_t)&n->flags, &t);
        fn = (void (*)(int))(uintptr_t)LDP(&n->fn, &t);
        memset(&a, 0, sizeof a);
        ss_in(&a.sa_mask, n->mask);
        a.sa_flags = (f & 1 ? SA_ONSTACK : 0) | (f & 2 ? SA_RESETHAND : 0) | (f & 4 ? SA_RESTART : 0) | (f & 0x10 ? SA_NODEFER : 0)
            | (f & 0x10000 ? SA_NOCLDWAIT : 0) | (f & 0x20000 ? SA_NOCLDSTOP : 0);
        a.sa_handler = (uintptr_t)fn == 0 ? SIG_DFL : (uintptr_t)fn <= 2 ? SIG_IGN : sig_relay;
        if (a.sa_handler == sig_relay) sig_prog[h] = fn;             /* before the signal can come */
    }
    r = sigaction(h, n ? &a : 0, &old);
    SETERR();
    if (r) { sig_prog[h] = prev; return r; }
    if (o) {
        int f = old.sa_flags;
        ST4((uintptr_t)&o->flags, (uint32_t)((f & SA_ONSTACK ? 1 : 0) | (f & SA_RESETHAND ? 2 : 0) | (f & SA_RESTART ? 4 : 0) | (f & SA_NODEFER ? 0x10 : 0)
            | (f & SA_NOCLDWAIT ? 0x10000 : 0) | (f & SA_NOCLDSTOP ? 0x20000 : 0)), 0);
        STP(&o->fn, (uintptr_t)(old.sa_handler == SIG_IGN ? (void (*)(int))1L : old.sa_handler == sig_relay ? prev : 0));
        ss_out(o->mask, &old.sa_mask);
    }
    return 0;
}

int irix_uname(char *u)                                              /* five names of 257 bytes */
{
    struct utsname h;
    int r = uname(&h);
    SETERR();
    if (r) return r;
    sh_clear(u, 5 * 257);
    memset(u, 0, 5 * 257);
    strcpy(u, h.sysname); strcpy(u + 257, h.nodename); strcpy(u + 514, h.release); strcpy(u + 771, h.version); strcpy(u + 1028, h.machine);
    return 0;
}

/* ---- sockets ----------------------------------------------------------------------------------------------------
 * IRIX is big-endian: its htons and htonl do nothing and are compiled away, so lifted code keeps ports and addresses as
 * plain numbers.  Everything that hands one across is converted here, both ways: 7f000001 must not go out as 1.0.0.127. */
static socklen_t sa_in(struct sockaddr_storage *h, uintptr_t a, socklen_t n)
{
    lift_tag t;
    memset(h, 0, sizeof *h);
    if (!a || n < 2 || n > sizeof *h) return n;
    h->ss_family = LD2(a, &t);
    if (h->ss_family == AF_INET && n >= 8) {
        struct sockaddr_in *i = (void *)h;
        i->sin_port = htons((uint16_t)LD2(a + 2, &t));
        i->sin_addr.s_addr = htonl(LD4(a + 4, &t));
        return sizeof *i;
    }
    { socklen_t k; for (k = 2; k < n; k++) ((char *)h)[k] = (char)LD1(a + k); }
    return n;
}
static void sa_out(uintptr_t a, int *len, const struct sockaddr_storage *h, socklen_t hn)
{
    lift_tag t;
    unsigned n, k;
    if (!a || !len) return;
    n = LD4((uintptr_t)len, &t);
    if (h->ss_family == AF_INET && n >= 8) {
        const struct sockaddr_in *i = (const void *)h;
        ST2(a, AF_INET, 0); ST2(a + 2, ntohs(i->sin_port), 0); ST4(a + 4, ntohl(i->sin_addr.s_addr), 0);
        if (n >= 16) { ST4(a + 8, 0, 0); ST4(a + 12, 0, 0); }
    } else if (hn >= 2 && n >= 2) {
        ST2(a, h->ss_family, 0);
        for (k = 2; k < hn && k < n; k++) ST1(a + k, ((const uint8_t *)h)[k]);
    }
    ST4((uintptr_t)len, hn, 0);
}
static int st_host(int t) { return t == 1 ? SOCK_DGRAM : t == 2 ? SOCK_STREAM : t == 4 ? SOCK_RAW : t == 5 ? SOCK_RDM : t == 6 ? SOCK_SEQPACKET : t; }
int irix_socket(int d, int t, int p) { int r = socket(d, st_host(t), p); SETERR(); return r; }
int irix_socketpair(int d, int t, int p, int *v) { int h[2], r = socketpair(d, st_host(t), p, h); SETERR(); if (!r) { ST4(W32(v, 0), (uint32_t)h[0], 0); ST4(W32(v, 1), (uint32_t)h[1], 0); } return r; }
int irix_connect(int s, uintptr_t a, int n) { struct sockaddr_storage h; socklen_t l = sa_in(&h, a, (socklen_t)n); int r = connect(s, (void *)&h, l); SETERR(); return r; }
/* a port below 1024; the address, the port with it, comes back in IRIX's form (mediad registers it with the port mapper as it is) */
int irix_bindresvport(int s, uintptr_t a)
{
    struct sockaddr_storage h;
    socklen_t l = sizeof(struct sockaddr_in);
    int r;
    if (a) sa_in(&h, a, 16);
    r = bindresvport(s, a ? (struct sockaddr_in *)&h : NULL);
    SETERR();
    if (!r && a) { int n = 16; l = sizeof h; if (!getsockname(s, (struct sockaddr *)&h, &l)) sa_out(a, &n, &h, l); }
    return r;
}
int irix_bind(int s, uintptr_t a, int n) { struct sockaddr_storage h; socklen_t l = sa_in(&h, a, (socklen_t)n); int r = bind(s, (void *)&h, l); SETERR(); return r; }
#define NAMECALL(f) int irix_##f(int s, uintptr_t a, int *n) { struct sockaddr_storage h; socklen_t l = sizeof h; int r; memset(&h, 0, sizeof h); r = f(s, (void *)&h, &l); SETERR(); if (r >= 0) sa_out(a, n, &h, l); return r; }
NAMECALL(accept) NAMECALL(getsockname) NAMECALL(getpeername)
static int msg_host(int f) { return (f & 7) | (f & 0x40 ? MSG_WAITALL : 0) | (f & 0x80 ? MSG_DONTWAIT : 0); }
long irix_send(int s, const void *b, size_t n, int f) { void *c; long r = send(s, lm_wire(b, n, &c), n, msg_host(f)); SETERR(); free(c); return r; }
long irix_recv(int s, void *b, size_t n, int f) { long r = recv(s, b, n, msg_host(f)); SETERR(); if (r > 0) lm_raw(b, r); return r; }
long irix_sendto(int s, const void *b, size_t n, int f, uintptr_t a, int al)
{
    struct sockaddr_storage h;
    socklen_t l = a ? sa_in(&h, a, (socklen_t)al) : 0;
    void *c;
    long r = sendto(s, lm_wire(b, n, &c), n, msg_host(f), a ? (void *)&h : 0, l);
    SETERR();
    free(c);
    return r;
}
long irix_recvfrom(int s, void *b, size_t n, int f, uintptr_t a, int *al)
{
    struct sockaddr_storage h;
    socklen_t l = sizeof h;
    long r;
    memset(&h, 0, sizeof h);
    r = recvfrom(s, b, n, msg_host(f), (void *)&h, &l);
    SETERR();
    if (r > 0) lm_raw(b, r);
    if (r >= 0) sa_out(a, al, &h, l);
    return r;
}
/* messages in parts: IRIX's struct msghdr (name, its length, the parts, their number, and descriptors as a plain list: the "access rights") */
#define MSGP(m, k) LDP((uintptr_t)(m) + (k) * 2 * sizeof(long), &g_)
#define MSGI(m, k) ((int)LD4((uintptr_t)(m) + ((k) * 2 + 1) * sizeof(long), &g_))
long irix_sendmsg(int s, const void *m, int f)
{
    struct sockaddr_storage h;
    struct msghdr o = { 0 };
    struct iovec v;
    union { struct cmsghdr h; char room[CMSG_SPACE(64 * sizeof(int))]; } c;
    lift_tag g_;
    uintptr_t name = MSGP(m, 0), parts = MSGP(m, 1), rights = MSGP(m, 2);
    int n = MSGI(m, 1), k, fds = rights ? MSGI(m, 2) / 4 : 0, e;
    size_t all = 0, at = 0;
    char *b;
    long r;
    for (k = 0; k < n; k++) all += LDP(parts + (2 * k + 1) * sizeof(long), &g_);
    if (n < 0 || fds < 0 || fds > 64) { errno = EMSGSIZE; SETERR(); return -1; }
    if (!(b = malloc(all + 1))) { SETERR(); return -1; }
    for (k = 0; k < n; k++) {
        size_t len = LDP(parts + (2 * k + 1) * sizeof(long), &g_);
        void *w;
        memcpy(b + at, lm_wire((void *)(uintptr_t)LDP(parts + 2 * k * sizeof(long), &g_), len, &w), len);
        free(w);
        at += len;
    }
    v.iov_base = b; v.iov_len = all;
    o.msg_iov = &v; o.msg_iovlen = 1;
    if (name) { o.msg_namelen = sa_in(&h, name, (socklen_t)MSGI(m, 0)); o.msg_name = &h; }
    if (fds) {
        memset(&c, 0, sizeof c);
        o.msg_control = &c; o.msg_controllen = CMSG_SPACE(fds * sizeof(int));
        c.h.cmsg_level = SOL_SOCKET; c.h.cmsg_type = SCM_RIGHTS; c.h.cmsg_len = CMSG_LEN(fds * sizeof(int));
        for (k = 0; k < fds; k++) ((int *)CMSG_DATA(&c.h))[k] = (int)LD4(rights + 4 * k, &g_);
    }
    r = sendmsg(s, &o, msg_host(f));
    e = errno; free(b); errno = r < 0 ? e : 0;
    SETERR();
    return r;
}
long irix_recvmsg(int s, void *m, int f)
{
    struct sockaddr_storage h;
    struct msghdr o = { 0 };
    struct iovec v[64];
    union { struct cmsghdr h; char room[CMSG_SPACE(64 * sizeof(int))]; } c;
    struct cmsghdr *q;
    lift_tag g_;
    uintptr_t name = MSGP(m, 0), parts = MSGP(m, 1), rights = MSGP(m, 2);
    int n = MSGI(m, 1), k, room = rights ? MSGI(m, 2) / 4 : 0, got = 0;
    long r, left;
    if (n < 0 || n > 64) { errno = EMSGSIZE; SETERR(); return -1; }
    for (k = 0; k < n; k++) { v[k].iov_base = (void *)(uintptr_t)LDP(parts + 2 * k * sizeof(long), &g_); v[k].iov_len = LDP(parts + (2 * k + 1) * sizeof(long), &g_); }
    memset(&h, 0, sizeof h);
    o.msg_iov = v; o.msg_iovlen = n;
    if (name) { o.msg_name = &h; o.msg_namelen = sizeof h; }
    if (room) { o.msg_control = &c; o.msg_controllen = sizeof c; }
    r = recvmsg(s, &o, msg_host(f));
    SETERR();
    if (r < 0) return r;
    for (k = 0, left = r; k < n && left > 0; k++) { size_t len = (size_t)left < v[k].iov_len ? (size_t)left : v[k].iov_len; lm_raw(v[k].iov_base, len); left -= (long)len; }
    if (name) sa_out(name, (int *)((uintptr_t)m + sizeof(long)), &h, o.msg_namelen);
    for (q = room ? CMSG_FIRSTHDR(&o) : 0; q; q = CMSG_NXTHDR(&o, q))
        if (q->cmsg_level == SOL_SOCKET && q->cmsg_type == SCM_RIGHTS)
            for (k = 0; k < (int)((q->cmsg_len - CMSG_LEN(0)) / sizeof(int)); k++) {
                int d = ((int *)CMSG_DATA(q))[k];
                if (got < room) ST4(rights + 4 * got++, (uint32_t)d, 0); else close(d);
            }
    ST4((uintptr_t)m + 5 * sizeof(long), (uint32_t)(4 * got), 0);
    return r;
}
static int so_host(int o)
{
    switch (o) {
    case 0x01: return SO_DEBUG; case 0x02: return SO_ACCEPTCONN; case 0x04: return SO_REUSEADDR; case 0x08: return SO_KEEPALIVE;
    case 0x10: return SO_DONTROUTE; case 0x20: return SO_BROADCAST; case 0x80: return SO_LINGER; case 0x100: return SO_OOBINLINE;
    case 0x200: return SO_REUSEPORT; case 0x1001: return SO_SNDBUF; case 0x1002: return SO_RCVBUF; case 0x1003: return SO_SNDLOWAT;
    case 0x1004: return SO_RCVLOWAT; case 0x1005: return SO_SNDTIMEO; case 0x1006: return SO_RCVTIMEO; case 0x1007: return SO_ERROR;
    case 0x1008: return SO_TYPE;
    }
    return -1;
}
int irix_setsockopt(int s, int lv, int o, const void *v, int n)
{
    int r, k, w[2] = {0, 0};
    lift_tag t;
    if (lv == 0xffff && (lv = SOL_SOCKET, o = so_host(o)) < 0) { errno = ENOPROTOOPT; SETERR(); return -1; }
    for (k = 0; k < 2 && 4 * k + 4 <= n; k++) w[k] = (int)LD4(W32(v, k), &t);    /* an int, or a pair (linger, a 32-bit timeval) */
    r = setsockopt(s, lv, o, n == 4 || n == 8 ? (void *)w : v, (socklen_t)n);
    SETERR();
    return r;
}
int irix_getsockopt(int s, int lv, int o, void *v, int *n)
{
    lift_tag t;
    int w[16], r, k, err;
    socklen_t l = LD4((uintptr_t)n, &t);
    if (l > sizeof w) l = sizeof w;
    if (lv == 0xffff && (lv = SOL_SOCKET, o = so_host(o)) < 0) { errno = ENOPROTOOPT; SETERR(); return -1; }
    err = lv == SOL_SOCKET && o == SO_TYPE;
    r = getsockopt(s, lv, o, w, &l);
    SETERR();
    if (r) return r;
    if (err) w[0] = w[0] == SOCK_STREAM ? 2 : w[0] == SOCK_DGRAM ? 1 : w[0] == SOCK_RAW ? 4 : w[0];
    for (k = 0; 4 * (k + 1) <= (int)l; k++) ST4(W32(v, k), (uint32_t)w[k], 0);
    ST4((uintptr_t)n, l, 0);
    return 0;
}

/* host and service lookups: addresses and ports as numbers */
static struct hostent *he_out(struct hostent *h)
{
    static __thread struct hostent o;
    static __thread uint32_t a[32];
    static __thread char *l[33];
    int k;
    irix_h_errno = h_errno;
    if (!h) return 0;
    o = *h;
    if (h->h_addrtype == AF_INET) {
        for (k = 0; k < 32 && h->h_addr_list[k]; k++) {
            uint32_t v;
            memcpy(&v, h->h_addr_list[k], 4);
            sh_clear(&a[k], 4);
            a[k] = ntohl(v);
            l[k] = (char *)&a[k];
        }
        l[k] = 0;
        o.h_addr_list = l;
    }
    sh_clear(&o, sizeof o);
    return &o;
}
struct hostent *irix_gethostbyname(const char *n) { return he_out(gethostbyname(n)); }
struct hostent *irix_gethostent(void) { return he_out(gethostent()); }
struct hostent *irix_gethostbyaddr(const void *p, int n, int t)
{
    lift_tag tg;
    uint32_t v;
    if (t != AF_INET || n != 4) return he_out(gethostbyaddr(p, (socklen_t)n, t));
    v = htonl(LD4((uintptr_t)p, &tg));
    return he_out(gethostbyaddr(&v, 4, AF_INET));
}
static struct servent *se_out(struct servent *s)
{
    static __thread struct servent o;
    if (!s) return 0;
    o = *s;
    o.s_port = ntohs((uint16_t)s->s_port);
    sh_clear(&o, sizeof o);
    return &o;
}
struct servent *irix_getservbyname(const char *n, const char *p) { return se_out(getservbyname(n, p)); }
struct servent *irix_getservbyport(int port, const char *p) { return se_out(getservbyport(htons((uint16_t)port), p)); }
struct servent *irix_getservent(void) { return se_out(getservent()); }
uint32_t irix_inet_addr(const char *s) { return ntohl(inet_addr(s)); }
char *irix_inet_ntoa(uint64_t v)                 /* struct in_addr by value: the high half of the register */
{
    struct in_addr a;
    a.s_addr = htonl(v >> 32 ? (uint32_t)(v >> 32) : (uint32_t)v);
    return inet_ntoa(a);
}
int irix_inet_aton(const char *s, uint32_t *o) { struct in_addr a; int r = inet_aton(s, &a); if (r && o) ST4((uintptr_t)o, ntohl(a.s_addr), 0); return r; }
uint32_t irix_inet_makeaddr(uint32_t n, uint32_t h) { struct in_addr a = inet_makeaddr(n, h); return ntohl(a.s_addr); }

/* IRIX's RPC library (built from source, native byte order) called with a lifted sockaddr_in */
extern unsigned short pmap_getport(struct sockaddr_in *, unsigned long, unsigned long, unsigned);
unsigned short irix_pmap_getport(uintptr_t a, unsigned long p, unsigned long v, unsigned pr)
{
    struct sockaddr_storage h;
    sa_in(&h, a, 16);
    return pmap_getport((void *)&h, p, v, pr);
}
void irix_get_myaddress(uintptr_t a)
{
    extern void get_myaddress(struct sockaddr_in *);
    struct sockaddr_storage h;
    int n = 16;
    memset(&h, 0, sizeof h);
    get_myaddress((void *)&h);
    sa_out(a, &n, &h, 16);
}

/* ---- the PRDA ----
 * A page at 0x200000 that the kernel gives every IRIX process: its number and a few more facts (struct prda_sys, <sys/prctl.h>),
 * and room for SGI's libraries behind them.  IRIS GL reads the process number there, libfpe its own part; SGI's image library
 * compares it with the owner of a lock.  Members of a share group are threads here, which cannot have pages of their own at one
 * address: theirs lies elsewhere, and converted code asks lift_prda where. */
#define PRDA_AT 0x200000ul
static __thread uintptr_t prda_own;                                       /* set in a member that sproc made */
uintptr_t lift_prda(void) { return prda_own ? prda_own : PRDA_AT; }
static void prda_pid(void) { *(volatile int *)(lift_prda() + 0xe00) = *(volatile int *)(lift_prda() + 0xe40) = (int)syscall(SYS_gettid); }
pid_t irix_getpid(void) { return prda_own ? *(volatile int *)(prda_own + 0xe00) : getpid(); }     /* a member has a number of its own: the one sproc returned */
static void __attribute__((constructor(101))) prda_init(void)
{
    if (mmap((void *)PRDA_AT, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != (void *)PRDA_AT) return;
    prda_pid();
    pthread_atfork(0, 0, prda_pid);
}

/* ---- XDR --------------------------------------------------------------------------------------------------------------------------
 * SGI's own (irixsrc/rpc.o) puts numbers on the wire and takes them off.  Where they lie in the program they follow the marks: a record of
 * two words that was filled in with one store of eight bytes has them the other way round for native code (mediad was asked for in vain). */
#if __SIZEOF_POINTER__ == 4
#define XDR_OP(x) ({ lift_tag o_; LD4((uintptr_t)(x), &o_); })          /* 0 encode, 1 decode, 2 free */
#define XDR_NUM(name, type, GET, PUT) \
extern int wire_xdr_##name(void *, type *); \
int xdr_##name(void *x, uintptr_t p) { type v = 0; lift_tag t; unsigned op = XDR_OP(x); int r; (void)t; if (!op) v = (type)GET; r = wire_xdr_##name(x, &v); if (r && op == 1) PUT; return r; }
#define XDR4(name, type) XDR_NUM(name, type, LD4(p, &t), ST4(p, (uint32_t)v, 0))
#define XDR2(name, type) XDR_NUM(name, type, LD2(p, &t), ST2(p, (uint16_t)v, 0))
#define XDR1(name, type) XDR_NUM(name, type, LD1(p), ST1(p, (uint8_t)v))
#define XDR8(name, type) XDR_NUM(name, type, LD8(p, &t), ST8(p, (uint64_t)v, 0))
XDR4(int, int) XDR4(u_int, unsigned) XDR4(long, long) XDR4(u_long, unsigned long) XDR4(enum, int) XDR4(bool, int) XDR4(int32, int) XDR4(uint32, unsigned) XDR4(time_t, long)
XDR2(short, short) XDR2(u_short, unsigned short) XDR1(char, char) XDR1(u_char, unsigned char) XDR8(longlong_t, long long) XDR8(u_longlong_t, unsigned long long)
extern int wire_xdr_float(void *, float *), wire_xdr_double(void *, double *), wire_xdr_opaque(void *, char *, unsigned);
extern int wire_xdr_string(void *, char **, unsigned), wire_xdr_bytes(void *, char **, unsigned *, unsigned);
int xdr_float(void *x, uintptr_t p) { union { uint32_t u; float f; } v = { 0 }; lift_tag t; unsigned op = XDR_OP(x); int r; if (!op) v.u = LD4(p, &t); r = wire_xdr_float(x, &v.f); if (r && op == 1) ST4(p, v.u, 0); return r; }
int xdr_double(void *x, uintptr_t p) { union { uint64_t u; double d; } v = { 0 }; lift_tag t; unsigned op = XDR_OP(x); int r; if (!op) v.u = LD8(p, &t); r = wire_xdr_double(x, &v.d); if (r && op == 1) ST8(p, v.u, 0); return r; }
int xdr_opaque(void *x, char *p, unsigned n)
{
    unsigned op = XDR_OP(x);
    void *c = 0;
    int r = wire_xdr_opaque(x, op || !n ? p : (char *)lm_wire(p, n, &c), n);
    if (r && op == 1 && n) lm_raw(p, n);
    free(c);
    return r;
}
int xdr_bytes(void *x, uintptr_t pp, uintptr_t np, unsigned max)         /* the pointer and the length are the program's; so are the bytes */
{
    lift_tag t;
    unsigned op = XDR_OP(x), n = LD4(np, &t);
    char *p = (char *)(uintptr_t)LD4(pp, &t), *q = p;
    void *c = 0;
    int r;
    if (!op && n && n <= max) q = (char *)lm_wire(p, n, &c);
    r = wire_xdr_bytes(x, &q, &n, max);
    if (op) { ST4(pp, (uint32_t)(uintptr_t)q, 0); if (r && op == 1) { ST4(np, n, 0); if (n) lm_raw(q, n); } }
    free(c);
    return r;
}
int xdr_string(void *x, uintptr_t pp, unsigned max)
{
    lift_tag t;
    unsigned op = XDR_OP(x);
    char *p = (char *)(uintptr_t)LD4(pp, &t), *q = p, *c = 0;
    int r;
    if (!op && p) lm_plain(p, lm_strlen(p) + 1, &c), q = c ? c : p;
    r = wire_xdr_string(x, &q, max);
    if (op) { ST4(pp, (uint32_t)(uintptr_t)q, 0); if (r && op == 1 && q) lm_raw(q, strlen(q) + 1); }
    free(c);
    return r;
}
#endif
