/* A block that lifted code filled with numbers, freed and reused by native code (Xlib returning a window title), must
 * not keep the numbers' marks: the title was read as "looTsehc". */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../../../irix-re/recomp/tools/lift64_mem.h"
extern void *irix_malloc(size_t);
static int check(const char *how, char *(*get)(void))
{
    char out[16], *p, *q;
    int k, n;
    p = irix_malloc(24);
    for (k = 0; k < 24; k += 4) ST4((uintptr_t)p + k, 0x11111111, 0);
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
int main(void) { return check("malloc", m) | check("calloc", c) | check("realloc", r) | check("strdup", d); }
