/* Terminals: IRIX's ioctl numbers and termio(s) structures (included by irixlibc64.c).
 * Stand-in until the kernel answers these itself (irix-on-gentoo, IRIX personality step 5).  The old numbers
 * (0x5401 ...) are Linux numbers with another structure, so a process that is not marked IRIX needs this in any case.
 *
 * old termios: iflag oflag cflag lflag cc[23]; new termios: ... lflag ospeed ispeed cc[23]; termio: a c_line byte before cc */
#include <stdarg.h>
#include <sys/ioctl.h>
#include <termios.h>

static const struct { speed_t b; uint32_t baud; } t_speed[] = {     /* the index is IRIX's CBAUD code up to 15 */
    {B0,0},{B50,50},{B75,75},{B110,110},{B134,134},{B150,150},{B200,200},{B300,300},{B600,600},{B1200,1200},{B1800,1800},
    {B2400,2400},{B4800,4800},{B9600,9600},{B19200,19200},{B38400,38400},{B57600,57600},{B115200,115200},{B230400,230400},{B460800,460800} };
#define NSPEED (sizeof t_speed / sizeof *t_speed)
/* c_cc: IRIX slot -> Linux slot (4 and 5 are VEOF/VEOL, or VMIN/VTIME without ICANON) */
static const signed char t_cc[16] = { VINTR, VQUIT, VERASE, VKILL, VEOF, VEOL, VEOL2, VSWTC, VSTART, VSTOP, VSUSP, -1, VREPRINT, VDISCARD, VWERASE, VLNEXT };
#define T_LSAME 07377u                    /* ISIG..NOFLSH, ECHOCTL ECHOPRT ECHOKE have the same values */
#define T_CSAME 0007760u                  /* CSIZE..CLOCAL */

static void term_out(uintptr_t o, const struct termios *h, int isnew, int line)
{
    uint32_t c = (uint32_t)h->c_cflag & T_CSAME, l = (uint32_t)h->c_lflag & T_LSAME;
    unsigned k, sp = 15, cc = (isnew ? 24 : 16) + (line ? 1 : 0);
    speed_t s = cfgetospeed(h);
    for (k = 0; k < NSPEED; k++) if (t_speed[k].b == s) sp = k;
    if (h->c_lflag & IEXTEN) l |= 0400;
    if (h->c_lflag & TOSTOP) l |= 0100000;
    if (h->c_lflag & FLUSHO) l |= 0020000;
    if (h->c_lflag & PENDIN) l |= 0040000;
    if (h->c_cflag & CRTSCTS) c |= 010000000;
    sh_clear((void *)o, cc + 23);
    memset((void *)o, 0, cc + 23);
    ST4(o, (uint32_t)h->c_iflag & 037777u, 0);
    ST4(o + 4, (uint32_t)h->c_oflag & 0177777u, 0);
    ST4(o + 8, c | (sp < 15 ? sp : 15), 0);
    ST4(o + 12, l, 0);
    if (isnew) { ST4(o + 16, t_speed[sp].baud, 0); ST4(o + 20, t_speed[sp].baud, 0); }
    for (k = 0; k < 16; k++) if (t_cc[k] >= 0) ST1(o + cc + k, h->c_cc[(int)t_cc[k]]);
    if (!(h->c_lflag & ICANON)) { ST1(o + cc + 4, h->c_cc[VMIN]); ST1(o + cc + 5, h->c_cc[VTIME]); }
}
static void term_in(struct termios *h, uintptr_t o, int isnew, int line)    /* h holds the present state */
{
    lift_tag t;
    uint32_t c = LD4(o + 8, &t), l = LD4(o + 12, &t);
    unsigned k, sp = c & 15, cc = (isnew ? 24 : 16) + (line ? 1 : 0);
    if (isnew) { uint32_t b = LD4(o + 16, &t); for (k = 0; k < NSPEED; k++) if (t_speed[k].baud == b) sp = k; }
    h->c_iflag = (h->c_iflag & ~037777u) | (LD4(o, &t) & 037777u);          /* (IUTF8 stays as it is) */
    h->c_oflag = LD4(o + 4, &t) & 0177777u;
    h->c_cflag = (h->c_cflag & ~(tcflag_t)(T_CSAME | CRTSCTS)) | (c & T_CSAME) | (c & 010000000 ? CRTSCTS : 0);
    h->c_lflag = (l & T_LSAME) | (l & 0400 ? IEXTEN : 0) | (l & 0100000 ? TOSTOP : 0) | (l & 0020000 ? FLUSHO : 0) | (l & 0040000 ? PENDIN : 0);
    cfsetospeed(h, t_speed[sp].b); cfsetispeed(h, t_speed[sp].b);
    for (k = 0; k < 16; k++) {
        if (t_cc[k] < 0 || ((k == 4 || k == 5) && !(l & ICANON))) continue;
        h->c_cc[(int)t_cc[k]] = LD1(o + cc + k);
    }
    if (!(l & ICANON)) { h->c_cc[VMIN] = LD1(o + cc + 4); h->c_cc[VTIME] = LD1(o + cc + 5); }
}
static int term_get(int fd, uintptr_t a, int isnew, int line)
{
    struct termios h;
    if (tcgetattr(fd, &h)) { SETERR(); return -1; }
    term_out(a, &h, isnew, line);
    return 0;
}
static int term_set(int fd, int when, uintptr_t a, int isnew, int line)
{
    struct termios h;
    int r = tcgetattr(fd, &h);
    if (!r) { term_in(&h, a, isnew, line); r = tcsetattr(fd, when, &h); }
    SETERR();
    return r;
}
static const int t_when[3] = { TCSANOW, TCSADRAIN, TCSAFLUSH };

/* TIOCCONS: IRIX lets the owner of the console have it, Linux only root.  A small helper has that right (tools/become-console.c).  The program
 * must not see a SIGCHLD for it, which it would take for the end of its own shell. */
static int become_console(int fd)
{
    static const char *const helper = "/usr/local/sbin/become-console";
    sigset_t chld, old, was;
    struct timespec none = { 0, 0 };
    int st = 0, r = EPERM;
    pid_t p;
    if (access(helper, X_OK)) return EPERM;
    sigemptyset(&chld); sigaddset(&chld, SIGCHLD);
    sigprocmask(SIG_BLOCK, &chld, &old);
    sigpending(&was);
    p = fork();
    if (!p) {
        char *const v[] = { (char *)helper, 0 }, *const e[] = { 0 };
        sigprocmask(SIG_SETMASK, &old, 0);
        if (dup2(fd, 0) == 0) execve(helper, v, e);
        _exit(EPERM);
    }
    if (p > 0) {
        while (waitpid(p, &st, 0) < 0 && errno == EINTR) ;
        r = WIFEXITED(st) ? WEXITSTATUS(st) : EPERM;
        if (!sigismember(&was, SIGCHLD)) sigtimedwait(&chld, 0, &none);  /* ours; one that waited before stays */
    }
    sigprocmask(SIG_SETMASK, &old, 0);
    return r;
}
int irix_ioctl(int fd, int req, ...)
{
    va_list ap;
    uintptr_t a;
    unsigned q = (unsigned)req, n = q & 0xff;
    unsigned long hreq = (unsigned)req;
    int r;
    va_start(ap, req); a = va_arg(ap, uintptr_t); va_end(ap);
    if ((q & ~0xffu) == 0x7100) return proc_ioctl(fd, n, a);    /* 'q': <sys/procfs.h> */
    if ((q & ~0xffu) == 0x5400) {                               /* 'T' */
        if (n == 1 || n == 201) return term_get(fd, a, n == 201, 1);
        if (n >= 2 && n <= 4) return term_set(fd, t_when[n - 2], a, 0, 1);
        if (n >= 202 && n <= 204) return term_set(fd, t_when[n - 202], a, 1, 1);
        if (n == 13 || n == 213) return term_get(fd, a, n == 213, 0);
        if (n >= 14 && n <= 16) return term_set(fd, t_when[n - 14], a, 0, 0);
        if (n >= 214 && n <= 216) return term_set(fd, t_when[n - 214], a, 1, 0);
        switch (n) {
        case 5: hreq = TCSBRK; break;
        case 6: hreq = TCXONC; break;
        case 7: hreq = TCFLSH; break;
        case 112: hreq = TIOCPKT; break;
        case 113: hreq = TIOCNOTTY; break;
        case 114: hreq = TIOCSTI; break;
        }
    } else if (q == 0x4004730a || q == 0x4004667f) {            /* SIOCNREAD, FIONREAD: how many bytes are there to read?  IRIS GL asks so for events */
        int left = 0;
        r = ioctl(fd, FIONREAD, &left);
        SETERR();
        if (!r && !left && irix_fd_waiting && irix_fd_waiting(fd)) left = 32;      /* read already, see irix_select: an event's size */
        if (!r) ST4(a, left, 0);
        return r;
    } else if (q == 0x40087468 || q == 0x5468) {                /* window size: four shorts, the same on both sides */
        struct winsize w;
        r = ioctl(fd, TIOCGWINSZ, &w);
        SETERR();
        if (!r) { ST2(a, w.ws_row, 0); ST2(a + 2, w.ws_col, 0); ST2(a + 4, w.ws_xpixel, 0); ST2(a + 6, w.ws_ypixel, 0); }
        return r;
    } else if (q == 0x80087467 || q == 0x5467) {
        struct winsize w;
        lift_tag t;
        w.ws_row = LD2(a, &t); w.ws_col = LD2(a + 2, &t); w.ws_xpixel = LD2(a + 4, &t); w.ws_ypixel = LD2(a + 6, &t);
        r = ioctl(fd, TIOCSWINSZ, &w);
        SETERR();
        return r;
    } else switch (q) {
        case 0x80047476: hreq = TIOCSPGRP; break;
        case 0x40047477: hreq = TIOCGPGRP; break;
        case 0x80047478: hreq = TIOCCONS; break;
        case 0x7416: hreq = TIOCGSID; break;
        case 0x740d: hreq = TIOCEXCL; break;
        case 0x740e: hreq = TIOCNXCL; break;
        case 0x747b: hreq = TIOCSBRK; break;
        case 0x747a: hreq = TIOCCBRK; break;
        case 0x7473: hreq = TIOCOUTQ; break;
        case 0x4004667f: hreq = FIONREAD; break;
        case 0x8004667e: hreq = FIONBIO; break;
        case 0x8004667d: hreq = FIOASYNC; break;
        case 0x20006601: hreq = FIOCLEX; break;
        case 0x20006602: hreq = FIONCLEX; break;
    }
    r = ioctl(fd, hreq, (void *)a);
    if (r < 0 && hreq == TIOCCONS && (errno == EPERM || errno == EINVAL)) { errno = become_console(fd); if (!errno) r = 0; }
    SETERR();
    return r;
}
int irix_tcgetattr(int fd, void *t) { return term_get(fd, (uintptr_t)t, 0, 0); }
int __new_tcgetattr(int fd, void *t) { return term_get(fd, (uintptr_t)t, 1, 0); }
/* TCSANOW ... are IRIX's ioctl numbers there: TCSETS, TCSETSW, TCSETSF, old or new */
static int t_act(int act) { unsigned n = (unsigned)act & 0xff; return n >= 214 && n <= 216 ? t_when[n - 214] : n >= 14 && n <= 16 ? t_when[n - 14] : -1; }
static int t_setattr(int fd, int act, void *t, int isnew)
{
    int w = t_act(act);
    if (w < 0) { errno = EINVAL; SETERR(); return -1; }
    return term_set(fd, w, (uintptr_t)t, isnew, 0);
}
int irix_tcsetattr(int fd, int act, void *t) { return t_setattr(fd, act, t, 0); }
int __new_tcsetattr(int fd, int act, void *t) { return t_setattr(fd, act, t, 1); }
uint32_t irix_cfgetospeed(void *p) { lift_tag t; return LD4((uintptr_t)p + 8, &t) & 15; }
uint32_t irix_cfgetispeed(void *p) { return irix_cfgetospeed(p); }
int irix_cfsetospeed(void *p, uint32_t s) { lift_tag t; ST4((uintptr_t)p + 8, (LD4((uintptr_t)p + 8, &t) & ~15u) | (s & 15), 0); return 0; }
int irix_cfsetispeed(void *p, uint32_t s) { (void)p; (void)s; return 0; }
uint32_t __new_cfgetospeed(void *p) { lift_tag t; return LD4((uintptr_t)p + 16, &t); }
uint32_t __new_cfgetispeed(void *p) { lift_tag t; return LD4((uintptr_t)p + 20, &t); }
int __new_cfsetospeed(void *p, uint32_t s) { ST4((uintptr_t)p + 16, s, 0); return 0; }
int __new_cfsetispeed(void *p, uint32_t s) { ST4((uintptr_t)p + 20, s, 0); return 0; }
