/* XDR over an IRIX file record: written with one, read back with another (Xsgi's Impact driver crashed in fread on its timing files). */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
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
    puts(ok ? "ok" : "BAD"); return !ok;
}
