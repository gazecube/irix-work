import sys; sys.path.insert(0,'/home/nekron/opt/claude-work/n32/t')
from drv import *
N=os.environ['DISPLAY'][1:]; L=lambda n:open('/home/nekron/rig/d3-%s-%s.log'%(n,N),'w'); D='/home/nekron/opt/claude-work/n32/t/dndt2'
wm=run(os.environ['WM'],log='d3-wm'); time.sleep(2)
g=subprocess.Popen(['/usr/bin/python3','/home/nekron/opt/claude-work/n32/t/gtkdrag.py'],env=dict(env,GDK_BACKEND='x11'),stdout=L('gtk'),stderr=subprocess.STDOUT)
b=subprocess.Popen(['/home/nekron/Projects/irix-work/desktop-integration/native/xdnd-motif/xdnd-motif','-v'],env=env,stdout=L('br'),stderr=subprocess.STDOUT)
f=run(os.environ['B']+'/usr_sbin_fm',D,log='d3-fm')
for _ in range(30):
    time.sleep(.5)
    if re.search(r'"%s"'%re.escape(D),tree()): break
time.sleep(3); fx,fy,fW,fH,_=geo(win(D)); print('fm',fx,fy,fW,fH); rd=lambda n:open('/home/nekron/rig/d3-%s-%s.log'%(n,N)).read()
def go(title,x2,y2,wait=4):
    gx,gy,w,h,_=geo(win(title)); x,y=gx+w//2,gy+h//2; mv(x,y); bt(1,1,.3)
    for k in range(1,31): mv(x+(x2-x)*k/30,y+(y2-y)*k/30,.04)
    time.sleep(.8); bt(1,0,wait)
go('srcfile',fx+300,fy+350); shot('d3-one-'+N); print(sorted(os.listdir(D)))
T_('one file copied',os.path.exists(D+'/from gtk.txt') and open(D+'/from gtk.txt').read()=='from gtk\n'); T_('the original is still there',os.path.exists('/home/nekron/opt/claude-work/n32/t/dnds/from gtk.txt'))
go('srctwo',fx+200,fy+380); click(fx+208,fy+279,t=2.5); print(sorted(os.listdir(D))); T_('two files, one of them there already',os.path.exists(D+'/second.c')); shot('d3-two-'+N)
go('srcurl',fx+420,fy+300); print(sorted(os.listdir(D))); T_('a web address became something',len(os.listdir(D))>2)
print(rd('br')[-2200:]); print(rd('gtk')[-500:]); print(open('/home/nekron/rig/d3-fm.log',errors='replace').read()[-500:])
