# compat/: what stands in for IRIX on Linux (ours); include/: SGI's own headers; the program itself comes from SRC, with patches/
SRC ?= $(HOME)/Projects/irix-657m-src/eoe/cmd/gr_osview
REPO := $(abspath ../../..)
CC = clang
CFLAGS = -m32 -O2 -w -Wno-error=incompatible-function-pointer-types -D_GNU_SOURCE -DFIXGFX -D_KMEMUSER -D_LANGUAGE_C \
         -Icompat/include -Iinclude -include irixcompat.h -I$(SRC)
CFILES = main setup initbar drawbar input getinfo rtbar remote
OBJ = $(addprefix build/,$(addsuffix .o,$(CFILES))) build/shim.o build/kinfo.o build/iglxlib.o

all: gr_osview

build:
	mkdir -p build

build/%.o: $(SRC)/%.c | build
	$(CC) $(CFLAGS) -c $< -o $@

build/setup.c: patches/setup-skip-missing-disk.patch
# the memory bars count megabytes, not pages: from 1024 MB on SGI's own number format shows gigabytes, as for the disks
build/drawbar.c: patches/drawbar-memory-in-gigabytes.patch
build/initbar.c: patches/initbar-memory-in-gigabytes.patch
# a wide font is made smaller until it fits, but not smaller than one can read
build/rtbar.c: patches/rtbar-readable-fonts.patch
build/setup.c build/drawbar.c build/initbar.c build/rtbar.c: build/%.c: $(SRC)/%.c | build
	patch -s -o $@ $< $(filter patches/$*%,$^)

build/setup.o build/drawbar.o build/initbar.o build/rtbar.o: build/%.o: build/%.c
	$(CC) $(CFLAGS) -c $< -o $@

build/drawbar.o: CFLAGS += -Dargs=ap

build/shim.o: compat/shim.c | build
	$(CC) $(CFLAGS) -c $< -o $@

build/kinfo.o: $(REPO)/irix-re/recomp/runtime/IrixKernelInfo.c | build
	$(CC) -m32 -O2 -w -D_GNU_SOURCE -Icompat/include -Iinclude -c $< -o $@

build/iglxlib.o: $(REPO)/desktop-integration/n32-toolchain/irisgl/iglxlib.c | build
	$(CC) -m32 -O2 -w -D_GNU_SOURCE -Icompat/include -Iinclude -c $< -o $@

gr_osview: $(OBJ)
	$(CC) -m32 -o $@ $(OBJ) -lX11 -lm

clean:
	rm -rf build gr_osview
