/* Unaligned copies keep text text and numbers numbers, whatever the addresses. */
#include <stdio.h>
#include <string.h>
#include "../../../irix-re/recomp/tools/lift64_mem.h"
extern void *irix_malloc(size_t), irix_free(void *);
static int bad;
#define T(x) do { int v_ = !!(x); bad |= !v_; if (!v_) printf("BAD  %s (from %d to %d)\n", #x, f, d); n++; } while (0)
int main(void)
{
    static const char text[] = "openhiddenvisible";
    int f, d, k, n = 0;
    lift_tag t;
    for (f = 0; f < 8; f++) for (d = 0; d < 8; d++) for (k = 0; k < 2; k++) {
        char *s = irix_malloc(48), *o = irix_malloc(48);
        uintptr_t a = (uintptr_t)s + 8 + (uintptr_t)f, b = (uintptr_t)o + 8 + (uintptr_t)d;
        int j;
        uint32_t w;
        uint64_t q;
        /* text, written by lifted code (k = 1) or by native code (k = 0): as a word, then as a doubleword */
        if (k) for (j = 0; j < 16; j++) ST1(a + j, (uint8_t)text[j]); else memcpy((void *)a, text, 16);
        if (!k && !(f & 3) && !(d & 3)) goto numbers;     /* aligned to aligned out of unmarked memory: taken for a number, on purpose */
        w = LDU4(a, &t); STU4(b, w, t);
        T(!memcmp((void *)b, "open", 4));
        T(LD1(b) == 'o' && LD1(b + 1) == 'p' && LD1(b + 2) == 'e' && LD1(b + 3) == 'n');
        q = LDU8(a, &t); STU8(b, q, t);
        T(!memcmp((void *)b, "openhidd", 8));
        for (j = 0; j < 8; j++) T(LD1(b + j) == (uint8_t)text[j]);
    numbers:
        /* numbers at any address: the same number comes back */
        STU4(a, 0x01020304, 0); w = LDU4(a, &t); T(w == 0x01020304); STU4(b, w, t); T(LDU4(b, &t) == 0x01020304);
        STU8(a, 0x1112131415161718ull, 0); q = LDU8(a, &t); T(q == 0x1112131415161718ull); STU8(b, q, t); T(LDU8(b, &t) == 0x1112131415161718ull);
        /* a structure of shorts (XRectangle) moved with word copies, both ends on even addresses */
        if (!(f & 1) && !(d & 1)) {
            for (j = 0; j < 4; j++) ST2(a + 2 * j, (uint16_t)(0x100 * j + 7), 0);
            for (j = 0; j < 8; j += 4) { w = LDU4(a + j, &t); STU4(b + j, w, t); }
            for (j = 0; j < 4; j++) T(LD2(b + 2 * j, &t) == 0x100 * j + 7 && ((unsigned short *)b)[j] == 0x100 * j + 7);
        }
        irix_free(s); irix_free(o);
    }
    printf("%d checks, %s\n", n, bad ? "BAD" : "ok");
    return bad;
}
