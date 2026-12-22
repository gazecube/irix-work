#!/bin/sh
# snapshot.sh : copy the lifted programs and all their libraries to live/ (bin, lib), so that rebuilds do not touch what is in use.
# live/run PROG [ARG...] starts one.  The new copy is made next to the old one and swapped in; running programs keep their files.
cd /home/nekron/opt/claude-work/n32 || exit 1
rm -rf /home/nekron/opt/claude-work/n32/live.new
mkdir -p live.new/bin live.new/lib
for p in usr_sbin_xwsh:xwsh usr_sbin_fm:fm usr_bin_X11_4Dwm:4Dwm usr_bin_X11_toolchest:toolchest usr_bin_X11_xconfirm:xconfirm usr_sbin_desktop:desktop usr_sbin_background:background usr_sbin_windows:windows usr_sbin_iconcatalog:iconcatalog usr_sbin_ov:ov usr_bin_X11_tellwm:tellwm usr_sbin_soundscheme:soundscheme usr_sysadm_bin_sysmgr:sysmgr var_www_cgi_bin_ghinv_ghinvMain:ghinvMain var_www_cgi_bin_ghinv_memdetail:memdetail usr_bin_X11_reaper:reaper usr_bin_X11_wait4wm:wait4wm usr_sbin_bgicons:bgicons usr_sbin_FLtoPopDB:FLtoPopDB usr_sbin_genDeviceIcons:genDeviceIcons usr_sbin_setAudioDevice:setAudioDevice usr_lib_desktop_fmserv:fmserv usr_lib_desktop_makeIconVisuals:makeIconVisuals usr_lib_desktop_preallocColors:preallocColors usr_lib_desktop_telldesktop:telldesktop usr_lib_desktop_makeDotDesktop:makeDotDesktop usr_lib_desktop_newer:newer usr_lib_desktop_setPowerSaver:setPowerSaver usr_bin_X11_userenv:userenv usr_bin_X11_xdpyinfo:xdpyinfo usr_bin_X11_xhost:xhost usr_bin_X11_xlistscrns:xlistscrns usr_bin_X11_xlsatoms:xlsatoms usr_bin_gettxt:gettxt usr_sbin_audiostate:audiostate usr_sbin_imdmonitor:imdmonitor usr_sbin_syserrpanel:syserrpanel; do
	cp "smoke/bin/${p%%:*}" "live.new/bin/${p##*:}" || exit 1
done
for f in $(for b in live.new/bin/* smoke/out/libifl[A-Z]*.so; do ldd "$b" 2>/dev/null; done | awk '/claude-work/{print $3}' | sort -u); do cp -L "$f" live.new/lib/ || exit 1; done
for p in libaudioconvert.so libaudiorateconv.so libfile.so.1 libhttp.so.1 libftp.so.1 libwioutil.so.1; do cp -L "smoke/out/$p" live.new/lib/ || exit 1; done      # the web library opens these by name
for p in GIF JFIF PNG SGI TIFF XBM XPM BMP PPM; do cp -L "smoke/out/libifl$p.so" live.new/lib/ 2>/dev/null; done      # opened by name, not linked
cp netguard32.so live.new/lib/
# the library path inside the files: the copy's own directory
python3 - <<'PY'
import glob
old = [b'/home/nekron/opt/claude-work/n32/smoke/out:/home/nekron/opt/claude-work/n32/out\0', b'$ORIGIN']
new = b'/home/nekron/opt/claude-work/n32/live/lib\0'
for f in glob.glob('/home/nekron/opt/claude-work/n32/live.new/*/*'):
    b = open(f, 'rb').read()
    if old[0] in b:
        b = b.replace(old[0], new.ljust(len(old[0]), b'\0'), 1)
        open(f, 'wb').write(b)
    elif old[1] not in b and b'libnetguard' not in b and 'netguard' not in f:
        print('no library path in', f)
PY
cat > live.new/run <<'EOR'
#!/bin/sh
# run PROG [ARG...] : a lifted program from this copy, its network calls limited to this machine (its children's are not)
p=$1; shift
LD_PRELOAD=/home/nekron/opt/claude-work/n32/live/lib/netguard32.so exec "/home/nekron/opt/claude-work/n32/live/bin/$p" "$@"
EOR
chmod +x live.new/run
rm -rf /home/nekron/opt/claude-work/n32/live.old
[ -d live ] && mv live live.old
mv live.new live
ls live/bin | tr '\n' ' '; ls live/lib | wc -l; du -sh live | cut -f1
