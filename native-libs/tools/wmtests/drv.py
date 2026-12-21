# helpers for driving a window manager test on :99 (runs inside wmrig.sh)
import ctypes as C,time,subprocess,re,os,sys
X=C.CDLL('libX11.so.6'); T=C.CDLL('libXtst.so.6'); V=C.c_void_p; U=C.c_ulong
X.XOpenDisplay.restype=V; d=V(X.XOpenDisplay(os.environ['DISPLAY'].encode()))
X.XStringToKeysym.restype=U; X.XKeysymToKeycode.argtypes=[V,U]
env=dict(os.environ); env.pop('LD_PRELOAD',None)
def fl(t=.1): X.XFlush(d); time.sleep(t)
def mv(x,y,t=.1): T.XTestFakeMotionEvent(d,-1,int(x),int(y),U(0)); fl(t)
def bt(b,on,t=.1): T.XTestFakeButtonEvent(d,b,on,U(0)); fl(t)
def click(x,y,b=1,n=1,t=.4):
    mv(x,y)
    for _ in range(n): bt(b,1,.04); bt(b,0,.04)
    fl(t)
def drag(x,y,x2,y2,b=1,steps=8,t=.5):
    mv(x,y); bt(b,1,.15)
    for k in range(1,steps+1): mv(x+(x2-x)*k/steps,y+(y2-y)*k/steps,.03)
    fl(.1); bt(b,0,t)
def key(name,mods=()):
    kc=[X.XKeysymToKeycode(d,X.XStringToKeysym(m.encode())) for m in (*mods,name)]
    for k in kc: T.XTestFakeKeyEvent(d,k,1,U(0))
    for k in reversed(kc): T.XTestFakeKeyEvent(d,k,0,U(0))
    fl(.3)
def sh(*a): return subprocess.run(a,env=env,capture_output=True,text=True).stdout
def tree(): return sh('xwininfo','-root','-tree')
def win(name):
    m=re.search(r'(0x\w+) "%s"'%re.escape(name),tree()); return m and m[1]
def geo(w):
    i=sh('xwininfo','-id',w); g=lambda k:int(re.search(k+r':\s+(-?\d+)',i)[1])
    return g('Absolute upper-left X'),g('Absolute upper-left Y'),g('Width'),g('Height'),('IsViewable' in i)
def state(w):
    m=re.search(r'window state: (\w+)',sh('xprop','-id',w,'WM_STATE')); return m[1] if m else None
def shot(name): sh('scrot','-o','/home/nekron/rig/%s.png'%name)
def overlay():
    r=[]
    for m in re.finditer(r'(0x\w+) .*?(\d+)x(\d+)\+-?\d+\+-?\d+\s+\+(-?\d+)\+(-?\d+)',sh('xwininfo','-root','-children')):
        if int(m[2])>20 and int(m[3])>20:
            i=sh('xwininfo','-id',m[1])
            if 'IsViewable' in i and 'Depth: 8' in i: r.append((int(m[2]),int(m[3]),int(m[4]),int(m[5])))
    return r
def run(*a,log=None,guard=True):
    e=dict(os.environ)
    if guard: e['LD_PRELOAD']=os.environ['G']
    f=open('/home/nekron/rig/%s.log'%log,'w') if log else subprocess.DEVNULL
    return subprocess.Popen(a,env=e,stdout=f,stderr=f,stdin=subprocess.DEVNULL)
bad=0
def T_(what,ok,info=''):
    global bad
    bad+=not ok; print('%-4s %s %s'%('ok' if ok else 'BAD',what,info),flush=True)
