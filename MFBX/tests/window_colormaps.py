#!/usr/bin/env python3
"""window_colormaps.py : each window in an 8-bit layer is shown through its own colormap.

Needs a server started with -sgi-planes and MFBX_DEBUG_PLANES=1 (the finished picture is then a pixmap that can be read)."""
import ctypes as C, re, subprocess, sys, time
X = C.CDLL('libX11.so.6'); U = C.c_ulong; V = C.c_void_p
for n in ('XOpenDisplay', 'XGetImage', 'XGetVisualInfo'): getattr(X, n).restype = V
for n in ('XDefaultRootWindow', 'XCreateWindow', 'XCreateColormap', 'XGetPixel'): getattr(X, n).restype = U
class VI(C.Structure): _fields_ = [('visual', V), ('id', U), ('screen', C.c_int), ('depth', C.c_int), ('cls', C.c_int), ('r', U), ('g', U), ('b', U), ('size', C.c_int), ('bits', C.c_int)]
class Col(C.Structure): _fields_ = [('pixel', U), ('r', C.c_ushort), ('g', C.c_ushort), ('b', C.c_ushort), ('f', C.c_char), ('p', C.c_char)]
class SA(C.Structure): _fields_ = [('bpix', U), ('bg', U), ('bdpix', U), ('bd', U), ('bg_', C.c_int), ('wg', C.c_int), ('bs', C.c_int), ('bp', U), ('bpx', U), ('su', C.c_int), ('em', C.c_long), ('dn', C.c_long), ('ov', C.c_int), ('cmap', U), ('cur', U)]
d = V(X.XOpenDisplay(None)); root = U(X.XDefaultRootWindow(d)); bad = 0
def prop(n): return [int(x, 16) for x in re.findall(r'0x\w+', subprocess.run(['xprop', '-root', n], capture_output=True, text=True).stdout)]
o = prop('SERVER_OVERLAY_VISUALS'); layer = {o[i + 3]: o[i] for i in range(0, len(o) - 3, 4)}
def visual(vid):
    t = VI(id=vid); n = C.c_int(); p = X.XGetVisualInfo(d, C.c_long(1), C.byref(t), C.byref(n)); return C.cast(p, C.POINTER(VI))[0].visual
def cmap(vis, r, g, b, cell=5):
    c = X.XCreateColormap(d, root, V(vis), 1); store(c, r, g, b, cell); return c
def store(c, r, g, b, cell=5): X.XStoreColor(d, U(c), C.byref(Col(pixel=cell, r=r * 257, g=g * 257, b=b * 257, f=b'\7')))
def win(vis, c, x, y, w=100, h=100, depth=8, pix=5):
    a = SA(bg=pix, bdpix=0, ov=1, cmap=c); q = X.XCreateWindow(d, root, x, y, w, h, 0, depth, 1, V(vis), U(2 | 8 | 512 | 8192), C.byref(a)); X.XMapRaised(d, U(q)); return q
def at(x, y):
    X.XSync(d, 0); time.sleep(.15); p = prop('_MFBX_SCANOUT_PIXMAP')
    m = re.findall(r'0x\w+', subprocess.run(['xprop', '-root', '_MFBX_SCANOUT_PIXMAP'], capture_output=True, text=True).stdout)
    im = V(X.XGetImage(d, U(int(m[-1], 16)), x, y, 1, 1, U(0xffffffff), 2)); return '%06x' % (X.XGetPixel(im, 0, 0) & 0xffffff)
def T(what, got, want):
    global bad; ok = got == want; bad += not ok; print('%-4s %s: %s%s' % ('ok' if ok else 'BAD', what, got, '' if ok else ' instead of ' + want), flush=True)
X.XGetPixel.argtypes = [V, C.c_int, C.c_int]
for name, l in (('overlay', 1), ('popup', 2), ('underlay', 0xffffffff)):
    if name == 'underlay':                      # seen only where the normal layer has the key colour, magenta
        k = X.XCreateSimpleWindow; k.restype = U; hole = k(d, root, 50, 50, 500, 250, 0, U(0), U(0xff00ff))
        X.XChangeWindowAttributes(d, U(hole), U(512), C.byref(SA(ov=1))); X.XMapRaised(d, U(hole))
    v = visual(layer[l]); a = cmap(v, 255, 0, 0); b = cmap(v, 0, 255, 0)
    p = win(v, a, 100, 100); q = win(v, b, 300, 100); X.XInstallColormap(d, U(a))
    T(name + ', first window', at(150, 150), 'ff0000'); T(name + ', second window', at(350, 150), '00ff00')
    X.XInstallColormap(d, U(b)); T(name + ', first after installing the other', at(150, 150), 'ff0000')
    X.XUninstallColormap(d, U(b)); T(name + ', second after uninstalling its own', at(350, 150), '00ff00')
    store(a, 0, 0, 255); T(name + ', a changed cell', at(150, 150), '0000ff')
    X.XSetWindowColormap(d, U(q), U(a)); T(name + ', another colormap for the window', at(350, 150), '0000ff')
    X.XSetWindowColormap(d, U(q), U(b)); X.XMoveWindow(d, U(q), 150, 120); T(name + ', moved over the first', at(180, 180), '00ff00'); T(name + ', the first beside it', at(110, 110), '0000ff')
    X.XDestroyWindow(d, U(q)); X.XFreeColormap(d, U(b)); T(name + ', the first where the second was', at(180, 180), '0000ff')
    c = cmap(v, 255, 255, 0); r = win(v, c, 300, 100); T(name + ', a new colormap in the freed row', at(350, 150), 'ffff00'); T(name + ', the first still', at(150, 150), '0000ff')
    X.XDestroyWindow(d, U(r)); X.XDestroyWindow(d, U(p)); X.XFreeColormap(d, U(a)); X.XFreeColormap(d, U(c))
v = visual(layer[1]); ws = []
for i in range(60): ws.append((win(v, cmap(v, i * 4, 255 - i * 4, 77), 10 + 20 * (i % 30), 400 + 30 * (i // 30), 18, 25), i))
T('60 windows with 60 colormaps', str(sum(at(15 + 20 * (i % 30), 405 + 30 * (i // 30)) != '%02x%02x4d' % (i * 4, 255 - i * 4) for w, i in ws)) + ' wrong', '0 wrong')
for w, i in ws: X.XDestroyWindow(d, U(w))
print('ALL OK' if not bad else '%d BAD' % bad); sys.exit(bad > 0)
