/* watch32 PROG ADDR(hex, fixed) : run a 32-bit program and stop at every write to the 4 bytes at ADDR (hardware watchpoint) */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <signal.h>
#include <sys/ptrace.h>
#include <sys/wait.h>
#include <sys/user.h>
int main(int c, char **v)
{
    unsigned a = strtoul(v[2], 0, 16), old = 0; int p = fork(), st, set = 0, n = 0; struct user_regs_struct r;
    if (!p) { ptrace(PTRACE_TRACEME, 0, 0, 0); execl(v[1], v[1], (char *)0); _exit(1); }
    waitpid(p, &st, 0);
    while (1) {
        int s = 0;
        if (!set) { errno = 0; long q = ptrace(PTRACE_PEEKDATA, p, (long)a, 0); if (!errno) { ptrace(PTRACE_POKEUSER, p, offsetof(struct user, u_debugreg[0]), (long)a); set = !ptrace(PTRACE_POKEUSER, p, offsetof(struct user, u_debugreg[7]), 0xd0001L); old = q; printf("watching, value %x\n", old); } }
        ptrace(set ? PTRACE_CONT : PTRACE_SYSCALL, p, 0, set && WIFSTOPPED(st) && WSTOPSIG(st) != SIGTRAP ? WSTOPSIG(st) : 0);
        if (waitpid(p, &st, 0) < 0 || !WIFSTOPPED(st)) { printf("ended %#x\n", st); return 0; }
        if (!set) continue;
        s = WSTOPSIG(st); ptrace(PTRACE_GETREGS, p, 0, &r);
        if (s == SIGTRAP) { unsigned q = ptrace(PTRACE_PEEKDATA, p, (long)a, 0); if (q != old) { int k, f = 0; printf("%x -> %x at %llx, stack:", old, q, r.rip); for (k = 0; k < 400 && f < 9; k++) { unsigned w = ptrace(PTRACE_PEEKDATA, p, r.rsp + 4 * k, 0); if (w >= 0x14000000 && w < 0x3e000000) { printf(" %x", w); f++; } } printf("\n"); old = q; if (++n > 12) { kill(p, 9); return 0; } } }
        else { printf("signal %d at %llx, value %x\n", s, r.rip, (unsigned)ptrace(PTRACE_PEEKDATA, p, (long)a, 0)); if (s == SIGSEGV) { kill(p, 9); return 0; } }
        fflush(stdout);
    }
}
