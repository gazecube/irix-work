# IRIX/x86

**IRIX's userland on a Linux kernel that has been taught to behave like SGI's.** The kernel is Linux; SGI's own is not ported. Yet.

SGI's own IRIX 6.5 desktop - 4Dwm, the Toolchest, fm, winterm, System Manager and the rest - as
ordinary Linux programs. Not an emulator and not a lookalike: the original MIPS programs are
translated to C once, compiled for i386, and then run like anything else.

![4Dwm with the Toolchest, fm, gr_osview, the Desks Overview and Puyo Puyo in a window](screenshots/desktop.png)

*In daily use: 4Dwm, the Toolchest, fm, gr_osview and the Desks Overview, with a port of Puyo Puyo.*

An independent project, not affiliated with or endorsed by SGI or HPE. IRIX is a trademark of its owner.

> ## The old runtime is deprecated (December 2026)
>
> There used to be a different way: programs translated to x86_64 that kept their memory in
> big-endian IRIX layout and ran on a large compatibility runtime (`libirixcore.so`, built with CMake
> from `irix-re/recomp`). **That path is deprecated. Do not start anything new on it.**
>
> - No new features and no fixes go into it.
> - It stays in the repository only until nothing needs it any more, and will then be removed.
> - Nothing of the desktop needs it. The older O32 format, long the reason to keep it, has a converter of its own now.
> - Its replacement is described below, and is what `make` builds.
>
> Which files belong to it: see [Old and new](#old-and-new).

## Building

You need IRIX itself: you bring your own copy.

1. **Put IRIX in its place.** With the installation CDs of IRIX 6.5 (or copies of them) below one directory:

       make tree DIST=/where/they/are

   This unpacks them into `IRIX-TREE`. If you have an unpacked or installed IRIX already, put it there yourself
   (or a link to it), so that `IRIX-TREE/usr/bin/X11/4Dwm` and `IRIX-TREE/lib32/libc.so.1` exist.
   `native-libs/tools/irix_inst_extractor.py` without arguments opens a window for looking around in the CDs and
   taking out single files.
2. **`make`**
3. **`sudo make install`**

The first `make` fetches the IRIX 6.5.7 source (a submodule, 170 MB), which a few parts are built from, and
takes about ten minutes on eight cores; it can be stopped and goes on where it was. After that only what changed
is built again. `make check` says what is missing.

Tools: gcc that can build i386 programs (`-m32`), binutils, Python 3, llvm-mc, patch, pkg-config, and the
headers and i386 libraries of X11, Xext, crypt and OpenGL; also libpng and libdrm.

| | |
|---|---|
| `make tree DIST=...` | unpack IRIX's installation CDs into `IRIX-TREE` |
| `make check` | is everything in its place? |
| `make status` | what was built |
| `make test` | tests of the C library layer |
| `make install` | install at the original IRIX paths (as root) |
| `make uninstall` | put back what was there before (as root) |
| `make clean` | remove what was built |

`make install DESTDIR=/some/where` installs below a directory instead.

### Before you install

IRIX programs look for their files at fixed places, so they are installed where IRIX has them: `/usr/sbin/fm`,
`/usr/bin/X11/4Dwm`, `/usr/lib32/libXm.so.1`. Anything of the same name is kept as `NAME_old`, every step is
recorded in `/usr/lib/irix-native.journal`, and `make uninstall` goes back.

IRIX has its 32-bit libraries in `/usr/lib32`. **Some distributions use that directory for their own 32-bit
libraries (Arch, for one); there the installation refuses to start.** It is made for a system that keeps them in
`/usr/lib`, like Gentoo, which is where all of this is used every day.

`runpriv`, which starts System Manager's helpers, is setuid root, as on IRIX, and follows IRIX's rules in
`/var/sysadm`.

### Logging in

`/usr/local/bin/sgi-session` runs SGI's own session script (`/var/X11/xdm/Xsession.dt`). As the last line of
`~/.xinitrc`:

    exec dbus-launch --exit-with-session /usr/local/bin/sgi-session

It needs a writable `/dev/console`: the installed udev rule gives that to the group `video`.

## What works

Used daily: 4Dwm, Toolchest, fm with its icons and the desktop background, winterm (xwsh), the Icon Catalog, the
desks overview, sounds, System Manager with its plug-ins, Process Manager, and the settings panels.

Also built by `make`: IRIS GL, through SGI's own IGLOO on top of OpenGL, and with it the screen savers.

Runs on the author's machine, but `make` does not build it yet:

- SGI's own X server (Xsgi) with the visual login (xdm and Clogin) in front of the desktop
- SGI's 3D demos: buttonfly, ideas, flight, atlantis and more
- O32 programs: IconSmith, and Blender 1.80a in IRIS GL

![SGI's demos atlantis, ideas and newton, and a shell that says Linux and i386](screenshots/demos.png)

*SGI's own demos, on the original Xsgi: atlantis, ideas and newton.*

Not yet: Open Inventor, most of the video and media programs, Software Manager.

The icons come from IRIX's own file type rules: a converted program carries the tag (`tag(1)`) of its original.

Around it, made for this project:

- `xdnd-motif`: drag and drop between fm and modern programs, both ways: files, and web addresses as web jumpers
- `ewmhd`: full screen and self-made title bars of modern programs under 4Dwm
- `screenshot`: the screen with all its layers, on the Print key
- `gr_osview`, built from SGI's source, with memory in gigabytes and the network interfaces of the machine
- `MFBX/`: an X server with SGI's overlay, popup and underlay planes (optional; the desktop also runs on
  a plain X.org server)

## Where this is going

1. The rest of IRIX's userland.
2. Every package a tardist, installed with SGI's own Software Manager: a distribution of its own.
3. SGI's kernel. One day.

The first is being worked on, the others are plans.

Programs that expect the behaviour of IRIX's kernel get it from the C library layer, so an ordinary Linux kernel will do. The
author's kernel does more of it itself; those changes are not in this repository yet.

## Old and new

| | new: native | old: guest-memory runtime (**deprecated**) |
|---|---|---|
| how | MIPS to C to i386, little-endian memory, the host's Xlib and libc behind a thin layer | MIPS to C to x86_64, big-endian guest memory, bridges for every call |
| a program | a normal i386 executable | a runner with a 100 MB runtime |
| build | `make` | CMake in `irix-re/recomp` |
| translator ([guide](irix-re/recomp/tools/README.md)) | `irix-re/recomp/tools/lift_n64.py` (N32 and N64), `lift_o32.py`, `o32_sigs.py`, `lift64_mem.h`, `n64_*.py`, `elf_n32.py` | everything else in `irix-re/recomp/tools` |
| C library | `native-libs/nativemem/shim`, `audio`, `gl`, `irixsrc` | `irix-re/recomp/runtime` (except `IrixKernelInfo.c`, which both use) |
| install | `make install` | `install-arch.sh`, `desktop-integration/install-irix.sh`, `install-native.sh`, `install-session-support.sh` |
| session | `desktop-integration/xsession/sgi-session` | `irix-desktop-session`, `irix-xdm-*`, `irix-session.sh.in` |

`native-libs/TRANSITION.md` has the plan behind the change, `native-libs/nativemem/shim` the details of the
C library layer.

## Legal

IRIX and its programs belong to their owners. The build takes the programs from your own copy of IRIX; there are none in this repository.

## License

Copyright 2026 Nekron, as far as copyright applies; much of the code was written by AI models under Nekron's direction.
Apache License 2.0, see [LICENSE](LICENSE) and [NOTICE](NOTICE). Some files belong to others and are exempt: [LICENSING.md](LICENSING.md) lists them. They include a few system headers of IRIX and changes to its source.
