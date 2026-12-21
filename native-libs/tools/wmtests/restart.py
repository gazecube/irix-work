import sys; sys.path.insert(0,'/home/nekron/opt/claude-work/n32/t')
from drv import *
B=os.environ['B']; tag=os.environ.get('TAG','native')
wm=run(os.environ['WM'],'-launch','-xrm','*SG_UseBackgrounds: True','-xrm','*freezeOnConfig: false',log='wm-re-'+tag); time.sleep(2.5)
def red(): return 'SubstructureRedirect' in sh('xwininfo','-root','-events')
T_('redirect selected at the start',red())
a=run(B+'/usr_sbin_xwsh','-title','term','-geometry','80x24+300+200'); time.sleep(1.5); t=win('term'); T_('window managed',state(t)=='Normal'); g=geo(t)
print('     message list:',sh('xprop','-root','_SGI_TELL_WM')[:700])
for m in ('restart','force_restart'):
    r=subprocess.run([B+'/usr_bin_X11_tellwm',m],env=env,capture_output=True,text=True); time.sleep(5)
    print('     tellwm',m,'rc',r.returncode,(r.stdout+r.stderr)[:120],'| overlay/dialogs:',[l.strip()[:80] for l in tree().splitlines() if '4DWm' in l and '1x1' not in l and '10x10' not in l][:4]); shot('re-%s-%s'%(tag,m))
    T_('4Dwm same process still there',wm.poll() is None,str(wm.poll())); T_('redirect selected',red()); T_('old window still framed',t and state(t)=='Normal',str(geo(t)[:2] if t else None)+' was '+str(g[:2]))
    b=run(B+'/usr_bin_X11_xclock','-title','new-'+m); time.sleep(1.2); w=win('new-'+m); T_('a new window gets managed',bool(w) and state(w)=='Normal'); b.terminate()
a.terminate(); wm.terminate()
