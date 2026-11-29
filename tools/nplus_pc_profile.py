#!/usr/bin/env python3
"""nplus-nx (2026-11-29): turns the PC sampler's CSV (app/out/pc/logs/perfil_pc.csv, nfsmw_perfil_pc_desde_s /
_duracion_s) into the pc_profile.log form tools/pc_hot_functions.py and tools/pc_hot_bulk.py read: each thread's
self-time samples per function, the sample's first frame (its pc) named from renut.exe's PDB with llvm-symbolizer.

CSV: `#modulo;<id>;<name>;<base>;<size>` and `#hilo;<id>;<tid>;<name>;<samples>;...` headers, then one line per sample:
`<thread id>;<module>;<offset>;<module>;<offset>;...` (the pc first, then the stack).

  python tools/nplus_pc_profile.py [--csv app/out/pc/logs/perfil_pc.csv] [--exe app/out/pc/renut.exe]
         [--out out/pc_runs/<run>/pc_profile.log]
"""
import argparse
import collections
import os
import subprocess

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--csv', default=os.path.join(ROOT, 'app', 'out', 'pc', 'logs', 'perfil_pc.csv'))
    ap.add_argument('--exe', default=os.path.join(ROOT, 'app', 'out', 'pc', 'renut.exe'))
    ap.add_argument('--out', required=True)
    ap.add_argument('--symbolizer', default=r'C:\Program Files\LLVM\bin\llvm-symbolizer.exe')
    a = ap.parse_args()
    modules, threads = {}, {}
    per_thread = collections.defaultdict(collections.Counter)
    total = collections.Counter()
    exe_id = None
    for line in open(a.csv, encoding='utf-8', errors='replace'):
        p = line.rstrip('\n').split(';')
        if p[0] == '#modulo':
            modules[int(p[1])] = p[2]
            if p[2].lower() == 'renut.exe':
                exe_id = int(p[1])
            continue
        if p[0] == '#hilo':
            threads[int(p[1])] = p[3]
            continue
        if p[0].startswith('#') or len(p) < 3:
            continue
        if not p[1].lstrip('-').isdigit() or p[1] == '-':
            continue  # a frame outside every module
        t, mod, off = int(p[0]), int(p[1]), int(p[2], 16)
        total[t] += 1
        key = (mod, off) if mod == exe_id else (mod, None)
        per_thread[t][key] += 1
    offsets = sorted({k[1] for c in per_thread.values() for k in c if k[1] is not None})
    names = {}
    if offsets:
        inp = '\n'.join(f'0x{o:X}' for o in offsets) + '\n'
        r = subprocess.run([a.symbolizer, f'--obj={a.exe}', '--relative-address', '--functions=linkage',
                            '--no-inlines', '--output-style=GNU'], input=inp, capture_output=True, text=True)
        out = [l for l in r.stdout.split('\n')]
        # GNU style: two lines per address (function, file:line)
        for i, o in enumerate(offsets):
            names[o] = out[2 * i].strip() if 2 * i < len(out) else '?'
    lines = ['== pc profile window 0.0 s (tools/nplus_pc_profile.py)']
    for t, c in sorted(per_thread.items(), key=lambda kv: -total[kv[0]]):
        byfn = collections.Counter()
        for (mod, off), n in c.items():
            # "module!function", as tools/pc_hot_functions.py --guest expects ("!sub_")
            label = f'renut.exe!{names.get(off, "?")}' if off is not None else f'{modules.get(mod, mod)}!?'
            byfn[label.replace(' ', '')] += n
        lines.append(f'thread {t} "{threads.get(t, "?")}": busy 100.0% ({total[t]} samples)')
        for fn, n in byfn.most_common(400):
            lines.append(f'   {100.0 * n / total[t]:.2f}%   {fn} x{n}')
    os.makedirs(os.path.dirname(a.out), exist_ok=True)
    open(a.out, 'w').write('\n'.join(lines) + '\n')
    print(f'{sum(total.values())} samples, {len(offsets)} addresses in renut.exe -> {a.out}')


if __name__ == '__main__':
    main()
