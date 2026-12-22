/* irixlibc_proc.inc : IRIX's /proc requests (<sys/procfs.h>, N32 layouts), answered from the host's /proc/PID.
 * The host's /proc/PID is a directory where IRIX has a file; it opens for reading all the same, and names the process. */
#include <sys/sysmacros.h>

static int proc_text(int pid, const char *what, char *b, int size)
{
    char p[64];
    int fd, n = 0, r;
    snprintf(p, sizeof p, "/proc/%d/%s", pid, what);
    fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    while (n < size - 1 && (r = (int)read(fd, b + n, (size_t)(size - 1 - n))) > 0) n += r;
    close(fd);
    b[n] = 0;
    return n;
}
static long long proc_kb(const char *b, const char *key)              /* the number after "Key:" at the start of a line */
{
    size_t l = strlen(key);
    for (; b; b = strchr(b, '\n'), b = b ? b + 1 : 0)
        if (!strncmp(b, key, l)) return atoll(b + l);
    return 0;
}
static void proc_str(uintptr_t a, const char *s, int size)
{
    char *d = (char *)a;
    memset(d, 0, (size_t)size);
    memcpy(d, s, strnlen(s, (size_t)size - 1));
    lm_raw(d, size);
}
static void proc_time(uintptr_t a, unsigned long long ticks)
{
    unsigned long long hz = (unsigned long long)sysconf(_SC_CLK_TCK);
    ST4(a, (uint32_t)(ticks / hz), 0);
    ST4(a + 4, (uint32_t)(ticks % hz * (1000000000ull / hz)), 0);
}
static unsigned long long proc_boot(void)                             /* when the machine started, from /proc/stat */
{
    static unsigned long long t;
    char b[256], *p;
    FILE *f = t ? 0 : fopen("/proc/stat", "r");
    if (f) {
        while (fgets(b, sizeof b, f)) if (!strncmp(b, "btime ", 6)) { t = strtoull(b + 6, &p, 10); break; }
        fclose(f);
    }
    return t;
}

/* PIOCPSINFO: struct prpsinfo, 284 bytes */
static int proc_psinfo(int pid, uintptr_t a)
{
    char s[1024], st[4096], cmd[256], name[64], *p, *q;
    unsigned long long ut = 0, sy = 0, cu = 0, cs = 0, start = 0, vsz = 0;
    long pri = 0, nice = 0, thr = 0, rss = 0;
    int ppid = 0, pgrp = 0, sid = 0, tty = 0, cpu = 0, n, k;
    unsigned long wchan = 0;
    char c = 'S';
    if (proc_text(pid, "stat", s, sizeof s) <= 0 || proc_text(pid, "status", st, sizeof st) <= 0) return 0;
    p = strchr(s, '('); q = strrchr(s, ')');
    if (!p || !q || q[1] != ' ') return 0;
    snprintf(name, sizeof name, "%.*s", (int)(q - p - 1), p + 1);
    sscanf(q + 2, "%c %d %d %d %d %*d %*u %*u %*u %*u %*u %llu %llu %llu %llu %ld %ld %ld %*d %llu %llu %ld %*u %*u %*u %*u %*u %*u %*u %*u %*u %*u %lu %*u %*u %*d %d",
           &c, &ppid, &pgrp, &sid, &tty, &ut, &sy, &cu, &cs, &pri, &nice, &thr, &start, &vsz, &rss, &wchan, &cpu);
    n = proc_text(pid, "cmdline", cmd, sizeof cmd);
    for (k = 0; k < n - 1; k++) if (!cmd[k] || cmd[k] == '\n') cmd[k] = ' ';
    for (k = n - 1; k >= 0 && (cmd[k] == ' ' || !cmd[k]); k--) cmd[k] = 0;
    for (k = 0; k < 284; k += 4) ST4(a + (uintptr_t)k, 0, 0);
    /* SSLEEP S, SRUN R (1), SZOMB Z (2), SSTOP T (3) */
    ST1(a, c == 'R' ? 1 : c == 'Z' ? 2 : c == 'T' || c == 't' ? 3 : 0);
    ST1(a + 1, c == 'R' || c == 'Z' ? c : c == 'T' || c == 't' ? 'T' : 'S');
    ST1(a + 2, c == 'Z');
    ST1(a + 3, (uint8_t)(nice + 20));
    ST4(a + 8, (uint32_t)proc_kb(st, "Uid:"), 0);
    ST4(a + 12, (uint32_t)proc_kb(st, "Gid:"), 0);
    ST4(a + 16, (uint32_t)pid, 0); ST4(a + 20, (uint32_t)ppid, 0); ST4(a + 24, (uint32_t)pgrp, 0); ST4(a + 28, (uint32_t)sid, 0);
    ST4(a + 36, (uint32_t)(vsz / (unsigned long long)getpagesize()), 0);
    ST4(a + 40, (uint32_t)rss, 0);
    ST4(a + 44, c == 'S' || c == 'D' ? 1 : 0, 0);
    ST4(a + 48, (uint32_t)(proc_boot() + start / (unsigned long long)sysconf(_SC_CLK_TCK)), 0);
    proc_time(a + 56, ut + sy);
    ST4(a + 64, (uint32_t)pri, 0); ST4(a + 68, (uint32_t)pri, 0);
    ST4(a + 76, tty ? (uint32_t)((major((unsigned)tty) << 18) | minor((unsigned)tty)) : (uint32_t)-1, 0);
    proc_str(a + 80, "TS", 8);
    proc_str(a + 88, name, 32);
    proc_str(a + 120, cmd[0] && n > 0 ? cmd : name, 80);
    ST4(a + 204, c == 'R' ? (uint32_t)cpu : (uint32_t)-1, 0);
    proc_time(a + 208, cu + cs);
    proc_time(a + 224, ut + sy);
    ST4(a + 248, (uint32_t)thr, 0);
    return 1;
}
/* PIOCCRED: effective, real and saved user, the same for the group, number of groups */
static int proc_cred(int pid, uintptr_t a)
{
    char st[4096], *p;
    unsigned u[3] = { 0 }, g[3] = { 0 }, n = 0;
    if (proc_text(pid, "status", st, sizeof st) <= 0) return 0;
    if ((p = strstr(st, "\nUid:"))) sscanf(p + 5, "%u %u %u", &u[0], &u[1], &u[2]);
    if ((p = strstr(st, "\nGid:"))) sscanf(p + 5, "%u %u %u", &g[0], &g[1], &g[2]);
    if ((p = strstr(st, "\nGroups:")))
        for (p += 8; *p && *p != '\n'; p++) n += p[0] != ' ' && p[0] != '\t' && (p[1] == ' ' || p[1] == '\n' || !p[1]);
    ST4(a, u[1], 0); ST4(a + 4, u[0], 0); ST4(a + 8, u[2], 0); ST4(a + 12, g[1], 0); ST4(a + 16, g[0], 0); ST4(a + 20, g[2], 0); ST4(a + 24, n, 0);
    return 1;
}
/* PIOCMAP_SGI: { buffer, its size }; the number of regions, 80 bytes each.  One region stands for the whole process: its share of
 * the memory (the kernel divides shared pages among their users, as IRIX weights them), or the resident size where only the
 * process's owner may read that. */
static int proc_map(int pid, uintptr_t a, int *count)
{
    char st[4096];
    lift_tag t;
    uintptr_t b = (uintptr_t)LD4(a, &t);
    long long kb = 0, v, page = getpagesize() / 1024;
    int k;
    *count = 0;
    if (proc_text(pid, "status", st, sizeof st) <= 0) return 0;
    v = proc_kb(st, "VmSize:"); kb = proc_kb(st, "VmRSS:");
    if (!v || LD4(a + 4, &t) < 80) return 1;                          /* a kernel thread has no memory of its own */
    if (proc_text(pid, "smaps_rollup", st, sizeof st) > 0 && proc_kb(st, "Pss:")) kb = proc_kb(st, "Pss:");
    for (k = 0; k < 80; k += 4) ST4(b + (uintptr_t)k, 0, 0);
    ST4(b + 4, v * 1024 > 0x7fffffff ? 0x7fffffffu : (uint32_t)(v * 1024), 0);
    ST4(b + 16, 1u << 16 | 7, 0);                                     /* used once; read, write, execute */
    ST4(b + 24, (uint32_t)(kb / page), 0);
    ST4(b + 28, (uint32_t)(kb * 256 / page), 0);                      /* pages, in 1/256 */
    ST4(b + 32, (uint32_t)(kb / page), 0);
    *count = 1;
    return 1;
}
static int proc_ioctl(int fd, unsigned n, uintptr_t a)
{
    char l[64], p[64];
    int pid = 0, end = 0, r = 0, ok;
    ssize_t k;
    snprintf(l, sizeof l, "/proc/self/fd/%d", fd);
    k = readlink(l, p, sizeof p - 1);
    p[k > 0 ? k : 0] = 0;
    if (sscanf(p, "/proc/%d%n", &pid, &end) != 1 || p[end]) { errno = ENOTTY; SETERR(); return -1; }
    switch (n) {
    case 30: ok = proc_psinfo(pid, a); break;
    case 34: ok = proc_cred(pid, a); break;
    case 249: ok = proc_map(pid, a, &r); break;
    default: errno = EINVAL; SETERR(); return -1;
    }
    if (!ok) { errno = ENOENT; SETERR(); return -1; }
    return r;
}
