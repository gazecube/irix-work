/* Linux functions that write into marked memory (irixlibc_marks.inc): text has to stay text and numbers numbers */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#define IMG ((char*)0)
#include "../../../irix-re/recomp/tools/lift64_mem.h"
extern char *irix_strcpy(char *, const char *);
static char b[64] __attribute__((aligned(16)));
static void numbers(void) { for (int i = 0; i < 64; i += 4) ST4((uintptr_t)b + i, 0x01020304, 0); }
static const char *see(int at) { static char o[64]; int i; for (i = 0; i < 40; i++) if (!(o[i] = LD1((uintptr_t)b + at + i))) break; o[i] = 0; return o; }
#define T(name, at, want, call) do { numbers(); call; printf("%-10s %-22s %s\n", name, see(at), strcmp(see(at), want) ? "BAD" : "ok"); } while (0)

extern int irix_sscanf(const char *, const char *, ...), irix_getdomainname(char *, int), irix_wctomb(char *, int), irix_mbtowc(int *, const char *, unsigned); extern unsigned irix_strxfrm(char *, const char *, unsigned), irix_mbstowcs(int *, const char *, unsigned); extern long irix_time(int *); extern double irix_frexp(double, int *), irix_modf(double, double *); extern void irix_qsort(void *, unsigned, unsigned, int (*)(const void *, const void *)), irix_swab(const void *, void *, long); extern void *irix_memccpy(void *, const void *, int, unsigned); extern char *irix_strtok_r(char *, const char *, char **);
static int bad; static void ok(const char *n, int is) { if (!is) { printf("BAD %s\n", n); bad++; } }
static void zeros(void) { for (int i = 0; i < 64; i += 8) ST8((uintptr_t)b + i, 0, 0); }
static unsigned g4(int o) { lift_tag t; return LD4((uintptr_t)b + o, &t); } static double g8(int o) { lift_tag t; union { uint64_t u; double d; } x; x.u = LD8((uintptr_t)b + o, &t); return x.d; } static float gf(int o) { union { uint32_t u; float f; } x; x.u = g4(o); return x.f; }
static char lb[8][12] __attribute__((aligned(8))); static int byname(const void *a, const void *c) { int i, x, y; for (i = 0; i < 12; i++) { x = LD1((uintptr_t)a + i); y = LD1((uintptr_t)c + i); if (x != y || !x) return x - y; } return 0; }
int main(void) { int r, i, k; char s[40]; static const char *w[8] = { "zebra", "indigo", "octane", "a", "fuel", "onyx2", "crimson", "o2" };
  for (k = 0; k < 2; k++) { void (*pre)(void) = k ? zeros : numbers; printf("-- memory %s before\n", k ? "cleared" : "with numbers");
    pre(); r = irix_sscanf("6.0 1-jan-0 x", "%*s %s", b + 3); ok("%*s %s", r == 1 && !strcmp(see(3), "1-jan-0"));
    pre(); r = irix_sscanf("FEATURE demo 6.0 77", "%s %s %s %d", b, b + 9, b + 18, b + 28); ok("four things", r == 4 && !strcmp(see(0), "FEATURE") && !strcmp(see(9), "demo") && !strcmp(see(18), "6.0") && g4(28) == 77);
    pre(); r = irix_sscanf("abc,def;12", "%[^,],%2c%*c;%d", b + 1, b + 8, b + 20); ok("%[ %2c", r == 3 && !strcmp(see(1), "abc") && LD1((uintptr_t)b + 8) == 'd' && LD1((uintptr_t)b + 9) == 'e' && g4(20) == 12);
    pre(); r = irix_sscanf("image/x-rgb; imgview %s", "%79[^;]%n", b, b + 16); { lift_tag t; ok("%79[^;]%n", r == 1 && !strcmp(see(0), "image/x-rgb") && g4(16) == 11); }
    pre(); r = irix_sscanf("abcdefgh 12345", "%5s%s %3d", b, b + 8, b + 16); ok("%5s%s %3d", r == 3 && !strcmp(see(0), "abcde") && !strcmp(see(8), "fgh") && g4(16) == 123);
    pre(); r = irix_sscanf("abcdef,x", "%*3s%2[a-z]%s", b, b + 8); ok("%*3s%2[a-z]", r == 2 && !strcmp(see(0), "de") && !strcmp(see(8), "f,x"));
    pre(); r = irix_sscanf("7 -8 1.5 2.25 x", "%d %hd %f %lf%n", b, b + 6, b + 12, b + 16, b + 24); { lift_tag t; ok("%d %hd %f %lf %n", r == 4 && g4(0) == 7 && (int16_t)LD2((uintptr_t)b + 6, &t) == -8 && gf(12) == 1.5f && g8(16) == 2.25 && g4(24) == 13); }
    pre(); r = irix_sscanf("9000000000 3.125", "%lld %Lf", b, b + 16); { lift_tag t; ok("%lld %Lf", r == 2 && LD8((uintptr_t)b, &t) == 9000000000ull && g8(16) == 3.125 && g8(24) == 0); }
    pre(); r = irix_sscanf("12 zz", "%d %d", b, b + 4); ok("stops at the wrong place", r == 1 && g4(0) == 12 && g4(4) == (k ? 0 : 0x01020304)); r = irix_sscanf("", "%s", b); ok("nothing there", r == -1); r = irix_sscanf("50%x", "%d%%%s", b, b + 8); ok("%%", r == 2 && g4(0) == 50 && !strcmp(see(8), "x"));
    pre(); irix_time((int *)(b + 4)); ok("time beside a neighbour", g4(4) > 1700000000 && g4(0) == (k ? 0 : 0x01020304)); pre(); ok("frexp", irix_frexp(12, (int *)(b + 4)) == .75 && g4(4) == 4 && g4(0) == (k ? 0 : 0x01020304)); pre(); ok("modf", irix_modf(3.5, (double *)(b + 8)) == .5 && g8(8) == 3);
    pre(); irix_strxfrm(b + 1, "sgi", 30); ok("strxfrm", !strcmp(see(1), "sgi")); pre(); irix_mbstowcs((int *)(b + 4), "ab", 5); ok("mbstowcs", g4(4) == 'a' && g4(8) == 'b' && g4(12) == 0); pre(); irix_wctomb(b + 5, 'q'); irix_mbtowc((int *)(b + 12), "z", 1); ok("wctomb, mbtowc", LD1((uintptr_t)b + 5) == 'q' && g4(12) == 'z');
    pre(); irix_swab("badcfehg", b, 8); ST1((uintptr_t)b + 8, 0); ok("swab", !strcmp(see(0), "abcdefgh")); pre(); irix_memccpy(b + 2, "one:two", ':', 7); ST1((uintptr_t)b + 6, 0); ok("memccpy", !strcmp(see(2), "one:")); }
  for (i = 0; i < 8; i++) { for (k = 0; k < 12; k += 4) ST4((uintptr_t)lb[i] + k, 0, 0); for (k = 0; w[i][k]; k++) ST1((uintptr_t)lb[i] + k, w[i][k]); }
  irix_qsort(lb, 8, 12, byname); { char o[99] = "", c[2] = ""; for (i = 0; i < 8; i++) { for (k = 0; k < 12 && (c[0] = LD1((uintptr_t)lb[i] + k)); k++) strcat(o, c); strcat(o, " "); } printf("   %s\n", o); ok("qsort of names", !strcmp(o, "a crimson fuel indigo o2 octane onyx2 zebra ")); }
  printf("%d wrong\n", bad); return bad; }
