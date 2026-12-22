/* ---- pictures for and from OpenGL ----
 * Pictures are bytes in memory, in the order SGI's programs wrote them: letters of a font are 16-bit numbers, colours 32-bit ones,
 * with the high byte first.  Here such numbers may be in memory the host's way round, so OpenGL gets a copy in SGI's order
 * (lm_wire, as for write()), and is told to swap the numbers of more than one byte that it reads itself. */
#include <GL/gl.h>
#include <GL/glext.h>
#define GL_FN(name) ({ static __typeof__(&name) f_; if (!f_) f_ = (__typeof__(&name))dlsym(RTLD_DEFAULT, #name); f_; })
static struct pix { int swap, lsb, row, srow, spix, align; } unpack = { .align = 4 }, pack = { .align = 4 };

void irix_glPixelStorei(GLenum n, GLint v)
{
    struct pix *p = n >= GL_PACK_SWAP_BYTES ? &pack : &unpack;
    switch (n >= GL_PACK_SWAP_BYTES ? n - GL_PACK_SWAP_BYTES : n - GL_UNPACK_SWAP_BYTES) {
    case 0: p->swap = v != 0; v = !v; break;                     /* SGI's order is the other one here */
    case 1: p->lsb = v; break;
    case 2: p->row = v; break;
    case 3: p->srow = v; break;
    case 4: p->spix = v; break;
    case 5: p->align = v; break;
    }
    GL_FN(glPixelStorei)(n, v);
}

static size_t picture(const struct pix *p, long w, long h, long depth, GLenum f, GLenum t)
{
    size_t parts = f == GL_RGB || f == GL_BGR ? 3 : f == GL_RGBA || f == GL_BGRA || f == GL_ABGR_EXT ? 4 : f == GL_LUMINANCE_ALPHA ? 2 : 1, size, row;
    size_t across = p->row > 0 ? p->row : w;
    switch (t) {
    case GL_BITMAP: row = (across + 7) / 8; goto rows;
    case GL_BYTE: case GL_UNSIGNED_BYTE: size = 1; break;
    case GL_SHORT: case GL_UNSIGNED_SHORT: size = 2; break;
    case GL_UNSIGNED_BYTE_3_3_2: parts = size = 1; break;
    case GL_UNSIGNED_SHORT_4_4_4_4: case GL_UNSIGNED_SHORT_5_5_5_1: parts = 1; size = 2; break;
    case GL_UNSIGNED_INT_8_8_8_8: case GL_UNSIGNED_INT_10_10_10_2: parts = 1; size = 4; break;
    default: size = 4;
    }
    row = across * parts * size;
rows:
    if (p->align > 1) row = (row + p->align - 1) / p->align * p->align;
    return w > 0 && h > 0 && depth > 0 ? row * (h * depth + p->srow) : 0;
}

/* a new context has both swap flags on already: glXMakeCurrent in gl/index.c */
#define WITH_PICTURE(p, n, call) do { void *c_ = NULL; const void *w_ = (p); size_t n_ = (n); if (w_ && n_) w_ = lm_wire(w_, n_, &c_); call; free(c_); } while (0)

void irix_glBitmap(GLsizei w, GLsizei h, GLfloat x, GLfloat y, GLfloat mx, GLfloat my, const GLubyte *b)
{ WITH_PICTURE(b, picture(&unpack, w, h, 1, GL_COLOR_INDEX, GL_BITMAP), GL_FN(glBitmap)(w, h, x, y, mx, my, w_)); }
void irix_glDrawPixels(GLsizei w, GLsizei h, GLenum f, GLenum t, const GLvoid *p)
{ WITH_PICTURE(p, picture(&unpack, w, h, 1, f, t), GL_FN(glDrawPixels)(w, h, f, t, w_)); }
void irix_glPolygonStipple(const GLubyte *m) { WITH_PICTURE(m, picture(&unpack, 32, 32, 1, GL_COLOR_INDEX, GL_BITMAP), GL_FN(glPolygonStipple)(w_)); }
void irix_glTexImage1D(GLenum a, GLint l, GLint c, GLsizei w, GLint b, GLenum f, GLenum t, const GLvoid *p)
{ WITH_PICTURE(p, picture(&unpack, w, 1, 1, f, t), GL_FN(glTexImage1D)(a, l, c, w, b, f, t, w_)); }
void irix_glTexImage2D(GLenum a, GLint l, GLint c, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum t, const GLvoid *p)
{ WITH_PICTURE(p, picture(&unpack, w, h, 1, f, t), GL_FN(glTexImage2D)(a, l, c, w, h, b, f, t, w_)); }
void irix_glTexSubImage2DEXT(GLenum a, GLint l, GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum t, const GLvoid *p)
{ WITH_PICTURE(p, picture(&unpack, w, h, 1, f, t), GL_FN(glTexSubImage2D)(a, l, x, y, w, h, f, t, w_)); }
void irix_glTexImage3DEXT(GLenum a, GLint l, GLenum c, GLsizei w, GLsizei h, GLsizei d, GLint b, GLenum f, GLenum t, const GLvoid *p)
{ WITH_PICTURE(p, picture(&unpack, w, h, d, f, t), GL_FN(glTexImage3D)(a, l, c, w, h, d, b, f, t, w_)); }
void irix_glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum t, GLvoid *p)
{
    GL_FN(glReadPixels)(x, y, w, h, f, t, p);
    lm_raw(p, (long)picture(&pack, w, h, 1, f, t));
}

/* ---- vectors ----
 * A corner or a matrix may lie in memory as the program's file has it, in SGI's byte order.  The lifter converts what it passes to a
 * function it knows, but IRIS GL reaches these through tables of addresses, so they look after it themselves. */
static const void *vec(const void *p, void *copy, int n, int size)
{
    uintptr_t a = (uintptr_t)p, k;
    lift_tag t;
    int i;
    if (!p || (a & (size - 1))) return p;
    for (k = a & ~(uintptr_t)7; k < a + n * size; k += 8) if (SH(k)) break;
    if (k >= a + n * size) return p;                             /* the host's order already */
    for (i = 0; i < n; i++, a += size)
        if (size == 8) ((uint64_t *)copy)[i] = LD8(a, &t);
        else if (size == 4) ((uint32_t *)copy)[i] = LD4(a, &t);
        else ((uint16_t *)copy)[i] = LD2(a, &t);
    return copy;
}
#define V(name, type, n) void irix_##name(const type *p) { type c[n]; GL_FN(name)(vec(p, c, n, sizeof(type))); }
#define V1(name, type, n) void irix_##name(GLenum a, const type *p) { type c[n]; GL_FN(name)(a, vec(p, c, n, sizeof(type))); }
#define V2(name, type, n) void irix_##name(GLenum a, GLenum b, const type *p) { type c[n]; GL_FN(name)(a, b, vec(p, c, n, sizeof(type))); }
#define ALL(name, n) V(name##fv, GLfloat, n) V(name##dv, GLdouble, n) V(name##iv, GLint, n) V(name##sv, GLshort, n)
ALL(glVertex2, 2) ALL(glVertex3, 3) ALL(glVertex4, 4) ALL(glRasterPos2, 2) ALL(glRasterPos3, 3) ALL(glRasterPos4, 4)
ALL(glTexCoord1, 1) ALL(glTexCoord2, 2) ALL(glTexCoord3, 3) ALL(glTexCoord4, 4) ALL(glColor3, 3) ALL(glColor4, 4) ALL(glNormal3, 3) ALL(glIndex, 1)
V(glColor3usv, GLushort, 3) V(glColor4usv, GLushort, 4) V(glColor3uiv, GLuint, 3) V(glColor4uiv, GLuint, 4) V(glEvalCoord1fv, GLfloat, 1) V(glEvalCoord2fv, GLfloat, 2)
V(glLoadMatrixf, GLfloat, 16) V(glLoadMatrixd, GLdouble, 16) V(glMultMatrixf, GLfloat, 16) V(glMultMatrixd, GLdouble, 16)
V1(glFogfv, GLfloat, 4) V1(glFogiv, GLint, 4) V1(glLightModelfv, GLfloat, 4) V1(glLightModeliv, GLint, 4) V1(glClipPlane, GLdouble, 4)
V2(glLightfv, GLfloat, 4) V2(glLightiv, GLint, 4) V2(glMaterialfv, GLfloat, 4) V2(glMaterialiv, GLint, 4) V2(glTexEnvfv, GLfloat, 4) V2(glTexEnviv, GLint, 4)
V2(glTexGenfv, GLfloat, 4) V2(glTexGeniv, GLint, 4) V2(glTexGendv, GLdouble, 4) V2(glTexParameterfv, GLfloat, 4) V2(glTexParameteriv, GLint, 4)

/* ---- into the background ----
 * winopen() of IRIS GL forks, and the parent ends: the program goes on in the background and the shell is free.  By then the
 * host's OpenGL has threads of its own (r600: the one that sends commands to the card), and a forked child has none of them and
 * waits for ever.  So the child starts the program again, with the resource that switches this step off (haven sets it, too).  It
 * comes before the first window: what a program does until then, it does twice. */
int lift_gl_fork(void)
{
    static char args[65536], res[8192];
    char *argv[4096], *old = getenv("GLRES"), *a;
    int n = 0, fd, r;
    pid_t p = fork();
    if (p) { if (p < 0) SETERR(); return (int)p; }
    signal(SIGINT, SIG_IGN);                                    /* as IRIS GL does in the child */
    signal(SIGQUIT, SIG_IGN);
    snprintf(res, sizeof res, "*autoFork: false\n%s", old ? old : "");
    setenv("GLRES", res, 1);
    if ((fd = open("/proc/self/cmdline", O_RDONLY)) < 0 || (r = (int)read(fd, args, sizeof args - 1)) <= 0) _exit(127);
    close(fd);
    for (a = args; a < args + r && n < 4095; a += strlen(a) + 1) argv[n++] = a;
    argv[n] = NULL;
    if ((n = (int)readlink("/proc/self/exe", res, sizeof res - 1)) > 0) { res[n] = 0; execv(res, argv); }      /* by its name, for ps */
    execv("/proc/self/exe", argv);
    _exit(127);
}
