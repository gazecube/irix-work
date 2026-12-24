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
/*
 * PIOCNMAP, PIOCMAP_SGI: the parts of a process, 80 bytes each, from /proc/PID/smaps.  Its share of each page (Linux divides a page among all that
 * have it mapped) is what IRIX calls the weighted size, in 1/256 pages; so the reference count is always 1.  Somebody else's process can only
 * be asked with the right to (cap_acquire); without it one part stands for the whole, with its resident size.
 */
static void cap_on(void);
static void cap_off(void);
struct region { uint32_t va, size, flags, valid, own, weight, used, dirty, dev; uint64_t off, ino; };
static struct { int pid, n, room; struct timespec at; struct region *r; } parts;
static uint32_t pages_of(long long kb) { return (uint32_t)(kb / (getpagesize() / 1024)); }
static int regions(int pid)
{
    char p[64], l[4400], perm[8], *q;
    unsigned long long a, b, off, ino;
    unsigned ma, mi;
    int k, w = 0;
    struct timespec now;
    struct stat exe;
    struct region *r = 0;
    FILE *f;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (parts.pid == pid && now.tv_sec - parts.at.tv_sec < 1) return parts.n;      /* first the number is asked for, then the list */
    parts.pid = pid; parts.at = now; parts.n = 0;
    cap_on();
    snprintf(p, sizeof p, "/proc/%d/exe", pid);
    if (stat(p, &exe)) memset(&exe, 0, sizeof exe);
    snprintf(p, sizeof p, "/proc/%d/smaps", pid);
    if ((f = fopen(p, "re"))) {
        while (fgets(l, sizeof l, f)) {
            if (sscanf(l, "%llx-%llx %7s %llx %x:%x %llu%n", &a, &b, perm, &off, &ma, &mi, &ino, &k) == 7) {
                if (parts.n == parts.room) {
                    struct region *m = realloc(parts.r, (size_t)(parts.room ? 2 * parts.room : 256) * sizeof *m);
                    if (!m) break;
                    parts.r = m; parts.room = parts.room ? 2 * parts.room : 256;
                }
                r = &parts.r[parts.n++];
                memset(r, 0, sizeof *r);
                r->va = a >> 32 ? 0x40000000u | (uint32_t)(a & 0x3ffff000) : (uint32_t)a;      /* a 64 bit process: its place cannot be told here */
                r->size = b - a > 0x7ffff000 ? 0x7ffff000u : (uint32_t)(b - a);
                r->off = off; r->dev = (uint32_t)makedev(ma, mi); r->ino = ino; w = 0;
                if (!ino) r->dev = 0;
                for (q = l + k; *q == ' '; q++) ;
                if (perm[0] == 'r') r->flags |= 1; if (perm[1] == 'w') r->flags |= 2; if (perm[2] == 'x') r->flags |= 4;
                if (perm[3] == 's') r->flags |= 8;
                if (!strncmp(q, "[heap]", 6)) { r->flags |= 0x810; r->dev = (uint32_t)exe.st_dev; r->ino = exe.st_ino; }      /* break, primary */
                else if (!strncmp(q, "[stack", 6)) r->flags |= 0x20;
                else if (!strncmp(q, "[v", 2)) r->flags |= 0x40;                /* vdso, vvar: the kernel's */
                else if (!strncmp(q, "/SYSV", 5) || !strncmp(q, "/dev/shm/", 9) || !strncmp(q, "/memfd:", 7)) r->flags |= 0x8008;
                else if (!strncmp(q, "/dev/zero", 9) || !ino) r->flags |= 0x80;
                else {
                    if (ino == exe.st_ino && makedev(ma, mi) == exe.st_dev) r->flags |= 0x800;
                    if (perm[1] == 'w' && perm[3] != 's') r->flags |= 0x2000;    /* copied when written to */
                }
            } else if (r && !w) {
                if (!strncmp(l, "Rss:", 4)) r->valid = pages_of(atoll(l + 4));
                else if (!strncmp(l, "Pss:", 4)) r->weight = (uint32_t)(atoll(l + 4) * 256 / (getpagesize() / 1024));
                else if (!strncmp(l, "Private_Clean:", 14)) r->own += pages_of(atoll(l + 14));
                else if (!strncmp(l, "Private_Dirty:", 14)) { r->own += pages_of(atoll(l + 14)); r->dirty += pages_of(atoll(l + 14)); }
                else if (!strncmp(l, "Shared_Dirty:", 13)) r->dirty += pages_of(atoll(l + 13));
                else if (!strncmp(l, "Referenced:", 11)) r->used = pages_of(atoll(l + 11));
                else if (!strncmp(l, "VmFlags:", 8)) { if (strstr(l, " pf") || strstr(l, " io")) r->flags |= 0x40; w = 1; }      /* a device's memory */
            }
        }
        fclose(f);
    }
    cap_off();
    errno = 0;
    if (!parts.n && proc_text(pid, "status", l, sizeof l) > 0 && proc_kb(l, "VmSize:")) {
        if (!parts.r && !(parts.r = malloc((size_t)(parts.room = 256) * sizeof *parts.r))) { parts.room = 0; return 0; }
        r = parts.r; memset(r, 0, sizeof *r); parts.n = 1;
        a = (unsigned long long)proc_kb(l, "VmSize:") * 1024;
        r->size = a > 0x7ffff000 ? 0x7ffff000u : (uint32_t)a; r->flags = 7;
        r->valid = r->used = pages_of(proc_kb(l, "VmRSS:")); r->own = pages_of(proc_kb(l, "RssAnon:")); r->weight = r->valid * 256;
    }
    return parts.n;
}
static int proc_map(int pid, uintptr_t a, int *count)
{
    lift_tag t;
    uintptr_t b = (uintptr_t)LD4(a, &t);
    int n = regions(pid), room = (int)(LD4(a + 4, &t) / 80), k, i;
    for (k = 0; k < n && k < room; k++, b += 80) {
        const struct region *r = &parts.r[k];
        for (i = 0; i < 80; i += 4) ST4(b + (uintptr_t)i, 0, 0);
        ST4(b, r->va, 0); ST4(b + 4, r->size, 0); ST8(b + 8, r->off, 0); ST4(b + 16, 1u << 16 | r->flags, 0);
        ST4(b + 20, r->valid, 0); ST4(b + 24, r->own, 0); ST4(b + 28, r->weight, 0); ST4(b + 32, r->used, 0); ST4(b + 36, r->dirty, 0);
        ST4(b + 40, r->dev, 0); ST8(b + 48, r->ino, 0);
    }
    *count = k;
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
    case 31: ST4(a, (uint32_t)regions(pid), 0); ok = 1; break;                 /* PIOCNMAP */
    case 249: ok = proc_map(pid, a, &r); break;
    default: errno = EINVAL; SETERR(); return -1;
    }
    if (!ok) { errno = ENOENT; SETERR(); return -1; }
    return r;
}
