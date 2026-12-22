/* screenshot [FILE.png] : the screen as the monitor shows it, with every layer.
 *
 * The usual tools ask for the root window, which has the normal 24-bit layer only: a window in one of the 8-bit layers (SGI's
 * colour scheme browser, IRIS GL programs, popup menus) is missing from their pictures.  This one takes the normal layer from
 * the root window, then goes through all windows from the bottom up and puts each one's own pixels in its place, through its own
 * colormap, leaving out the transparent ones, within the shape of the window and of its parents.
 *
 * Without FILE: YYYY-MM-DD-HHMMSS_WxH_screenshot.png in the home folder; the name is printed.
 * The bell says that the picture has been written. */
#include <errno.h>
#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/Xregion.h>
#include <X11/extensions/shape.h>

static Display *dpy;
static int W, H, shapes;
static XImage *base;                                   /* the normal layer */
static unsigned char *out;                             /* W * H * 3 */
static long *ov;                                       /* SERVER_OVERLAY_VISUALS: visual, kind (1: a transparent pixel), its value, layer */
static unsigned long nov;

static int xerr(Display *d, XErrorEvent *e) { (void)d; (void)e; return 0; }

static Region rect(int x, int y, int w, int h)
{
    Region r = XCreateRegion();
    XRectangle q;
    int x2 = x + w > W ? W : x + w, y2 = y + h > H ? H : y + h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x2 <= x || y2 <= y) return r;
    q.x = (short)x; q.y = (short)y; q.width = (unsigned short)(x2 - x); q.height = (unsigned short)(y2 - y);
    XUnionRectWithRegion(&q, r, r);
    return r;
}

static unsigned char channel(unsigned long p, unsigned long mask)
{
    unsigned long v = p & mask;
    if (!mask) return 0;
    while (!(mask & 1)) { mask >>= 1; v >>= 1; }
    return (unsigned char)(v * 255 / mask);
}

static void from_base(Region r)
{
    long k;
    int x, y;
    for (k = 0; k < r->numRects; k++)
        for (y = r->rects[k].y1; y < r->rects[k].y2; y++)
            for (x = r->rects[k].x1; x < r->rects[k].x2; x++) {
                unsigned long p = XGetPixel(base, x, y);
                unsigned char *o = out + 3 * ((long)y * W + x);
                o[0] = channel(p, base->red_mask); o[1] = channel(p, base->green_mask); o[2] = channel(p, base->blue_mask);
            }
}

/* a window outside the normal layer: x, y is where its inside begins */
static void from_window(Window w, const XWindowAttributes *a, int x, int y, Region r)
{
    int x1 = r->extents.x1, y1 = r->extents.y1, i, j, clear = 0, n = 0;
    unsigned long t = 0, u;
    XColor *c = 0;
    XImage *im = XGetImage(dpy, w, x1 - x, y1 - y, (unsigned)(r->extents.x2 - x1), (unsigned)(r->extents.y2 - y1), AllPlanes, ZPixmap);
    long k;
    if (!im) return;
    for (u = 0; u + 3 < nov; u += 4)
        if ((VisualID)ov[u] == a->visual->visualid && ov[u + 1] == 1) { clear = 1; t = (unsigned long)ov[u + 2]; }
    if (a->visual->class != TrueColor && a->visual->class != DirectColor) {
        n = a->visual->map_entries;
        c = calloc((size_t)n, sizeof *c);
        for (i = 0; i < n; i++) c[i].pixel = (unsigned long)i;
        if (a->colormap) XQueryColors(dpy, a->colormap, c, n);
    }
    for (k = 0; k < r->numRects; k++)
        for (j = r->rects[k].y1; j < r->rects[k].y2; j++)
            for (i = r->rects[k].x1; i < r->rects[k].x2; i++) {
                unsigned long p = XGetPixel(im, i - x1, j - y1);
                unsigned char *o = out + 3 * ((long)j * W + i);
                if (clear && p == t) continue;
                if (c) { if (p < (unsigned long)n) { o[0] = (unsigned char)(c[p].red >> 8); o[1] = (unsigned char)(c[p].green >> 8); o[2] = (unsigned char)(c[p].blue >> 8); } }
                else { o[0] = channel(p, a->visual->red_mask); o[1] = channel(p, a->visual->green_mask); o[2] = channel(p, a->visual->blue_mask); }
            }
    free(c);
    XDestroyImage(im);
}

/* w in its parent, whose inside begins at px, py and is visible within `in` */
static void window(Window w, int px, int py, Region in, int depth)
{
    XWindowAttributes a;
    Region r, inner;
    Window q, *kid = 0;
    unsigned n = 0, i;
    int x, y;
    if (!XGetWindowAttributes(dpy, w, &a) || a.map_state != IsViewable || a.class == InputOnly) return;
    x = px + a.x + a.border_width; y = py + a.y + a.border_width;
    r = rect(x - a.border_width, y - a.border_width, a.width + 2 * a.border_width, a.height + 2 * a.border_width);
    if (shapes && depth < 3) {                         /* programs shape their own windows, not every button in them */
        int bs = 0, cs, bx, by, cx, cy, m = 0, o;
        unsigned bw, bh, cw, ch;
        XRectangle *s;
        if (XShapeQueryExtents(dpy, w, &bs, &bx, &by, &bw, &bh, &cs, &cx, &cy, &cw, &ch) && bs && (s = XShapeGetRectangles(dpy, w, ShapeBounding, &m, &o))) {
            Region z = XCreateRegion();
            int k;
            for (k = 0; k < m; k++) XUnionRectWithRegion(&s[k], z, z);
            XOffsetRegion(z, x, y);
            XIntersectRegion(r, z, r);
            XDestroyRegion(z);
            XFree(s);
        }
    }
    XIntersectRegion(r, in, r);
    if (XEmptyRegion(r)) { XDestroyRegion(r); return; }
    inner = rect(x, y, a.width, a.height);
    XIntersectRegion(inner, r, inner);
    if (a.depth == base->depth) from_base(r);
    else if (!XEmptyRegion(inner)) from_window(w, &a, x, y, inner);
    if (XQueryTree(dpy, w, &q, &q, &kid, &n)) {
        for (i = 0; i < n; i++) window(kid[i], x, y, inner, depth + 1);
        if (kid) XFree(kid);
    }
    XDestroyRegion(r);
    XDestroyRegion(inner);
}

static int save(const char *path)
{
    FILE *f = fopen(path, "wb");
    png_structp p = f ? png_create_write_struct(PNG_LIBPNG_VER_STRING, 0, 0, 0) : 0;
    png_infop i = p ? png_create_info_struct(p) : 0;
    int y;
    if (!i || setjmp(png_jmpbuf(p))) { fprintf(stderr, "screenshot: %s: %s\n", path, strerror(errno)); if (f) fclose(f); return 1; }
    png_init_io(p, f);
    png_set_compression_level(p, 3);
    png_set_IHDR(p, i, (png_uint_32)W, (png_uint_32)H, 8, PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_write_info(p, i);
    for (y = 0; y < H; y++) png_write_row(p, out + 3L * W * y);
    png_write_end(p, i);
    png_destroy_write_struct(&p, &i);
    if (fflush(f) || fsync(fileno(f)) || fclose(f)) { fprintf(stderr, "screenshot: %s: %s\n", path, strerror(errno)); return 1; }
    return 0;
}

int main(int argc, char **argv)
{
    char name[4096], day[64];
    Window root, q, *kid = 0;
    unsigned n = 0, i;
    unsigned long left;
    unsigned char *v = 0;
    Region all;
    Atom t;
    int e, f;
    time_t now = time(0);
    if (argc > 2 || (argc == 2 && argv[1][0] == '-')) { fprintf(stderr, "usage: screenshot [file.png]\n"); return 2; }
    if (!(dpy = XOpenDisplay(0))) { fprintf(stderr, "screenshot: no display\n"); return 1; }
    XSetErrorHandler(xerr);
    root = DefaultRootWindow(dpy);
    W = DisplayWidth(dpy, DefaultScreen(dpy)); H = DisplayHeight(dpy, DefaultScreen(dpy));
    shapes = XShapeQueryExtension(dpy, &e, &f);
    if (XGetWindowProperty(dpy, root, XInternAtom(dpy, "SERVER_OVERLAY_VISUALS", False), 0, 4096, False, AnyPropertyType, &t, &f, &nov, &left, &v) || f != 32) nov = 0;
    ov = (long *)v;
    XGrabServer(dpy);                                  /* nothing moves while the layers are read */
    base = XGetImage(dpy, root, 0, 0, (unsigned)W, (unsigned)H, AllPlanes, ZPixmap);
    out = malloc(3L * W * H);
    if (!base || !out) { XUngrabServer(dpy); XCloseDisplay(dpy); fprintf(stderr, "screenshot: cannot read the screen\n"); return 1; }
    all = rect(0, 0, W, H);
    from_base(all);
    if (XQueryTree(dpy, root, &q, &q, &kid, &n))
        for (i = 0; i < n; i++) window(kid[i], 0, 0, all, 0);
    XUngrabServer(dpy);
    XSync(dpy, False);
    if (argc == 2) snprintf(name, sizeof name, "%s", argv[1]);
    else {
        strftime(day, sizeof day, "%Y-%m-%d-%H%M%S", localtime(&now));
        snprintf(name, sizeof name, "%s/%s_%dx%d_screenshot.png", getenv("HOME") ? getenv("HOME") : ".", day, W, H);
    }
    if (save(name)) return 1;
    puts(name);
    XBell(dpy, 0);                                     /* rings only when the picture is on the disk */
    XCloseDisplay(dpy);
    return 0;
}
