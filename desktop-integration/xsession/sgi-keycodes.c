/* sgi-keycodes.so : Chromium programs (Electron too) on SGI's X server.
 * SGI's server numbers the keys its own way: left Control is 10, and on a PC server 10 is the 1 key.  Chromium goes by the PC's numbers for
 * the "physical key" that it hands to pages, so left Control arrived as Ctrl+1.  SGI's programs need SGI's numbers, so the server keeps them.
 * Loaded with LD_PRELOAD, this puts the server's own numbers into Chromium's table when the program starts, in memory only.  It does nothing
 * on another server, in a program without the table, or when the table does not look as expected.
 * gcc -O2 -shared -fPIC -o sgi-keycodes.so sgi-keycodes.c -ldl		SGIKEYS_LOG=1 tells what it did */
#define _GNU_SOURCE
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <dlfcn.h>
#include <link.h>
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
struct row { unsigned usb; int native; const char *code; };
static const struct { unsigned short k; KeySym s; } keys[] = {
    { KEY_ESC, XK_Escape }, { KEY_1, '1' }, { KEY_2, '2' }, { KEY_3, '3' }, { KEY_4, '4' }, { KEY_5, '5' }, { KEY_6, '6' }, { KEY_7, '7' }, { KEY_8, '8' }, { KEY_9, '9' }, { KEY_0, '0' }, { KEY_MINUS, '-' }, { KEY_EQUAL, '=' }, { KEY_BACKSPACE, XK_BackSpace }, { KEY_TAB, XK_Tab },
    { KEY_Q, 'q' }, { KEY_W, 'w' }, { KEY_E, 'e' }, { KEY_R, 'r' }, { KEY_T, 't' }, { KEY_Y, 'y' }, { KEY_U, 'u' }, { KEY_I, 'i' }, { KEY_O, 'o' }, { KEY_P, 'p' }, { KEY_LEFTBRACE, '[' }, { KEY_RIGHTBRACE, ']' }, { KEY_ENTER, XK_Return }, { KEY_LEFTCTRL, XK_Control_L },
    { KEY_A, 'a' }, { KEY_S, 's' }, { KEY_D, 'd' }, { KEY_F, 'f' }, { KEY_G, 'g' }, { KEY_H, 'h' }, { KEY_J, 'j' }, { KEY_K, 'k' }, { KEY_L, 'l' }, { KEY_SEMICOLON, ';' }, { KEY_APOSTROPHE, '\'' }, { KEY_GRAVE, '`' }, { KEY_LEFTSHIFT, XK_Shift_L }, { KEY_BACKSLASH, '\\' },
    { KEY_Z, 'z' }, { KEY_X, 'x' }, { KEY_C, 'c' }, { KEY_V, 'v' }, { KEY_B, 'b' }, { KEY_N, 'n' }, { KEY_M, 'm' }, { KEY_COMMA, ',' }, { KEY_DOT, '.' }, { KEY_SLASH, '/' }, { KEY_RIGHTSHIFT, XK_Shift_R }, { KEY_LEFTALT, XK_Alt_L }, { KEY_SPACE, ' ' }, { KEY_CAPSLOCK, XK_Caps_Lock },
    { KEY_F1, XK_F1 }, { KEY_F2, XK_F2 }, { KEY_F3, XK_F3 }, { KEY_F4, XK_F4 }, { KEY_F5, XK_F5 }, { KEY_F6, XK_F6 }, { KEY_F7, XK_F7 }, { KEY_F8, XK_F8 }, { KEY_F9, XK_F9 }, { KEY_F10, XK_F10 }, { KEY_F11, XK_F11 }, { KEY_F12, XK_F12 },
    { KEY_RIGHTCTRL, XK_Control_R }, { KEY_RIGHTALT, XK_Alt_R }, { KEY_HOME, XK_Home }, { KEY_UP, XK_Up }, { KEY_PAGEUP, XK_Prior }, { KEY_LEFT, XK_Left }, { KEY_RIGHT, XK_Right }, { KEY_END, XK_End }, { KEY_DOWN, XK_Down }, { KEY_PAGEDOWN, XK_Next }, { KEY_INSERT, XK_Insert }, { KEY_DELETE, XK_Delete },
    { KEY_KP0, XK_KP_Insert }, { KEY_KP1, XK_KP_End }, { KEY_KP2, XK_KP_Down }, { KEY_KP3, XK_KP_Next }, { KEY_KP4, XK_KP_Left }, { KEY_KP5, XK_KP_Begin }, { KEY_KP6, XK_KP_Right }, { KEY_KP7, XK_KP_Home }, { KEY_KP8, XK_KP_Up }, { KEY_KP9, XK_KP_Prior }, { KEY_KPDOT, XK_KP_Delete },
    { KEY_KPENTER, XK_KP_Enter }, { KEY_KPPLUS, XK_KP_Add }, { KEY_KPMINUS, XK_KP_Subtract }, { KEY_KPASTERISK, XK_KP_Multiply }, { KEY_KPSLASH, XK_KP_Divide }, { KEY_NUMLOCK, XK_Num_Lock }, { KEY_SCROLLLOCK, XK_Scroll_Lock }, { KEY_PAUSE, XK_Pause }, { KEY_SYSRQ, XK_Print } };
static struct { char *at; size_t n; } data;
static int find_data(struct dl_phdr_info *i, size_t n, void *u) { int k; for (k = 0; k < i->dlpi_phnum; k++) if (i->dlpi_phdr[k].p_type == PT_GNU_RELRO) { data.at = (char *)i->dlpi_addr + i->dlpi_phdr[k].p_vaddr; data.n = i->dlpi_phdr[k].p_memsz; } return 1; }      /* the first one is the program itself */
static struct row *table(int *rows)
{   char *p, *end = data.at + data.n - 2 * sizeof(struct row); struct row *found = 0, *r;
    for (p = data.at; p < end; p += 8) { r = (struct row *)p; if (r->usb == 0x070004 && r->native == KEY_A + 8 && r[1].usb == 0x070005 && r[1].native == KEY_B + 8) { if (found) return 0; found = r; } }
    if (!found) return 0;
    #define FITS(x) ((char *)(x) >= data.at && (char *)((x) + 1) <= data.at + data.n && (x)->usb < 0x0d0000 && (x)->native >= 0 && (x)->native < 0x400)
    for (r = found; FITS(r - 1); r--) ; for (*rows = 0; FITS(r + *rows); ++*rows) ;
    return *rows > 150 && *rows < 400 ? r : 0; }
static void __attribute__((constructor)) start(void)
{   struct row *t; int rows, i, k, set = 0, off = 0, log = getenv("SGIKEYS_LOG") != 0; void *x; Display *d; Display *(*open_)(const char *); int (*close_)(Display *); char *(*vendor)(Display *); KeyCode (*code)(Display *, KeySym); unsigned char sgi[256] = { 0 }; long pg = sysconf(_SC_PAGESIZE); char *a, *b;
    if (!getenv("DISPLAY")) return;
    dl_iterate_phdr(find_data, 0); if (!data.at || !(t = table(&rows))) return;
    unsetenv("LD_PRELOAD");                                /* its helpers get their keys from this process; other programs have no use for it */
    if (!(x = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL))) return;
    *(void **)&open_ = dlsym(x, "XOpenDisplay"); *(void **)&close_ = dlsym(x, "XCloseDisplay"); *(void **)&vendor = dlsym(x, "XServerVendor"); *(void **)&code = dlsym(x, "XKeysymToKeycode");
    if (!open_ || !close_ || !vendor || !code || !(d = open_(0))) return;
    if (!strstr(vendor(d), "Silicon Graphics")) { close_(d); if (log) fprintf(stderr, "sgi-keycodes: another server, nothing to do\n"); return; }
    for (i = 0; i < (int)(sizeof keys / sizeof *keys); i++) sgi[keys[i].k + 8] = code(d, keys[i].s);
    close_(d); if (sgi[KEY_A + 8] == KEY_A + 8 || !sgi[KEY_A + 8] || !sgi[KEY_LEFTCTRL + 8]) return;                    /* PC numbers after all */
    a = (char *)((unsigned long)t & -pg); b = (char *)(((unsigned long)(t + rows) + pg - 1) & -pg);
    if (mprotect(a, b - a, PROT_READ | PROT_WRITE)) return;
    for (i = 0; i < rows; i++) if ((k = t[i].native)) { t[i].native = k < 256 ? sgi[k] : 0; if (t[i].native) set++; else off++; }
    mprotect(a, b - a, PROT_READ);
    if (log) fprintf(stderr, "sgi-keycodes: %d rows, %d keys with SGI's numbers, %d that this server does not have\n", rows, set, off); }
