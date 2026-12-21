#!/bin/sh
# wmrig.sh SCRIPT.py : lifted 4Dwm with a copy of the user's desktop state (t/wmhome) and a few lifted clients on :99; SCRIPT.py drives it.
# Results go to t/rig.  Everything is started with the network guard, in a sandbox whose home is the copy.
W=${WM:-/home/nekron/opt/claude-work/n32/smoke/bin/usr_bin_X11_4Dwm}
B=/home/nekron/opt/claude-work/n32/smoke/bin
unset XENVIRONMENT XFILESEARCHPATH XUSERFILESEARCHPATH XAPPLRESDIR      # whatever started me may have set these (Netscape does)
exec bwrap --ro-bind / / --dev /dev --proc /proc --tmpfs /tmp --bind /tmp/.X11-unix /tmp/.X11-unix --bind "${H:-/home/nekron/opt/claude-work/n32/t/wmhome}" /home/nekron \
 --ro-bind /home/nekron/opt/claude-work/n32 /home/nekron/opt/claude-work/n32 --ro-bind /home/nekron/Projects/irix-work /home/nekron/Projects/irix-work --bind /home/nekron/opt/claude-work/n32/t/rig /home/nekron/rig \
 --ro-bind /home/nekron/opt/claude-work/n32/t/root/usr/lib32 /usr/lib32 --ro-bind /home/nekron/opt/claude-work/n32/t/root/usr/lib/irix-recomp.manifest /usr/lib/irix-recomp.manifest --ro-bind /home/nekron/opt/claude-work/n32/t/root/usr/sysadm/bin /usr/sysadm/bin --ro-bind /home/nekron/opt/claude-work/n32/t/root/var/www/cgi-bin /var/www/cgi-bin --ro-bind /home/nekron/opt/claude-work/n32/t/root/usr/gfx /usr/gfx \
 --dev-bind-try /dev/dri /dev/dri \
 --chdir /home/nekron --unshare-pid --die-with-parent --setenv HOME /home/nekron --setenv DISPLAY "${D:-:99}" --setenv WM "$W" --setenv B "$B" --setenv O /home/nekron/Projects/irix-work/build-irix-re/recomp/root/usr --setenv G "/home/nekron/opt/claude-work/n32/netguard32.so /home/nekron/opt/claude-work/n32/segv32.so" \
 python3 "$@"
