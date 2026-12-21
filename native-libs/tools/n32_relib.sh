#!/bin/sh
# relib.sh : relift the base libraries and every library the desktop uses, then the desktop programs.  Log: smoke/relib.log
cd /home/nekron/opt/claude-work/n32 || exit 1
./build32.sh lift || exit 1
python3 - <<'PY'
import sys,re,os
sys.path.insert(0,'/home/nekron/opt/claude-work/n32')
import smoke32 as s
names='libimdApp.so libsaAdminUI.so libMediaViewer.so libwebfetch.so.1 libimdFtrGallery.so libSgm.so.1 libvk.so.1 libXpm.so.1 libXmu.so'.split()
for n in s.closure(names):
    if n in s.PREBUILT or n in s.NATIVE: continue
    for f in (s.OUT/n, s.WORK/'lib'/re.sub(r'\W','_',n)/'tried'):
        if f.exists() and not f.is_symlink(): f.unlink()
PY
python3 -u smoke32.py libs libimdApp.so libsaAdminUI.so libMediaViewer.so libwebfetch.so.1 libimdFtrGallery.so libSgm.so.1 libvk.so.1 libXpm.so.1 libXmu.so
./one.sh usr_sbin_desktop usr_sbin_fm usr_sbin_iconcatalog usr_sbin_windows usr_sbin_background usr_bin_X11_4Dwm usr_bin_X11_toolchest
echo ALL DONE
