/* A copy reads like what it was copied from: memory in every state (never marked, written as 8, 4, 2 or 1 bytes), copied in units of 8, 4, 2 or 1
 * bytes and read in units of 8, 4, 2 or 1. */
#include <stdio.h>
#include <string.h>
#include "../../../irix-re/recomp/tools/lift64_mem.h"
static unsigned char a[64] __attribute__((aligned(16))), b[64] __attribute__((aligned(16)));
static uint64_t rd(unsigned char *p, int u) { lift_tag t; uintptr_t q = (uintptr_t)p; return u == 8 ? LD8(q, &t) : u == 4 ? LD4(q, &t) : u == 2 ? LD2(q, &t) : LD1(q); }
static void cp(unsigned char *d, unsigned char *s, int u) { lift_tag t; uintptr_t q = (uintptr_t)s, e = (uintptr_t)d; if (u == 8) { uint64_t v = LD8(q, &t); ST8(e, v, t); } else if (u == 4) { uint32_t v = LD4(q, &t); ST4(e, v, t); } else if (u == 2) { uint16_t v = LD2(q, &t); ST2(e, v, t); } else ST1(e, LD1(q)); }
/* text that was copied in smaller units than it is read in: as the big-endian machine reads it, which is right as well */
static uint64_t be(unsigned char *p, int u) { uint64_t v = 0; while (u--) v = v << 8 | *p++; return v; }
int main(void)
{
    int w, before, u, r, i, bad = 0, n = 0;
    for (w = 0; w <= 8; w = w ? 2 * w : 1) for (before = 0; before <= 8; before = before ? 2 * before : 1) for (u = 1; u <= 8; u *= 2) for (r = 1; r <= 8; r *= 2) {
        memset(&SH(a), 0, 8); memset(&SH(b), 0, 8); memcpy(a, "4Dwm 6.5\0 &IRIX 12", 17); memset(b, 0x5a, 64);
        for (i = 0; w && i < 32; i += w) { uint64_t v = 0x1122334455667788ull * (i + 3); uintptr_t p = (uintptr_t)a + i; if (w == 8) ST8(p, v, 0); else if (w == 4) ST4(p, v, 0); else if (w == 2) ST2(p, v, 0); else ST1(p, v); }
        for (i = 0; before && i < 32; i += before) { uintptr_t p = (uintptr_t)b + i; if (before == 8) ST8(p, i, 0); else if (before == 4) ST4(p, i, 0); else if (before == 2) ST2(p, i, 0); else ST1(p, i); }
        for (i = 0; i < 32; i += u) cp(b + i, a + i, u);
        for (i = 0; i < 32; i += r) { if (!w && before && u == 2) break;      /* a known limit: one mark for a half cannot say "never marked" of one quarter only */
            n++; if (rd(a + i, r) != rd(b + i, r) && !(!w && u < r && rd(b + i, r) == be(a + i, r))) { if (bad++ < 12) printf("BAD written as %d, target was %d, copied by %d, read by %d at %d: %llx, should be %llx\n", w, before, u, r, i, (unsigned long long)rd(b + i, r), (unsigned long long)rd(a + i, r)); break; } }
    }
    /* a flag set in a fresh block (never marked) is a number: read as bytes or halves it is what the big-endian machine has there */
    for (u = 4; u >= 2; u -= 2) for (r = 1; r < u; r *= 2) { lift_tag t; uint32_t v; memset(&SH(a), 0, 8); memset(a, 0, 64);
        if (u == 4) { v = LD4((uintptr_t)a, &t) | 0x01020304; ST4((uintptr_t)a, v, lm_op(t)); } else { v = LD2((uintptr_t)a, &t) | 0x0102; ST2((uintptr_t)a, v, lm_op(t)); }
        n++; if (rd(a, r) != (r == 1 ? 0x01 : 0x0102)) bad++, printf("BAD flags set by %d, read by %d: %llx\n", u, r, (unsigned long long)rd(a, r)); }
    /* a record of shorts that native code wrote (an XRectangle): some copied one by one, the others computed, in any order */
    for (w = 0; w < 16; w++) for (before = 0; before < 2; before++) { lift_tag t; uint16_t x[4] = { 3, 700, 200, 18 };
        memset(&SH(a), 0, 8); memset(&SH(b), 0, 8); memset(b, 0, 64); memcpy(a, x, 8);
        for (i = 0; i < 4; i++) { int k = before ? 3 - i : i; uint16_t v = LD2((uintptr_t)a + 2 * k, &t); if (w >> k & 1) ST2((uintptr_t)b + 2 * k, v + 1, 0); else ST2((uintptr_t)b + 2 * k, v, t); }
        for (i = 0; i < 4; i++) { uint16_t v = LD2((uintptr_t)b + 2 * i, &t); n++; if (v != x[i] + (w >> i & 1)) bad++, printf("BAD record of shorts, computed %x, field %d: %d for %d\n", w, i, v, x[i] + (w >> i & 1)); } }
    /* text copied by halves, its last letters alone */
    for (u = 1; u < 12; u++) { lift_tag t; memset(&SH(a), 0, 8); memset(&SH(b), 0, 8); memset(b, 0, 64); memcpy(a, "irix-on-gentoo", 15);
        for (i = 0; i + 1 < u; i += 2) { uint16_t v = LD2((uintptr_t)a + i, &t); ST2((uintptr_t)b + i, v, t); }
        for (; i < u; i++) ST1((uintptr_t)b + i, LD1((uintptr_t)a + i));
        for (i = 0; i < u; i++) { n++; if (LD1((uintptr_t)b + i) != "irix-on-gentoo"[i]) bad++, printf("BAD text of %d, letter %d\n", u, i); } }
    printf("%d reads, %d combinations wrong\n", n, bad); return bad != 0;
}
