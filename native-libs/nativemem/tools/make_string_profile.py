#!/usr/bin/env python3
"""Generate audited char[] declarations for Xt translation/accelerator tables in SGI libXm.a.

MIPSpro puts these writable char arrays in .data, where the default word swap reverses them
(the detector for plain strings deliberately skips writable data).  A run qualifies only if it
is >= 12 printable bytes, NUL-terminated, starts after a NUL (or at the section start), and
contains Xt translation syntax (an event like <Key> / <Btn..>, a modifier, or `: Action(`).
Existing declarations in the profile are kept.

usage: make_string_profile.py LIBXM.a PROFILE.json
"""
import hashlib, json, os, re, sys
sys.path.insert(0, os.path.expanduser('~/Projects/irix-work/irix-re/recomp/tools'))
import link_stack_n32 as L

arch, prof = sys.argv[1:3]
profile = json.load(open(prof))
have = {(d['member'], d['section'], d['offset']) for d in profile['byte_arrays']}
st = L.StackLink()
st.add_archive(arch)
mark = re.compile(rb'<(Key|Btn|Enter|Leave|Motion|Focus)|Ctrl|Alt|Shift|~|:\s*[A-Za-z]+\(')
added = 0
for o in st.objs:
    for s in o.sec:
        if s['name'] != '.data' or s['type'] == L.SHT_NOBITS:
            continue
        img = o.data[s['off']:s['off'] + s['size']]
        i, n = 0, len(img)
        while i < n:
            j = i
            while j < n and (0x20 <= img[j] < 0x7f or img[j] in (9, 10, 13)):
                j += 1
            if j - i >= 12 and j < n and img[j] == 0 and (i == 0 or img[i - 1] == 0) and mark.search(img[i:j]):
                if (o.name, '.data', i) not in have:
                    value = bytes(img[i:j + 1])
                    profile['byte_arrays'].append({
                        'member': o.name, 'section': '.data', 'offset': i, 'size': len(value),
                        'sha256': hashlib.sha256(value).hexdigest(), 'type': 'char[]',
                        'note': 'Xt translation/accelerator table in writable data (auto-detected: '
                                '>=12 printable bytes, NUL-terminated, Xt event/modifier/action syntax)'})
                    added += 1
            i = max(j, i) + 1
json.dump(profile, open(prof, 'w'), indent=1)
print('added', added, '-> total', len(profile['byte_arrays']))
