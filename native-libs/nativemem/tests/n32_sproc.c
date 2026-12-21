/* sproc: shared memory, semaphores between the members, exit of one member */
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
extern int sproc(void *, unsigned, uintptr_t), uspsema(void *), usvsema(void *);
extern void *usinit(const char *), *usnewsema(void *, int), irix_exit(int);
static void *a, *go, *done;
static int sum, low;
static void member(uintptr_t arg) { int x; low = (uintptr_t)&x < 0x80000000u; for (;;) { uspsema(go); if (sum >= 40) { usvsema(done); irix_exit(3); } sum += (int)arg; usvsema(done); } }
int main(void)
{
    int k, p, bad = 0;
#define T(x) do { int v_ = !!(x); bad |= !v_; printf("%-4s %s\n", v_ ? "ok" : "BAD", #x); } while (0)
    a = usinit("/tmp/arena"); go = usnewsema(a, 0); done = usnewsema(a, 0);
    p = sproc(member, 127, 10); T(p > 0 && p != getpid());
    for (k = 0; k < 4; k++) { usvsema(go); uspsema(done); }
    T(sum == 40); T(low);
    usvsema(go); uspsema(done); usleep(50000); T(1 && "the program goes on after the member's exit");
    return bad;
}
