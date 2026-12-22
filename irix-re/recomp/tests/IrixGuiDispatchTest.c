#define _POSIX_C_SOURCE 200809L
#include "IrixGuest.h"
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern int irix_guest_register_recompiled_entry_range(IrixGuestRuntime*,
    IrixGuestAddr, uint32_t, IrixGuestFunction, const char*);
static unsigned compiled_calls, synthetic_calls;
static void compiled(IrixGuestRuntime *rt, IrixGuestCpu *cpu)
{ (void)rt; ++compiled_calls; cpu->gpr[2] = 29; }
static void synthetic(IrixGuestRuntime *rt, IrixGuestCpu *cpu)
{ (void)rt; ++synthetic_calls; cpu->gpr[2] = 99; }
static void code(IrixGuestRuntime *rt, IrixGuestAddr a)
{
    irix_guest_write32be(rt,a,0x24020011); /* addiu v0,zero,17 */
    irix_guest_write32be(rt,a+4,0x03e00008); /* jr ra */
    irix_guest_write32be(rt,a+8,0);
}
static unsigned invoke(IrixGuestRuntime *rt, IrixGuestAddr a)
{
    IrixGuestCpu cpu;
    memset(&cpu,0,sizeof(cpu));cpu.gpr[29]=0x7fd03ff0;
    assert(irix_guest_call(rt,&cpu,a)==0 && !rt->trapped);
    return (unsigned)cpu.gpr[2];
}
int main(int argc, char **argv)
{
    IrixGuestRuntime rt;
    int fast = argc > 1 && !strcmp(argv[1],"compiled");
    assert(setenv("IRIX_EXEC_BACKEND","static",1)==0);
    assert(setenv("IRIX_GUI_COMPILED",fast ? "1" : "0",1)==0);
    irix_guest_runtime_init(&rt);
    assert(irix_guest_map(&rt,0x0b290000,4096,7)==0);
    assert(irix_guest_map(&rt,0x50000000,4096,7)==0);
    assert(irix_guest_map(&rt,0x7fd00000,16384,3)==0);
    code(&rt,0x0b290000);code(&rt,0x50000000);
    code(&rt,0x0b290100);code(&rt,0x0b290200);
    assert(irix_guest_register_recompiled_function_range(&rt,0x0b290000,12,compiled,"XmDispatchProbe")==0);
    assert(irix_guest_register_recompiled_function_range(&rt,0x50000000,12,synthetic,"XmDispatchProbe")==0);
    assert(irix_guest_register_recompiled_entry_range(&rt,0x0b290100,12,compiled,NULL)==0);
    assert(irix_guest_register_recompiled_function_range(&rt,0x0b290200,12,compiled,NULL)==0);
    /* Named and synthetic aliases must use the same original-address state. */
    assert(invoke(&rt,0x0b290000)==(fast ? 29u : 17u));
    assert(invoke(&rt,0x50000000)==(fast ? 29u : 17u));
    assert(synthetic_calls==0);
    /* Metadata-proven entries can run compiled; arbitrary fragments cannot. */
    assert(invoke(&rt,0x0b290100)==(fast ? 29u : 17u));
    assert(invoke(&rt,0x0b290200)==17);
    assert(compiled_calls==(fast ? 3u : 0u));
    irix_guest_runtime_destroy(&rt);
    printf("PASS: %s GUI dispatch preserves alias state and fragment fallback\n",fast ? "compiled" : "legacy");
    return 0;
}
