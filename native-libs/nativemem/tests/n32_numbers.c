/* number parsing, printing and rounding of the libc layer, called straight.  Known to fail: IRIX prints NaN as nan0x7fffffff. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <float.h>
extern double irix_strtod(const char *, char **); extern long irix_strtol(const char *, char **, int); extern unsigned long irix_strtoul(const char *, char **, int);
extern long long irix_strtoll(const char *, char **, int); extern unsigned long long irix_strtoull(const char *, char **, int);
extern int lift_sprintf(char *, const char *, const uint64_t *); extern int irix_sscanf(const char *, const char *, ...);
extern double irix_frexp(double, int *), irix_modf(double, double *); extern int swapRM(int);
extern int fp_class_d(double);
static uint64_t D(double d) { uint64_t u; memcpy(&u, &d, 8); return u; }
static int bad, all;
#define OK(what, c) do { all++; if (!(c)) { bad++; printf("WRONG  %s\n", what); } } while (0)
static void P(const char *want, const char *fmt, uint64_t a, uint64_t b, uint64_t c, uint64_t d) { uint64_t r[8] __attribute__((aligned(16))) = { a, b, c, d }; char o[256]; int n = lift_sprintf(o, fmt, r); all++; if (strcmp(o, want) || n != (int)strlen(want)) { bad++; printf("WRONG  printf %s -> \"%s\", should be \"%s\"\n", fmt, o, want); } }
int main(void)
{
    static const double v[] = { 0, 1, -1, .1, 6.5, 5.0, 1e22, 1e23, 123456789.125, 2.2250738585072014e-308, 4.9e-324, 1.7976931348623157e308, 3.14159265358979312, 1e-7 };
    char s[400], *e; int k, x; double w; long l; long long ll;
    for (k = 0; k < (int)(sizeof v / sizeof *v); k++) {
        sprintf(s, "%.17g", v[k]); OK(s, irix_strtod(s, &e) == v[k] && !*e);
        uint64_t r[2] = { D(v[k]) }; char o[400]; lift_sprintf(o, "%.17g", r); OK(o, !strcmp(o, s));
        w = irix_frexp(v[k], &x); OK("frexp", ldexp(w, x) == v[k] && (v[k] == 0 || (fabs(w) >= .5 && fabs(w) < 1)));
        double whole, part = irix_modf(v[k], &whole); OK("modf", whole + part == v[k] && whole == trunc(v[k]));
        float f = 0; double g = 0; sprintf(s, "%.17g", v[k]); OK("sscanf %lf", irix_sscanf(s, "%lf", &g) == 1 && g == v[k]);
    }
    OK("strtod with rest", irix_strtod("  6.5000xyz", &e) == 6.5 && !strcmp(e, "xyz")); OK("strtod without number", irix_strtod("abc", &e) == 0 && !strcmp(e, "abc"));
    OK("strtod 1e", irix_strtod("1e+", &e) == 1 && !strcmp(e, "e+")); OK("strtod \"0x10\" is 0 and leaves x10", irix_strtod("0x10", &e) == 0 && !strcmp(e, "x10"));
    OK("strtod \"infinity\" is no number", irix_strtod("infinity", &e) == 0 && !strcmp(e, "infinity")); OK("strtod \"nancy\" is no number", irix_strtod("nancy", &e) == 0 && !strcmp(e, "nancy"));
    OK("strtol", irix_strtol("-2147483648", &e, 10) == INT32_MIN); OK("strtol too large", irix_strtol("99999999999", &e, 10) == INT32_MAX); OK("strtol hex", irix_strtol("0x7f", &e, 0) == 127); OK("strtol octal", irix_strtol("0777", &e, 0) == 511);
    OK("strtol 0b1", irix_strtol("0b1", &e, 0) == 0 && !strcmp(e, "b1")); OK("strtoul", irix_strtoul("4294967295", &e, 10) == 0xffffffffu); OK("strtoll", irix_strtoll("-9223372036854775807", &e, 10) == -9223372036854775807LL); OK("strtoull", irix_strtoull("ffffffffffffffff", &e, 16) == ~0ull);
    P("7 6.500 abc", "%d %.3f %s", 7, D(6.5), (uintptr_t)"abc", 0); P("-1 4294967295 ffffffff", "%d %u %x", ~0ull, ~0ull, ~0ull, 0); P("1234567890123 -5", "%lld %d", 1234567890123LL, -5ull, 0, 0);
    P("  -3|0042|+1.5e+00", "%*d|%04d|%+.1e", 4, -3ull, 42, D(1.5)); P("65535 -1 200", "%hu %hd %d", 0xffff, 0xffff, 200, 0); P("0.33 1", "%.*f %d", 2, D(1 / 3.), 1, 0);
    P("1.500000", "%Lf", D(1.5), D(0), 0, 0); P("7 1.5", "%d %.1Lf", 7, 0, D(1.5), D(0)); P("inf -inf", "%f %f", D(INFINITY), D(-INFINITY), 0, 0); P("nan0x7fffffff", "%f", D(__builtin_nan("0x7ffffffffffff")), 0, 0, 0);
    P("0x1f 017 %", "%#x %#o %%", 31, 15, 0, 0); P("5 2", "%2$d %1$d", 2, 5, 0, 0);
    { static const double in[] = { 2.5, -2.5 }; static const long want[4][2] = { { 2, -2 }, { 2, -2 }, { 3, -2 }, { 2, -3 } };
      for (k = 0; k < 4; k++) { volatile double a = in[0], b = in[1]; volatile long p, q; swapRM(k); p = lrint(a); q = lrint(b); x = swapRM(0); OK("swapRM", p == want[k][0] && q == want[k][1] && x == k); } }
    OK("fp_class_d", fp_class_d(1.0) == 4 && fp_class_d(-0.0) == 9 && fp_class_d(INFINITY) == 2 && fp_class_d(4.9e-324) == 6);
    printf("%d layer checks, %d wrong\n", all, bad); (void)l; (void)ll; return 0;
}
