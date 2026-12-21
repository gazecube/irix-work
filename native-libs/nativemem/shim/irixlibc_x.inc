/* Xlib where IRIX's differs in what it hands to the program (included by irixlibc64.c). */

/* ---- images ----------------------------------------------------------------------------------------------------
 * On IRIX an image is most significant byte and bit first, like the machine: a program may store pixels as 32-bit words
 * or as the bytes A B G R and mean the same.  Images are given out in that order; what lifted code stored in one is
 * read back as the bytes a big-endian machine has there (lm_wire), and Xlib converts for the server. */
static int img_bytes(const XImage *i) { return i->bytes_per_line * i->height * (i->format == ZPixmap ? 1 : i->depth); }
static int img_simple(const XImage *i) { return i->byte_order == MSBFirst && (i->bits_per_pixel == 8 || i->bits_per_pixel == 16 || i->bits_per_pixel == 32) && i->format == ZPixmap; }
static unsigned long img_get(XImage *i, int x, int y)
{
    static unsigned long (*native)(XImage *, int, int);
    if (img_simple(i)) {
        uintptr_t a = (uintptr_t)i->data + (uintptr_t)(y * i->bytes_per_line + x * (i->bits_per_pixel / 8));
        uint32_t v = 0;
        int n;
        for (n = 0; n < i->bits_per_pixel / 8; n++) v = v << 8 | LD1(a + (uintptr_t)n);
        return i->depth >= 32 ? v : v & ((1u << i->depth) - 1);
    }
    lm_tobytes(i->data, (size_t)img_bytes(i));
    if (!native) { XImage t = *i; XInitImage(&t); native = t.f.get_pixel; }
    { XImage t = *i; XInitImage(&t); return t.f.get_pixel(&t, x, y); }
}
static int img_put(XImage *i, int x, int y, unsigned long v)
{
    if (img_simple(i)) {
        uintptr_t a = (uintptr_t)i->data + (uintptr_t)(y * i->bytes_per_line + x * (i->bits_per_pixel / 8));
        int n = i->bits_per_pixel / 8;
        while (n--) { ST1(a + (uintptr_t)n, (uint8_t)v); v >>= 8; }
        return 1;
    }
    lm_tobytes(i->data, (size_t)img_bytes(i));
    { XImage t = *i; int r; XInitImage(&t); r = t.f.put_pixel(&t, x, y, v); lm_raw(i->data, img_bytes(i)); return r; }
}
static void img_init(XImage *i);
static XImage *img_sub(XImage *i, int x, int y, unsigned w, unsigned h)
{
    XImage t = *i, *r;
    lm_tobytes(i->data, (size_t)img_bytes(i));
    XInitImage(&t);
    r = t.f.sub_image(&t, x, y, w, h);
    if (r) { img_init(r); lm_raw(r->data, img_bytes(r)); }
    return r;
}
static int img_add(XImage *i, long v)
{
    XImage t = *i;
    int r;
    lm_tobytes(i->data, (size_t)img_bytes(i));
    XInitImage(&t);
    r = t.f.add_pixel(&t, v);
    lm_raw(i->data, img_bytes(i));
    return r;
}
static void img_init(XImage *i)
{
    XInitImage(i);
    i->f.get_pixel = img_get; i->f.put_pixel = img_put; i->f.sub_image = img_sub; i->f.add_pixel = img_add;
}
int irix_XInitImage(XImage *i) { int r = XInitImage(i); if (r) img_init(i); return r; }
XImage *irix_XCreateImage(Display *d, Visual *v, unsigned depth, int fmt, int off, char *data, unsigned w, unsigned h, int pad, int bpl)
{
    XImage *i = XCreateImage(d, v, depth, fmt, off, data, w, h, pad, bpl);
    if (!i) return 0;
    i->byte_order = i->bitmap_bit_order = MSBFirst;
    img_init(i);
    sh_clear(i, sizeof *i);
    return i;
}
int irix_XPutImage(Display *d, Drawable to, GC gc, XImage *i, int sx, int sy, int dx, int dy, unsigned w, unsigned h)
{
    XImage t = *i;
    void *c;
    int r;
    t.data = (char *)lm_wire(i->data, (size_t)img_bytes(i), &c);
    XInitImage(&t);
    r = XPutImage(d, to, gc, &t, sx, sy, dx, dy, w, h);
    free(c);
    return r;
}
static XImage *img_out(XImage *i)                                    /* an image from the server, turned into that order */
{
    long k, n;
    unsigned char *b;
    if (!i) return 0;
    n = img_bytes(i);
    b = (unsigned char *)i->data;
    if (i->bits_per_pixel == 1 || i->format != ZPixmap) {
        if (i->bitmap_bit_order == LSBFirst && i->byte_order == LSBFirst)
            for (k = 0; k < n; k++) { unsigned char c = b[k]; c = (unsigned char)(c << 4 | c >> 4); c = (unsigned char)((c & 0x33) << 2 | (c >> 2 & 0x33)); b[k] = (unsigned char)((c & 0x55) << 1 | (c >> 1 & 0x55)); }
    } else if (i->byte_order == LSBFirst) {
        if (i->bits_per_pixel == 32) for (k = 0; k + 4 <= n; k += 4) { uint32_t v; memcpy(&v, b + k, 4); v = __builtin_bswap32(v); memcpy(b + k, &v, 4); }
        else if (i->bits_per_pixel == 16) for (k = 0; k + 2 <= n; k += 2) { uint16_t v; memcpy(&v, b + k, 2); v = __builtin_bswap16(v); memcpy(b + k, &v, 2); }
    }
    i->byte_order = i->bitmap_bit_order = MSBFirst;
    img_init(i);
    sh_clear(i, sizeof *i);
    sh_clear(b, (size_t)n);
    lm_raw(b, n);
    return i;
}
XImage *irix_XGetImage(Display *d, Drawable w, int x, int y, unsigned wd, unsigned h, unsigned long m, int f) { return img_out(XGetImage(d, w, x, y, wd, h, m, f)); }

/* ---- colours: SGI's names ("SGIVeryLightGray") are in IRIX's rgb.txt, which the servers here do not read --------- */
static int rgb_name(const char *name, XColor *c)
{
    static struct { char n[40]; unsigned char v[3]; } *tab;
    static int cnt = -1;
    char q[40];
    int k, o = 0;
    if (cnt < 0) {
        FILE *f = fopen("/usr/lib/X11/rgb.txt", "r");
        char l[200];
        cnt = 0;
        if (f) {
            while (fgets(l, sizeof l, f)) {
                int r, g, b, at = 0;
                if (sscanf(l, "%d %d %d %n", &r, &g, &b, &at) < 3 || !at) continue;
                if (!(cnt & 255)) tab = realloc(tab, (size_t)(cnt + 256) * sizeof *tab);
                for (o = 0; l[at] && l[at] != '\n' && o < 39; at++) if (l[at] != ' ' && l[at] != '\t' && l[at] != '\r') tab[cnt].n[o++] = (char)tolower((unsigned char)l[at]);
                tab[cnt].n[o] = 0;
                tab[cnt].v[0] = (unsigned char)r; tab[cnt].v[1] = (unsigned char)g; tab[cnt].v[2] = (unsigned char)b;
                cnt++;
            }
            fclose(f);
        }
    }
    for (o = k = 0; name[k] && o < 39; k++) if (name[k] != ' ') q[o++] = (char)tolower((unsigned char)name[k]);
    q[o] = 0;
    for (k = 0; k < cnt; k++) if (!strcmp(tab[k].n, q)) {
        c->red = (unsigned short)(tab[k].v[0] * 257); c->green = (unsigned short)(tab[k].v[1] * 257); c->blue = (unsigned short)(tab[k].v[2] * 257);
        c->flags = DoRed | DoGreen | DoBlue;
        return 1;
    }
    return 0;
}
static void color_out(XColor *o)
{
    static const uint16_t f[] = { (uint16_t)offsetof(XColor, pixel), sizeof(long), offsetof(XColor, red), 2, offsetof(XColor, green), 2, offsetof(XColor, blue), 2, offsetof(XColor, flags), 1, 0xffff };
    if (o) lm_mark((uintptr_t)o, f, sizeof *o, 1);
}
#define COLORCALL(own, call) \
    XColor a, b; \
    memset(&a, 0, sizeof a); memset(&b, 0, sizeof b); \
    if (!(call)) { if (*n == '#' || !rgb_name(n, &b)) return 0; a = b; own; }
Status irix_XParseColor(Display *d, Colormap m, const char *n, XColor *x)
{
    COLORCALL((void)0, XParseColor(d, m, n, &a))
    sh_clear(x, sizeof *x); *x = a; color_out(x);
    return 1;
}
Status irix_XLookupColor(Display *d, Colormap m, const char *n, XColor *e, XColor *s)
{
    COLORCALL((void)0, XLookupColor(d, m, n, &b, &a))
    sh_clear(e, sizeof *e); *e = b; color_out(e);
    sh_clear(s, sizeof *s); *s = a; color_out(s);
    return 1;
}
Status irix_XAllocNamedColor(Display *d, Colormap m, const char *n, XColor *s, XColor *e)
{
    COLORCALL(if (!XAllocColor(d, m, &a)) return 0, XAllocNamedColor(d, m, n, &a, &b))
    sh_clear(s, sizeof *s); *s = a; color_out(s);
    sh_clear(e, sizeof *e); *e = b; color_out(e);
    return 1;
}
