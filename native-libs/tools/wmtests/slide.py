import sys; sys.path.insert(0,'/home/nekron/opt/claude-work/n32/t')
from drv import *
B=os.environ['B']; tag=os.environ.get('TAG','native'); FM=os.environ.get('FM',B+'/usr_sbin_fm')
wm=run(os.environ['WM'],'-xrm','*SG_UseBackgrounds: True','-xrm','*freezeOnConfig: false',log='wm-dr'); time.sleep(2)
f=run(FM,'-D','/usr/lib/X11',log='dr-'+tag); t0=time.time(); w=None
while not w and time.time()-t0<12: time.sleep(.2); w=win('/usr/lib/X11')
print('     window after %.1f s'%(time.time()-t0)); time.sleep(1.5); x,y,ww,h,_=geo(w)
def pops(): 
    r=[]
    for m in re.finditer(r'(0x\w+) .*?(\d+)x(\d+)\+-?\d+\+-?\d+\s+\+(-?\d+)\+(-?\d+)',sh('xwininfo','-root','-children')):
        if int(m[2])>60 and int(m[3])>30:
            i=sh('xwininfo','-id',m[1])
            if 'IsViewable' in i and 'State: yes' in i and int(m[2])<600: r.append((int(m[2]),int(m[3]),int(m[4]),int(m[5])))
    return r
base=pops(); P=lambda: [q for q in pops() if q not in base]; by=y+12
xs=[x+38,x+105,x+175,x+245,x+313,x+385,x+555]
mv(xs[0],by,.3); bt(1,1,.5); r=[P()]
for k in range(1,7):
    for q in range(1,5): mv(xs[k-1]+(xs[k]-xs[k-1])*q/4,by,.03)
    fl(.3); r.append(P())
shot('ds-%s-1'%tag); bt(1,0,.6); print('     held and slid:   ',[q[0][2] if q else None for q in r],'| after release',P()); key('Escape'); mv(x+300,y+500,.3)
click(xs[0],by,t=.5); r=[P()]
for k in range(1,7):
    for q in range(1,5): mv(xs[k-1]+(xs[k]-xs[k-1])*q/4,by,.03)
    fl(.3); r.append(P())
print('     clicked, then slid:',[q[0][2] if q else None for q in r]); key('Escape'); key('Escape'); T_('still running',f.poll() is None)
f.terminate(); wm.terminate()
