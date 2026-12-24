/*
 * The client side of SGI's X extensions, as IRIX's libXext has it and the host's does not.
 *
 * SCREEN-SAVER: a program registers as the saver of a screen and gets an event when to start and when to stop
 * (server side: MFBX, Xext/sgisaver.c).  Wire format and event structure as in IRIX 6.5's XScreenSaver.o.
 */
#include <stdlib.h>
#include <X11/Xlib.h>
#include <X11/Xlibint.h>

typedef struct {
    int type;                           /* event base: start, event base + 1: stop */
    unsigned long serial;
    Bool send_event;
    Display *display;
    Window window;                      /* always 0 */
    int screen;
} SaverEvent;

typedef struct { CARD8 reqType, minor; CARD16 length B16; CARD32 screen B32; } xSaverReq;
typedef struct { BYTE type, status; CARD16 sequenceNumber B16; CARD32 length B32; CARD16 major B16, minor B16; CARD32 pad[5]; } xSaverReply;
#define sz_xSaverReq 8
#define sz_xSaverReply 32
#define X_Saver 0                       /* for the request macros; the real code is the extension's */
#define X_SaverQueryVersion 0
#define X_SaverEnable 1
#define X_SaverDisable 2

static struct ext { struct ext *next; Display *d; XExtCodes *codes; } *known;       /* codes NULL: the server lacks it */

static Bool saver_to_host(Display *d, XEvent *host, xEvent *wire)
{
    SaverEvent *e = (SaverEvent *)host;
    e->type = wire->u.u.type & 0x7f;
    e->serial = _XSetLastRequestRead(d, (xGenericReply *)wire);
    e->send_event = (wire->u.u.type & 0x80) != 0;
    e->display = d;
    e->window = 0;
    e->screen = ((CARD32 *)wire)[1];
    return True;
}

static int saver_closed(Display *d, XExtCodes *codes)
{
    struct ext **p = &known, *e;
    (void)codes;
    while ((e = *p)) {
        if (e->d == d) { *p = e->next; free(e); }
        else p = &e->next;
    }
    return 0;
}

static XExtCodes *saver(Display *d)
{
    struct ext *e;
    int i;
    for (e = known; e; e = e->next)
        if (e->d == d) return e->codes;
    if (!(e = calloc(1, sizeof *e))) return NULL;
    e->d = d;
    e->codes = XInitExtension(d, "SCREEN-SAVER");
    e->next = known;
    known = e;
    if (e->codes) {
        for (i = 0; i < 2; i++) XESetWireToEvent(d, e->codes->first_event + i, saver_to_host);
        XESetCloseDisplay(d, e->codes->extension, saver_closed);
    }
    return e->codes;
}

Bool XScreenSaverQueryExtension(Display *d, int *event_base, int *error_base)
{
    XExtCodes *c = saver(d);
    if (!c) return False;
    *event_base = c->first_event;
    *error_base = c->first_error;
    return True;
}

static Bool saver_request(Display *dpy, int minor, int screen, xSaverReply *rep)
{
    XExtCodes *c = saver(dpy);
    xSaverReq *req;
    Bool ok;
    if (!c) return False;
    LockDisplay(dpy);
    if (minor == X_SaverQueryVersion) {
        xReq *r;
        GetEmptyReq(Saver, r);
        r->reqType = c->major_opcode;
        r->data = minor;
    } else {
        GetReq(Saver, req);
        req->reqType = c->major_opcode;
        req->minor = minor;
        req->screen = screen;
    }
    ok = _XReply(dpy, (xReply *)rep, 0, xTrue) != 0;
    UnlockDisplay(dpy);
    SyncHandle();
    return ok;
}

Bool XScreenSaverQueryVersion(Display *d, int *major, int *minor)
{
    xSaverReply rep;
    if (!saver_request(d, X_SaverQueryVersion, 0, &rep)) return False;
    *major = rep.major;
    *minor = rep.minor;
    return True;
}

Bool XScreenSaverEnable(Display *d, int screen)
{
    xSaverReply rep;
    return saver_request(d, X_SaverEnable, screen, &rep) && rep.status == 1;
}

Bool XScreenSaverDisable(Display *d, int screen)
{
    xSaverReply rep;
    return saver_request(d, X_SaverDisable, screen, &rep) && rep.status == 1;
}

/*
 * Requests of SGI-SUNDRY-NONSTANDARD and READDISPLAY.  MFBX does not have these extensions yet: every call says so, as IRIX's
 * library does with a server without them.
 */
void *XSGIDeviceQuery(Display *d, unsigned device, unsigned what, int *count) { (void)d; (void)device; (void)what; if (count) *count = 0; return NULL; }
Status XSGIDeviceControl(Display *d, unsigned device, int count, void *values) { (void)d; (void)device; (void)count; (void)values; return 0; }
Status XSGIMiscConstrainValuator(Display *d) { (void)d; return 0; }
Status XSGIMiscCycleColorCell(Display *d) { (void)d; return 0; }
Status XSGIMiscSetThirdCursorColor(Display *d) { (void)d; return 0; }
/* what the screen shows, whatever window it belongs to: from the root window, so without overlay planes and the pointer */
XImage *XReadDisplay(Display *d, Window w, int x, int y, unsigned wide, unsigned high, unsigned long hints, unsigned long *got)
{
    Window root = DefaultRootWindow(d), child;
    XWindowAttributes a;
    int rx, ry, sw = DisplayWidth(d, DefaultScreen(d)), sh = DisplayHeight(d, DefaultScreen(d));
    (void)hints;
    if (got) *got = 0;
    if (!XGetWindowAttributes(d, w, &a) || !XTranslateCoordinates(d, w, root, x, y, &rx, &ry, &child)) return NULL;
    if (rx < 0 || ry < 0 || !wide || !high || rx + (int)wide > sw || ry + (int)high > sh) return NULL;
    return XGetImage(d, root, rx, ry, wide, high, AllPlanes, ZPixmap);
}
/* called by SGI's libXi: turns on a mode of SGI's own libX11 */
void _XSGISetPropertySync(Display *d, int on) { (void)d; (void)on; }
/* the X authority data, kept for IRIS GL programs that draw on another machine (dgl) */
int _XSGISaveAuthInfo(void) { return 0; }
int _XSGIRetreiveAuthInfo(void) { return 0; }
