/* where32 PID : stop a 32-bit process, print ip and a stack scan of code addresses (file+offset), let it go on */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ptrace.h>
#include <sys/wait.h>
#include <sys/user.h>
struct m { unsigned long long a, b, o; int x; char f[200]; } m[400]; int nm;
static int pr(unsigned v) { int i; for (i = 0; i < nm; i++) if (m[i].x && v >= m[i].a && v < m[i].b) { char *p = strrchr(m[i].f, '/'); printf("%s+0x%llx\n", p ? p : m[i].f, v - m[i].a + m[i].o); return 1; } return 0; }
int main(int c, char **v)
{
    int p = atoi(v[1]), st, i, n = 0; char f[64], l[400]; struct user_regs_struct r; FILE *h;
    snprintf(f, 64, "/proc/%d/maps", p); h = fopen(f, "r");
    while (fgets(l, 400, h) && nm < 400) { char pm[8]; m[nm].f[0] = 0; sscanf(l, "%llx-%llx %7s %llx %*s %*s %199s", &m[nm].a, &m[nm].b, pm, &m[nm].o, m[nm].f); m[nm].x = pm[2] == 'x'; nm++; }
    if (ptrace(PTRACE_ATTACH, p, 0, 0)) { perror("attach"); return 1; }
    waitpid(p, &st, __WALL);
    ptrace(PTRACE_GETREGS, p, 0, &r);
    printf("ax %#llx orig_ax %lld ip ", r.rax, (long long)r.orig_rax); if (!pr(r.rip)) printf("%#llx\n", r.rip);
    for (i = 0; i < 4000 && n < 34; i++) { unsigned w = ptrace(PTRACE_PEEKDATA, p, r.rsp + 4 * i, 0); n += pr(w); }
    ptrace(PTRACE_DETACH, p, 0, 0); return 0;
}
