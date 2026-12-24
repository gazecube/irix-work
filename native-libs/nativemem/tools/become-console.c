/* become-console : makes the terminal on standard input the one that shows what is written to /dev/console (TIOCCONS).
 * IRIX allows that to the owner of the console, Linux only to root.  The libc layer calls this when Linux says no (xwsh -console).
 * It needs one capability:  setcap cap_sys_admin+ep /usr/local/sbin/become-console
 * and does it only for the owner of the console (SGI's GiveConsole makes that whoever has logged in), and for a terminal of their own. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
int main(void)
{
    struct stat s;
    char name[64];
    int fd = 0;
    if (stat("/dev/console", &s)) return errno;
    if (s.st_uid != getuid() && getuid()) return EPERM;
    if (!isatty(0)) return ENOTTY;
    if (!ptsname_r(0, name, sizeof name) && (fd = open(name, O_RDWR | O_NOCTTY | O_CLOEXEC)) < 0) return errno;      /* given the other end */
    if (fstat(fd, &s)) return errno;
    if (s.st_uid != getuid() && getuid()) return EPERM;
    return ioctl(fd, TIOCCONS) ? errno : 0;
}
