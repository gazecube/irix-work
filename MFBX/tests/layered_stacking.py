"""Exercise mixed-plane clipping and input on an isolated Xmfb display.

Example: python layered_stacking.py --display :19 --framebuffer DIR/Xvfb_screen0
Creates temporary windows and sends one button click to its foreground window.
"""
import argparse,time,struct
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--display', required=True)
parser.add_argument('--framebuffer')
parser.add_argument('--scanout',action='store_true')
args=parser.parse_args()
from Xlib import X,display
from Xlib.ext import xtest
D=display.Display(args.display); root=D.screen().root
original_pointer=root.query_pointer()
planes=root.get_full_property(D.intern_atom('SERVER_OVERLAY_VISUALS'),X.AnyPropertyType).value
vid=next(int(planes[i]) for i in range(0,len(planes),4) if planes[i+3]==1)
print("vid",vid,flush=True); cm=root.create_colormap(vid,X.AllocNone);D.sync()
shell=root.create_window(0,0,640,480,0,8,X.InputOutput,vid,background_pixel=0,border_pixel=0,colormap=cm,override_redirect=1);D.sync()
container=shell.create_window(0,0,640,480,0,8,X.InputOutput,vid,background_pixel=0,border_pixel=0,colormap=cm)
bg=container.create_window(0,0,640,480,0,24,X.InputOutput,D.screen().root_visual,background_pixel=0x204080,border_pixel=0,colormap=D.screen().default_colormap)
front=root.create_window(80,80,250,200,0,24,X.InputOutput,D.screen().root_visual,background_pixel=0xe02020,override_redirect=1,event_mask=X.ButtonPressMask|X.ButtonReleaseMask)
colour=cm.alloc_color(0,65535,0).pixel;cm.install_colormap()
windows=[(container,colour),(bg,0x204080),(front,0xe02020)]
def paint():
 for w,c in windows:
  g=w.create_gc(foreground=c);w.fill_rectangle(g,0,0,640,480);g.free()
 D.sync();time.sleep(.12)
def framebuffer():
 with open(args.framebuffer,'rb') as stream: return stream.read()
def pixel(x,y):
 if args.scanout:
  p=root.get_full_property(D.intern_atom('_MFBX_SCANOUT_PIXMAP'),X.AnyPropertyType)
  assert p is not None,'debug scanout resource not available'
  pix=D.create_resource_object('pixmap',int(p.value[0]))
  return hex(struct.unpack_from('<I',pix.get_image(x,y,1,1,X.ZPixmap,0xffffff).data)[0]&0xffffff)
 data=framebuffer();h=struct.unpack('>25I',data[:100]); off=h[0]+h[19]*12;return hex(struct.unpack_from('<I',data,off+y*h[12]+x*4)[0]&0xffffff)
def check(name,expected):
 paint();got=pixel(180,180);print(name,got,'expected',hex(expected),flush=True)
 if got!=hex(expected): failures.append(name)
failures=[]
shell.map();container.map();bg.map();front.map();D.sync();check('image above mixed-depth desktop',0xe02020)
root.warp_pointer(120,120);D.sync()
child=root.query_pointer().child
print('pointer root child',hex(child.id) if child else None,'expected',hex(front.id),flush=True)
if not child or child.id != front.id: failures.append('pointer delivery')
D.xtest_fake_input(X.ButtonPress,1);D.xtest_fake_input(X.ButtonRelease,1);D.sync()
events=[]
while D.pending_events(): events.append(D.next_event())
presses=[e for e in events if e.type==X.ButtonPress and e.window.id==front.id]
print('button press delivered to front window',bool(presses),flush=True)
if not presses: failures.append('button delivery')
# Changing only the desktop subtree must retain the preceding image sibling.
bg.unmap();D.sync();bg.map();D.sync();check('desktop child remap',0xe02020)
container.unmap();D.sync();container.map();D.sync();check('desktop container remap',0xe02020)
front.configure(stack_mode=X.Below);D.sync();check('image lowered below desktop',0x204080)
front.configure(stack_mode=X.Above);D.sync();check('image raised above desktop',0xe02020)
front.unmap();D.sync();check('image unmap exposes desktop',0x204080)
front.map();D.sync();check('image remap',0xe02020)
# A 24-bit ancestor moving must retain/copy its 8-bit child plane.
frame=root.create_window(350,80,100,100,0,24,X.InputOutput,D.screen().root_visual,
                        background_pixel=0x404080,override_redirect=1)
child=frame.create_window(10,10,60,60,0,8,X.InputOutput,vid,
                          background_pixel=colour,border_pixel=0,colormap=cm)
frame.map();child.map();D.sync();time.sleep(.1)
initial=bytes(child.get_image(0,0,60,60,X.ZPixmap,255).data)
assert any(initial), 'overlay child did not paint'
frame.configure(x=450,y=120);D.sync();time.sleep(.1)
after=bytes(child.get_image(0,0,60,60,X.ZPixmap,255).data)
print('cross-plane move preserves indices and GetImage',initial==after,flush=True)
if initial!=after: failures.append('cross-plane move/GetImage')
popup=root.create_window(160,160,80,80,0,8,X.InputOutput,vid,
                         background_pixel=colour,border_pixel=0,colormap=cm,override_redirect=1)
for repeat in range(3):
 popup.map();D.sync();check(f'popup map {repeat+1}',0x00ff00)
 popup.configure(x=165,y=165);D.sync();check(f'popup move {repeat+1}',0x00ff00)
 popup.unmap();D.sync();check(f'popup unmap clears coverage {repeat+1}',0xe02020)
root.warp_pointer(original_pointer.root_x,original_pointer.root_y);D.sync()
D.close();raise SystemExit(bool(failures))
