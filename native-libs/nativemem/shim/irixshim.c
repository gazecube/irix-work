/* Native i386 implementations of the IRIX-only entry points that translated SGI
   Motif imports. Calls whose behaviour depends on IRIX libc internals abort
   loudly: they belong to the libc shim and must not be hidden. */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <dlfcn.h>
#include <X11/Xresource.h>
#include <X11/Xlib.h>
#include <X11/keysym.h>

extern const char *nm_fq_decode(const char *s);          /* libXt (nm_fq.c) */

/* IRIX libX11 accepts FAST_QUARKS names in the Xrm string conversions; interpose
   them so translated SGI code (and anything else in the process) can pass them. */
XrmQuark XrmStringToQuark(const char *s)
{
    static XrmQuark (*next)(const char *);
    if (!next) next = (XrmQuark (*)(const char *))dlsym(RTLD_NEXT, "XrmStringToQuark");
    return next(nm_fq_decode(s));
}
XrmQuark XrmPermStringToQuark(const char *s)
{
    static XrmQuark (*next)(const char *);
    if (!next) next = (XrmQuark (*)(const char *))dlsym(RTLD_NEXT, "XrmPermStringToQuark");
    return next(nm_fq_decode(s));
}

const char *_XQstring(const char *s) { return nm_fq_decode(s); }

int _XQstrcmp(const char *a, const char *b)
{
    if ((int32_t)(uintptr_t)a < 0 && a == b) return 0;
    return strcmp(nm_fq_decode(a), nm_fq_decode(b));
}

#include "sgi_fast_atoms.inc"
Atom _XSGIFastInternAtom(Display *dpy, int fast_name, Bool only_if_exists)
{
    unsigned n = (unsigned)fast_name;
    if (n < 69u || n > 200u || n - 69u >= sizeof sgi_fast_atom_names / sizeof *sgi_fast_atom_names)
        return 0;
    return XInternAtom(dpy, sgi_fast_atom_names[n - 69u], only_if_exists);
}

/* SGI schemes are not implemented: no name is a scheme symbol. */
char *_XtSGILookupSchemeSymbol(const char *name) { (void)name; return 0; }

unsigned int SgiGetNumLockModifiers(Display *dpy)
{
    unsigned int mask = 0;
    KeyCode nl = XKeysymToKeycode(dpy, XK_Num_Lock);
    XModifierKeymap *map = XGetModifierMapping(dpy);
    if (map && nl) {
        int mod, k;
        for (mod = 3; mod < 8; mod++)           /* Mod1..Mod5 */
            for (k = 0; k < map->max_keypermod; k++)
                if (map->modifiermap[mod * map->max_keypermod + k] == nl)
                    mask |= 1u << mod;
    }
    if (map) XFreeModifiermap(map);
    return mask;
}

/* IRIX N32 struct dirent: ino_t 8, off_t 8, unsigned short reclen, char d_name[]. */
struct irix_dirent { uint64_t d_ino; int64_t d_off; unsigned short d_reclen; char d_name[256]; };

void *BSDopendir(const char *p) { return opendir(p); }
int BSDclosedir(void *d) { return closedir(d); }
struct irix_dirent *BSDreaddir(void *d)
{
    static __thread struct irix_dirent e;
    struct dirent *h = readdir(d);
    if (!h) return 0;
    e.d_ino = h->d_ino;
    e.d_off = h->d_off;
    strncpy(e.d_name, h->d_name, sizeof e.d_name - 1);
    e.d_name[sizeof e.d_name - 1] = 0;
    e.d_reclen = (unsigned short)(18 + strlen(e.d_name) + 1);
    return &e;
}

static void libc_gap(const char *what)
{
    fprintf(stderr, "irixshim: %s needs the IRIX libc shim (not implemented)\n", what);
    abort();
}
int __filbuf(void *f) { (void)f; libc_gap("__filbuf (IRIX stdio getc)"); return -1; }
int __semgetc(void *f) { (void)f; libc_gap("__semgetc (IRIX stdio getc)"); return -1; }
char *regcmp(const char *p, ...) { (void)p; libc_gap("regcmp"); return 0; }
char *regex(const char *re, const char *s, ...) { (void)re; (void)s; libc_gap("regex"); return 0; }
