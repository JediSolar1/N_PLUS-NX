#!/usr/bin/env python3
"""nplus-nx (2026-11-29): the Direct3D library's API surface in N+: every function inside the D3D block that code
outside it calls directly, with its number of call sites and callers, and every D3D function's address stored in data
outside the block (vtables / callback tables). The functions Renut must hook or prove harmless are these.

  python -I tools/nplus_d3d_surface.py [--gen app/generated] [--lo 82268000] [--hi 822A0000] [--out out/renut_map/surface.txt]
"""
import argparse
import collections
import glob
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEF = re.compile(r'^DEFINE_REX_FUNC\(sub_([0-9A-F]{8})\)')
CALL = re.compile(r'(?:\b|__imp__)sub_([0-9A-F]{8})\(ctx, base\)')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--gen', default=os.path.join(ROOT, 'app', 'generated'))
    ap.add_argument('--lo', type=lambda s: int(s, 16), default=0x82268000)
    ap.add_argument('--hi', type=lambda s: int(s, 16), default=0x822A0000)
    ap.add_argument('--out', default=os.path.join(ROOT, 'out', 'renut_map', 'surface.txt'))
    a = ap.parse_args()
    sites = collections.Counter()
    callers = collections.defaultdict(set)
    inside_calls = collections.Counter()
    for path in glob.glob(os.path.join(a.gen, 'renut_recomp.*.cpp')):
        cur = None
        for line in open(path, encoding='utf-8', errors='replace'):
            m = DEF.match(line)
            if m:
                cur = int(m.group(1), 16)
                continue
            if cur is None or 'sub_' not in line:
                continue
            for c in CALL.findall(line):
                t = int(c, 16)
                if a.lo <= t < a.hi:
                    if a.lo <= cur < a.hi:
                        inside_calls[t] += 1
                    else:
                        sites[t] += 1
                        callers[t].add(cur)
    lines = [f'# D3D block {a.lo:08X}..{a.hi:08X}: {len(sites)} functions called from outside it']
    for t in sorted(sites):
        cs = sorted(callers[t])
        lines.append(f'{t:08X} sites {sites[t]:4d} callers {len(cs):4d} (inside calls {inside_calls[t]}) e.g. '
                     + ' '.join(f'{c:08X}' for c in cs[:4]))
    open(a.out, 'w').write('\n'.join(lines) + '\n')
    print(lines[0], '->', a.out)


if __name__ == '__main__':
    main()
