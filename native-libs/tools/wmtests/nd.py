# rehearsal of native-desktop.py: a stand-in session script with the old 4Dwm in its restart loop, some windows, then the real script
import sys; sys.path.insert(0,'/home/nekron/opt/claude-work/n32/t')
from drv import *
B=os.environ['B']; L='/home/nekron/opt/claude-work/n32/live/'; os.makedirs('/tmp/quick',exist_ok=True)
open('/tmp/quick/irix-session','w').write('#!/bin/sh\n(\nwhile :; do\n( exec "$WM" -launch -xrm "*SG_UseBackgrounds: True" ) &\nwait $!\necho again >> /tmp/again\nsleep 1\ndone\n) &\nwait\n'.replace('( exec "$WM" -launch -xrm "*SG_UseBackgrounds: True" ) &\nwait $!','( "$WM" -launch -xrm "*SG_UseBackgrounds: True"; : )')); os.chmod('/tmp/quick/irix-session',0o755)
e=dict(os.environ); e.pop('LD_PRELOAD',None); s=subprocess.Popen(['/bin/sh','/tmp/quick/irix-session'],env=e,stderr=subprocess.DEVNULL); time.sleep(3.5)
a=run(B+'/usr_sbin_xwsh','-title','term','-geometry','80x24+300+200'); subprocess.Popen([os.environ['O']+'/bin/X11/toolchest'],env=e,stderr=subprocess.DEVNULL); subprocess.Popen([os.environ['O']+'/sbin/ov','-geometry','498x263+45+600'],env=e,stderr=subprocess.DEVNULL); time.sleep(4); t=win('term'); T_('before: window managed by the old 4Dwm',state(t)=='Normal')
r=dict(e); r.update(ND_DISPLAY=os.environ['DISPLAY'],ND_REHEARSAL='1',ND_LOG='/home/nekron/rig')
for step in ('first','second'):
    print(subprocess.run(['/home/nekron/opt/claude-work/n32/native-desktop.py'],env=r,capture_output=True,text=True,timeout=40).stdout.strip().replace('\n','\n       ')); time.sleep(1)
    ps=os.popen('ps ax -o pid,stat,args').read(); names=[n for n in ('4Dwm','toolchest','fm -b','ov') if re.search('live/bin/'+n+r'(\s|$)',ps,re.M)]
    T_(step+': all four run natively',len(names)==4,str(names)); print('       left:',[l.strip()[:100] for l in ps.splitlines() if 'usr/bin/X11/4Dwm' in l],os.path.exists('/tmp/again')); T_(step+': no old 4Dwm, loop did not restart it','root/usr/bin/X11/4Dwm' not in ps and not os.path.exists('/tmp/again')); T_(step+': the window is still there',win('term')==t and state(t)=='Normal')
    o=win('Desks Overview'); T_(step+': overview back at its size',o and geo(o)[2:4]==(498,263),str(o and geo(o)))
w=int(re.search(r'(\d+) \S+ +\S*live/bin/4Dwm',ps)[1]); os.kill(w,15); time.sleep(5); ps=os.popen('ps ax -o args').read(); T_('when the native 4Dwm ends, the session loop goes on',os.path.exists('/tmp/again') and 'root/usr/bin/X11/4Dwm' in ps)
