#!/usr/bin/env python3
"""nplus-nx (2026-11-29): Renut's Direct3D hooks (bound at Beautiful Katamari's addresses, XDK 2.0.5632) moved to N+'s
(XDK 2.0.6274), in app/src/renut_engine/gpu/d3d/hooks.

  - Render / sampler state hooks (GetRenderStateHook<N>, SetRenderStateHook<N>, the sampler forms): N+'s own state
    tables (out/renut_map/state_tables.txt, tools/nplus_state_tables.py: render 0x8274D980, sampler 0x8274DE40), record
    N's getter or setter. A record whose function another record shares (the unused states' common stub) is left
    unhooked: one address cannot carry two indices.
  - Every other hook: tools/renut_hook_map_nplus.txt, `NAME ADDRESS|- evidence`. An address binds the hook there
    (the bound macro form); `-` or no line leaves it unhooked (the UNHOOKED form, which compiles the body and registers
    nothing). RAW hooks are named by the line's own `// NAME` comment or by the map key `raw:<Katamari address>`.

Each rewritten line keeps Katamari's address in a `// Katamari sub_X` note, so the tool works from the note on a second
run (idempotent) and the base's hooks can be read side by side.

  python -I tools/nplus_hook_remap.py [--check]
"""
import argparse
import collections
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HOOKS = os.path.join(ROOT, 'app', 'src', 'renut_engine', 'gpu', 'd3d', 'hooks')
MAP = os.path.join(ROOT, 'tools', 'renut_hook_map_nplus.txt')
TABLES = os.path.join(ROOT, 'out', 'renut_map', 'state_tables.txt')
MAC = re.compile(r'^(\s*)(BANJO_RENUT_(?:UNHOOKED_)?HOOK(?:_RAW)?(?:_SHARED)?)\((sub_[0-9A-Fa-f]{8})(,\s*([\w<>]+))?\)(.*)$')
STATE = re.compile(r'(Get|Set)(Render|Sampler)StateHook<(\d+)>')
NAME = re.compile(r'//\s*((?:D3D|Direct3D|XG)\w+)')
NOTE = re.compile(r'// Katamari sub_([0-9A-F]{8})')


def read_tables():
    t = {'Render': {}, 'Sampler': {}}
    cur = None
    for line in open(TABLES):
        m = re.match(r'table ([0-9A-F]{8}): (\d+) records', line)
        if m:
            cur = 'Render' if int(m.group(2)) > 50 else 'Sampler'
            continue
        m = re.match(r'\s*(\d+) get ([0-9A-F]{8}).*set ([0-9A-F]{8})', line)
        if m and cur:
            t[cur][int(m.group(1))] = {'Get': m.group(2), 'Set': m.group(3)}
    return t


def read_map():
    m = {}
    for line in open(MAP, encoding='utf-8'):
        line = line.split('#', 1)[0].rstrip()
        if not line.strip():
            continue
        p = line.split(None, 2)
        m[p[0]] = (p[1].upper() if p[1] != '-' else None, p[2] if len(p) > 2 else '')
    return m


def form(mac, bound):
    base = mac.replace('UNHOOKED_', '')
    if not bound:
        return base.replace('BANJO_RENUT_HOOK', 'BANJO_RENUT_UNHOOKED_HOOK', 1)
    return base


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--check', action='store_true', help='report only, write nothing')
    a = ap.parse_args()
    tables = read_tables()
    hmap = read_map()
    # shared state functions (one address in two records): unhooked
    shared = collections.Counter()
    for kind in tables:
        for rec in tables[kind].values():
            for gs in ('Get', 'Set'):
                shared[rec[gs]] += 1
    used = {}
    report = []
    for path in sorted(glob.glob(os.path.join(HOOKS, '*.cpp'))):
        raw = open(path, 'rb').read().decode('utf-8')
        eol = '\r\n' if '\r\n' in raw else '\n'
        lines = raw.split(eol)
        changed = False
        for i, line in enumerate(lines):
            m = MAC.match(line)
            if not m:
                continue
            indent, mac, sub, _, handler, rest = m.groups()
            note = NOTE.search(rest)
            kat = note.group(1) if note else sub[4:].upper()
            nm = NAME.search(rest)
            name = nm.group(1) if nm else None
            s = STATE.search(handler or '')
            target, why = None, ''
            if s:
                rec = tables[s.group(2)].get(int(s.group(3)))
                if rec:
                    target = rec[s.group(1)]
                    if shared[target] > 1:
                        why = f'{s.group(2).lower()} state {s.group(3)}: {target} is shared by {shared[target]} records'
                        target = None
                    else:
                        why = f'{s.group(2).lower()} state {s.group(3)} {s.group(1).lower()}ter (N+ table)'
                else:
                    why = f'{s.group(2).lower()} state {s.group(3)}: no record in N+'
            else:
                key = name if name and name in hmap else f'raw:{kat}'
                if key in hmap:
                    target, why = hmap[key]
                else:
                    why = 'not in the N+ map'
            if target and target in used:
                why = f'{target} already bound by {used[target]}'
                target = None
            if target:
                used[target] = name or handler or kat
            new_mac = form(mac, target is not None)
            new_sub = f'sub_{target}' if target else sub
            # drop the old notes after the macro's own comment, keep the D3D name
            tail = re.sub(r'\s*// Katamari sub_[0-9A-F]{8}.*$', '', rest)
            tail = re.sub(r'\s*// katamari-nx:.*$', '', tail)
            new = (f'{indent}{new_mac}({new_sub}{", " + handler if handler else ""}){tail}'
                   f'  // Katamari sub_{kat}; nplus-nx: {why}')
            if new != line:
                lines[i] = new
                changed = True
            report.append(f'{"BOUND  " if target else "unbound"} {name or handler or "?":48s} {new_sub:14s} {why}')
        if changed and not a.check:
            open(path, 'wb').write(eol.join(lines).encode('utf-8'))
    out = os.path.join(ROOT, 'out', 'renut_map', 'remap_report.txt')
    open(out, 'w').write('\n'.join(report) + '\n')
    print(f'{sum(1 for r in report if r.startswith("BOUND"))} bound, '
          f'{sum(1 for r in report if r.startswith("unbound"))} unbound -> {out}')


if __name__ == '__main__':
    main()
