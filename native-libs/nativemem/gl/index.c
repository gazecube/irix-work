/*
 * Colour index mode for a host OpenGL without it.
 *
 * On SGI's hardware every window could hold colour numbers instead of colours, and IRIS GL starts each window that way.  Today's
 * OpenGL has no such visuals.  Here the 8-bit PseudoColor visuals of the X server (MFBX has them as real planes) are offered as
 * colour index visuals.  A context for one draws into an off-screen RGB buffer, with the
 * colour number as the red value; what is shown goes to the window as 8-bit pixels, and the X server applies the colour map.
 * Windows of 12 bits (4096 colours, as on SGI's larger boards) have their upper four bits as the green value.
 * So colour map animation, logic operations and shading between colour numbers work as they did.
 *
 * Part of the libGL.so of gen_libgl.py: the functions here take the place of the plain jumps to the host's.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <GL/gl.h>
#include <GL/glx.h>
#include <X11/Xutil.h>
#include <dlfcn.h>
#include <X11/Xatom.h>
#include <string.h>
#include <time.h>

extern void *gl_real(const char *name);
#define REAL(name) ({ static __typeof__(&name) f_; if (!f_) f_ = (__typeof__(&name))gl_real(#name); f_; })

struct shown {                              /* a window that a context has drawn in, and what is in it */
    struct shown *next;
    Window win;
    GLXPbuffer buf;
    unsigned w, h;
    GC gc;
    int dirty;
};
struct ci {                                 /* a colour index context; IRIS GL uses one for many windows, in turn */
    struct ci *next;
    GLXContext ctx;
    GLXFBConfig config;
    Display *d;
    XVisualInfo vis;
    struct shown *windows, *w;              /* w: the current one */
    int begun;
};
static struct ci *all, *cur;                /* cur: the current context, if it is one of ours */
static float current_index = 1;

/* ---- visuals ---- */
static int is_ci(const XVisualInfo *v) { return v && v->class == PseudoColor && (v->depth == 8 || v->depth == 12); }
static int deep(void) { return cur && cur->vis.depth == 12; }
#define RED(i) ((float)fmod(i, 256) / 255)
#define GREEN(i) (deep() ? floorf((i) / 256) / 255 : 0)
#define WHOLE(i) ((i) & (deep() ? 4095 : 255))
/* the windows of 12 bits all lie in the ordinary planes: one with double buffering, one without, and so on */
static int deep_twice(Display *d, const XVisualInfo *v)
{
    XVisualInfo want, *l;
    int i, n = 0, r = 1;
    want.screen = v->screen; want.depth = 12; want.class = PseudoColor;
    l = XGetVisualInfo(d, VisualScreenMask | VisualDepthMask | VisualClassMask, &want, &n);
    for (i = 0; i < n; i++) if (l[i].visualid == v->visualid) r = !(i & 1);
    if (l) XFree(l);
    return r;
}

/* What a visual is for.  The planes above and below are listed in a property of the server, with their layer.  The 8-bit visuals
 * that are not listed are the ones for ordinary windows (MFBX: "solid"): IRIS GL looks for one with double buffering and one
 * without, so every second one says that it has none. */
static struct { VisualID id; int layer, twice, clear; } known[16];
static int count;
static int purpose(Display *d, const XVisualInfo *v, int *twice)
{
        static Display *of;
    int i;
    if (of != d) {
        Atom type, a = XInternAtom(d, "SERVER_OVERLAY_VISUALS", True);
        unsigned long n = 0, more, *p = NULL, k;
        XVisualInfo want, *l;
        int fmt, m = 0, plain = 0;
        of = d;
        count = 0;
        want.screen = v->screen; want.depth = 8; want.class = PseudoColor;
        if (a) XGetWindowProperty(d, RootWindow(d, v->screen), a, 0, 4096, False, a, &type, &fmt, &n, &more, (unsigned char **)&p);
        l = XGetVisualInfo(d, VisualScreenMask | VisualDepthMask | VisualClassMask, &want, &m);
        for (i = 0; i < m && count < 16; i++, count++) {
            known[count].id = l[i].visualid;
            known[count].layer = known[count].twice = known[count].clear = 0;
            for (k = 0; k + 3 < n && p[k] != l[i].visualid; k += 4) ;
            if (k + 3 < n) { known[count].layer = (int)p[k + 3]; known[count].clear = p[k + 1] == 1; }
            else known[count].twice = !(plain++ & 1);
        }
        if (p) XFree(p);
        if (l) XFree(l);
    }
    for (i = 0; i < count && known[i].id != v->visualid; i++) ;
    *twice = i < count && known[i].twice;
    return i < count ? known[i].layer : 0;
}

/* has it a colour that lets through what is below? */
static int purpose_clear(Display *d, const XVisualInfo *v)
{
    int i, twice;
    purpose(d, v, &twice);
    for (i = 0; i < count && known[i].id != v->visualid; i++) ;
    return i < count && known[i].clear;
}

int glXGetConfig(Display *d, XVisualInfo *v, int attr, int *val)
{
    int twice, layer;
    if (!is_ci(v)) return REAL(glXGetConfig)(d, v, attr, val);
    if (v->depth == 12) { layer = 0; twice = deep_twice(d, v); } else layer = purpose(d, v, &twice);
    switch (attr) {
    case GLX_USE_GL: *val = layer >= 0; break;
    case GLX_DOUBLEBUFFER: *val = twice; break;
    case GLX_BUFFER_SIZE: *val = v->depth; break;
    case GLX_DEPTH_SIZE: *val = layer ? 0 : 24; break;
    case GLX_STENCIL_SIZE: *val = layer ? 0 : 8; break;
    case GLX_LEVEL: *val = layer; break;
    case GLX_TRANSPARENT_TYPE: *val = purpose_clear(d, v) ? GLX_TRANSPARENT_INDEX : GLX_NONE; break;
    default: *val = 0;                      /* no RGBA, no colour bits, no stereo, no accumulation, no samples */
    }
    return 0;
}

/* Without GLX_RGBA a program asks for a colour index window, and GLX_LEVEL names the plane: exactly these, and of those that have enough
 * of everything the smallest.  In the planes above, one with a transparent colour comes first.  The host knows none of them. */
XVisualInfo *glXChooseVisual(Display *d, int screen, int *want)
{
    static const int exact[] = { GLX_LEVEL, GLX_DOUBLEBUFFER, GLX_STEREO }, least[] = { GLX_BUFFER_SIZE, GLX_DEPTH_SIZE, GLX_STENCIL_SIZE, GLX_AUX_BUFFERS };
    int must[3] = { 0 }, need[4] = { 0 }, rgba = 0, clear = GLX_DONT_CARE, *p, i, k, n = 0, v, score, best = -1, top = 0;
    XVisualInfo ask, *l, *r = NULL;
    for (p = want; p && *p; p++)
        switch (*p) {
        case GLX_USE_GL: break;
        case GLX_RGBA: rgba = 1; break;
        case GLX_DOUBLEBUFFER: must[1] = 1; break;
        case GLX_STEREO: must[2] = 1; break;
        case GLX_LEVEL: must[0] = *++p; break;
        case GLX_TRANSPARENT_TYPE: clear = *++p; break;
        default: v = *p++; for (k = 0; k < 4; k++) if (least[k] == v) need[k] = *p;
        }
    if (rgba) return REAL(glXChooseVisual)(d, screen, want);
    for (p = want, k = 8; p && *p; p++) if (*p == GLX_BUFFER_SIZE && p[1] > 8 && p[1] <= 12) k = 12; else if (*p >= GLX_BUFFER_SIZE && *p != GLX_RGBA && *p != GLX_DOUBLEBUFFER && *p != GLX_STEREO) p++;
    ask.screen = screen; ask.depth = k; ask.class = PseudoColor;
    if (!(l = XGetVisualInfo(d, VisualScreenMask | VisualDepthMask | VisualClassMask, &ask, &n))) return NULL;
    for (i = 0; i < n; i++) {
        glXGetConfig(d, l + i, GLX_USE_GL, &v);
        if (!v) continue;
        for (k = 0; k < 3; k++) { glXGetConfig(d, l + i, exact[k], &v); if (v != must[k]) break; }
        if (k < 3) continue;
        for (k = 0; k < 4; k++) { glXGetConfig(d, l + i, least[k], &v); if (v < need[k]) break; }
        if (k < 4) continue;
        score = purpose_clear(d, l + i);
        if (clear != GLX_DONT_CARE && (clear == GLX_TRANSPARENT_INDEX) != score) continue;
        if (best < 0 || score > top) { best = i; top = score; }
    }
    if (best >= 0) { ask.visualid = l[best].visualid; r = XGetVisualInfo(d, VisualIDMask | VisualScreenMask, &ask, &n); }
    XFree(l);
    return r;
}

/* ---- contexts ---- */
/* A context starts with the byte order of its machine; the pictures of IRIX programs come in SGI's (shim/irixlibc_gl.inc). */
static GLXContext fresh[8];
static GLXContext born(GLXContext c)
{
    unsigned i;
    for (i = 0; c && i < 8; i++) if (!fresh[i]) { fresh[i] = c; break; }
    return c;
}
static void first_use(GLXContext c)
{
    unsigned i;
    for (i = 0; c && i < 8; i++)
        if (fresh[i] == c) {
            fresh[i] = NULL;
            REAL(glPixelStorei)(GL_UNPACK_SWAP_BYTES, 1);
            REAL(glPixelStorei)(GL_PACK_SWAP_BYTES, 1);
        }
}

static struct ci *find(GLXContext c)
{
    struct ci *p;
    for (p = all; p && p->ctx != c; p = p->next) ;
    return p;
}

GLXContext glXCreateContext(Display *d, XVisualInfo *v, GLXContext share, Bool direct)
{
    static const int want[] = { GLX_DRAWABLE_TYPE, GLX_PBUFFER_BIT, GLX_RENDER_TYPE, GLX_RGBA_BIT, GLX_DOUBLEBUFFER, True, GLX_RED_SIZE, 8, GLX_GREEN_SIZE, 8,
                                GLX_BLUE_SIZE, 8, GLX_DEPTH_SIZE, 16, GLX_STENCIL_SIZE, 1, None };
    struct ci *p;
    GLXFBConfig *l;
    int n = 0;
    if (!is_ci(v)) return born(REAL(glXCreateContext)(d, v, share, direct));
    if (!(l = REAL(glXChooseFBConfig)(d, v->screen, want, &n)) || !n || !(p = calloc(1, sizeof *p))) return NULL;
    p->config = l[0];
    XFree(l);
    p->d = d;
    p->vis = *v;
    if (!(p->ctx = REAL(glXCreateNewContext)(d, p->config, GLX_RGBA_TYPE, share, direct))) { free(p); return NULL; }
    p->next = all;
    all = p;
    return born(p->ctx);
}

static void drop_buffer(struct ci *p, struct shown *w)
{
    if (w->buf) REAL(glXDestroyPbuffer)(p->d, w->buf);
    if (w->gc) XFreeGC(p->d, w->gc);
    w->buf = 0;
    w->gc = 0;
}

/* an off-screen buffer as large as the window; returns whether it is a new one */
static int fit(struct ci *p)
{
    struct shown *s = p->w;
    Window root;
    int x, y;
    unsigned w = 0, h = 0, b, depth;
    if (!XGetGeometry(p->d, s->win, &root, &x, &y, &w, &h, &b, &depth) || (s->buf && w == s->w && h == s->h)) return 0;
    drop_buffer(p, s);
    {
        int size[] = { GLX_PBUFFER_WIDTH, (int)w, GLX_PBUFFER_HEIGHT, (int)h, GLX_PRESERVED_CONTENTS, True, None };
        s->buf = REAL(glXCreatePbuffer)(p->d, p->config, size);
    }
    s->gc = XCreateGC(p->d, s->win, 0, NULL);
    s->w = w;
    s->h = h;
    return 1;
}

static struct shown *window_of(struct ci *p, Window win)
{
    struct shown *s;
    for (s = p->windows; s; s = s->next) if (s->win == win) return s;
    if ((s = calloc(1, sizeof *s))) { s->win = win; s->next = p->windows; p->windows = s; }
    return s;
}

/* A new buffer holds whatever was in the memory of the card.  A window starts empty; in the planes above, pixel 0 lets through what is
 * below, and IRIS GL counts on that (it lays a window for popups over a whole panel). */
static void empty(void)
{
    REAL(glPushAttrib)(GL_COLOR_BUFFER_BIT | GL_SCISSOR_BIT);
    REAL(glDisable)(GL_SCISSOR_TEST);
    REAL(glColorMask)(1, 1, 1, 1);
    REAL(glDrawBuffer)(GL_FRONT_AND_BACK);
    REAL(glClearColor)(0, 0, 0, 0);
    REAL(glClear)(GL_COLOR_BUFFER_BIT);
    REAL(glPopAttrib)();
}

/* Events that the host's OpenGL has read along with its own: the layer's select() asks for them here. */
extern int (*XESetCloseDisplay(Display *, int, int (*)(Display *, XExtCodes *)))(Display *, XExtCodes *);
static Display *drawn_on[4];
static int events_waiting(int fd)
{
    int i;
    for (i = 0; i < 4; i++)
        if (drawn_on[i] && ConnectionNumber(drawn_on[i]) == fd) return XEventsQueued(drawn_on[i], QueuedAfterReading) > 0;
    return 0;
}
static int display_closed(Display *d, XExtCodes *codes)
{
    int i;
    for (i = 0; i < 4; i++) if (drawn_on[i] == d) drawn_on[i] = NULL;
    return 0;
}
static void remember(Display *d)
{
    int (**ask)(int) = dlsym(RTLD_DEFAULT, "irix_fd_waiting"), i;
    XExtCodes *codes;
    if (!ask) return;
    for (i = 0; i < 4; i++) if (drawn_on[i] == d) return;
    for (i = 0; i < 4 && drawn_on[i]; i++) ;
    if (i == 4 || !(codes = XAddExtension(d))) return;
    XESetCloseDisplay(d, codes->extension, display_closed);
    drawn_on[i] = d;
    *ask = events_waiting;
}

Bool glXMakeCurrent(Display *d, GLXDrawable w, GLXContext c)
{
    struct ci *p = c ? find(c) : NULL;
    static struct ci *started;
    Bool ok;
    int new, twice;
    if (cur && cur->w->dirty && (cur != p || cur->w->win != w)) glFlush();
    if (d && c) remember(d);
    if (!p) {
        cur = NULL;
        if ((ok = REAL(glXMakeCurrent)(d, w, c))) first_use(c);
        return ok;
    }
    if (!(p->w = window_of(p, w))) return False;
    new = fit(p);
    ok = REAL(glXMakeContextCurrent)(d, p->w->buf, p->w->buf, c);
    cur = ok ? p : NULL;
    if (ok) first_use(c);
    if (ok && new) empty();
    if (ok && started != p) {
        started = p;
        REAL(glDisable)(GL_DITHER);
        REAL(glColor4f)(RED(current_index), GREEN(current_index), 0, 1);
        glXGetConfig(d, &p->vis, GLX_DOUBLEBUFFER, &twice);
        if (!twice && !p->begun) {              /* the buffer here has a hidden picture, a window of this kind has none */
            REAL(glDrawBuffer)(GL_FRONT);
            REAL(glReadBuffer)(GL_FRONT);
        }
        p->begun = 1;
    }
    return ok;
}

void glXDestroyContext(Display *d, GLXContext c)
{
    struct ci **q, *p;
    for (q = &all; (p = *q); q = &p->next)
        if (p->ctx == c) {
            if (cur == p) cur = NULL;
            *q = p->next;
            while (p->windows) { struct shown *w = p->windows; p->windows = w->next; drop_buffer(p, w); free(w); }
            free(p);
            break;
        }
    REAL(glXDestroyContext)(d, c);
}

GLXDrawable glXGetCurrentDrawable(void) { return cur ? cur->w->win : REAL(glXGetCurrentDrawable)(); }

/* ---- to the window ---- */
static void show(void)
{
    struct ci *c = cur;
    struct shown *p = c->w;
    GLint read, pack, align, row, sr, sp;
    unsigned char *a, *b, *t;
    unsigned y, line = (p->w * (deep() ? 2 : 1) + 3) & ~3u;
    XImage *i;
    if (!p->buf || !p->w || !p->h || !(a = malloc(line * p->h + line))) return;
    t = a + line * p->h;
    REAL(glGetIntegerv)(GL_READ_BUFFER, &read);
    REAL(glGetIntegerv)(GL_PACK_ALIGNMENT, &align);
    REAL(glGetIntegerv)(GL_PACK_ROW_LENGTH, &row);
    REAL(glGetIntegerv)(GL_PACK_SKIP_ROWS, &sr);
    REAL(glGetIntegerv)(GL_PACK_SKIP_PIXELS, &sp);
    (void)pack;
    REAL(glReadBuffer)(GL_FRONT);
    REAL(glPixelStorei)(GL_PACK_ALIGNMENT, 4);
    REAL(glPixelStorei)(GL_PACK_ROW_LENGTH, 0);
    REAL(glPixelStorei)(GL_PACK_SKIP_ROWS, 0);
    REAL(glPixelStorei)(GL_PACK_SKIP_PIXELS, 0);
    REAL(glReadPixels)(0, 0, p->w, p->h, deep() ? GL_RG : GL_RED, GL_UNSIGNED_BYTE, a);          /* red and green: together a number of 16 bits */
    REAL(glPixelStorei)(GL_PACK_ALIGNMENT, align);
    REAL(glPixelStorei)(GL_PACK_ROW_LENGTH, row);
    REAL(glPixelStorei)(GL_PACK_SKIP_ROWS, sr);
    REAL(glPixelStorei)(GL_PACK_SKIP_PIXELS, sp);
    REAL(glReadBuffer)(read);
    for (y = 0; y < p->h / 2; y++) {                             /* X counts its lines from the top */
        b = a + (p->h - 1 - y) * line;
        memcpy(t, a + y * line, line);
        memcpy(a + y * line, b, line);
        memcpy(b, t, line);
    }
    if ((i = XCreateImage(c->d, c->vis.visual, c->vis.depth, ZPixmap, 0, (char *)a, p->w, p->h, 32, line))) {
        XPutImage(c->d, p->win, p->gc, i, 0, 0, 0, 0, p->w, p->h);
        XFlush(c->d);
        i->data = NULL;
        XDestroyImage(i);
    }
    free(a);
    p->dirty = 0;
}

/*
 * Configurations (GLXFBConfig).  Mesa gives the same one for every visual; SGI's image library (libil) goes through all visuals this way,
 * and took an 8 bit one for RGB.  And it uses on one connection to the server what it learned on another: Mesa's belong to their
 * connection, so the numbers of those handed out are kept, and the one with the same number is taken.
 */
static struct { GLXFBConfig c; int id; } handed[512];
static GLXFBConfig cfg_keep(Display *d, GLXFBConfig c)
{
    static unsigned next;
    int id;
    unsigned k;
    if (!c || REAL(glXGetFBConfigAttrib)(d, c, GLX_FBCONFIG_ID, &id)) return c;
    for (k = 0; k < 512 && handed[k].c; k++) if (handed[k].c == c) { handed[k].id = id; return c; }
    k = next++ % 512;
    handed[k].c = c;
    handed[k].id = id;
    return c;
}
static GLXFBConfig cfg_here(Display *d, GLXFBConfig c)              /* c, or its counterpart on this connection */
{
    GLXFBConfig *all, r = NULL;
    int n = 0, i, id, want = -1;
    unsigned k;
    if (!c || !(all = REAL(glXGetFBConfigs)(d, DefaultScreen(d), &n))) return c;
    for (i = 0; i < n; i++) if (all[i] == c) r = c;
    for (k = 0; k < 512 && !r; k++) if (handed[k].c == c) want = handed[k].id;
    for (i = 0; i < n && !r; i++) if (want >= 0 && !REAL(glXGetFBConfigAttrib)(d, all[i], GLX_FBCONFIG_ID, &id) && id == want) r = all[i];
    XFree(all);
    return r ? r : c;
}
GLXFBConfig glXGetFBConfigFromVisualSGIX(Display *d, XVisualInfo *v)
{
    GLXFBConfig *all, c = NULL;
    int n = 0, i, id;
    if (!v || !(all = REAL(glXGetFBConfigs)(d, v->screen, &n))) return NULL;
    for (i = 0; i < n && !c; i++)
        if (!REAL(glXGetFBConfigAttrib)(d, all[i], GLX_VISUAL_ID, &id) && id == (int)v->visualid) c = all[i];
    XFree(all);
    return cfg_keep(d, c);
}
GLXFBConfig *glXChooseFBConfigSGIX(Display *d, int screen, int *attribs, int *n)
{
    GLXFBConfig *l = REAL(glXChooseFBConfigSGIX)(d, screen, attribs, n);
    int i;
    for (i = 0; l && i < *n; i++) cfg_keep(d, l[i]);
    return l;
}
int glXGetFBConfigAttribSGIX(Display *d, GLXFBConfig c, int a, int *v) { return REAL(glXGetFBConfigAttribSGIX)(d, cfg_here(d, c), a, v); }
XVisualInfo *glXGetVisualFromFBConfigSGIX(Display *d, GLXFBConfig c) { return REAL(glXGetVisualFromFBConfigSGIX)(d, cfg_here(d, c)); }
GLXContext glXCreateContextWithConfigSGIX(Display *d, GLXFBConfig c, int type, GLXContext share, Bool direct) { return REAL(glXCreateContextWithConfigSGIX)(d, cfg_here(d, c), type, share, direct); }
GLXPbuffer glXCreateGLXPbufferSGIX(Display *d, GLXFBConfig c, unsigned w, unsigned h, int *a)
{
    int l[40], n = 0;                           /* not Mesa's own: as soon as there are attributes, it writes them over the size it sends */
    l[n++] = GLX_PBUFFER_WIDTH; l[n++] = w;
    l[n++] = GLX_PBUFFER_HEIGHT; l[n++] = h;
    for (; a && *a && n < 38; a += 2) { l[n++] = a[0]; l[n++] = a[1]; }
    l[n] = None;
    return REAL(glXCreatePbuffer)(d, cfg_here(d, c), l);
}

void glXSwapBuffers(Display *d, GLXDrawable w)
{
    if (!cur || w != cur->w->win) { REAL(glXSwapBuffers)(d, w); return; }
    REAL(glXSwapBuffers)(d, cur->w->buf);
    show();
}
/*
 * Programs that draw straight into the visible buffer and never wait: on SGI's machines the graphics hardware set their speed,
 * today they would run a thousand pictures a second.  Each of their pictures ends with glFlush, which waits here for its turn.
 * IRIX_GL_RATE=pictures per second for any other program, 0 for no limit.
 */
static void pace(void)
{
    static const struct { const char *program; int rate; } known[] = { { "noof", 60 } };
    static long period = -1;
    static struct timespec next;
    struct timespec now;
    unsigned k;
    const char *e;
    if (!period) return;
    if (period < 0) {
        int rate = 0;
        for (k = 0; k < sizeof known / sizeof *known; k++) if (!strcmp(program_invocation_short_name, known[k].program)) rate = known[k].rate;
        if ((e = getenv("IRIX_GL_RATE"))) rate = atoi(e);
        if (!(period = rate > 0 ? 1000000000L / rate : 0)) return;
    }
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (now.tv_sec < next.tv_sec || (now.tv_sec == next.tv_sec && now.tv_nsec < next.tv_nsec))
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL) == EINTR) ;
    else next = now;                                             /* late: no hurry to catch up */
    next.tv_nsec += period;
    if (next.tv_nsec >= 1000000000L) next.tv_nsec -= 1000000000L, next.tv_sec++;
}

void glFlush(void) { REAL(glFlush)(); if (cur && cur->w->dirty) show(); pace(); }
void glFinish(void) { REAL(glFinish)(); if (cur && cur->w->dirty) show(); }

void glViewport(GLint x, GLint y, GLsizei w, GLsizei h)         /* a program calls it after its window changed size */
{
    if (cur && fit(cur)) {
        REAL(glXMakeContextCurrent)(cur->d, cur->w->buf, cur->w->buf, cur->ctx);
        empty();
    }
    REAL(glViewport)(x, y, w, h);
}

/*
 * swaptmesh: IRIS GL can turn a strip around in the middle, so that the next triangle keeps the older of the last two points.  OpenGL
 * cannot; sending the older point once more does the same (one triangle without area, and the front stays the front).  So the last two
 * points of a strip are kept here, as they were handed on, with what belongs to them.  The counters say which of it changed since.
 */
enum { COLOUR, NORMAL, TEXTURE, KINDS };
struct corner { float at[4], a[KINDS][4]; unsigned n[KINDS]; };
static struct corner now, last[2];                                      /* last[1]: the newest */
static int strip, corners;
static void set(int kind, float x, float y, float z, float w)
{
    float *a = now.a[kind];
    a[0] = x; a[1] = y; a[2] = z; a[3] = w;
    now.n[kind]++;
}
static void hand(int kind, const float *a)
{
    if (kind == COLOUR) REAL(glColor4fv)(a);
    else if (kind == NORMAL) REAL(glNormal3fv)(a);
    else REAL(glTexCoord4fv)(a);
}
static void corner(float x, float y, float z, float w)
{
    if (strip) {
        last[0] = last[1]; last[1] = now;
        last[1].at[0] = x; last[1].at[1] = y; last[1].at[2] = z; last[1].at[3] = w;
        corners++;
    }
    REAL(glVertex4f)(x, y, z, w);
}
static void turn(void)
{
    struct corner c = last[0];
    int k;
    if (!strip || corners < 2) return;
    for (k = 0; k < KINDS; k++) if (c.n[k] != now.n[k]) hand(k, c.a[k]);
    REAL(glVertex4fv)(c.at);
    for (k = 0; k < KINDS; k++) if (c.n[k] != now.n[k]) hand(k, now.a[k]);
    last[0] = last[1]; last[1] = c;
}
void glColor3fv(const GLfloat *c) { set(COLOUR, c[0], c[1], c[2], 1); REAL(glColor3fv)(c); }
void glColor4fv(const GLfloat *c) { set(COLOUR, c[0], c[1], c[2], c[3]); REAL(glColor4fv)(c); }
void glTexCoord2f(GLfloat s, GLfloat t) { set(TEXTURE, s, t, 0, 1); REAL(glTexCoord2f)(s, t); }
void glTexCoord3f(GLfloat s, GLfloat t, GLfloat r) { set(TEXTURE, s, t, r, 1); REAL(glTexCoord3f)(s, t, r); }
void glTexCoord4f(GLfloat s, GLfloat t, GLfloat r, GLfloat q) { set(TEXTURE, s, t, r, q); REAL(glTexCoord4f)(s, t, r, q); }
void glTexCoord2fv(const GLfloat *v) { glTexCoord2f(v[0], v[1]); }
void glTexCoord3fv(const GLfloat *v) { glTexCoord3f(v[0], v[1], v[2]); }
void glTexCoord4fv(const GLfloat *v) { glTexCoord4f(v[0], v[1], v[2], v[3]); }
void glTexCoord2iv(const GLint *v) { glTexCoord2f(v[0], v[1]); }
void glTexCoord3iv(const GLint *v) { glTexCoord3f(v[0], v[1], v[2]); }
void glTexCoord4iv(const GLint *v) { glTexCoord4f(v[0], v[1], v[2], v[3]); }
void glTexCoord2sv(const GLshort *v) { glTexCoord2f(v[0], v[1]); }
void glTexCoord3sv(const GLshort *v) { glTexCoord3f(v[0], v[1], v[2]); }
void glTexCoord4sv(const GLshort *v) { glTexCoord4f(v[0], v[1], v[2], v[3]); }

/* ---- colour numbers ---- */
static void indexed(float i)
{
    current_index = i;
    if (cur) { set(COLOUR, RED(i), GREEN(i), 0, 1); REAL(glColor4f)(RED(i), GREEN(i), 0, 1); }
    else REAL(glIndexf)(i);
}
void glIndexf(GLfloat i) { indexed(i); }
void glIndexd(GLdouble i) { indexed(i); }
void glIndexi(GLint i) { indexed(WHOLE(i)); }
void glIndexs(GLshort i) { indexed(WHOLE(i)); }
void glIndexfv(const GLfloat *i) { indexed(*i); }
void glIndexdv(const GLdouble *i) { indexed(*i); }
void glIndexiv(const GLint *i) { indexed(WHOLE(*i)); }
void glIndexsv(const GLshort *i) { indexed(WHOLE(*i)); }
void glClearIndex(GLfloat i) { if (cur) REAL(glClearColor)(RED(i), GREEN(i), 0, 1); else REAL(glClearIndex)(i); }
void glIndexMask(GLuint m) { if (cur) REAL(glColorMask)((m & 255) != 0, deep() && m & 0xf00, 0, 0); else REAL(glIndexMask)(m); }

/*
 * Moving between the points of a strip.  IRIS GL took pushmatrix, translate, rotate and the like between bgntmesh and endtmesh (the
 * ribbons of ElectroPaint are made that way); OpenGL refuses them there, and all points would fall on one place.  So from the first
 * such call to glEnd the movement is kept here, and the points and normals are moved before they are handed on.
 */
static struct { int on, used, depth, under; float m[33][16]; } in;       /* m: the movement since glBegin, and what was pushed */
static GLenum matrix_mode = GL_MODELVIEW;
static int moving(void)                                                 /* is this call one for here? */
{
    static const float one[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    if (!in.on || matrix_mode != GL_MODELVIEW) return 0;
    if (!in.used) { in.used = 1; in.depth = in.under = 0; memcpy(in.m[0], one, sizeof one); }
    return 1;
}
static void by(const float *b)
{
    float r[16], *a = in.m[in.depth];
    int i, k;
    for (i = 0; i < 4; i++) for (k = 0; k < 4; k++) r[4 * i + k] = a[k] * b[4 * i] + a[4 + k] * b[4 * i + 1] + a[8 + k] * b[4 * i + 2] + a[12 + k] * b[4 * i + 3];
    memcpy(a, r, sizeof r);
}
static void point(float x, float y, float z, float w)
{
    const float *m = in.m[in.depth];
    if (!in.used) { corner(x, y, z, w); return; }
    corner(m[0] * x + m[4] * y + m[8] * z + m[12] * w, m[1] * x + m[5] * y + m[9] * z + m[13] * w,
           m[2] * x + m[6] * y + m[10] * z + m[14] * w, m[3] * x + m[7] * y + m[11] * z + m[15] * w);
}
void glPushMatrix(void)
{
    if (!moving()) { REAL(glPushMatrix)(); return; }
    if (in.depth < 32) { memcpy(in.m[in.depth + 1], in.m[in.depth], sizeof in.m[0]); in.depth++; }
}
void glPopMatrix(void)
{
    if (!moving()) { REAL(glPopMatrix)(); return; }
    if (in.depth) in.depth--;
    else { in.used = 0; moving(); in.under++; }                          /* belongs to a push before glBegin: done after glEnd */
}
void glMultMatrixf(const GLfloat *m) { if (moving()) by(m); else REAL(glMultMatrixf)(m); }
void glTranslatef(GLfloat x, GLfloat y, GLfloat z)
{
    if (moving()) by((float[16]){ 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1 });
    else REAL(glTranslatef)(x, y, z);
}
void glScalef(GLfloat x, GLfloat y, GLfloat z)
{
    if (moving()) by((float[16]){ x, 0, 0, 0, 0, y, 0, 0, 0, 0, z, 0, 0, 0, 0, 1 });
    else REAL(glScalef)(x, y, z);
}
void glRotatef(GLfloat a, GLfloat x, GLfloat y, GLfloat z)
{
    float l = sqrtf(x * x + y * y + z * z), c, s, d;
    if (!moving()) { REAL(glRotatef)(a, x, y, z); return; }
    if (!l) return;
    x /= l; y /= l; z /= l; c = cosf(a * (float)M_PI / 180); s = sinf(a * (float)M_PI / 180); d = 1 - c;
    by((float[16]){ x * x * d + c, y * x * d + z * s, x * z * d - y * s, 0, x * y * d - z * s, y * y * d + c, y * z * d + x * s, 0,
                    x * z * d + y * s, y * z * d - x * s, z * z * d + c, 0, 0, 0, 0, 1 });
}
void glMatrixMode(GLenum m) { if (!in.on) matrix_mode = m; REAL(glMatrixMode)(m); }
void glNormal3fv(const GLfloat *n)
{
    const float *m = in.m[in.depth];
    float r[3];
    if (!in.used) { set(NORMAL, n[0], n[1], n[2], 0); REAL(glNormal3fv)(n); return; }
    r[0] = (m[5] * m[10] - m[6] * m[9]) * n[0] + (m[6] * m[8] - m[4] * m[10]) * n[1] + (m[4] * m[9] - m[5] * m[8]) * n[2];       /* with the cofactors: right for scaled ones too */
    r[1] = (m[2] * m[9] - m[1] * m[10]) * n[0] + (m[0] * m[10] - m[2] * m[8]) * n[1] + (m[1] * m[8] - m[0] * m[9]) * n[2];
    r[2] = (m[1] * m[6] - m[2] * m[5]) * n[0] + (m[2] * m[4] - m[0] * m[6]) * n[1] + (m[0] * m[5] - m[1] * m[4]) * n[2];
    set(NORMAL, r[0], r[1], r[2], 0);
    REAL(glNormal3fv)(r);
}
#define POINT2(s, T) void glVertex2##s(T x, T y) { if (in.used || strip) point(x, y, 0, 1); else REAL(glVertex2##s)(x, y); } \
    void glVertex2##s##v(const T *v) { if (in.used || strip) point(v[0], v[1], 0, 1); else REAL(glVertex2##s##v)(v); }
#define POINT3(s, T) void glVertex3##s(T x, T y, T z) { if (in.used || strip) point(x, y, z, 1); else REAL(glVertex3##s)(x, y, z); } \
    void glVertex3##s##v(const T *v) { if (in.used || strip) point(v[0], v[1], v[2], 1); else REAL(glVertex3##s##v)(v); }
#define POINT4(s, T) void glVertex4##s(T x, T y, T z, T w) { if (in.used || strip) point(x, y, z, w); else REAL(glVertex4##s)(x, y, z, w); } \
    void glVertex4##s##v(const T *v) { if (in.used || strip) point(v[0], v[1], v[2], v[3]); else REAL(glVertex4##s##v)(v); }
POINT2(f, GLfloat) POINT2(i, GLint) POINT2(s, GLshort) POINT2(d, GLdouble)
POINT3(f, GLfloat) POINT3(i, GLint) POINT3(s, GLshort) POINT3(d, GLdouble)
POINT4(f, GLfloat) POINT4(i, GLint) POINT4(s, GLshort) POINT4(d, GLdouble)
void glBegin(GLenum m) { if (cur) cur->w->dirty = 1; in.on = 1; in.used = 0; strip = m == GL_TRIANGLE_STRIP; corners = 0; REAL(glBegin)(m); }
void glEnd(void)
{
    REAL(glEnd)();
    in.on = strip = 0;
    if (!in.used) return;
    in.used = 0;                                                        /* what is left of the movement holds for what follows */
    while (in.under) { REAL(glPopMatrix)(); in.under--; }
    REAL(glMultMatrixf)(in.m[0]);
}
void glClear(GLbitfield m) { if (cur) cur->w->dirty = 1; REAL(glClear)(m); }
void glRectf(GLfloat a, GLfloat b, GLfloat c, GLfloat d) { if (cur) cur->w->dirty = 1; REAL(glRectf)(a, b, c, d); }
void glRecti(GLint a, GLint b, GLint c, GLint d) { if (cur) cur->w->dirty = 1; REAL(glRecti)(a, b, c, d); }
void glRects(GLshort a, GLshort b, GLshort c, GLshort d) { if (cur) cur->w->dirty = 1; REAL(glRects)(a, b, c, d); }
void glCallList(GLuint l) { if (cur) cur->w->dirty = 1; REAL(glCallList)(l); }
void glCallLists(GLsizei n, GLenum t, const GLvoid *l) { if (cur) cur->w->dirty = 1; REAL(glCallLists)(n, t, l); }
void glCopyPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum t) { if (cur) cur->w->dirty = 1; REAL(glCopyPixels)(x, y, w, h, t); }
void glBitmap(GLsizei w, GLsizei h, GLfloat x, GLfloat y, GLfloat mx, GLfloat my, const GLubyte *b)
{
    if (cur) cur->w->dirty = 1;
    REAL(glBitmap)(w, h, x, y, mx, my, b);
}
void glDrawPixels(GLsizei w, GLsizei h, GLenum f, GLenum t, const GLvoid *p)
{
    if (cur) {
        cur->w->dirty = 1;
        if (f == GL_COLOR_INDEX) {
            if (t == GL_UNSIGNED_BYTE) f = GL_RED;              /* a byte is the red value as it is */
            else {                                              /* wider numbers: 255 of them are full red */
                float s = t == GL_UNSIGNED_SHORT ? 65535.f / 255 : t == GL_SHORT ? 32767.f / 255 : t == GL_UNSIGNED_INT ? 4294967295.f / 255 :
                          t == GL_INT ? 2147483647.f / 255 : t == GL_FLOAT ? 1.f / 255 : 1;
                REAL(glPixelTransferf)(GL_RED_SCALE, s);
                REAL(glDrawPixels)(w, h, GL_RED, t, p);
                REAL(glPixelTransferf)(GL_RED_SCALE, 1);
                return;
            }
        }
    }
    REAL(glDrawPixels)(w, h, f, t, p);
}
void glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum t, GLvoid *p)
{
    if (cur && f == GL_COLOR_INDEX) {
        float s = t == GL_UNSIGNED_BYTE ? 1 : t == GL_UNSIGNED_SHORT ? 255 / 65535.f : t == GL_SHORT ? 255 / 32767.f : t == GL_UNSIGNED_INT ? 255 / 4294967295.f :
                  t == GL_INT ? 255 / 2147483647.f : t == GL_FLOAT ? 255 : 1;
        REAL(glPixelTransferf)(GL_RED_SCALE, s);
        REAL(glReadPixels)(x, y, w, h, GL_RED, t, p);
        REAL(glPixelTransferf)(GL_RED_SCALE, 1);
        return;
    }
    REAL(glReadPixels)(x, y, w, h, f, t, p);
}
static GLenum cap(GLenum c) { return cur && c == GL_INDEX_LOGIC_OP ? GL_COLOR_LOGIC_OP : c; }
void glEnable(GLenum c) { REAL(glEnable)(cap(c)); }
void glDisable(GLenum c) { REAL(glDisable)(cap(c)); }
GLboolean glIsEnabled(GLenum c) { return REAL(glIsEnabled)(cap(c)); }

/* what a colour index context says about itself */
static int asked(GLenum n, float *v)
{
    if (!cur) return 0;
    switch (n) {
    case GL_RGBA_MODE: case GL_RED_BITS: case GL_GREEN_BITS: case GL_BLUE_BITS: case GL_ALPHA_BITS: *v = 0; return 1;
    case GL_INDEX_MODE: *v = 1; return 1;
    case GL_INDEX_BITS: *v = cur->vis.depth; return 1;
    case GL_CURRENT_INDEX: *v = current_index; return 1;
    }
    return 0;
}
void glGetIntegerv(GLenum n, GLint *o) { float v; if (asked(n, &v)) *o = (GLint)v; else REAL(glGetIntegerv)(n, o); }
void glGetFloatv(GLenum n, GLfloat *o) { float v; if (asked(n, &v)) *o = v; else REAL(glGetFloatv)(n, o); }
void glGetBooleanv(GLenum n, GLboolean *o) { float v; if (asked(n, &v)) *o = v != 0; else REAL(glGetBooleanv)(n, o); }

/* GL_SGIX_igloo_interface: what SGI's OpenGL did only for IRIS GL (IGLOO).  Known: 0x819e full screen, 0x81a0 swaptmesh, 0x81a1 colour or
 * normal, 0x81a2 IRIS GL's rules for pixels, 0x81a3 lmcolor, 0x81a4 tmesh mode.  Only swaptmesh does something here; Mesa only has the name. */
void glIglooInterfaceSGIX(GLenum what, const GLvoid *value)
{
    static int say = -1;
    if (what == 0x81a0) turn();
    if (say < 0) say = getenv("IGLOO_DEBUG") != NULL;
    if (say) fprintf(stderr, "igloo interface: 0x%x = %d\n", what, value ? *(const int *)value : -1);
}
