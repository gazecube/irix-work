/* iconkinds : completes the note of SGI's makeIconVisuals (_SGI_ICONS_VISUALS on the root window) for a true colour desktop.
 * SGI's program looks for window kinds only when the desktop has 8 bits, and leaves zeros otherwise; then fm never scales its icons smoothly.
 * The note: five entries of four numbers: window kind, colour table, depth, 0.  Number 2 is for icons in 24 bits, number 4 the same double-buffered.
 * Run before SGI's session script: makeIconVisuals keeps a note that is already there (after it is fine too).  A note with contents is left alone. */
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xdbe.h>
#include <stdio.h>
int main(void)
{
    Display *d = XOpenDisplay(0); int a, b, s, i, fm, n1 = 1, two; unsigned long n = 0, left; Atom p, t; long *old, v[20];
    if (!d) return fprintf(stderr, "iconkinds: cannot open the display\n"), 1;
    p = XInternAtom(d, "_SGI_ICONS_VISUALS", 0); two = XdbeQueryExtension(d, &a, &b);
    for (s = 0; s < ScreenCount(d); s++) {
        Visual *u = DefaultVisual(d, s); Window r = RootWindow(d, s); int full = 0, ok = 0; XdbeScreenVisualInfo *q; if (u->class != TrueColor || DefaultDepth(d, s) < 24) continue;
        if (XGetWindowProperty(d, r, p, 0, 20, 0, XA_INTEGER, &t, &fm, &n, &left, (unsigned char **)&old) == Success && t == XA_INTEGER) { for (i = 0; i < (int)n; i++) full |= old[i] != 0; XFree(old); }
        if (full) continue;
        if (two && (n1 = 1, q = XdbeGetVisualInfo(d, &r, &n1))) { for (i = 0; i < q->count; i++) ok |= q->visinfo[i].visual == u->visualid; XdbeFreeVisualInfo(q); }
        for (i = 0; i < 20; i++) v[i] = 0;
        for (i = 2; i <= 4; i += 2) if (i == 2 || ok) { v[4 * i] = u->visualid; v[4 * i + 1] = DefaultColormap(d, s); v[4 * i + 2] = DefaultDepth(d, s); }
        XChangeProperty(d, r, p, XA_INTEGER, 32, PropModeReplace, (unsigned char *)v, 20);
    }
    XCloseDisplay(d); return 0;
}
