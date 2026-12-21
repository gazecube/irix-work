import sys; sys.path.insert(0,'/home/nekron/opt/claude-work/n32/t')
from drv import *
B=os.environ['B']; tag=os.environ.get('TAG','native')
wm=run(os.environ['WM'],'-xrm','*SG_UseBackgrounds: True','-xrm','*freezeOnConfig: false',log='wm-ov-'+tag); time.sleep(2)
c=[run(B+'/usr_sbin_xwsh','-title','term','-geometry','80x24+800+100'),run(os.environ.get('OV',B+'/usr_sbin_ov'),'-geometry','682x247+20+600',log='ov-'+tag)]; time.sleep(3.5)
m=re.search(r'_SGI_DESKS_MANAGER.*(0x\w+)',sh('xprop','-root','_SGI_DESKS_MANAGER'))[1]
def cur():
    p=sh('xprop','-id',m); c=re.search(r'_SGI_DESKS_CURRENT.*# (0x\w+)',p)[1]; return re.search(r'NAME\(STRING\) = "(.*)"',sh('xprop','-id',c))[1]
n=len(re.findall('0x',re.search(r'_SGI_DESKS_ALL.*',sh('xprop','-id',m))[0])); o=win('Desks Overview'); x,y,w,h,_=geo(o); T_('ov shows, desks known',n==5,'%d, current %s, ov %s'%(n,cur(),(x,y,w,h))); shot('ov2-%s-1'%tag); t=win('term'); T_('terminal visible here',geo(t)[4])
seen=[cur()]
for px,py in ((195,45),(60,148),(195,148),(60,45)):
    click(x+px,y+py,n=2,t=1.2); seen.append(cur()); print('     clicked desk at',(px,py),'->',seen[-1],'| terminal',state(t),'visible',geo(t)[4]); 
    if len(seen)==2: shot('ov2-%s-2'%tag)
T_('switching works',len(set(seen))>=4,str(seen)); T_('terminal back on its own desk',geo(t)[4]); T_('ov and 4Dwm still running',c[1].poll() is None and wm.poll() is None)
for p in c: p.terminate()
wm.terminate()
