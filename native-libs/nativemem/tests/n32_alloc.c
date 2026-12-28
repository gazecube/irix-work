/* A block that lifted code filled with numbers, freed and reused by native code (Xlib returning a window title), must
 * not keep the numbers' marks: the title was read as "looTsehc". */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../../../irix-re/recomp/tools/lift64_mem.h"
extern void *irix_malloc(size_t), *irix_calloc(size_t, size_t), *irix_realloc(void *, size_t);
extern void irix_free(void *);
extern size_t malloc_usable_size(void *);
static int check(const char *how, char *(*get)(void))
{
    char out[16], *p, *q;
    int k, n;
    p = irix_malloc(12);                                         /* with its spare bytes as large as the ones below */
    for (k = 0; k < 12; k += 4) ST4((uintptr_t)p + k, 0x11111111, 0);
    free(p);                                                     /* the host's free, as Xlib calls it */
    for (n = 0; n < 50; n++) { q = get(); if (q == p) break; }
    for (k = 0; k < 10; k++) out[k] = (char)LD1((uintptr_t)q + k);
    printf("%-4s %-8s %s block: \"%s\"\n", strcmp(out, "Toolchest") ? "BAD" : "ok", how, q == p ? "the same" : "another", out);
    return strcmp(out, "Toolchest") != 0;
}
static char *m(void) { char *p = malloc(20); strcpy(p, "Toolchest"); return p; }
static char *c(void) { char *p = calloc(1, 20); strcpy(p, "Toolchest"); return p; }
static char *d(void) { return strdup("Toolchest\0         "); }
static char *r(void) { char *p = realloc(malloc(4), 20); strcpy(p, "Toolchest"); return p; }
/* one byte too far (NEdit's list of recent files) must not reach the next block */
static int spare(void)
{
    size_t n, bad = 0;
    for (n = 1; n < 200; n++) {
        char *a = irix_malloc(n), *b = irix_calloc(1, n), *c = irix_realloc(irix_malloc(1), n);
        bad += malloc_usable_size(a) <= n || malloc_usable_size(b) <= n || malloc_usable_size(c) <= n;
        a[n] = b[n] = c[n] = 0;
        irix_free(a); irix_free(b); irix_free(c);
    }
    printf("%-4s room behind blocks of 1 to 199 bytes\n", bad ? "BAD" : "ok");
    return bad != 0;
}
/* numbers keep their marks in a block that grows, up to its last word */
static int grow(void)
{
    int n, k, bad = 0;
    for (n = 4; n < 200; n += 4) {
        char *p = irix_malloc(n);
        for (k = 0; k < n; k += 4) ST4((uintptr_t)p + k, 0x41424344, 0);
        p = irix_realloc(p, n * 3);
        for (k = 0; k < n; k += 4) bad += LD1((uintptr_t)p + k) != 0x41 || LD1((uintptr_t)p + k + 3) != 0x44;
        irix_free(p);
    }
    printf("%-4s numbers in growing blocks\n", bad ? "BAD" : "ok");
    return bad != 0;
}
int main(void) { return spare() | grow() | check("malloc", m) | check("calloc", c) | check("realloc", r) | check("strdup", d); }
