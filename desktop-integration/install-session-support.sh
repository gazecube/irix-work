#!/bin/bash
# Install support files for the native runners installed by install-native.sh.
# Never restarts the display manager. Existing installed runners are preserved.
echo "note: this installs the old guest-memory runtime, which is DEPRECATED; see README.md (make, make install)" >&2
set -euo pipefail
repo=$(cd "$(dirname "$0")/.." && pwd)
if [ "${1:-}" != --apply ]; then
    echo "Usage: sudo $0 --apply"
    echo "Installs original guest files and native support libraries under /usr/lib/irix-recomp,"
    echo "the generic runner under /usr/libexec, and the installed session entry points."
    exit 0
fi
[ "$(id -u)" = 0 ] || { echo 'Run with sudo.' >&2; exit 1; }
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
recomp="$repo/build-irix-re/recomp"
support=/usr/lib/irix-recomp
for path in /usr/bin/X11/4Dwm /usr/bin/X11/xdm /usr/Cadmin/bin/clogin; do
    [ -x "$path" ] || { echo "Missing installed runner: $path" >&2; exit 1; }
done
install -d -m755 "$support" /usr/libexec /usr/local/libexec
rsync -a --chown=root:root --exclude='/tmp/***' --exclude='/dev/***' \
    --exclude='/root/***' "$repo/IRIX-TREE/" "$support/guest/"
cp -a --no-preserve=ownership "$recomp"/libirixcore.so \
    "$recomp"/libirixre.so* "$recomp"/libirixhostabi.so* "$support/"
install -m755 "$recomp/irix-guest-exec" /usr/libexec/irix-guest-exec
python3 "$repo/desktop-integration/relocate-session-support.py" --apply
python3 - "$repo" "$stage" <<'PY'
import sys
from pathlib import Path
repo, stage = map(Path, sys.argv[1:])
s = (repo/'irix-re/recomp/tools/irix-session.sh.in').read_text()
for key, value in {'@IRIX_RECOMP_ROOT@':'/usr/lib/irix-recomp/native',
                   '@IRIX_RUNTIME_TREE@':'/usr/lib/irix-recomp/guest',
                   '@CMAKE_CURRENT_BINARY_DIR@':'/usr/libexec'}.items():
    s = s.replace(key, value)
(stage/'irix-session').write_text(s)
PY
sh -n "$stage/irix-session"
cc -O2 -Wall -Wextra -Werror "$repo/desktop-integration/xsession/irix-xdm-session.c" \
    -o "$stage/Xsession.native"
install -m755 "$stage/irix-session" /usr/bin/irix-session.new
mv -f /usr/bin/irix-session.new /usr/bin/irix-session
install -m755 "$stage/Xsession.native" /var/X11/xdm/Xsession.native.new
mv -f /var/X11/xdm/Xsession.native.new /var/X11/xdm/Xsession.native
install -m755 "$stage/Xsession.native" "$support/guest/var/X11/xdm/Xsession.native"
install -m755 "$repo/desktop-integration/xsession/irix-xdm-login" /usr/local/libexec/irix-xdm-login
install -m755 "$repo/desktop-integration/xsession/irix-desktop-session" /usr/local/libexec/irix-desktop-session
python3 - "$support/guest" <<'PY'
import re, sys
from pathlib import Path
for root in (Path('/'), Path(sys.argv[1])):
    p = root/'var/X11/xdm/xdm-config.real'
    s = p.read_text()
    s = re.sub(r'(^DisplayManager[^\n]*\.loginProgram:\s*)[^\n]+',
               r'\g<1>/usr/local/libexec/irix-xdm-login', s, flags=re.M)
    p.write_text(s)
PY
install -d -m755 /etc/systemd/system/irix-xdm.service.d
install -m644 "$repo/desktop-integration/xdm/30-installed-paths.conf" \
    /etc/systemd/system/irix-xdm.service.d/30-installed-paths.conf
systemctl daemon-reload
echo 'Installed session support. Validate before restarting xdm; no services restarted.'
