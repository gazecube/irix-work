# Hardware candidate build and login status

Build configuration must explicitly set localstatedir=/var as well as prefix=/usr and sysconfdir=/etc. The build previously cached /var/local, preventing the server from opening its default log during xdm startup. The candidate now reports Xsgi and writes /var/log/Xsgi.<display>.log. Its installed executable is Xsgi; Xorg and X remain compatibility aliases.

```
meson configure MFBX/build --prefix=/usr --sysconfdir=/etc --localstatedir=/var --vendor_name=Xsgi --vendor_name_short=Xsgi
ninja -C MFBX/build hw/xfree86/Xsgi hw/xfree86/glamor_egl/libglamoregl.so
```

The candidate build now produces an Xsgi executable and matching glamor module; Xorg and X remain compatibility aliases. The current build is installed under `/opt/mfbx-candidate`: `Xorg-mfbx` runs `Xsgi -sgi-planes`, and the candidate contains matching `libglx`, `libwfb`, `libshadow`, and `libglamoregl` modules. The previous candidate is preserved at `/opt/mfbx-candidate.rollback-20261024-102738`. The patched Radeon driver under `modules/drivers` is retained. The original xdm login-to-session path was tested on :44 / VT3 without an explicit log file and confirmed working by the user. The main service is configured to select the candidate at its next start; do not start it while another X server owns :0. The currently running stock Xorg on :0 was left untouched; a reboot or xdm restart is required to start the installed candidate.

The session launcher exists at /usr/bin/irix-session, with an IRIX Desktop session-menu entry under /usr/share/xsessions/. Existing native xdm helpers still invoke the valid project quick/irix-session target.

One initial-grey desktop repaint symptom is intermittent: reported after the first xdm trial, absent in the next trial without a repaint-code change. Keep it as a daily-use follow-up, not a declared fix.
