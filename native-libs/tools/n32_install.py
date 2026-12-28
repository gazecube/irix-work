#!/usr/bin/env python3
"""Install the native IRIX programs at their original paths.  "make install" calls this.

    n32_install.py [--root DIR] [--apply] NAME...     install these programs ("all": every one there is; "menu": SGI's own
                                                      Toolchest menu; "data": the files they read, from the IRIX tree)
    n32_install.py [--root DIR] [--apply] --undo      put back what was there before

Without --apply it only says what it would do.

An older file of the same name stays beside the new one as NAME_old.  The libraries the programs need go to /usr/lib32 and
/usr/lib32/internal, where IRIX has them.  A library of the same name that is there already moves to /usr/lib/irix-recomp-old
and leaves the list of installed old files (/usr/lib/irix-recomp.manifest), so old programs take theirs from the build tree.
Data files never replace anything.  Nothing is deleted.  Every step is written to /usr/lib/irix-native.journal, which --undo
reads backwards.
"""
import json
import os
import shutil
import stat
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.environ.get('NATIVE_BUILD') or os.path.join(REPO, 'build/native')
TREE = os.environ.get('IRIX_TREE') or os.path.join(REPO, 'IRIX-TREE')
# what is built has its own directories as library path, then this, which leaves room for IRIX's
PAD = '/irix-library-path-goes-here' + '/' * 60
NEWPATH = b'/usr/lib32:/usr/lib32/internal:/usr/sysadm/adminclass'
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
    'gmemusage': '/usr/sbin/gmemusage',
    'ov': '/usr/sbin/ov',
    'desktop': '/usr/sbin/desktop',
    'background': '/usr/sbin/background',
    'windows': '/usr/sbin/windows',
    'iconcatalog': '/usr/sbin/iconcatalog',
    'iconcatalogedit': '/usr/sbin/iconcatalogedit',
    'nedit': '/usr/sbin/nedit',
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
    'haven': '/usr/sbin/haven',
    'xlock': '/usr/bin/X11/xlock',
    'noof': '/usr/sbin/noof',
    'bongo': '/usr/sbin/bongo',
    'ep': '/usr/sbin/ep',
    'jot': '/usr/sbin/jot',
    'atlantis': '/usr/demos/General_Demos/atlantis/atlantis',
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
    'iconkinds': '/usr/local/bin/iconkinds',
    'ewmhd': '/usr/local/bin/ewmhd',
    'xdnd-motif': '/usr/local/bin/xdnd-motif',
    'screenshot': '/usr/local/bin/screenshot',
    'mediad': '/usr/etc/mediad',
    # the ones that ran in emulation until 2026-12-27
    'bitmap': '/usr/bin/X11/bitmap',
    'xedit': '/usr/bin/X11/xedit',
    'xfontsel': '/usr/bin/X11/xfontsel',
    'xprop': '/usr/bin/X11/xprop',
    'xsm': '/usr/bin/X11/xsm',
    'disableXhost': '/usr/lib/desktop/disableXhost',
    'forceout': '/usr/lib/desktop/forceout',
    'fserv': '/usr/lib/desktop/fserv',
    'iconbooktocatalog': '/usr/lib/desktop/iconbooktocatalog',
    'runout': '/usr/lib/desktop/runout',
    'typeCache': '/usr/lib/desktop/typeCache',
    'ConvertLayout': '/usr/sbin/ConvertLayout',
    'PrintPanel': '/usr/sbin/PrintPanel',
    'accessworkstation': '/usr/sbin/accessworkstation',
    'cdplayer': '/usr/sbin/cdplayer',
    'desktophelp': '/usr/sbin/desktophelp',
    'dtUtilities': '/usr/sbin/dtUtilities',
    'fftr': '/usr/sbin/fftr',
    'filetype': '/usr/sbin/filetype',
    'ftr2mime': '/usr/sbin/ftr2mime',
    'imgview': '/usr/sbin/imgview',
    'infosearch': '/usr/sbin/infosearch',
    'isSuper': '/usr/sbin/isSuper',
    'remotedir': '/usr/sbin/remotedir',
    'routeprint': '/usr/sbin/routeprint',
    'sfconvert': '/usr/sbin/sfconvert',
    'sfinfo': '/usr/sbin/sfinfo',
    'sfplay': '/usr/sbin/sfplay',
    'soundplayer': '/usr/sbin/soundplayer',
    'ssplay': '/usr/sbin/ssplay',
    'sysmon': '/usr/sbin/sysmon',
    'adddefpriv': '/usr/sysadm/bin/adddefpriv',
    'addpriv': '/usr/sysadm/bin/addpriv',
    'addprivuser': '/usr/sysadm/bin/addprivuser',
    'checkpriv': '/usr/sysadm/bin/checkpriv',
    'glossary': '/usr/sysadm/bin/glossary',
    'ipanel': '/usr/sysadm/bin/ipanel',
    'permissions': '/usr/sysadm/bin/permissions',
    'privmgr': '/usr/sysadm/bin/privmgr',
    'rmdefpriv': '/usr/sysadm/bin/rmdefpriv',
    'rmpriv': '/usr/sysadm/bin/rmpriv',
    'rmprivuser': '/usr/sysadm/bin/rmprivuser',
    'sabgicons': '/usr/sysadm/bin/sabgicons',
    'sharefinder': '/usr/sysadm/bin/sharefinder',
    'sharemgr': '/usr/sysadm/bin/sharemgr',
    'viewlog': '/usr/sysadm/bin/viewlog',
}
WITH = {'sysmgr': ['ghinvMain', 'memdetail', 'gfxinfo'], 'runcatalog': ['runtask', 'runexec', 'runpanel', 'runpriv', 'listProc', 'killproc']}
# SGI's runpriv starts the helpers in privbin as root, for those whom /var/sysadm allows it; its own checks want everything owned by root
MODE = {'runpriv': 0o4755}
DIRS = {'runpriv': ['/var/sysadm/privhome']}
# where a library lives, if not in /usr/lib32
LIBDIRS = ['/usr/lib32/internal', '/usr/lib32/imdModels', '/usr/lib/devicelib', '/usr/lib32/savers/modules'] + ['/usr/sysadm/' + d for d in ('adminclass', 'authdso', 'catalogdso', 'paneldso', 'taskdso')]
# "menu": SGI's own Toolchest menu and what it starts that was never installed; files as they are, and links
MENU = ['/usr/lib/X11/system.chestrc', '/usr/lib/X11/system.4Dwmrc', '/usr/sbin/winterm', '/usr/sbin/startconsole', '/usr/lib/desktop/togglexhost']
LINKS = {'/usr/sbin/ipanel': '../../usr/sysadm/bin/ipanel', '/usr/sbin/SoftwareManager': 'swmgr', '/usr/bin/X11/xset': '../xset'}
# built from source, not lifted
SOURCE = {'repaint-fm', 'iconkinds', 'ewmhd', 'xdnd-motif', 'screenshot', 'gfxinfo', 'bsh', 'chkconfig'}
# files of this repository, as they are: path -> (source, mode)
FILES = {'/usr/local/bin/sgi-session': ('desktop-integration/xsession/sgi-session', 0o755),
         '/etc/udev/rules.d/61-console.rules': ('desktop-integration/xsession/61-console.rules', 0o644),
         # modern programs find fm and nedit
         '/usr/local/bin/fm-filemanager1': ('desktop-integration/native/filemanager1/fm-filemanager1', 0o755),
         '/usr/share/dbus-1/services/org.freedesktop.FileManager1.service': ('desktop-integration/native/filemanager1/org.freedesktop.FileManager1.service', 0o644),
         '/usr/share/applications/sgi-fm.desktop': ('desktop-integration/applications/sgi-fm.desktop', 0o644),
         '/usr/share/applications/sgi-nedit.desktop': ('desktop-integration/applications/sgi-nedit.desktop', 0o644)}
SYSADM = {d: sorted(os.listdir('%s/usr/sysadm/%s' % (TREE, d))) if os.path.isdir('%s/usr/sysadm/%s' % (TREE, d)) else [] for d in ('catalogdso', 'paneldso', 'taskdso')}
BY_NAME = {
    'libwioutil.so.1': ['libfile.so.1', 'libhttp.so.1', 'libftp.so.1'],
    'libdmedia.so.1': ['libaudioconvert.so', 'libaudiorateconv.so'],
    'runcatalog': SYSADM['catalogdso'] + SYSADM['paneldso'],
    'runtask': SYSADM['taskdso'],
    'screensaver': ['glsavers.so', 'xlock.so'],
    # what an icon on the desktop can stand for besides a file
    'libimdModel.so': ['libSaRemovableMediaModel.so', 'libSaFoundPrinterModel.so', 'libImdHostModel.so', 'libImdURLModel.so', 'libImdURLDirModel.so', 'libImdURLFileModel.so'],
    'haven': ['haven.so'],
    # only CD-ROM drives: a PC's hard disks must not be taken for Zip, Jaz or optical ones
    'mediad': ['dev_cdrom.so', 'fmt_cdda.so', 'fmt_dos.so', 'fmt_efs.so', 'fmt_hfs.so', 'fmt_iso.so', 'fmt_xfs.so'],
    'sabgicons': ['SaDiskClass.so'],
    'sharefinder': ['SaRemotePrinterClass.so', 'SaRemoteDirectoryClass.so'],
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
    i = b.find(PAD.encode() + b'\0')
    while i >= 0:                              # the whole string that ends in PAD becomes IRIX's directories
        start, end = b.rfind(b'\0', 0, i) + 1, i + len(PAD)
        b = b[:start] + NEWPATH.ljust(end - start, b'\0') + b[end:]
        i = b.find(PAD.encode() + b'\0')
    return b


def library(name):
    return next((p for p in ('%s/%s/%s' % (SRC, d, name) for d in ('lib', 'base')) if os.path.exists(p)), None)


def needed(path):
    r = subprocess.run(['readelf', '-dW', path], capture_output=True, text=True, check=True).stdout
    return [l.split('[')[1].split(']')[0] for l in r.splitlines() if '(NEEDED)' in l]


def libraries(files):
    """Our own libraries behind these files, also the ones they open by name."""
    seen, todo = set(), list(files)
    while todo:
        f = todo.pop()
        for n in needed(f) + BY_NAME.get(os.path.basename(f), []):
            p = library(n)
            if n not in seen and p:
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
        files[n] = '%s/bin/%s' % (SRC, n)
        if not os.path.exists(files[n]):
            sys.exit('not built yet: %s (run make first)' % files[n])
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
        ins.write(path, content(library(n)), 0o755)
    print('programs:')
    for n in names:
        path = PROGS[n]
        ins.makedirs(os.path.dirname(path))
        if os.path.lexists(ins.at(path)) and path not in ins.ours:
            ins.move(path, path + '_old')
        ins.write(path, content(files[n]), MODE.get(n, 0o755))
        for d in DIRS.get(n, []):
            ins.makedirs(d)
    for path, (f, mode) in FILES.items() if len(names) == len(PROGS) else ():
        ins.makedirs(os.path.dirname(path))
        ins.write(path, open(os.path.join(REPO, f), 'rb').read(), mode)
    if len(names) == len(PROGS):
        links(ins, aliases())
        for d, _, fs in os.walk(SRC + '/x-red'):               # SGI's pointers in red, as a theme for GTK and Qt
            to = '/usr/share/icons/x-red' + d[len(SRC + '/x-red'):]
            ins.makedirs(to)
            for f in sorted(fs):
                p = d + '/' + f
                if os.path.islink(p):
                    links(ins, {to + '/' + f: os.readlink(p)})
                else:
                    ins.write(to + '/' + f, open(p, 'rb').read(), 0o644)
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


def aliases():
    """IRIX's other names of our programs (colorscheme is schemebr, inform is xconfirm): links of the tree that lead to one."""
    top, ours, found = os.path.realpath(TREE), set(PROGS.values()), {}
    for d in ('/usr/sbin', '/usr/bin/X11', '/usr/bin', '/sbin', '/bin', '/usr/sysadm/bin'):
        for f in sorted(os.listdir(TREE + d)) if os.path.isdir(TREE + d) else ():
            p = '%s%s/%s' % (TREE, d, f)
            if os.path.islink(p) and os.path.realpath(p)[len(top):] in ours:
                found['%s/%s' % (d, f)] = os.readlink(p)
    return found


def data(ins):
    """Icons, file types, resources, manual pages: what IRIX's programs read, if it is not there yet."""
    print('data files:', flush=True)
    r = subprocess.run([sys.executable, '-B', os.path.join(REPO, 'desktop-integration/install-guest-data.py'), '--src', TREE, '--dest', ins.root or '/']
                       + (['--apply'] if ins.apply else []))
    if r.returncode:
        sys.exit('the data files could not be installed')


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


def main(argv=None):
    a = sys.argv[1:] if argv is None else list(argv)
    root = '/'
    if '--root' in a:
        i = a.index('--root')
        root = os.path.abspath(a[i + 1])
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
        # IRIX's 32-bit libraries live in /usr/lib32.  Some distributions keep their own there (Arch, multilib Debian): SGI's libXt
        # and libGL would push those aside and break the host's 32-bit programs.
        if any(os.path.exists(ins.at('/usr/lib32/' + f)) for f in ('libc.so.6', 'ld-linux.so.2')):
            sys.exit('/usr/lib32 holds the 32-bit libraries of this Linux distribution, but IRIX has its own there.\n'
                     'Install into a directory of its own (make install DESTDIR=/some/where, then use it as a root), or on a system\n'
                     'that keeps its 32-bit libraries in /usr/lib, as Gentoo does.')
        with_data = 'data' in names
        names = [n for n in names if n != 'data']
        if 'menu' in names:
            menu(ins)
            names.remove('menu')
        if names:
            install(ins, names)
        if with_data:                          # after the programs: the Icon Catalog lists those that are there
            data(ins)
    print('done.' if apply else 'nothing changed; add --apply to do it.')


if __name__ == '__main__':
    main()
