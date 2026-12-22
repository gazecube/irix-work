#ifndef IRIX_X11_XKB_EVENT_H
#define IRIX_X11_XKB_EVENT_H
#include <X11/XKBlib.h>
/* XKB extension events have a different layout from core XAnyEvent.
 * Convert the pointer/long fields explicitly to the N32 big-endian ABI. */
static int irix_x11_write_xkb_bell(IrixGuestRuntime *rt, IrixGuestAddr out,
                                 IrixGuestAddr display, const XEvent *event)
{
    int opcode, base, error, major = XkbMajorVersion, minor = XkbMinorVersion;
    const XkbBellNotifyEvent *bell;
    if (event->type < LASTEvent || !event->xany.display ||
        !XkbQueryExtension(event->xany.display, &opcode, &base, &error, &major, &minor) ||
        event->type != base) return 0;
    bell = &((const XkbEvent *)event)->bell;
    if (bell->xkb_type != XkbBellNotify) return 0;
#define W(offset, value) irix_guest_write32be(rt, out + (offset), (uint32_t)(value))
    W(0, bell->type); W(4, bell->serial); W(8, bell->send_event);
    W(12, display); W(16, bell->time); W(20, bell->xkb_type);
    W(24, bell->device); W(28, bell->percent); W(32, bell->pitch);
    W(36, bell->duration); W(40, bell->bell_class); W(44, bell->bell_id);
    W(48, bell->name); W(52, bell->window); W(56, bell->event_only);
#undef W
    return 1;
}
#endif
