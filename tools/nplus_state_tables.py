#!/usr/bin/env python3
"""nplus-nx (2026-11-29): N+'s Direct3D render / sampler state tables ({getter, setter, default} records, 12 bytes)
found from the leads: every run of at least 8 records whose getter and setter words are code addresses, around a
word equal to a known getter (out/renut_map/names.txt). Prints each table's start, record count and records.
  python -I tools/nplus_state_tables.py [--names out/renut_map/names.txt]
"""
import argparse
import os
import struct

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASE = 0x82000000


def is_code(v):
    return 0x820F0000 <= v < 0x82720000 and not v & 3


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--names', default=os.path.join(ROOT, 'out', 'renut_map', 'names.txt'))
    a = ap.parse_args()
    img = open(os.path.join(ROOT, 'out', 'renut_image.bin'), 'rb').read()
    names = {}
    for line in open(a.names):
        p = line.split()
        if len(p) >= 2:
            names[int(p[1], 16)] = p[0]
    getters = {v for v, n in names.items() if '_GetRenderState_' in n or '_GetSamplerState_' in n}
    seen = set()
    for off in range(0, len(img) - 12, 4):
        g = struct.unpack_from('>I', img, off)[0]
        if g not in getters:
            continue
        # walk back to the table start
        s = off
        while s >= 12:
            g0, s0, _ = struct.unpack_from('>III', img, s - 12)
            if is_code(g0) and is_code(s0):
                s -= 12
            else:
                break
        if s in seen:
            continue
        seen.add(s)
        recs = []
        p = s
        while p + 12 <= len(img):
            g0, s0, d0 = struct.unpack_from('>III', img, p)
            if not (is_code(g0) and is_code(s0)):
                break
            recs.append((g0, s0, d0))
            p += 12
        if len(recs) < 8:
            continue
        print(f'table {BASE + s:08X}: {len(recs)} records')
        for i, (g0, s0, d0) in enumerate(recs):
            print(f'  {i:3d} get {g0:08X} {names.get(g0, "")}  set {s0:08X} {names.get(s0, "")}  default {d0:08X}')


if __name__ == '__main__':
    main()
