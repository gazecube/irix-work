/* shmctl with IRIX's numbers and record: the size of a shared block (MIT-SHM in Xsgi refused every picture without it). */
#include <stdio.h>
#include <sys/shm.h>
#include "../../../irix-re/recomp/tools/lift64_mem.h"
extern int irix_errno, irix_shmctl(int, int, uintptr_t);
int main(void)
{
    static char b[256] __attribute__((aligned(8))); lift_tag t; int id = shmget(IPC_PRIVATE, 123456, IPC_CREAT | 0640), ok;
    int size = sizeof(void *) == 8 ? 72 : 44;
    ok = irix_shmctl(id, 12, (uintptr_t)b) == 0 && LD4((uintptr_t)b + size, &t) == 123456 && (LD4((uintptr_t)b + 16, &t) & 0777) == 0640;
    ok &= irix_shmctl(id, 10, 0) == 0 && irix_shmctl(id, 12, (uintptr_t)b) == -1 && irix_errno == 22;      /* gone */
    puts(ok ? "ok" : "BAD"); return !ok;
}
