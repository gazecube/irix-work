/* gfxinfo - display graphics subsystems information
 *
 * The /usr/gfx/gfxinfo of IRIX for the graphics cards of this machine, with the
 * original's output structure.  System Manager prints it as "More Graphics Info".
 * Everything comes from the kernel (DRM ioctls, sysfs) and pci.ids; a line is
 * left out where the driver does not say.
 */
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <amdgpu_drm.h>
#include <nouveau_drm.h>
#include <radeon_drm.h>

static int read_file(const char *path, char *buf, size_t n)
{
    FILE *f = fopen(path, "r");
    size_t k;
    buf[0] = 0;
    if (!f) return -1;
    k = fread(buf, 1, n - 1, f);
    fclose(f);
    buf[k] = 0;
    while (k && isspace((unsigned char)buf[k - 1])) buf[--k] = 0;
    return 0;
}

static int card_file(int card, const char *name, char *buf, size_t n)
{
    char p[PATH_MAX];
    snprintf(p, sizeof(p), "/sys/class/drm/card%d/device/%s", card, name);
    return read_file(p, buf, n);
}

/* pci.ids: "TU106 [GeForce RTX 2060 Rev. A]" is the chip and the board */
static void pci_name(unsigned vendor, unsigned device, char *chip, char *board, size_t n)
{
    static const char *paths[] = { "/usr/share/hwdata/pci.ids", "/usr/share/misc/pci.ids", "/usr/share/pci.ids", NULL };
    char line[512], v[8], d[8], *b, *e;
    int i, in_vendor = 0;
    FILE *f = NULL;
    snprintf(v, sizeof(v), "%04x", vendor);
    snprintf(d, sizeof(d), "%04x", device);
    snprintf(chip, n, "%s:%s", v, d);
    board[0] = 0;
    for (i = 0; paths[i] && !f; ++i) f = fopen(paths[i], "r");
    if (!f) return;
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\n")] = 0;
        if (line[0] == '#' || !line[0]) continue;
        if (line[0] != '\t') {
            if (in_vendor) break;
            in_vendor = !strncasecmp(line, v, 4) && line[4] == ' ';
        } else if (in_vendor && line[1] != '\t' && !strncasecmp(line + 1, d, 4)) {
            b = strchr(line + 7, '[');
            e = strrchr(line, ']');
            if (b && e && e > b) {
                *e = 0;
                snprintf(board, n, "%s", b + 1);
                while (b > line + 7 && b[-1] == ' ') b--;
                *b = 0;
            }
            snprintf(chip, n, "%s", line + 7);
            break;
        }
    }
    fclose(f);
}

static int nv_param(int fd, int param, uint64_t *v)
{
    struct drm_nouveau_getparam g = { .param = param };
    if (drmCommandWriteRead(fd, DRM_NOUVEAU_GETPARAM, &g, sizeof(g))) return -1;
    *v = g.value;
    return 0;
}

/* The driver counts the units that are switched on in this very card (GPCs and
 * TPCs); how many cores one of them has is a property of the chip's generation. */
static void show_nouveau(int fd)
{
    uint64_t chip = 0, units = 0, mem = 0;
    int gpc, tpc, sm = 0, per = 0, rt = 0, tensor = 0;
    if (!nv_param(fd, NOUVEAU_GETPARAM_CHIPSET_ID, &chip) && !nv_param(fd, NOUVEAU_GETPARAM_GRAPH_UNITS, &units)) {
        gpc = units & 0xff;
        tpc = units >> 8 & 0xffff;
        if (chip >= 0xe0 && chip < 0x110) { sm = 1; per = 192; }           /* Kepler */
        else if (chip >= 0x110 && chip < 0x130) { sm = 1; per = 128; }     /* Maxwell */
        else if (chip == 0x130) { sm = 2; per = 64; }                      /* Pascal, GP100 */
        else if (chip > 0x130 && chip < 0x140) { sm = 1; per = 128; }      /* Pascal */
        else if (chip >= 0x140 && chip < 0x170) { sm = 2; per = 64; }      /* Volta, Turing */
        else if (chip == 0x170) { sm = 2; per = 64; }                      /* Ampere, GA100 */
        else if (chip > 0x170 && chip < 0x1a0) { sm = 2; per = 128; }      /* Ampere, Ada */
        rt = (chip >= 0x162 && chip <= 0x166) || (chip > 0x170 && chip < 0x1a0);
        tensor = rt || chip == 0x140 || chip == 0x170;
        if (tpc && per) {
            printf("\t%d shader cores", tpc * sm * per);
            if (rt) printf(", %d RT cores", tpc * sm);
            if (tensor) printf(", %d tensor cores", tpc * sm * 4);
            printf("\n");
        }
        if (tpc) printf("\t%d GPC%s, %d TPCs%s", gpc, gpc == 1 ? "" : "s", tpc, per ? "" : "\n");
        if (tpc && per) printf(", %d SMs\n", tpc * sm);
    }
    if (!nv_param(fd, NOUVEAU_GETPARAM_FB_SIZE, &mem) && mem)
        printf("\t%lluMB memory\n", (unsigned long long)(mem >> 20));
}

static const char *amd_vram(unsigned t)
{
    static const char *names[] = { "", "GDDR1 ", "DDR2 ", "GDDR3 ", "GDDR4 ", "GDDR5 ", "HBM ", "DDR3 ", "DDR4 ", "GDDR6 ", "DDR5 ", "LPDDR4 ", "LPDDR5 " };
    return t < sizeof(names) / sizeof(names[0]) ? names[t] : "";
}

static void show_amdgpu(int fd)
{
    struct drm_amdgpu_info_device dev;
    struct drm_amdgpu_info_vram_gtt mem;
    struct drm_amdgpu_info q;
    memset(&q, 0, sizeof(q));
    memset(&dev, 0, sizeof(dev));
    memset(&mem, 0, sizeof(mem));
    q.return_pointer = (uintptr_t)&dev;
    q.return_size = sizeof(dev);
    q.query = AMDGPU_INFO_DEV_INFO;
    if (!drmCommandWrite(fd, DRM_AMDGPU_INFO, &q, sizeof(q))) {
        printf("\t%u shader cores, %u compute units", dev.cu_active_number * 64, dev.cu_active_number);
        printf("\n\t%u shader engines, %u render backends\n", dev.num_shader_engines, dev.num_rb_pipes);
        printf("\tGPU clock %llu MHz, memory clock %llu MHz\n",
               (unsigned long long)dev.max_engine_clock / 1000, (unsigned long long)dev.max_memory_clock / 1000);
    }
    q.return_pointer = (uintptr_t)&mem;
    q.return_size = sizeof(mem);
    q.query = AMDGPU_INFO_VRAM_GTT;
    if (!drmCommandWrite(fd, DRM_AMDGPU_INFO, &q, sizeof(q)) && mem.vram_size) {
        printf("\t%lluMB %smemory", (unsigned long long)(mem.vram_size >> 20), amd_vram(dev.vram_type));
        if (dev.vram_bit_width) printf(", %u bit", dev.vram_bit_width);
        printf("\n");
    }
}

static int radeon_param(int fd, unsigned what, uint32_t *v)
{
    struct drm_radeon_info q = { .request = what, .value = (uintptr_t)v };
    return drmCommandWriteRead(fd, DRM_RADEON_INFO, &q, sizeof(q));
}

static void show_radeon(int fd)
{
    struct drm_radeon_gem_info mem;
    uint32_t v = 0;
    if (!radeon_param(fd, RADEON_INFO_ACTIVE_CU_COUNT, &v) && v) printf("\t%u shader cores, %u compute units\n", v * 64, v);
    v = 0;
    if (!radeon_param(fd, RADEON_INFO_NUM_BACKENDS, &v) && v) printf("\t%u render backends\n", v);
    v = 0;
    if (!radeon_param(fd, RADEON_INFO_MAX_SCLK, &v) && v) printf("\tGPU clock %u MHz\n", v / 1000);
    memset(&mem, 0, sizeof(mem));
    if (!drmCommandWriteRead(fd, DRM_RADEON_GEM_INFO, &mem, sizeof(mem)) && mem.vram_size)
        printf("\t%lluMB memory\n", (unsigned long long)(mem.vram_size >> 20));
}

static void show_link(int card)
{
    char s[64], w[16], ms[64], mw[16];
    if (card_file(card, "current_link_speed", s, sizeof(s)) || card_file(card, "current_link_width", w, sizeof(w)) || atoi(w) <= 0) return;
    printf("\tPCI Express x%s, %.*s GT/s", w, (int)strcspn(s, " "), s);
    if (card_file(card, "max_link_speed", ms, sizeof(ms))) ms[0] = 0;
    if (atof(ms) < atof(s)) strcpy(ms, s);          /* noted before the driver switched a second generation card (Radeon HD 6770) up */
    if (!card_file(card, "max_link_width", mw, sizeof(mw)) &&
        (strcmp(s, ms) || strcmp(w, mw)))
        printf(" (card: x%s, %.*s GT/s)", mw, (int)strcspn(ms, " "), ms);
    printf("\n");
}

/* the name a monitor gives itself (EDID descriptor 0xfc) */
static void monitor_name(int fd, drmModeConnector *c, char *out, size_t n)
{
    int i, k;
    snprintf(out, n, "Unknown");
    for (i = 0; i < c->count_props; ++i) {
        drmModePropertyRes *p = drmModeGetProperty(fd, c->props[i]);
        if (p && !strcmp(p->name, "EDID") && c->prop_values[i]) {
            drmModePropertyBlobRes *b = drmModeGetPropertyBlob(fd, c->prop_values[i]);
            const unsigned char *e = b ? b->data : NULL;
            for (k = 54; e && b->length >= 128 && k <= 108; k += 18)
                if (!e[k] && !e[k + 1] && e[k + 3] == 0xfc) {
                    snprintf(out, n, "%.13s", (const char *)e + k + 5);
                    out[strcspn(out, "\n")] = 0;
                }
            if (b) drmModeFreePropertyBlob(b);
        }
        if (p) drmModeFreeProperty(p);
    }
}

static double refresh(const drmModeModeInfo *m)
{
    double hz = m->htotal && m->vtotal ? m->clock * 1000.0 / m->htotal / m->vtotal : m->vrefresh;
    if (m->flags & DRM_MODE_FLAG_INTERLACE) hz *= 2;
    if (m->flags & DRM_MODE_FLAG_DBLSCAN) hz /= 2;
    return hz;
}

/* One channel per monitor in use: SGI's name for a display output */
static void show_channels(int fd)
{
    drmModeRes *r = drmModeGetResources(fd);
    int i, ch = 0;
    if (!r) return;
    for (i = 0; i < r->count_connectors; ++i) {
        drmModeConnector *c = drmModeGetConnectorCurrent(fd, r->connectors[i]);
        drmModeEncoder *e = c && c->encoder_id ? drmModeGetEncoder(fd, c->encoder_id) : NULL;
        drmModeCrtc *t = e && e->crtc_id ? drmModeGetCrtc(fd, e->crtc_id) : NULL;
        if (c && c->connection == DRM_MODE_CONNECTED) {
            char name[32];
            const char *type = drmModeGetConnectorTypeName(c->connector_type);
            monitor_name(fd, c, name, sizeof(name));
            printf("\tMonitor %d type: %s (%s-%u)\n", ch, name, type ? type : "output", c->connector_type_id);
            if (t && t->mode_valid) {
                printf("\tChannel %d:\n", ch);
                printf("\t Origin = (%u,%u)\n", t->x, t->y);
                printf("\t Video Output: %u pixels, %u lines, %.2fHz\n", t->mode.hdisplay, t->mode.vdisplay, refresh(&t->mode));
            }
            ch++;
        }
        if (t) drmModeFreeCrtc(t);
        if (e) drmModeFreeEncoder(e);
        if (c) drmModeFreeConnector(c);
    }
    drmModeFreeResources(r);
}

int main(void)
{
    int card, board_no = 0;
    for (card = 0; card < 16; ++card) {
        char path[64], v[16], d[16], chip[256], board[256];
        unsigned vendor, device;
        drmVersion *ver;
        int fd;
        if (card_file(card, "vendor", v, sizeof(v)) || card_file(card, "device", d, sizeof(d))) continue;
        vendor = strtoul(v, NULL, 16);
        device = strtoul(d, NULL, 16);
        pci_name(vendor, device, chip, board, sizeof(chip));
        printf("Graphics board %d is \"%s\" graphics.\n", board_no++, chip);
        if (board[0]) printf("\t%s\n", board);
        snprintf(path, sizeof(path), "/dev/dri/card%d", card);
        fd = open(path, O_RDWR | O_CLOEXEC);
        ver = fd >= 0 ? drmGetVersion(fd) : NULL;
        if (ver) {
            printf("\t%s kernel driver %d.%d.%d\n", ver->name, ver->version_major, ver->version_minor, ver->version_patchlevel);
            /* the first to open a card becomes its master; hand that back at once */
            drmDropMaster(fd);
            if (!strcmp(ver->name, "nouveau")) show_nouveau(fd);
            else if (!strcmp(ver->name, "amdgpu")) show_amdgpu(fd);
            else if (!strcmp(ver->name, "radeon")) show_radeon(fd);
        }
        show_link(card);
        if (fd >= 0) show_channels(fd);
        if (ver) drmFreeVersion(ver);
        if (fd >= 0) close(fd);
    }
    if (!board_no) { fprintf(stderr, "gfxinfo: no graphics boards found\n"); return 1; }
    return 0;
}
