/* irixlibc_small.inc : single functions IRIX's libc has and the host's does not */
#include <grp.h>
#include <math.h>
static const char *const fs_types[] = { "xfs", "efs", "nfs3", "nfs", "proc", "iso9660", "dos", "hfs", "fd", "hwgfs", "cachefs", "autofs", "lofs" };
int sysfs(int op, ...)                                                  /* kinds of filesystems: number of a name, name of a number, how many */
{
    va_list ap;
    int k, n = (int)(sizeof fs_types / sizeof *fs_types);
    va_start(ap, op);
    if (op == 1) {
        const char *s = va_arg(ap, const char *);
        for (k = 0; k < n; k++) if (s && !strcmp(s, fs_types[k])) { va_end(ap); return k + 1; }
    } else if (op == 2) {
        char *b;
        k = va_arg(ap, int); b = va_arg(ap, char *);
        if (k >= 1 && k <= n) { strcpy(b, fs_types[k - 1]); lm_raw(b, (long)strlen(b) + 1); va_end(ap); return 0; }
    } else if (op == 3) { va_end(ap); return n; }
    va_end(ap);
    errno = EINVAL; SETERR();
    return -1;
}
/* no STREAMS device can be open here */
int getmsg(int fd, void *c, void *d, int *f) { (void)fd; (void)c; (void)d; (void)f; errno = ENOSTR; SETERR(); return -1; }
int putmsg(int fd, const void *c, const void *d, int f) { (void)fd; (void)c; (void)d; (void)f; errno = ENOSTR; SETERR(); return -1; }
int sysid(unsigned char *id)                                            /* the system identifier as text, 16 bytes; and as a number */
{
    int n = (int)irix_gethostid();
    if (id) { memset(id, 0, 16); snprintf((char *)id, 16, "%u", (unsigned)n); lm_raw(id, 16); }
    return n;
}
int isnand(double d) { return isnan(d) != 0; }
int isnanf(float d) { return isnan(d) != 0; }
char *strrspn(const char *s, const char *set)                           /* where the characters of `set` at the end of s begin */
{
    const char *p = s + strlen(s);
    while (p != s && strchr(set, p[-1])) p--;
    return (char *)p;
}
void __libc_lockmalloc(void) { }
void __libc_unlockmalloc(void) { }
void *_sbrk(int n) { return sbrk(n); }
/* capabilities: a program asks for the rights it has already; nothing to hand out */
void *cap_from_text(const char *t) { static char c[16]; (void)t; return c; }
int cap_free(void *c) { (void)c; return 0; }
int cap_set_proc(void *c) { (void)c; return 0; }
int cap_set_proc_flags(int f) { (void)f; return 0; }
/* array sessions and projects: every process is in session 0, project 0 "sysadm" */
long long getash(void) { return 0; }
long long getprid(void) { return 0; }
/* The IRIX kernel personality has array sessions; elsewhere there is only the one, and a program that logs people in goes on. */
static int session_call(long r) { if (r == -1 && errno == ENOSYS) errno = 0, r = 0; SETERR(); return (int)r; }
int newarraysess(void) { return session_call(syscall(IRIX_NR_newarraysess, 0)); }
int setprid(long long prid) { static const long long mine = -1; return session_call(syscall(IRIX_NR_setprid, &mine, &prid)); }
/* the first project that /etc/project names for a user, by its number in /etc/projid; the system's default is 0 */
long long getdfltprojuser(const char *user)
{
    char line[1024], name[256] = "";
    long long id = 0;
    FILE *f = user ? fopen("/etc/project", "r") : 0;
    size_t n = user ? strlen(user) : 0;
    while (f && fgets(line, sizeof line, f))
        if (*line != '#' && !strncmp(line, user, n) && line[n] == ':' && sscanf(line + n + 1, "%255[^,: \n]", name) == 1) break;
    if (f) fclose(f);
    if (!*name || !(f = fopen("/etc/projid", "r"))) return 0;
    for (n = strlen(name); fgets(line, sizeof line, f); )
        if (*line != '#' && !strncmp(line, name, n) && line[n] == ':') { id = strtoll(line + n + 1, 0, 10); break; }
    fclose(f);
    return id;
}
int getspinfo(void *i) { (void)i; errno = ENOSYS; SETERR(); return -1; }
int projname(long long prid, char *b, int n) { (void)prid; if (b && n > 0) { snprintf(b, (size_t)n, "sysadm"); lm_raw(b, (long)strlen(b) + 1); } return 6; }
int _oserror(void) { return oserror(); }
#undef h_errno
int h_errno;
extern int irix_kill(int, int);
int sigsend(int type, int id, int sig)                                  /* to one process or one group; no other sets of processes */
{
    if (type == 0) return irix_kill(id, sig);
    if (type == 2) return irix_kill(-id, sig);
    errno = EINVAL; SETERR();
    return -1;
}
void setkey(const char *k) { (void)k; errno = ENOSYS; SETERR(); }        /* DES of single blocks: not here, as in today's C libraries */
void encrypt(char *b, int f) { (void)b; (void)f; errno = ENOSYS; SETERR(); }

/* The last part of a path, a slash at its end not counted: "pages/Applications/" is Applications.  The host's basename says "" to
 * that, and the Icon Catalog showed the directory above; its libgen has the function that IRIX has under another name. */
extern char *__xpg_basename(char *);
char *irix_basename(char *s) { return __xpg_basename(s); }

/* The tag of a program (tag(1)), by which file type rules know it: "MATCH tag == 0x00001001" is jot.  IRIX keeps it in the section
 * of type SHT_MIPS_REGINFO: register mask, 1 if there is a tag, the tag.  A converted program has the same section, contents and
 * all (native.py puts it there), in a little-endian file.  Takes the place of _imdFtrGetElf32Tag(file, tag) of libimdFtrDB. */
#include <elf.h>
static uint32_t elf_n(const unsigned char *p, int n, int little)
{
    uint32_t v = 0;
    int k;
    for (k = 0; k < n; k++) v |= (uint32_t)p[k] << 8 * (little ? k : n - 1 - k);
    return v;
}
int lift_elf_tag(uint64_t file, uint64_t tag, uint64_t u1, uint64_t u2)
{
    unsigned char h[52], s[40], r[24];
    int fd = (int)file, little;
    uint32_t off, n, size, k;
    (void)u1; (void)u2;
    if (pread(fd, h, sizeof h, 0) != sizeof h || memcmp(h, ELFMAG, SELFMAG) || h[EI_CLASS] != ELFCLASS32) return 0;
    little = h[EI_DATA] == ELFDATA2LSB;
    off = elf_n(h + 32, 4, little); size = elf_n(h + 46, 2, little); n = elf_n(h + 48, 2, little);
    if (!off || size < sizeof s) return 0;
    for (k = 0; k < n; k++) {
        if (pread(fd, s, sizeof s, (off_t)off + (off_t)k * size) != sizeof s) return 0;
        if (elf_n(s + 4, 4, little) != 0x70000006) continue;
        if (pread(fd, r, sizeof r, (off_t)elf_n(s + 16, 4, little)) != sizeof r || !elf_n(r + 4, 4, 0)) return 0;
        ST4((uintptr_t)tag, elf_n(r + 8, 4, 0), 0);
        return 1;
    }
    return 0;
}

/* rld's _RLD_LIST names libraries to load before a program's own ("a.so:b.so:DEFAULT"); ld.so has LD_PRELOAD for that.
   haven picks the O32 or the N32 build of its helper by the kind of program: there is only one kind now. */
static void rld_list(const char *list)
{
    char out[4096] = "", *all = strdup(list), *save = NULL, *f;
    for (f = all ? strtok_r(all, ":", &save) : NULL; f; f = strtok_r(NULL, ":", &save)) {
        const char *base = strrchr(f, '/');
        char n32[1024];
        if (!strcmp(f, "DEFAULT")) continue;
        if (!strncmp(f, "/usr/lib/X11/savers/modules/", 28)) { snprintf(n32, sizeof n32, "/usr/lib32/savers/modules/%s", f + 28); f = n32; base = strrchr(f, '/'); }
        if (base && access(f, R_OK)) f = (char *)base + 1;           /* not installed yet: next to our libraries */
        if (strlen(out) + strlen(f) + 2 < sizeof out) { if (*out) strcat(out, ":"); strcat(out, f); }
    }
    free(all);
    if (*out) setenv("LD_PRELOAD", out, 1); else unsetenv("LD_PRELOAD");
}

int irix_putenv(char *s)
{
    if (!strncmp(s, "_RLD_LIST=", 10)) rld_list(s + 10);
    else if (!strncmp(s, "_RLDN32_LIST=", 13)) rld_list(s + 13);
    return putenv(s);
}

/* haven looks into the file of a screen saver for the bit that says N32, to choose its helper library: true for our programs too */
int lift_elf_n32(uint64_t path)
{
    unsigned char h[52];
    int fd = path ? open((const char *)(uintptr_t)path, O_RDONLY) : -1, ok;
    if (fd < 0) return 0;
    ok = read(fd, h, sizeof h) == sizeof h && !memcmp(h, ELFMAG, SELFMAG) && h[EI_CLASS] == ELFCLASS32 &&
         (h[EI_DATA] == ELFDATA2LSB || (elf_n(h + 36, 4, 0) & 0x20));
    close(fd);
    return ok;
}

/* The inventory as SGI's libfpe (exceptions of floating point numbers) sees it: the processor and its floating point unit by the
 * numbers of MIPS.  The newest that it knows, an R12000. */
struct fpe_inv { struct fpe_inv *next; int class, type, controller, unit, state; };
struct fpe_inv *lift_fpe_getinvent_r(void *s)
{
    static struct fpe_inv chip[2] = { { 0, 1, 2, 0, 0, 0x0e23 }, { 0, 1, 3, 0, 0, 0x0e23 } };
    static int n;
    (void)s;
    if (n < 2) return &chip[n++];
    n = 0;
    return 0;
}

/* the audit trail (sat), which is not installed: what IRIX says then */
int satsetid(int id) { (void)id; setoserror(ENOSYS); return -1; }
int satvwrite(int type, int outcome, const char *fmt, ...) { (void)type; (void)outcome; (void)fmt; setoserror(ENOSYS); return -1; }
/* Who logged in, and who failed to.  Without the trail it goes to the system log, which IRIX's version falls back to as well. */
int ia_audit(const char *prog, const char *user, int ok, const char *why, ...)
{
    extern void syslog(int, const char *, ...);
    syslog((4 << 3) | (ok ? 6 : 5), "%s|%c|%s|%s", prog ? prog : "?", ok ? '+' : '-', user && *user ? user : "???", why ? why : "");      /* LOG_AUTH */
    return 0;
}
/* a login library of AFS, if there were one */
void *__afs_getsym(const char *name) { (void)name; return 0; }
int __afs_iskauth(void) { return 0; }
