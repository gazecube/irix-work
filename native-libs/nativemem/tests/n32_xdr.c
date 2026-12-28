/* XDR over an IRIX file record: written with one, read back with another (Xsgi's Impact driver crashed in fread on its timing files). */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "../../../irix-re/recomp/tools/lift64_mem.h"
struct ifile;
extern struct ifile *irix_fopen(const char *, const char *);
extern int irix_fclose(struct ifile *), xdr_u_int(void *, unsigned *), xdr_string(void *, char **, unsigned), xdr_double(void *, double *);
extern void irix_xdrstdio_create(void *, struct ifile *, int);
int main(int c, char **v)
{
    char x[64] __attribute__((aligned(8))), b[40], *s = "timing", *r = b; unsigned n = 1234567, m = 0; double d = 71.25, e = 0; int ok; struct ifile *f; unsigned char raw[4] = { 0 }; FILE *h;
    if (c < 2 || !(f = irix_fopen(v[1], "w"))) return 2;
    irix_xdrstdio_create(x, f, 0); ok = xdr_u_int(x, &n) && xdr_string(x, &s, 40) && xdr_double(x, &d); irix_fclose(f);
    if (!(f = irix_fopen(v[1], "r"))) return 2;
    irix_xdrstdio_create(x, f, 1); ok &= xdr_u_int(x, &m) && xdr_string(x, &r, 40) && xdr_double(x, &e); irix_fclose(f);
    h = fopen(v[1], "r"); fread(raw, 1, 4, h); fclose(h); unlink(v[1]);
    ok &= m == n && !strcmp(b, "timing") && e == d && raw[0] == 0 && raw[1] == 0x12 && raw[3] == 0x87;      /* most significant byte first */
    /* a question to the port mapper, filled in by stores of eight bytes, and its answer, one short, read back */
    {
        extern void xdrmem_create(void *, char *, unsigned, int); extern int xdr_pmap(void *, void *), xdr_u_short(void *, void *), xdr_opaque(void *, char *, unsigned);
        char w[64], y[64] __attribute__((aligned(8))); uint32_t p[4] __attribute__((aligned(8))); uint16_t q[4] __attribute__((aligned(8))) = { 0 }; lift_tag t; int k;
        static const unsigned char want[16] = { 0, 5, 0xf7, 0x69, 0, 0, 0, 1, 0, 0, 0, 6, 0, 0, 0, 0 };
        memset(&SH(p), 0, 2); memset(&SH(q), 0, 1);
        ST8((uintptr_t)p, 391017ull << 32 | 1, 0); ST8((uintptr_t)p + 8, 6ull << 32, 0);
        xdrmem_create(y, w, 64, 0); k = xdr_pmap(y, p) && !memcmp(w, want, 16);
        w[0] = w[1] = 0; w[2] = 2; w[3] = (char)0xeb; xdrmem_create(y, w, 64, 1);
        k = k && xdr_u_short(y, q) && LD2((uintptr_t)q, &t) == 747 && LD1((uintptr_t)q) == 2;
        for (m = 0; m < 8; m += 4) ST4((uintptr_t)p + m, 0x61626364, 0);
        xdrmem_create(y, w, 64, 0); k = k && xdr_opaque(y, (char *)p, 8) && !memcmp(w, "abcdabcd", 8);
        ok &= k;
    }
    puts(ok ? "ok" : "BAD"); return !ok;
}
