#!/usr/bin/env python3
"""Relocate installed ELF support paths without changing code or ELF offsets.

The existing install copies build ELF files directly. Their fixed-size path
strings can be shortened in place in a replacement file; the original inode
is retained as a hard-linked backup, including for currently running clients.
"""
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import sys
import time

repo = Path(__file__).resolve().parent.parent
build = repo / 'build-irix-re/recomp'
support = Path('/usr/lib/irix-recomp')
if sys.argv[1:] != ['--apply'] or os.geteuid() != 0:
    raise SystemExit('Usage: sudo python3 relocate-session-support.py --apply')

native = support / 'native'
native.mkdir(exist_ok=True)
manifest = Path('/usr/lib/irix-recomp.manifest').read_text().splitlines()
for rel in manifest:
    source = Path(rel)
    if not rel.startswith('/') or '..' in source.parts or not source.exists():
        continue
    dest = native / rel.lstrip('/')
    dest.parent.mkdir(parents=True, exist_ok=True)
    if not dest.exists() and not dest.is_symlink():
        dest.symlink_to(source)

# These names belong to Arch's ELF32 linker namespace. Keep the translated
# ELF64 counterparts private rather than replacing the host's symlinks.
private = []
for name in ('libXt.so', 'libXext.so', 'libXi.so', 'libXmu.so', 'libGLU.so'):
    src = build / 'root/usr/lib32' / name
    dst = native / 'usr/lib32' / name
    if dst.is_symlink():
        dst.unlink()
    shutil.copyfile(src, dst)
    dst.chmod(0o755)
    private.append(dst)

images = support / 'core-image'
images.mkdir(exist_ok=True)
for name in ('main.bin', 'small.bin'):
    shutil.copyfile(build / 'generated-core/generated/image' / name, images / name)

mapping = [
    (str(build / 'generated-core/generated/image'), str(images)),
    (str(build / 'irix-guest-exec'), '/usr/libexec/irix-guest-exec'),
    (str(build / 'root'), str(native)),
    (str(repo / 'IRIX-TREE'), str(support / 'guest')),
    (str(build), str(support)),
]
assert all(len(new) <= len(old) for old, new in mapping)
paths = {Path(p).resolve() for p in manifest if Path(p).is_file()}
paths.update(p.resolve() for p in support.glob('libirix*.so*'))
paths.update(private)
paths.add(Path('/usr/libexec/irix-guest-exec'))
backup = Path('/var/backups/irix-session-relocation') / time.strftime('%Y%m%d-%H%M%S')
report = []
for p in sorted(paths):
    with p.open('rb') as f:
        header = f.read(20)
    if header[:6] != b'\x7fELF\x02\x01' or header[18:20] != b'\x3e\x00':
        continue
    data = p.read_bytes()
    updated = data
    changes = []
    for old, new in mapping:
        old_b = old.encode() + b'\0'
        new_b = new.encode() + b'\0' * (len(old_b) - len(new.encode()))
        count = updated.count(old_b)
        if count:
            updated = updated.replace(old_b, new_b)
            changes.append([old, new, count])
    if updated == data:
        continue
    assert len(updated) == len(data)
    shoff = struct.unpack_from('<Q', data, 40)[0]
    shentsize, shnum = struct.unpack_from('<HH', data, 58)
    for i in range(shnum):
        sh = shoff + i * shentsize
        flags = struct.unpack_from('<Q', data, sh + 8)[0]
        if flags & 4:  # SHF_EXECINSTR: packaging must not change machine code.
            offset, size = struct.unpack_from('<QQ', data, sh + 24)
            assert data[offset:offset+size] == updated[offset:offset+size], p
    b = backup / p.relative_to('/')
    b.parent.mkdir(parents=True, exist_ok=True)
    os.link(p, b)
    temp = p.with_name(p.name + '.relocation-new')
    try:
        temp.write_bytes(updated)
        shutil.copystat(p, temp)
        temp.replace(p)
    finally:
        temp.unlink(missing_ok=True)
    report.append(dict(path=str(p), changes=changes,
                       before=hashlib.sha256(data).hexdigest(),
                       after=hashlib.sha256(updated).hexdigest()))
    print('Relocated', p, flush=True)
backup.mkdir(parents=True, exist_ok=True)
(backup / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
print('Relocated', len(report), 'ELF files; backups and report:', backup)
