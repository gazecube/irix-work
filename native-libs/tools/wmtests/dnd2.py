# dnd2.py : fm -> GTK through xdnd-motif: one file, two files, over and away again, click afterwards
import sys; sys.path.insert(0,'/home/nekron/opt/claude-work/n32/t')
from drv import *
N=os.environ['DISPLAY'][1:]; L=lambda n:open('/home/nekron/rig/d2-%s-%s.log'%(n,N),'w')
wm=run(os.environ['WM'],log='d2-wm'); time.sleep(2)
g=subprocess.Popen(['/usr/bin/python3','/home/nekron/opt/claude-work/n32/t/gtkdrop.py'],env=dict(env,GDK_BACKEND='x11'),stdout=L('gtk'),stderr=subprocess.STDOUT)
b=subprocess.Popen(['/home/nekron/Projects/irix-work/desktop-integration/native/xdnd-motif/xdnd-motif','-v'],env=env,stdout=L('br'),stderr=subprocess.STDOUT)
f=run(os.environ['B']+'/usr_sbin_fm','/home/nekron/opt/claude-work/n32/t/dndt',log='d2-fm'); time.sleep(6)
gw=win('gtkdrop'); gx,gy,gW,gH,_=geo(gw); print('gtk',gx,gy,gW,gH)
rd=lambda n:open('/home/nekron/rig/d2-%s-%s.log'%(n,N)).read()
def drag2(x,y,pts,steps=30,end=2.0):
    mv(x,y); bt(1,1,.3)
    for X2,Y2 in pts:
        for k in range(1,steps+1): mv(x+(X2-x)*k/steps,y+(Y2-y)*k/steps,.04)
        x,y=X2,Y2; time.sleep(.4)
    bt(1,0,end)
tx,ty=gx+gW//2,gy+gH//2
drag2(200,205,[(tx,ty)]); o=[l for l in rd('gtk').splitlines() if 'GOT' in l]; T_('one file',len(o)==1 and 'hello%20world.txt' in o[-1],str(o[-1:])); shot('d2-one-'+N)
click(560,440); click(440,205); kc=X.XKeysymToKeycode(d,X.XStringToKeysym(b'Shift_L')); T.XTestFakeKeyEvent(d,kc,1,U(0)); fl(.1); click(200,205); T.XTestFakeKeyEvent(d,kc,0,U(0)); fl(.4)
drag2(200,205,[(tx,ty)]); o=[l for l in rd('gtk').splitlines() if 'GOT' in l]; T_('two files',len(o)==2 and 'hello%20world.txt' in o[-1] and 'two.c' in o[-1],str(o[-1:]))
click(560,440); drag2(200,205,[(tx,ty),(760,560)]); n=len([l for l in rd('gtk').splitlines() if 'GOT' in l]); T_('over it and away: no drop',n==2,str(n)); T_('and it was told','leave' in rd('gtk'))

for k in range(5):
    time.sleep(.6); drag2(200,205,[(tx,ty)],steps=2+k,end=1.2) if False else None
    mv(200,205); bt(1,1,.12)
    for q in range(1,4): mv(200+(tx-200)*q/3,205+(ty-205)*q/3,.012)
    bt(1,0,1.3)
n2=len([l for l in rd('gtk').splitlines() if 'GOT' in l]); T_('fast drops: 5 more',n2==n+5,str(n2-n))
time.sleep(1); c0=rd('gtk').count('CLICK'); click(tx,ty); T_('a click gets through afterwards',rd('gtk').count('CLICK')>c0)
T_('no cover left',rd('br').count('covers gone')>=3,rd('br').splitlines()[-1]); T_('all running',all(q.poll() is None for q in (wm,g,b,f)))
print(sorted(os.listdir('/home/nekron/opt/claude-work/n32/t/dndt'))); 
if bad: print(rd('br')[-1500:]); print(rd('gtk')[-600:])
