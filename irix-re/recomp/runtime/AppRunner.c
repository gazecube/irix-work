#include "IrixGuest.h"
#include <sys/stat.h>
#include "IrixMipsJit.h"
#include "IrixLibcBridge.h"
#include "IrixPosixBridge.h"
#include "IrixCLibExtraBridge.h"
#include "IrixCxxBridge.h"
#include "IrixRuntimeLibcBridge.h"
#include "IrixFsBridge.h"
#include "IrixStdioBridge.h"
#include "IrixX11Bridge.h"
#include "IrixX11KeyboardBridge.h"
#include "IrixRuntimeX11Bridge.h"
#include "IrixRuntimeXtBridge.h"
#include "IrixX11WindowBridge.h"
#include "IrixX11WmBridge.h"
#include "IrixX11ContextBridge.h"
#include "IrixXrmCompat.h"
#include "IrixXrmQuarkBridge.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <limits.h>
#include <dlfcn.h>

extern char **environ;

/* Runtime-private GP ownership registration. Kept out of IrixGuest.h so
   generated translation objects do not rebuild when this loader plumbing
   changes. */
void irix_guest_register_gp_range(IrixGuestAddr base, uint32_t size,
                                  IrixGuestAddr gp);

#ifdef IRIX_HAVE_FAST_QUARKS
#include "irix_fast_quarks.inc"
#endif

#ifndef IRIX_RUNTIME_TREE
#define IRIX_RUNTIME_TREE ""
#endif
#ifndef IRIX_DEV_TREE
#define IRIX_DEV_TREE ""
#endif
#ifndef IRIX_INTERNAL_TREE
#define IRIX_INTERNAL_TREE ""
#endif
#ifndef IRIX_CORE_IMAGE_DIR
#define IRIX_CORE_IMAGE_DIR ""
#endif
#ifndef IRIX_APP_NAME
#define IRIX_APP_NAME "desktop"
#endif
#ifndef IRIX_APP_PATH
#define IRIX_APP_PATH "usr/sbin/desktop"
#endif
#ifndef IRIX_RECOMP_ROOT
#define IRIX_RECOMP_ROOT ""
#endif

/* The trees baked in at build time can be relocated for an installed prefix:
 * IRIX_RUNTIME_TREE / IRIX_RECOMP_ROOT in the environment take precedence. */
static const char *irix_env_or(const char *name, const char *compiled)
{
    const char *v = getenv(name);
    return (v && v[0]) ? v : compiled;
}
#define IRIX_RUNTIME_TREE_PATH() irix_env_or("IRIX_RUNTIME_TREE", IRIX_RUNTIME_TREE)
/*
 * The reconstructed root is wherever this executable sits inside it: starting
 * at the executable's own directory, travel outward until the remainder of its
 * path is usr/..., sbin/..., bin/... or lib*\/...  The directory that
 * precedes that remainder is the root (".../root" for a build tree, "/" once
 * installed under /usr/...).  An explicit IRIX_RECOMP_ROOT still wins, and
 * programs that do not live inside a root (the guest-exec runner in the build
 * directory) fall back to the compiled-in path.
 */
static const char *irix_recomp_root_path(void)
{
    static char detected[4096];
    static int done;
    const char *env = getenv("IRIX_RECOMP_ROOT");
    if (env && env[0])
        return env;
    if (!done) {
        char exe[4096], probe[4200];
        ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
        done = 1;
        if (n > 0) {
            char *p, *deleted;
            exe[n] = 0;
            if ((deleted = strstr(exe, " (deleted)")) != 0) *deleted = 0;
            /* innermost ancestor A with A/usr present whose remainder of the
             * path starts with a top-level IRIX directory */
            for (p = exe + strlen(exe); p > exe; --p) {
                struct stat st;
                const char *rest;
                size_t len;
                if (*p != '/') continue;
                len = (size_t)(p - exe);
                rest = p + 1;
                if (strncmp(rest, "usr/", 4) && strncmp(rest, "sbin/", 5) &&
                    strncmp(rest, "bin/", 4) && strncmp(rest, "lib", 3) &&
                    strncmp(rest, "etc/", 4) && strncmp(rest, "opt/", 4))
                    continue;
                snprintf(probe, sizeof(probe), "%.*s/usr", (int)len, exe);
                if (stat(probe, &st) != 0 || !S_ISDIR(st.st_mode))
                    continue;
                memcpy(detected, exe, len);
                detected[len] = 0;
                if (!len) strcpy(detected, "/");
                break;
            }
        }
    }
    return detected[0] ? detected : IRIX_RECOMP_ROOT;
}
#define IRIX_RECOMP_ROOT_PATH()  irix_recomp_root_path()
#ifndef IRIX_GUEST_EXEC_RUNNER
#define IRIX_GUEST_EXEC_RUNNER ""
#endif
void irix_register_recompiled_stack(IrixGuestRuntime *rt);
void irix_register_recompiled_stack_imports(IrixGuestRuntime *rt, IrixGuestFunction (*resolver)(const char *));
typedef struct IrixAppGuestComponent {
    int kind; /* 0 = runtime tree, 1 = internal tree, 2 = development tree */
    int role; /* 0 = ordinary, 1 = PT_INTERP, 2 = rld */
    const char *path;
} IrixAppGuestComponent;

extern const IrixAppGuestComponent irix_app_guest_components[];
extern const size_t irix_app_guest_component_count;
void irix_register_app_bundle(IrixGuestRuntime *rt);
void register_irix_bridge_imports(IrixGuestRuntime *rt, IrixGuestFunction (*resolver)(const char *));
void register_irix_prebound_imports(IrixGuestRuntime *rt, IrixGuestAddr (*data_resolver)(const char *), int prefer_dso_data);
void irix_x11_extra_init(IrixGuestRuntime *rt);
IrixGuestFunction irix_x11_extra_lookup(const char *name);
void irix_x11_connection_bridge_init(IrixGuestRuntime *rt);
IrixGuestFunction irix_x11_connection_bridge_lookup(const char *name);
void irix_x11_bulk_init(IrixGuestRuntime *rt);
IrixGuestFunction irix_x11_bulk_lookup(const char *name);
IrixGuestFunction irix_gl_bridge_lookup(const char *name);
void irix_gl_bridge_init(IrixGuestRuntime *rt);
IrixGuestFunction irix_al_bridge_lookup(const char *name);
IrixGuestFunction irix_xsgivc_bridge_lookup(const char *name);
void irix_al_bridge_init(IrixGuestRuntime *rt);
void irix_x11_image_bridge_init(IrixGuestRuntime *rt);
IrixGuestFunction irix_x11_image_bridge_lookup(const char *name);

#ifndef IRIX_JIT_ONLY
static IrixGuestFunction resolve_native(const char *name)
{
    IrixGuestFunction fn = irix_libc_bridge_lookup(name);
    if (fn) return fn;
    fn = irix_posix_bridge_lookup(name);
    if (fn) return fn;
    fn = irix_fs_bridge_lookup(name);
    if (fn) return fn;
    fn = irix_stdio_bridge_lookup(name);
    if (fn) return fn;
    fn = irix_clib_extra_bridge_lookup(name);
    if (fn) return fn;
    fn = irix_cxx_bridge_lookup(name);
    if (fn) return fn;
    fn = irix_runtime_libc_bridge_lookup(name);
    if (fn) return fn;
    fn = irix_xrm_quark_bridge_lookup(name);
    if (fn) return fn;
    fn = irix_xrm_compat_lookup(name);
    if (fn) return fn;
    fn = irix_x11_bridge_lookup(name);
    if (fn) return fn;
    fn = irix_x11_extra_lookup(name);
    if (fn) return fn;
    fn = irix_x11_keyboard_bridge_lookup(name);
    if (fn) return fn;
    fn = irix_x11_connection_bridge_lookup(name);
    if (fn) return fn;
    fn = irix_x11_context_bridge_lookup(name);
    if (fn) return fn;
    fn = irix_x11_window_bridge_lookup(name);
    if (fn) return fn;
    fn = irix_x11_image_bridge_lookup(name);
    if (fn) return fn;
    fn = irix_x11_wm_bridge_lookup(name);
    if (fn) return fn;
    fn = irix_runtime_x11_bridge_lookup(name);
    if (fn) return fn;
    fn = irix_runtime_xt_bridge_lookup(name);
    if (fn) return fn;
    fn = irix_gl_bridge_lookup(name);
    if (fn) return fn;
    fn = irix_al_bridge_lookup(name);
    if (fn) return fn;
    fn = irix_xsgivc_bridge_lookup(name);
    if (fn) return fn;
    return irix_x11_bulk_lookup(name);
}

static size_t rebind_named_native_functions(IrixGuestRuntime *rt)
{
    size_t i, rebound = 0;

    /*
     * A translated DSO can contain the real guest implementation of a symbol
     * that the compatibility runtime deliberately implements natively.  rld
     * is then free to bind an application veneer directly to that guest
     * address.  Since dispatch is address-based, merely registering the
     * name-based bridge import does not help: execution enters the translated
     * provider instead.
     *
     * Once every translated provider has registered, replace each named
     * function for which resolve_native() has an implementation. Generated
     * import registrations are owner-qualified as "component:symbol", so
     * strip that diagnostic owner prefix before asking the native resolver.
     * This makes
     * native ABI bridges authoritative regardless of whether a caller reaches
     * them through a generated import forwarder or through rld's resolved
     * guest address.
     */
    for (i = 0; i < rt->function_count; ++i) {
        IrixGuestFunctionEntry *entry = &rt->functions[i];
        IrixGuestFunction native;

        const char *name;

        /*
         * Some SGI DSOs have stripped/private function records even when the
         * routine is a public Xlib entry point.  The IRIX libX11 used by xwsh
         * has XkbSelectEventDetails at 0x0f715fb4 without a surviving name,
         * so ordinary name-based rebinding cannot make the host-Xlib bridge
         * authoritative.  This address was identified statically from the
         * exact SGI libX11 instruction sequence around the faulting request
         * builder.  Keep this as an exact-address alias, not a range heuristic.
         */
        if ((!entry->name || !strcmp(entry->name, "?")) &&
            entry->address == 0x0f715fb4u) {
            native = resolve_native("XkbSelectEventDetails");
            if (native && entry->function != native) {
                entry->function = native;
                entry->name = "libX11:XkbSelectEventDetails";
                ++rebound;
            }
            continue;
        }

        /*
         * Exact SGI libX11 OpenDis.c internal XKB initializer.  Static
         * matching against the 6.5.5 debug libX11 identifies the faulting
         * sequence as the helper which writes Display->xkb_info.  The runtime
         * copy is recovered anonymously at 0x0f706bdc; replace the whole
         * helper because the guest Display shadow deliberately has no private
         * Xlib connection/XKB pointers.
         */
        /*
         * This recovered helper does have a synthetic recovery name in some
         * generated bundles, so do not gate an exact-address identity on the
         * name being NULL/"?".  The address match is the authority here.
         */
        if (entry->address == 0x0f706bdcu) {
            native = resolve_native("_IrixXkbDisplayInit");
            if (native && entry->function != native) {
                entry->function = native;
                entry->name = "libX11:_IrixXkbDisplayInit";
                ++rebound;
            }
            continue;
        }

        /*
         * xwsh's stripped executable retains XConfigureWindow as an import
         * veneer at 0x10020290.  Bind that exact veneer to the host-Xlib
         * bridge so it cannot fall back into SGI Xlib request construction.
         */
        if (entry->address == 0x10020290u) {
            native = resolve_native("XConfigureWindow");
            if (native && entry->function != native) {
                entry->function = native;
                entry->name = "xwsh:XConfigureWindow";
                ++rebound;
            }
            continue;
        }

        /*
         * libXt's own XConfigureWindow import veneer is a separate recovered
         * guest function.  Xt geometry management calls this provider
         * directly, so pin it to the same host-Xlib bridge as the executable
         * veneer.  Address is from the exact IRIX libXt symbol table.
         */
        if (entry->address == 0x0f60e38cu) {
            native = resolve_native("XConfigureWindow");
            (void)0;
            if (native && entry->function != native) {
                entry->function = native;
                entry->name = "libXt:XConfigureWindow";
                ++rebound;
            }
            continue;
        }

        if (!entry->name)
            continue;
        name = strrchr(entry->name, ':');
        name = name ? name + 1 : entry->name;
        native = resolve_native(name);
        if (!native || entry->function == native)
            continue;
        entry->function = native;
        ++rebound;
    }
    return rebound;
}

#endif

#ifndef IRIX_JIT_ONLY
typedef void (*IrixDsoRegister)(IrixGuestRuntime *);

static void register_native_dsos(IrixGuestRuntime *rt)
{
    size_t i;
    for (i = 0; i < irix_app_guest_component_count; ++i) {
        const IrixAppGuestComponent *component = &irix_app_guest_components[i];
        char path[4096];
        char symbol[512];
        const char *base, *p;
        void *handle;
        IrixDsoRegister reg;

        if (component->role != 0 || i == 0u)
            continue;
        base = strrchr(component->path, '/');
        base = base ? base + 1 : component->path;
        /* Native translated DSOs live at their original IRIX paths inside
           the shared reconstructed root, not in an application-private lib
           directory. */
        {
            char rel[4096];
            snprintf(rel, sizeof(rel), "/%s", component->path);
            if (irix_recomp_resolve(IRIX_RECOMP_ROOT_PATH(), rel, path,
                                    sizeof(path)) != 0)
                snprintf(path, sizeof(path), "%s/%s", IRIX_RECOMP_ROOT_PATH(),
                         component->path);
        }
        handle = dlopen(path, RTLD_NOW | RTLD_GLOBAL);
        if (!handle) {
            fprintf(stderr, "failed to load translated DSO %s: %s\n",
                    path, dlerror());
            exit(1);
        }

        /* Auto dependency rows use dso_<sanitized SONAME>; manifest shared
           components retain their explicit prefixes. Prefer a registry symbol
           exported by this DSO rather than guessing from the filename. */
        reg = 0;
        for (p = base; *p; ++p) (void)p;
        snprintf(symbol, sizeof(symbol), "register_dso_%s", base);
        for (p = symbol; *p; ++p)
            if (!((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
                  (*p >= '0' && *p <= '9') || *p == '_'))
                *(char *)p = '_';
        reg = (IrixDsoRegister)dlsym(handle, symbol);
        if (!reg) {
            /* Versioned file (libfoo.so.1) whose registry is named after the
               SONAME (libfoo.so): retry with the version suffix removed. */
            char *ver = strstr(symbol, "_so_");
            if (ver) {
                ver[3] = '\0';
                reg = (IrixDsoRegister)dlsym(handle, symbol);
            }
        }
        if (!reg) {
            snprintf(symbol, sizeof(symbol), "register_dso_%s", base);
            for (p = symbol; *p; ++p)
                if (!((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
                      (*p >= '0' && *p <= '9') || *p == '_'))
                    *(char *)p = '_';
        }
        if (!reg) {
            /* Explicit IID components use the basename without lib/.so. */
            size_t n = strlen(base);
            const char *name = base;
            if (strncmp(name, "lib", 3) == 0) name += 3;
            snprintf(symbol, sizeof(symbol), "register_%s", name);
            {
                char *dot = strstr(symbol, ".so");
                if (dot) *dot = '\0';
            }
            reg = (IrixDsoRegister)dlsym(handle, symbol);
        }
        if (!reg) {
            fprintf(stderr, "translated DSO %s has no registry entry\n", path);
            exit(1);
        }
        reg(rt);
    }
}

#endif

#ifndef IRIX_JIT_ONLY
static int load_blob(IrixGuestRuntime *rt, const char *path, IrixGuestAddr base)
{
    FILE *f = fopen(path, "rb");
    long n;
    void *dst;
    if (!f) { perror(path); return -1; }
    if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) <= 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f); return -1;
    }
    if ((unsigned long)n > 0xfffffffful || irix_guest_map(rt, base, (uint32_t)n, 7u) != 0) {
        fclose(f); return -1;
    }
    dst = irix_guest_ptr(rt, base, (size_t)n);
    if (!dst || fread(dst, 1, (size_t)n, f) != (size_t)n) { fclose(f); return -1; }
    fclose(f);
    return 0;
}

static int load_core_image(IrixGuestRuntime *rt)
{
    char path[4096];
    const char *image_dir = irix_env_or("IRIX_CORE_IMAGE_DIR", IRIX_CORE_IMAGE_DIR);
    snprintf(path, sizeof(path), "%s/main.bin", image_dir);
    if (load_blob(rt, path, 0x50000000u) != 0) return -1;
    snprintf(path, sizeof(path), "%s/small.bin", image_dir);
    if (load_blob(rt, path, 0x60000000u) != 0) return -1;

    /*
     * link_stack_n32 relocates the complete archive core against one shared
     * N32 small-data/GOT window:
     *
     *   main image  = 0x50000000...
     *   small image = 0x60000000...
     *   $gp         = 0x60008000
     *
     * Give synthetic-core callable addresses explicit GP ownership just like
     * mapped DSOs. These intentionally broad reservations match the linker
     * layout windows and cannot overlap the original IRIX DSO address space.
     */
    irix_guest_register_gp_range(0x50000000u, 0x10000000u, 0x60008000u);
    irix_guest_register_gp_range(0x60000000u, 0x00010000u, 0x60008000u);
    return 0;
}

#endif

static int load_elf(IrixGuestRuntime *rt, const char *root, const char *rel,
                    IrixGuestElfInfo *info_out)
{
    char path[4096];
    char alias[4096];
    const char *selected = path;
    IrixGuestElfInfo info;
    size_t segment_count_before;

    snprintf(path, sizeof(path), "%s/%s", root, rel);

    /*
     * IRIX media/runtime trees are seen in both layouts:
     *
     *   /usr/lib32/libc.so.1
     *   /lib32/libc.so.1
     *
     * PT_INTERP records the guest pathname, but extracted trees may flatten
     * the /usr/lib32 compatibility location into /lib32 (or vice versa).
     * Resolve that filesystem alias before loading so the guest-visible ELF
     * ABI/path remains untouched.
     */
    if (access(path, R_OK) != 0) {
        if (!strcmp(rel, "bin/sh")) {
            snprintf(alias, sizeof(alias), "%s/sbin/sh", root);
            if (access(alias, R_OK) == 0)
                selected = alias;
        } else if (!strncmp(rel, "usr/lib32/", 10)) {
            snprintf(alias, sizeof(alias), "%s/lib32/%s", root, rel + 10);
            if (access(alias, R_OK) == 0)
                selected = alias;
        } else if (!strncmp(rel, "lib32/", 6)) {
            snprintf(alias, sizeof(alias), "%s/usr/lib32/%s", root, rel + 6);
            if (access(alias, R_OK) == 0)
                selected = alias;
        }
    }

    if (selected != path)
        (void)0;

    segment_count_before = rt->memory.count;
    if (irix_guest_load_elf32be_info(rt, selected, &info) != 0) {
        fprintf(stderr, "failed to load guest ELF: %s\n", selected);
        return -1;
    }
    if (info.gp_value) {
        size_t i;
        for (i = segment_count_before; i < rt->memory.count; ++i) {
            IrixGuestSegment *seg = &rt->memory.segments[i];
            irix_guest_register_gp_range(seg->guest_base, seg->size,
                                         info.gp_value);
            if (getenv("IRIX_TRACE_GP_RANGES"))
                fprintf(stderr, "IRIX image: %s %08x+%x gp=%08x\n", selected,
                        (unsigned)seg->guest_base, (unsigned)seg->size,
                        (unsigned)info.gp_value);
        }
    }
    (void)0;
    if (info_out)
        *info_out = info;
    return 0;
}

static IrixGuestAddr find_named(IrixGuestRuntime *rt, const char *name)
{
    size_t i;
    for (i = 0; i < rt->function_count; ++i)
        if (rt->functions[i].name && strcmp(rt->functions[i].name, name) == 0)
            return rt->functions[i].address;
    return 0;
}

static void report_guest_words(IrixGuestRuntime *rt, const char *label, IrixGuestAddr addr)
{
    unsigned i;
    if (!addr || !irix_guest_ptr(rt, addr, 4u))
        return;
    fprintf(stderr, "  mem %s@0x%08x:", label, addr);
    for (i = 0; i < 6u; ++i) {
        IrixGuestAddr p = addr + i * 4u;
        if (!irix_guest_ptr(rt, p, 4u))
            break;
        fprintf(stderr, " +%02x=%08x", i * 4u, irix_guest_read32be(rt, p));
    }
    fputc('\n', stderr);
}

static void report_guest_bytes_ascii(IrixGuestRuntime *rt, const char *label,
                                     IrixGuestAddr addr, unsigned before,
                                     unsigned after)
{
    IrixGuestAddr start;
    unsigned total, off;

    if (!addr)
        return;
    start = addr >= before ? addr - before : 0u;
    total = before + after;

    fprintf(stderr, "  bytes %s around 0x%08x (-0x%x..+0x%x):\n",
            label, addr, before, after);
    for (off = 0; off < total; off += 16u) {
        unsigned i, n = total - off;
        if (n > 16u) n = 16u;
        fprintf(stderr, "    %08x  ", start + off);
        for (i = 0; i < 16u; ++i) {
            IrixGuestAddr p = start + off + i;
            if (i < n && irix_guest_ptr(rt, p, 1u)) {
                unsigned char ch = *(const unsigned char *)irix_guest_ptr(rt, p, 1u);
                fprintf(stderr, "%02x ", (unsigned)ch);
            } else {
                fputs("?? ", stderr);
            }
        }
        fputs(" |", stderr);
        for (i = 0; i < n; ++i) {
            IrixGuestAddr p = start + off + i;
            if (irix_guest_ptr(rt, p, 1u)) {
                unsigned char ch = *(const unsigned char *)irix_guest_ptr(rt, p, 1u);
                fputc(ch >= 0x20u && ch <= 0x7eu ? (int)ch : '.', stderr);
            } else {
                fputc('?', stderr);
            }
        }
        fputs("|\n", stderr);
    }
}

static void report_trap_context(IrixGuestRuntime *rt, IrixGuestCpu *cpu)
{
    IrixGuestFunctionEntry *below = 0, *above = 0, *ra_fn = 0;
    IrixGuestAddr pc = rt->trap_pc;
    IrixGuestAddr ra = (IrixGuestAddr)(uint32_t)cpu->gpr[31];
    size_t i;

    for (i = 0; i < rt->function_count; ++i) {
        IrixGuestFunctionEntry *e = &rt->functions[i];
        if (e->address <= pc && (!below || e->address > below->address)) below = e;
        if (e->address > pc && (!above || e->address < above->address)) above = e;
        if (e->address <= ra && (!ra_fn || e->address > ra_fn->address)) ra_fn = e;
    }

    fprintf(stderr,
            "  near: below=0x%08x:%s(+0x%x) above=0x%08x:%s(-0x%x) ra=0x%08x:%s(+0x%x)\n",
            below ? below->address : 0u, below && below->name ? below->name : "?",
            below ? (uint32_t)(pc - below->address) : 0u,
            above ? above->address : 0u, above && above->name ? above->name : "?",
            above ? (uint32_t)(above->address - pc) : 0u,
            ra, ra_fn && ra_fn->name ? ra_fn->name : "?",
            ra_fn ? (uint32_t)(ra - ra_fn->address) : 0u);

    if (pc >= 4u && irix_guest_ptr(rt, pc - 4u, 16u)) {
        fprintf(stderr,
                "  insn: [%08x]=%08x [%08x]=%08x [%08x]=%08x [%08x]=%08x\n",
                pc - 4u, irix_guest_read32be(rt, pc - 4u),
                pc, irix_guest_read32be(rt, pc),
                pc + 4u, irix_guest_read32be(rt, pc + 4u),
                pc + 8u, irix_guest_read32be(rt, pc + 8u));
    }
    fprintf(stderr,
            "  regs: v0=%08x sp=%08x gp=%08x ra=%08x t9=%08x "
            "s0-s7=%08x,%08x,%08x,%08x,%08x,%08x,%08x,%08x "
            "a0-a7=%08x,%08x,%08x,%08x,%08x,%08x,%08x,%08x\n",
            (uint32_t)cpu->gpr[2], (uint32_t)cpu->gpr[29],
            (uint32_t)cpu->gpr[28], (uint32_t)cpu->gpr[31],
            (uint32_t)cpu->gpr[25],
            (uint32_t)cpu->gpr[16], (uint32_t)cpu->gpr[17],
            (uint32_t)cpu->gpr[18], (uint32_t)cpu->gpr[19],
            (uint32_t)cpu->gpr[20], (uint32_t)cpu->gpr[21],
            (uint32_t)cpu->gpr[22], (uint32_t)cpu->gpr[23],
            (uint32_t)cpu->gpr[4], (uint32_t)cpu->gpr[5],
            (uint32_t)cpu->gpr[6], (uint32_t)cpu->gpr[7],
            (uint32_t)cpu->gpr[8], (uint32_t)cpu->gpr[9],
            (uint32_t)cpu->gpr[10], (uint32_t)cpu->gpr[11]);
    if (ra >= 40u && irix_guest_ptr(rt, ra - 40u, 52u)) {
        IrixGuestAddr q;
        fprintf(stderr, "  caller-insn:");
        for (q = ra - 40u; q <= ra + 8u; q += 4u)
            fprintf(stderr, " [%08x]=%08x", q, irix_guest_read32be(rt, q));
        fputc('\n', stderr);
        fprintf(stderr,
                "  caller-regs: at=%08x t9=%08x "
                "s0=%08x s1=%08x s2=%08x s3=%08x "
                "s4=%08x s5=%08x s6=%08x s7=%08x gp=%08x\n",
                (uint32_t)cpu->gpr[1], (uint32_t)cpu->gpr[25],
                (uint32_t)cpu->gpr[16], (uint32_t)cpu->gpr[17],
                (uint32_t)cpu->gpr[18], (uint32_t)cpu->gpr[19],
                (uint32_t)cpu->gpr[20], (uint32_t)cpu->gpr[21],
                (uint32_t)cpu->gpr[22], (uint32_t)cpu->gpr[23],
                (uint32_t)cpu->gpr[28]);
    }
    /*
     * Heuristic backtrace: scan the live guest stack for words that are
     * return addresses into a recovered function (code is 4-byte aligned
     * and falls inside [address, address+size)).  Frames are not walked
     * precisely, so entries can be stale locals, but the chain of callers
     * is usually obvious.
     */
    {
        IrixGuestAddr sp = (IrixGuestAddr)(uint32_t)cpu->gpr[29];
        unsigned shown = 0, words;
        if (getenv("IRIX_PEEK")) {
            unsigned long pa = strtoul(getenv("IRIX_PEEK"), 0, 16);
            unsigned k;
            fprintf(stderr, "  peek %08lx:", pa);
            for (k = 0; k < 8u; ++k)
                fprintf(stderr, " %08x", irix_guest_ptr(rt, (IrixGuestAddr)(pa + 4u * k), 4u)
                        ? irix_guest_read32be(rt, (IrixGuestAddr)(pa + 4u * k)) : 0xdeadbeefu);
            fprintf(stderr, "\n");
        }
        fprintf(stderr, "  stack-scan (return-address candidates):\n");
        for (words = 0; words < 0x400u && shown < 16u; ++words) {
            IrixGuestAddr at = sp + words * 4u;
            IrixGuestAddr val;
            IrixGuestFunctionEntry *best = 0;
            size_t k;
            if (!irix_guest_ptr(rt, at, 4u))
                break;
            val = irix_guest_read32be(rt, at);
            if ((val & 3u) || val < 0x01000000u || val >= 0x7f000000u)
                continue;
            for (k = 0; k < rt->function_count; ++k) {
                IrixGuestFunctionEntry *e = &rt->functions[k];
                if (e->address <= val &&
                    (e->size ? val < e->address + e->size
                             : val - e->address < 0x1000u) &&
                    (!best || e->address > best->address))
                    best = e;
            }
            if (!best)
                continue;
            fprintf(stderr, "    [sp+0x%03x] %08x %s+0x%x\n", words * 4u, val,
                    best->name ? best->name : "?",
                    (unsigned)(val - best->address));
            ++shown;
        }
    }
    report_guest_words(rt, "v0", (IrixGuestAddr)(uint32_t)cpu->gpr[2]);
    report_guest_words(rt, "a0", (IrixGuestAddr)(uint32_t)cpu->gpr[4]);
    report_guest_words(rt, "a1", (IrixGuestAddr)(uint32_t)cpu->gpr[5]);
    report_guest_words(rt, "a3", (IrixGuestAddr)(uint32_t)cpu->gpr[7]);

    /*
     * rld run_init_code() dependency walk diagnostic.
     *
     * The debug rld identifies 0x0fb69b84..0x0fb69c5c as run_init_code().
     * At the dependency loop, s0 is the current rld OBJECT.  Its observed
     * fields are:
     *   +0x58  dynamic string table
     *   +0x6c  Elf32_Lib (.liblist) array
     *   +0xa8  .liblist entry count
     * and the loop keeps i and i*20 in the current stack frame.
     *
     * Keep this deliberately scoped to traps inside run_init_code rather than
     * turning on broad rld tracing.
     */
    if (pc >= 0x0fb69b84u && pc <= 0x0fb69c5cu) {
        IrixGuestAddr obj = (IrixGuestAddr)(uint32_t)cpu->gpr[16]; /* s0 */
        IrixGuestAddr sp = (IrixGuestAddr)(uint32_t)cpu->gpr[29];
        IrixGuestAddr dynstr = 0u, liblist = 0u;
        uint32_t libcount = 0u, loop_i = 0u, loop_off = 0u;

        if (obj && irix_guest_ptr(rt, obj + 0xa8u, 4u)) {
            dynstr = irix_guest_read32be(rt, obj + 0x58u);
            liblist = irix_guest_read32be(rt, obj + 0x6cu);
            libcount = irix_guest_read32be(rt, obj + 0xa8u);
        }
        if (sp && irix_guest_ptr(rt, sp + 12u, 4u)) {
            loop_i = irix_guest_read32be(rt, sp + 0u);
            loop_off = irix_guest_read32be(rt, sp + 8u);
        }

        fprintf(stderr,
                "  rld run_init_code: s0=0x%08x dynstr=0x%08x "
                "liblist=0x%08x libcount=%u sp_i=%u sp_i20=0x%08x\\n",
                obj, dynstr, liblist, libcount, loop_i, loop_off);

        report_guest_words(rt, "rld-object", obj);
        if (obj)
            report_guest_bytes_ascii(rt, "rld-object", obj, 0u, 0xe0u);
        if (dynstr)
            report_guest_bytes_ascii(rt, "rld-dynstr", dynstr, 0u, 0x100u);
        if (liblist)
            report_guest_words(rt, "rld-liblist", liblist);
    }

}

static int push_guest_string(IrixGuestRuntime *rt, IrixGuestAddr base,
                             IrixGuestAddr *top, const char *s,
                             IrixGuestAddr *addr_out)
{
    size_t n = strlen(s) + 1u;
    void *p;
    if ((uint64_t)*top < (uint64_t)base + n)
        return -1;
    *top -= (IrixGuestAddr)n;
    p = irix_guest_ptr(rt, *top, n);
    if (!p)
        return -1;
    memcpy(p, s, n);
    *addr_out = *top;
    return 0;
}

static int guest_env_is_loader_control(const char *s)
{
    static const char *const exact[] = {
        "LD_LIBRARY_PATH=",
        "LD_LIBRARYN32_PATH=",
        "LD_LIBRARY64_PATH=",
        "LD_PRELOAD=",
        "_RLD_PATH=",
        "_RLD_ROOT=",
        "_RLD_LIST=",
        "_RLDN32_LIST=",
        "_RLD64_LIST=",
        "_RLD_ARGS="
    };
    size_t i;

    if (!s)
        return 0;
    for (i = 0; i < sizeof(exact) / sizeof(exact[0]); ++i) {
        size_t n = strlen(exact[i]);
        if (strncmp(s, exact[i], n) == 0)
            return 1;
    }
    /* Runtime-only controls are consumed by the host launcher, not IRIX rld. */
    if (strncmp(s, "IRIX_GUEST_DISPLAY=", 19u) == 0)
        return 1;
    return 0;
}

static int setup_process_stack(IrixGuestRuntime *rt, IrixGuestCpu *cpu,
                               int argc, char **argv,
                               const IrixGuestElfInfo *app,
                               const IrixGuestElfInfo *interp)
{
    enum {
        AT_NULL = 0,
        AT_PHDR = 3,
        AT_PHENT = 4,
        AT_PHNUM = 5,
        AT_PAGESZ = 6,
        AT_BASE = 7,
        AT_ENTRY = 9
    };
    /*
     * Keep the historical initial stack top at 0x7fe00000, but give the
     * original IRIX desktop stack substantially more room to grow downward.
     * Xt/Motif shell construction can consume more than the old 1 MiB mapping.
     */
    const IrixGuestAddr base = 0x7f600000u;
    const uint32_t size = 0x00800000u;
    IrixGuestAddr top = base + size - 0x100u;
    IrixGuestAddr sp, argv_addr, envp_addr;
    IrixGuestAddr *argv_guest = 0, *env_guest = 0;
    size_t envc = 0, i;
    /*
     * Match IRIX elf.c, not the Linux/SVR4 superset.  For a dynamic ELF
     * with a usable PT_PHDR, IRIX appends exactly:
     *
     *   AT_PHDR, AT_PHENT, AT_PHNUM, AT_ENTRY,
     *   AT_BASE, AT_PAGESZ, AT_NULL
     *
     * (AT_PFETCHFD is an R8K prefetch workaround and is not applicable here.)
     * AT_BASE is the runtime-loader mapping base rounded down to
     * ELF_MIPS_MAXPGSZ (64 KiB), while AT_PAGESZ is NBPP (16 KiB).
     *
     * elf.c uses AT_EXECFD instead of the first four entries when it cannot
     * provide the executable program headers.  Our loader always has the
     * program-header metadata, so this is the hasu path.
     */
    const uint32_t auxv[][2] = {
        {AT_PHDR, app ? app->phdr : 0u},
        {AT_PHENT, app ? app->phent : 0u},
        {AT_PHNUM, app ? app->phnum : 0u},
        {AT_ENTRY, app ? app->entry : 0u},
        {AT_BASE, interp ? (interp->load_base & ~0xffffu) : 0u},
        {AT_PAGESZ, 16384u},
        {AT_NULL, 0u}
    };

    /*
     * Do not blindly leak the host dynamic-linker environment into the IRIX
     * process.  In a MaXX session, variables such as LD_LIBRARY_PATH point at
     * /opt/MaXX/lib64 and cause the real IRIX rld to search Linux/x86 host
     * paths before its own N32 defaults.  Preserve ordinary environment state
     * (DISPLAY, HOME, LANG, etc.) but strip controls understood by IRIX rld.
     */
    if (environ) {
        for (i = 0; environ[i]; ++i)
            if (!guest_env_is_loader_control(environ[i]))
                ++envc;
    }

    if (irix_guest_map(rt, base, size, 3u) != 0)
        return -1;

    argv_guest = (IrixGuestAddr *)calloc((size_t)argc + 1u, sizeof(*argv_guest));
    env_guest = (IrixGuestAddr *)calloc(envc + 1u, sizeof(*env_guest));
    if (!argv_guest || !env_guest)
        goto fail;

    if (environ) {
        size_t dst = envc;
        size_t src = 0;
        const char *guest_display = getenv("IRIX_GUEST_DISPLAY");
        while (environ[src])
            ++src;
        while (src > 0) {
            const char *e = environ[--src];
            char display_entry[PATH_MAX];
            if (guest_env_is_loader_control(e)) {
                (void)0;
                continue;
            }
            if (guest_display && strncmp(e, "DISPLAY=", 8u) == 0) {
                int n = snprintf(display_entry, sizeof(display_entry),
                                 "DISPLAY=%s", guest_display);
                if (n < 0 || (size_t)n >= sizeof(display_entry))
                    goto fail;
                (void)0;
                e = display_entry;
            }
            --dst;
            if (push_guest_string(rt, base, &top, e, &env_guest[dst]) != 0)
                goto fail;
        }
    }
    for (i = (size_t)argc; i > 0; --i)
        if (push_guest_string(rt, base, &top, argv[i - 1u], &argv_guest[i - 1u]) != 0)
            goto fail;

    /*
     * fuexarg() lays the initial IRIX stack out as:
     *   argc, argv[], NULL, envp[], NULL, reserved auxv, strings.
     * elf.c fills that reserved auxv area after mapping PT_INTERP.
     *
     * Preserve the existing N32 alignment while reproducing that ordering.
     */
    top &= ~15u;
    {
        size_t words = 1u + ((size_t)argc + 1u) + (envc + 1u) +
                       (sizeof(auxv) / sizeof(auxv[0])) * 2u;
        uint64_t bytes = (uint64_t)words * 4u;
        IrixGuestAddr p;
        if ((uint64_t)top < (uint64_t)base + bytes)
            goto fail;
        sp = (IrixGuestAddr)((top - (IrixGuestAddr)bytes) & ~15u);
        p = sp;
        irix_guest_write32be(rt, p, (uint32_t)argc); p += 4u;
        argv_addr = p;
        for (i = 0; i < (size_t)argc; ++i) {
            irix_guest_write32be(rt, p, argv_guest[i]); p += 4u;
        }
        irix_guest_write32be(rt, p, 0u); p += 4u;
        envp_addr = p;
        for (i = 0; i < envc; ++i) {
            irix_guest_write32be(rt, p, env_guest[i]); p += 4u;
        }
        irix_guest_write32be(rt, p, 0u); p += 4u;
        for (i = 0; i < sizeof(auxv) / sizeof(auxv[0]); ++i) {
            irix_guest_write32be(rt, p, auxv[i][0]); p += 4u;
            irix_guest_write32be(rt, p, auxv[i][1]); p += 4u;
        }
    }

    cpu->gpr[4] = (uint64_t)(uint32_t)argc;
    cpu->gpr[5] = argv_addr;
    cpu->gpr[6] = envp_addr;
    cpu->gpr[28] = app ? app->gp_value : 0u;
    cpu->gpr[29] = sp;

    (void)0;

    free(argv_guest);
    free(env_guest);
    return rt->trapped ? -1 : 0;

fail:
    free(argv_guest);
    free(env_guest);
    return -1;
}

/* Pid of this process image (kept for diagnostics; see the guest-exit path). */
static pid_t g_startup_pid;
__attribute__((constructor)) static void note_startup_pid(void) { g_startup_pid = getpid(); }

int main(int argc, char **argv)
{
    IrixGuestRuntime rt;
    IrixGuestCpu cpu;
    IrixGuestAddr entry;
    IrixGuestElfInfo app_elf;
    IrixGuestElfInfo interp_elf;
    IrixGuestElfInfo rld_elf;
    int have_app_elf = 0;
    int have_interp_elf = 0;
    int have_rld_elf = 0;
    IrixGuestAddr libcxx_init = 0;
    IrixGuestAddr libcxx_gp = 0;
    IrixGuestAddr internal_inits[64];
    IrixGuestAddr internal_gps[64];
    size_t internal_init_count = 0;
    int internal_first_is_app = 0;
    char **guest_argv = argv;
    size_t guest_argc = (size_t)argc;
    char exec_app_path[PATH_MAX];
#if !defined(IRIX_JIT_ONLY) && !defined(IRIX_DIRECT_MAIN)
    char canonical_guest_argv0[PATH_MAX];
#endif
#ifdef IRIX_DIRECT_MAIN
    char **direct_guest_argv = 0;
#endif

    memset(&app_elf, 0, sizeof(app_elf));
    memset(&interp_elf, 0, sizeof(interp_elf));
    memset(&rld_elf, 0, sizeof(rld_elf));
    /*
     * When subsystem profiling is enabled, identify this process by its
     * ecosystem manifest name. The runtime writes one callgraph per process.
     */
    if (getenv("IRIX_PROFILE_DIR") && !getenv("IRIX_PROFILE_NAME"))
        setenv("IRIX_PROFILE_NAME", IRIX_APP_NAME, 0);

    /* Child execve calls use one generic runner for original guest images. */
    if (IRIX_RECOMP_ROOT_PATH()[0] != '\0' && !getenv("IRIX_RECOMP_ROOT"))
        setenv("IRIX_RECOMP_ROOT", IRIX_RECOMP_ROOT_PATH(), 0);
    /* When the root detected above is the host's "/", files the host owns
     * are looked up in the build tree instead (see irix_recomp_resolve). */
    if (IRIX_RECOMP_ROOT[0] != '\0' && !getenv("IRIX_RECOMP_FALLBACK_ROOT"))
        setenv("IRIX_RECOMP_FALLBACK_ROOT", IRIX_RECOMP_ROOT, 0);
    if (IRIX_GUEST_EXEC_RUNNER[0] != '\0' &&
        !getenv("IRIX_GUEST_EXEC_RUNNER"))
        setenv("IRIX_GUEST_EXEC_RUNNER", IRIX_GUEST_EXEC_RUNNER, 0);
    if (IRIX_RUNTIME_TREE_PATH()[0] != '\0' && !getenv("XAPPLRESDIR")) {
        char appres[4096];
        int n = snprintf(appres, sizeof(appres), "%s/usr/lib/X11/app-defaults",
                         IRIX_RUNTIME_TREE_PATH());
        if (n > 0 && (size_t)n < sizeof(appres))
            setenv("XAPPLRESDIR", appres, 0);
    }
#ifdef IRIX_DIRECT_MAIN
    /* Direct translated bring-up deliberately bypasses PT_INTERP/rld. */
    setenv("IRIX_EXEC_BACKEND", "static", 1);
#endif
    irix_guest_runtime_init(&rt);
    irix_guest_set_rootfs(&rt, IRIX_RUNTIME_TREE_PATH());
    memset(&cpu, 0, sizeof(cpu));
#ifdef IRIX_JIT_ONLY
    if (irix_mips_jit_requested() && !irix_mips_jit_available()) {
        fprintf(stderr,
                "IRIX JIT-only runner requires Unicorn; rebuild after installing unicorn\n");
        return 1;
    }
#endif

    /* rld's save_pixie_regs/restore_pixie_regs use fixed scratch storage at
       0x00200780.  Map the containing IRIX 16 KiB page so the original rld
       can save and restore its callee-saved registers normally. */
    if (irix_guest_map(&rt, 0x00200000u, 0x00004000u, 3u) != 0) {
        fprintf(stderr, "failed to map rld pixie register scratch page\n");
        return 1;
    }

#ifdef IRIX_JIT_ONLY
    {
        const char *requested = getenv("IRIX_GUEST_EXEC_PATH");
        const char *relative = IRIX_APP_PATH;
        const char *runner_name;
        size_t requested_len;
        if (requested && requested[0]) {
            runner_name = argv && argv[0] ? strrchr(argv[0], '/') : 0;
            runner_name = runner_name ? runner_name + 1 :
                          (argv && argv[0] ? argv[0] : "");
            /* The command-line launcher form is:
                 irix-guest-exec /guest/program arg...
               Child execve handoffs already use guest argv[0] directly. */
            if (argc >= 2 && strcmp(runner_name, "irix-guest-exec") == 0) {
                guest_argv = argv + 1;
                guest_argc = (size_t)argc - 1u;
            }
            while (*requested == '/') ++requested;
            requested_len = strlen(requested);
            if (requested_len >= sizeof(exec_app_path)) {
                fprintf(stderr, "guest exec path is too long\n");
                return 1;
            }
            memcpy(exec_app_path, requested, requested_len + 1u);
            relative = exec_app_path;
        }
        if (load_elf(&rt, IRIX_RUNTIME_TREE_PATH(), relative, &app_elf) != 0) {
            fprintf(stderr, "failed to load original IRIX app %s\n", relative);
            return 1;
        }
        if (getenv("IRIX_VERBOSE"))
            fprintf(stderr, "IRIX guest exec path: /%s\n", relative);
    }
    have_app_elf = 1;
    if (app_elf.interp[0]) {
        const char *interp_rel = app_elf.interp[0] == '/' ?
                                 app_elf.interp + 1 : app_elf.interp;
        if (load_elf(&rt, IRIX_RUNTIME_TREE_PATH(), interp_rel, &interp_elf) != 0) {
            fprintf(stderr, "failed to load PT_INTERP %s\n", app_elf.interp);
            return 1;
        }
        have_interp_elf = 1;
        if (getenv("IRIX_VERBOSE"))
            fprintf(stderr,
                    "IRIX guest-exec PT_INTERP: %s entry=0x%08x gp=0x%08x\n",
                    app_elf.interp, interp_elf.entry, interp_elf.gp_value);
    }
    /*
     * libc maps /lib32/rld itself with SGI_ELFMAP, as on a real system; a
     * second image here would sit on its range.
     */
#else
    if (load_core_image(&rt) != 0) {
        fprintf(stderr, "failed to load synthetic core image\n");
        return 1;
    }

    {
        size_t i;
        for (i = 0; i < irix_app_guest_component_count; ++i) {
            const IrixAppGuestComponent *component = &irix_app_guest_components[i];
            const char *root;
            if (component->kind == 0)
                root = IRIX_RUNTIME_TREE_PATH();
            else if (component->kind == 1)
                root = irix_env_or("IRIX_INTERNAL_TREE",
                                   getenv("IRIX_RUNTIME_TREE") ?
                                   IRIX_RUNTIME_TREE_PATH() : IRIX_INTERNAL_TREE);
            else
                root = IRIX_DEV_TREE;
            {
                IrixGuestElfInfo info;

                /*
                 * Kernel/exec bootstrap owns the executable and PT_INTERP.
                 * libc then maps /lib32/rld itself.  Ordinary dependency DSOs
                 * must remain unmapped here so the original IRIX rld can own
                 * their PT_LOAD mappings and relocation lifecycle.
                 *
                 * The translated functions for those DSOs are still
                 * registered below; only their guest memory image is deferred
                 * to rld.
                 */
#ifdef IRIX_DIRECT_MAIN
                /*
                 * Direct translated execution bypasses the IRIX loader's
                 * control flow, not its memory images. Every component whose
                 * translated code can execute still needs its original guest
                 * PT_LOAD image for .data/.bss/.got and GP-relative globals.
                 *
                 * This includes PT_INTERP: on IRIX N32 /usr/lib32/libc.so.1
                 * is both the ELF interpreter and libc, so ordinary translated
                 * libc routines such as _stat/_cerror access writable state in
                 * that image even though direct-main never jumps to its entry.
                 *
                 * Map all resolved component images here. We still bypass
                 * PT_INTERP/rld execution by selecting main explicitly below.
                 */
#else
                if (i != 0u && (component->role == 0 || component->role == 2))
                    continue;
#endif

                if (load_elf(&rt, root, component->path, &info) != 0)
                    return 1;
                if (info.init_entry && component->kind == 1 &&
                    internal_init_count < 64u) {
                    if (internal_init_count == 0u &&
                        strstr(component->path, "libimdApp.so"))
                        internal_first_is_app = 1;
                    internal_inits[internal_init_count] = info.init_entry;
                    internal_gps[internal_init_count] = info.gp_value;
                    ++internal_init_count;
                }
                if (info.init_entry && strcmp(component->path, "usr/lib32/libC.so.2") == 0) {
                    libcxx_init = info.init_entry;
                    libcxx_gp = info.gp_value;
                }
                if (i == 0u) {
                    app_elf = info;
                    have_app_elf = 1;
                }
                if (component->role == 1) {
                    interp_elf = info;
                    have_interp_elf = 1;
                } else if (component->role == 2) {
                    rld_elf = info;
                    have_rld_elf = 1;
                }
            }
        }
    }

#endif
    (void)rld_elf;
    (void)have_rld_elf;
    if (irix_libc_bridge_init(&rt, 0x30000000u, 0x04000000u) != 0) {
        fprintf(stderr, "failed to initialize guest heap\n");
        return 1;
    }
    irix_posix_bridge_init(&rt);
    irix_fs_bridge_init(&rt);
    if (irix_stdio_bridge_init(&rt) != 0) {
        fprintf(stderr, "failed to initialize guest stdio bridge\n");
        return 1;
    }
    irix_clib_extra_bridge_init(&rt);
    irix_cxx_bridge_init(&rt);
    irix_runtime_libc_bridge_init(&rt);
    irix_xrm_quark_bridge_init(&rt);
    irix_xrm_compat_init(&rt);
#ifdef IRIX_HAVE_FAST_QUARKS
    irix_xrm_quark_bridge_set_fast_table(irix_fast_quark_names, irix_fast_quark_count);
    irix_x11_bridge_init(&rt, irix_fast_quark_names, irix_fast_quark_count);
#else
    irix_xrm_quark_bridge_set_fast_table(0, 0);
    irix_x11_bridge_init(&rt, 0, 0);
#endif
    irix_x11_extra_init(&rt);
    irix_gl_bridge_init(&rt);
    irix_al_bridge_init(&rt);
    irix_x11_keyboard_bridge_init(&rt);
    irix_x11_connection_bridge_init(&rt);
    irix_x11_context_bridge_init(&rt);
    irix_x11_window_bridge_init(&rt);
    irix_x11_image_bridge_init(&rt);
    irix_x11_wm_bridge_init(&rt);
    irix_runtime_x11_bridge_init(&rt);
    irix_runtime_xt_bridge_init(&rt);
    irix_x11_bulk_init(&rt);

    /*
     * Registration priority is first-match in irix_guest_find_function().
     *
     * Keep native overrides first. Then install prebound/missing import
     * handlers before translated functions so recovered import stubs cannot
     * shadow the name-based bridge forwarders.
     */
#ifndef IRIX_JIT_ONLY
    irix_register_recompiled_stack_imports(&rt, resolve_native);
    if (getenv("IRIX_LIST_UNBRIDGED")) {
        /* Debug: read import names (one per line) from the named file and
         * print those no native bridge provides. */
        FILE *lf = fopen(getenv("IRIX_LIST_UNBRIDGED"), "r");
        char line[256];
        while (lf && fgets(line, sizeof(line), lf)) {
            size_t n = strlen(line);
            while (n && (line[n - 1] == '\n' || line[n - 1] == '\r'))
                line[--n] = 0;
            if (n && !resolve_native(line))
                printf("UNBRIDGED %s\n", line);
        }
        if (lf) fclose(lf);
        return 0;
    }
    register_irix_bridge_imports(&rt, resolve_native);
#ifdef IRIX_DIRECT_MAIN
    register_irix_prebound_imports(&rt, irix_libc_bridge_data_lookup, 1);
#else
    register_irix_prebound_imports(&rt, irix_libc_bridge_data_lookup, 0);
#endif

    irix_register_recompiled_stack(&rt);
    register_native_dsos(&rt);

    /*
     * xwsh's stripped import veneers for getpwnam/getpwuid were recovered as
     * anonymous executable functions.  The guest rld leaves the application
     * GOT pointing at those veneers, so name-based bridge registration never
     * sees the calls.  Pin the two verified veneers before the app bundle is
     * registered; first-match lookup then sends them through the ABI bridge.
     *
     * authenticateUser__6wshAppGv proves the mapping:
     *   0x1001f41c takes a guest name pointer and stores struct passwd *
     *   0x1001f430 takes uid 1000 and stores struct passwd *
     */
    /*
     * Executable import veneers are now recovered generically from undefined
     * STT_FUNC dynsym entries with nonzero st_value by gen_prebound_bindings.
     * Keep AppRunner application-agnostic: bridge registration happens before
     * translated app functions, so exact-address first-match dispatch gives
     * those named veneers native authority without per-program pin tables.
     */

    irix_register_app_bundle(&rt);
#ifdef IRIX_APP_COMPAT_INIT
    {
        extern void IRIX_APP_COMPAT_INIT(IrixGuestRuntime *);
        IRIX_APP_COMPAT_INIT(&rt);
    }
#endif


    /*
     * The SGI libX11 XKB display initializer is reached through an interior
     * recovered entry at 0x0f706c48, not the nominal 0x0f706bdc boundary.
     * The crash consistently reports that recovered entry as the nearest
     * function below PC 0x0f706cb4.  Rebind the actual dispatched entry.
     */
    {
        IrixGuestFunction native = resolve_native("_IrixXkbDisplayInit");
        size_t i;
        if (native) {
            for (i = 0; i < rt.function_count; ++i) {
                IrixGuestFunctionEntry *e = &rt.functions[i];
                if (e->address == 0x0f706c48u) {
                    e->function = native;
                    e->name = "libX11:_IrixXkbDisplayInit";
                }
            }
        }
    }

    {
        size_t rebound = rebind_named_native_functions(&rt);
        (void)0;
    }
#else
    /*
     * The generic runner executes the original IRIX images, so it has no
     * generated import registry to redirect the SGI libimdIconPanel font-set
     * imports through the host-Xlib ABI bridge.  These are the exact N32
     * import veneer addresses from IRIX libimdIconPanel.so:
     *   0x09678720 XCreateFontSet
     *   0x09678770 XFreeFontSet
     *   0x09678798 XExtentsOfFontSet
     * Font sets are opaque host objects; passing them through the SGI Xlib
     * implementation makes it interpret the bridge handle as a guest struct
     * (and in the failure case returns the bogus address 0x28 for extents).
     */
    {
        typedef IrixGuestFunction (*IrixBridgeLookup)(const char *);
        static const struct {
            IrixGuestAddr address;
            const char *name;
            IrixBridgeLookup lookup;
        } xfontset_imports[] = {
            { 0x09678720u, "XCreateFontSet", irix_x11_window_bridge_lookup },
            { 0x09678770u, "XFreeFontSet", irix_x11_window_bridge_lookup },
            { 0x09678798u, "XExtentsOfFontSet", irix_x11_window_bridge_lookup },
            { 0x0f71fb00u, "XCreateFontSet", irix_x11_window_bridge_lookup },
            { 0x0f718ee0u, "XFreeFontSet", irix_x11_window_bridge_lookup },
            { 0x0f6f7e34u, "XExtentsOfFontSet", irix_x11_window_bridge_lookup },
            { 0x0f725204u, "XSetLocaleModifiers", irix_x11_bulk_lookup },
            { 0x0f725484u, "XSupportsLocale", irix_x11_bulk_lookup },
            { 0x0f736844u, "XBaseFontNameListOfFontSet", irix_x11_window_bridge_lookup },
            { 0x0f736818u, "XLocaleOfFontSet", irix_x11_window_bridge_lookup },
            { 0x0f72eaa8u, "XFontsOfFontSet", irix_x11_window_bridge_lookup },
            { 0x0f6f33ccu, "XmbTextEscapement", irix_x11_bulk_lookup },
            { 0x0f6f5aecu, "XmbTextExtents", irix_x11_window_bridge_lookup },
            { 0x0f6f3d94u, "XmbDrawString", irix_x11_bulk_lookup },
            { 0x0f79e84cu, "XmbDrawImageString", irix_x11_bulk_lookup },
            { 0x0f7a0e88u, "XwcTextEscapement", irix_x11_image_bridge_lookup },
            { 0x0f72f2e8u, "XwcTextExtents", irix_x11_image_bridge_lookup },
            { 0x0f7a1038u, "XwcDrawString", irix_x11_image_bridge_lookup },
        };
        size_t i;
        for (i = 0; i < sizeof(xfontset_imports) / sizeof(xfontset_imports[0]); ++i) {
            IrixGuestFunction fn = xfontset_imports[i].lookup(
                xfontset_imports[i].name);
            if (fn && irix_guest_register_function(
                          &rt, xfontset_imports[i].address, fn,
                          xfontset_imports[i].name) == 0 &&
                getenv("IRIX_VERBOSE"))
                fprintf(stderr,
                        "IRIX generic XFontSet bridge: %s at %08x\n",
                        xfontset_imports[i].name,
                        xfontset_imports[i].address);
        }
    }
    if (getenv("IRIX_VERBOSE"))
        fprintf(stderr,
                "IRIX generic guest mode: original IRIX images; app-specific "
                "translated registries and native DSO overrides disabled\n");
#endif

#ifdef IRIX_DIRECT_MAIN
    /*
     * Keep the host harness name out of the guest process. The real IRIX
     * session bootstrap is /usr/sbin/desktop and Xt/resource/session logic
     * is allowed to derive application identity from argv[0].
     *
     * Preserve every caller-supplied argument after argv[0].
     */
    if (argc > 0) {
        const char *guest_name = strrchr(IRIX_APP_PATH, '/');
        size_t i;
        guest_name = guest_name ? guest_name + 1 : IRIX_APP_PATH;
        direct_guest_argv =
            (char **)calloc((size_t)argc + 1u, sizeof(*direct_guest_argv));
        if (!direct_guest_argv) {
            fprintf(stderr, "failed to allocate direct guest argv\n");
            return 1;
        }
        direct_guest_argv[0] = (char *)guest_name;
        for (i = 1u; i < (size_t)argc; ++i)
            direct_guest_argv[i] = argv[i];
        guest_argv = direct_guest_argv;
        (void)0;
    }
#endif

#if !defined(IRIX_JIT_ONLY) && !defined(IRIX_DIRECT_MAIN)
    /* A staged native runner is physically under IRIX_RECOMP_ROOT, while
       guest programs expect argv[0] to name their original IRIX path. */
    if (argc > 0 && argv && argv[0] && IRIX_RECOMP_ROOT_PATH()[0] != '\0') {
        size_t root_len = strlen(IRIX_RECOMP_ROOT_PATH());
        if (strncmp(argv[0], IRIX_RECOMP_ROOT_PATH(), root_len) == 0 &&
            argv[0][root_len] == '/' &&
            snprintf(canonical_guest_argv0, sizeof(canonical_guest_argv0),
                     "%s", argv[0] + root_len) > 0) {
            guest_argv[0] = canonical_guest_argv0;
        }
    }
#endif

    if (setup_process_stack(&rt, &cpu, (int)guest_argc, guest_argv,
                            have_app_elf ? &app_elf : 0,
                            have_interp_elf ? &interp_elf : 0) != 0) {
#ifdef IRIX_DIRECT_MAIN
        free(direct_guest_argv);
#endif
        fprintf(stderr, "failed to construct IRIX N32 process stack\n");
        return 1;
    }
#ifdef IRIX_DIRECT_MAIN
    free(direct_guest_argv);
    direct_guest_argv = 0;
#endif

#ifdef IRIX_DIRECT_MAIN
    /*
     * Direct-main bypasses rld. Initialize libC and the internal desktop DSOs
     * before fmserv uses their static state, and retain the Motif constructor
     * needed by the Xt/Motif desktop clients. Other DSOs include graphics
     * constructors that require SGI hardware mappings and are not safe here.
    */
    {
        if (libcxx_init) {
            IrixGuestCpu startup_cpu = cpu;
            if (libcxx_gp)
                cpu.gpr[28] = libcxx_gp;
            (void)0;
            if (irix_guest_call(&rt, &cpu, libcxx_init) != 0) {
                report_trap_context(&rt, &cpu);
                return 2;
            }
            cpu = startup_cpu;
        }
        {
            size_t i;
            /* The manifest lists internal utility dependencies before clients. */
            for (i = internal_first_is_app ? 1u : 0u; i < internal_init_count; ++i) {
                IrixGuestCpu startup_cpu = cpu;
                if (internal_gps[i])
                    cpu.gpr[28] = internal_gps[i];
                (void)0;
                if (irix_guest_call(&rt, &cpu, internal_inits[i]) != 0) {
                    report_trap_context(&rt, &cpu);
                    return 2;
                }
                cpu = startup_cpu;
            }
            if (internal_first_is_app && internal_init_count > 0u) {
                IrixGuestCpu startup_cpu = cpu;
                i = 0u; /* libimdApp depends on the other internal libraries. */
                if (internal_gps[i])
                    cpu.gpr[28] = internal_gps[i];
                (void)0;
                if (irix_guest_call(&rt, &cpu, internal_inits[i]) != 0) {
                    report_trap_context(&rt, &cpu);
                    return 2;
                }
                cpu = startup_cpu;
            }
        }
        {
            IrixGuestAddr motif_init = find_named(&rt, "vendorShellResolveConflicts");
            if (motif_init) {
                IrixGuestCpu startup_cpu = cpu;
                (void)0;
                if (irix_guest_call(&rt, &cpu, motif_init) != 0) {
                    report_trap_context(&rt, &cpu);
                    return 2;
                }
                cpu = startup_cpu;
            }
        }
    }
#ifdef IRIX_DIRECT_MAIN
    /*
     * Direct-main bypasses rld, which is what normally runs the executable's
     * own DT_INIT (C++ static constructors).  Without it, file-scope objects
     * such as xwsh's wshApp stay zero-filled (its tuXExec is created in that
     * constructor).  IRIX_SKIP_APP_INIT=1 restores the old behaviour.
     */
    if (have_app_elf && app_elf.init_entry && !getenv("IRIX_SKIP_APP_INIT")) {
        IrixGuestCpu startup_cpu = cpu;
        if (app_elf.gp_value)
            cpu.gpr[28] = app_elf.gp_value;
        if (irix_guest_call(&rt, &cpu, app_elf.init_entry) != 0) {
            report_trap_context(&rt, &cpu);
            return 2;
        }
        cpu = startup_cpu;
    }
#endif
    entry = find_named(&rt, "main");
    if (have_app_elf)
        cpu.gpr[28] = app_elf.gp_value;
    (void)0;
    if (!entry) {
        fprintf(stderr, "translated %s main not found\n", IRIX_APP_NAME);
        return 1;
    }
#else
    entry = have_interp_elf ? interp_elf.entry :
            (have_app_elf ? app_elf.entry : 0u);
    if (have_interp_elf)
        cpu.gpr[28] = interp_elf.gp_value;
#ifdef IRIX_JIT_ONLY
    if (!entry) {
        fprintf(stderr, "IRIX JIT-only process has no entry point\n");
        return 1;
    }
#else
    if (!entry || !irix_guest_find_function(&rt, entry)) {
        IrixGuestAddr app_entry = have_app_elf ? app_elf.entry : 0u;
        fprintf(stderr,
                "warning: translated process entry 0x%08x unavailable; "
                "falling back to executable entry=0x%08x\n",
                entry, app_entry);
        entry = app_entry;
        if (have_app_elf)
            cpu.gpr[28] = app_elf.gp_value;
    }
    if (!entry || !irix_guest_find_function(&rt, entry)) {
        IrixGuestAddr main_entry = find_named(&rt, "main");
        fprintf(stderr,
                "warning: translated executable entry 0x%08x unavailable; "
                "falling back to main=0x%08x\n",
                entry, main_entry);
        entry = main_entry;
    }
    if (!entry) {
        fprintf(stderr, "translated %s process entry not found\n", IRIX_APP_NAME);
        return 1;
    }
#endif
#endif /* IRIX_DIRECT_MAIN */
    if (irix_guest_call(&rt, &cpu, entry) != 0 || rt.trapped) {
        if (rt.trapped && rt.trap_code == 0xeeee23ffu) {
            int status = (int)(rt.fault_addr & 0xffu);
            if (getenv("IRIX_VERBOSE"))
                fprintf(stderr, "IRIX %s exited: status=%d\n",
                        IRIX_APP_NAME, status);
            /* Leave with _exit(): runtime teardown leaves environ and the
             * thread state of host libraries (GL, PulseAudio) unusable for
             * their exit-time destructors, and a forked child has none of the
             * parent's threads to join. */
            (void)g_startup_pid;
            fflush(NULL);
            _exit(status);
        }
        IrixGuestFunctionEntry *e = irix_guest_find_function(&rt, rt.trap_pc);
        IrixGuestFunctionEntry *fault_e = irix_guest_find_function(&rt, rt.fault_addr);
        IrixGuestFunctionEntry *caller = irix_guest_find_function(&rt, (IrixGuestAddr)cpu.pc);
        fprintf(stderr,
                "IRIX %s trapped: pc=0x%08x fault=0x%08x code=0x%08x symbol=%s fault_symbol=%s caller_pc=0x%08x caller=%s\n",
                IRIX_APP_NAME, rt.trap_pc, rt.fault_addr, rt.trap_code,
                e && e->name ? e->name : "?",
                fault_e && fault_e->name ? fault_e->name : "?",
                (uint32_t)cpu.pc,
                caller && caller->name ? caller->name : "?");
        report_trap_context(&rt, &cpu);
        irix_guest_runtime_destroy(&rt);
        /* The host process may have pulled in libraries with exit-time
         * destructors (for example PulseAudio).  They must not run after the
         * guest runtime has been torn down; follow the guest exit path above. */
        fflush(NULL);
        _exit(2);
    }

    {
        int status = (int)(uint32_t)cpu.gpr[2];
        irix_guest_runtime_destroy(&rt);
        /* A translated guest returning from main is still a guest process
         * exit.  Do not run host library destructors on the dismantled runtime. */
        fflush(NULL);
        _exit(status);
    }
}
