#!/usr/bin/env python3
"""The two solid 8-bit visuals of MFBX: black (pixel 0) covers, normal stacking, nothing left behind.  Needs a server started with
-sgi-planes and MFBX_DEBUG_PLANES=1 (the finished picture is then a pixmap that can be read)."""
import ctypes as C, re, subprocess, sys, time
X = C.CDLL('libX11.so.6'); V, U = C.c_void_p, C.c_ulong
for n in ('XOpenDisplay', 'XGetImage', 'XGetVisualInfo', 'XCreateGC'): getattr(X, n).restype = V
for n in ('XCreateColormap', 'XCreateWindow', 'XRootWindow', 'XGetPixel'): getattr(X, n).restype = U
X.XGetPixel.argtypes = [V, C.c_int, C.c_int]
class VI(C.Structure): _fields_ = [('visual', V), ('id', U), ('screen', C.c_int), ('depth', C.c_int), ('cls', C.c_int), ('r', U), ('g', U), ('b', U), ('n', C.c_int), ('bits', C.c_int)]
class At(C.Structure): _fields_ = [('bp', U), ('back', U), ('bop', U), ('border', U), ('bg', C.c_int), ('wg', C.c_int), ('bs', C.c_int), ('p', U), ('x', U), ('su', C.c_int), ('ev', C.c_long), ('no', C.c_long), ('over', C.c_int), ('cmap', U), ('cur', U)]
class Col(C.Structure): _fields_ = [('pixel', U), ('r', C.c_ushort), ('g', C.c_ushort), ('b', C.c_ushort), ('f', C.c_char), ('pad', C.c_char)]
d = V(X.XOpenDisplay(None)); root = X.XRootWindow(d, 0); bad = 0
def prop(n): return subprocess.run(['xprop', '-root', n], capture_output=True, text=True).stdout
listed = [int(x, 16) for x in re.findall(r'0x\w+', prop('SERVER_OVERLAY_VISUALS'))][::4]
n = C.c_int(); X.XGetVisualInfo.argtypes = [V, C.c_long, C.POINTER(VI), C.POINTER(C.c_int)]
l = C.cast(X.XGetVisualInfo(d, 0x0c, C.byref(VI(depth=8, cls=3)), C.byref(n)), C.POINTER(VI))
solid = [l[i] for i in range(n.value) if l[i].id not in listed]
def win(x, y, w, h, back, vis=None):
    a = At(back=back, over=1); m = 1 << 1 | 1 << 9
    if vis:
        a.cmap = X.XCreateColormap(d, U(root), V(vis.visual), 1); m |= 1 << 3 | 1 << 13
        for p, rgb in ((0, (0, 0, 0)), (9, (255, 0, 0))): X.XStoreColor(d, U(a.cmap), C.byref(Col(pixel=p, r=rgb[0] * 257, g=rgb[1] * 257, b=rgb[2] * 257, f=b'\7')))
    return X.XCreateWindow(d, U(root), x, y, w, h, 0, 8 if vis else 24, 1, V(vis.visual) if vis else None, U(m), C.byref(a))
def at(x, y):
    X.XSync(d, 0); time.sleep(.15); im = V(X.XGetImage(d, U(int(re.findall(r'0x\w+', prop('_MFBX_SCANOUT_PIXMAP'))[-1], 16)), x, y, 1, 1, U(0xffffffff), 2))
    return '%06x' % (X.XGetPixel(im, 0, 0) & 0xffffff)
def T(what, got, want):
    global bad; bad += got != want; print('%-4s %s%s' % ('ok' if got == want else 'FAIL', what, '' if got == want else ': %s, not %s' % (got, want)))
T('two solid visuals', len(solid), 2)
for v in solid:
    before = at(400, 120); g, r, b = win(50, 50, 300, 200, 0x00c000), win(150, 100, 300, 200, 9, v), win(250, 150, 300, 200, 0x0000ff)
    for w in (g, r, b): X.XMapRaised(d, U(w))
    gc = V(X.XCreateGC(d, U(r), 0, None)); X.XSetForeground(d, gc, U(0)); X.XFillRectangle(d, U(r), gc, 20, 60, 260, 30)
    T('0x%x over a normal window' % v.id, at(200, 120), 'ff0000'); T('its black covers', at(200, 175), '000000'); T('a normal window above it', at(300, 250), '0000ff')
    X.XRaiseWindow(d, U(r)); T('raised', at(300, 250), 'ff0000')
    X.XUnmapWindow(d, U(r)); T('gone: the window below', at(200, 120), '00c000'); T('gone: the window above', at(300, 250), '0000ff'); T('gone: the desktop', at(400, 120), before)
    for w in (g, r, b): X.XDestroyWindow(d, U(w))
print('ALL OK' if not bad else '%d wrong' % bad); sys.exit(bool(bad))
