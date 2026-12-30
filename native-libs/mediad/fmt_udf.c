/*
 * fmt_udf.so: UDF discs (DVD-ROM, Blu-ray) for SGI's mediad, which came before them.
 *
 * mediad loads every /usr/lib/devicelib/fmt_*.so and calls inspect() in each.  This one is written in C against the
 * converted (native) mediad: its C++ functions under the names SGI's compiler gave them, a Device through its table.
 *
 * The desktop makes the type of the icon out of the kind of file system: cdrom.bluray, cdrom.dvdvideo, cdrom.udf.
 */
#include <string.h>

enum { FMT_ISO = 8, WHOLE_DISK = -1, SECTOR = 2048, MANY = 16 };

/* struct mntent of IRIX */
struct sgi_mntent { const char *fsname, *dir, *type, *opts; int freq, passno; };

/* an entry of SGI's table of virtual functions */
struct vfunc { int delta, index; int (*func)(); };
enum { DEV_NAME = 5, FEATURES = 6, CAPACITY = 13, SECTOR_SIZE = 14, HAS_AUDIO = 16, READ_DATA = 17 };
#define DEVICE_VTBL     0x0c    /* where they are in a Device, and Partition's Device */
#define DEVICE_ADDRESS  0x14
#define PARTITION_DEVICE 0x30

extern void info__3LogSGPCce(const char *, ...);
extern void *__ct__16PartitionAddressGRC13DeviceAddress11FormatIndexi(void *, const void *, int, int);
extern void __dt__16PartitionAddressGv(void *, int);
extern void *create__9PartitionSGRC16PartitionAddressP6DeviceUiULT4PCc(void *, void *, int, int, int, const char *);
extern void *create__12SimpleVolumeSGP9PartitionRC6mntentPCc(void *, const struct sgi_mntent *, const char *);

#define VFUNC(o, n) ((struct vfunc *)(*(char **)((char *)(o) + DEVICE_VTBL) + 12 * (n)))
#define CALL(o, n, ...) (VFUNC(o, n)->func((char *)(o) + VFUNC(o, n)->delta, ##__VA_ARGS__))

/* MANY sectors at a time: SGI's driver tries to change the sector size of the drive before and after every call */
static int read_sectors(void *dev, unsigned char *buf, int sector)
{
    return CALL(dev, READ_DATA, buf, sector, MANY, SECTOR);
}

static unsigned le16(const unsigned char *p) { return p[0] | p[1] << 8; }

/* the name of the disc: a dstring (kind of characters, characters, length in the last byte) */
static void disc_name(const unsigned char *d, int size, char *out)
{
    int i, len = d[size - 1], wide = d[0] == 16;

    if (len > size - 1)
        len = size - 1;
    for (i = 1; i + wide < len; i += 1 + wide)
        *out++ = wide && d[i] ? '?' : d[i + wide];
    *out = 0;
}

/* Is there a directory of this name near the start of the disc?  They all have their root directory there. */
static int has_name(const unsigned char *buf, const char *name)
{
    int i, n = strlen(name);

    for (i = 38; i + n < SECTOR; i++)
        if (buf[i] == 8 && !memcmp(buf + i + 1, name, n))
            return 1;
    return 0;
}

void inspect(void *dso, void *dev)
{
    unsigned char buf[MANY * SECTOR], *b;
    char label[128] = "UDF";
    const char *kind = "udf";
    struct sgi_mntent mnt = { 0, 0, "udf", 0, 0, 0 };
    char address[64];           /* a PartitionAddress is 32 bytes */
    void *part, *pdev;
    int s, i, found = 0;

    if (!(CALL(dev, FEATURES) & 1 << FMT_ISO) || (CALL(dev, HAS_AUDIO) & 0xff))
        return;

    /* what is on the disc is told from sector 16 on; a disc with ISO 9660 as well is fmt_iso's */
    if (read_sectors(dev, buf, 16) != 0)
        return;
    for (b = buf; b < buf + 8 * SECTOR && !found; b += SECTOR)
        if (!memcmp(b + 1, "NSR02", 5) || !memcmp(b + 1, "NSR03", 5))
            found = 1;
        else if (memcmp(b + 1, "BEA01", 5) && memcmp(b + 1, "BOOT2", 5))
            return;
    if (!found)
        return;

    if (read_sectors(dev, buf, 32) == 0)        /* primary volume descriptor */
        for (b = buf; b < buf + sizeof buf; b += SECTOR)
            if (le16(b) == 1) {
                if (b[24])
                    disc_name(b + 24, 32, label);
                break;
            }

    for (s = 256, found = 0; s < 640 && !found; s += MANY) {    /* the first directory (257) is the root */
        if (read_sectors(dev, buf, s) != 0)
            break;
        for (i = 0; i < MANY && !found; i++)
            if (le16(buf + i * SECTOR) == 257) {
                found = 1;
                if (has_name(buf + i * SECTOR, "BDMV"))
                    kind = "bluray";
                else if (has_name(buf + i * SECTOR, "VIDEO_TS"))
                    kind = "dvdvideo";
            }
    }

    info__3LogSGPCce("device has UDF filesystem, \"%s\", %s.", label, kind);
    __ct__16PartitionAddressGRC13DeviceAddress11FormatIndexi(address, (char *)dev + DEVICE_ADDRESS, FMT_ISO, WHOLE_DISK);
    part = create__9PartitionSGRC16PartitionAddressP6DeviceUiULT4PCc(address, dev, SECTOR, 0, CALL(dev, CAPACITY), kind);
    pdev = *(void **)((char *)part + PARTITION_DEVICE);
    mnt.type = kind;            /* the icon is made from this one; our /etc/mount knows them */
    mnt.fsname = (const char *)CALL(pdev, DEV_NAME, FMT_ISO, WHOLE_DISK);
    create__12SimpleVolumeSGP9PartitionRC6mntentPCc(part, &mnt, label);
    __dt__16PartitionAddressGv(address, 2);
}
