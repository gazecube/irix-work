#!/bin/sh
# relib.sh : relift the base libraries and every library the desktop uses, then the desktop programs (relib.sh link: only what a change of the libc layer needs).  Log: smoke/relib.log
cd /home/nekron/opt/claude-work/n32 || exit 1
if [ "$1" = link ]; then ./build32.sh || exit 1; else ./build32.sh lift || exit 1; fi
python3 - <<'PY'
import sys,re,os
sys.path.insert(0,'/home/nekron/opt/claude-work/n32')
import smoke32 as s
names='libimdApp.so libsaAdminUI.so libMediaViewer.so libwebfetch.so.1 libimdFtrGallery.so libSgm.so.1 libvk.so.1 libXpm.so.1 libXmu.so libwebviewer.so.3 libaudiofile.so.2 libdmedia.so.1 libfpe.so libsaNetwork.so libfile.so.1 libhttp.so.1 libftp.so.1 libiflGIF.so libiflJFIF.so libiflPNG.so libiflSGI.so libiflTIFF.so libiflXBM.so libiflXPM.so libiflBMP.so libiflPPM.so'.split()
for n in s.closure(names):
    if n in s.PREBUILT or n in s.NATIVE: continue
    for f in (s.OUT/n, s.WORK/'lib'/re.sub(r'\W','_',n)/'tried'):
        if f.exists() and not f.is_symlink(): f.unlink()
PY
python3 -u smoke32.py libs libimdApp.so libsaAdminUI.so libMediaViewer.so libwebfetch.so.1 libimdFtrGallery.so libSgm.so.1 libvk.so.1 libXpm.so.1 libXmu.so libwebviewer.so.3 libaudiofile.so.2 libdmedia.so.1 libfpe.so libsaNetwork.so libfile.so.1 libhttp.so.1 libftp.so.1 libiflGIF.so libiflJFIF.so libiflPNG.so libiflSGI.so libiflTIFF.so libiflXBM.so libiflXPM.so libiflBMP.so libiflPPM.so
./one.sh usr_sbin_desktop usr_sbin_fm usr_sbin_iconcatalog usr_sbin_windows usr_sbin_background usr_bin_X11_4Dwm usr_bin_X11_toolchest usr_sbin_xwsh usr_bin_X11_xconfirm usr_sbin_ov usr_bin_X11_tellwm usr_sbin_soundscheme usr_sysadm_bin_sysmgr var_www_cgi_bin_ghinv_ghinvMain var_www_cgi_bin_ghinv_memdetail usr_lib_desktop_fmserv usr_bin_X11_wait4wm usr_bin_X11_reaper usr_lib_desktop_makeIconVisuals usr_lib_desktop_preallocColors usr_lib_desktop_telldesktop usr_sbin_bgicons usr_sbin_FLtoPopDB usr_sbin_genDeviceIcons usr_sbin_setAudioDevice
echo ALL DONE
