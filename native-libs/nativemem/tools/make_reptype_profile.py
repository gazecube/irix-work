#!/usr/bin/env python3
"""Audited declarations for Motif's representation-type tables (RepType.o).

XmRepTypeEntryRec is {String name; String *value_names; unsigned char *values;
unsigned char num_values; Boolean reverse_installed; XmRepTypeId id(short)}: 16 bytes whose last
word packs two bytes and a short, and whose `values` arrays are plain one-byte arrays.  These tables
are local statics with no symbols, so the typed swap cannot cover them and the default word swap
would reverse them.  Entries are found from the object's relocations (name and value_names pointers
16 bytes apart); each entry's packed word and each `values` array (num_values bytes, widened to whole
words, which is safe because the next object is word aligned) are declared char[] spans.

usage: make_reptype_profile.py LIBXM.a PROFILE.json
"""
import hashlib, json, os, struct, sys
sys.path.insert(0, os.path.expanduser('~/Projects/irix-work/irix-re/recomp/tools'))
import link_stack_n32 as L

arch, prof = sys.argv[1:3]
profile = json.load(open(prof))
st = L.StackLink()
st.add_archive(arch)
o = [x for x in st.objs if x.name == 'RepType.o'][0]
sec = {x['name']: x for x in o.sec}

def image(name):
    s = sec[name]
    return o.data[s['off']:s['off'] + s['size']]

def relocs(name):
    s = sec[name]
    out = {}
    for rs in o.sec:
        if rs['type'] in (L.SHT_REL, L.SHT_RELA) and rs['info'] == s['no']:
            for q in range(rs['off'], rs['off'] + rs['size'], rs['entsz'] or 8):
                off, info = struct.unpack_from('>II', o.data, q)
                out[off] = (info >> 8, info & 255)
    return out

data, drel = image('.data'), relocs('.data')
spans = {}                                   # section -> list of (lo, hi, why)
def want(section, lo, hi, why):
    spans.setdefault(section, []).append((lo, hi, why))

def plausible(i):
    if i + 16 > len(data):
        return False
    w3 = struct.unpack_from('>I', data, i + 12)[0]
    nv, rev = w3 >> 24, (w3 >> 16) & 255
    return (i in drel and (i + 4) in drel and (i + 12) not in drel and 1 <= nv <= 64 and rev in (0, 1))

# a table = a run of >= 5 consecutive plausible 16-byte records (a stray pointer list never is)
entries, ids, starts = 0, [], []
i = 0
while i + 16 <= len(data):
    j = i
    while plausible(j):
        j += 16
    if (j - i) // 16 >= 5:
        starts += list(range(i, j, 16))
        i = j
    else:
        i += 4
for i in starts:
    w3 = struct.unpack_from('>I', data, i + 12)[0]
    nv = w3 >> 24
    entries += 1
    ids.append(w3 & 0xffff)
    want('.data', i + 12, i + 16, 'entry packed word')
    if i + 8 in drel:                        # values array
        symidx, typ = drel[i + 8]
        tgt = o.sec[o.syms[symidx]['shndx']]['name']
        if tgt not in ('.data', '.sdata'):
            raise SystemExit('values pointer into %s at .data+%#x: not a writable array, look at it' % (tgt, i))
        addend = struct.unpack_from('>I', data, i + 8)[0]
        want(tgt, addend, addend + nv, 'values[%d]' % nv)

merged = {}
for name, lst in spans.items():
    img, rel = image(name), relocs(name)
    ranges = sorted((lo & ~3, (hi + 3) & ~3) for lo, hi, _ in lst)
    out = []
    for lo, hi in ranges:
        if out and lo <= out[-1][1]:
            out[-1][1] = max(out[-1][1], hi)
        else:
            out.append([lo, hi])
    for lo, hi in out:
        assert hi <= len(img), (name, lo, hi)
        assert not any(lo <= r < hi for r in rel), 'span covers a relocated pointer: %s %x-%x' % (name, lo, hi)
    merged[name] = out

have = {(d['member'], d['section'], d['offset']) for d in profile['byte_arrays']}
added = 0
for name, ranges in merged.items():
    img = image(name)
    for lo, hi in ranges:
        if ('RepType.o', name, lo) in have:
            continue
        value = bytes(img[lo:hi])
        profile['byte_arrays'].append({
            'member': 'RepType.o', 'section': name, 'offset': lo, 'size': hi - lo,
            'sha256': hashlib.sha256(value).hexdigest(), 'type': 'char[]',
            'note': 'XmRepTypeEntryRec packed word / values[] byte array (local static, found by relocation stride)'})
        added += 1
# the id is a real 16-bit field (read with lhu in native little-endian code): after the byte span restored
# the packed word as original bytes, byte-swap just that halfword (the spans apply in profile order)
have16 = {(d['member'], d['section'], d['offset'], d['type']) for d in profile['byte_arrays']}
for i in starts:
    if ('RepType.o', '.data', i + 14, 'short[]') in have16:
        continue
    value = bytes(data[i + 14:i + 16])
    profile['byte_arrays'].append({
        'member': 'RepType.o', 'section': '.data', 'offset': i + 14, 'size': 2,
        'sha256': hashlib.sha256(value).hexdigest(), 'type': 'short[]',
        'note': 'XmRepTypeEntryRec.rep_type_id (short) inside the packed word'})
    added += 1
json.dump(profile, open(prof, 'w'), indent=1)
print('table starts:', ' '.join('%x' % x for x in starts[:3]), '...')
print('entry ids:', ' '.join('%04x' % x for x in ids))
print('entries found:', entries, ' spans added:', added, ' total:', len(profile['byte_arrays']))
for name, ranges in merged.items():
    print(' ', name, ['%x-%x' % (a, b) for a, b in ranges][:14])
