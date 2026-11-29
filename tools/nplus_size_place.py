#!/usr/bin/env python3
"""nplus-nx (2026-11-29): places the Renut hooks the signature tables could not, by EXACT instruction count and link
order. Katamari's (2.0.5632) and Poker Smash's (2.0.6534) tables agree on nearly every Direct3D function's size, so
N+ (2.0.6274, between them) most likely has the same; the library's link order is the same at every XDK. For each
unplaced name: the N+ functions between its placed neighbours (in Katamari's order) whose size (words to the next
registered start, trailing zero padding left out) equals the tables' size. One candidate is a placement; several are
listed for a hand check.
  python -I tools/nplus_size_place.py [--anchors out/renut_map/names.txt] [--extra out/renut_map/hand_names.txt]
"""
import argparse
import bisect
import json
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nplus_fn  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def read_names(path):
    out = {}
    if os.path.exists(path):
        for line in open(path):
            p = line.split()
            if len(p) >= 2 and len(p[1]) == 8:
                out[p[0]] = int(p[1], 16)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--anchors', default=os.path.join(ROOT, 'out', 'renut_map', 'names.txt'))
    ap.add_argument('--extra', default=os.path.join(ROOT, 'out', 'renut_map', 'hand_names.txt'))
    ap.add_argument('--lo', type=lambda s: int(s, 16), default=0x8225E000)
    ap.add_argument('--hi', type=lambda s: int(s, 16), default=0x82298000)
    a = ap.parse_args()
    kat = json.load(open(os.path.join(ROOT, 'tools', 'xdk_2.0.5632_renut_sigs.json')))
    ps = json.load(open(os.path.join(ROOT, 'tools', 'xdk_2.0.6534_renut_sigs.json')))
    img = open(os.path.join(ROOT, 'out', 'renut_image.bin'), 'rb').read()
    st = nplus_fn.starts()
    size = {}
    for i, s in enumerate(st):
        if not (a.lo <= s < a.hi) or i + 1 >= len(st):
            continue
        e = st[i + 1]
        while e > s and struct.unpack_from('>I', img, e - 4 - 0x82000000)[0] == 0:
            e -= 4
        size[s] = (e - s) // 4
    placed = read_names(a.anchors)
    placed.update(read_names(a.extra))
    order = sorted((int(v['address'], 16), n) for n, v in kat.items() if v.get('address'))
    kat_addrs = [x for x, _ in order]
    anchors = sorted((int(kat[n]['address'], 16), placed[n]) for n in placed if n in kat and kat[n].get('address'))
    ak = [x for x, _ in anchors]
    for kaddr, name in order:
        if name in placed:
            continue
        n1 = kat[name].get('instructions')
        n2 = ps.get(name, {}).get('instructions')
        k = bisect.bisect_left(ak, kaddr)
        lo = anchors[k - 1][1] if k else a.lo
        hi = anchors[k][1] if k < len(anchors) else a.hi
        if lo > hi:
            lo, hi = a.lo, a.hi
        want = {n1, n2} - {None}
        cands = [s for s in size if lo < s < hi and size[s] in want]
        tag = 'PLACE' if len(cands) == 1 else ('none ' if not cands else 'many ')
        print(f'{tag} {name:46s} n={n1}/{n2} window {lo:08X}..{hi:08X}: ' + ' '.join(f'{c:08X}' for c in sorted(cands)[:8]))


if __name__ == '__main__':
    main()
