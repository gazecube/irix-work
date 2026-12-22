#!/usr/bin/env python3
"""Add the audited edge cases for SGI-only data that the UnixWare type corpus cannot describe.

Every entry is a declaration that a span keeps its original bytes (no word swap) because it holds
chars or packed one-byte flags, not integers; each is checked by sha256 against the original data.
(The _sg*Data blocks are plain int[][] arrays in SGI's XmP.h, so the default word swap is right.)

usage: make_sgi_edge_profile.py LIBXM.a PROFILE.json
"""
import hashlib, json, os, struct, sys
sys.path.insert(0, os.path.expanduser('~/Projects/irix-work/irix-re/recomp/tools'))
import link_stack_n32 as L

arch, prof = sys.argv[1:3]
profile = json.load(open(prof))
have = {(d['member'], d['section'], d['offset']) for d in profile['byte_arrays']}
st = L.StackLink()
st.add_archive(arch)
members = {o.name: o for o in st.objs}

def data(member):
    o = members[member]
    sec = [x for x in o.sec if x['name'] == '.data' and x['type'] != L.SHT_NOBITS]
    return o.data[sec[0]['off']:sec[0]['off'] + sec[0]['size']] if sec else b''

def add(member, off, size, note):
    if (member, '.data', off) in have:
        return 0
    value = bytes(data(member)[off:off + size])
    profile['byte_arrays'].append({'member': member, 'section': '.data', 'offset': off, 'size': size,
                                   'sha256': hashlib.sha256(value).hexdigest(), 'type': 'char[]', 'note': note})
    have.add((member, '.data', off))
    return 1

n = 0
# 1. composite class extension records (version 2): the word holding accepts_objects / allows_change_managed_set
for name, o in members.items():
    img = data(name)
    for i in range(0, len(img) - 20, 4):
        nx, rt, ver, rsz = struct.unpack_from('>IIII', img, i)
        if rt == 0 and ver == 2 and rsz in (0x14, 0x18) and img[i + 16:i + 20] != b'\0\0\0\0':
            n += add(name, i + 16, 4, 'CompositeClassExtensionRec flag bytes (accepts_objects, allows_change_managed_set): '
                                      'chars, not an integer')
# 2. SGI message / locate strings kept in writable data
for member, off, size in [('Messages.o', 0, 26), ('Messages.o', 32, 51), ('Messages.o', 88, 35), ('Messages.o', 128, 50),
                          ('Messages.o', 184, 29), ('Messages.o', 216, 33), ('Messages.o', 256, 33), ('ScrollBar.o', 600, 69)]:
    v = data(member)[off:off + size]
    assert v[-1] == 0 and all(0x20 <= b < 0x7f or b in (9, 10, 13) for b in v[:-1]), (member, off)
    n += add(member, off, size, 'SGI message/locate string in writable data (char[])')
# 3. xmGrabShellClassRec (SGI-only class, no corpus type): packed one-byte flags in the Core part
base = 512
n += add('GrabShell.o', base + 0x14, 4, 'xmGrabShellClassRec core_class.class_inited (Boolean) word')
n += add('GrabShell.o', base + 0x38, 4, 'xmGrabShellClassRec core_class compress_motion/exposure/enterleave/visible_interest (4 Booleans)')
json.dump(profile, open(prof, 'w'), indent=1)
print('added', n, '-> total', len(profile['byte_arrays']))
