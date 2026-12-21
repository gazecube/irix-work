#!/usr/bin/env python3
"""native-desktop.py [check] : restart the desktop's native programs (4Dwm, toolchest, fm -b, ov) of the running IRIX session.

Run it from a text console (Ctrl+Alt+F2), not from a terminal on the desktop: programs inherit the "no new privileges"
flag of whoever starts them, and with it sudo does not work in anything opened from them.  Open windows stay as they are.
The session's own loop, which restarts the old 4Dwm when it dies, stays paused while the native one runs, and goes on when it ends."""
import os, re, signal, subprocess, sys, time

D = '/home/nekron/opt/claude-work/n32/'
SHOW = os.environ.get('ND_DISPLAY', ':0')                    # another one for rehearsals
LIVE = os.environ.get('ND_LIVE', D + 'live/')
OLD = '/home/nekron/Projects/irix-work/build-irix-re/recomp/root/usr/'
check = 'check' in sys.argv[1:]


def procs():
    for p in filter(str.isdigit, os.listdir('/proc')):
        try:
            a = open('/proc/%s/cmdline' % p, errors='replace').read().split('\0')[:-1]
            e = dict(x.split('=', 1) for x in open('/proc/%s/environ' % p, errors='surrogateescape').read().split('\0') if '=' in x)
        except OSError:
            continue
        if a:
            yield int(p), a, e


def stat(p):
    f = open('/proc/%d/stat' % p).read().rsplit(') ', 1)[1].split()
    return f[0], int(f[1])                                   # state, parent


def gone(p):
    try:
        return stat(p)[0] == 'Z'
    except OSError:
        return True


def stop(p, what):
    if gone(p):
        return
    os.kill(p, signal.SIGTERM)
    t = time.time()
    while not gone(p):
        if time.time() - t > 4:
            os.kill(p, signal.SIGKILL)
        time.sleep(.02)
    print('stopped', what, p, flush=True)


def main():
    if re.search(r'NoNewPrivs:\s*1', open('/proc/self/status').read()) and not check and 'ND_REHEARSAL' not in os.environ:
        sys.exit('This terminal has the "no new privileges" flag itself.  Please run this from a text console: Ctrl+Alt+F2, log in, run it, Ctrl+Alt+F7.')
    mine = [(p, a, e) for p, a, e in procs() if e.get('DISPLAY', '').split('.')[0] == SHOW]
    find = lambda name, *args: [p for p, a, e in mine if a[0] in ('/home/nekron/opt/claude-work/n32/live/bin/' + name, LIVE + 'bin/' + name, OLD + 'bin/X11/' + name, OLD + 'sbin/' + name, '/usr/sbin/' + name) and all(x in a for x in args)]
    wm = find('4Dwm')
    if len(wm) != 1:
        sys.exit('expected one 4Dwm on %s, found %s' % (SHOW, wm))
    wm = wm[0]
    env = dict(next(e for p, a, e in mine if p == wm))
    for k in ('LD_PRELOAD', 'WINDOWID'):
        env.pop(k, None)
    loop = [p for p, a, e in mine if any('quick/irix-session' in x for x in a) and stat(p)[0] == 'T']      # paused by an earlier swap
    keeper = [p for p, a, e in procs() if 'wmswap' in ' '.join(a) or (a[0].endswith('python3') and '-' in a[1:2] and str(wm) and stat(wm)[1] == p)]
    if stat(wm)[1] in [p for p, a, e in procs() if 'python3' in a[0]]:
        keeper = [stat(wm)[1]]
    else:
        keeper = []
        sh = stat(wm)[1]
        if not loop and any('quick/irix-session' in x for x in open('/proc/%d/cmdline' % sh).read().split('\0')):
            loop = [stat(sh)[1]]
    g = ''
    t = subprocess.run(['xwininfo', '-display', SHOW, '-root', '-tree'], capture_output=True, text=True).stdout
    m = re.search(r'"Desks Overview": .*?\s(\d+)x(\d+)\+-?\d+\+-?\d+\s+\+(-?\d+)\+(-?\d+)', re.sub(r'.* 1x1\+.*', '', t))
    if m:
        g = '%sx%s+%s+%s' % (m[1], m[2], m[3], m[4])
    rest = {'toolchest': find('toolchest'), 'fm': find('fm', '-b'), 'ov': find('ov')}
    print('4Dwm %d, kept by %s, session loop %s, overview %s, others %s' % (wm, keeper, loop, g or 'closed', rest), flush=True)
    if check:
        return
    if os.fork():
        time.sleep(9)
        print('\nDone.  Back to the desktop: Ctrl+Alt+F7')
        return
    os.setsid()
    os.chdir(env.get('HOME', '/'))
    log = open(os.environ.get('ND_LOG', D + 't') + '/native-desktop%s.log' % SHOW.replace(':', '-'), 'w')
    os.dup2(os.open('/dev/null', os.O_RDONLY), 0)
    start = lambda *a: subprocess.Popen([LIVE + 'run', *a], env=env, stdout=log, stderr=log, start_new_session=True)
    for p in loop:
        os.kill(p, signal.SIGSTOP)
    for p in keeper:
        os.kill(p, signal.SIGKILL)                           # it would wake the loop
    try:
        for n, l in rest.items():
            for p in l:
                stop(p, n)
        stop(wm, '4Dwm')
        w = start('4Dwm', '-xrm', '*SG_UseBackgrounds: True', '-xrm', '*freezeOnConfig: false')
        time.sleep(2.5)
        start('toolchest')
        start('fm', '-b')
        time.sleep(1)
        start('ov', *(['-geometry', g] if g else []))
        print('started; 4Dwm is', w.pid, flush=True)
        os.dup2(log.fileno(), 1)
        os.dup2(log.fileno(), 2)
        print('4Dwm ended:', w.wait(), flush=True)
    finally:
        for p in loop:
            os.kill(p, signal.SIGCONT)


main()
