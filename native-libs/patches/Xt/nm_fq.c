/* SGI FAST_QUARKS decoder. IRIX headers define XmNfoo/XtNfoo as (char *)-(index+1)
   when FAST_QUARKS is set; the index is ~value into the name table that IRIX libX11
   keeps in _SGIXQuarkNameTable (extracted into nm_fq_table.inc). */
#include <stdint.h>
#include <string.h>
#include <dlfcn.h>
#include <X11/Xlib.h>
#include <X11/Xresource.h>
#undef XrmStringToQuark
#undef XrmPermStringToQuark
#include "nm_fq_table.inc"
#define NM_FQ_COUNT (sizeof irix_fast_quark_names / sizeof irix_fast_quark_names[0])

const char *nm_fq_decode(const char *s)
{
    uint32_t v = (uint32_t)(uintptr_t)s;
    if ((int32_t)v < 0 && ~v < NM_FQ_COUNT)
        return irix_fast_quark_names[~v];
    return s;
}

XrmQuark nm_fq_StringToQuark(const char *s) { return XrmStringToQuark(nm_fq_decode(s)); }
XrmQuark nm_fq_PermStringToQuark(const char *s) { return XrmPermStringToQuark(nm_fq_decode(s)); }

/* N32 libXm imports the Xlib entry points directly.  Interpose them in the
   candidate Xt so both IRIX fast-quark values and ordinary strings work. */
typedef XrmQuark (*NmFqQuarkProc)(const char *);
static NmFqQuarkProc nm_xrm_string_to_quark;
static NmFqQuarkProc nm_xrm_perm_string_to_quark;
static int nm_xrm_quark_resolved;

static void nm_resolve_xrm_quarks(void)
{
    if (nm_xrm_quark_resolved)
        return;
    nm_xrm_quark_resolved = 1;
    nm_xrm_string_to_quark = (NmFqQuarkProc)dlsym(RTLD_NEXT, "XrmStringToQuark");
    nm_xrm_perm_string_to_quark = (NmFqQuarkProc)dlsym(RTLD_NEXT, "XrmPermStringToQuark");
}

XrmQuark XrmStringToQuark(const char *s)
{
    nm_resolve_xrm_quarks();
    return nm_xrm_string_to_quark ? nm_xrm_string_to_quark(nm_fq_decode(s)) : 0;
}

XrmQuark XrmPermStringToQuark(const char *s)
{
    nm_resolve_xrm_quarks();
    return nm_xrm_perm_string_to_quark ? nm_xrm_perm_string_to_quark(nm_fq_decode(s)) : 0;
}

/* SGI Motif imports these Xt/Xlib helpers directly.  Keep their public ABI and
   apply the same FAST_QUARKS decoding used by the Xt resource converters. */
const char *_XQstring(const char *s) { return nm_fq_decode(s); }
int _XQstrcmp(const char *a, const char *b)
{
    return strcmp(nm_fq_decode(a), nm_fq_decode(b));
}

/* Class records compiled against SGI Xt carry 11006 | XT_VERSION_USES_FAST_QUARKS, modern
   headers 11006, R5 headers 11005. All use the same widget class layout. */
int nm_xt_version_mismatch(unsigned long v)
{
    v &= 0xffff;
    return v != 11005 && v != 11006;
}
