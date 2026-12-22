"""Verify repeated native-plane colormap creation keeps transparent index 0 private.

Run only on an isolated MFBX display, for example DISPLAY=:40 python plane_colormaps.py.
"""
import os
import Xlib.ext
Xlib.ext.__extensions__=[p for p in Xlib.ext.__extensions__ if p[1]!='randr']
from Xlib import X,display

d=display.Display(os.environ['DISPLAY']);root=d.screen().root
p=root.get_full_property(d.intern_atom('SERVER_OVERLAY_VISUALS'),X.AnyPropertyType)
assert p is not None,'native plane visuals not advertised'
visuals=[int(p.value[i]) for i in range(0,len(p.value),4)]
for iteration in range(3):
    # Hardware hooks also see ordinary image colormaps between plane maps.
    ordinary=root.create_colormap(d.screen().root_visual,X.AllocNone)
    ordinary.free()
    for vid in visuals:
        cmap=root.create_colormap(vid,X.AllocNone)
        try:
            color=cmap.alloc_color(40000,40000,40000)
            assert color.pixel!=0,f'visual {vid:#x}, iteration {iteration}: allocated transparent pixel 0'
        finally:
            cmap.free()
d.sync();d.close()
print('PASS: repeated plane colormaps preserve transparent index 0')
