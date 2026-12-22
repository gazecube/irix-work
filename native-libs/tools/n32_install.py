#!/usr/bin/env python3
"""Install lifted (native i386) IRIX programs at their original paths.

    n32_install.py [--root DIR] [--apply] NAME...     install these programs ("all": every one there is;
                                                      "menu": SGI's own Toolchest menu)
    n32_install.py [--root DIR] [--apply] --undo      put back what was there before

Without --apply it only says what it would do.

The old runner of a program stays beside it as NAME_old.  The libraries the programs need go to /usr/lib32 and
/usr/lib32/internal, where IRIX has them.  An old x86_64 library of the same name moves to /usr/lib/irix-recomp-old and
leaves the list of installed old files (/usr/lib/irix-recomp.manifest), so old programs take theirs from the build tree.
Nothing is deleted.  Every step is written to /usr/lib/irix-native.journal, which --undo reads backwards.
"""
import json
import os
import shutil
import stat
import subprocess
import sys

SRC = '/home/nekron/opt/claude-work/n32/live'
TREE = '/home/nekron/Projects/irix-work/IRIX-TREE'
GFXINFO = '/home/nekron/Projects/irix-work/desktop-integration/native/gfxinfo/gfxinfo'
OLDPATH = b'/home/nekron/opt/claude-work/n32/live/lib\0'
NEWPATH = b'/usr/lib32:/usr/lib32/internal:/usr/sysadm/adminclass\0'
OLDLIBS = '/usr/lib/irix-recomp-old'
MANIFEST = '/usr/lib/irix-recomp.manifest'
JOURNAL = '/usr/lib/irix-native.journal'
# program -> original path, and what has to come along: files (source, path) and libraries opened by name
PROGS = {
    'sysmgr': '/usr/sysadm/bin/sysmgr',
    'ghinvMain': '/var/www/cgi-bin/ghinv/ghinvMain',
    'memdetail': '/var/www/cgi-bin/ghinv/memdetail',
    'gfxinfo': '/usr/gfx/gfxinfo',
    '4Dwm': '/usr/bin/X11/4Dwm',
    'toolchest': '/usr/bin/X11/toolchest',
    'tellwm': '/usr/bin/X11/tellwm',
    'xconfirm': '/usr/bin/X11/xconfirm',
    'reaper': '/usr/bin/X11/reaper',
    'wait4wm': '/usr/bin/X11/wait4wm',
    'xwsh': '/usr/sbin/xwsh',
    'fm': '/usr/sbin/fm',
    'ov': '/usr/sbin/ov',
    'desktop': '/usr/sbin/desktop',
    'background': '/usr/sbin/background',
    'windows': '/usr/sbin/windows',
    'iconcatalog': '/usr/sbin/iconcatalog',
    'soundscheme': '/usr/sbin/soundscheme',
    'bgicons': '/usr/sbin/bgicons',
    'FLtoPopDB': '/usr/sbin/FLtoPopDB',
    'genDeviceIcons': '/usr/sbin/genDeviceIcons',
    'setAudioDevice': '/usr/sbin/setAudioDevice',
    'fmserv': '/usr/lib/desktop/fmserv',
    'makeIconVisuals': '/usr/lib/desktop/makeIconVisuals',
    'preallocColors': '/usr/lib/desktop/preallocColors',
    'telldesktop': '/usr/lib/desktop/telldesktop',
    'outputd': '/usr/lib/desktop/outputd',
    'makeDotDesktop': '/usr/lib/desktop/makeDotDesktop',
    'newer': '/usr/lib/desktop/newer',
    'setPowerSaver': '/usr/lib/desktop/setPowerSaver',
    'userenv': '/usr/bin/X11/userenv',
    'xdpyinfo': '/usr/bin/X11/xdpyinfo',
    'xhost': '/usr/bin/X11/xhost',
    'xlistscrns': '/usr/bin/X11/xlistscrns',
    'xlsatoms': '/usr/bin/X11/xlsatoms',
    'gettxt': '/usr/bin/gettxt',
    'audiostate': '/usr/sbin/audiostate',
    'imdmonitor': '/usr/sbin/imdmonitor',
    'syserrpanel': '/usr/sbin/syserrpanel',
    'xsetmon': '/usr/bin/X11/xsetmon',
    'mouse': '/usr/sbin/mouse',
    'keyboard': '/usr/sbin/keyboard',
    'screensaver': '/usr/sbin/screensaver',
    'schemebr': '/usr/sbin/schemebr',
    'fmprefs': '/usr/sbin/fmprefs',
    'dtSounds': '/usr/sbin/dtSounds',
    'launch': '/usr/sbin/launch',
    'webjumper': '/usr/sbin/webjumper',
    'accessx': '/usr/sbin/accessx',
    'runcatalog': '/usr/sysadm/bin/runcatalog',
    'runtask': '/usr/sysadm/bin/runtask',
    'runexec': '/usr/sysadm/bin/runexec',
    'runpanel': '/usr/sysadm/bin/runpanel',
    'runpriv': '/usr/sysadm/bin/runpriv',
    'listProc': '/usr/sysadm/privbin/listProc',
    'killproc': '/usr/sysadm/privbin/killproc',
    'chkconfig': '/sbin/chkconfig',
    'bsh': '/sbin/bsh',
    'repaint-fm': '/usr/local/bin/repaint-fm',
}
WITH = {'sysmgr': ['ghinvMain', 'memdetail', 'gfxinfo'], 'runcatalog': ['runtask', 'runexec', 'runpanel', 'runpriv', 'listProc', 'killproc']}
# SGI's runpriv starts the helpers in privbin as root, for those whom /var/sysadm allows it; its own checks want everything owned by root
MODE = {'runpriv': 0o4755}
DIRS = {'runpriv': ['/var/sysadm/privhome']}
# where a library lives, if not in /usr/lib32
LIBDIRS = ['/usr/lib32/internal'] + ['/usr/sysadm/' + d for d in ('adminclass', 'authdso', 'catalogdso', 'paneldso', 'taskdso')]
# "menu": SGI's own Toolchest menu and what it starts that was never installed; files as they are, and links
MENU = ['/usr/lib/X11/system.chestrc', '/usr/lib/X11/system.4Dwmrc', '/usr/sbin/winterm', '/usr/sbin/startconsole', '/usr/lib/desktop/togglexhost']
LINKS = {'/usr/sbin/ipanel': '../../usr/sysadm/bin/ipanel', '/usr/sbin/SoftwareManager': 'swmgr', '/usr/bin/X11/xset': '../xset'}
# built from source, not lifted
SOURCE = {'repaint-fm': '/home/nekron/opt/claude-work/bin/repaint-fm', 'gfxinfo': GFXINFO, 'bsh': '/home/nekron/opt/claude-work/bsh/fresh/bsh', 'chkconfig': '/home/nekron/opt/claude-work/n32/t/src/chkconfig'}
SYSADM = {d: sorted(os.listdir('%s/usr/sysadm/%s' % (TREE, d))) for d in ('catalogdso', 'paneldso', 'taskdso')}
BY_NAME = {
    'libwioutil.so.1': ['libfile.so.1', 'libhttp.so.1', 'libftp.so.1'],
    'libdmedia.so.1': ['libaudioconvert.so', 'libaudiorateconv.so'],
    'runcatalog': SYSADM['catalogdso'] + SYSADM['paneldso'],
    'runtask': SYSADM['taskdso'],
    'libifl.so': ['libifl%s.so' % f for f in ('GIF', 'JFIF', 'PNG', 'SGI', 'TIFF', 'XBM', 'XPM', 'BMP', 'PPM')],
}


class Installer:
    def __init__(self, root, apply):
        self.root, self.apply, self.steps = root.rstrip('/'), apply, []
        self.ours = set()                      # what earlier runs installed
        if os.path.exists(self.at(JOURNAL)):
            self.ours = {s[1] for s in map(json.loads, open(self.at(JOURNAL))) if s[0] == 'new'}

    def at(self, path):
        return self.root + path

    def journal(self, step):
        """Before the step is taken, so that an interrupted run can be undone too."""
        self.steps.append(step)
        if not self.apply:
            return
        with open(self.at(JOURNAL), 'a') as w:
            w.write(json.dumps(step) + '\n')
            w.flush()
            os.fsync(w.fileno())

    def makedirs(self, path):
        if self.apply:
            os.makedirs(self.at(path), mode=0o755, exist_ok=True)

    def move(self, a, b):
        if os.path.lexists(self.at(b)):
            sys.exit('%s is in the way; nothing done to %s' % (b, a))
        print('  keep     %s  ->  %s' % (a, b))
        self.journal(['move', a, b])
        if self.apply:
            os.rename(self.at(a), self.at(b))

    def write(self, path, data, mode):
        """A new file, or a newer build of one of ours; running programs keep the file they have open."""
        new = path not in self.ours            # an old file at this path has been moved away before
        print('  %-8s %s' % ('install' if new or path not in self.ours else 'update', path))
        if new:
            self.journal(['new', path])
        if self.apply:
            tmp = self.at(path) + '.new'
            with open(tmp, 'wb') as w:
                w.write(data)
            os.chmod(tmp, mode)
            os.rename(tmp, self.at(path))


def content(path):
    b = open(path, 'rb').read()
    i = b.find(OLDPATH)
    while i >= 0:                              # the copy's path is padded with zeros to the length of the build's
        room = b[i:i + max(len(OLDPATH), len(NEWPATH))]
        if room.rstrip(b'\0') != OLDPATH[:-1]:
            sys.exit('no room for the library path in ' + path)
        b = b[:i] + NEWPATH.ljust(len(room), b'\0') + b[i + len(room):]
        i = b.find(OLDPATH)
    return b


def needed(path):
    r = subprocess.run(['readelf', '-dW', path], capture_output=True, text=True, check=True).stdout
    return [l.split('[')[1].split(']')[0] for l in r.splitlines() if '(NEEDED)' in l]


def libraries(files):
    """Our own libraries behind these files, also the ones they open by name."""
    seen, todo = set(), list(files)
    while todo:
        f = todo.pop()
        for n in needed(f) + BY_NAME.get(os.path.basename(f), []):
            p = '%s/lib/%s' % (SRC, n)
            if n not in seen and os.path.exists(p):
                seen.add(n)
                todo.append(p)
    return sorted(seen)


def install(ins, names):
    names = list(PROGS) if names == ['all'] else names
    names += [x for n in names for x in WITH.get(n, []) if x not in names]
    files = {}
    for n in names:
        if n not in PROGS:
            sys.exit('unknown program %s; there are: %s' % (n, ' '.join(PROGS)))
        files[n] = SOURCE.get(n) or '%s/bin/%s' % (SRC, n)
        if not os.path.exists(files[n]):
            sys.exit('not built: %s' % files[n])
    libs = libraries([f for n, f in files.items() if n not in SOURCE])
    print('libraries:')
    dropped = set()
    for n in libs:
        d = next((d for d in LIBDIRS if os.path.exists('%s%s/%s' % (TREE, d, n))), '/usr/lib32')
        path, old = '%s/%s' % (d, n), OLDLIBS + d.replace('/usr/lib32', '').replace('/usr', '')
        ins.makedirs(d)
        ins.makedirs(old)
        if os.path.lexists(ins.at(path)) and path not in ins.ours:
            ins.move(path, '%s/%s' % (old, n))
            dropped.add(path)
        ins.write(path, content('%s/lib/%s' % (SRC, n)), 0o755)
    print('programs:')
    for n in names:
        path = PROGS[n]
        ins.makedirs(os.path.dirname(path))
        if os.path.lexists(ins.at(path)) and path not in ins.ours:
            ins.move(path, path + '_old')
        ins.write(path, content(files[n]), MODE.get(n, 0o755))
        for d in DIRS.get(n, []):
            ins.makedirs(d)
    if 'bsh' in names:
        links(ins, {'/bin/bsh': '../sbin/bsh', '/usr/bin/bsh': '../../sbin/bsh'})
    if dropped:
        lines = open(ins.at(MANIFEST)).read().split('\n')
        left = [l for l in lines if l not in dropped]
        if left != lines:
            kept = MANIFEST + '.before-native'
            print('  update   %s (%d old libraries less)' % (MANIFEST, len(lines) - len(left)))
            ins.journal(['manifest', sorted(set(lines) & dropped)])
            if ins.apply:
                if not os.path.exists(ins.at(kept)):
                    shutil.copy2(ins.at(MANIFEST), ins.at(kept))
                with open(ins.at(MANIFEST) + '.new', 'w') as w:
                    w.write('\n'.join(left))
                os.chmod(ins.at(MANIFEST) + '.new', stat.S_IMODE(os.stat(ins.at(MANIFEST)).st_mode))
                os.rename(ins.at(MANIFEST) + '.new', ins.at(MANIFEST))


def menu(ins):
    for p in MENU:
        if os.path.lexists(ins.at(p)) and p not in ins.ours:
            ins.move(p, p + '_old')
        ins.makedirs(os.path.dirname(p))
        ins.write(p, open(TREE + p, 'rb').read(), 0o644 if p.startswith('/usr/lib/X11') else 0o755)
    links(ins, LINKS)


def links(ins, which):
    for p, to in which.items():
        if os.path.lexists(ins.at(p)):
            continue
        print('  link     %s -> %s' % (p, to))
        ins.journal(['new', p])
        if ins.apply:
            ins.makedirs(os.path.dirname(p))
            os.symlink(to, ins.at(p))


def undo(ins):
    try:
        steps = [json.loads(l) for l in open(ins.at(JOURNAL))]
    except FileNotFoundError:
        sys.exit('nothing to undo')
    for s in reversed(steps):
        if s[0] == 'new':                      # ours, made by this script
            print('  remove   %s' % s[1])
            if ins.apply and os.path.lexists(ins.at(s[1])):
                os.unlink(ins.at(s[1]))
        elif s[0] == 'move':
            print('  restore  %s' % s[1])
            if ins.apply and os.path.lexists(ins.at(s[2])):
                os.rename(ins.at(s[2]), ins.at(s[1]))
        elif s[0] == 'manifest':
            print('  restore  %d lines of %s' % (len(s[1]), MANIFEST))
            if ins.apply:
                have = open(ins.at(MANIFEST)).read().split('\n')
                first = open(ins.at(MANIFEST + '.before-native')).read().split('\n')
                back = set(have) | set(s[1])
                lines = [l for l in first if l in back]            # in the original's order
                with open(ins.at(MANIFEST), 'w') as w:
                    w.write('\n'.join(lines + [l for l in have if l not in set(first)]))
    if ins.apply:
        os.rename(ins.at(JOURNAL), ins.at(JOURNAL) + '.undone')


def main():
    a = sys.argv[1:]
    root = '/'
    if '--root' in a:
        i = a.index('--root')
        root = a[i + 1]
        del a[i:i + 2]
    apply, back = '--apply' in a, '--undo' in a
    names = [x for x in a if not x.startswith('--')]
    if set(x for x in a if x.startswith('--')) - {'--apply', '--undo'} or back == bool(names):
        sys.exit(__doc__)
    if apply and root == '/' and os.geteuid():
        sys.exit('this needs root: sudo %s %s' % (os.path.abspath(sys.argv[0]), ' '.join(sys.argv[1:])))
    ins = Installer(root, apply)
    if back:
        undo(ins)
    else:
        if 'menu' in names:
            menu(ins)
            names.remove('menu')
        if names:
            install(ins, names)
    print('done.' if apply else 'nothing changed; add --apply to do it.')


if __name__ == '__main__':
    main()
