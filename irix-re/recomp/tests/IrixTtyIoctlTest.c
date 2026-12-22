#define _GNU_SOURCE
#include "IrixGuest.h"
#include "IrixPosixBridge.h"
#undef NDEBUG
#include <assert.h>
#include <pty.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
int main(void)
{
    IrixGuestRuntime rt; IrixGuestCpu cpu; IrixGuestFunction fn;
    int master, slave; struct winsize ws = {0}; struct termios before, after;
    const IrixGuestAddr p = 0x32000000;
    assert(openpty(&master, &slave, NULL, NULL, NULL) == 0);
    irix_guest_runtime_init(&rt); irix_posix_bridge_init(&rt);
    assert(irix_guest_map(&rt,p,4096,3)==0);
    fn=irix_posix_bridge_lookup("ioctl"); assert(fn);
    irix_guest_write16be(&rt,p,37);irix_guest_write16be(&rt,p+2,91);
    memset(&cpu,0,sizeof(cpu));cpu.gpr[4]=master;cpu.gpr[5]=0x80087467;cpu.gpr[6]=p;
    fn(&rt,&cpu);assert((int32_t)cpu.gpr[2]==0);
    assert(ioctl(slave,TIOCGWINSZ,&ws)==0 && ws.ws_row==37 && ws.ws_col==91);
    cpu.gpr[5]=0x40087468;fn(&rt,&cpu);
    assert((int32_t)cpu.gpr[2]==0 && irix_guest_read16be(&rt,p)==37 && irix_guest_read16be(&rt,p+2)==91);
    assert(tcgetattr(slave,&before)==0);
    cpu.gpr[4]=slave;cpu.gpr[5]=0x540d;fn(&rt,&cpu);assert((int32_t)cpu.gpr[2]==0);
    cpu.gpr[5]=0x540e;fn(&rt,&cpu);assert((int32_t)cpu.gpr[2]==0);
    assert(tcgetattr(slave,&after)==0);
    assert(before.c_lflag==after.c_lflag && before.c_iflag==after.c_iflag);
    assert(before.c_cc[VINTR]==after.c_cc[VINTR]);
    close(master);close(slave);irix_guest_runtime_destroy(&rt);
    puts("PASS: libc ioctl window sizes and termios round trip");
    return 0;
}
