/* sproc: IRIX's processes that share memory, as threads of the host (included by irixlibc64.c).
 *
 * A member of a share group sees the same memory, files and directory, which is what a thread is.  Differences that show:
 * all members have one process id (getpid is the group's), and when one member calls exit the whole program ends, unless
 * it is a member that sproc made: its exit ends only itself. */
#include <pthread.h>
#include <setjmp.h>
#include <sys/syscall.h>
struct sproc_arg { void (*fn)(uintptr_t, size_t); uintptr_t arg; size_t stack; volatile int tid; };
static __thread jmp_buf *sproc_end;                                   /* set in a member that sproc made */
static void *sproc_main(void *v)
{
    struct sproc_arg a = *(struct sproc_arg *)v;
    jmp_buf end;
    ((struct sproc_arg *)v)->tid = (int)syscall(SYS_gettid);
    syscall(SYS_futex, &((struct sproc_arg *)v)->tid, 1, 1, 0, 0, 0);
    sproc_end = &end;
    if (!_setjmp(end)) a.fn(a.arg, a.stack);
    sproc_end = 0;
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
int sproc(void *fn, unsigned share, uintptr_t arg) { (void)share; return sproc_start(fn, arg, 0, 1 << 20); }
int sprocsp(void *fn, unsigned share, uintptr_t arg, void *sp, size_t len) { (void)share; return sproc_start(fn, arg, sp, len); }
int nsproc(void *fn, unsigned share, uintptr_t arg, void *sp, size_t len, void *sched) { (void)share; (void)sched; return sproc_start(fn, arg, sp, len); }
int _sproc(void *fn, unsigned share, uintptr_t arg) __attribute__((alias("sproc")));
int _sprocsp(void *fn, unsigned share, uintptr_t arg, void *sp, size_t len) __attribute__((alias("sprocsp")));
int _nsproc(void *fn, unsigned share, uintptr_t arg, void *sp, size_t len, void *sched) __attribute__((alias("nsproc")));
void irix_exit(int c) { if (sproc_end) longjmp(*sproc_end, 1); exit(c); }
void irix__exit(int c) { if (sproc_end) longjmp(*sproc_end, 1); _exit(c); }
