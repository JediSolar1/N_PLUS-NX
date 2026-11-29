#!/usr/bin/env python3
"""nplus-nx (2026-11-29): the functions whose code builds a given 16-bit immediate with ori / addi / li (e.g. a PM4
type-3 packet's opcode half: 0x2200 DRAW_INDX, 0x3600 DRAW_INDX_2), in an address range.
  python -I tools/nplus_find_imm.py 0x2200 0x3600 [--lo 8225F000] [--hi 822A0000]
"""
import argparse
import bisect
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nplus_fn  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('imms', nargs='+')
    ap.add_argument('--lo', type=lambda s: int(s, 16), default=0x8225F000)
    ap.add_argument('--hi', type=lambda s: int(s, 16), default=0x822A0000)
    a = ap.parse_args()
    want = {int(x, 0) & 0xFFFF for x in a.imms}
    img = open(os.path.join(ROOT, 'out', 'renut_image.bin'), 'rb').read()
    st = nplus_fn.starts()
    hits = {}
    for p in range(a.lo, a.hi, 4):
        w = struct.unpack_from('>I', img, p - 0x82000000)[0]
        op = w >> 26
        if op in (24, 14) and (w & 0xFFFF) in want:  # ori, addi/li
            f = st[bisect.bisect_right(st, p) - 1]
            hits.setdefault(f, []).append((p, w & 0xFFFF, 'ori' if op == 24 else 'addi'))
    for f in sorted(hits):
        print(f'{f:08X}: ' + ', '.join(f'{p:08X} {k} 0x{v:04X}' for p, v, k in hits[f]))


if __name__ == '__main__':
    main()
