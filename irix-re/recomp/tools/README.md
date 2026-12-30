# The lifter: IRIX programs as native Linux ones

It turns a finished MIPS program or shared library of IRIX 6.5 into C, which gcc compiles for the PC. No emulator runs
afterwards: the result is an ordinary Linux library or program that calls the host's X11, OpenGL and libc.

| IRIX | becomes | used for |
|---|---|---|
| N32 (32-bit) | i386 | the whole desktop: 4Dwm, fm, the control panels, Motif, IRIS GL |
| N64 (64-bit) | x86_64 | libXt and libXm run; less tested |
| O32 (old 32-bit) | i386 | single programs (IconSmith, Blender 1.80a) with `lift_o32.py`; not part of `make` |

No program of IRIX is part of this repository. You need your own IRIX, installed or unpacked.

## Try it

You need Python 3, gcc that can also build 32-bit programs, binutils, and the 32-bit X11 development files.

libcrypt.so is a good start. It is small, and its answers can be checked, because the classic Unix password function gives the
same result on every system:

```
git clone https://github.com/gazecube/irix-x86.git
cd irix-x86
export IRIX_TREE=/path/to/your/irix
python3 native-libs/tools/native.py lift $IRIX_TREE/usr/lib32/libcrypt.so
```

The first run also fetches the public IRIX source (a submodule of 170 MB; a few parts of the C library come from it) and
builds the C library layer. The result is build/native/lib/libcrypt.so. A program that uses it:

```
cat > try.c <<'EOF'
#include <stdio.h>
extern char *crypt(const char *key, const char *salt);
int main(int n, char **v) { printf("%s\n", crypt(v[1], v[2])); return n != 3; }
EOF
B=$PWD/build/native
gcc -m32 -o try try.c $B/lib/libcrypt.so $B/base/libc.so.1 -Wl,-rpath,$B/lib:$B/base
./try password ab
```

It prints abJnggxhB/yWI, as crypt() does anywhere.

The same command takes programs, and several files at once. Libraries they need are taken from the tree and lifted too. For
the complete desktop see the README at the top: make, make install.

## How it works

- Every MIPS function becomes one C function. The registers are its local variables, the stack frame is a local array.
- Pointers are real pointers, so lifted and native code can pass each other data and call each other.
- **Byte order:** SGI's machines are big-endian, PCs are not. Values are kept the PC's way round, and a small map in memory
  remembers for each word how it was written: as a number of 4 or 8 bytes, or as single bytes. A load that does not match
  puts the value together the way a MIPS would have seen it (lift64_mem.h). This is what makes text, files and
  structures come out right without knowing the program's types.
- **Functions of the host** are called with their real prototypes, read from the debug information of the host's headers
  (n64_protos.py). Structures that a pointer names are converted before the call.
- **The C library layer** (native-libs/nativemem/shim) stands in for IRIX's libc.so.1: structures with another layout, other
  error numbers, sproc, /proc, and so on.

## What it had to learn

Compilers and programmers did things that no C function can do. Some that are handled:

- a function that takes its caller's stack frame off the stack to end the caller's loop (the command interpreter of IRIS GL)
- libraries with their data before the code (IGLOO, SGI's IRIS GL on top of OpenGL)
- addresses of code that are put together at run time, and jump tables
- results in two floating point registers at once, and long double as a pair of doubles
- memory at fixed addresses that the IRIX kernel gave to graphics programs

## Limits

- Only dynamically linked N32 and N64 files.
- A function that cannot be lifted becomes a stub that stops the program when it is called. The log of each part
  (build/native/work/.../log.txt) lists them.
- Calls into the host through a table of addresses have no prototype. Functions that take or return floating point numbers, or
  data in SGI's byte order, then need a wrapper in the C library layer (see irixlibc_gl.inc).
- Code that is written into memory at run time does not work.

## The files

| File | |
|---|---|
| lift_n64.py | the lifter, for N32 and N64; its options are described at its top |
| lift64_mem.h | loads, stores and the map of byte orders; goes into every lifted library |
| elf_n32.py, elf_n64.py | readers for IRIX's object files |
| n64_protos.py | prototypes from the host's headers |
| n64_types.py | layouts of structures, for libraries with typed class records (Xt, Motif) |

native-libs/tools/native.py puts it all together. The C library layer has its own tests: make test.
