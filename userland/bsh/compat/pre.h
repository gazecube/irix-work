#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include <termios.h>
typedef int64_t __int64_t_; typedef uint64_t __uint64_t_;
typedef struct sigaction sigaction_t;
extern void *sh_sbrk(long); extern char *gettxt(const char *, const char *);
#include <unistd.h>
#undef sbrk
#include <sys/resource.h>
#define RLIMIT_VMEM RLIMIT_AS
typedef unsigned char unchar;
#define environ (*sh_envp())
#define VDSUSP 31
#define tcsetpgrp sh_tcsetpgrp
#define sbrk sh_sbrk
#define malloc sh_malloc
#define free sh_free
#define realloc sh_realloc
#define EFF_ONLY_OK 0
#include <sys/wait.h>
extern pid_t sh_waitpid(pid_t, int *, int);
#define waitpid sh_waitpid
