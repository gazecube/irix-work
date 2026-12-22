#define _GNU_SOURCE
/* What SGI's Bourne shell expects of IRIX's libc and Linux does not have.  The shell itself is unchanged but for setenv,
 * which is a function of its own there. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <errno.h>
#include "compat/pfmt.h"

/* The shell grows its stack of strings by writing past the end of its memory and moving the break in the SIGSEGV handler.
 * It has a break of its own here, so that this does not meet the C library's malloc. */
#define ROOM (256ul << 20)
#define PAGE 4096ul
void *sh_sbrk(long incr)
{
    static char *base, *top;
    char *old, *a, *b;
    if (!base) {
        base = top = mmap(0, ROOM, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (base == MAP_FAILED) { base = 0; return (void *)-1; }
    }
    old = top;
    if (top + incr < base || top + incr > base + ROOM) { errno = ENOMEM; return (void *)-1; }
    a = (char *)(((unsigned long)old + PAGE - 1) & ~(PAGE - 1));
    b = (char *)(((unsigned long)old + incr + PAGE - 1) & ~(PAGE - 1));
    if (b > a && mprotect(a, b - a, PROT_READ | PROT_WRITE)) return (void *)-1;
    if (b < a) { madvise(b, a - b, MADV_DONTNEED); mprotect(b, a - b, PROT_NONE); }
    top += incr;
    return old;
}
char *gettxt(const char *id, const char *text) { (void)id; return (char *)text; }
static char label[64];
int setlabel(const char *l) { snprintf(label, sizeof label, "%s", l ? l : ""); return 0; }
const char *setcat(const char *c) { return c; }
int pfmt(FILE *f, long flags, const char *fmt, ...)
{
    static const char *sev[] = { "ERROR", "HALT", "WARNING", "INFO" };
    va_list ap;
    int n = 0, s = flags & 0xff;
    if (!(flags & MM_NOSTD)) {
        if (label[0]) n += fprintf(f, "%s: ", label);
        if (flags & MM_ACTION) n += fprintf(f, "TO FIX: ");
        else if (s < 4) n += fprintf(f, "%s: ", sev[s]);
    }
    if (fmt) {
        if (*fmt == ':') { const char *t = fmt + 1 + strspn(fmt + 1, "0123456789"); if (*t == ':') fmt = t + 1; }
        va_start(ap, fmt); n += vfprintf(f, fmt, ap); va_end(ap);
    }
    fflush(f);
    return n;
}
#include <unistd.h>
extern char **environ;
char ***sh_envp(void) { return &environ; }
#include <signal.h>
#include <stdlib.h>
#include <wchar.h>
#include <wctype.h>
int _sp;
int _sys_nsig = 32;
char *_sys_siglist[] = { "Signal 0", "Hangup", "Interrupt", "Quit", "Illegal instruction", "Trace/BPT trap", "Abort", "Bus error", "Floating point exception",
    "Killed", "User signal 1", "Segmentation fault", "User signal 2", "Broken pipe", "Alarm clock", "Terminated", "Stack fault", "Child status changed", "Continued",
    "Stopped (signal)", "Stopped (user)", "Stopped (tty input)", "Stopped (tty output)", "Urgent socket condition", "Cputime limit exceeded", "Filesize limit exceeded",
    "Virtual timer expired", "Profiling timer expired", "Window size changed", "Pollable event", "Power fail", "Bad system call" };       /* Linux's numbers */
const char *__gtxt(const char *cat, int id, const char *text) { (void)cat; (void)id; return (char *)text; }
int sig2str(int n, char *to) { const char *s = n > 0 && n < 32 ? sigabbrev_np(n) : n ? 0 : "EXIT"; if (!s) return -1; strcpy(to, s); return 0; }
int str2sig(const char *s, int *n)
{
    char *e, b[32];
    long v = strtol(s, &e, 10);
    int i;
    if (*s && !*e) { if (v < 0 || v > 31) return -1; *n = (int)v; return 0; }
    for (i = 0; i < 32; i++) if (!sig2str(i, b) && !strcmp(b, s)) { *n = i; return 0; }
    return !strcmp(s, "CLD") ? (*n = SIGCHLD, 0) : -1;
}
int wisprint(wchar_t c) { return iswprint((wint_t)c); }
/* the next character out of a function that gives bytes; a byte too many goes back through *peek; its length, negative if it is none */
int mbftowc(char *s, wchar_t *w, int (*get)(void), int *peek)
{
    mbstate_t st;
    int n = 0, c;
    memset(&st, 0, sizeof st);
    for (;;) {
        size_t r;
        if (*peek) { c = *peek & 0xff; *peek = 0; } else c = get();
        if (c <= 0) { if (n) *peek = c; return n ? -n : 0; }
        s[n++] = (char)c;
        r = mbrtowc(w, s + n - 1, 1, &st);
        if (r == (size_t)-1) return -n;
        if (r != (size_t)-2) return n;
    }
}
/* waitpid with WNOWAIT, which only waitid has here */
#include <sys/wait.h>
pid_t sh_waitpid(pid_t pid, int *st, int opt)
{
    siginfo_t i;
    if (!(opt & WNOWAIT)) return waitpid(pid, st, opt);
    i.si_pid = 0;
    if (waitid(pid > 0 ? P_PID : pid == -1 ? P_ALL : P_PGID, pid > 0 ? pid : pid == -1 ? 0 : pid ? -pid : getpgrp(), &i,
               WEXITED | WNOWAIT | (opt & WNOHANG) | (opt & WUNTRACED ? WSTOPPED : 0) | (opt & WCONTINUED))) return -1;
    if (i.si_pid && st)
        *st = i.si_code == CLD_EXITED ? (i.si_status & 0xff) << 8 : i.si_code == CLD_KILLED ? i.si_status : i.si_code == CLD_DUMPED ? i.si_status | 0x80 :
              i.si_code == CLD_CONTINUED ? 0xffff : i.si_status << 8 | 0x7f;
    return i.si_pid;
}
