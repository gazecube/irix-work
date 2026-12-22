/* xdnd-motif : drag and drop between SGI's Motif programs (fm) and programs that speak XDND (browsers, Discord, Steam, GTK, Qt).
 *
 * From Motif to XDND.  Motif tells when a drag begins: the initiator takes an atom from the table _MOTIF_DRAG_ATOMS.  For the length
 * of the drag this program lays an invisible (InputOnly) window over every XDND program's window.  Such a cover says that it takes
 * Motif drops, so the initiator talks to it; what it says is passed on to the program below as XDND.  The files are the initiator's
 * _SGI_ICON data, handed out as text/uri-list.  Drops are copies: nothing is ever told to move or delete a file.
 *
 * No program's own drag and drop goes through here; when this one ends, its covers are gone with it. */
#define _GNU_SOURCE
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <time.h>
#include <unistd.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

#define LENGTH(a) (int)(sizeof(a) / sizeof *(a))
enum { M_ENTER, M_LEAVE, M_MOTION, M_SITE_ENTER, M_SITE_LEAVE, M_DROP };
enum { SITE_NONE = 1, SITE_INVALID, SITE_VALID };
enum { OP_COPY = 2 };

static Display *dpy;
static Window root, me, motif_window;
static int screen, trapped, verbose;
static const char *const names[] = {
    "WM_STATE", "XdndAware", "XdndProxy", "XdndEnter", "XdndPosition", "XdndStatus", "XdndLeave", "XdndDrop", "XdndFinished", "XdndSelection",
    "XdndActionCopy", "XdndTypeList", "text/uri-list", "text/plain", "UTF8_STRING", "TARGETS", "_MOTIF_DRAG_WINDOW", "_MOTIF_DRAG_ATOMS",
    "_MOTIF_DRAG_RECEIVER_INFO", "_MOTIF_DRAG_AND_DROP_MESSAGE", "_SGI_ICON", "XmTRANSFER_SUCCESS", "XmTRANSFER_FAILURE", "_XDND_MOTIF_DATA" };
enum { WM_STATE, AWARE, PROXY, ENTER, POSITION, STATUS, LEAVE, DROP, FINISHED, SELECTION, COPY, TYPELIST, URILIST, PLAIN, UTF8, TARGETS,
    DRAG_WINDOW, DRAG_ATOMS, RECEIVER_INFO, MESSAGE, SGI_ICON, SUCCESS, FAILURE, DATA, NATOMS };
static Atom A[NATOMS];

struct cover { Window win, target, dest; int version; };
static struct cover cover[256];
static int ncover, dragging;
static double released;                                /* since when no button is down */

static struct {
    struct cover *c;                                   /* over this one now */
    Window src;                                        /* the initiator, and the selection it owns */
    Atom sel;
    int order, big, x, y, entered, accepts, first;
    Time time;
    double left, dropped, early;                       /* waiting: for the drop behind a leave, for the program to be done with it,
                                                          for its first word when the drop was faster */
    int answered;
} d;
static char *uris, *plain;

static int xerr(Display *q, XErrorEvent *e) { (void)q; (void)e; trapped = 1; return 0; }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec * 1e-9; }
static void say(const char *what, unsigned long v) { if (verbose) fprintf(stderr, "xdnd-motif: %s %#lx\n", what, v); }

static unsigned char *prop(Window w, Atom a, unsigned long *n, int *format, int del)
{
    unsigned char *v = 0;
    unsigned long left;
    Atom type;
    if (XGetWindowProperty(dpy, w, a, 0, 1 << 20, del, AnyPropertyType, &type, format, n, &left, &v) != Success || !type) {
        if (v) XFree(v);
        *n = 0;
        return 0;
    }
    return v;
}
static unsigned long prop32(Window w, Atom a)
{
    unsigned long n, r = 0;
    int f;
    unsigned char *v = prop(w, a, &n, &f, 0);
    if (v && f == 32 && n) r = *(unsigned long *)v;
    if (v) XFree(v);
    return r;
}
static int has(Window w, Atom a)
{
    unsigned long n;
    int f;
    unsigned char *v = prop(w, a, &n, &f, 0);
    if (v) XFree(v);
    return v != 0;
}

/* ---- what is dragged ------------------------------------------------------------------------------------------------- */
static unsigned char *convert(Atom target, unsigned long *n)       /* the initiator's data, waiting half a second at most */
{
    XEvent e;
    double t = now();
    int f;
    XConvertSelection(dpy, d.sel, target, A[DATA], me, d.time);
    XFlush(dpy);
    *n = 0;
    while (now() - t < .5) {
        if (XCheckTypedWindowEvent(dpy, me, SelectionNotify, &e) && e.xselection.selection == d.sel && e.xselection.target == target)
            return e.xselection.property ? prop(me, A[DATA], n, &f, 1) : 0;
        usleep(2000);
    }
    return 0;
}
static void add(char **s, const char *b, size_t n)
{
    size_t l = *s ? strlen(*s) : 0;
    char *q = realloc(*s, l + n + 1);
    if (!q) return;
    memcpy(q + l, b, n);
    q[l + n] = 0;
    *s = q;
}
static void add_file(const char *p, size_t n)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t k;
    if (!n || p[0] != '/') return;
    add(&uris, "file://", 7);
    for (k = 0; k < n; k++) {
        unsigned char c = (unsigned char)p[k];
        char e[3] = { '%', hex[c >> 4], hex[c & 15] };
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("/-_.~", c)) add(&uris, p + k, 1);
        else add(&uris, e, 3);
    }
    add(&uris, "\r\n", 2);
    if (plain) add(&plain, "\n", 1);
    add(&plain, p, n);
}
/* _SGI_ICON: records ending in a zero, Category:File Name:"/a b" Type:AsciiTextFile Host:name ... */
static int files(void)
{
    unsigned long n, k;
    char host[256] = "", *s, *q, *e, *h;
    unsigned char *v = convert(A[SGI_ICON], &n);
    free(uris); free(plain);
    uris = plain = 0;
    if (!v) return 0;
    gethostname(host, sizeof host - 1);
    for (k = 0; k < n; k += strlen(s) + 1) {               /* Xlib puts a zero behind the data */
        s = (char *)v + k;
        if (strncmp(s, "Category:File ", 14) || !(q = strstr(s, "Name:"))) continue;
        q += 5;
        if (*q == '"') { q++; e = strstr(q, "\" Type:"); } else e = strstr(q, " Type:");
        if (!e) continue;
        if ((h = strstr(e, " Host:")) && (strncmp(h + 6, host, strlen(host)) || (h[6 + strlen(host)] && h[6 + strlen(host)] != ' '))) continue;
        add_file(q, (size_t)(e - q));
    }
    XFree(v);
    return uris != 0;
}
static void serve(const XSelectionRequestEvent *r)
{
    XEvent e = { 0 };
    Atom p = r->property ? r->property : r->target;
    e.xselection.type = SelectionNotify;
    e.xselection.requestor = r->requestor; e.xselection.selection = r->selection; e.xselection.target = r->target; e.xselection.time = r->time;
    if (r->selection == A[SELECTION] && uris) {
        if (r->target == A[TARGETS]) {
            Atom l[] = { A[TARGETS], A[URILIST], A[PLAIN], A[UTF8] };
            XChangeProperty(dpy, r->requestor, p, XA_ATOM, 32, PropModeReplace, (unsigned char *)l, LENGTH(l));
            e.xselection.property = p;
        } else if (r->target == A[URILIST] || r->target == A[PLAIN] || r->target == A[UTF8] || r->target == XA_STRING) {
            const char *s = r->target == A[URILIST] ? uris : plain;
            XChangeProperty(dpy, r->requestor, p, r->target, 8, PropModeReplace, (const unsigned char *)s, (int)strlen(s));
            e.xselection.property = p;
        }
    }
    XSendEvent(dpy, r->requestor, False, 0, &e);
}

/* ---- XDND, to the program below the cover ---------------------------------------------------------------------------- */
static void xdnd(int type, long a, long b, long c, long e4)
{
    XEvent e = { 0 };
    e.xclient.type = ClientMessage;
    e.xclient.window = d.c->target;
    e.xclient.message_type = A[type];
    e.xclient.format = 32;
    e.xclient.data.l[0] = (long)me;
    e.xclient.data.l[1] = a; e.xclient.data.l[2] = b; e.xclient.data.l[3] = c; e.xclient.data.l[4] = e4;
    XSendEvent(dpy, d.c->dest, False, 0, &e);
}
static void enter(void)
{
    if (!files()) { say("nothing to hand on from", d.src); return; }
    XSetSelectionOwner(dpy, A[SELECTION], me, d.time);
    xdnd(ENTER, (long)d.c->version << 24, (long)A[URILIST], (long)A[PLAIN], (long)A[UTF8]);
    d.entered = 1;
    d.answered = 0;
    say("enter", d.c->target);
}
static void position(void) { if (d.entered) xdnd(POSITION, 0, (long)d.x << 16 | (d.y & 0xffff), (long)d.time, (long)A[COPY]); }
static void leave(void)
{
    if (d.c && d.entered) xdnd(LEAVE, 0, 0, 0, 0);
    d.entered = d.accepts = 0;
    d.c = 0;
    d.left = 0;
}

/* ---- Motif, to the initiator ------------------------------------------------------------------------------------------- */
static void put(unsigned char *b, unsigned long v, int n)
{
    int k;
    for (k = 0; k < n; k++) b[k] = (unsigned char)(v >> 8 * (d.big ? n - 1 - k : k));
}
static unsigned long get(const char *p, int n, int big)
{
    const unsigned char *b = (const unsigned char *)p;
    unsigned long v = 0;
    int k;
    for (k = 0; k < n; k++) v |= (unsigned long)b[k] << 8 * (big ? n - 1 - k : k);
    return v;
}
static void answer(int type)
{
    XEvent e = { 0 };
    unsigned char *b = (unsigned char *)e.xclient.data.b;
    e.xclient.type = ClientMessage;
    e.xclient.window = d.src;
    e.xclient.message_type = A[MESSAGE];
    e.xclient.format = 8;
    b[0] = (unsigned char)(0x80 | type);
    b[1] = (unsigned char)d.order;
    put(b + 2, (d.accepts ? OP_COPY : 0) | (unsigned)(d.accepts ? SITE_VALID : SITE_INVALID) << 4 | OP_COPY << 8, 2);
    put(b + 4, d.time, 4);
    put(b + 8, (unsigned long)d.x & 0xffff, 2);
    put(b + 10, (unsigned long)d.y & 0xffff, 2);
    XSendEvent(dpy, d.src, False, 0, &e);
}
static void finish(int ok)
{
    unsigned long n;
    unsigned char *v = convert(A[ok ? SUCCESS : FAILURE], &n);
    if (v) XFree(v);
    say(ok ? "done" : "refused", d.c ? d.c->target : 0);
    d.c = 0;
    d.entered = d.accepts = 0;
    d.dropped = 0;
}
static void drop(void)
{
    d.early = 0;
    answer(M_DROP);
    if (d.accepts) { say("drop", d.c->target); xdnd(DROP, 0, (long)d.time, 0, 0); d.dropped = now(); }
    else { if (d.entered) xdnd(LEAVE, 0, 0, 0, 0); finish(0); }
}
static void motif(const XClientMessageEvent *m)
{
    const char *b = m->data.b;
    int type = b[0] & 0x7f, k;
    if (b[0] & 0x80) return;                           /* a receiver's: not for us */
    if (type == M_ENTER) {
        XWindowAttributes a;
        leave();
        d.order = b[1];
        /* SGI's converted library calls itself big-endian and writes little-endian: believe the window number */
        d.big = 0;
        if (b[1] == 'B') { trapped = 0; if (!XGetWindowAttributes(dpy, get(b + 8, 4, 0), &a) || trapped) d.big = 1; }
        d.time = get(b + 4, 4, d.big);
        d.src = get(b + 8, 4, d.big);
        d.sel = get(b + 12, 4, d.big);
        for (k = 0; k < ncover; k++) if (cover[k].win == m->window) d.c = &cover[k];
        d.first = 1;
        d.dropped = d.early = 0;
        if (d.c) enter();
        return;
    }
    if (!d.c) return;
    d.time = get(b + 4, 4, d.big);
    if (type == M_MOTION) {
        d.x = (short)get(b + 8, 2, d.big); d.y = (short)get(b + 10, 2, d.big);
        position();
        answer(d.first ? M_SITE_ENTER : M_MOTION);
        d.first = 0;
    } else if (type == M_LEAVE) d.left = now();            /* a drop begins with a leave, too */
    else if (type == M_DROP) {
        d.left = 0;
        d.x = (short)get(b + 8, 2, d.big); d.y = (short)get(b + 10, 2, d.big);
        d.sel = get(b + 12, 4, d.big); d.src = get(b + 16, 4, d.big);
        if (d.entered && !d.answered) { position(); d.early = now(); }
        else drop();
    }
}

/* ---- the covers --------------------------------------------------------------------------------------------------------- */
static Window client_of(Window w, int depth)
{
    Window r, p, *kid = 0, found = 0;
    unsigned n = 0;
    if (has(w, A[WM_STATE])) return w;
    if (depth && XQueryTree(dpy, w, &r, &p, &kid, &n)) {
        while (n && !found) found = client_of(kid[--n], depth - 1);
        if (kid) XFree(kid);
    }
    return found;
}
static void cover_all(void)
{
    /* order, version, dynamic style, -, proxy, drop sites, -, where the heap begins */
    static const unsigned char info[16] = { 'l', 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 16, 0, 0, 0 };
    Window r, p, *kid = 0, c, x;
    unsigned n = 0, k;
    int cx, cy;
    unsigned long v;
    long state[2] = { NormalState, None };
    if (!XQueryTree(dpy, root, &r, &p, &kid, &n)) return;
    for (k = 0; k < n && ncover < LENGTH(cover); k++) {
        XWindowAttributes a;
        XSetWindowAttributes s;
        XWindowChanges ch;
        if (!XGetWindowAttributes(dpy, kid[k], &a) || a.map_state != IsViewable || a.class == InputOnly || a.override_redirect) continue;
        c = client_of(kid[k], 3);
        if (!c || has(c, A[RECEIVER_INFO])) continue;      /* it takes Motif drops itself */
        x = prop32(c, A[PROXY]);
        if (x && prop32(x, A[PROXY]) != x) x = 0;
        v = prop32(x ? x : c, A[AWARE]);
        if (v < 3) continue;
        if (!XGetWindowAttributes(dpy, c, &a) || a.map_state != IsViewable || !XTranslateCoordinates(dpy, c, root, 0, 0, &cx, &cy, &p)) continue;
        s.override_redirect = True;
        cover[ncover].win = XCreateWindow(dpy, root, cx, cy, (unsigned)a.width, (unsigned)a.height, 0, 0, InputOnly, CopyFromParent, CWOverrideRedirect, &s);
        cover[ncover].target = c;
        cover[ncover].dest = x ? x : c;
        cover[ncover].version = v > 5 ? 5 : (int)v;
        XChangeProperty(dpy, cover[ncover].win, A[WM_STATE], A[WM_STATE], 32, PropModeReplace, (unsigned char *)state, 2);
        XChangeProperty(dpy, cover[ncover].win, A[RECEIVER_INFO], A[RECEIVER_INFO], 8, PropModeReplace, info, sizeof info);
        ch.sibling = kid[k];
        ch.stack_mode = Above;
        XConfigureWindow(dpy, cover[ncover].win, CWSibling | CWStackMode, &ch);
        XMapWindow(dpy, cover[ncover].win);
        say("cover over", c);
        ncover++;
    }
    if (kid) XFree(kid);
    XFlush(dpy);
}
static void uncover(void)
{
    while (ncover) XDestroyWindow(dpy, cover[--ncover].win);
    XFlush(dpy);
    say("covers gone", 0);
}

/* an atom of Motif's table is in use while something is dragged: 8 bytes of header, then atom and time, 4 bytes each */
static int in_use(void)
{
    unsigned long n, k;
    int f, r = 0;
    unsigned char *v = motif_window ? prop(motif_window, A[DRAG_ATOMS], &n, &f, 0) : 0;
    if (!v) return 0;
    for (k = 8; f == 8 && k + 8 <= n; k += 8) if (v[k + 4] | v[k + 5] | v[k + 6] | v[k + 7]) r = 1;
    XFree(v);
    return r;
}
static int button_down(void)
{
    Window r, c;
    int a, b, x, y;
    unsigned m = 0;
    XQueryPointer(dpy, root, &r, &c, &a, &b, &x, &y, &m);
    return (m & (Button1Mask | Button2Mask | Button3Mask | Button4Mask | Button5Mask)) != 0;
}
static void drag_state(void)
{
    int use = in_use();
    if (use && !dragging && button_down()) { dragging = 1; released = 0; cover_all(); }
    else if (!use && dragging && !d.dropped && !d.early) { dragging = 0; leave(); uncover(); }
}
static void find_motif_window(void)
{
    motif_window = prop32(root, A[DRAG_WINDOW]);
    if (!motif_window) return;
    trapped = 0;
    XSelectInput(dpy, motif_window, PropertyChangeMask);
    XSync(dpy, False);
    if (trapped) motif_window = 0;
    say("motif's window", motif_window);
}

static volatile sig_atomic_t quit;
static void stop(int s) { (void)s; quit = 1; }

int main(int argc, char **argv)
{
    XSetWindowAttributes s;
    long five = 5;
    verbose = argc > 1 && !strcmp(argv[1], "-v");
    if (!(dpy = XOpenDisplay(0))) { fprintf(stderr, "xdnd-motif: no display\n"); return 1; }
    XSetErrorHandler(xerr);                            /* windows come and go under our hands */
    screen = DefaultScreen(dpy);
    root = RootWindow(dpy, screen);
    XInternAtoms(dpy, (char **)names, NATOMS, False, A);
    s.override_redirect = True;
    me = XCreateWindow(dpy, root, -10, -10, 1, 1, 0, 0, InputOnly, CopyFromParent, CWOverrideRedirect, &s);
    XChangeProperty(dpy, me, A[AWARE], XA_ATOM, 32, PropModeReplace, (unsigned char *)&five, 1);
    XSelectInput(dpy, root, PropertyChangeMask);
    signal(SIGTERM, stop);
    signal(SIGINT, stop);
    find_motif_window();
    while (!quit) {
        struct timeval t = { dragging ? 0 : 60, dragging ? 50000 : 0 };
        fd_set r;
        while (XPending(dpy)) {
            XEvent e;
            XNextEvent(dpy, &e);
            if (e.type == PropertyNotify && e.xproperty.window == root && e.xproperty.atom == A[DRAG_WINDOW]) find_motif_window();
            else if (e.type == PropertyNotify && e.xproperty.window == motif_window && e.xproperty.atom == A[DRAG_ATOMS]) drag_state();
            else if (e.type == SelectionRequest) serve(&e.xselectionrequest);
            else if (e.type == ClientMessage && e.xclient.message_type == A[MESSAGE]) motif(&e.xclient);
            else if (e.type == ClientMessage && e.xclient.message_type == A[STATUS] && d.c && (Window)e.xclient.data.l[0] == d.c->target) {
                int ok = e.xclient.data.l[1] & 1;
                d.answered = 1;
                if (d.early) { d.accepts = ok; drop(); continue; }
                if (ok != d.accepts && !d.dropped) { d.accepts = ok; say(ok ? "accepts" : "does not accept", d.c->target); answer(M_MOTION); }
            } else if (e.type == ClientMessage && e.xclient.message_type == A[FINISHED] && d.dropped) finish(d.c->version < 5 || (e.xclient.data.l[1] & 1));
        }
        if (d.left && now() - d.left > .15) leave();
        if (d.early && now() - d.early > .7) drop();           /* it does not answer: refused */
        if (d.dropped && now() - d.dropped > 3) finish(1);     /* it took the drop and never said so */
        if (dragging) {                                        /* the covers must never outlive the drag */
            if (button_down()) released = 0;
            else if (!released) released = now();
            if (released && now() - released > 1 && !d.dropped && !d.early) { dragging = 0; leave(); uncover(); }
            else drag_state();
        }
        FD_ZERO(&r);
        FD_SET(ConnectionNumber(dpy), &r);
        XFlush(dpy);
        if (!XPending(dpy)) select(ConnectionNumber(dpy) + 1, &r, 0, 0, &t);
    }
    uncover();
    XCloseDisplay(dpy);
    return 0;
}
