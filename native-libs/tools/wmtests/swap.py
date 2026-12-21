# rehearsal: a "session" script runs the old 4Dwm in the foreground; swap in the native one without the script noticing
import sys,signal; sys.path.insert(0,'/home/nekron/opt/claude-work/n32/t')
from drv import *
B=os.environ['B']
open('/tmp/session','w').write('#!/bin/sh\n"$WM" -launch -xrm "*SG_UseBackgrounds: True" > /tmp/wm.log 2>&1\necho ended > /tmp/ended\n'); os.chmod('/tmp/session',0o755)
s=subprocess.Popen(['/bin/sh','/tmp/session']); time.sleep(3)
a=run(B+'/usr_sbin_xwsh','-title','term','-geometry','80x24+300+200'); time.sleep(1.5); t=win('term'); g=geo(t); T_('window managed by the old one',state(t)=='Normal',str(g))
old=int(subprocess.run(['pgrep','-P',str(s.pid)],capture_output=True,text=True).stdout.split()[0])
os.kill(s.pid,signal.SIGSTOP); os.kill(old,signal.SIGTERM); t0=time.time()
while open('/proc/%d/stat'%old).read().split(') ')[1][0]!='Z' and time.time()-t0<5: time.sleep(.02)
print('     old one gone after %.2f s'%(time.time()-t0)); n=run(B+'/usr_bin_X11_4Dwm','-xrm','*SG_UseBackgrounds: True','-xrm','*freezeOnConfig: false',log='wm-swap'); time.sleep(2.5)
T_('session script did not notice',not os.path.exists('/tmp/ended')); T_('native 4Dwm runs',n.poll() is None,str(n.poll())); T_('window still there and managed',win('term')==t and state(t)=='Normal' and geo(t)[4],str(geo(t)))
x,y,w,h,_=geo(t); drag(x+200,y-14,x+260,y+26); T_('it can be moved',geo(t)[:2]==(x+60,y+40),str(geo(t)[:2]))
b=run(B+'/usr_bin_X11_xclock','-title','new1'); time.sleep(1.2); w1=win('new1'); T_('new windows get frames',bool(w1) and state(w1)=='Normal'); shot('swap')
n.terminate(); n.wait(); os.kill(s.pid,signal.SIGCONT); time.sleep(1); T_('and the session ends properly afterwards',os.path.exists('/tmp/ended'))
a.terminate(); b.terminate()
