CC = clang
CFLAGS = -O2 -Wall $(shell pkg-config --cflags libdrm)
all: gfxinfo
gfxinfo: gfxinfo.c
	$(CC) $(CFLAGS) -o $@ $< $(shell pkg-config --libs libdrm)
clean:
	rm -f gfxinfo

ROOT ?= $(abspath ../../../build-irix-re/recomp/root)
install: gfxinfo
	install -D -m 755 gfxinfo $(ROOT)/usr/gfx/gfxinfo
