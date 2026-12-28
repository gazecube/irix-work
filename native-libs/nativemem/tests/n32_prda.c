/* the PRDA: every member of a share group has its own, getpid and its number agree, and a lock that remembers its owner there holds */
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/wait.h>
#include "../../../irix-re/recomp/tools/lift64_mem.h"
extern int sproc(void *, unsigned, uintptr_t), irix_getpid(void);
extern int (*_lock)(int *), (*_ulock)(int *);
#define MEMBERS 4
#define ROUNDS 20000
#define PID (*(volatile int *)(prda() + 0xe00))
static uintptr_t __attribute__((noinline)) prda(void) { lift_tag t; uint32_t u; uintptr_t p = lift_prda(); u = LD4(p + 0xe00, &t); return u == *(int *)(p + 0xe00) ? p : 0; }
static volatile int pids[MEMBERS], mine[MEMBERS], done, owner, depth, count, wrong;
static int lock;
static void take(void) { int me = PID; if (owner == me) { depth++; return; } _lock(&lock); owner = me; depth = 1; }
static void give(void) { if (--depth == 0) { owner = 0; _ulock(&lock); } }
static void member(uintptr_t n)
{
    volatile unsigned *own = (volatile unsigned *)(prda() + 0xf80);
    int i;
    pids[n] = PID; mine[n] = irix_getpid(); *own = 100 + n;
    for (i = 0; i < ROUNDS; i++) { int c; take(); take(); c = count; if (!(i & 255)) usleep(1); count = c + 1; give(); give(); if (*own != 100 + n) wrong++; }
    if (n == 0) { int s = -1, p = fork(); if (!p) _exit(PID == getpid() && irix_getpid() == getpid() ? 7 : 8); waitpid(p, &s, 0); if (!WIFEXITED(s) || WEXITSTATUS(s) != 7) wrong++; }
    __sync_fetch_and_add(&done, 1);
}
int main(void)
{
    int i, r[MEMBERS], bad = 0;
#define T(x) do { int v_ = !!(x); bad |= !v_; printf("%-4s %s\n", v_ ? "ok" : "BAD", #x); } while (0)
    T(PID == getpid() && irix_getpid() == getpid());
    for (i = 0; i < MEMBERS; i++) r[i] = sproc(member, 127, i);
    for (i = 0; i < 2000 && done < MEMBERS; i++) usleep(5000);
    T(done == MEMBERS);
    for (i = 0; i < MEMBERS; i++) T(pids[i] == r[i] && mine[i] == r[i] && r[i] != getpid());
    T(wrong == 0); T(count == MEMBERS * ROUNDS);
    return bad;
}
