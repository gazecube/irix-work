/* pfmt, vpfmt, lfmt: labels and severities as SGI's libc prints them; stat and the memory figures: the same answers as the host's */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/syscall.h>
extern void *irix_fopen(const char *, const char *); extern int irix_fclose(void *);
extern int pfmt(void *, long, const char *, ...), lfmt(void *, long, const char *, ...), setlabel(const char *), addsev(int, const char *);
extern int irix_stat(const char *, void *); extern long sysmp(long, long, long, long, long, long); extern int swapctl(int, void *);
static int bad;
static void is(const char *what, int ok) { printf("%s %s\n", ok ? "ok" : "NOT OK", what); bad |= !ok; }
int main(void)
{
    char name[] = "/tmp/n32_pfmt.XXXXXX", got[1000] = "", l[256]; unsigned char s[160]; void *f; FILE *h; long kb = 0, i; uint32_t r[12]; long long swap[1];
    static const char want[] = "ERROR: a 1\nHALT: b\nWARNING: c\nINFO: d\nTO FIX: e\nplain\nme: ERROR: x:7:g\nme: MINE: h\nme: SEV = 9: i\nERROR: j\n";
    close(mkstemp(name)); f = irix_fopen(name, "w");
    pfmt(f, 0, "cat:12:a %d\n", 1); pfmt(f, 1, ":3:b\n"); lfmt(f, 2, "c\n"); pfmt(f, 3, "d\n"); pfmt(f, 0x400, ":1:e\n"); pfmt(f, 0x100, "cat:5:plain\n");
    setlabel("me"); pfmt(f, 0x200, "x:7:g\n"); is("addsev below 5 refused", addsev(3, "no") == -1); addsev(8, "MINE"); pfmt(f, 8, "h\n"); lfmt(f, 9, "i\n"); setlabel(0); pfmt(f, 0, "j\n");
    irix_fclose(f); h = fopen(name, "r"); got[fread(got, 1, sizeof got - 1, h)] = 0; fclose(h);
    is("labels and severities", !strcmp(got, want)); if (strcmp(got, want)) printf("got:\n%s", got);
    memset(s, 0xee, sizeof s); is("stat", !irix_stat(name, s) && *(uint64_t *)(s + 56) == strlen(got) && *(uint32_t *)(s + 32) == getuid() && !memcmp(s + 104, "xfs", 4) && s[152] == 0xee);
    unlink(name);
    for (h = fopen("/proc/meminfo", "r"); fgets(l, sizeof l, h); ) sscanf(l, "MemTotal: %ld", &kb); fclose(h);
    is("sysmp MP_SAGET: memory", !sysmp(10, 8, (long)r, sizeof r, 0, 0) && r[4] == kb / 4 && r[10] > 0 && r[0] <= r[4]);
    i = swapctl(108, swap); is("swapctl: memory and swap", !i && swap[0] >= 2ll * kb);
    return bad;
}
