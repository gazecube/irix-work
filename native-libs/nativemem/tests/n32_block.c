/* blockproc: the count, a member that sleeps itself, one that another stops, wake-ups that come first */
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <time.h>
extern int sproc(void *, unsigned, uintptr_t), irix_getpid(void), blockproc(int), unblockproc(int), setblockproccnt(int, int);
static volatile int rounds, spin, stop; static double cpu(void) { struct timespec t; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static void sleeper(void) { while (!stop) { blockproc(irix_getpid()); rounds++; } }
static void runner(void) { while (!stop) { spin++; usleep(100); } }
int main(void)
{
    int bad = 0, a, b, k, v; double c;
#define T(x) do { int v_ = !!(x); bad |= !v_; printf("%-4s %s\n", v_ ? "ok" : "BAD", #x); } while (0)
    T(unblockproc(getpid()) == 0 && blockproc(getpid()) == 0);                       /* the wake-up came first: no sleep */
    a = sproc(sleeper, 127, 0); usleep(50000); T(rounds == 0);
    c = cpu(); usleep(200000); T(cpu() - c < .02);
    for (k = 1; k <= 50; k++) { unblockproc(a); for (v = 0; rounds < k && v < 1000; v++) usleep(100); } T(rounds == 50);
    unblockproc(a); unblockproc(a); unblockproc(a); usleep(50000); T(rounds == 53);
    b = sproc(runner, 127, 0); usleep(50000); T(spin > 5);
    T(blockproc(b) == 0); usleep(50000); v = spin; usleep(100000); T(spin == v);
    T(unblockproc(b) == 0); usleep(50000); T(spin > v);
    blockproc(b); blockproc(b); setblockproccnt(b, 0); usleep(20000); v = spin; usleep(50000); T(spin > v);
    T(blockproc(1) == -1);
    stop = 1; unblockproc(a); usleep(50000); return bad;
}
