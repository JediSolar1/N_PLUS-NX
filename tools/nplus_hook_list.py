#!/usr/bin/env python3
"""nplus-nx (2026-11-29): every Renut hook macro in app/src/renut_engine/gpu (bound or UNHOOKED), with its address, its
Direct3D name (the comment's leading D3D name, else the handler) and its file:line, for the N+ hook map.
  python -I tools/nplus_hook_list.py [--out out/renut_map/hook_list.txt]
"""
import argparse
import glob
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GPU = os.path.join(ROOT, 'app', 'src', 'renut_engine', 'gpu')
MAC = re.compile(r'^\s*(BANJO_RENUT_(?:UNHOOKED_)?HOOK(?:_RAW)?(?:_SHARED)?|REX_HOOK_RAW)\((sub_[0-9A-Za-z_]+)(?:,\s*([\w<>]+))?\)')
NAME = re.compile(r'//\s*((?:D3D|Direct3D|XG|D3DX)\w+)')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', default=os.path.join(ROOT, 'out', 'renut_map', 'hook_list.txt'))
    a = ap.parse_args()
    rows = []
    for path in sorted(glob.glob(os.path.join(GPU, '**', '*.cpp'), recursive=True)):
        lines = open(path, encoding='utf-8', errors='replace').read().split('\n')
        for i, line in enumerate(lines):
            m = MAC.match(line)
            if not m:
                continue
            n = NAME.search(line)
            if not n and i > 0:
                n = NAME.search(lines[i - 1])
            name = n.group(1) if n else (m.group(3) or '?').replace('_hook', '')
            rel = os.path.relpath(path, ROOT).replace('\\', '/')
            rows.append((m.group(1), m.group(2), name, f'{rel}:{i + 1}'))
    with open(a.out, 'w') as f:
        for r in rows:
            f.write('\t'.join(r) + '\n')
    bound = sum(1 for r in rows if 'UNHOOKED' not in r[0])
    print(f'{len(rows)} hook macros ({bound} bound) -> {a.out}')


if __name__ == '__main__':
    main()
