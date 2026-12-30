/* what SGI's packaging tools ask of the libc layer: compile/step, pcreatel, utssys (who uses a file), __makedev, sysid */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/wait.h>
extern char *compile(const char *, char *, char *), *loc1, *loc2;
extern long syssgi(int, ...);
extern int step(const char *, const char *), advance(const char *, const char *), pcreatel(const char *, const char *, ...), utssys(const char *, int, int, unsigned *), sysid(unsigned char *);
extern unsigned __makedev(int, unsigned, unsigned);
extern int __major(int, unsigned long), __minor(int, unsigned long);
static int bad;
extern int sproc(void (*)(void *), unsigned, void *);
extern void irix_exit(int);
static volatile int said;
static void starts(void *v) { said = 1; execl("/bin/sh", "sh", "-c", (char *)v, (char *)0); irix_exit(9); }
static void starts_not(void *v) { execl("/nonexistent/program", "x", (char *)0); said = 2; irix_exit(9); }
#define T(c) do { if (!(c)) { printf("BAD line %d: %s\n", __LINE__, #c); bad++; } } while (0)
int main(void)
{
    static unsigned u[3 * 90000];
    char buf[256], name[] = "instcalls.tmp", *e;
    unsigned char id[16];
    unsigned raw[16] = { 0 };
    int p, st, n, k, me = 0, fd;
    T(compile("^usr/.*\\.fti$", buf, buf + 256) != 0);
    T(step("usr/lib/a.fti", buf) == 1); T(step("usr/lib/a.ftr", buf) == 0); T(step("x/usr/a.fti", buf) == 0);
    T((e = compile("b[0-9]*", 0, 0)) != 0); T(step("ab12c", e) == 1); T(loc2 - loc1 == 3);
    T(advance("b7", e) == 1); T(advance("ab7", e) == 0);
    T((p = pcreatel("/bin/sh", "sh", "-c", "exit 7", (char *)0)) > 0); T(waitpid(p, &st, 0) == p && WEXITSTATUS(st) == 7);
    T(pcreatel("/nonexistent/program", "x", (char *)0) == -1); T(waitpid(-1, &st, WNOHANG) == -1);
    T((p = sproc(starts, 0x3000040, "exit 5")) > 0); T(said == 1); T(waitpid(p, &st, 0) == p && WIFEXITED(st) && WEXITSTATUS(st) == 5);
    T((p = sproc(starts_not, 0x3000040, 0)) > 0); T(said == 2); T(waitpid(p, &st, 0) == p && WEXITSTATUS(st) == 9);
    fd = open(name, O_CREAT | O_RDWR, 0600);
    n = utssys(name, 0, 3, u);
    for (k = 0; k < n; k++) if (u[3 * k] == getpid()) { me = 1; T(u[3 * k + 1] == 16); T(u[3 * k + 2] == getuid()); }
    T(n == 1 && me);
    close(fd); T(utssys(name, 0, 3, u) == 0); unlink(name); T(utssys(name, 0, 3, u) == -1); T(utssys("/", 0, 9, u) == -1);
    k = __makedev(1, 8, 17); T(__major(1, k) == 8 && __minor(1, k) == 17);
    n = sysid(id); T((unsigned)n == (unsigned)strtoul((char *)id, 0, 10)); syssgi(1, raw, 64); T(raw[0] == (unsigned)n); T(n != 0); T(sysid(0) == n);
    printf(bad ? "%d BAD\n" : "instcalls: all right\n", bad);
    return bad != 0;
}
