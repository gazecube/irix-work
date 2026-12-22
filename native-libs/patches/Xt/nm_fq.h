/* Force-included into every Xt source: route name-to-quark conversion through a
   decoder for SGI FAST_QUARKS (IRIX Motif passes resource names as small negative
   numbers; see nm_fq.c). Plain strings are unaffected. */
#ifndef NM_FQ_H
#define NM_FQ_H
#define XrmStringToQuark nm_fq_StringToQuark
#define XrmPermStringToQuark nm_fq_PermStringToQuark
extern int nm_xt_version_mismatch(unsigned long version);
extern const char *nm_fq_decode(const char *s);
#endif

/* SGI headers spell resource names as fast-quark numbers; widget hooks and Initialize methods that strcmp
   the names (e.g. a Netscape subclass) must see strings, so argument lists are decoded in place on entry. */
#include <X11/Intrinsic.h>
static inline void nm_fq_decode_args(ArgList a, Cardinal n)
{
    Cardinal i;
    if (!a) return;
    for (i = 0; i < n; i++) a[i].name = (String)nm_fq_decode(a[i].name);
}
