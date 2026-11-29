#!/usr/bin/env python3
"""nplus-nx (2026-11-29): candidates for the Renut hooks tools/xdk_sigmatch.py could not place in N+ (XDK 2.0.6274),
by link order. The Direct3D library is linked in the same order at every XDK, so a hook whose Poker Smash address
(tools/xdk_2.0.6534_renut_sigs.json) lies between two placed neighbours lies, in N+, between their N+ addresses.
Placed = a single-address lead of `xdk_sigmatch.py find` with the 6534 table (out/renut_map/sig6534.txt) that the
5632 table does not contradict, and that keeps the order (a longest increasing run). For each unplaced hook it lists
the N+ functions in its window with their instruction counts, the closest in size first.

  python -I tools/nplus_hook_windows.py [--leads out/renut_map/sig6534.txt] [--other out/renut_map/sig5632.txt]
         [--gen app/generated] [--out out/renut_map/windows.txt]
"""
import argparse
import bisect
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import xdk_sigmatch  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LINE = re.compile(r'^(\S+)\s+(.*)$')


def read_leads(path):
    out = {}
    for line in open(path, encoding='utf-8', errors='replace'):
        m = LINE.match(line.rstrip())
        if not m or m.group(1)[0].isdigit():
            continue
        rest = m.group(2)
        if rest.startswith('not found'):
            out[m.group(1)] = []
            continue
        addrs = re.findall(r'\b([0-9A-F]{8})\b', rest.split('(')[0])
        out[m.group(1)] = [int(a, 16) for a in addrs]
    return out


def lis(pairs):
    """Longest run of (ps, nplus) pairs increasing in both, pairs sorted by ps."""
    tails, idx, prev = [], [], [-1] * len(pairs)
    for i, (_, b) in enumerate(pairs):
        k = bisect.bisect_left(tails, b)
        if k == len(tails):
            tails.append(b)
            idx.append(i)
        else:
            tails[k] = b
            idx[k] = i
        prev[i] = idx[k - 1] if k else -1
    out, i = [], idx[-1] if idx else -1
    while i >= 0:
        out.append(pairs[i])
        i = prev[i]
    return out[::-1]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--table', default=os.path.join(ROOT, 'tools', 'xdk_2.0.6534_renut_sigs.json'))
    ap.add_argument('--leads', default=os.path.join(ROOT, 'out', 'renut_map', 'sig6534.txt'))
    ap.add_argument('--other', default=os.path.join(ROOT, 'out', 'renut_map', 'sig5632.txt'))
    ap.add_argument('--gen', default=os.path.join(ROOT, 'app', 'generated'))
    ap.add_argument('--out', default=os.path.join(ROOT, 'out', 'renut_map', 'windows.txt'))
    ap.add_argument('--top', type=int, default=8)
    # N+'s Direct3D block (the VdSwap / VdInitializeRingBuffer callers sub_82285E68 / sub_822786B8 and the leads)
    ap.add_argument('--lo', type=lambda s: int(s, 16), default=0x82268000)
    ap.add_argument('--hi', type=lambda s: int(s, 16), default=0x822A0000)
    a = ap.parse_args()
    table = json.load(open(a.table))
    leads = read_leads(a.leads)
    other = read_leads(a.other) if os.path.exists(a.other) else {}
    sizes = xdk_sigmatch.sizes(a.gen)
    starts = sorted(sizes)
    placed = []
    for name, e in table.items():
        l = leads.get(name, [])
        o = other.get(name)
        if len(l) == 1 and (not o or len(o) != 1 or o[0] == l[0]):
            placed.append((int(e['address'], 16), l[0], name))
    placed.sort()
    run = lis([(p, n) for p, n, _ in placed])
    keep = set(run)
    placed = [x for x in placed if (x[0], x[1]) in keep]
    ps_sorted = [p for p, _, _ in placed]
    lines = [f'# {len(placed)} placed in order (of {len(table)}); windows for the rest']
    for name, e in sorted(table.items(), key=lambda kv: int(kv[1]['address'], 16)):
        ps = int(e['address'], 16)
        if any(n == name for _, _, n in placed):
            continue
        k = bisect.bisect_left(ps_sorted, ps)
        lo = max(placed[k - 1][1] if k else 0, a.lo)
        hi = min(placed[k][1] if k < len(placed) else 0xFFFFFFFF, a.hi)
        lo_n = placed[k - 1][2] if k else '-'
        hi_n = placed[k][2] if k < len(placed) else '-'
        want = e['instructions']
        cands = [s for s in starts if lo < s < hi]
        cands.sort(key=lambda s: abs(sizes[s] - want))
        shown = ', '.join(f'{s:08X}({sizes[s]})' for s in cands[:a.top])
        lines.append(f'{name} ps={ps:08X} n={want} window {lo:08X}..{hi:08X} [{lo_n} .. {hi_n}] '
                     f'{len(cands)} fns: {shown}')
    lines.append('# placed')
    lines += [f'{n} {b:08X} (ps {p:08X})' for p, b, n in placed]
    open(a.out, 'w').write('\n'.join(lines) + '\n')
    print(f'{len(placed)} placed, {len(table) - len(placed)} windows -> {a.out}')


if __name__ == '__main__':
    main()
