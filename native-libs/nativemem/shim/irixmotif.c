/*
 * For a Linux program that uses SGI's converted Motif (Netscape): the system functions whose answers look different on IRIX.
 *
 * Both halves of such a process call the same names.  What is called from libXm.so.1 gets IRIX's layout (as in irixlibc64.c), everybody
 * else the host's.  Loaded with LD_PRELOAD, before libirixshim32.so; regcmp and regex come from SGI's source (irixsrc/regcmp.o, regex.o).
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <link.h>
#include <pwd.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static uintptr_t from, to;                              /* where libXm.so.1 lies */
static int look(struct dl_phdr_info *i, size_t n, void *u)
{
    const char *b = strrchr(i->dlpi_name, '/');
    int k;
    (void)n; (void)u;
    if (strcmp(b ? b + 1 : i->dlpi_name, "libXm.so.1") && strcmp(b ? b + 1 : i->dlpi_name, "libXm_lifted.so")) return 0;
    for (k = 0; k < i->dlpi_phnum; k++) if (i->dlpi_phdr[k].p_type == PT_LOAD) {
        uintptr_t a = i->dlpi_addr + i->dlpi_phdr[k].p_vaddr, e = a + i->dlpi_phdr[k].p_memsz;
        if (!from || a < from) from = a;
        if (e > to) to = e;
    }
    return 1;
}
static int motif(void *caller)
{
    if (!from) dl_iterate_phdr(look, 0);
    return (uintptr_t)caller >= from && (uintptr_t)caller < to;
}
#define HOST(f) ({ static __typeof__(&f) h_; if (!h_) h_ = (__typeof__(&f))dlsym(RTLD_NEXT, #f); h_; })

/* struct stat of N32: 152 bytes */
int stat(const char *p, struct stat *b)
{
    struct stat s;
    unsigned char *o = (unsigned char *)b;
    if (!motif(__builtin_return_address(0))) return HOST(stat)(p, b);
    if (fstatat(AT_FDCWD, p, &s, 0)) return -1;
    memset(o, 0, 152);
    *(uint32_t *)(o + 0) = (uint32_t)s.st_dev;
    *(uint64_t *)(o + 16) = s.st_ino;
    *(uint32_t *)(o + 24) = s.st_mode;
    *(uint32_t *)(o + 28) = s.st_nlink;
    *(uint32_t *)(o + 32) = s.st_uid;
    *(uint32_t *)(o + 36) = s.st_gid;
    *(uint32_t *)(o + 40) = (uint32_t)s.st_rdev;
    *(uint64_t *)(o + 56) = (uint64_t)s.st_size;
    *(uint32_t *)(o + 68) = (uint32_t)s.st_atim.tv_sec; *(uint32_t *)(o + 72) = (uint32_t)s.st_atim.tv_nsec;
    *(uint32_t *)(o + 76) = (uint32_t)s.st_mtim.tv_sec; *(uint32_t *)(o + 80) = (uint32_t)s.st_mtim.tv_nsec;
    *(uint32_t *)(o + 84) = (uint32_t)s.st_ctim.tv_sec; *(uint32_t *)(o + 88) = (uint32_t)s.st_ctim.tv_nsec;
    *(uint32_t *)(o + 92) = (uint32_t)s.st_blksize;
    *(uint64_t *)(o + 96) = (uint64_t)s.st_blocks;
    memcpy(o + 104, "xfs", 4);
    return 0;
}

/* struct passwd: IRIX has pw_age and pw_comment between pw_gid and pw_gecos */
static struct passwd *irix_pw(struct passwd *p)
{
    static __thread struct { char *name, *passwd; int uid, gid; char *age, *comment, *gecos, *dir, *shell; } o;
    static char none[1];
    if (!p) return 0;
    o.name = p->pw_name; o.passwd = p->pw_passwd; o.uid = (int)p->pw_uid; o.gid = (int)p->pw_gid;
    o.age = o.comment = none; o.gecos = p->pw_gecos; o.dir = p->pw_dir; o.shell = p->pw_shell;
    return (struct passwd *)&o;
}
struct passwd *getpwnam(const char *n) { void *c = __builtin_return_address(0); struct passwd *p = HOST(getpwnam)(n); return motif(c) ? irix_pw(p) : p; }
struct passwd *getpwuid(uid_t u) { void *c = __builtin_return_address(0); struct passwd *p = HOST(getpwuid)(u); return motif(c) ? irix_pw(p) : p; }

/* struct direct of IRIX's <sys/dir.h>: inode, record length, name length, name */
struct irix_direct { uint64_t d_ino; unsigned short d_reclen, d_namlen; char d_name[256]; };
struct irix_direct *BSDreaddir(void *d)
{
    static __thread struct irix_direct e;
    struct dirent *h = readdir(d);
    if (!h) return 0;
    e.d_ino = h->d_ino;
    strncpy(e.d_name, h->d_name, sizeof e.d_name - 1);
    e.d_namlen = (unsigned short)strlen(e.d_name);
    e.d_reclen = (unsigned short)((12 + e.d_namlen + 1 + 7) & ~7);
    return &e;
}
