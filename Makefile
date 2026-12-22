# The native IRIX desktop.
#
#   1. make tree DIST=/where/the/IRIX/CDs/are   (or put an unpacked IRIX 6.5 into IRIX-TREE yourself)
#   2. make
#   3. as root: make install
#
# make check        is everything in its place?
# make status       what was built
# make test         the tests of the libc layer
# make uninstall    as root: put back what was there before
# make clean        remove what was built
#
# IRIX_TREE=, IRIX_SOURCE=, NATIVE_BUILD= name other places; DESTDIR= installs below a directory.

PYTHON ?= python3
DESTDIR ?=
IRIX_TREE ?= IRIX-TREE
export IRIX_TREE
NATIVE = $(PYTHON) -B native-libs/tools/native.py

all:
	@$(NATIVE) build

# IRIX's own files, from its installation CDs or copies of them, all below one directory.  Never into a tree that exists.
tree:
	@test -n "$(DIST)" || { echo 'say where the IRIX CDs are: make tree DIST=/some/where'; exit 2; }
	@test ! -e "$(IRIX_TREE)" || { echo '$(IRIX_TREE) is there already; nothing done'; exit 1; }
	@$(PYTHON) -B native-libs/tools/irix_inst_extractor.py "$(DIST)" -q -o "$(IRIX_TREE)"

install:
	@$(NATIVE) install --root "$(DESTDIR)/" --apply data menu all

uninstall:
	@$(NATIVE) install --root "$(DESTDIR)/" --apply --undo

check status test clean:
	@$(NATIVE) $@

.PHONY: all tree install uninstall check status test clean

# additions of your own, not part of the repository
-include local.mk
