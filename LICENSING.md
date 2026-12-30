# What the license covers

The LICENSE file (Apache License 2.0) covers the code written for this project: the lifter, the C library and OpenGL layers, the
build and install scripts, the desktop tools, the tests and the documentation.

It does not cover the following. These files belong to others and keep their own terms. They are exempt, whether or not a
file says so itself.

| Files | Whose, and under what terms |
|---|---|
| mediad-linux/mediad-linux/ | a Linux port of SGI's mediad; the original code is Silicon Graphics' |
| desktop-integration/native/gr_osview/include/ | system headers of Silicon Graphics, AT&T and the University of California |
| irix-re/libSgm/include/Sgm/ThumbWheel.h, irix-re-verification/libSgm/include/Sgm/ThumbWheel.h | Silicon Graphics |
| native-libs/irix-compat/include/: uadmin.h, capability.h, cap_net.h; native-libs/nativemem/: syssgi.h, _wchar.h | written after Silicon Graphics' headers of these names |
| native-libs/irix-compat/include/sys/irix_stropts_uapi.h | part for the Linux kernel: GPL 2.0, as the file says |
| desktop-integration/icons/vlc-disc.fti, vlc-disc-image.fti, iso-file.fti | the disc in these icons is from Silicon Graphics' CD-ROM icon; the cone of the first two is VLC's sign, a trademark of VideoLAN |
| native-libs/mediad/addon.dvd.fti, addon.bluray.fti | drawn here, but the logos they show are trademarks of the DVD Format/Logo Licensing Corporation and the Blu-ray Disc Association |
| MFBX/patches/ | changes to X.org's server, under the license of the files they change |
| native-libs/patches/, irix-re/4Dwm/ | changes to and parts of Motif and Xt, under the license of the originals |
| userland/bsh/, userland/patches/, userland/libc/patches/, native-libs/nativemem/irixsrc/ (patches) | changes to the source of IRIX; the original code is Silicon Graphics' |
| irix-re/evidence/irix-657m-src, irix-re/4Dwm/upstream-motif | submodules: other projects with their own terms |

Files of IRIX itself are not part of this repository, and the license gives no rights to them, nor to what the lifter makes of
them. IRIX, Silicon Graphics and SGI are names of their owners. This project is not connected with them.
