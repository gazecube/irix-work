/* sendmsg and recvmsg with IRIX's message header: parts, a passed descriptor, and the error of a full socket */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/socket.h>
#include "../../../irix-re/recomp/tools/lift64_mem.h"
extern long irix_sendmsg(int, const void *, int), irix_recvmsg(int, void *, int); extern int *__oserror(void);
static uint32_t m[6] __attribute__((aligned(16))), v[4] __attribute__((aligned(16))), rights[2] __attribute__((aligned(16)));
static uint32_t num[4] __attribute__((aligned(16))); static char big[70000];
static void put(uint32_t *a, uint32_t x) { ST4((uintptr_t)a, x, 0); }
static uint32_t get(uint32_t *a) { lift_tag t; return LD4((uintptr_t)a, &t); }
int main(void)
{
    int s[2], bad = 0, k, p[2]; long r; char back[8]; unsigned char raw[16];
#define T(x) do { int v_ = !!(x); bad |= !v_; printf("%-4s %s\n", v_ ? "ok" : "BAD", #x); } while (0)
    socketpair(AF_UNIX, SOCK_STREAM, 0, s); pipe(p);
    put(num, 0x01020304); put(num + 1, 5); put(num + 2, 6);
    put(v, (uintptr_t)num); put(v + 1, 4); put(v + 2, (uintptr_t)(num + 1)); put(v + 3, 8); put(rights, p[1]);
    put(m, 0); put(m + 1, 0); put(m + 2, (uintptr_t)v); put(m + 3, 2); put(m + 4, (uintptr_t)rights); put(m + 5, 4);
    T(irix_sendmsg(s[0], m, 0) == 12); T(recv(s[1], raw, 16, MSG_PEEK) == 12 && !memcmp(raw, "\1\2\3\4\0\0\0\5\0\0\0\6", 12));
    put(num, 0); put(num + 1, 0); put(num + 2, 0); put(rights, 0);
    T(irix_recvmsg(s[1], m, 0) == 12); T(get(num) == 0x01020304 && get(num + 1) == 5 && get(num + 2) == 6);
    T(get(m + 5) == 4 && get(rights) != 0 && write(get(rights), "hello", 5) == 5 && read(p[0], back, 8) == 5 && !memcmp(back, "hello", 5));
    fcntl(s[0], F_SETFL, O_NONBLOCK); put(v, (uintptr_t)big); put(v + 1, sizeof big); put(m + 3, 1); put(m + 4, 0); put(m + 5, 0);
    for (k = 0; k < 1000 && (r = irix_sendmsg(s[0], m, 0)) > 0; k++) ; T(r == -1 && *__oserror() == 11);
    return bad;
}
