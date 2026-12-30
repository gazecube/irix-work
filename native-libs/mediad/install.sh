#!/bin/sh
# install.sh [ROOT]: Blu-ray and DVD discs for the converted mediad.  Needs root, and SGI's filetype folder and fftr.
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=${1%/}
ft=$root/usr/lib/filetype
tmp=$(mktemp -d)
trap 'rm -r "${tmp:?}"' EXIT

gcc -std=gnu17 -m32 -O2 -Wall -shared -fPIC -Wl,-soname,fmt_udf.so -o "$tmp/fmt_udf.so" "$here/fmt_udf.c"
install -D -m 755 "$tmp/fmt_udf.so" "$root/usr/lib/devicelib/fmt_udf.so"
install -D -m 755 "$here/mount.sh" "$root/etc/mount"
install -D -m 755 "$here/umount.sh" "$root/etc/umount"
install -D -m 644 "$here/59-irix-cdrom.rules" "$root/etc/udev/rules.d/59-irix-cdrom.rules"
mkdir -p "$root/usr/sbin"
[ -e "$root/usr/sbin/eject" ] || ln -s ../etc/mediad "$root/usr/sbin/eject"

# the types and their labels; the desktop only takes types of drives from devices.otr
install -D -m 644 "$here/udf.ftr" "$ft/devices/udf.ftr"
install -D -m 644 "$here/addon.dvd.fti" "$ft/devices/iconlib/addon.dvd.fti"
install -D -m 644 "$here/addon.bluray.fti" "$ft/devices/iconlib/addon.bluray.fti"
sed '/^devices.otr:/{n;s/ devices.ftr -o/ devices.ftr udf.ftr -o/;}' "$ft/Makefile" > "$tmp/Makefile"
install -m 644 "$tmp/Makefile" "$ft/Makefile"
(cd "$ft/devices" && /usr/sbin/fftr devices.ftr udf.ftr -o "$tmp/devices.otr")
install -m 644 "$tmp/devices.otr" "$ft/devices.otr.new"
mv "$ft/devices.otr.new" "$ft/devices.otr"

echo 'installed: reload udev, start mediad again, and log in again for the icons'
