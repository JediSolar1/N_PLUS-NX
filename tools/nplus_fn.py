#!/usr/bin/env python3
"""nplus-nx (2026-11-29): a guest function for placing hooks by hand: its listing (the image's words, from its start to
the next registered start), its calls (bl), its callers, and the r3-relative offsets it loads / stores (rough).
Function starts come from app/generated's DEFINE_REX_FUNC lines (cached in out/renut_map/starts.txt).

  python -I tools/nplus_fn.py ADDR [ADDR ...] [--dis N] [--callers] [--names out/renut_map/names.txt]
"""
import argparse
import bisect
import glob
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ppc_mini import Image, decode, text  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEF = re.compile(r'^DEFINE_REX_FUNC\(sub_([0-9A-F]{8})\)', re.M)
CACHE = os.path.join(ROOT, 'out', 'renut_map', 'starts.txt')


def starts(rescan=False):
    # The cache is used whenever it exists: reading app/generated while the code generator rewrites it makes the
    # generator's writes fail on Windows ("Failed to write generated\..."). NPLUS_FN_RESCAN=1 reads the tree again.
    gen = os.path.join(ROOT, 'app', 'generated')
    if os.path.exists(CACHE) and not rescan and os.environ.get('NPLUS_FN_RESCAN') != '1':
        return [int(x, 16) for x in open(CACHE).read().split()]
    s = set()
    for p in glob.glob(os.path.join(gen, 'renut_recomp.*.cpp')):
        s.update(int(m, 16) for m in DEF.findall(open(p, encoding='utf-8', errors='replace').read()))
    s = sorted(s)
    open(CACHE, 'w').write('\n'.join(f'{x:08X}' for x in s))
    return s


def load_names(path):
    names = {}
    if path and os.path.exists(path):
        for line in open(path):
            p = line.split()
            if len(p) >= 2 and re.fullmatch(r'[0-9A-Fa-f]{8}', p[1]):
                names[int(p[1], 16)] = p[0]
    return names


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('addrs', nargs='+')
    ap.add_argument('--dis', type=int, default=400)
    ap.add_argument('--callers', action='store_true')
    ap.add_argument('--names', default=os.path.join(ROOT, 'out', 'renut_map', 'names.txt'))
    a = ap.parse_args()
    img = Image(os.path.join(ROOT, 'out', 'renut_image.bin'), 0x82000000)
    st = starts()
    names = load_names(a.names)
    nm = lambda x: f'{x:08X}' + (f'<{names[x]}>' if x in names else '')
    callers = {}
    if a.callers:
        for i, s0 in enumerate(st):
            end = st[i + 1] if i + 1 < len(st) else s0 + 4
            if not (0x820F0000 <= s0 < 0x82720000):
                continue
            for p in range(s0, min(end, s0 + 0x4000), 4):
                w = img.word(p)
                if w >> 26 == 18 and w & 1:  # bl
                    off = w & 0x03FFFFFC
                    if off & 0x02000000:
                        off -= 0x04000000
                    t = (p + off) & 0xFFFFFFFF
                    callers.setdefault(t, []).append((s0, p))
    for arg in a.addrs:
        x = int(arg, 16)
        k = bisect.bisect_right(st, x) - 1
        s0 = st[k]
        end = st[k + 1] if k + 1 < len(st) else s0 + 4
        n = (end - s0) // 4
        print(f'== {nm(s0)} ({n} words){"" if s0 == x else f" contains {x:08X}"}')
        calls = []
        offs = set()
        for i, p in enumerate(range(s0, end, 4)):
            ins = decode(img.word(p), p)
            t = text(ins)
            m = re.match(r'bl 0x([0-9a-fA-F]+)', t)
            if m:
                calls.append(int(m.group(1), 16))
                t = 'bl ' + nm(int(m.group(1), 16))
            mm = re.search(r'^(\w+) \w+,(-?\d+)\(r(\d+)\)', t)
            if mm and mm.group(3) != '1' and int(mm.group(2)) >= 2048:
                offs.add(f'{mm.group(1)}:{int(mm.group(2)):#x}')
            if i < a.dis:
                print(f'  {p:08X}  {t}')
        print('  calls:', ' '.join(nm(c) for c in calls) or '-')
        print('  fields >= 0x800:', ' '.join(sorted(offs, key=lambda o: int(o.split(':')[1], 16))) or '-')
        if a.callers:
            cs = callers.get(s0, [])
            print(f'  callers ({len(cs)}):', ' '.join(f'{nm(c)}@{p:08X}' for c, p in cs[:12]))


if __name__ == '__main__':
    main()
