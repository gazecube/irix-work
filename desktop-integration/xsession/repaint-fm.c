/* repaint-fm : make fm's background windows draw themselves again, on every screen.
 * fm takes over 4Dwm's background pixmap when it starts and repaints only what gets exposed later. xrefresh does not
 * reach it on Xsgi: the window lives in another plane. */
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <stdio.h>
static int quiet(Display *d, XErrorEvent *e) { (void)d; (void)e; return 0; }
static void again(Display *d, Window w)
{
    Window r, p, *k = 0;
    unsigned n = 0;
    XClearArea(d, w, 0, 0, 0, 0, True);
    if (XQueryTree(d, w, &r, &p, &k, &n)) { while (n) again(d, k[--n]); if (k) XFree(k); }
}
static int find(Display *d, Window w, Atom a, int depth)
{
    Window r, p, *k = 0;
    unsigned n = 0, i;
    int hit = 0, fmt;
    Atom t = None;
    unsigned long len, more;
    unsigned char *v = 0;
    if (depth && XGetWindowProperty(d, w, a, 0, 1, False, AnyPropertyType, &t, &fmt, &len, &more, &v) == Success) {
        if (v) XFree(v);
        if (t != None) { again(d, w); return 1; }
    }
    if (depth < 4 && XQueryTree(d, w, &r, &p, &k, &n)) { for (i = 0; i < n; i++) hit += find(d, k[i], a, depth + 1); if (k) XFree(k); }
    return hit;
}
int main(void)
{
    Display *d = XOpenDisplay(0);
    int s, n = 0;
    if (!d) return 1;
    XSetErrorHandler(quiet);
    for (s = 0; s < ScreenCount(d); s++) n += find(d, RootWindow(d, s), XInternAtom(d, "_SGI_DESKS_BACKGROUND", False), 0);
    XSync(d, False);
    printf("%d background windows\n", n);
    return n == 0;
}
