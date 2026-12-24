/* IRIX's audio library (libaudio.so, dmedia/audio.h) for lifted programs: output ports over the host's ALSA.
 *
 * IRIX's own library talks to SGI's audio drivers, which are not here.  A port hands its frames, as 16-bit samples, to
 * the host's player (aplay) through a pipe, so no 32-bit ALSA library is needed; IRIX_AL_PLAYER replaces the command
 * (its %d are the rate and the number of channels).  Both the AL 2 names (alOpenPort) and the older ones (ALopenport)
 * are here.  Input ports are not: they read silence. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "../../../irix-re/recomp/tools/lift64_mem.h"

enum { FMT_INT = 1, FMT_FLOAT = 32, FMT_DOUBLE = 64 };
enum { P_RATE = 0x1000000d, R_OUT = 3, R_IN = 2 };
struct config { int channels, width, format, queue, device, fillpoint; double max; };
struct port { struct config c; int fd, pid, out, rate; double t0; long long frames; };

extern int setoserror(int);
static int trace = -1;
static int rate = 44100;
static void (*handler)(long, const char *, ...);

static void say(const char *fmt, ...)
{
    va_list a;
    if (trace < 0) trace = getenv("IRIX_AL_TRACE") != 0;
    if (!trace) return;
    va_start(a, fmt); fprintf(stderr, "libaudio: "); vfprintf(stderr, fmt, a); fputc('\n', stderr); va_end(a);
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec * 1e-9; }
static int fail(int code) { setoserror(code); return -1; }
#define AL_BAD_CONFIG 10
#define AL_BAD_PORT 9

struct config *alNewConfig(void)
{
    struct config *c = calloc(1, sizeof *c);
    if (c) { c->channels = 2; c->width = 2; c->format = FMT_INT; c->queue = 50000; c->device = R_OUT; c->max = 1.0; }
    return c;
}
int alFreeConfig(struct config *c) { free(c); return 0; }
#define FIELD(name, field) \
    int alSet##name(struct config *c, int v) { if (!c) return fail(AL_BAD_CONFIG); say("set " #name " %d", v); c->field = v; return 0; } \
    int alGet##name(struct config *c) { return c ? c->field : fail(AL_BAD_CONFIG); }
FIELD(Channels, channels) FIELD(Width, width) FIELD(SampFmt, format) FIELD(QueueSize, queue) FIELD(Device, device)
int alSetFloatMax(struct config *c, double m) { if (!c) return fail(AL_BAD_CONFIG); c->max = m; return 0; }
double alGetFloatMax(struct config *c) { return c ? c->max : 1.0; }

static int start(struct port *p)
{
    int v[2];
    char cmd[400];
    const char *player = getenv("IRIX_AL_PLAYER");
    if (pipe2(v, O_CLOEXEC)) return -1;
    /* a port that is open without sound is silence on IRIX and nothing to talk about; aplay calls it an underrun each time */
    if (!player) player = trace > 0 ? "exec aplay -q -t raw -f S16_LE -r %d -c %d --buffer-time=100000 -" : "exec aplay -q -t raw -f S16_LE -r %d -c %d --buffer-time=100000 - 2>/dev/null";
    snprintf(cmd, sizeof cmd, player, p->rate, p->c.channels);
    fcntl(v[1], F_SETPIPE_SZ, 16384);
    p->pid = fork();
    if (!p->pid) {
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, 0);
        signal(SIGPIPE, SIG_DFL);
        unsetenv("LD_PRELOAD");
        dup2(v[0], 0);
        execl("/bin/sh", "sh", "-c", cmd, (char *)0);
        _exit(127);
    }
    close(v[0]);
    if (p->pid < 0) { close(v[1]); return -1; }
    p->fd = v[1];
    return 0;
}
struct port *alOpenPort(const char *name, const char *dir, struct config *c)
{
    struct port *p = calloc(1, sizeof *p);
    if (!p) return 0;
    if (c) p->c = *c; else { struct config *d = alNewConfig(); p->c = *d; free(d); }
    p->out = !dir || LD1((uintptr_t)dir) != 'r';
    p->rate = rate;
    p->fd = -1;
    say("open \"%s\" %s: %d channels, width %d, format %d, queue %d, %d Hz", name ? name : "", p->out ? "out" : "in", p->c.channels, p->c.width, p->c.format, p->c.queue, p->rate);
    if (p->out && start(p)) { free(p); setoserror(errno); return 0; }
    return p;
}
int alZeroFrames(struct port *, int);
int alClosePort(struct port *p)
{
    if (!p) return fail(AL_BAD_PORT);
    say("close after %lld frames", p->frames);
    if (p->fd >= 0) {
        if (p->frames) alZeroFrames(p, p->rate / 5);                  /* silence last: an X-Fi was heard repeating the end of a sound */
        close(p->fd);                                                 /* the player plays what it has and ends */
        waitpid(p->pid, 0, 0);
    }
    free(p);
    return 0;
}

static int16_t clip(double v) { v *= 32767.0; return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }
static int16_t sample(const struct port *p, uintptr_t a, long k)
{
    lift_tag t;
    union { uint32_t u; float f; } f;
    union { uint64_t u; double d; } d;
    switch (p->c.format) {
    case FMT_FLOAT: f.u = LD4(a + 4 * k, &t); return clip(f.f / p->c.max);
    case FMT_DOUBLE: d.u = LD8(a + 8 * k, &t); return clip(d.d / p->c.max);
    }
    switch (p->c.width) {
    case 1: return (int16_t)((int8_t)LD1(a + k) * 256);
    case 4: { int32_t v = (int32_t)LD4(a + 4 * k, &t) >> 8; return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }
    }
    return (int16_t)LD2(a + 2 * k, &t);
}
int alWriteFrames(struct port *p, const void *buf, int frames)
{
    int16_t o[2048];
    long n, k = 0;
    if (!p || !p->out) return fail(AL_BAD_PORT);
    n = (long)frames * p->c.channels;
    if (!p->frames) p->t0 = now();
    while (k < n) {
        long m = 0;
        const char *b = (const char *)o;
        size_t left;
        while (m < 2048 && k < n) o[m++] = sample(p, (uintptr_t)buf, k++);
        for (left = (size_t)m * 2; left; ) {
            ssize_t w = write(p->fd, b, left);
            if (w < 0) { if (errno == EINTR) continue; say("the player is gone: %s", strerror(errno)); errno = 0; return 0; }
            b += w; left -= (size_t)w;
        }
    }
    p->frames += frames;
    return 0;
}
int alZeroFrames(struct port *p, int frames)
{
    char z[4096] = {0};
    long left = p ? (long)frames * p->c.channels * 2 : 0;
    while (left > 0) { ssize_t w = write(p->fd, z, left > 4096 ? 4096 : (size_t)left); if (w <= 0) break; left -= w; }
    if (p) p->frames += frames;
    return 0;
}
int alReadFrames(struct port *p, void *buf, int frames)              /* silence, at the pace of the sound */
{
    struct timespec t;
    size_t w = !p ? 0 : p->c.format == FMT_DOUBLE ? 8 : p->c.format == FMT_FLOAT || p->c.width == 4 ? 4 : (size_t)p->c.width, k;
    if (!p) return fail(AL_BAD_PORT);
    for (k = 0; k < w * (size_t)frames * (size_t)p->c.channels; k++) ST1((uintptr_t)buf + k, 0);
    t.tv_sec = frames / p->rate; t.tv_nsec = (long)((long long)(frames % p->rate) * 1000000000 / p->rate);
    nanosleep(&t, 0);
    p->frames += frames;
    return 0;
}
int alGetFilled(struct port *p)                                       /* frames not played yet, by the clock */
{
    long long played, left;
    if (!p) return fail(AL_BAD_PORT);
    played = p->frames ? (long long)((now() - p->t0) * p->rate) : 0;
    left = p->frames - played;
    if (left < 0) { left = 0; p->t0 = now() - (double)p->frames / p->rate; }
    return (int)(left > p->c.queue ? p->c.queue : left);
}
int alGetFillable(struct port *p) { return p ? p->c.queue - alGetFilled(p) : fail(AL_BAD_PORT); }
int alSetFillPoint(struct port *p, int n) { if (!p) return fail(AL_BAD_PORT); p->c.fillpoint = n; return 0; }
int alGetFillPoint(struct port *p) { return p ? p->c.fillpoint : fail(AL_BAD_PORT); }
int alGetFD(struct port *p) { return p ? p->fd : fail(AL_BAD_PORT); }
int alDiscardFrames(struct port *p, int n) { (void)p; return n; }
struct config *alGetConfig(struct port *p) { struct config *c = p ? malloc(sizeof *c) : 0; if (c) *c = p->c; return c; }
int alSetConfig(struct port *p, struct config *c) { if (!p || !c) return fail(AL_BAD_PORT); p->c.format = c->format; p->c.width = c->width; p->c.max = c->max; return 0; }
/* the number of the next frame that the program writes, and which frame is heard at what time (nanoseconds) */
int alGetFrameNumber(struct port *p, uint64_t *n) { if (!p) return fail(AL_BAD_PORT); if (n) ST8((uintptr_t)n, (uint64_t)p->frames, 0); return 0; }
int alGetFrameTime(struct port *p, uint64_t *n, uint64_t *t)
{
    if (!p) return fail(AL_BAD_PORT);
    if (n) ST8((uintptr_t)n, (uint64_t)(p->frames - alGetFilled(p)), 0);
    if (t) ST8((uintptr_t)t, (uint64_t)(now() * 1e9), 0);
    return 0;
}
int alGetStatus(struct port *p) { (void)p; return 0; }

/* parameters: struct { int param; 64-bit value; short sizeIn, sizeOut; } */
int alGetParams(int res, void *pv, int n)
{
    int k;
    lift_tag t;
    for (k = 0; k < n; k++) {
        uintptr_t a = (uintptr_t)pv + 24 * (uintptr_t)k;
        int id = (int)LD4(a, &t);
        say("get parameter %#x of %d", id, res);
        if (id == P_RATE) { ST8(a + 8, (uint64_t)rate << 32, 0); ST2(a + 18, 1, 0); }     /* a fixed-point number, 32.32 */
        else { ST8(a + 8, 0, 0); ST2(a + 18, (uint16_t)-1, 0); }
    }
    return n;
}
int alSetParams(int res, void *pv, int n)
{
    int k;
    lift_tag t;
    for (k = 0; k < n; k++) {
        uintptr_t a = (uintptr_t)pv + 24 * (uintptr_t)k;
        if ((int)LD4(a, &t) == P_RATE) { int r = (int)(LD8(a + 8, &t) >> 32); if (r >= 4000 && r <= 192000) rate = r; }
        ST2(a + 18, 1, 0);
    }
    say("set %d parameters of %d, rate %d", n, res, rate);
    return n;
}
int alGetResourceByName(int sys, const char *name, int type) { (void)sys; say("resource \"%s\" of type %#x", name ? name : "", type); return R_OUT; }
int alIsSubtype(int type, int res) { (void)type; (void)res; return 1; }
int alQueryValues(int res, int param, void *set, int n, void *q, int nq) { (void)res; (void)param; (void)set; (void)n; (void)q; (void)nq; return 0; }
const char *alGetErrorString(int e) { return e == AL_BAD_CONFIG ? "Bad config" : e == AL_BAD_PORT ? "Bad port" : strerror(e); }
void *alSetErrorHandler(void *h) { void *o = (void *)handler; handler = (void (*)(long, const char *, ...))h; return o; }
double alFixedToDouble(long long v) { return (double)v / 4294967296.0; }
long long alDoubleToFixed(double v) { return (long long)(v * 4294967296.0); }

/* the older interface: samples instead of frames, a pair of ints per parameter */
struct config *ALnewconfig(void) { return alNewConfig(); }
int ALfreeconfig(struct config *c) { return alFreeConfig(c); }
int ALsetchannels(struct config *c, long v) { return alSetChannels(c, (int)v); }
int ALsetwidth(struct config *c, long v) { return alSetWidth(c, (int)v); }
int ALsetsampfmt(struct config *c, long v) { return alSetSampFmt(c, (int)v); }
int ALsetqueuesize(struct config *c, long v) { return alSetQueueSize(c, (int)(v / (c && c->channels ? c->channels : 1))); }
int ALsetfloatmax(struct config *c, double v) { return alSetFloatMax(c, v); }
long ALgetchannels(struct config *c) { return alGetChannels(c); }
long ALgetwidth(struct config *c) { return alGetWidth(c); }
long ALgetsampfmt(struct config *c) { return alGetSampFmt(c); }
long ALgetqueuesize(struct config *c) { return c ? c->queue * c->channels : -1; }
struct port *ALopenport(const char *n, const char *d, struct config *c) { return alOpenPort(n, d, c); }
int ALcloseport(struct port *p) { return alClosePort(p); }
long ALwritesamps(struct port *p, void *b, long n) { return p ? alWriteFrames(p, b, (int)(n / p->c.channels)) : -1; }
long ALreadsamps(struct port *p, void *b, long n) { return p ? alReadFrames(p, b, (int)(n / p->c.channels)) : -1; }
long ALgetfilled(struct port *p) { return p ? (long)alGetFilled(p) * p->c.channels : -1; }
long ALgetfillable(struct port *p) { return p ? (long)alGetFillable(p) * p->c.channels : -1; }
int ALsetfillpoint(struct port *p, long n) { return p ? alSetFillPoint(p, (int)(n / p->c.channels)) : fail(AL_BAD_PORT); }
long ALgetfillpoint(struct port *p) { return p ? (long)alGetFillPoint(p) * p->c.channels : -1; }
int ALgetfd(struct port *p) { return alGetFD(p); }
struct config *ALgetconfig(struct port *p) { return alGetConfig(p); }
int ALsetconfig(struct port *p, struct config *c) { return alSetConfig(p, c); }
void *ALseterrorhandler(void *h) { return alSetErrorHandler(h); }
int ALgetparams(long dev, uintptr_t v, long n)
{
    long k;
    lift_tag t;
    (void)dev;
    for (k = 0; k + 1 < n; k += 2) {
        unsigned id = LD4(v + 4 * (uintptr_t)k, &t);
        ST4(v + 4 * (uintptr_t)k + 4, id == 3 || id == 4 ? (uint32_t)rate : 0, 0);        /* AL_INPUT_RATE, AL_OUTPUT_RATE */
    }
    return 0;
}
int ALsetparams(long dev, uintptr_t v, long n)
{
    long k;
    lift_tag t;
    (void)dev;
    for (k = 0; k + 1 < n; k += 2) if (LD4(v + 4 * (uintptr_t)k, &t) == 4) { int r = (int)LD4(v + 4 * (uintptr_t)k + 4, &t); if (r >= 4000 && r <= 192000) rate = r; }
    return 0;
}
/* patching inputs to outputs, and the range of a parameter: there is one output here, with nothing to set (audiostate, apanel) */
int alConnect(int from, int to, void *pv, int n) { (void)from; (void)to; (void)pv; (void)n; return fail(0); }
int alDisconnect(int res) { (void)res; return fail(0); }
int alGetParamInfo(int res, int param, void *info) { (void)res; (void)param; (void)info; return fail(0); }
