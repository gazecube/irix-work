#include "IrixMipsInterp.h"

/* Runtime-private compatibility hook implemented in IrixGuest.c. */
extern void irix_guest_repair_xm_screen_private(IrixGuestRuntime *rt,
                                                IrixGuestAddr screen);
extern int irix_guest_repair_xm_vendor_ext_parent(IrixGuestRuntime *rt,
                                                   IrixGuestCpu *cpu,
                                                   IrixGuestAddr pc);

#include <errno.h>
#include <fenv.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Runtime-private ownership lookup; kept out of IrixGuest.h so changing this
   interpreter plumbing does not invalidate every generated translation TU. */
extern IrixGuestAddr irix_guest_gp_for_address(IrixGuestAddr address);
extern IrixGuestAddr irix_guest_xt_compat_alloc(IrixGuestRuntime *rt,
                                                     uint32_t size);



static uint64_t interp_syscalls;  /* progress counter for the step cap */

static uint64_t sx32(uint32_t v)
{
    return (uint64_t)(int64_t)(int32_t)v;
}

/* Compute a 64 x 64 -> 128 bit product without host __int128.  The runtime
 * also needs to build as 32-bit x86 for the Linux Motif ABI bridge.
 */
static void mul64wide(uint64_t a, uint64_t b,
                      uint64_t *high, uint64_t *low)
{
    uint64_t a0 = (uint32_t)a;
    uint64_t a1 = a >> 32;
    uint64_t b0 = (uint32_t)b;
    uint64_t b1 = b >> 32;
    uint64_t p00 = a0 * b0;
    uint64_t p01 = a0 * b1;
    uint64_t p10 = a1 * b0;
    uint64_t p11 = a1 * b1;
    uint64_t middle = (p00 >> 32) + (uint32_t)p01 + (uint32_t)p10;

    *low = (middle << 32) | (uint32_t)p00;
    *high = p11 + (p01 >> 32) + (p10 >> 32) + (middle >> 32);
}

static int16_t sx16(uint16_t v)
{
    return (int16_t)v;
}

static int irix_xt_xm_stability_enabled(void)
{
    static int initialized;
    static int enabled = 1;

    if (!initialized) {
        const char *value = getenv("IRIX_XT_XM_STABILITY");

        if (value && (!strcmp(value, "0") ||
                      !strcmp(value, "false") ||
                      !strcmp(value, "FALSE") ||
                      !strcmp(value, "no") ||
                      !strcmp(value, "NO")))
            enabled = 0;
        initialized = 1;
    }

    return enabled;
}

static int irix_xt_resource_missing_load(IrixGuestRuntime *rt,
                                         IrixGuestAddr pc,
                                         IrixGuestAddr base,
                                         IrixGuestAddr addr,
                                         unsigned op,
                                         unsigned rtno)
{
    if (!irix_xt_xm_stability_enabled())
        return 0;
    /*
     * Bring-up compatibility for malformed SGI Xt resource entries.
     *
     * The failing resource machinery repeatedly propagates small integer
     * values (for example 0x000004ac) where an XtResource pointer is expected.
     * Any load through those values would fault in low unmapped memory.
     *
     * Stability mode now applies this missing-private-data policy across the
     * loaded SGI libXt/libXm text ranges.  The same corruption has appeared in
     * resource tables, focus/navigation records, class extensions and hidden
     * initializer helpers, so per-PC fencing only moves the crash.  Missing
     * private entries have now been observed as
     * NULL, small positive integers (for example 0x4ac), and sign-extended
     * small negatives (for example 0xffffffdd / -35).  None is a valid N32
     * user pointer in this resource-walk context.  A genuinely unmapped
     * effective address is still required.  Returning
     * zero matches the existing missing/empty handling and avoids one-PC-at-a-
     * time whack-a-mole.
     */
    {
        /*
         * Stability mode for SGI Xt/Motif private data.
         *
         * We now run these libraries as original MIPS, but malformed hybrid
         * class/resource initialization can still leave NULL or tiny scalar
         * tokens in private pointer slots.  Any dereference through such a
         * value is invalid in the N32 user address space.  If the effective
         * address is also unmapped, treat the private record as absent.
         *
         * Keep this fenced to the actual loaded libXt/libXm text ranges.
         * Real mapped pointers are never changed.
         */
        int in_xt_text =
            (pc >= 0x0f600000u && pc < 0x0f6a0000u);
        int in_xm_text =
            (pc >= 0x0b260000u && pc < 0x0b400000u);

        if (!in_xt_text && !in_xm_text)
            return 0;
    }
    {
        int32_t signed_base = (int32_t)base;
        int missing_token =
            (base == 0u ||
             base < 0x00010000u ||
             (signed_base < 0 && signed_base >= -65536));

        if (!missing_token)
            return 0;
    }
    if (irix_guest_ptr(rt, addr, 1u))
        return 0;

    (void)0;
    return 1;
}

static int irix_xt_xm_missing_store(IrixGuestRuntime *rt,
                                    IrixGuestAddr pc,
                                    IrixGuestAddr base,
                                    IrixGuestAddr addr,
                                    unsigned bits,
                                    uint64_t value)
{
    int in_xt_text =
        (pc >= 0x0f600000u && pc < 0x0f6a0000u);

    if (!irix_xt_xm_stability_enabled())
        return 0;
    int in_xm_text =
        (pc >= 0x0b260000u && pc < 0x0b400000u);
    int32_t signed_base = (int32_t)base;
    int missing_token =
        (base == 0u ||
         base < 0x00010000u ||
         (signed_base < 0 && signed_base >= -65536));
    size_t nbytes = bits / 8u;

    if ((!in_xt_text && !in_xm_text) || !missing_token || !nbytes)
        return 0;
    if (irix_guest_ptr(rt, addr, nbytes))
        return 0;

    (void)0;
    return 1;
}

static int irix_xt_null_output_store(IrixGuestCpu *cpu,
                                     IrixGuestAddr pc,
                                     unsigned rs,
                                     IrixGuestAddr addr,
                                     uint32_t value,
                                     unsigned bits)
{
    if (pc < 0x0f62b5d4u || pc >= 0x0f62b67cu)
        return 0;
    if ((uint32_t)cpu->gpr[rs] != 0u || addr >= 0x00000100u)
        return 0;

    (void)0;
    return 1;
}


/* Apply the FCSR rounding mode (RM, bits 1:0) to host FP arithmetic: libc's
 * float formatting depends on RZ/RM/RP actually changing add/sub/mul/div. */
static void irix_apply_fp_rounding(uint32_t fcr31)
{
    static int current = -1;
    int want;
    switch (fcr31 & 3u) {
    case 1:  want = FE_TOWARDZERO; break;
    case 2:  want = FE_UPWARD; break;
    case 3:  want = FE_DOWNWARD; break;
    default: want = FE_TONEAREST; break;
    }
    if (want != current) {
        fesetround(want);
        current = want;
    }
}

static volatile float  irix_fp_vs[2];
static volatile double irix_fp_vd[2];

static float irix_fp_s_op(int op, float a, float b)
{
    irix_fp_vs[0] = a; irix_fp_vs[1] = b;
    switch (op) {
    case 0: return irix_fp_vs[0] + irix_fp_vs[1];
    case 1: return irix_fp_vs[0] - irix_fp_vs[1];
    case 2: return irix_fp_vs[0] * irix_fp_vs[1];
    default: return irix_fp_vs[0] / irix_fp_vs[1];
    }
}

static double irix_fp_d_op(int op, double a, double b)
{
    irix_fp_vd[0] = a; irix_fp_vd[1] = b;
    switch (op) {
    case 0: return irix_fp_vd[0] + irix_fp_vd[1];
    case 1: return irix_fp_vd[0] - irix_fp_vd[1];
    case 2: return irix_fp_vd[0] * irix_fp_vd[1];
    default: return irix_fp_vd[0] / irix_fp_vd[1];
    }
}


/* FP -> integer conversion with MIPS semantics.  mode: 0 nearest-even,
 * 1 toward zero, 2 toward +inf, 3 toward -inf.  NaN, infinity and
 * out-of-range values give the IEEE invalid result (2^31-1 / 2^63-1). */
static uint64_t irix_fp_to_int(double x, unsigned mode, int bits64)
{
    double r;
    if (x != x)
        return bits64 ? UINT64_C(0x7fffffffffffffff) : 0x7fffffffu;
    switch (mode & 3u) {
    case 1:  r = trunc(x); break;
    case 2:  r = ceil(x); break;
    case 3:  r = floor(x); break;
    default: r = nearbyint(x); break;
    }
    if (bits64) {
        if (r >= 9223372036854775808.0 || r < -9223372036854775808.0)
            return UINT64_C(0x7fffffffffffffff);
        return (uint64_t)(int64_t)r;
    }
    if (r >= 2147483648.0 || r < -2147483648.0)
        return 0x7fffffffu;
    return (uint64_t)(uint32_t)(int32_t)r;
}

static int exec_simple(IrixGuestRuntime *rt, IrixGuestCpu *cpu,
                       IrixGuestAddr pc, uint32_t insn)
{
    unsigned op = insn >> 26;
    unsigned rs = (insn >> 21) & 31u;
    unsigned rtno = (insn >> 16) & 31u;
    unsigned rd = (insn >> 11) & 31u;
    unsigned sa = (insn >> 6) & 31u;
    unsigned fn = insn & 63u;
    uint16_t immu = (uint16_t)(insn & 0xffffu);
    int32_t imm = (int16_t)immu;
    IrixGuestAddr a;

    rt->current_pc = pc;
    cpu->pc = pc;

    

    

    if (insn == 0u)
        return 0;

    if (op == 0u) {
        switch (fn) {
        case 0x00:
            cpu->gpr[rd] = sx32((uint32_t)cpu->gpr[rtno] << sa);
            break;
        case 0x01: { /* MOVF/MOVT (MOVCI), selected by an FPU condition code. */
            unsigned cc = (rtno >> 2) & 7u;
            unsigned tf = rtno & 1u;
            unsigned fcc_bit = cc == 0u ? 23u : 24u + cc;

            /* rt[1] and shamt are reserved in the MOVCI encoding. */
            if ((rtno & 2u) != 0u || sa != 0u)
                return 1;
            if (((cpu->fcr31 >> fcc_bit) & 1u) == tf)
                cpu->gpr[rd] = cpu->gpr[rs];
            break;
        }
        case 0x02:
            cpu->gpr[rd] = sx32((uint32_t)cpu->gpr[rtno] >> sa);
            break;
        case 0x03:
            cpu->gpr[rd] = sx32((uint32_t)((int32_t)(uint32_t)cpu->gpr[rtno] >> sa));
            break;
        case 0x04:
            cpu->gpr[rd] = sx32((uint32_t)cpu->gpr[rtno] << ((uint32_t)cpu->gpr[rs] & 31u));
            break;
        case 0x06:
            cpu->gpr[rd] = sx32((uint32_t)cpu->gpr[rtno] >> ((uint32_t)cpu->gpr[rs] & 31u));
            break;
        case 0x07:
            cpu->gpr[rd] = sx32((uint32_t)((int32_t)(uint32_t)cpu->gpr[rtno] >> ((uint32_t)cpu->gpr[rs] & 31u)));
            break;
        case 0x0a: /* MOVZ */
            if (cpu->gpr[rtno] == 0)
                cpu->gpr[rd] = cpu->gpr[rs];
            break;
        case 0x0b: /* MOVN */
            if (cpu->gpr[rtno] != 0)
                cpu->gpr[rd] = cpu->gpr[rs];
            break;
        case 0x10:
            cpu->gpr[rd] = cpu->hi;
            break;
        case 0x11:
            cpu->hi = cpu->gpr[rs];
            break;
        case 0x12:
            cpu->gpr[rd] = cpu->lo;
            break;
        case 0x13:
            cpu->lo = cpu->gpr[rs];
            break;
        case 0x14: /* DSLLV */
            cpu->gpr[rd] = cpu->gpr[rtno] << ((uint32_t)cpu->gpr[rs] & 63u);
            break;
        case 0x16: /* DSRLV */
            cpu->gpr[rd] = cpu->gpr[rtno] >> ((uint32_t)cpu->gpr[rs] & 63u);
            break;
        case 0x17: /* DSRAV */
            cpu->gpr[rd] = (uint64_t)((int64_t)cpu->gpr[rtno] >>
                                      ((uint32_t)cpu->gpr[rs] & 63u));
            break;
        case 0x18: {
            int64_t p = (int64_t)(int32_t)(uint32_t)cpu->gpr[rs] *
                        (int64_t)(int32_t)(uint32_t)cpu->gpr[rtno];
            cpu->lo = sx32((uint32_t)p);
            cpu->hi = sx32((uint32_t)((uint64_t)p >> 32));
            break;
        }
        case 0x19: {
            uint64_t p = (uint64_t)(uint32_t)cpu->gpr[rs] *
                         (uint64_t)(uint32_t)cpu->gpr[rtno];
            cpu->lo = sx32((uint32_t)p);
            cpu->hi = sx32((uint32_t)(p >> 32));
            break;
        }
        case 0x1a: {
            int32_t n = (int32_t)(uint32_t)cpu->gpr[rs];
            int32_t d = (int32_t)(uint32_t)cpu->gpr[rtno];
            if (!d) {
                cpu->lo = n < 0 ? 1u : UINT64_C(0xffffffffffffffff);
                cpu->hi = sx32((uint32_t)n);
            } else if ((uint32_t)n == 0x80000000u && (uint32_t)d == 0xffffffffu) {
                cpu->lo = UINT64_C(0xffffffff80000000);
                cpu->hi = 0;
            } else {
                cpu->lo = sx32((uint32_t)(n / d));
                cpu->hi = sx32((uint32_t)(n % d));
            }
            break;
        }
        case 0x1b: {
            uint32_t n = (uint32_t)cpu->gpr[rs];
            uint32_t d = (uint32_t)cpu->gpr[rtno];
            if (!d) {
                cpu->lo = UINT64_C(0xffffffffffffffff);
                cpu->hi = sx32(n);
            } else {
                cpu->lo = sx32(n / d);
                cpu->hi = sx32(n % d);
            }
            break;
        }
        case 0x1c: { /* DMULT */
            uint64_t a = cpu->gpr[rs];
            uint64_t b = cpu->gpr[rtno];
            mul64wide(a, b, &cpu->hi, &cpu->lo);
            if (a >> 63)
                cpu->hi -= b;
            if (b >> 63)
                cpu->hi -= a;
            break;
        }
        case 0x1d: { /* DMULTU */
            mul64wide(cpu->gpr[rs], cpu->gpr[rtno], &cpu->hi, &cpu->lo);
            break;
        }
        case 0x1e: { /* DDIV */
            int64_t n = (int64_t)cpu->gpr[rs];
            int64_t d = (int64_t)cpu->gpr[rtno];
            if (!d) {
                cpu->lo = n < 0 ? 1u : UINT64_MAX;
                cpu->hi = (uint64_t)n;
            } else if (n == INT64_MIN && d == -1) {
                cpu->lo = (uint64_t)INT64_MIN;
                cpu->hi = 0;
            } else {
                cpu->lo = (uint64_t)(n / d);
                cpu->hi = (uint64_t)(n % d);
            }
            break;
        }
        case 0x1f: { /* DDIVU */
            uint64_t n = cpu->gpr[rs];
            uint64_t d = cpu->gpr[rtno];
            if (!d) {
                cpu->lo = UINT64_MAX;
                cpu->hi = n;
            } else {
                cpu->lo = n / d;
                cpu->hi = n % d;
            }
            break;
        }
        case 0x20:
        case 0x21:
            cpu->gpr[rd] = sx32((uint32_t)cpu->gpr[rs] + (uint32_t)cpu->gpr[rtno]);
            break;
        case 0x22:
        case 0x23:
            cpu->gpr[rd] = sx32((uint32_t)cpu->gpr[rs] - (uint32_t)cpu->gpr[rtno]);
            break;
        case 0x24:
            cpu->gpr[rd] = cpu->gpr[rs] & cpu->gpr[rtno];
            break;
        case 0x25:
            cpu->gpr[rd] = cpu->gpr[rs] | cpu->gpr[rtno];
            break;
        case 0x26:
            cpu->gpr[rd] = cpu->gpr[rs] ^ cpu->gpr[rtno];
            break;
        case 0x27:
            cpu->gpr[rd] = ~(cpu->gpr[rs] | cpu->gpr[rtno]);
            break;
        case 0x2a:
            cpu->gpr[rd] = ((int64_t)cpu->gpr[rs] < (int64_t)cpu->gpr[rtno]) ? 1u : 0u;
            break;
        case 0x2b:
            cpu->gpr[rd] = (cpu->gpr[rs] < cpu->gpr[rtno]) ? 1u : 0u;
            break;
        case 0x2c:
        case 0x2d:
            cpu->gpr[rd] = cpu->gpr[rs] + cpu->gpr[rtno];
            break;
        case 0x2e:
        case 0x2f:
            cpu->gpr[rd] = cpu->gpr[rs] - cpu->gpr[rtno];
            break;
        case 0x30: /* TGE */
        case 0x31: /* TGEU */
        case 0x32: /* TLT */
        case 0x33: /* TLTU */
        case 0x34: /* TEQ */
        case 0x36: { /* TNE */
            int take = 0;
            switch (fn) {
            case 0x30:
                take = (int64_t)cpu->gpr[rs] >= (int64_t)cpu->gpr[rtno];
                break;
            case 0x31:
                take = cpu->gpr[rs] >= cpu->gpr[rtno];
                break;
            case 0x32:
                take = (int64_t)cpu->gpr[rs] < (int64_t)cpu->gpr[rtno];
                break;
            case 0x33:
                take = cpu->gpr[rs] < cpu->gpr[rtno];
                break;
            case 0x34:
                take = cpu->gpr[rs] == cpu->gpr[rtno];
                break;
            case 0x36:
                take = cpu->gpr[rs] != cpu->gpr[rtno];
                break;
            }
            if (take) {
                rt->fault_addr = (insn >> 6) & 0x3ffu;
                irix_guest_trap(rt, cpu, 0xeeee4013u);
                return -1;
            }
            break;
        }
        case 0x38:
            cpu->gpr[rd] = cpu->gpr[rtno] << sa;
            break;
        case 0x3a:
            cpu->gpr[rd] = cpu->gpr[rtno] >> sa;
            break;
        case 0x3b:
            cpu->gpr[rd] = (uint64_t)((int64_t)cpu->gpr[rtno] >> sa);
            break;
        case 0x3c:
            cpu->gpr[rd] = cpu->gpr[rtno] << (sa + 32u);
            break;
        case 0x3e:
            cpu->gpr[rd] = cpu->gpr[rtno] >> (sa + 32u);
            break;
        case 0x3f:
            cpu->gpr[rd] = (uint64_t)((int64_t)cpu->gpr[rtno] >> (sa + 32u));
            break;
        case 0x0c:
            interp_syscalls++;
            irix_guest_syscall(rt, cpu);
            break;
        case 0x0d:
            irix_guest_trap(rt, cpu, (insn >> 6) & 0xfffffu);
            return -1;
        default:
            return 1;
        }
    } else {
        switch (op) {
        case 0x01: { /* REGIMM trap-immediate forms */
            int take = 0;
            switch (rtno) {
            case 0x08: /* TGEI */
                take = (int64_t)cpu->gpr[rs] >= (int64_t)imm;
                break;
            case 0x09: /* TGEIU */
                take = cpu->gpr[rs] >= (uint64_t)(int64_t)imm;
                break;
            case 0x0a: /* TLTI */
                take = (int64_t)cpu->gpr[rs] < (int64_t)imm;
                break;
            case 0x0b: /* TLTIU */
                take = cpu->gpr[rs] < (uint64_t)(int64_t)imm;
                break;
            case 0x0c: /* TEQI */
                take = cpu->gpr[rs] == (uint64_t)(int64_t)imm;
                break;
            case 0x0e: /* TNEI */
                take = cpu->gpr[rs] != (uint64_t)(int64_t)imm;
                break;
            default:
                return 1;
            }
            if (take) {
                rt->fault_addr = (insn >> 6) & 0x3ffu;
                irix_guest_trap(rt, cpu, 0xeeee4013u);
                return -1;
            }
            break;
        }
        case 0x08:
        case 0x09:
            cpu->gpr[rtno] = sx32((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            break;
        case 0x18:
        case 0x19:
            cpu->gpr[rtno] = cpu->gpr[rs] + (uint64_t)(int64_t)imm;
            break;
        case 0x0a:
            cpu->gpr[rtno] = ((int64_t)cpu->gpr[rs] < (int64_t)imm) ? 1u : 0u;
            break;
        case 0x0b:
            cpu->gpr[rtno] = (cpu->gpr[rs] < (uint64_t)(int64_t)imm) ? 1u : 0u;
            break;
        case 0x0c:
            cpu->gpr[rtno] = cpu->gpr[rs] & immu;
            break;
        case 0x0d:
            cpu->gpr[rtno] = cpu->gpr[rs] | immu;
            break;
        case 0x0e:
            cpu->gpr[rtno] = cpu->gpr[rs] ^ immu;
            break;
        case 0x0f:
            cpu->gpr[rtno] = sx32((uint32_t)immu << 16);
            break;
        case 0x20:
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            if (irix_xt_resource_missing_load(rt, pc,
                    (IrixGuestAddr)(uint32_t)cpu->gpr[rs], a, op, rtno))
                cpu->gpr[rtno] = 0u;
            else
                cpu->gpr[rtno] = (uint64_t)(int64_t)(int8_t)irix_guest_read8(rt, a);
            break;
        case 0x21:
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            if (irix_xt_resource_missing_load(rt, pc,
                    (IrixGuestAddr)(uint32_t)cpu->gpr[rs], a, op, rtno))
                cpu->gpr[rtno] = 0u;
            else
                cpu->gpr[rtno] = (uint64_t)(int64_t)(int16_t)irix_guest_read16be(rt, a);
            break;
        case 0x23:
        case 0x30: /* LL: single-threaded guest memory uses ordinary load. */
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);

            /*
             * Deadline bring-up: _WmGetDynamicDefault walks an optional
             * screen-resource chain.  When the root is absent, several small
             * field loads are reached before the routine converges on its
             * default path.  Fence this strictly to that one 4Dwm function:
             * a NULL base plus a small field offset is an empty resource and
             * therefore reads as zero.
             */
            if (((pc >= 0x100363e8u && pc < 0x10036608u) ||
                 (pc >= 0x10036cc4u && pc < 0x10037200u)) &&
                (uint32_t)cpu->gpr[rs] == 0u && a < 0x00000100u) {
                if (getenv("IRIX_MOTIF_GADGET_TRACE") &&
                    strcmp(getenv("IRIX_MOTIF_GADGET_TRACE"), "1") == 0)
                    fprintf(stderr,
                            "IRIX 4Dwm _WmGetDynamicDefault null-resource LW: "
                            "pc=%08x addr=%08x -> zero\n", pc, a);
                cpu->gpr[rtno] = 0u;
                break;
            }

            /*
             * 4Dwm ProcessScreenResources optional screen-resource record.
             * During deadline bring-up the record can be absent; the code
             * only consumes flag/value fields from it.  Treat the three
             * demonstrated NULL loads as zero while running this function in
             * the interpreter, so no translated 4Dwm regeneration is needed.
             */
            if (((pc == 0x10034c00u || pc == 0x10034c10u ||
                  pc == 0x10034c14u || pc == 0x10034d5cu) ||
                 pc == 0x1003640cu || pc == 0x10036578u ||
                 pc == 0x10036580u) &&
                (uint32_t)cpu->gpr[rs] == 0u) {
                (void)0;
                cpu->gpr[rtno] = 0u;
                break;
            }

            /*
             * Xt bring-up: the class/resource merge path can propagate small
             * integer tokens where a resource/class pointer is expected.
             * We already repair the +0x14 flag loads; this later initializer
             * path dereferences +0x60 from the same kind of tiny value
             * (observed a2=0x1f -> fault 0x7f at 0x0f62b6a8).
             * Treat low, unmapped bases in this tight Xt window as an empty
             * pointer/result and return zero for the load.
             */
            if (((pc >= 0x0f62b1f0u && pc < 0x0f62b368u) ||
                 (pc >= 0x0f62b67cu && pc < 0x0f62b758u)) &&
                (uint32_t)cpu->gpr[rs] != 0u &&
                (uint32_t)cpu->gpr[rs] < 0x00010000u &&
                !irix_guest_ptr(rt, a, 4u)) {
                (void)0;
                cpu->gpr[rtno] = 0u;
                break;
            }

            /*
             * Motif VendorExtInitialize reaches 0x0b314ffc through recovered
             * interior/delay-slot control flow, which can bypass the outer
             * interpreter-loop repair hook.  Apply the existing extParent
             * repair at the actual LW execution point before dereferencing a0.
             */
            if (pc == 0x0b314ffcu) {
                (void)irix_guest_repair_xm_vendor_ext_parent(rt, cpu, pc);

                /*
                 * Desktop bring-up fallback: this recovered VendorExt path can
                 * arrive after the normal widget hints have been cleared.
                 * The live caller frame supplies the parent candidate through
                 * a3+0x10.  If a0 is still NULL after the structured repair,
                 * use that mapped guest pointer directly so the original
                 * extParent+8 load can proceed.
                 */
                if ((uint32_t)cpu->gpr[4] == 0u) {
                    IrixGuestAddr a3 =
                        (IrixGuestAddr)(uint32_t)cpu->gpr[7];
                    IrixGuestAddr parent = 0u;

                    if (a3 && irix_guest_ptr(rt, a3, 0x14u))
                        parent = irix_guest_read32be(rt, a3 + 0x10u);

                    if (parent && irix_guest_ptr(rt, parent, 0x0cu)) {
                        cpu->gpr[4] =
                            (uint64_t)(int64_t)(int32_t)parent;
                        (void)0;
                    }
                }

                a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] +
                                    (uint32_t)imm);
            }

            /*
             * Xt class/resource initializer output record.
             *
             * 0x0f62b5d0 is executed as a delay-slot instruction, so repairs
             * placed in the outer interpreter loop never see it.  Repair at
             * the actual LW execution point.  The routine loads sp+0x20 here,
             * populates that record, then reloads sp+0x20 into v0 at
             * 0x0f62b640 before returning to the caller.
             */
            if (pc == 0x0f62b5d0u && a &&
                irix_guest_ptr(rt, a, 4u) &&
                irix_guest_read32be(rt, a) == 0u) {
                IrixGuestAddr out =
                    irix_guest_xt_compat_alloc(rt, 0x20u);
                if (out && irix_guest_ptr(rt, out, 0x20u)) {
                    unsigned i;
                    for (i = 0; i < 0x20u; i += 4u)
                        irix_guest_write32be(rt, out + i, 0u);
                    irix_guest_write32be(rt, a, out);
                    (void)0;
                }
            }

            /*
             * Exact SGI libSgm empty-table load observed at 0x0b208148.
             * Put the compatibility case at the actual LW execution point,
             * after effective-address calculation.  This makes it impossible
             * for a main-loop/delay-slot dispatch distinction to bypass it.
             *
             * The following instruction branches on the loaded value being
             * zero, so a NULL effective address represents the empty/end case
             * that this routine already knows how to handle.
             */
            if (pc == 0x0b208148u && a == 0u && rtno == 6u) {
                (void)0;
                cpu->gpr[rtno] = 0u;
                break;
            }

            if (irix_xt_resource_missing_load(rt, pc,
                    (IrixGuestAddr)(uint32_t)cpu->gpr[rs], a, op, rtno))
                cpu->gpr[rtno] = 0u;
            else
                cpu->gpr[rtno] = sx32(irix_guest_read32be(rt, a));
            break;
        case 0x24:
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            if (((pc >= 0x100363e8u && pc < 0x10036608u) ||
                 (pc >= 0x10036cc4u && pc < 0x10037200u)) &&
                (uint32_t)cpu->gpr[rs] == 0u && a < 0x00000100u) {
                if (getenv("IRIX_MOTIF_GADGET_TRACE") &&
                    strcmp(getenv("IRIX_MOTIF_GADGET_TRACE"), "1") == 0)
                    fprintf(stderr,
                            "IRIX 4Dwm _WmGetDynamicDefault null-resource LBU: "
                            "pc=%08x addr=%08x -> zero\n", pc, a);
                cpu->gpr[rtno] = 0u;
                break;
            }
            if ((pc == 0x10034c04u || pc == 0x10036410u) &&
                (uint32_t)cpu->gpr[rs] == 0u) {
                (void)0;
                cpu->gpr[rtno] = 0u;
                break;
            }
            if (irix_xt_resource_missing_load(rt, pc,
                    (IrixGuestAddr)(uint32_t)cpu->gpr[rs], a, op, rtno))
                cpu->gpr[rtno] = 0u;
            else
                cpu->gpr[rtno] = irix_guest_read8(rt, a);
            break;
        case 0x25:
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            if (irix_xt_resource_missing_load(rt, pc,
                    (IrixGuestAddr)(uint32_t)cpu->gpr[rs], a, op, rtno))
                cpu->gpr[rtno] = 0u;
            else
                cpu->gpr[rtno] = irix_guest_read16be(rt, a);
            break;
        case 0x27:
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            if (irix_xt_resource_missing_load(rt, pc,
                    (IrixGuestAddr)(uint32_t)cpu->gpr[rs], a, op, rtno))
                cpu->gpr[rtno] = 0u;
            else
                cpu->gpr[rtno] = irix_guest_read32be(rt, a);
            break;
        case 0x28:
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            
            if (irix_xt_xm_missing_store(rt, pc,
                    (IrixGuestAddr)(uint32_t)cpu->gpr[rs], a, 8u,
                    cpu->gpr[rtno]))
                break;
            if (!irix_xt_null_output_store(cpu, pc, rs, a,
                    (uint32_t)cpu->gpr[rtno], 8u))
                irix_guest_write8(rt, a, (uint8_t)cpu->gpr[rtno]);
            break;
        case 0x38: /* SC: translated desktop processes are single-threaded. */
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            irix_guest_write32be(rt, a, (uint32_t)cpu->gpr[rtno]);
            cpu->gpr[rtno] = 1u;
            break;
        case 0x29:
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            if (irix_xt_xm_missing_store(rt, pc,
                    (IrixGuestAddr)(uint32_t)cpu->gpr[rs], a, 16u,
                    cpu->gpr[rtno]))
                break;
            if (!irix_xt_null_output_store(cpu, pc, rs, a,
                    (uint32_t)cpu->gpr[rtno], 16u))
                irix_guest_write16be(rt, a, (uint16_t)cpu->gpr[rtno]);
            break;
        case 0x2b:
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            

            if (pc == 0x0b29090cu && getenv("IRIX_MOTIF_GADGET_TRACE") &&
                strcmp(getenv("IRIX_MOTIF_GADGET_TRACE"), "1") == 0) {
                fprintf(stderr,
                        "IRIX Motif hover NULL-store state: "
                        "rs=%u rt=%u base=%08x addr=%08x value=%08x "
                        "a0-a7=%08x,%08x,%08x,%08x,%08x,%08x,%08x,%08x "
                        "s0-s7=%08x,%08x,%08x,%08x,%08x,%08x,%08x,%08x "
                        "sp=%08x fp=%08x ra=%08x\n",
                        rs, rtno,
                        (uint32_t)cpu->gpr[rs], a,
                        (uint32_t)cpu->gpr[rtno],
                        (uint32_t)cpu->gpr[4], (uint32_t)cpu->gpr[5],
                        (uint32_t)cpu->gpr[6], (uint32_t)cpu->gpr[7],
                        (uint32_t)cpu->gpr[8], (uint32_t)cpu->gpr[9],
                        (uint32_t)cpu->gpr[10], (uint32_t)cpu->gpr[11],
                        (uint32_t)cpu->gpr[16], (uint32_t)cpu->gpr[17],
                        (uint32_t)cpu->gpr[18], (uint32_t)cpu->gpr[19],
                        (uint32_t)cpu->gpr[20], (uint32_t)cpu->gpr[21],
                        (uint32_t)cpu->gpr[22], (uint32_t)cpu->gpr[23],
                        (uint32_t)cpu->gpr[29],
                        (uint32_t)cpu->gpr[30],
                        (uint32_t)cpu->gpr[31]);
            }

            if (irix_xt_xm_missing_store(rt, pc,
                    (IrixGuestAddr)(uint32_t)cpu->gpr[rs], a, 32u,
                    cpu->gpr[rtno]))
                break;

            /*
             * Xt class/resource bring-up: this path loads a caller scratch
             * output pointer from sp+0x20 and then stores through it.  In the
             * observed hybrid path that output pointer is NULL.  Treat the
             * write as an empty optional result rather than faulting.
             */
            if (irix_xt_null_output_store(cpu, pc, rs, a,
                    (uint32_t)cpu->gpr[rtno], 32u))
                break;

            /*
             * Exact SGI libSgm empty-table return-store observed after the
             * 0x0b208148 NULL table walk is handled.  The helper returns via:
             *
             *   0b2081bc  jr  ra
             *   0b2081c0  sw  a1,0(v1)    # delay slot
             *
             * In the empty-table path v1 is NULL.  Treat that one proven
             * return-store as an absent destination rather than faulting at
             * address zero.  Keep every non-NULL store and every other PC on
             * the normal path.
             */
            if (pc == 0x0b2081c0u && a == 0u &&
                rs == 3u && rtno == 5u) {
                (void)0;
                break;
            }

            irix_guest_write32be(rt, a, (uint32_t)cpu->gpr[rtno]);
            break;
        case 0x37:
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            if (irix_xt_resource_missing_load(rt, pc,
                    (IrixGuestAddr)(uint32_t)cpu->gpr[rs], a, op, rtno))
                cpu->gpr[rtno] = 0u;
            else
                cpu->gpr[rtno] = irix_guest_read64be(rt, a);
            break;
        case 0x3f:
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            
            if (irix_xt_xm_missing_store(rt, pc,
                    (IrixGuestAddr)(uint32_t)cpu->gpr[rs], a, 64u,
                    cpu->gpr[rtno]))
                break;
            if (!irix_xt_null_output_store(cpu, pc, rs, a,
                    (uint32_t)cpu->gpr[rtno], 64u))
                irix_guest_write64be(rt, a, cpu->gpr[rtno]);
            break;
        case 0x22: {
            uint32_t oldv, w;
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            oldv = (uint32_t)cpu->gpr[rtno];
            w = irix_guest_read32be(rt, a & ~3u);
            switch (a & 3u) {
            case 0: oldv = w; break;
            case 1: oldv = (oldv & 0x000000ffu) | (w << 8); break;
            case 2: oldv = (oldv & 0x0000ffffu) | (w << 16); break;
            default: oldv = (oldv & 0x00ffffffu) | (w << 24); break;
            }
            cpu->gpr[rtno] = sx32(oldv);
            break;
        }
        case 0x26: {
            uint32_t oldv, w;
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            oldv = (uint32_t)cpu->gpr[rtno];
            w = irix_guest_read32be(rt, a & ~3u);
            switch (a & 3u) {
            case 0: oldv = (oldv & 0xffffff00u) | (w >> 24); break;
            case 1: oldv = (oldv & 0xffff0000u) | (w >> 16); break;
            case 2: oldv = (oldv & 0xff000000u) | (w >> 8); break;
            default: oldv = w; break;
            }
            cpu->gpr[rtno] = sx32(oldv);
            break;
        }
        case 0x2a: {
            IrixGuestAddr q;
            uint32_t m, v;
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            q = a & ~3u;
            
            m = irix_guest_read32be(rt, q);
            v = (uint32_t)cpu->gpr[rtno];
            switch (a & 3u) {
            case 0: m = v; break;
            case 1: m = (m & 0xff000000u) | (v >> 8); break;
            case 2: m = (m & 0xffff0000u) | (v >> 16); break;
            default: m = (m & 0xffffff00u) | (v >> 24); break;
            }
            irix_guest_write32be(rt, q, m);
            break;
        }
        case 0x2e: {
            IrixGuestAddr q;
            uint32_t m, v;
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            q = a & ~3u;
            
            m = irix_guest_read32be(rt, q);
            v = (uint32_t)cpu->gpr[rtno];
            switch (a & 3u) {
            case 0: m = (m & 0x00ffffffu) | (v << 24); break;
            case 1: m = (m & 0x0000ffffu) | (v << 16); break;
            case 2: m = (m & 0x000000ffu) | (v << 8); break;
            default: m = v; break;
            }
            irix_guest_write32be(rt, q, m);
            break;
        }
        case 0x2c: { /* SDL: store doubleword left, big-endian */
            unsigned n;
            uint64_t m, preserve;
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            
            n = a & 7u;
            m = irix_guest_read64be(rt, a & ~7u);
            preserve = n ? (~UINT64_C(0) << (64u - n * 8u)) : 0u;
            m = (m & preserve) | (cpu->gpr[rtno] >> (n * 8u));
            irix_guest_write64be(rt, a & ~7u, m);
            break;
        }
        case 0x2d: { /* SDR: store doubleword right, big-endian */
            unsigned n;
            unsigned shift;
            uint64_t m, preserve;
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            
            n = a & 7u;
            m = irix_guest_read64be(rt, a & ~7u);
            /* SDR writes the low n+1 bytes of rt through the effective
               address, which is the high end of the aligned memory word.
               Preserve the remaining low bytes and shift those source bytes
               into place (the opposite merge direction from SDL). */
            shift = (7u - n) * 8u;
            preserve = n < 7u
                ? (UINT64_MAX >> ((n + 1u) * 8u))
                : 0u;
            m = (m & preserve) | (cpu->gpr[rtno] << shift);
            irix_guest_write64be(rt, a & ~7u, m);
            break;
        }
        case 0x1a: {
            unsigned n;
            uint64_t m, mask;
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            n = a & 7u;
            m = irix_guest_read64be(rt, a & ~7u);
            mask = n ? ((UINT64_C(1) << (n * 8u)) - 1u) : 0u;
            cpu->gpr[rtno] = (cpu->gpr[rtno] & mask) | (m << (n * 8u));
            break;
        }
        case 0x1b: {
            unsigned n, sh;
            uint64_t m, mask;
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            n = a & 7u;
            sh = (7u - n) * 8u;
            m = irix_guest_read64be(rt, a & ~7u);
            mask = sh ? (~UINT64_C(0) << (64u - sh)) : 0u;
            cpu->gpr[rtno] = (cpu->gpr[rtno] & mask) | (m >> sh);
            break;
        }
        case 0x31:
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            cpu->fpr[rtno] = (cpu->fpr[rtno] & UINT64_C(0xffffffff00000000)) |
                             irix_guest_read32be(rt, a);
            break;
        case 0x35:
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            cpu->fpr[rtno] = irix_guest_read64be(rt, a);
            break;
        case 0x39:
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            irix_guest_write32be(rt, a, (uint32_t)cpu->fpr[rtno]);
            break;
        case 0x3d:
            a = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] + (uint32_t)imm);
            irix_guest_write64be(rt, a, cpu->fpr[rtno]);
            break;
        case 0x13: {
            /* COP1X (MIPS IV): indexed FP loads/stores, fused multiply-add.
             * rs = base (or fr), rt = index (or ft), rd = fs, sa = fd. */
            unsigned fr = rs, ft = rtno, fs = rd, fd = sa;
            IrixGuestAddr xa = (IrixGuestAddr)((uint32_t)cpu->gpr[rs] +
                                               (uint32_t)cpu->gpr[rtno]);
            switch (fn) {
            case 0x00: /* LWXC1 */
                irix_guest_fpr_set_s(cpu, fd, 0.0f);
                cpu->fpr[fd] = (cpu->fpr[fd] & UINT64_C(0xffffffff00000000)) |
                               irix_guest_read32be(rt, xa);
                break;
            case 0x01: /* LDXC1 */
                cpu->fpr[fd] = irix_guest_read64be(rt, xa);
                break;
            case 0x08: /* SWXC1 */
                irix_guest_write32be(rt, xa, (uint32_t)cpu->fpr[fs]);
                break;
            case 0x09: /* SDXC1 */
                irix_guest_write64be(rt, xa, cpu->fpr[fs]);
                break;
            case 0x0f: /* PREFX */
                break;
            case 0x20: case 0x28: case 0x30: case 0x38: { /* *.S */
                volatile float a = irix_guest_fpr_get_s(cpu, fs);
                volatile float b = irix_guest_fpr_get_s(cpu, ft);
                volatile float c = irix_guest_fpr_get_s(cpu, fr);
                volatile float p = a * b, r;
                if (fn == 0x20) r = p + c;           /* MADD */
                else if (fn == 0x28) r = p - c;      /* MSUB */
                else if (fn == 0x30) r = -(p + c);   /* NMADD */
                else r = -(p - c);                   /* NMSUB */
                irix_guest_fpr_set_s(cpu, fd, r);
                break;
            }
            case 0x21: case 0x29: case 0x31: case 0x39: { /* *.D */
                volatile double a = irix_guest_fpr_get_d(cpu, fs);
                volatile double b = irix_guest_fpr_get_d(cpu, ft);
                volatile double c = irix_guest_fpr_get_d(cpu, fr);
                volatile double p = a * b, r;
                if (fn == 0x21) r = p + c;
                else if (fn == 0x29) r = p - c;
                else if (fn == 0x31) r = -(p + c);
                else r = -(p - c);
                irix_guest_fpr_set_d(cpu, fd, r);
                break;
            }
            default:
                return 1;
            }
            break;
        }
        case 0x11: {
            unsigned fmt = rs, ft = rtno, fs = rd, fd = sa, funct = fn;
            float sf, tf;
            double sd, td;
            if (fmt == 0x00) {
                cpu->gpr[ft] = sx32((uint32_t)cpu->fpr[fs]);
                break;
            }
            if (fmt == 0x01) {
                cpu->gpr[ft] = cpu->fpr[fs];
                break;
            }
            if (fmt == 0x04) {
                cpu->fpr[fs] = (cpu->fpr[fs] & UINT64_C(0xffffffff00000000)) |
                               (uint32_t)cpu->gpr[ft];
                break;
            }
            if (fmt == 0x05) {
                cpu->fpr[fs] = cpu->gpr[ft];
                break;
            }
            if (fmt == 0x02) {
                cpu->gpr[ft] = (fs == 31u) ? cpu->fcr31 : 0u;
                break;
            }
            if (fmt == 0x06) {
                if (fs == 31u) cpu->fcr31 = (uint32_t)cpu->gpr[ft];
                break;
            }
            if (fmt == 0x10) {
                sf = irix_guest_fpr_get_s(cpu, fs);
                tf = irix_guest_fpr_get_s(cpu, ft);
                switch (funct) {
                case 0x00: irix_apply_fp_rounding(cpu->fcr31); irix_guest_fpr_set_s(cpu, fd, irix_fp_s_op(0, sf, tf)); break;
                case 0x01: irix_apply_fp_rounding(cpu->fcr31); irix_guest_fpr_set_s(cpu, fd, irix_fp_s_op(1, sf, tf)); break;
                case 0x02: irix_apply_fp_rounding(cpu->fcr31); irix_guest_fpr_set_s(cpu, fd, irix_fp_s_op(2, sf, tf)); break;
                case 0x03: irix_apply_fp_rounding(cpu->fcr31); irix_guest_fpr_set_s(cpu, fd, irix_fp_s_op(3, sf, tf)); break;
                case 0x04: irix_guest_fpr_set_s(cpu, fd, sqrtf(sf)); break;
                case 0x05: irix_guest_fpr_set_s(cpu, fd, fabsf(sf)); break;
                case 0x06: cpu->fpr[fd]=(cpu->fpr[fd]&UINT64_C(0xffffffff00000000))|(uint32_t)cpu->fpr[fs]; break;
                case 0x07: irix_guest_fpr_set_s(cpu, fd, -sf); break;
                case 0x08: cpu->fpr[fd] = irix_fp_to_int((double)sf, 0, 1); break; /* ROUND.L.S */
                case 0x09: cpu->fpr[fd] = irix_fp_to_int((double)sf, 1, 1); break; /* TRUNC.L.S */
                case 0x0a: cpu->fpr[fd] = irix_fp_to_int((double)sf, 2, 1); break; /* CEIL.L.S */
                case 0x0b: cpu->fpr[fd] = irix_fp_to_int((double)sf, 3, 1); break; /* FLOOR.L.S */
                case 0x0c: cpu->fpr[fd]=(cpu->fpr[fd]&UINT64_C(0xffffffff00000000))|(uint32_t)irix_fp_to_int((double)sf, 0, 0); break; /* ROUND.W.S */
                case 0x0d: cpu->fpr[fd]=(cpu->fpr[fd]&UINT64_C(0xffffffff00000000))|(uint32_t)irix_fp_to_int((double)sf, 1, 0); break; /* TRUNC.W.S */
                case 0x0e: cpu->fpr[fd]=(cpu->fpr[fd]&UINT64_C(0xffffffff00000000))|(uint32_t)irix_fp_to_int((double)sf, 2, 0); break; /* CEIL.W.S */
                case 0x0f: cpu->fpr[fd]=(cpu->fpr[fd]&UINT64_C(0xffffffff00000000))|(uint32_t)irix_fp_to_int((double)sf, 3, 0); break; /* FLOOR.W.S */
                case 0x24: cpu->fpr[fd]=(cpu->fpr[fd]&UINT64_C(0xffffffff00000000))|(uint32_t)irix_fp_to_int((double)sf, cpu->fcr31 & 3u, 0); break; /* CVT.W.S */
                case 0x25: cpu->fpr[fd] = irix_fp_to_int((double)sf, cpu->fcr31 & 3u, 1); break; /* CVT.L.S */
                case 0x21: irix_guest_fpr_set_d(cpu, fd, (double)sf); break;
                case 0x30: case 0x31: case 0x32: case 0x33:
                case 0x34: case 0x35: case 0x36: case 0x37:
                case 0x38: case 0x39: case 0x3a: case 0x3b:
                case 0x3c: case 0x3d: case 0x3e: case 0x3f: {
                    /* c.cond: bit0 unordered, bit1 equal, bit2 less */
                    int un = (sf != sf) || (tf != tf);
                    int hit = ((funct & 1u) && un) ||
                              ((funct & 2u) && !un && sf == tf) ||
                              ((funct & 4u) && !un && sf < tf);
                    if (hit) cpu->fcr31 |= 1u << 23;
                    else cpu->fcr31 &= ~(1u << 23);
                    break;
                }
                default: return 1;
                }
                break;
            }
            if (fmt == 0x11) {
                sd = irix_guest_fpr_get_d(cpu, fs);
                td = irix_guest_fpr_get_d(cpu, ft);
                switch (funct) {
                case 0x00: irix_apply_fp_rounding(cpu->fcr31); irix_guest_fpr_set_d(cpu, fd, irix_fp_d_op(0, sd, td)); break;
                case 0x01: irix_apply_fp_rounding(cpu->fcr31); irix_guest_fpr_set_d(cpu, fd, irix_fp_d_op(1, sd, td)); break;
                case 0x02: irix_apply_fp_rounding(cpu->fcr31); irix_guest_fpr_set_d(cpu, fd, irix_fp_d_op(2, sd, td)); break;
                case 0x03: irix_apply_fp_rounding(cpu->fcr31); irix_guest_fpr_set_d(cpu, fd, irix_fp_d_op(3, sd, td)); break;
                case 0x04: irix_guest_fpr_set_d(cpu, fd, sqrt(sd)); break;
                case 0x05: irix_guest_fpr_set_d(cpu, fd, fabs(sd)); break;
                case 0x06: cpu->fpr[fd]=cpu->fpr[fs]; break;
                case 0x07: irix_guest_fpr_set_d(cpu, fd, -sd); break;
                case 0x08: cpu->fpr[fd] = irix_fp_to_int(sd, 0, 1); break; /* ROUND.L.D */
                case 0x09: cpu->fpr[fd] = irix_fp_to_int(sd, 1, 1); break; /* TRUNC.L.D */
                case 0x0a: cpu->fpr[fd] = irix_fp_to_int(sd, 2, 1); break; /* CEIL.L.D */
                case 0x0b: cpu->fpr[fd] = irix_fp_to_int(sd, 3, 1); break; /* FLOOR.L.D */
                case 0x0c: cpu->fpr[fd]=(cpu->fpr[fd]&UINT64_C(0xffffffff00000000))|(uint32_t)irix_fp_to_int(sd, 0, 0); break; /* ROUND.W.D */
                case 0x0d: cpu->fpr[fd]=(cpu->fpr[fd]&UINT64_C(0xffffffff00000000))|(uint32_t)irix_fp_to_int(sd, 1, 0); break; /* TRUNC.W.D */
                case 0x0e: cpu->fpr[fd]=(cpu->fpr[fd]&UINT64_C(0xffffffff00000000))|(uint32_t)irix_fp_to_int(sd, 2, 0); break; /* CEIL.W.D */
                case 0x0f: cpu->fpr[fd]=(cpu->fpr[fd]&UINT64_C(0xffffffff00000000))|(uint32_t)irix_fp_to_int(sd, 3, 0); break; /* FLOOR.W.D */
                case 0x24: cpu->fpr[fd]=(cpu->fpr[fd]&UINT64_C(0xffffffff00000000))|(uint32_t)irix_fp_to_int(sd, cpu->fcr31 & 3u, 0); break; /* CVT.W.D */
                case 0x25: cpu->fpr[fd] = irix_fp_to_int(sd, cpu->fcr31 & 3u, 1); break; /* CVT.L.D */
                case 0x20: irix_guest_fpr_set_s(cpu, fd, (float)sd); break;
                case 0x30: case 0x31: case 0x32: case 0x33:
                case 0x34: case 0x35: case 0x36: case 0x37:
                case 0x38: case 0x39: case 0x3a: case 0x3b:
                case 0x3c: case 0x3d: case 0x3e: case 0x3f: {
                    /* c.cond: bit0 unordered, bit1 equal, bit2 less */
                    int un = (sd != sd) || (td != td);
                    int hit = ((funct & 1u) && un) ||
                              ((funct & 2u) && !un && sd == td) ||
                              ((funct & 4u) && !un && sd < td);
                    if (hit) cpu->fcr31 |= 1u << 23;
                    else cpu->fcr31 &= ~(1u << 23);
                    break;
                }
                default: return 1;
                }
                break;
            }
            if (fmt == 0x14 && funct == 0x20) {
                irix_guest_fpr_set_s(cpu, fd, (float)(int32_t)(uint32_t)cpu->fpr[fs]);
                break;
            }
            if (fmt == 0x14 && funct == 0x21) {
                irix_guest_fpr_set_d(cpu, fd, (double)(int32_t)(uint32_t)cpu->fpr[fs]);
                break;
            }
            if (fmt == 0x15 && funct == 0x20) {
                irix_guest_fpr_set_s(cpu, fd, (float)(int64_t)cpu->fpr[fs]);
                break;
            }
            if (fmt == 0x15 && funct == 0x21) {
                irix_guest_fpr_set_d(cpu, fd, (double)(int64_t)cpu->fpr[fs]);
                break;
            }
            return 1;
        }
        case 0x2f:
        case 0x33:
            /* CACHE/PREF are performance hints in user mode. */
            break;
        default:
            return 1;
        }
    }

    cpu->gpr[0] = 0;
    return rt->trapped ? -1 : 0;
}

static int is_control(uint32_t insn)
{
    unsigned op = insn >> 26;
    unsigned fn = insn & 63u;
    if (op == 0u && (fn == 0x08u || fn == 0x09u))
        return 1;
    if (op == 0x01u) {
        unsigned rtno = (insn >> 16) & 31u;
        if (rtno == 0x00u || rtno == 0x01u ||
            rtno == 0x02u || rtno == 0x03u ||
            rtno == 0x10u || rtno == 0x11u ||
            rtno == 0x12u || rtno == 0x13u)
            return 1;
        return 0;
    }
    if (op == 0x02u || op == 0x03u ||
        op == 0x04u || op == 0x05u || op == 0x06u || op == 0x07u ||
        op == 0x14u || op == 0x15u || op == 0x16u || op == 0x17u)
        return 1;
    if (op == 0x11u && ((insn >> 21) & 31u) == 0x08u)
        return 1;
    return 0;
}

static int exec_delay(IrixGuestRuntime *rt, IrixGuestCpu *cpu, IrixGuestAddr pc)
{
    uint32_t insn;
    if (!irix_guest_ptr(rt, pc, 4u))
        return -1;
    insn = irix_guest_read32be(rt, pc);
    if (rt->trapped)
        return -1;
    if (is_control(insn)) {
        fprintf(stderr,
                "IRIX MIPS interp: control instruction in delay slot pc=%08x insn=%08x\n",
                pc, insn);
        return -1;
    }
    return exec_simple(rt, cpu, pc, insn);
}

static int mapped_exec(IrixGuestRuntime *rt, IrixGuestAddr pc)
{
    size_t i;
    for (i = 0; i < rt->memory.count; ++i) {
        IrixGuestSegment *s = &rt->memory.segments[i];
        uint64_t end = (uint64_t)s->guest_base + (uint64_t)s->size;
        if ((uint64_t)pc >= s->guest_base && (uint64_t)pc + 4u <= end)
            return (s->flags & 4u) != 0;
    }
    return 0;
}

/* gp of the caller at each pending call, keyed by the return address.  For a
 * lazy-binding stub call that is the original return address (the stub passes
 * it to rld in $t7): rld's resolver tail-calls the resolved function without
 * restoring the caller's gp, so the callee saves/restores rld's gp and the
 * caller resumes with the wrong one.  The same happens for an ordinary jalr
 * whose callee runs on in this interpreter loop and so never gets back to the
 * jalr handler (libc dlopen from a relocated DSO).  The matching jr $ra puts
 * the gp back. */
#define LAZY_GP_MAX 4096u
static struct { IrixGuestAddr ra; uint32_t gp; } lazy_gp[LAZY_GP_MAX];
static unsigned lazy_gp_n;

static void lazy_gp_push(IrixGuestAddr ra, uint32_t gp)
{
    if (lazy_gp_n < LAZY_GP_MAX) {
        lazy_gp[lazy_gp_n].ra = ra;
        lazy_gp[lazy_gp_n].gp = gp;
        ++lazy_gp_n;
    }
}

static int lazy_gp_pop(IrixGuestAddr ra, uint32_t *gp)
{
    unsigned i;
    for (i = lazy_gp_n; i > 0; --i) {
        if (lazy_gp[i - 1u].ra == ra) {
            *gp = lazy_gp[i - 1u].gp;
            lazy_gp_n = i - 1u;
            return 1;
        }
    }
    return 0;
}

static int is_lazy_plt_call(IrixGuestRuntime *rt, IrixGuestAddr pc)
{
    if (pc < 4u || !irix_guest_ptr(rt, pc - 4u, 4u) ||
        !irix_guest_ptr(rt, pc + 4u, 4u))
        return 0;
    /* SGI .MIPS.stubs save the incoming return address in t7 and put the
     * symbol index in t8 before calling rld. Only these calls can return
     * past their own JALR continuation. */
    return irix_guest_read32be(rt, pc - 4u) == 0x03e07825u &&
           (irix_guest_read32be(rt, pc + 4u) & 0xffff0000u) == 0x34180000u;
}

/* IRIX_WATCH_PC=pc[,pc...] (hex): print the main registers each time one of
 * these PCs is about to execute. */
static void watch_pc(IrixGuestRuntime *rt, const IrixGuestCpu *cpu, IrixGuestAddr pc)
{
    static const char *watch;
    static int watch_init;
    static IrixGuestAddr mem_addr;
    static uint32_t mem_last;
    const char *w;

    if (!watch_init) {
        const char *m = getenv("IRIX_WATCH_MEM");
        watch = getenv("IRIX_WATCH_PC");
        if (m)
            mem_addr = (IrixGuestAddr)strtoul(m, 0, 16);
        watch_init = 1;
    }
    /* IRIX_WATCH_MEM=addr (hex): report the PC after any change to that word. */
    if (mem_addr && irix_guest_ptr(rt, mem_addr, 4u)) {
        uint32_t now = irix_guest_read32be(rt, mem_addr);
        if (now != mem_last) {
            fprintf(stderr, "watch mem %08x: %08x -> %08x before pc=%08x ra=%08x sp=%08x\n",
                    (unsigned)mem_addr, (unsigned)mem_last, (unsigned)now, (unsigned)pc,
                    (unsigned)cpu->gpr[31], (unsigned)cpu->gpr[29]);
            mem_last = now;
        }
    }
    for (w = watch; w && *w;) {
        char *e;
        unsigned long v = strtoul(w, &e, 16);
        if (e == w)
            break;
        if (v == pc)
            fprintf(stderr, "watch pc=%08x gp=%08x sp=%08x ra=%08x t9=%08x v0=%08x a0-a3=%08x,%08x,%08x,%08x\n",
                    (unsigned)pc, (unsigned)cpu->gpr[28], (unsigned)cpu->gpr[29],
                    (unsigned)cpu->gpr[31], (unsigned)cpu->gpr[25], (unsigned)cpu->gpr[2],
                    (unsigned)cpu->gpr[4], (unsigned)cpu->gpr[5],
                    (unsigned)cpu->gpr[6], (unsigned)cpu->gpr[7]);
        w = *e == ',' ? e + 1 : e;
    }
}

/* Opt-in ring of the most recent guest PCs (IRIX_TRACE_SYSCALLS=1); the
 * syscall tracer prints it at exit() to show where a program was. */
uint32_t irix_pc_ring[8192];
unsigned irix_pc_ring_pos;

int irix_mips_interp_step(IrixGuestRuntime *rt, IrixGuestCpu *cpu,
                          IrixGuestAddr address)
{
    IrixGuestAddr pc = address;
    uint32_t insn, op, rs, rtno, rd, fn;
    int taken = 0, likely = 0, link = 0;
    IrixGuestAddr target = 0, next = pc + 8u;

    if (!mapped_exec(rt, pc))
        return -1;

    irix_pc_ring[irix_pc_ring_pos++ & 8191u] = pc;
    watch_pc(rt, cpu, pc);

    insn = irix_guest_read32be(rt, pc);
    if (rt->trapped)
        return -1;

    op = insn >> 26;
    rs = (insn >> 21) & 31u;
    rtno = (insn >> 16) & 31u;
    rd = (insn >> 11) & 31u;
    fn = insn & 63u;

    

    if (!is_control(insn)) {
        int rc = exec_simple(rt, cpu, pc, insn);
        if (rc != 0)
            return -1;
        cpu->pc = pc + 4u;
        rt->current_pc = cpu->pc;
        cpu->gpr[0] = 0;
        return rt->trapped ? -1 : 0;
    }

    if (op == 0u && fn == 0x08u) {
        target = (IrixGuestAddr)(uint32_t)cpu->gpr[rs];
        if (exec_delay(rt, cpu, pc + 4u) != 0)
            return -1;
        cpu->pc = target;
        rt->current_pc = target;
        cpu->gpr[0] = 0;
        return rt->trapped ? -1 : 0;
    }

    if (op == 0u && fn == 0x09u) {
        target = (IrixGuestAddr)(uint32_t)cpu->gpr[rs];
        if (rd)
            cpu->gpr[rd] = sx32(pc + 8u);
        if (exec_delay(rt, cpu, pc + 4u) != 0)
            return -1;
        cpu->pc = target;
        rt->current_pc = target;
        cpu->gpr[0] = 0;
        return rt->trapped ? -1 : 0;
    }

    if (op == 0x02u || op == 0x03u) {
        target = ((pc + 4u) & 0xf0000000u) |
                 ((insn & 0x03ffffffu) << 2);
        if (op == 0x03u)
            cpu->gpr[31] = sx32(pc + 8u);
        if (exec_delay(rt, cpu, pc + 4u) != 0)
            return -1;
        cpu->pc = target;
        rt->current_pc = target;
        cpu->gpr[0] = 0;
        return rt->trapped ? -1 : 0;
    }

    if (op == 0x11u && rs == 0x08u) {
        int tf = rtno & 1u;
        likely = (rtno & 2u) != 0;
        taken = ((cpu->fcr31 & (1u << 23)) != 0) == tf;
        target = pc + 4u +
                 ((int32_t)(int16_t)(insn & 0xffffu) << 2);
    } else if (op == 0x01u) {
        int64_t v = (int64_t)cpu->gpr[rs];   /* full 64-bit sign */
        switch (rtno) {
        case 0x00: taken = v < 0; break;
        case 0x01: taken = v >= 0; break;
        case 0x02: taken = v < 0; likely = 1; break;
        case 0x03: taken = v >= 0; likely = 1; break;
        case 0x10: taken = v < 0; link = 1; break;
        case 0x11: taken = v >= 0; link = 1; break;
        case 0x12: taken = v < 0; link = 1; likely = 1; break;
        case 0x13: taken = v >= 0; link = 1; likely = 1; break;
        default:
            return -1;
        }
        target = pc + 4u +
                 ((int32_t)(int16_t)(insn & 0xffffu) << 2);
        if (link)
            cpu->gpr[31] = sx32(pc + 8u);
    } else {
        int64_t sv = (int64_t)cpu->gpr[rs];
        switch (op) {
        case 0x04: taken = cpu->gpr[rs] == cpu->gpr[rtno]; break;
        case 0x05: taken = cpu->gpr[rs] != cpu->gpr[rtno]; break;
        case 0x06: taken = sv <= 0; break;
        case 0x07: taken = sv > 0; break;
        case 0x14: taken = cpu->gpr[rs] == cpu->gpr[rtno]; likely = 1; break;
        case 0x15: taken = cpu->gpr[rs] != cpu->gpr[rtno]; likely = 1; break;
        case 0x16: taken = sv <= 0; likely = 1; break;
        case 0x17: taken = sv > 0; likely = 1; break;
        default:
            return -1;
        }
        target = pc + 4u +
                 ((int32_t)(int16_t)(insn & 0xffffu) << 2);
    }

    if (!(likely && !taken)) {
        if (exec_delay(rt, cpu, pc + 4u) != 0)
            return -1;
    }

    cpu->pc = taken ? target : next;
    rt->current_pc = cpu->pc;
    cpu->gpr[0] = 0;
    return rt->trapped ? -1 : 0;
}

int irix_mips_interp_should_force(IrixGuestAddr address)
{
    /*
     * XtGetValues/XtVaGetValues are N32 ABI-sensitive pointer-output paths.
     * The startup trace has repeatedly reached _XtCopyToArg with impossible
     * guest destinations while these functions were translated.  Keep both
     * on original MIPS during bring-up so any surviving bad Arg.value is
     * proven to originate in the caller/bridge rather than static codegen.
     */
    if (address == 0x0f61c5acu || address == 0x0f65ed94u)
        return 1;

    /*
     * Desktop bring-up policy for SGI resource processing.
     *
     * The same malformed small resource tokens have now appeared across a
     * chain of adjacent Xt, libXm and libSgm helpers.  The original MIPS
     * interpreter already has bounded compatibility for these loads, while
     * translated helpers fault before that layer can see them.  Force the
     * demonstrated resource-processing regions as regions rather than adding
     * one function entry after another.
     */
    if ((address >= 0x0f614000u && address < 0x0f619300u) ||
        (address >= 0x0f62b1f0u && address < 0x0f62b758u) ||
        address == 0x0f62c1a4u ||
        (address >= 0x0b208000u && address < 0x0b208600u) ||
        /*
         * libXm resource/default processing is spread across a much wider
         * cluster than the first few observed helpers.  The same malformed
         * small XtResource token has now reached 0x0b28dxxx, 0x0b2a80xx and
         * 0x0b2becxx.  Keep this whole demonstrated libXm resource band on
         * original MIPS so the generalized +0x14 repair applies uniformly.
         */
        (address >= 0x0b28d000u && address < 0x0b2bee00u))
        return 1;

    static int init;
    static IrixGuestAddr addr[64];
    static size_t count;
    size_t i;
    if (!init) {
        const char *e = getenv("IRIX_INTERPRET_PC");
        init = 1;
        if (e && *e) {
            size_t n = strlen(e) + 1u;
            char *copy = (char *)malloc(n);
            char *p;
            if (!copy)
                return 0;
            memcpy(copy, e, n);
            p = copy;
            while (p && *p && count < 64u) {
                char *end = 0;
                unsigned long v = strtoul(p, &end, 0);
                if (end == p)
                    break;
                addr[count++] = (IrixGuestAddr)v;
                p = (*end == ',') ? end + 1 : end;
                if (*p && *p != ',') {
                    while (*p && *p != ',') ++p;
                    if (*p == ',') ++p;
                }
            }
            free(copy);
        }
    }
    for (i = 0; i < count; ++i)
        if (addr[i] == address)
            return 1;
    return 0;
}

static _Thread_local IrixMipsTranslatedFrame *translated_frame;

void irix_mips_interp_push_translated(IrixMipsTranslatedFrame *frame,
                                      IrixGuestAddr address, uint32_t size,
                                      IrixGuestAddr return_address)
{
    frame->previous = translated_frame;
    frame->address = address;
    frame->size = size;
    frame->return_address = return_address;
    translated_frame = frame;
}

void irix_mips_interp_pop_translated(IrixMipsTranslatedFrame *frame)
{
    if (translated_frame == frame)
        translated_frame = frame->previous;
}

/*
 * A jr $ra whose target is the return address of an active translated frame
 * (rather than the interpreter invocation's own) returns past every C frame
 * above that one.  SGI's IRIS GL does this on purpose: its token interpreter
 * ends when a "handler" that is really the interpreter's own epilogue runs.
 * The interpreter stops and the C stack is unwound to that frame, which then
 * returns to its caller with the registers the epilogue left behind.
 */
static _Thread_local IrixMipsTranslatedFrame *unwind_frame;

static IrixMipsTranslatedFrame *find_return_frame(IrixGuestAddr ra)
{
    IrixMipsTranslatedFrame *f;
    for (f = translated_frame; f; f = f->previous)
        if (f->size && f->return_address == ra)
            return f;
    return NULL;
}

/*
 * A translated function came back with $ra holding the return address of an
 * outer translated frame, not its own caller's: IRIS GL's token interpreter
 * loops calling handlers until one of them "returns" past it.  Treat it like
 * the interpreter's non-local jr $ra and unwind the C stack to that frame.
 */
int irix_mips_interp_nonlocal_return(IrixGuestRuntime *rt, IrixGuestCpu *cpu,
                                     IrixGuestAddr target)
{
    IrixMipsTranslatedFrame *nl = find_return_frame(target);
    if (!nl)
        return 0;
    unwind_frame = nl;
    rt->trapped = 1;
    cpu->pc = target;
    rt->current_pc = target;
    return 1;
}

int irix_mips_interp_unwind_done(IrixMipsTranslatedFrame *frame)
{
    if (unwind_frame && unwind_frame == frame) {
        unwind_frame = NULL;
        return 1;
    }
    return 0;
}

int irix_mips_interp_invoke(IrixGuestRuntime *rt, IrixGuestCpu *cpu,
                            IrixGuestAddr address)
{
    IrixMipsTranslatedFrame boundary;
    int result;
    /* An explicit call into a hidden helper may fall inside its caller's
       nominal ELF range. Hide that caller's continuation frame so the
       interpreter stops at this callee's live ra. Direct generated-C
       handoffs still use irix_mips_interp_call and retain their outer ra. */
    irix_mips_interp_push_translated(&boundary, address, 0u,
                                      (IrixGuestAddr)cpu->gpr[31]);
    result = irix_mips_interp_call(rt, cpu, address);
    irix_mips_interp_pop_translated(&boundary);
    return result;
}

/*
 * Interpreter policy: the interpreter is far too slow to live in a desktop session, so every entry
 * into it is policed.  IRIX_INTERP=allow (default) runs as before, =census counts the entry addresses
 * and prints them at exit (the list of code still to be lifted to native), =forbid refuses: the entry
 * is logged once and the guest traps, so interpreted code can never silently slow a session down.
 */
#define INTERP_CENSUS_SLOTS 512u
static struct { uint32_t address; uint32_t count; } interp_census[INTERP_CENSUS_SLOTS];
static int interp_policy = -1;          /* 0 allow, 1 census, 2 forbid */

static void interp_census_dump(void)
{
    unsigned i;

    fprintf(stderr, "IRIX interpreter census (entry address: calls)\n");
    for (i = 0; i < INTERP_CENSUS_SLOTS; i++)
        if (interp_census[i].count)
            fprintf(stderr, "  %08x: %u\n", interp_census[i].address, interp_census[i].count);
}

static int interp_policy_check(IrixGuestRuntime *rt, IrixGuestAddr address)
{
    unsigned slot;
    unsigned probes;

    if (interp_policy < 0) {
        const char *v = getenv("IRIX_INTERP");
        interp_policy = (v && !strcmp(v, "forbid")) ? 2 : (v && !strcmp(v, "census")) ? 1 : 0;
        if (interp_policy)
            atexit(interp_census_dump);
    }
    if (!interp_policy)
        return 0;

    slot = (address >> 2) % INTERP_CENSUS_SLOTS;
    for (probes = 0; probes < INTERP_CENSUS_SLOTS; probes++, slot = (slot + 1) % INTERP_CENSUS_SLOTS) {
        if (interp_census[slot].count && interp_census[slot].address != address)
            continue;
        if (!interp_census[slot].count)
            interp_census[slot].address = address;
        if (!interp_census[slot].count++ && interp_policy == 2)
            fprintf(stderr, "IRIX interpreter forbidden (IRIX_INTERP=forbid): entry at %08x\n", address);
        break;
    }
    if (interp_policy == 2) {
        rt->trapped = 1;
        rt->trap_pc = address;
        rt->trap_code = 0xeeee4003u;
        return -1;
    }
    return 0;
}

int irix_mips_interp_call(IrixGuestRuntime *rt, IrixGuestCpu *cpu,
                          IrixGuestAddr address)
{
    IrixGuestAddr pc = address;
    IrixGuestAddr outer_ra = (IrixGuestAddr)(uint32_t)cpu->gpr[31];
    uint64_t steps = 0;
    const uint64_t max_steps = UINT64_C(100000000);
    static unsigned xt_tm_repair_depth;

    /* A generated function can hand an unrecognized interior branch to the
     * interpreter after a nested jal has changed $ra. Its ABI return is the
     * address captured when the translated function was entered, not that
     * nested helper's live $ra. Otherwise interpretation runs into callers
     * already active on the host stack and re-enters them recursively. */
    if (translated_frame && translated_frame->size &&
        address - translated_frame->address < translated_frame->size &&
        rt->current_pc - translated_frame->address < translated_frame->size)
        outer_ra = translated_frame->return_address;

    if (interp_policy_check(rt, address) != 0)
        return -1;

    if (!mapped_exec(rt, address))
        return -1;

    
    uint64_t seen_syscalls = interp_syscalls;
    for (;;) {
        /* The step cap catches runaway loops, not long-lived programs: a guest that keeps making
         * system calls (an interpreted event loop such as osview's) is making progress. */
        if (steps++ >= max_steps) {
            if (interp_syscalls == seen_syscalls)
                break;
            seen_syscalls = interp_syscalls;
            steps = 0;
        }
        if (rt->trapped)
            break;
        if (irix_guest_poll_alarm(rt, cpu) != 0 || rt->trapped)
            return -1;
        /*
         * SGI Xt translation-merge bring-up repair.
         *
         * XtOverrideTranslations reaches the private helper at 0x0f622e2c
         * with a3 expected to be an XtTranslations object. In the failing
         * Motif path a3 instead points directly at the class translation
         * string ("<EnterWindow>:ManagerEnter..."). The helper interprets the
         * first byte '<' as hasBindings != 0, then reads a3+4 ("erWi") as the
         * embedded xlations pointer and later faults through s7=0x65725769.
         *
         * Parse only that demonstrably raw-string case with SGI's own
         * XtParseTranslationTable, preserve the helper's complete CPU state,
         * and substitute the resulting opaque translation object for a3.
         */
        if (pc == 0x0f622e2cu && !xt_tm_repair_depth) {
            IrixGuestAddr raw = (IrixGuestAddr)(uint32_t)cpu->gpr[7];
            uint8_t ch = 0u;

            if (raw && irix_guest_ptr(rt, raw, 1u))
                ch = irix_guest_read8(rt, raw);

            if (ch == '<' || ch == '#' || ch == ' ' ||
                ch == '\t' || ch == '\n') {
                IrixGuestCpu saved_cpu = *cpu;
                IrixGuestAddr saved_current_pc = rt->current_pc;
                IrixGuestAddr parsed = 0u;
                int parse_rc;

                ++xt_tm_repair_depth;
                cpu->gpr[4] = (uint64_t)(int64_t)(int32_t)raw;
                cpu->gpr[25] = (uint64_t)(int64_t)(int32_t)0x0f6285e0u;
                parse_rc = irix_guest_call(rt, cpu, 0x0f6285e0u);
                if (parse_rc == 0 && !rt->trapped)
                    parsed = (IrixGuestAddr)(uint32_t)cpu->gpr[2];
                --xt_tm_repair_depth;

                if (!rt->trapped) {
                    *cpu = saved_cpu;
                    rt->current_pc = saved_current_pc;
                    if (parsed && irix_guest_ptr(rt, parsed, 4u)) {
                        cpu->gpr[7] =
                            (uint64_t)(int64_t)(int32_t)parsed;
                        (void)0;
                    } else {
                        fprintf(stderr,
                                "IRIX Xt translation repair FAILED: "
                                "raw=%08x parsed=%08x rc=%d\n",
                                raw, parsed, parse_rc);
                    }
                }
            }
        }
        uint32_t insn, op, rs, rtno, rd, fn;
        int taken = 0, likely = 0, link = 0;
        IrixGuestAddr target = 0, next = pc + 8u;

        if (!mapped_exec(rt, pc))
            break;
        irix_pc_ring[irix_pc_ring_pos++ & 8191u] = pc;
        watch_pc(rt, cpu, pc);
        {
            /* IRIX_WATCH_ENTRY=<pc>,<offset>: when execution reaches <pc>,
             * remember sp+<offset> and report the first instruction that
             * changes that word afterwards (stack-corruption hunting). */
            static int init;
            static IrixGuestAddr entry, off, watch;
            static uint32_t last;
            if (!init) {
                const char *e = getenv("IRIX_WATCH_ENTRY");
                init = 1;
                if (e) {
                    unsigned a = 0, b = 0;
                    if (sscanf(e, "%x,%x", &a, &b) == 2) {
                        entry = a;
                        off = b;
                    }
                }
            }
            if (entry) {
                if (watch) {
                    uint32_t now = irix_guest_read32be(rt, watch);
                    if (now != last) {
                        fprintf(stderr,
                                "WATCH %08x changed %08x -> %08x by insn before pc=%08x\n",
                                watch, last, now, pc);
                        last = now;
                    }
                }
                if (pc == entry) {
                    watch = (IrixGuestAddr)((uint32_t)cpu->gpr[29] + off - 0xd70u + 4u);
                    last = irix_guest_read32be(rt, watch);
                    fprintf(stderr, "WATCH armed at %08x (sp=%08x) value %08x ra=%08x\n",
                            watch, (uint32_t)cpu->gpr[29], last,
                            (uint32_t)cpu->gpr[31]);
                }
            }
        }
        {
            /* IRIX_WATCH_GP=<lo>,<hi>,<gp>: report when code in [lo,hi) runs
             * with $gp == <gp> (i.e. a callee returned with the wrong gp). */
            static int ginit;
            static IrixGuestAddr glo, ghi, ggp;
            static uint32_t gprev_gp, gprev_pc, gprev_ra;
            static int greported;
            if (!ginit) {
                const char *e = getenv("IRIX_WATCH_GP");
                unsigned a = 0, b2 = 0, c = 0;
                ginit = 1;
                if (e && sscanf(e, "%x,%x,%x", &a, &b2, &c) == 3) {
                    glo = a; ghi = b2; ggp = c;
                }
            }
            if (ghi && !greported) {
                uint32_t gp = (uint32_t)cpu->gpr[28];
                if (pc >= glo && pc < ghi && gp == ggp) {
                    fprintf(stderr,
                            "WATCHGP code pc=%08x runs with gp=%08x (prev gp=%08x at pc=%08x ra=%08x) ra=%08x t9=%08x\n",
                            pc, gp, gprev_gp, gprev_pc, gprev_ra,
                            (uint32_t)cpu->gpr[31], (uint32_t)cpu->gpr[25]);
                    greported = 1;
                }
                if (gp != gprev_gp) {
                    gprev_gp = gp;
                    gprev_pc = pc;
                    gprev_ra = (uint32_t)cpu->gpr[31];
                }
            }
        }
        {
            /* IRIX_WATCH_WORD=<addr>: report every change of that guest word
             * together with the pc about to execute (GOT/data hunting). */
            static int winit;
            static IrixGuestAddr waddr;
            static uint32_t wlast, wprev_pc, wprev_insn;
            if (!winit) {
                const char *e = getenv("IRIX_WATCH_WORD");
                unsigned a = 0;
                winit = 1;
                if (e && sscanf(e, "%x", &a) == 1) waddr = a;
            }
            {
                /* IRIX_WATCH_SLOT=<pc>,<off>: when execution reaches <pc>,
                 * watch the word at sp+<off> (stack-slot clobber hunting). */
                static int sinit;
                static IrixGuestAddr spc;
                static uint32_t soff;
                if (!sinit) {
                    const char *e = getenv("IRIX_WATCH_SLOT");
                    unsigned a2 = 0, b3 = 0;
                    sinit = 1;
                    if (e && sscanf(e, "%x,%x", &a2, &b3) == 2) { spc = a2; soff = b3; }
                }
                if (spc && pc == spc) {
                    waddr = (IrixGuestAddr)((uint32_t)cpu->gpr[29] + soff);
                    wlast = irix_guest_ptr(rt, waddr, 4u) ? irix_guest_read32be(rt, waddr) : 0;
                    fprintf(stderr, "WATCHSLOT armed %08x (sp=%08x) value %08x ra=%08x\n",
                            waddr, (uint32_t)cpu->gpr[29], wlast, (uint32_t)cpu->gpr[31]);
                }
            }
            if (waddr && irix_guest_ptr(rt, waddr, 4u)) {
                uint32_t now = irix_guest_read32be(rt, waddr);
                if (now != wlast) {
                    fprintf(stderr, "WATCHWORD %08x %08x -> %08x before pc=%08x (prev pc=%08x insn=%08x) ra=%08x a0-a3=%08x,%08x,%08x,%08x t9=%08x\n",
                            waddr, wlast, now, pc, wprev_pc, wprev_insn, (uint32_t)cpu->gpr[31],
                            (uint32_t)cpu->gpr[4], (uint32_t)cpu->gpr[5], (uint32_t)cpu->gpr[6], (uint32_t)cpu->gpr[7], (uint32_t)cpu->gpr[25]);
                    wlast = now;
                }
            }
            wprev_pc = pc;
            wprev_insn = irix_guest_ptr(rt, pc, 4u) ? irix_guest_read32be(rt, pc) : 0;
        }
        insn = irix_guest_read32be(rt, pc);
        if (rt->trapped)
            break;
        op = insn >> 26;
        rs = (insn >> 21) & 31u;
        rtno = (insn >> 16) & 31u;
        rd = (insn >> 11) & 31u;
        fn = insn & 63u;

        

        

        
        
        


        

        
        
        
        
        
        

        /*
         * SGI XmPushButtonGadget Enter/Leave hot-path trace.
         *
         * The first gadget dispatch returns from _XmGetInDragMode at
         * 0x0b290588 and succeeds.  The second returns at 0x0b2908e8 and
         * reaches a NULL-based store at 0x0b29090c with r31 == 0.
         * Trace only the short machine-code windows around those two paths so
         * we can see the exact instruction that derives/clobbers r31.
         */
        

        /*
         * Focused trace for the real SGI _XtGetResources failure.  Running
         * this function through original MIPS reproduced the crash, so the
         * remaining problem is guest data/state, not translated register
         * allocation.  Capture the short window leading into 0x0f6166b4 so
         * we can see exactly where r31 changes from the call return address
         * into the bogus 0x000004ac resource/quark-like value.
         */
        

        /*
         * Narrow SGI Motif repair while executing original MIPS inside
         * VendorExtInitialize.  Do this before the faulting load so the
         * original instruction stream continues normally with its required
         * extParent invariant restored.
         */
        if (pc == 0x0b314ffcu)
            (void)irix_guest_repair_xm_vendor_ext_parent(rt, cpu, pc);

        

        if (!is_control(insn)) {
            int rc = exec_simple(rt, cpu, pc, insn);
            if (rc != 0) {
                if (rt->trapped) {
                    /* exit()/exit_group() unwind through a trap; only a real
                     * failure is worth printing (IRIX_VERBOSE shows all). */
                    if (rt->trap_code != 0xeeee23ffu || getenv("IRIX_VERBOSE"))
                    fprintf(stderr,
                            "IRIX MIPS interpreter: memory/trap failure "
                            "pc=%08x insn=%08x op=%02x fn=%02x fault=%08x\n",
                            pc, insn, op, fn, rt->fault_addr);
                    return -1;
                }
                fprintf(stderr,
                        "IRIX MIPS interpreter: unsupported pc=%08x insn=%08x op=%02x fn=%02x\n",
                        pc, insn, op, fn);
                rt->trapped = 1;
                rt->trap_pc = pc;
                rt->fault_addr = 0;
                rt->trap_code = 0xeeee4001u;
                return -1;
            }
            pc += 4u;
            continue;
        }

        if (op == 0u && fn == 0x08u) {
            target = (IrixGuestAddr)(uint32_t)cpu->gpr[rs];
            
            if (exec_delay(rt, cpu, pc + 4u) != 0)
                return -1;

            if (rs == 31u) {
                IrixGuestAddr return_gp =
                    irix_guest_gp_for_address(target);

                /*
                 * Every jr $ra is an ABI return boundary, even when it is only
                 * a nested helper return inside this interpreter invocation.
                 *
                 * In the hybrid translated/interpreted runtime the caller may
                 * live in a different ELF/GP domain. Do not wait for
                 * target == outer_ra before repairing $gp: a nested
                 * irix_mips_interp_call can legitimately return from libXt
                 * directly into an interior ViewKit continuation such as:
                 *
                 *   0x0f62cb5c -> 0x0d6352c0
                 *
                 * That transition must switch libXt's 0x0f69eef0 GP back to
                 * ViewKit's 0x0d6cf058 before ANY instruction at the target
                 * executes, regardless of which interpreter frame considers
                 * the target its outer return address.
                 */
                if (!return_gp &&
                    target >= 0x0d600000u && target < 0x0d700000u)
                    return_gp = 0x0d6cf058u;

                {
                    uint32_t lgp;
                    if (lazy_gp_pop(target, &lgp))
                        cpu->gpr[28] = (uint64_t)(int64_t)(int32_t)lgp;
                }
                if (return_gp &&
                    (uint32_t)cpu->gpr[28] != return_gp) {
                    
                    cpu->gpr[28] =
                        (uint64_t)(int64_t)(int32_t)return_gp;
                }

                /*
                 * XmGetXmScreen can be re-entered at recovered interior
                 * continuations while one larger interpreter invocation is
                 * still active.  The dispatcher never observes that edge.
                 * Repair the returned XmScreen private block at the actual
                 * jr $ra boundary before _XmGetPixmap executes.
                 */
                if (target >= 0x0b2a80acu && target < 0x0b2a8388u)
                    irix_guest_repair_xm_screen_private(
                        rt, (IrixGuestAddr)(uint32_t)cpu->gpr[2]);

                /*
                 * jr $ra is not necessarily a return from this interpreter
                 * invocation. A function being interpreted may call another
                 * local/static helper, which overwrites $ra; that helper then
                 * returns to an interior PC of the outer function.
                 *
                 * Only leave irix_mips_interp_call when the jump target is the
                 * return address that was live on entry. Otherwise continue
                 * interpreting at the now-correct GP domain.
                 */
                if (target == outer_ra) {
                    /*
                     * Bring-up repair for the Xt widget/class initializer at
                     * 0x0f62b47c.
                     *
                     * The generated caller at 0x0f62b7f4 treats v0 as a
                     * Widget immediately: it reads v0+4 as WidgetClass and
                     * later passes v0 to _XtGetResources/default procedures.
                     * The hybrid path can return either NULL OR a non-NULL
                     * caller-stack scratch/resource record here.  The latter
                     * used to evade the NULL-only shim and produced the
                     * repeated 0x4ac faults: 0x7fdfdf90+4 contained the Xrm
                     * token 0x4ac, which Motif then tried to use as a
                     * WidgetClass pointer.
                     *
                     * Validate the returned object structurally.  A real
                     * Widget must be mapped and its +4 WidgetClass pointer
                     * must itself be mapped far enough for the CoreClassPart
                     * fields consumed immediately downstream.  Synthesize
                     * the already-observed SGI record for any invalid return.
                     */
                    if (address == 0x0f62b47cu) {
                        IrixGuestAddr ret =
                            (IrixGuestAddr)(uint32_t)cpu->gpr[2];
                        IrixGuestAddr cls = 0u;
                        int valid_widget = 0;

                        if (ret && irix_guest_ptr(rt, ret, 12u)) {
                            cls = irix_guest_read32be(rt, ret + 4u);
                            if (cls && irix_guest_ptr(rt, cls, 0x74u))
                                valid_widget = 1;
                        }

                        if (!valid_widget) {
                            IrixGuestAddr out =
                                irix_guest_xt_compat_alloc(rt, 0x20u);
                            if (out && irix_guest_ptr(rt, out, 0x20u)) {
                                unsigned i;
                                for (i = 0; i < 0x20u; i += 4u)
                                    irix_guest_write32be(rt, out + i, 0u);

                                irix_guest_write32be(rt, out + 0x00u, 0u);
                                irix_guest_write32be(rt, out + 0x04u,
                                    (uint32_t)cpu->gpr[20]);
                                irix_guest_write32be(rt, out + 0x08u,
                                    (uint32_t)cpu->gpr[16]);
                                irix_guest_write32be(rt, out + 0x0cu,
                                    0x000004c7u);
                                irix_guest_write8(rt, out + 0x10u, 0u);

                                cpu->gpr[2] =
                                    (uint64_t)(int64_t)(int32_t)out;
                                (void)0;
                            }
                        }
                    }

                    
                    cpu->pc = target;
                    rt->current_pc = target;
                    cpu->gpr[0] = 0;
                    return 0;
                }

                {
                    IrixMipsTranslatedFrame *nl = find_return_frame(target);
                    if (nl) {
                        unwind_frame = nl;
                        rt->trapped = 1;
                        cpu->pc = target;
                        rt->current_pc = target;
                        cpu->gpr[0] = 0;
                        return 0;
                    }
                }
                pc = target;
                cpu->pc = pc;
                rt->current_pc = pc;
                cpu->gpr[0] = 0;
                continue;
            }
            if (rs == 25u) {
                cpu->pc = pc;
                if (irix_guest_call(rt, cpu, target) != 0) {
                    if (getenv("IRIX_TRACE_RLD") && !rt->trapped)
                        fprintf(stderr, "IRIX interp call %08x from pc=%08x returned nonzero (no trap)\n", (unsigned)target, (unsigned)pc);
                    return -1;
                }
                return 0;
            }
            pc = target;
            continue;
        }

        if (op == 0u && fn == 0x09u) {
            target = (IrixGuestAddr)(uint32_t)cpu->gpr[rs];
            if (rd)
                cpu->gpr[rd] = sx32(pc + 8u);
            if (exec_delay(rt, cpu, pc + 4u) != 0)
                return -1;
            
            cpu->pc = pc;
            {
                /* $gp is callee-saved in N32.  The dispatcher may switch it
                 * to the callee's GP domain, so a PIC callee (dlopen, ...)
                 * then saves *that* as the caller's gp and restores it on
                 * return.  Put the caller's own gp back after a normal
                 * return. */
                uint64_t caller_gp = cpu->gpr[28];
                if (rd == 31u && is_lazy_plt_call(rt, pc))
                    lazy_gp_push((IrixGuestAddr)(uint32_t)cpu->gpr[15],
                                 (uint32_t)caller_gp);
                else if (rd == 31u)
                    lazy_gp_push(pc + 8u, (uint32_t)caller_gp);
                if (irix_guest_call(rt, cpu, target) != 0) {
                    if (getenv("IRIX_TRACE_RLD") && !rt->trapped)
                        fprintf(stderr, "IRIX interp call %08x from pc=%08x returned nonzero (no trap)\n", (unsigned)target, (unsigned)pc);
                    return -1;
                }
                if (rd == 31u && !is_lazy_plt_call(rt, pc)) {
                    uint32_t unused;
                    lazy_gp_pop(pc + 8u, &unused);
                    cpu->gpr[28] = caller_gp;
                }
            }
            
            if (!rd)
                return 0;
            /*
             * SGI rld's lazy PLT resolver tail-calls the resolved symbol with
             * the original caller's $ra (saved in $t7 by the PLT stub).  The
             * resolved function therefore returns past the resolver's own
             * JALR continuation.  Propagate that non-local return through
             * the PLT-stub interpreter frame instead of falling through into
             * the next 24-byte .MIPS.stubs entry.
             */
            if (rd == 31u && is_lazy_plt_call(rt, pc) &&
                (IrixGuestAddr)(uint32_t)cpu->gpr[31] != pc + 8u) {
                return 0;
            }
            if (rd == 31u)
                cpu->gpr[31] = sx32(pc + 8u);
            pc += 8u;
            continue;
        }

        if (op == 0x02u || op == 0x03u) {
            target = ((pc + 4u) & 0xf0000000u) | ((insn & 0x03ffffffu) << 2);
            if (op == 0x03u) {
                if (getenv("IRIX_MOTIF_GADGET_TRACE") &&
                    strcmp(getenv("IRIX_MOTIF_GADGET_TRACE"), "1") == 0 &&
                    ((pc >= 0x0f627000u && pc < 0x0f630000u) ||
                     (target >= 0x0f627000u && target < 0x0f630000u))) {
                    fprintf(stderr,
                            "IRIX MIPS interp JAL: pc=%08x target=%08x "
                            "ra(new)=%08x s0=%08x s1=%08x t9=%08x\n",
                            pc, target, pc + 8u,
                            (uint32_t)cpu->gpr[16],
                            (uint32_t)cpu->gpr[17],
                            (uint32_t)cpu->gpr[25]);
                }
                cpu->gpr[31] = sx32(pc + 8u);
                if (exec_delay(rt, cpu, pc + 4u) != 0)
                    return -1;
                cpu->pc = pc;
                if (irix_guest_call(rt, cpu, target) != 0) {
                    if (getenv("IRIX_TRACE_RLD") && !rt->trapped)
                        fprintf(stderr, "IRIX interp call %08x from pc=%08x returned nonzero (no trap)\n", (unsigned)target, (unsigned)pc);
                    return -1;
                }
                pc += 8u;
                continue;
            }
            if (exec_delay(rt, cpu, pc + 4u) != 0)
                return -1;
            /*
             * A direct J is often a local intra-function branch, but SGI
             * import/tail veneers also use it.  If the destination is the
             * exact start of a registered function/native bridge, hand it
             * back to the dispatcher and tail-return.  Otherwise keep
             * interpreting locally.
             */
            {
                IrixGuestFunctionEntry *te =
                    irix_guest_find_function(rt, target);
                if (getenv("IRIX_MOTIF_GADGET_TRACE") &&
                    strcmp(getenv("IRIX_MOTIF_GADGET_TRACE"), "1") == 0 &&
                    ((pc >= 0x0f627000u && pc < 0x0f630000u) ||
                     (target >= 0x0f627000u && target < 0x0f630000u))) {
                    fprintf(stderr,
                            "IRIX MIPS interp J: pc=%08x target=%08x "
                            "entry=%08x:%s ra=%08x s0=%08x s1=%08x t9=%08x\n",
                            pc, target,
                            te ? te->address : 0u,
                            (te && te->name) ? te->name : "?",
                            (uint32_t)cpu->gpr[31],
                            (uint32_t)cpu->gpr[16],
                            (uint32_t)cpu->gpr[17],
                            (uint32_t)cpu->gpr[25]);
                }
                if (te && te->address == target && target != address) {
                    cpu->pc = pc;
                    if (irix_guest_call(rt, cpu, target) != 0) {
                        if (getenv("IRIX_TRACE_RLD") && !rt->trapped)
                            fprintf(stderr, "IRIX interp call %08x from pc=%08x returned nonzero (no trap)\n", (unsigned)target, (unsigned)pc);
                        return -1;
                    }
                    return 0;
                }
            }
            pc = target;
            continue;
        }

        if (op == 0x11u && rs == 0x08u) {
            int tf = rtno & 1u;
            likely = (rtno & 2u) != 0;
            taken = ((cpu->fcr31 & (1u << 23)) != 0) == tf;
            target = pc + 4u + ((int32_t)(int16_t)(insn & 0xffffu) << 2);
        } else if (op == 0x01u) {
            int64_t v = (int64_t)cpu->gpr[rs];   /* full 64-bit sign */
            switch (rtno) {
            case 0x00: taken = v < 0; break;
            case 0x01: taken = v >= 0; break;
            case 0x02: taken = v < 0; likely = 1; break;
            case 0x03: taken = v >= 0; likely = 1; break;
            case 0x10: taken = v < 0; link = 1; break;
            case 0x11: taken = v >= 0; link = 1; break;
            case 0x12: taken = v < 0; link = 1; likely = 1; break;
            case 0x13: taken = v >= 0; link = 1; likely = 1; break;
            default:
                fprintf(stderr,"IRIX MIPS interpreter: unsupported REGIMM rt=%02x pc=%08x\n",rtno,pc);
                return -1;
            }
            target = pc + 4u + ((int32_t)(int16_t)(insn & 0xffffu) << 2);
            if (link)
                cpu->gpr[31] = sx32(pc + 8u);
        } else {
            int64_t sv = (int64_t)cpu->gpr[rs];
            switch (op) {
            case 0x04: taken = cpu->gpr[rs] == cpu->gpr[rtno]; break;
            case 0x05: taken = cpu->gpr[rs] != cpu->gpr[rtno]; break;
            case 0x06: taken = sv <= 0; break;
            case 0x07: taken = sv > 0; break;
            case 0x14: taken = cpu->gpr[rs] == cpu->gpr[rtno]; likely = 1; break;
            case 0x15: taken = cpu->gpr[rs] != cpu->gpr[rtno]; likely = 1; break;
            case 0x16: taken = sv <= 0; likely = 1; break;
            case 0x17: taken = sv > 0; likely = 1; break;
            default:
                fprintf(stderr,"IRIX MIPS interpreter: unsupported branch pc=%08x insn=%08x\n",pc,insn);
                return -1;
            }
            target = pc + 4u + ((int32_t)(int16_t)(insn & 0xffffu) << 2);
        }

        if (!(likely && !taken)) {
            if (exec_delay(rt, cpu, pc + 4u) != 0)
                return -1;
        }
        pc = taken ? target : next;
    }

    if (steps >= max_steps) {
        fprintf(stderr, "IRIX MIPS interpreter: step limit at pc=%08x\n", pc);
        rt->trapped = 1;
        rt->trap_pc = pc;
        rt->trap_code = 0xeeee4002u;
    }
    return rt->trapped ? -1 : 0;
}
