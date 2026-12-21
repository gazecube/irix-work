/* LD_PRELOAD probe: files and plug-ins a 32-bit program opens, with the result */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#define N(f) dlsym(RTLD_NEXT, f)
static void say(const char *w, const char *p, long r) { int e = errno; dprintf(2, "OP[%d] %s %s = %ld%s%s\n", getpid(), w, p ? p : "(null)", r, r == -1 ? " " : "", r == -1 ? strerror(e) : ""); errno = e; }
int open(const char *p, int f, ...) { va_list a; va_start(a, f); int m = va_arg(a, int); va_end(a); int r = ((int (*)(const char *, int, int))N("open"))(p, f, m); say("open", p, r); return r; }
int open64(const char *p, int f, ...) { va_list a; va_start(a, f); int m = va_arg(a, int); va_end(a); int r = ((int (*)(const char *, int, int))N("open64"))(p, f, m); say("open64", p, r); return r; }
FILE *fopen(const char *p, const char *m) { FILE *r = ((FILE * (*)(const char *, const char *))N("fopen"))(p, m); say("fopen", p, r ? fileno(r) : -1); return r; }
FILE *fopen64(const char *p, const char *m) { FILE *r = ((FILE * (*)(const char *, const char *))N("fopen64"))(p, m); say("fopen64", p, r ? fileno(r) : -1); return r; }
int access(const char *p, int m) { int r = ((int (*)(const char *, int))N("access"))(p, m); say("access", p, r); return r; }
void *dlopen(const char *p, int m) { void *r = ((void *(*)(const char *, int))N("dlopen"))(p, m); dprintf(2, "OP[%d] dlopen %s = %p %s\n", getpid(), p ? p : "(self)", r, r ? "" : dlerror()); return r; }
void *dlsym_seen;
