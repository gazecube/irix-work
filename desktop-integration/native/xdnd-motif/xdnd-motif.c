/* xdnd-motif : drag and drop between SGI's Motif programs (fm) and programs that speak XDND (browsers, Discord, Steam, GTK, Qt).
 *
 * From Motif to XDND.  Motif tells when a drag begins: the initiator takes an atom from the table _MOTIF_DRAG_ATOMS.  For the length
 * of the drag this program lays an invisible (InputOnly) window over every XDND program's window.  Such a cover says that it takes
 * Motif drops, so the initiator talks to it; what it says is passed on to the program below as XDND.  The files are the initiator's
 * _SGI_ICON data, handed out as text/uri-list.  Drops are copies: nothing is ever told to move or delete a file.
 *
 * From XDND to Motif.  When something is dragged the XDND way, every window that takes Motif drops is marked as an XDND target
 * whose messages go to this program (XdndProxy).  It then plays the Motif initiator: files are offered as _SGI_ICON, which is
 * what fm wants, anything else as a string, of which fm makes a web jumper if it is a URL.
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
#include <X11/extensions/Xfixes.h>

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
    "_MOTIF_DRAG_RECEIVER_INFO", "_MOTIF_DRAG_AND_DROP_MESSAGE", "_SGI_ICON", "XmTRANSFER_SUCCESS", "XmTRANSFER_FAILURE", "_XDND_MOTIF_DATA",
    "_XDND_MOTIF_DROP", "_MOTIF_DRAG_INITIATOR_INFO", "_MOTIF_DRAG_TARGETS", "_SGI_ICON_HOST", "_SGI_ICON_TYPE", "COMPOUND_TEXT", "text/x-moz-url", "MULTIPLE" };
enum { WM_STATE, AWARE, PROXY, ENTER, POSITION, STATUS, LEAVE, DROP, FINISHED, SELECTION, COPY, TYPELIST, URILIST, PLAIN, UTF8, TARGETS,
    DRAG_WINDOW, DRAG_ATOMS, RECEIVER_INFO, MESSAGE, SGI_ICON, SUCCESS, FAILURE, DATA,
    IN_DROP, INITIATOR_INFO, DRAG_TARGETS, ICON_HOST, ICON_TYPE, COMPOUND, MOZ_URL, MULTIPLE, NATOMS };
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
static int serve_motif(const XSelectionRequestEvent *r, Atom p);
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
    if (r->selection == A[IN_DROP] && serve_motif(r, p)) e.xselection.property = p;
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
static void motif_reply(const XClientMessageEvent *m);
static void motif(const XClientMessageEvent *m)
{
    const char *b = m->data.b;
    int type = b[0] & 0x7f, k;
    if (b[0] & 0x80) { motif_reply(m); return; }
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

/* ---- the other way: an XDND program drags, a Motif program receives ------------------------------------------------------ */
static struct {
    Window src, win;                                   /* the XDND program; the Motif window it is over */
    Atom type;                                         /* what is asked of it: a list of URIs, or text */
    int version, order, x, y, begun, accepts, first;
    Time time;
    double dropped;
    char *icon, *text;                                 /* what fm gets */
    size_t nicon;
} in;
static char hostname[256];

static void motif_send(int type, unsigned flags, unsigned long v1, unsigned long v2, unsigned long v3)
{
    XEvent e = { 0 };
    unsigned char *b = (unsigned char *)e.xclient.data.b;
    d.big = 0;                                         /* see motif(): little-endian, whatever the receiver calls itself */
    e.xclient.type = ClientMessage;
    e.xclient.window = in.win;
    e.xclient.message_type = A[MESSAGE];
    e.xclient.format = 8;
    b[0] = (unsigned char)type;
    b[1] = (unsigned char)in.order;
    put(b + 2, flags, 2);
    put(b + 4, in.time, 4);
    put(b + 8, v1, 4);
    put(b + 12, v2, 4);
    put(b + 16, v3, 4);
    XSendEvent(dpy, in.win, False, 0, &e);
}
static void xdnd_back(int type, long flags, long l2, long l3, Atom action)
{
    XEvent e = { 0 };
    e.xclient.type = ClientMessage;
    e.xclient.window = in.src;
    e.xclient.message_type = A[type];
    e.xclient.format = 32;
    e.xclient.data.l[0] = (long)in.win;
    e.xclient.data.l[1] = flags; e.xclient.data.l[2] = l2; e.xclient.data.l[3] = l3; e.xclient.data.l[4] = (long)action;
    XSendEvent(dpy, in.src, False, 0, &e);
}
static void in_status(void) { xdnd_back(STATUS, in.accepts ? 3 : 2, 0, 0, in.accepts ? A[COPY] : None); }
static void in_finish(int ok)
{
    say(ok ? "motif program took it" : "motif program refused", in.win);
    xdnd_back(FINISHED, ok, ok ? (long)A[COPY] : 0, 0, 0);
    in.dropped = 0;
    in.win = in.src = 0;
    in.begun = in.accepts = 0;
}

/* The place of a list of types in the table all Motif programs share, added if it is not there: order, version, number of lists (2),
 * size of all (4), then for each list its length (2) and the atoms (4 each). */
static int targets_index(const Atom *want, int n)
{
    unsigned long len, size;
    int f, k, j, i, lists, big, found = -1;
    unsigned char *v, *w, *p;
    Atom type = A[DRAG_TARGETS];
    if (!motif_window) return -1;
    XGrabServer(dpy);
    v = prop(motif_window, type, &len, &f, 0);
    if (v && f == 8 && len >= 8) {
        big = v[0] == 'B';
        lists = (int)get((char *)v + 2, 2, big);
        for (k = 0, p = v + 8; k < lists && p + 2 <= v + len && found < 0; k++) {
            int m = (int)get((char *)p, 2, big), same = m == n;
            if (p + 2 + 4 * m > v + len) break;
            for (i = 0; i < m && same; i++) {
                for (j = 0; j < n && want[j] != get((char *)p + 2 + 4 * i, 4, big); j++) ;
                same = j < n;
            }
            if (same) found = k;
            p += 2 + 4 * m;
        }
        if (found < 0 && k == lists && (w = malloc(len + 2 + 4 * (size_t)n))) {
            Atom s[16], t;
            for (i = 0; i < n; i++) s[i] = want[i];
            for (i = 0; i < n; i++) for (j = i + 1; j < n; j++) if (s[j] < s[i]) { t = s[i]; s[i] = s[j]; s[j] = t; }    /* sorted, as Motif's */
            memcpy(w, v, len);
            d.big = big;
            put(w + 2, (unsigned long)lists + 1, 2);
            size = len + 2 + 4 * (unsigned long)n;
            put(w + 4, size, 4);
            put(w + len, (unsigned long)n, 2);
            for (i = 0; i < n; i++) put(w + len + 2 + 4 * i, s[i], 4);
            XChangeProperty(dpy, motif_window, type, type, 8, PropModeReplace, w, (int)size);
            free(w);
            found = lists;
        }
    }
    if (v) XFree(v);
    XUngrabServer(dpy);
    XSync(dpy, False);
    return found;
}

/* file://host/a%20b, only of this machine */
static char *local_path(const char *u)
{
    char *o, *w;
    if (strncmp(u, "file:", 5)) return 0;
    u += 5;
    if (!strncmp(u, "//", 2)) {
        const char *h = u + 2, *e = strchr(h, '/');
        size_t n = e ? (size_t)(e - h) : 0;
        if (!e || (n && !(n == 9 && !strncmp(h, "localhost", 9)) && !(n == strlen(hostname) && !strncmp(h, hostname, n)))) return 0;
        u = e;
    }
    if (*u != '/' || !(o = w = malloc(strlen(u) + 1))) return 0;
    for (; *u; u++) {
        unsigned c;
        if (*u == '%' && sscanf(u + 1, "%2x", &c) == 1 && c) { *w++ = (char)c; u += 2; }
        else *w++ = *u;
    }
    *w = 0;
    return o;
}
static void in_data(void)                                /* ask the dragging program what it has, half a second at most */
{
    XEvent e;
    double t = now();
    unsigned long n = 0;
    int f;
    unsigned char *v = 0;
    char *l, *save, *p, rec[PATH_MAX + 512];
    free(in.icon); free(in.text);
    in.icon = in.text = 0;
    in.nicon = 0;
    if (!in.type) return;
    XConvertSelection(dpy, A[SELECTION], in.type, A[DATA], me, in.time);
    XFlush(dpy);
    while (now() - t < .5) {
        if (XCheckTypedWindowEvent(dpy, me, SelectionNotify, &e) && e.xselection.selection == A[SELECTION]) {
            if (e.xselection.property) v = prop(me, A[DATA], &n, &f, 1);
            break;
        }
        usleep(2000);
    }
    if (!v) { say("nothing comes from", in.src); return; }
    if (in.type == A[MOZ_URL]) {                         /* UTF-16: the address, a line end, the title */
        unsigned long k;
        for (k = 0; 2 * k + 1 < n; k++) v[k] = v[2 * k + 1] ? '?' : v[2 * k];
        v[n / 2] = 0;
    }
    for (l = strtok_r((char *)v, "\r\n", &save); l; l = strtok_r(0, "\r\n", &save)) {
        if (*l == '#') continue;
        if ((p = local_path(l)) && access(p, F_OK) == 0) {
            int m = snprintf(rec, sizeof rec, "Category:File Name:\"%s\" Type:%s Host:%s ViewX:%d ViewY:%d ViewGallery:0 ", p, "GenericFile", hostname,
                             48 * (int)(in.nicon != 0), 0);
            char *q = m > 0 && m < (int)sizeof rec ? realloc(in.icon, in.nicon + (size_t)m + 1) : 0;
            if (q) { memcpy(q + in.nicon, rec, (size_t)m + 1); in.icon = q; in.nicon += (size_t)m + 1; }
        }
        if (!in.text && !p) in.text = strdup(l);
        free(p);
        if (in.type == A[MOZ_URL]) break;
    }
    XFree(v);
}
static void in_enter(const XClientMessageEvent *m)
{
    unsigned long n, k;
    int f;
    unsigned char *v;
    Atom list[4] = { (Atom)m->data.l[2], (Atom)m->data.l[3], (Atom)m->data.l[4], 0 }, *t = list;
    static const int order[] = { URILIST, MOZ_URL, UTF8, PLAIN };
    in.src = (Window)m->data.l[0];
    in.win = m->window;
    in.version = (int)((unsigned long)m->data.l[1] >> 24 & 0xff);
    in.begun = in.accepts = 0;
    in.dropped = 0;
    in.type = 0;
    n = 3;
    v = 0;
    if (m->data.l[1] & 1) { v = prop(in.src, A[TYPELIST], &n, &f, 0); t = (Atom *)v; }
    for (f = 0; f < LENGTH(order) && !in.type; f++)
        for (k = 0; t && k < n; k++) if (t[k] == A[order[f]]) in.type = t[k];
    if (v) XFree(v);
    v = prop(in.win, A[RECEIVER_INFO], &n, &f, 0);
    in.order = v && n ? v[0] : 'l';
    if (v) XFree(v);
    say("something for motif window", in.win);
}
static void in_begin(void)
{
    Atom fi[] = { A[SGI_ICON], A[ICON_HOST], A[ICON_TYPE], XA_STRING }, tx[] = { XA_STRING, A[COMPOUND] };
    unsigned char b[8];
    int k;
    in.begun = 1;
    in.first = 1;
    in_data();
    if (!in.icon && !in.text) return;
    k = in.icon ? targets_index(fi, LENGTH(fi)) : targets_index(tx, LENGTH(tx));
    if (k < 0) { say("no place in motif's table", 0); return; }
    d.big = in.order == 'B';
    b[0] = (unsigned char)in.order; b[1] = 0;
    put(b + 2, (unsigned long)k, 2);
    put(b + 4, A[IN_DROP], 4);
    XChangeProperty(dpy, me, A[IN_DROP], A[INITIATOR_INFO], 8, PropModeReplace, b, 8);
    XSetSelectionOwner(dpy, A[IN_DROP], me, in.time);
    motif_send(M_ENTER, 0, me, A[IN_DROP], 0);
}
static unsigned long place(void) { return ((unsigned long)in.x & 0xffff) | ((unsigned long)in.y & 0xffff) << 16; }
static void in_message(const XClientMessageEvent *m)
{
    if (m->message_type == A[ENTER]) { in_enter(m); return; }
    if ((Window)m->data.l[0] != in.src || !in.win) return;
    if (m->message_type == A[POSITION]) {
        in.x = (int)((unsigned long)m->data.l[2] >> 16 & 0xffff); in.y = (int)(m->data.l[2] & 0xffff);
        in.time = (Time)m->data.l[3];
        if (!in.begun) in_begin();
        if (in.icon || in.text) motif_send(M_MOTION, OP_COPY | SITE_NONE << 4 | OP_COPY << 8, place(), 0, 0);
        in_status();
    } else if (m->message_type == A[LEAVE]) {
        if (in.begun) motif_send(M_LEAVE, 0, me, 0, 0);
        in.win = in.src = 0;
    } else if (m->message_type == A[DROP]) {
        if (m->data.l[2]) in.time = (Time)m->data.l[2];
        if (!in.accepts) { in_finish(0); return; }
        say("drop on motif window", in.win);
        in.dropped = now();
        motif_send(M_LEAVE, 0, me, 0, 0);
        motif_send(M_DROP, OP_COPY | OP_COPY << 8, place(), A[IN_DROP], me);
    }
}
static void motif_reply(const XClientMessageEvent *m)     /* the receiver says what it thinks of the place under the pointer */
{
    const char *b = m->data.b;
    int type = b[0] & 0x7f, ok = (get(b + 2, 2, 0) >> 4 & 15) == SITE_VALID && type != M_SITE_LEAVE;
    if (!in.win) return;
    if (type == M_DROP) {                              /* operation 0 or a completion other than "drop": no.  fm names no valid site here */
        unsigned f = (unsigned)get(b + 2, 2, 0);
        say("answer to the drop", f);
        if (in.dropped && (!(f & 15) || f >> 12)) in_finish(0);
        return;
    }
    if (ok != in.accepts && !in.dropped) { in.accepts = ok; say(ok ? "motif window accepts" : "motif window does not accept", in.win); in_status(); }
}
/* the Motif program fetches the data and says at the end how it went */
static int serve_motif(const XSelectionRequestEvent *r, Atom p)
{
    char name[300];
    snprintf(name, sizeof name, "_SGI_ICON_HOST_%s", hostname);
    if (r->target == A[SUCCESS] || r->target == A[FAILURE]) {
        XChangeProperty(dpy, r->requestor, p, r->target, 32, PropModeReplace, (unsigned char *)"", 0);
        say("end of the transfer", r->target == A[SUCCESS]);
        if (in.dropped) in_finish(r->target == A[SUCCESS]);
        return 1;
    }
    if (r->target == A[MULTIPLE] && r->property) {           /* pairs of a target and a property; what fails gets no property */
        unsigned long n, k;
        int f;
        Atom *v = (Atom *)prop(r->requestor, p, &n, &f, 0);
        if (!v) return 0;
        for (k = 0; f == 32 && k + 1 < n; k += 2) {
            XSelectionRequestEvent one = *r;
            one.target = v[k];
            one.property = v[k + 1];
            if (one.target == A[MULTIPLE] || !serve_motif(&one, one.property)) v[k + 1] = None;
        }
        XChangeProperty(dpy, r->requestor, p, XInternAtom(dpy, "ATOM_PAIR", False), 32, PropModeReplace, (unsigned char *)v, (int)n);
        XFree(v);
        return 1;
    }
    if (r->target == A[TARGETS]) {
        Atom l[] = { A[TARGETS], XA_STRING, A[COMPOUND], A[SGI_ICON], A[ICON_HOST], A[ICON_TYPE] };
        XChangeProperty(dpy, r->requestor, p, XA_ATOM, 32, PropModeReplace, (unsigned char *)l, in.icon ? 6 : 3);
        return 1;
    }
    if (r->target == A[SGI_ICON] && in.icon) {
        XChangeProperty(dpy, r->requestor, p, r->target, 8, PropModeReplace, (unsigned char *)in.icon, (int)in.nicon);
        return 1;
    }
    if (r->target == A[ICON_HOST] || r->target == XInternAtom(dpy, name, False)) {
        XChangeProperty(dpy, r->requestor, p, r->target, 8, PropModeReplace, (unsigned char *)hostname, (int)strlen(hostname) + 1);
        return 1;
    }
    if ((r->target == A[ICON_TYPE] || r->target == XInternAtom(dpy, "_SGI_FILETYPE", False)) && in.icon) {
        XChangeProperty(dpy, r->requestor, p, r->target, 8, PropModeReplace, (unsigned char *)(r->target == A[ICON_TYPE] ? "File:GenericFile\0" : "GenericFile\0"),
                        r->target == A[ICON_TYPE] ? 18 : 13);
        return 1;
    }
    if ((r->target == XA_STRING || r->target == A[COMPOUND]) && in.text) {
        XChangeProperty(dpy, r->requestor, p, r->target, 8, PropModeReplace, (unsigned char *)in.text, (int)strlen(in.text));
        return 1;
    }
    if (verbose) { char *t = XGetAtomName(dpy, r->target); fprintf(stderr, "xdnd-motif: asked for %s, which is not there\n", t ? t : "?"); if (t) XFree(t); }
    return 0;
}
static void mark(Window w, int depth)                    /* windows that take Motif drops become XDND targets, through this program */
{
    Window r, p, *kid = 0;
    unsigned n = 0;
    long five = 5;
    if (has(w, A[RECEIVER_INFO]) && !has(w, A[AWARE])) {
        XChangeProperty(dpy, w, A[PROXY], XA_WINDOW, 32, PropModeReplace, (unsigned char *)&me, 1);
        XChangeProperty(dpy, w, A[AWARE], XA_ATOM, 32, PropModeReplace, (unsigned char *)&five, 1);
    } else if (prop32(w, A[PROXY]) && has(w, A[RECEIVER_INFO]) && prop32(prop32(w, A[PROXY]), A[PROXY]) != prop32(w, A[PROXY]))
        XChangeProperty(dpy, w, A[PROXY], XA_WINDOW, 32, PropModeReplace, (unsigned char *)&me, 1);      /* of one that ended */
    if (depth && XQueryTree(dpy, w, &r, &p, &kid, &n)) {
        while (n) mark(kid[--n], depth - 1);
        if (kid) XFree(kid);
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
    int fixes, k;
    verbose = argc > 1 && !strcmp(argv[1], "-v");
    if (!(dpy = XOpenDisplay(0))) { fprintf(stderr, "xdnd-motif: no display\n"); return 1; }
    XSetErrorHandler(xerr);                            /* windows come and go under our hands */
    screen = DefaultScreen(dpy);
    root = RootWindow(dpy, screen);
    XInternAtoms(dpy, (char **)names, NATOMS, False, A);
    s.override_redirect = True;
    me = XCreateWindow(dpy, root, -10, -10, 1, 1, 0, 0, InputOnly, CopyFromParent, CWOverrideRedirect, &s);
    XChangeProperty(dpy, me, A[AWARE], XA_ATOM, 32, PropModeReplace, (unsigned char *)&five, 1);
    XChangeProperty(dpy, me, A[PROXY], XA_WINDOW, 32, PropModeReplace, (unsigned char *)&me, 1);
    gethostname(hostname, sizeof hostname - 1);
    if (XFixesQueryExtension(dpy, &fixes, &k)) XFixesSelectSelectionInput(dpy, root, A[SELECTION], XFixesSetSelectionOwnerNotifyMask);
    else fixes = -1;
    XSelectInput(dpy, root, PropertyChangeMask);
    signal(SIGTERM, stop);
    signal(SIGINT, stop);
    find_motif_window();
    while (!quit) {
        struct timeval t = { dragging ? 0 : in.dropped ? 1 : 60, dragging ? 50000 : 0 };
        fd_set r;
        while (XPending(dpy)) {
            XEvent e;
            XNextEvent(dpy, &e);
            if (e.type == PropertyNotify && e.xproperty.window == root && e.xproperty.atom == A[DRAG_WINDOW]) find_motif_window();
            else if (e.type == PropertyNotify && e.xproperty.window == motif_window && e.xproperty.atom == A[DRAG_ATOMS]) drag_state();
            else if (fixes >= 0 && e.type == fixes + XFixesSelectionNotify) {
                Window o = ((XFixesSelectionNotifyEvent *)&e)->owner;
                if (o && o != me) { mark(root, 4); XFlush(dpy); }
            } else if (e.type == ClientMessage && (e.xclient.message_type == A[ENTER] || e.xclient.message_type == A[POSITION]
                     || e.xclient.message_type == A[LEAVE] || e.xclient.message_type == A[DROP])) in_message(&e.xclient);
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
        if (in.dropped && now() - in.dropped > 10) in_finish(1);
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
