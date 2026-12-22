# Radeon scanout with separate MFBX drawing planes

Apply `0001-use-composed-screen-pixmap-for-scanout.patch` to xf86-video-ati 22.0.0, tested at upstream commit f317c8908e8759df49bff8a78a8adee2266a036e.

MFBX keeps the root window drawing pixmap in the image plane and composes all planes into GetScreenPixmap(). Radeon previously selected GetWindowPixmap(root) for direct scanout, scanout copies, and TearFree updates. That bypassed the indexed planes even when the composition and its readback were correct. Its scanout Damage must likewise track the composed screen pixmap, including rebinding on modesets.

Build with the matching Xorg SDK:

```
./autogen.sh --prefix=/opt/mfbx-candidate --with-xorg-module-dir=/opt/mfbx-candidate/modules
make -j4
```

Stage src/.libs/radeon_drv.so in /opt/mfbx-candidate/modules/drivers/. The candidate Xorg wrapper searches this module directory before the system directory. Do not replace the system driver until hardware behavior is confirmed.

The patch changes no plane formats or client rendering routes. It aligns the driver's displayed source and Damage tracking with the server's completed screen composition.
