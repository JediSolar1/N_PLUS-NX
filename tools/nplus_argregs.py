#!/usr/bin/env python3
"""nplus-nx (2026-11-29): the argument registers (r3-r10, f1-f13) a guest function reads before writing them, scanning
its straight-line start up to the first call / return / unconditional branch, then on along the fall-through of
conditional branches up to 200 instructions (a first approximation, as tools/arg_regs_compare.py). For checking a
hook's signature against an LTCG-linked Direct3D function (dropped constant arguments).
  python -I tools/nplus_argregs.py ADDR [ADDR ...]
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ppc_mini import Image, decode, text  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ARG = re.compile(r'\b([rf])(\d+)\b')


def regs_of(t):
    parts = t.split(None, 1)
    if len(parts) < 2:
        return parts[0], [], []
    op, ops = parts
    toks = [o.strip() for o in ops.split(',')]
    regs = []
    for o in toks:
        regs += [(k, int(n)) for k, n in ARG.findall(o)]
    if not regs:
        return op, [], []
    store = op.startswith('st') or op.startswith('cmp') or op.startswith('b') or op in ('mtctr', 'mtlr', 'tw', 'twi')
    if store:
        return op, [], regs
    # first register is the destination; the rest are read (a D-form base is read too)
    return op, [regs[0]], regs[1:]


def main():
    img = Image(os.path.join(ROOT, 'out', 'renut_image.bin'), 0x82000000)
    for arg in sys.argv[1:]:
        a = int(arg, 16)
        written, read = set(), []
        for k in range(200):
            p = a + 4 * k
            t = text(decode(img.word(p), p))
            op, dst, src = regs_of(t)
            if op in ('mflr',):
                written.update(dst)
                continue
            for r in src:
                if r not in written and r not in read and ((r[0] == 'r' and 3 <= r[1] <= 10) or (r[0] == 'f' and 1 <= r[1] <= 13)):
                    read.append(r)
            written.update(dst)
            if op in ('bl',) and k > 2:
                break
            if op in ('blr', 'bctr', 'b'):
                break
        print(f'{a:08X}: reads ' + ' '.join(f'{k}{n}' for k, n in sorted(read)))


if __name__ == '__main__':
    main()
