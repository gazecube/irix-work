/* xi2-core.so : XInput 2 for programs on a server that only has the core protocol's pointer and keyboard (SGI's Xsgi; GTK 4 insists on it).
 * LD_PRELOAD it.  There are two devices, the master pointer (2) and the master keyboard (3).  What a program selects with XISelectEvents is
 * selected as core events; they are turned into XInput 2 events when XNextEvent hands them out.  On a server with XInput 2 it does nothing.
 * SGI's server also numbers the keys its own way.  Programs that go by the numbers (emulators) expect a PC's, so key events, the keyboard's table and
 * the functions between key numbers and symbols all speak the PC's here.
 * gcc -O2 -shared -fPIC -o xi2-core.so xi2-core.c -lX11 -ldl			XI2_LOG=1 tells what it does */
#define _GNU_SOURCE
#include <X11/Xlib.h>
#include <X11/Xlibint.h>
#include <X11/extensions/XInput2.h>
#include <X11/XKBlib.h>
#include <X11/extensions/XI2proto.h>
#include <X11/keysym.h>
#include <dlfcn.h>
#include <linux/input-event-codes.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define REAL(n) ({ static __typeof__(&n) f_; if (!f_) f_ = (__typeof__(&n))real(#n); f_; })
enum { POINTER = 2, KEYBOARD = 3, OURS = 0x58490000 };
static void *real(const char *n) { void *f = dlsym(RTLD_NEXT, n), *h; if (!f && (h = dlopen("libXi.so.6", RTLD_LAZY))) f = dlsym(h, n); return f; }
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct dpy { struct dpy *next; Display *d; int opcode, on, log; } *dpys;                                /* on: this server needs us */
static struct win { struct win *next; Display *d; Window w; unsigned xi; long core, own; } *wins;             /* xi: XI event types; core: their core mask; own: the program's */
static const struct { unsigned short k; KeySym s; } keys[] = {
    { KEY_ESC, XK_Escape }, { KEY_1, '1' }, { KEY_2, '2' }, { KEY_3, '3' }, { KEY_4, '4' }, { KEY_5, '5' }, { KEY_6, '6' }, { KEY_7, '7' }, { KEY_8, '8' }, { KEY_9, '9' }, { KEY_0, '0' }, { KEY_MINUS, '-' }, { KEY_EQUAL, '=' }, { KEY_BACKSPACE, XK_BackSpace }, { KEY_TAB, XK_Tab },
    { KEY_Q, 'q' }, { KEY_W, 'w' }, { KEY_E, 'e' }, { KEY_R, 'r' }, { KEY_T, 't' }, { KEY_Y, 'y' }, { KEY_U, 'u' }, { KEY_I, 'i' }, { KEY_O, 'o' }, { KEY_P, 'p' }, { KEY_LEFTBRACE, '[' }, { KEY_RIGHTBRACE, ']' }, { KEY_ENTER, XK_Return }, { KEY_LEFTCTRL, XK_Control_L },
    { KEY_A, 'a' }, { KEY_S, 's' }, { KEY_D, 'd' }, { KEY_F, 'f' }, { KEY_G, 'g' }, { KEY_H, 'h' }, { KEY_J, 'j' }, { KEY_K, 'k' }, { KEY_L, 'l' }, { KEY_SEMICOLON, ';' }, { KEY_APOSTROPHE, '\'' }, { KEY_GRAVE, '`' }, { KEY_LEFTSHIFT, XK_Shift_L }, { KEY_BACKSLASH, '\\' },
    { KEY_Z, 'z' }, { KEY_X, 'x' }, { KEY_C, 'c' }, { KEY_V, 'v' }, { KEY_B, 'b' }, { KEY_N, 'n' }, { KEY_M, 'm' }, { KEY_COMMA, ',' }, { KEY_DOT, '.' }, { KEY_SLASH, '/' }, { KEY_RIGHTSHIFT, XK_Shift_R }, { KEY_LEFTALT, XK_Alt_L }, { KEY_SPACE, ' ' }, { KEY_CAPSLOCK, XK_Caps_Lock },
    { KEY_F1, XK_F1 }, { KEY_F2, XK_F2 }, { KEY_F3, XK_F3 }, { KEY_F4, XK_F4 }, { KEY_F5, XK_F5 }, { KEY_F6, XK_F6 }, { KEY_F7, XK_F7 }, { KEY_F8, XK_F8 }, { KEY_F9, XK_F9 }, { KEY_F10, XK_F10 }, { KEY_F11, XK_F11 }, { KEY_F12, XK_F12 },
    { KEY_RIGHTCTRL, XK_Control_R }, { KEY_RIGHTALT, XK_Alt_R }, { KEY_HOME, XK_Home }, { KEY_UP, XK_Up }, { KEY_PAGEUP, XK_Prior }, { KEY_LEFT, XK_Left }, { KEY_RIGHT, XK_Right }, { KEY_END, XK_End }, { KEY_DOWN, XK_Down }, { KEY_PAGEDOWN, XK_Next }, { KEY_INSERT, XK_Insert }, { KEY_DELETE, XK_Delete },
    { KEY_KP0, XK_KP_Insert }, { KEY_KP1, XK_KP_End }, { KEY_KP2, XK_KP_Down }, { KEY_KP3, XK_KP_Next }, { KEY_KP4, XK_KP_Left }, { KEY_KP5, XK_KP_Begin }, { KEY_KP6, XK_KP_Right }, { KEY_KP7, XK_KP_Home }, { KEY_KP8, XK_KP_Up }, { KEY_KP9, XK_KP_Prior }, { KEY_KPDOT, XK_KP_Delete },
    { KEY_KPENTER, XK_KP_Enter }, { KEY_KPPLUS, XK_KP_Add }, { KEY_KPMINUS, XK_KP_Subtract }, { KEY_KPASTERISK, XK_KP_Multiply }, { KEY_KPSLASH, XK_KP_Divide }, { KEY_NUMLOCK, XK_Num_Lock }, { KEY_SCROLLLOCK, XK_Scroll_Lock }, { KEY_PAUSE, XK_Pause }, { KEY_SYSRQ, XK_Print } };
static unsigned char pc[256], sgi[256];                                  /* pc[SGI's number], sgi[the PC's number]; the same number where nothing is to do */
static void numbers(Display *d)
{   int i, k, top = 255; for (i = 0; i < 256; i++) pc[i] = sgi[i] = i;
    if (REAL(XKeysymToKeycode)(d, 'a') == KEY_A + 8) return;
    memset(pc, 0, sizeof pc); memset(sgi, 0, sizeof sgi);
    for (i = 0; i < (int)(sizeof keys / sizeof *keys); i++) if ((k = REAL(XKeysymToKeycode)(d, keys[i].s)) && keys[i].k + 8 < 256 && !pc[k]) pc[k] = keys[i].k + 8, sgi[keys[i].k + 8] = k;
    for (i = 8; i < 256; i++) if (!pc[i]) { while (top > 8 && sgi[top]) top--; if (top > 8) pc[i] = top, sgi[top] = i; } }      /* keys that a PC does not have: at the end */
/* Xlib calls some of these functions itself, and must see the server's own numbers */
static int by_xlib(void *caller) { static char *lo, *hi; Dl_info i; if (!lo && dladdr((void *)XListExtensions, &i)) { FILE *f = fopen("/proc/self/maps", "r"); char l[600]; unsigned long a, b, base = (unsigned long)i.dli_fbase; const char *file = i.dli_fname; hi = (char *)base; while (f && fgets(l, sizeof l, f)) if (sscanf(l, "%lx-%lx", &a, &b) == 2 && a >= base && strstr(l, strrchr(file, '/') ? strrchr(file, '/') : file)) hi = (char *)b; if (f) fclose(f); lo = (char *)base; } return (char *)caller >= lo && (char *)caller < hi; }
#define OURS_HERE(d) (!by_xlib(__builtin_return_address(0)) && dpy_of(d)->on)
static struct dpy *dpy_of(Display *d)
{   struct dpy *p; int a, b, i, major = 2, minor = 2;
    pthread_mutex_lock(&lock); for (p = dpys; p && p->d != d; p = p->next) ; pthread_mutex_unlock(&lock);
    if (p) return p;
    p = calloc(1, sizeof *p); p->d = d; p->log = getenv("XI2_LOG") != 0;
    if (XQueryExtension(d, "XInputExtension", &p->opcode, &a, &b) && REAL(XIQueryVersion) && strstr(ServerVendor(d), "Silicon Graphics")) p->on = 1;
    else if (p->opcode && REAL(XIQueryVersion)(d, &major, &minor) != Success) p->on = 1;
    if (p->log) fprintf(stderr, "xi2-core: %s\n", p->on ? "the server has no XInput 2, core events are translated" : "the server has XInput 2, nothing to do");
    pthread_mutex_lock(&lock); p->next = dpys; dpys = p; i = p->on; p->on = 0; pthread_mutex_unlock(&lock);
    if (i) numbers(d);
    p->on = i;
    return p; }
static struct win *win_of(Display *d, Window w, int make)
{   struct win *p; pthread_mutex_lock(&lock); for (p = wins; p && (p->w != w || p->d != d); p = p->next) ;
    if (!p && make) { p = calloc(1, sizeof *p); p->d = d; p->w = w; p->next = wins; wins = p; } pthread_mutex_unlock(&lock); return p; }
static long core_mask(unsigned xi)
{   long m = 0;
    if (xi & 1u << XI_KeyPress) m |= KeyPressMask; if (xi & 1u << XI_KeyRelease) m |= KeyReleaseMask; if (xi & 1u << XI_ButtonPress) m |= ButtonPressMask; if (xi & 1u << XI_ButtonRelease) m |= ButtonReleaseMask;
    if (xi & 1u << XI_Motion) m |= PointerMotionMask; if (xi & 1u << XI_Enter) m |= EnterWindowMask; if (xi & 1u << XI_Leave) m |= LeaveWindowMask; if (xi & (1u << XI_FocusIn | 1u << XI_FocusOut)) m |= FocusChangeMask;
    return m; }
static unsigned types(const XIEventMask *m) { unsigned r = 0; int i; for (i = 0; i < 8 * m->mask_len && i < 32; i++) if (XIMaskIsSet(m->mask, i)) r |= 1u << i; return r; }

Status XIQueryVersion(Display *d, int *major, int *minor)
{   struct dpy *p = dpy_of(d); if (!p->on) return REAL(XIQueryVersion)(d, major, minor);
    if (!p->opcode) return BadRequest; *major = 2; if (*minor > 2) *minor = 2; return Success; }
static XIDeviceInfo *device(Display *d, XIDeviceInfo *i, int id)
{   i->deviceid = id; i->name = strdup(id == POINTER ? "Virtual core pointer" : "Virtual core keyboard"); i->use = id == POINTER ? XIMasterPointer : XIMasterKeyboard; i->attachment = id == POINTER ? KEYBOARD : POINTER; i->enabled = 1;
    if (id == POINTER) { XIButtonClassInfo *b = calloc(1, sizeof *b); int k; i->num_classes = 3; i->classes = calloc(3, sizeof *i->classes); b->type = XIButtonClass; b->sourceid = id; b->num_buttons = 7; b->labels = calloc(7, sizeof(Atom)); b->state.mask_len = 1; b->state.mask = calloc(4, 1); i->classes[0] = (XIAnyClassInfo *)b;
        for (k = 0; k < 2; k++) { XIValuatorClassInfo *v = calloc(1, sizeof *v); v->type = XIValuatorClass; v->sourceid = id; v->number = k; v->label = XInternAtom(d, k ? "Rel Y" : "Rel X", 0); v->min = v->max = -1; v->resolution = 1; v->mode = XIModeRelative; i->classes[1 + k] = (XIAnyClassInfo *)v; } }
    else { XIKeyClassInfo *k = calloc(1, sizeof *k); int lo, hi, n; XDisplayKeycodes(d, &lo, &hi); k->type = XIKeyClass; k->sourceid = id; k->num_keycodes = hi - lo + 1; k->keycodes = calloc(k->num_keycodes, sizeof(int)); for (n = lo; n <= hi; n++) k->keycodes[n - lo] = n; i->num_classes = 1; i->classes = calloc(1, sizeof *i->classes); i->classes[0] = (XIAnyClassInfo *)k; }
    return i; }
static XIDeviceInfo *given[8];                                            /* lists that came from here, for XIFreeDeviceInfo */
XIDeviceInfo *XIQueryDevice(Display *d, int id, int *n)
{   XIDeviceInfo *r; int k = 0, i; if (!dpy_of(d)->on) return REAL(XIQueryDevice)(d, id, n);
    if (id != XIAllDevices && id != XIAllMasterDevices && id != POINTER && id != KEYBOARD) { *n = 0; return 0; }
    r = calloc(3, sizeof *r); if (id != KEYBOARD) device(d, r + k++, POINTER); if (id != POINTER) device(d, r + k++, KEYBOARD); *n = k;
    pthread_mutex_lock(&lock); for (i = 0; i < 7 && given[i]; i++) ; given[i] = r; pthread_mutex_unlock(&lock); return r; }
void XIFreeDeviceInfo(XIDeviceInfo *r)
{   int i, k, mine = 0; if (!r) return; pthread_mutex_lock(&lock); for (i = 0; i < 8; i++) if (given[i] == r) given[i] = 0, mine = 1; pthread_mutex_unlock(&lock); if (!mine) { REAL(XIFreeDeviceInfo)(r); return; }
    for (; r->name; r++) { for (k = 0; k < r->num_classes; k++) free(r->classes[k]); free(r->classes); free(r->name); r->name = 0; } }      /* small parts and the list itself stay: a few bytes */

/* selecting: the program's own core mask and ours are one for the server */
static int apply(struct win *w) { return REAL(XSelectInput)(w->d, w->w, w->own | w->core); }
int XISelectEvents(Display *d, Window w, XIEventMask *m, int n)
{   struct win *p; unsigned t = 0; int i; XWindowAttributes a; if (!dpy_of(d)->on) return REAL(XISelectEvents)(d, w, m, n);
    for (i = 0; i < n; i++) t |= types(m + i); if (w == DefaultRootWindow(d)) t &= ~(1u << XI_ButtonPress);
    if (!(p = win_of(d, w, 0))) { if (!core_mask(t)) return Success; p = win_of(d, w, 1); if (XGetWindowAttributes(d, w, &a)) p->own = a.your_event_mask; }
    p->xi = t; p->core = core_mask(t); if (dpy_of(d)->log) fprintf(stderr, "xi2-core: window %#lx wants %#x, core %#lx and its own %#lx\n", w, t, p->core, p->own); apply(p); return Success; }
int XSelectInput(Display *d, Window w, long m) { struct win *p = win_of(d, w, 0); if (!p) return REAL(XSelectInput)(d, w, m); p->own = m; return apply(p); }
int XChangeWindowAttributes(Display *d, Window w, unsigned long v, XSetWindowAttributes *a)
{   struct win *p = v & CWEventMask ? win_of(d, w, 0) : 0; XSetWindowAttributes b; if (!p) return REAL(XChangeWindowAttributes)(d, w, v, a); b = *a; p->own = a->event_mask; b.event_mask |= p->core; return REAL(XChangeWindowAttributes)(d, w, v, &b); }
int XDestroyWindow(Display *d, Window w) { struct win **q, *p; pthread_mutex_lock(&lock); for (q = &wins; (p = *q); ) if (p->w == w && p->d == d) { *q = p->next; free(p); } else q = &p->next; pthread_mutex_unlock(&lock); return REAL(XDestroyWindow)(d, w); }

/* events: the data waits here until it is fetched (XGetEventData) and freed */
struct data { union { XIDeviceEvent dev; XIEnterEvent enter; } e; unsigned char buttons[4], axes[4]; double at[2]; unsigned cookie; struct data *next; };
static struct data *kept; static unsigned cookies;
static void state(XIButtonState *b, XIModifierState *m, XIGroupState *g, struct data *x, unsigned s)
{   int i; for (i = 1; i <= 5; i++) if (s & Button1Mask << (i - 1)) XISetMask(x->buttons, i); b->mask_len = 4; b->mask = x->buttons; m->base = m->effective = s & 0xff; g->base = g->effective = s >> 13 & 3; }
static void turn(Display *d, XEvent *e)
{   struct dpy *p = dpy_of(d); struct win *w; struct data *x; int t = 0; unsigned serial = 0; Bool sent;
    switch (e->type) { case KeyPress: t = XI_KeyPress; break; case KeyRelease: t = XI_KeyRelease; break; case ButtonPress: t = XI_ButtonPress; break; case ButtonRelease: t = XI_ButtonRelease; break; case MotionNotify: t = XI_Motion; break;
        case EnterNotify: t = XI_Enter; break; case LeaveNotify: t = XI_Leave; break; case FocusIn: t = XI_FocusIn; break; case FocusOut: t = XI_FocusOut; break; default: return; }
    if (!p->on || !(w = win_of(d, e->xany.window, 0)) || !(w->xi & 1u << t) || !(x = calloc(1, sizeof *x))) return;
    (void)serial; sent = e->xany.send_event;
    if (t == XI_Enter || t == XI_Leave || t == XI_FocusIn || t == XI_FocusOut) { XIEnterEvent *o = &x->e.enter;
        o->type = GenericEvent; o->serial = e->xany.serial; o->send_event = sent; o->display = d; o->extension = p->opcode; o->evtype = t; o->event = e->xany.window; o->root = DefaultRootWindow(d); o->buttons.mask_len = 4; o->buttons.mask = x->buttons;
        if (t == XI_Enter || t == XI_Leave) { XCrossingEvent *c = &e->xcrossing; o->deviceid = o->sourceid = POINTER; o->time = c->time; o->detail = c->detail; o->mode = c->mode; o->root = c->root; o->child = c->subwindow; o->root_x = c->x_root; o->root_y = c->y_root; o->event_x = c->x; o->event_y = c->y; o->focus = c->focus; o->same_screen = c->same_screen; state(&o->buttons, &o->mods, &o->group, x, c->state); }
        else { o->deviceid = o->sourceid = KEYBOARD; o->detail = e->xfocus.detail; o->mode = e->xfocus.mode; o->focus = t == XI_FocusIn; o->same_screen = 1; }
    } else { XIDeviceEvent *o = &x->e.dev; XKeyEvent *k = &e->xkey;                /* key, button and motion begin alike */
        o->type = GenericEvent; o->serial = k->serial; o->send_event = sent; o->display = d; o->extension = p->opcode; o->evtype = t; o->time = k->time; o->deviceid = o->sourceid = t <= XI_KeyRelease ? KEYBOARD : POINTER;
        o->detail = t <= XI_KeyRelease ? pc[k->keycode & 255] : t == XI_Motion ? 0 : (int)e->xbutton.button; o->root = k->root; o->event = k->window; o->child = k->subwindow; o->root_x = k->x_root; o->root_y = k->y_root; o->event_x = k->x; o->event_y = k->y;
        state(&o->buttons, &o->mods, &o->group, x, k->state); o->valuators.mask = x->axes; o->valuators.mask_len = 4; o->valuators.values = x->at;
        if (t == XI_Motion) { XISetMask(x->axes, 0); XISetMask(x->axes, 1); x->at[0] = k->x_root; x->at[1] = k->y_root; } }
    pthread_mutex_lock(&lock); x->cookie = OURS + (cookies++ & 0xffff); x->next = kept; kept = x; { struct data **q = &kept; int n = 0; while (*q && n < 256) q = &(*q)->next, n++; if (*q) { struct data *o = *q; *q = 0; while (o) { struct data *z = o->next; free(o); o = z; } } } pthread_mutex_unlock(&lock);
    { XGenericEventCookie c = { 0 }; c.type = GenericEvent; c.serial = e->xany.serial; c.send_event = sent; c.display = d; c.extension = p->opcode; c.evtype = t; c.cookie = x->cookie; memset(e, 0, sizeof *e); e->xcookie = c; } }
int XNextEvent(Display *d, XEvent *e) { int r = REAL(XNextEvent)(d, e); turn(d, e); return r; }
Bool XGetEventData(Display *d, XGenericEventCookie *c)
{   struct data *x; if (c->type != GenericEvent || (c->cookie & 0xffff0000u) != OURS || !dpy_of(d)->on) return REAL(XGetEventData)(d, c); if (c->data) return False;
    pthread_mutex_lock(&lock); for (x = kept; x && x->cookie != c->cookie; x = x->next) ; pthread_mutex_unlock(&lock); if (!x) return False; c->data = &x->e; return True; }
void XFreeEventData(Display *d, XGenericEventCookie *c)
{   struct data **q, *x; if (c->type != GenericEvent || (c->cookie & 0xffff0000u) != OURS || !dpy_of(d)->on) { REAL(XFreeEventData)(d, c); return; }
    if (!c->data) return; pthread_mutex_lock(&lock); for (q = &kept; (x = *q) && x->cookie != c->cookie; q = &x->next) ; if (x) { *q = x->next; free(x); } pthread_mutex_unlock(&lock); c->data = 0; }

/* the rest are core requests by another name */
Bool XIQueryPointer(Display *d, int id, Window w, Window *root, Window *child, double *rx, double *ry, double *wx, double *wy, XIButtonState *b, XIModifierState *m, XIGroupState *g)
{   int a, c, e, f; unsigned s; Bool r; struct data x; if (!dpy_of(d)->on) return REAL(XIQueryPointer)(d, id, w, root, child, rx, ry, wx, wy, b, m, g);
    r = XQueryPointer(d, w, root, child, &a, &c, &e, &f, &s); memset(&x, 0, sizeof x); memset(m, 0, sizeof *m); memset(g, 0, sizeof *g); state(b, m, g, &x, s); b->mask = malloc(4); memcpy(b->mask, x.buttons, 4); *rx = a; *ry = c; *wx = e; *wy = f; return r; }
Bool XIGetClientPointer(Display *d, Window w, int *id) { if (!dpy_of(d)->on) return REAL(XIGetClientPointer)(d, w, id); *id = POINTER; return True; }
Status XIDefineCursor(Display *d, int id, Window w, Cursor c) { return dpy_of(d)->on ? (XDefineCursor(d, w, c), Success) : REAL(XIDefineCursor)(d, id, w, c); }
Status XIUndefineCursor(Display *d, int id, Window w) { return dpy_of(d)->on ? (XUndefineCursor(d, w), Success) : REAL(XIUndefineCursor)(d, id, w); }
Bool XIWarpPointer(Display *d, int id, Window s, Window t, double sx, double sy, unsigned sw, unsigned sh, double x, double y) { return dpy_of(d)->on ? (XWarpPointer(d, s, t, (int)sx, (int)sy, sw, sh, (int)x, (int)y), True) : REAL(XIWarpPointer)(d, id, s, t, sx, sy, sw, sh, x, y); }
Status XIGrabDevice(Display *d, int id, Window w, Time t, Cursor c, int mode, int paired, Bool owner, XIEventMask *m)
{   int r; if (!dpy_of(d)->on) return REAL(XIGrabDevice)(d, id, w, t, c, mode, paired, owner, m);
    if (id == KEYBOARD) r = XGrabKeyboard(d, w, owner, mode, paired, t);
    else r = XGrabPointer(d, w, owner, core_mask(types(m)) & (ButtonPressMask | ButtonReleaseMask | PointerMotionMask | EnterWindowMask | LeaveWindowMask), mode, paired, None, c, t);
    if (dpy_of(d)->log) fprintf(stderr, "xi2-core: grab of %d on %#lx: %d\n", id, w, r); return r; }
Status XIUngrabDevice(Display *d, int id, Time t) { if (!dpy_of(d)->on) return REAL(XIUngrabDevice)(d, id, t); if (id == KEYBOARD) XUngrabKeyboard(d, t); else XUngrabPointer(d, t); return Success; }
Status XIAllowEvents(Display *d, int id, int mode, Time t) { return dpy_of(d)->on ? (XAllowEvents(d, mode, t), Success) : REAL(XIAllowEvents)(d, id, mode, t); }
Status XISetFocus(Display *d, int id, Window w, Time t) { return dpy_of(d)->on ? (XSetInputFocus(d, w, RevertToParent, t), Success) : REAL(XISetFocus)(d, id, w, t); }
Status XIGetFocus(Display *d, int id, Window *w) { int r; return dpy_of(d)->on ? (XGetInputFocus(d, w, &r), Success) : REAL(XIGetFocus)(d, id, w); }
Atom *XIListProperties(Display *d, int id, int *n) { if (!dpy_of(d)->on) return REAL(XIListProperties)(d, id, n); *n = 0; return 0; }
Status XIGetProperty(Display *d, int id, Atom p, long o, long l, Bool del, Atom t, Atom *type, int *f, unsigned long *n, unsigned long *left, unsigned char **data)
{   if (!dpy_of(d)->on) return REAL(XIGetProperty)(d, id, p, o, l, del, t, type, f, n, left, data); *type = None; *f = 0; *n = *left = 0; *data = 0; return Success; }

/* the keyboard's table, with the PC's numbers */
static void *moved(void *old, size_t size, int max) { char *n; int i; if (!old) return 0; n = calloc(256, size); for (i = 8; i < 256; i++) if (sgi[i] && sgi[i] <= max) memcpy(n + size * i, (char *)old + size * sgi[i], size); free(old); return n; }
static XkbDescPtr renumber(XkbDescPtr x)
{   int m; if (!x) return x; m = x->max_key_code; if (m == 255) return x;
    if (x->map) { x->map->key_sym_map = moved(x->map->key_sym_map, sizeof(XkbSymMapRec), m); x->map->modmap = moved(x->map->modmap, 1, m); }
    if (x->server) { x->server->key_acts = moved(x->server->key_acts, sizeof *x->server->key_acts, m); x->server->behaviors = moved(x->server->behaviors, sizeof *x->server->behaviors, m); x->server->explicit = moved(x->server->explicit, sizeof *x->server->explicit, m); x->server->vmodmap = moved(x->server->vmodmap, sizeof *x->server->vmodmap, m); }
    if (x->names) x->names->keys = moved(x->names->keys, sizeof *x->names->keys, m);
    x->min_key_code = 8; x->max_key_code = 255; return x; }
XkbDescPtr XkbGetMap(Display *d, unsigned which, unsigned dev) { XkbDescPtr x = REAL(XkbGetMap)(d, which, dev); return OURS_HERE(d) ? renumber(x) : x; }
XkbDescPtr XkbGetKeyboard(Display *d, unsigned which, unsigned dev) { XkbDescPtr x = REAL(XkbGetKeyboard)(d, which, dev); return OURS_HERE(d) ? renumber(x) : x; }
Status XkbGetUpdatedMap(Display *d, unsigned which, XkbDescPtr x)
{   XkbDescPtr n; XkbClientMapPtr c; XkbServerMapPtr s; if (!OURS_HERE(d) || x->max_key_code != 255) return REAL(XkbGetUpdatedMap)(d, which, x);
    if (!(n = XkbGetMap(d, which, x->device_spec))) return BadAlloc; if (n->map) c = x->map, x->map = n->map, n->map = c; if (n->server) s = x->server, x->server = n->server, n->server = s; XkbFreeKeyboard(n, 0, True); return Success; }
static unsigned names_max(XkbDescPtr x) { return x->max_key_code; }
Status XkbGetNames(Display *d, unsigned which, XkbDescPtr x)
{   Status r; int lo = x->min_key_code, hi, a, b; if (!OURS_HERE(d) || names_max(x) != 255) return REAL(XkbGetNames)(d, which, x);
    REAL(XDisplayKeycodes)(d, &a, &b); hi = x->max_key_code; x->min_key_code = a; x->max_key_code = b; r = REAL(XkbGetNames)(d, which, x); x->min_key_code = lo; x->max_key_code = hi; if (x->names) x->names->keys = moved(x->names->keys, sizeof *x->names->keys, b); return r; }
int XDisplayKeycodes(Display *d, int *lo, int *hi) { if (!OURS_HERE(d)) return REAL(XDisplayKeycodes)(d, lo, hi); *lo = 8; *hi = 255; return 1; }
KeyCode XKeysymToKeycode(Display *d, KeySym s) { KeyCode k = REAL(XKeysymToKeycode)(d, s); return OURS_HERE(d) ? pc[k] : k; }
KeySym XKeycodeToKeysym(Display *d, KeyCode k, int i) { return REAL(XKeycodeToKeysym)(d, OURS_HERE(d) ? sgi[k] : k, i); }
KeySym XkbKeycodeToKeysym(Display *d, KeyCode k, int g, int l) { return REAL(XkbKeycodeToKeysym)(d, OURS_HERE(d) ? sgi[k] : k, g, l); }
KeySym *XGetKeyboardMapping(Display *d, KeyCode first, int n, int *per)
{   KeySym *all, *r; int lo, hi, i; if (!OURS_HERE(d)) return REAL(XGetKeyboardMapping)(d, first, n, per); REAL(XDisplayKeycodes)(d, &lo, &hi); if (!(all = REAL(XGetKeyboardMapping)(d, lo, hi - lo + 1, per))) return 0;
    r = calloc(n, *per * sizeof *r); for (i = 0; i < n && first + i < 256; i++) { int k = sgi[first + i]; if (k >= lo && k <= hi) memcpy(r + i * *per, all + (k - lo) * *per, *per * sizeof *r); } XFree(all); return r; }
int XQueryKeymap(Display *d, char out[32]) { char b[32]; int i, r = REAL(XQueryKeymap)(d, b); if (!OURS_HERE(d)) { memcpy(out, b, 32); return r; } memset(out, 0, 32); for (i = 8; i < 256; i++) if (b[i / 8] >> i % 8 & 1) out[pc[i] / 8] |= 1 << pc[i] % 8; return r; }
int XGrabKey(Display *d, int k, unsigned m, Window w, Bool o, int p, int q) { return REAL(XGrabKey)(d, OURS_HERE(d) && k ? sgi[k & 255] : k, m, w, o, p, q); }
int XUngrabKey(Display *d, int k, unsigned m, Window w) { return REAL(XUngrabKey)(d, OURS_HERE(d) && k ? sgi[k & 255] : k, m, w); }
