#!/bin/sh
# wmswap.sh [check] : put the native 4Dwm in the place of the old one in the running IRIX session on :0.
# The session script restarts 4Dwm when it dies; its loop is paused while the native one runs.  When the native one ends, for
# whatever reason, the loop goes on and starts the old 4Dwm again (or ends the session, when that was a logout).
N=/home/nekron/opt/claude-work/n32
wm=$(pgrep -f '^/home/nekron/Projects/irix-work/build-irix-re/recomp/root/usr/bin/X11/4Dwm ') || { echo "no old 4Dwm running"; exit 1; }
[ "$(echo "$wm" | wc -l)" = 1 ] || { echo "more than one old 4Dwm: $wm"; exit 1; }
grep -qzx 'DISPLAY=:0' "/proc/$wm/environ" || grep -qzx 'DISPLAY=:0.0' "/proc/$wm/environ" || { echo "that 4Dwm is not on :0"; exit 1; }
sh1=$(ps -o ppid= -p "$wm" | tr -d ' '); loop=$(ps -o ppid= -p "$sh1" | tr -d ' ')
for p in "$sh1" "$loop"; do tr '\0' ' ' < "/proc/$p/cmdline" | grep -q 'quick/irix-session' || { echo "unexpected parent $p"; exit 1; }; done
echo "old 4Dwm $wm, its shell $sh1, restart loop $loop"
[ "$1" = check ] && exit 0
python3 - "$wm" "$sh1" "$loop" <<'PY' > $N/t/wmswap.log 2>&1 &
import os,signal,subprocess,sys,time
wm,sh1,loop=map(int,sys.argv[1:])
os.setsid()
env=dict(x.split('=',1) for x in open('/proc/%d/environ'%wm,errors='surrogateescape').read().split('\0') if '=' in x)
env.pop('LD_PRELOAD',None)
def gone(p):
    try: return open('/proc/%d/stat'%p).read().rsplit(') ',1)[1][0]=='Z'
    except OSError: return True
os.kill(loop,signal.SIGSTOP)
try:
    os.kill(wm,signal.SIGTERM); t=time.time()
    while not gone(wm):
        if time.time()-t>4: os.kill(wm,signal.SIGKILL)
        time.sleep(.02)
    print('old one gone after %.2f s'%(time.time()-t),flush=True)
    n=subprocess.Popen(['/home/nekron/opt/claude-work/n32/live/run','4Dwm','-xrm','*SG_UseBackgrounds: True','-xrm','*freezeOnConfig: false'],env=env,cwd='/home/nekron',stdin=subprocess.DEVNULL)
    print('native 4Dwm',n.pid,flush=True); open('/home/nekron/opt/claude-work/n32/t/wmswap.pid','w').write(str(n.pid)); print('native ended',n.wait(),flush=True)
finally:
    os.kill(loop,signal.SIGCONT); print('loop continues',flush=True)
PY
sleep 3; cat $N/t/wmswap.log
