#include <unistd.h>
/* brk32 PID NAME:0xOFFSET ... : breakpoints at file offsets of the main program (addresses from nm); logs hits with the first stack words.  Detaches after 8 s */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <errno.h>
#include <sys/ptrace.h>
#include <sys/wait.h>
#include <sys/user.h>
static struct { char n[60]; unsigned a; long o; } b[60];
static int stopreq; static void al(int s) { stopreq = 1; }
static int xmapped(int p, unsigned long a)                          /* is there executable memory at a? */
{
    char f[64], l[400], m[8]; unsigned long long x, y; int r = 0; FILE *h; snprintf(f, 64, "/proc/%d/maps", p); h = fopen(f, "r");
    while (h && fgets(l, 400, h)) if (sscanf(l, "%llx-%llx %7s", &x, &y, m) == 3 && a >= x && a < y) r = m[2] == 'x';
    if (h) fclose(h); return r;
}
int main(int c, char **v)
{
    int p, i, n = 0, st, launch = v[1][0] == '/'; char f[64], l[300]; unsigned long long base = 0; FILE *h; struct user_regs_struct r; struct sigaction sa = {0};
    if (launch) { char *w[4] = { v[1], "-name", "winterm", 0 }; if (getenv("BRK_NOARGS")) w[1] = 0; if (!(p = fork())) { ptrace(PTRACE_TRACEME, 0, 0, 0); execv(v[1], w); _exit(1); } waitpid(p, &st, 0); }
    else p = atoi(v[1]);
    snprintf(f, 64, "/proc/%d/maps", p); h = fopen(f, "r"); fgets(l, 300, h); sscanf(l, "%llx", &base);
    if (!launch) { if (ptrace(PTRACE_ATTACH, p, 0, 0)) { perror("attach"); return 1; } waitpid(p, &st, 0); }
    if (launch) for (i = 2; i < c; i++) { char *q = strchr(v[i], ':');           /* libraries at fixed addresses: wait until they are there */
        if (q[1] == '=') while (!xmapped(p, strtoul(q + 2, 0, 16))) { ptrace(PTRACE_SYSCALL, p, 0, 0); waitpid(p, &st, 0); if (!WIFSTOPPED(st)) return 1; } }
    for (i = 2; i < c; i++, n++) { char *q = strchr(v[i], ':'); snprintf(b[n].n, 60, "%.*s", (int)(q - v[i]), v[i]); b[n].a = q[1] == '=' ? strtoul(q + 2, 0, 16) : base + strtoul(q + 1, 0, 16);
        b[n].o = ptrace(PTRACE_PEEKTEXT, p, (long)b[n].a, 0); ptrace(PTRACE_POKETEXT, p, (long)b[n].a, (b[n].o & ~0xffl) | 0xcc); }
    sa.sa_handler = al; sigaction(SIGALRM, &sa, 0); alarm(getenv("BRK_SECS") ? atoi(getenv("BRK_SECS")) : 4);
    ptrace(PTRACE_CONT, p, 0, 0);
    while (!stopreq) {
        int s;
        if (waitpid(p, &st, 0) < 0) continue;
        if (WIFEXITED(st) || WIFSIGNALED(st)) { printf("ended %#x\n", st); return 0; }
        s = WSTOPSIG(st);
        if (s != SIGTRAP) { ptrace(PTRACE_CONT, p, 0, s); continue; }
        ptrace(PTRACE_GETREGS, p, 0, &r); r.rip--;
        for (i = 0; i < n && b[i].a != (unsigned)r.rip; i++);
        if (i == n) { ptrace(PTRACE_CONT, p, 0, 0); continue; }
        printf("%s(", b[i].n); { int k; for (k = 0; k < 4; k++) printf("%x ", (unsigned)ptrace(PTRACE_PEEKDATA, p, r.rsp + 4 + 8 * k, 0)); } { unsigned a4 = (unsigned)ptrace(PTRACE_PEEKDATA, p, r.rsp + 4 + 24, 0); int k; char t[25] = ""; errno = 0; for (k = 0; k < 3; k++) { long q = ptrace(PTRACE_PEEKDATA, p, (long)a4 + 8 * k, 0); memcpy(t + 8 * k, &q, 8); } printf(") 4th=\"%s\" this:", t); { unsigned a0 = (unsigned)ptrace(PTRACE_PEEKDATA, p, r.rsp + 4 + 8 * (getenv("BRK_ARG") ? atoi(getenv("BRK_ARG")) : 0), 0); for (k = 0; k < 8; k++) printf(" %x", (unsigned)ptrace(PTRACE_PEEKDATA, p, (long)a0 + 4 * k, 0)); printf("\n"); } } fflush(stdout);
        ptrace(PTRACE_SETREGS, p, 0, &r); ptrace(PTRACE_POKETEXT, p, (long)b[i].a, b[i].o);
        ptrace(PTRACE_SINGLESTEP, p, 0, 0); waitpid(p, &st, 0);
        ptrace(PTRACE_POKETEXT, p, (long)b[i].a, (b[i].o & ~0xffl) | 0xcc);
        ptrace(PTRACE_CONT, p, 0, 0);
    }
    kill(p, SIGSTOP); waitpid(p, &st, 0);
    for (i = 0; i < n; i++) ptrace(PTRACE_POKETEXT, p, (long)b[i].a, b[i].o);
    if (launch) kill(p, SIGKILL); else ptrace(PTRACE_DETACH, p, 0, 0); return 0;
}
