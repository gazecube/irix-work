/* sproc: IRIX's processes that share memory, as threads of the host (included by irixlibc64.c).
 *
 * A member of a share group sees the same memory, files and directory, which is what a thread is.  Differences that show:
 * when a member that sproc did not make calls exit the whole program ends; the exit of one that it made ends only itself.  A
 * member's number is its thread's, for getpid and in its own PRDA. */
#include <pthread.h>
#include <setjmp.h>
#include <sys/syscall.h>
struct sproc_arg { void (*fn)(uintptr_t, size_t); uintptr_t arg; size_t stack; volatile int tid; };
static __thread jmp_buf *sproc_end;                                   /* set in a member that sproc made */
static volatile int *block_count(int pid);
static void *sproc_main(void *v)
{
    struct sproc_arg a = *(struct sproc_arg *)v;
    jmp_buf end;
    ((struct sproc_arg *)v)->tid = (int)syscall(SYS_gettid);
    syscall(SYS_futex, &((struct sproc_arg *)v)->tid, 1, 1, 0, 0, 0);
    char prda[8192];
    prda_own = ((uintptr_t)prda + 4095) & ~4095ul;
    memset((void *)prda_own, 0, 4096);
    sh_clear((void *)prda_own, 4096);
    prda_pid();
    { volatile int *c = block_count((int)syscall(SYS_gettid)); if (c) *c = 0; }        /* the number may have belonged to a member that has gone */
    sproc_end = &end;
    if (!_setjmp(end)) a.fn(a.arg, a.stack);
    sproc_end = 0;
    prda_own = 0;
    return 0;
}
static int sproc_start(void *fn, uintptr_t arg, void *sp, size_t len)
{
    struct sproc_arg *a = calloc(1, sizeof *a);
    pthread_attr_t at;
    pthread_t t;
    int r, tid;
    a->fn = (void (*)(uintptr_t, size_t))fn; a->arg = arg; a->stack = len;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    (void)sp;                                                         /* the host allocates the stack, below 2 GB like all of them */
    if (len < 256 << 10) len = 256 << 10;
    len = (len + 0xffff) & ~(size_t)0xffff;
#if ILP32
    {
        static uintptr_t next = 0x60000000;
        void *m = mmap((void *)__sync_fetch_and_add(&next, len + 0x10000), len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (m != MAP_FAILED) pthread_attr_setstack(&at, m, len);
    }
#else
    pthread_attr_setstacksize(&at, len);
#endif
    r = pthread_create(&t, &at, sproc_main, a);
    pthread_attr_destroy(&at);
    if (r) { free(a); errno = r; SETERR(); return -1; }
    while (!a->tid) syscall(SYS_futex, &a->tid, 0, 0, 0, 0, 0);
    tid = a->tid;
    free(a);
    return tid;
}
/* sproc with PR_BLOCK and memory shared is how IRIX starts a program (libc's pcreate, inst's iProcess): the caller stands still until the new
 * process has called exec or ended (PR_UNBLKONEXEC).  exec in a thread would put the new program in the place of the whole old one, so this one is a
 * process: a vfork with a stack of its own.  It runs on the caller's thread data, which stands still meanwhile. */
#include <sched.h>
static __thread int exec_child;                                       /* set while such a process runs: its exit is its own only */
static int exec_main(void *v) { struct sproc_arg *a = v; a->fn(a->arg, a->stack); _exit(0); }
static int sproc_exec(void *fn, unsigned share, uintptr_t arg)
{
    static uintptr_t next = 0x5e000000;
    size_t len = 512 << 10;
    struct sproc_arg a = { (void (*)(uintptr_t, size_t))fn, arg, len, 0 };
    char *m = mmap((void *)(__sync_fetch_and_add(&next, 0x90000) & 0x5effffff), len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    int p, e;
    if (m == MAP_FAILED) { SETERR(); return -1; }
    exec_child = 1;
    p = clone(exec_main, m + len - 64, CLONE_VM | CLONE_VFORK | SIGCHLD | (share & 2 ? CLONE_FILES : 0) | (share & 4 ? CLONE_FS : 0), &a);
    e = errno;
    exec_child = 0;
    munmap(m, len);
    if (p < 0) { errno = e; SETERR(); }
    return p;
}
#define FOR_EXEC(share) (((share) & 0x01000040) == 0x01000040)        /* PR_BLOCK | PR_SADDR */
int sproc(void *fn, unsigned share, uintptr_t arg) { if (FOR_EXEC(share)) return sproc_exec(fn, share, arg); return sproc_start(fn, arg, 0, 1 << 20); }
int sprocsp(void *fn, unsigned share, uintptr_t arg, void *sp, size_t len) { if (FOR_EXEC(share)) return sproc_exec(fn, share, arg); return sproc_start(fn, arg, sp, len); }
int nsproc(void *fn, unsigned share, uintptr_t arg, void *sp, size_t len, void *sched) { (void)sched; if (FOR_EXEC(share)) return sproc_exec(fn, share, arg); return sproc_start(fn, arg, sp, len); }
int _sproc(void *fn, unsigned share, uintptr_t arg) __attribute__((alias("sproc")));
int _sprocsp(void *fn, unsigned share, uintptr_t arg, void *sp, size_t len) __attribute__((alias("sprocsp")));
int _nsproc(void *fn, unsigned share, uintptr_t arg, void *sp, size_t len, void *sched) __attribute__((alias("nsproc")));
void irix_exit(int c) { if (exec_child) _exit(c); if (sproc_end) longjmp(*sproc_end, 1); exit(c); }
void irix__exit(int c) { if (exec_child) _exit(c); if (sproc_end) longjmp(*sproc_end, 1); _exit(c); }

/* blockproc: every process has a count; one whose count falls below 0 stands still until unblockproc has brought it back.  The members of
 * the share group (threads here) are who programs use it for; another one than the caller is stopped by a signal, in whose handler it waits. */
#define BLOCK_SIGNAL (SIGRTMAX - 3)
static struct { volatile int pid, count; } blocks[1024];
static volatile int *block_count(int pid)
{
    int i, k;
    for (i = 0; i < 1024; i++) {
        k = (pid + i) & 1023;
        if (blocks[k].pid == pid || !blocks[k].pid && __sync_bool_compare_and_swap(&blocks[k].pid, 0, pid) || blocks[k].pid == pid) return &blocks[k].count;
    }
    return 0;
}
static void block_here(volatile int *c)
{
    int v, e = errno;
    while ((v = *c) < 0) syscall(SYS_futex, c, 0, v, 0, 0, 0);
    errno = e;
}
static void block_caught(int s) { volatile int *c = block_count((int)syscall(SYS_gettid)); (void)s; if (c) block_here(c); }
static int block_change(int pid, int what, int n)                     /* 0: add n, 1: set to n */
{
    volatile int *c;
    int old, new, self = (int)syscall(SYS_gettid);
    if (pid != self && syscall(SYS_tgkill, getpid(), pid, 0)) { SETERR(); return -1; }
    if (!(c = block_count(pid))) { errno = ENOMEM; SETERR(); return -1; }
    do { old = *c; new = what ? n : old + n; if (new < -10000 || new > 10000) { errno = EINVAL; SETERR(); return -1; } } while (!__sync_bool_compare_and_swap(c, old, new));
    if (new >= 0) { if (old < 0) syscall(SYS_futex, c, 1, 0x7fffffff, 0, 0, 0); return 0; }
    if (pid == self) block_here(c);
    else if (old >= 0) {
        struct sigaction a = { .sa_handler = block_caught, .sa_flags = SA_RESTART };
        sigaction(BLOCK_SIGNAL, &a, 0);
        syscall(SYS_tgkill, getpid(), pid, BLOCK_SIGNAL);
    }
    return 0;
}
int blockproc(int pid) { return block_change(pid, 0, -1); }
int unblockproc(int pid) { return block_change(pid, 0, 1); }
int setblockproccnt(int pid, int n) { return block_change(pid, 1, n); }
