/* dbg32 PROG [ARG...] : run until a fatal signal (following neither exec nor fork) and print registers and maps line of the fault */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <errno.h>
#include <unistd.h>
#include <sys/ptrace.h>
#include <sys/wait.h>
#include <sys/user.h>
int main(int c, char **v)
{
    pid_t p = fork(); int st;
    if (!p) { ptrace(PTRACE_TRACEME, 0, 0, 0); execv(v[1], v + 1); _exit(127); }
    waitpid(p, &st, 0);
    ptrace(PTRACE_SETOPTIONS, p, 0, PTRACE_O_TRACEFORK | PTRACE_O_TRACEVFORK | PTRACE_O_EXITKILL);
    ptrace(PTRACE_CONT, p, 0, 0);
    for (;;) {
        pid_t q = waitpid(-1, &st, __WALL); int s;
        if (q < 0) return 0;
        if (WIFEXITED(st) || WIFSIGNALED(st)) { fprintf(stderr, "[%d] ended, status %#x\n", q, st); continue; }
        s = WSTOPSIG(st);
        if (s == SIGTRAP || s == SIGSTOP) { ptrace(PTRACE_CONT, q, 0, 0); continue; }
        if (s == SIGSEGV || s == SIGBUS || s == SIGABRT || s == SIGILL || s == SIGFPE) {
            struct user_regs_struct r; siginfo_t si; char f[64], l[300]; FILE *m;
            ptrace(PTRACE_GETREGS, q, 0, &r); ptrace(PTRACE_GETSIGINFO, q, 0, &si);
            fprintf(stderr, "[%d] signal %d addr %p ip %#llx sp %#llx ax %#llx cx %#llx dx %#llx bx %#llx\n", q, s, si.si_addr, r.rip, r.rsp, r.rax, r.rcx, r.rdx, r.rbx);
            snprintf(f, 64, "/proc/%d/maps", q); m = fopen(f, "r");
            while (m && fgets(l, 300, m)) { unsigned long long a, b; sscanf(l, "%llx-%llx", &a, &b);
                if ((r.rip >= a && r.rip < b) || (r.rsp >= a - 0x20000 && r.rsp < b) || ((unsigned long)si.si_addr >= a && (unsigned long)si.si_addr < b) || ((unsigned)ptrace(PTRACE_PEEKDATA, q, r.rsp, 0) >= a && (unsigned)ptrace(PTRACE_PEEKDATA, q, r.rsp, 0) < b)) fprintf(stderr, "   %s", l); }
            { unsigned long long a = r.rsp; int i; for (i = 0; i < 12; i++) fprintf(stderr, " %08x", (unsigned)(ptrace(PTRACE_PEEKDATA, q, a + 4 * i, 0) & 0xffffffff)); fputc('\n', stderr); }
        }
        ptrace(PTRACE_CONT, q, 0, s);
    }
}
