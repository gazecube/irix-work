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
