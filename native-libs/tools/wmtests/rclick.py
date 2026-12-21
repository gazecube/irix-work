import sys; sys.path.insert(0,'/home/nekron/opt/claude-work/n32/t')
from drv import *
B=os.environ['B']; tag=os.environ.get('TAG','native'); FM=os.environ.get('FM',B+'/usr_sbin_fm')
wm=run(os.environ['WM'],'-launch','-xrm','*SG_UseBackgrounds: True','-xrm','*freezeOnConfig: false',log='wm-rc-'+tag); time.sleep(2.5)
f=run(FM,'-D','/usr/lib/X11',log='rc-'+tag); time.sleep(5); w=win('/usr/lib/X11'); x,y,ww,h,_=geo(w); print('     folder window at',(x,y,ww,h))
def rc(what,px,py,b=3):
    mv(px,py,.3); bt(b,1,.8); o=overlay(); shot('rc-%s-%s'%(tag,what.replace(' ','_'))); bt(b,0,.5); o2=overlay(); key('Escape'); time.sleep(.2); print('     %-22s while held %s, after release %s, after Escape %s'%(what,o,o2,overlay()),flush=True)
rc('on an icon',x+100,y+145); rc('on empty space',x+58,y+215); rc('on the menu bar',x+300,y+15)
click(x+100,y+145); shot('rc-%s-selected'%tag); mv(x+30,y+15); bt(1,1,.7); print('     Actions menu, left     ',overlay()); bt(1,0,.3); key('Escape')
d2=run(FM,'-b',log='rcb-'+tag); time.sleep(6); rc('on a desktop icon',1515,45); rc('on the wallpaper',900,700)
T_('fm still running',f.poll() is None and d2.poll() is None); f.terminate(); d2.terminate(); wm.terminate()
