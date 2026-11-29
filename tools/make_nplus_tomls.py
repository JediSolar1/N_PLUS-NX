#!/usr/bin/env python3
"""nplus-nx (2026-11-29): the console package's tomls. The NRO carries its fixed settings (app/nplus_switch_defaults.toml,
compiled in) and reads renut.toml next to it; a key there overrides a built-in one. So each file here is the player's
options (app/nplus_switch.toml) plus the keys that make it what it is:

  renut.toml       the shipped settings, with the log, the 10-s reports and the renderer's diagnostics on (for test runs:
                   send back logs/);
  renut_play.toml  the same with the diagnostics, profilers and the log off: for playing;
  renut_ab.toml    renut.toml with an in-run A/B list, 30 s halves, target 1 (a Vulkan-only key: does nothing on the
                   Switch) as the do-nothing control;
  configs/renut_profile.toml  renut.toml with the console's sampling CPU profiler on (logs/banjo_profiler.log), for
                   the hot-function work (docs/optimising-functions.md).

  python tools/make_nplus_tomls.py [--out dist/switch/nplus-nx]
"""
import argparse
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HEADER = """# nplus-nx (N+ on the Switch, Renut's renderer on deko3d): {what}
# Made by tools/make_nplus_tomls.py. Copy it next to nplus-nx.nro as renut.toml (the only toml the NRO reads; its other
# settings are built in). Credits: reNut's renderer (masterspike52, reuse permitted), the renut_nx_ultimate_base and the
# ports whose fixes it carries, renut-nx, sa2-nx, NetherSX2_nx, battd_nx, bejeweled3-nx and the zuma ports.
"""
LOGS = {
    'log_level': '"info"',
    'log_file_writer': 'true',
    'banjo_shader_misses': '"sdmc:/switch/nplus-nx/shader_misses"',
    'banjo_stall_watch_seconds': '20',
}
PLAY = {
    'log_level': '"off"',
    'log_file_writer': 'false',
    'banjo_stall_watch_seconds': '0',
    'banjo_cpu_profiler': 'false',
    'switch_profile_stacks': 'false',
    'banjo_renut_diag_resolve_trace': 'false',
    'banjo_renut_diag_gpu_shaders': 'false',
    'switch_perf_count_calls': 'false',
}
# The targets that act on N+'s draws (direct calls, BeginVertices / DrawVerticesUP from the CPU, no recorded command
# buffers): the fast draw (25), pipelines by content (28), whole-buffer copies (22), the setters' touch compare (26),
# merged draws (33); 1 is the do-nothing control on the Switch.
AB = {'banjo_renut_ab_targets': '"25,28,22,26,33,1"', 'banjo_renut_ab_s': '30'}
PROFILE = {'banjo_cpu_profiler': 'true', 'switch_profile_stacks': 'true'}


def render(player, keys):
    head, sep, tables = player.partition('\n[')
    lines = [f'{k} = {v}' for k, v in keys.items()]
    return head.rstrip('\n') + '\n\n' + '\n'.join(lines) + '\n' + (('\n[' + tables) if sep else '')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', default=os.path.join(ROOT, 'dist', 'switch', 'nplus-nx'))
    a = ap.parse_args()
    player = open(os.path.join(ROOT, 'app', 'nplus_switch.toml'), encoding='utf-8').read()
    player = '\n'.join(l for l in player.split('\n') if not l.startswith('# N+ (NPlus-nx) for the Switch')
                       and not l.startswith('# (app/nplus_switch_defaults.toml)'))
    outs = {
        'renut.toml': (LOGS, 'the shipped settings with the log and the 10-s reports on (send back logs/)'),
        'renut_play.toml': (PLAY, 'the shipped settings with the diagnostics, profilers and the log off: for playing'),
        'renut_ab.toml': ({**LOGS, **AB}, 'renut.toml with an in-run A/B list, 30 s halves, target 1 as the '
                                          'do-nothing control'),
        os.path.join('configs', 'renut_profile.toml'): ({**LOGS, **PROFILE}, 'renut.toml with the console\'s '
                                                        'sampling CPU profiler on (logs/banjo_profiler.log)'),
    }
    os.makedirs(os.path.join(a.out, 'configs'), exist_ok=True)
    for name, (keys, what) in outs.items():
        with open(os.path.join(a.out, name), 'w', encoding='utf-8', newline='\n') as f:
            f.write(HEADER.format(what=what) + render(player, keys))
        print(name)


if __name__ == '__main__':
    main()
