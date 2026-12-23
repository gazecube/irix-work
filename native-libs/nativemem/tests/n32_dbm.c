/* A database file in IRIX's own layout (the X server's colour names) must be readable, and never be written to: dbm_open
 * took it for an empty one, and Xsgi knew no colour, not even "black". */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include "../../../irix-re/recomp/tools/lift64_mem.h"
extern void *dbm_open(const char *, int, int);
extern uint64_t dbm_fetch(void *, uint64_t), dbm_firstkey(void *), dbm_nextkey(void *);
extern int dbm_store(void *, uint64_t, uint64_t, int);
extern void dbm_close(void *);
static uint64_t datum(const char *s) { return (uint64_t)(uint32_t)(uintptr_t)s << 32 | (uint32_t)strlen(s); }
static int say(int ok, const char *what) { printf("%-4s %s\n", ok ? "ok" : "BAD", what); return !ok; }
/* add one item to a page: from its end downwards, the offsets big-endian at the front */
static void item(unsigned char *p, const void *d, int len)
{
    int n = p[0] << 8 | p[1], end = n ? p[2 * n] << 8 | p[2 * n + 1] : 1024, at = end - len;
    memcpy(p + at, d, len); n++;
    p[2 * n] = at >> 8; p[2 * n + 1] = at; p[0] = n >> 8; p[1] = n;
}
int main(void)
{
    char name[] = "/tmp/n32_dbmXXXXXX", pag[40];
    unsigned char page[2][1024] = { { 0 } }, after[2048];
    int fd = mkstemp(name), n = 0, bad = 0;
    lift_tag t;
    void *f;
    uint64_t v;
    close(fd); snprintf(pag, sizeof pag, "%s.pag", name);
    item(page[0], "black", 5); item(page[0], "\0\0\0\0\0\0", 6);
    item(page[0], "indian red", 10); item(page[0], "\xcd\xcd\x5c\x5c\x5c\x5c", 6);
    item(page[1], "white", 5); item(page[1], "\xff\xff\xff\xff\xff\xff", 6);
    fd = open(pag, O_RDWR | O_CREAT, 0600); write(fd, page, sizeof page); close(fd);
    f = dbm_open(name, 2, 0);                                    /* O_RDWR */
    bad |= say(f != 0, "opened");
    if (!f) return 1;
    v = dbm_fetch(f, datum("indian red"));
    bad |= say((uint32_t)v == 6 && LD2((uint32_t)(v >> 32), &t) == 0xcdcd && LD2((uint32_t)(v >> 32) + 4, &t) == 0x5c5c, "a value, its numbers in IRIX's order");
    bad |= say((uint32_t)dbm_fetch(f, datum("white")) == 6, "a key on the second page");
    bad |= say(dbm_fetch(f, datum("no such colour")) == 0, "an unknown key");
    for (v = dbm_firstkey(f); v; v = dbm_nextkey(f)) n++;
    bad |= say(n == 3, "all keys in turn");
    bad |= say(dbm_store(f, datum("new"), datum("x"), 1) < 0, "no writing");
    dbm_close(f);
    fd = open(pag, O_RDONLY); n = read(fd, after, sizeof after); close(fd);
    bad |= say(n == 2048 && !memcmp(after, page, 2048), "the file is as it was");
    unlink(pag); unlink(name);
    return bad;
}
