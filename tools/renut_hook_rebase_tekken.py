#!/usr/bin/env python3
"""tekken6-nx (2026-12-11, the rebase on the ultimate base): moves the base's Renut hooks from Katamari's addresses to
Tekken 6's, taking each from tekken6-nx's own hook files (matched by the hook function and the Direct3D name in
its comment), plus the forms in EXPLICIT. Run once on the base's tree:

  python tools/renut_hook_rebase_tekken.py <tekken6-nx checkout> <this tree>
"""
# Moves the base's Renut hooks (Katamari addresses) to Tekken 6's, from tekken6-nx's own hook files (matched by the
# hook function and the Direct3D name in the comment), plus the explicit forms below.
import re,glob,os,sys,collections
PORT, BASE = sys.argv[1], sys.argv[2]
H = re.compile(r'^(\s*)BANJO_RENUT_(UNHOOKED_)?(HOOK(?:_RAW)?(?:_SHARED)?)\(sub_([0-9A-F]{8})((?:,\s*[^)]*?)?)\)(.*)$')
def key(fname, rest_fn, tail):
    fn = rest_fn.lstrip(',').strip()
    m = re.match(r'\s*(?:\{)?\s*;?\s*//\s*(\S+)', tail)
    return (fname, fn, m.group(1) if m else '')
def parse(root):
    out = {}
    for f in sorted(glob.glob(os.path.join(root, 'app/src/renut_engine/gpu/d3d/hooks/*.cpp'))):
        for l in open(f, encoding='utf-8', errors='replace'):
            m = H.match(l.rstrip('\n'))
            if m:
                ind, un, kind, addr, fn, tail = m.groups()
                out.setdefault(key(os.path.basename(f), fn, tail), (bool(un), kind, addr))
    return out
port = parse(PORT)
# (file, katamari address) -> (unhooked, tekken address, new function or None)
EXPLICIT = {
    ('device.cpp', '824DE218'): (False, '824D29D0', None),  # SetGammaRamp, (device, flags, ramp): Tekken's moves r5 to r4
    ('device.cpp', '824DE2F8'): (False, '824D2AA0', None),  # SetPWLGamma, the same form
    ('draw.cpp', '824EFBC8'): (False, '824DD2C8', None),    # BeginTiling (raw)
    ('draw.cpp', '824F0150'): (False, '824DD928', None),    # EndTiling (raw)
    ('resource.cpp', '824DB210'): (False, '824D67C8', 'LockResource_unused_hook'),
    ('resource.cpp', '824D1918'): (False, '824DF2E8', 'D3D_LockSurface_unused_hook'),
    ('resource.cpp', '824D19E0'): (False, '824DF3C0', 'D3D_Lock2DSurface_unused_hook'),
    ('shader.cpp', '8263FBD0'): (False, '824DCE60', 'D3DVertexShader_Bind_flags_hook'),
}
stats = collections.Counter(); unmapped = []; targets = collections.defaultdict(list)
for f in sorted(glob.glob(os.path.join(BASE, 'app/src/renut_engine/gpu/d3d/hooks/*.cpp'))):
    fname = os.path.basename(f)
    src = open(f, encoding='utf-8', newline='').read()
    nl = '\r\n' if '\r\n' in src else '\n'
    lines = src.split(nl); out = []
    for l in lines:
        m = H.match(l)
        if not m:
            out.append(l); continue
        ind, un, kind, addr, fn, tail = m.groups()
        k = key(fname, fn, tail)
        if (fname, addr) in EXPLICIT:
            pu, pa, newfn = EXPLICIT[(fname, addr)]
            if newfn: fn = ', ' + newfn
            stats['explicit'] += 1
        elif k in port:
            pu, pk, pa = port[k]
            stats['matched'] += 1
        else:
            unmapped.append((fname, addr, k)); out.append(l); continue
        if not pu: targets[pa].append((fname, k))
        note = f' (tekken6-nx: Tekken sub_{pa}, from katamari sub_{addr})' if (pa != addr or bool(un) != pu) else ''
        if pu and not un: note = f' (tekken6-nx: not hooked in Tekken 6, from katamari sub_{addr})'
        if note and '//' not in tail: note = '  //' + note  # a raw hook's line has no comment of its own
        out.append(f"{ind}BANJO_RENUT_{'UNHOOKED_' if pu else ''}{kind}(sub_{pa}{fn}){tail}{note}")
        stats['unhooked' if pu else 'hooked'] += 1
    open(f, 'w', encoding='utf-8', newline='').write(nl.join(out))
dups = {a: v for a, v in targets.items() if len(v) > 1}
print(dict(stats)); print('unmapped', len(unmapped))
for u in unmapped: print('  UNMAPPED', u)
for a, v in dups.items(): print('  DUP', a, v)
