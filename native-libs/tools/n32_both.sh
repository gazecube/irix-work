#!/bin/sh
# both.sh SCRIPT.py : run a window manager test with the native programs on :99 and the old ones on :98 at the same time
O=/home/nekron/Projects/irix-work/build-irix-re/recomp/root/usr
cd /home/nekron/opt/claude-work/n32
D=:98 H=/home/nekron/opt/claude-work/n32/t/wmhome98 TAG=old FM=$O/sbin/fm BG=$O/sbin/background WM=$O/bin/X11/4Dwm OV=$O/sbin/ov timeout 55 ./wmrig.sh "$1" > t/rig/old.out 2>&1 &
TAG=native timeout 55 ./wmrig.sh "$1" > t/rig/native.out 2>&1
wait
for x in old native; do echo "##### $x"; grep -v ld.so t/rig/$x.out; done
