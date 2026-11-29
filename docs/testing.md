# Testing NPlus-nx

What has been reproduced on the current revision, and how to repeat it. Runs land in `out/pc_runs/<name>` and
`out/emu_runs/<name>` (not committed).

## Input scripts

The SDK's `input_script` presses buttons for player 1 at times counted from the game's first input poll
(`input_script_p2` for player 2):

| Scene | Script |
| --- | --- |
| Main menu to the first level (single player) | `8:A,12:A,15:A,18:A,21:A,24:A` then runs and jumps (`30:LSRIGHT@4,35:A,...`) |
| Multiplayer menus | `8:A,11:LSDOWN@0.3,13:A,16:A,...` (the timing varies by run: check the captures) |

## Reproduced (2026-11-29)

| Run | Build | What | Result |
| --- | --- | --- | --- |
| `boot3` | PC, Renut on Vulkan | 120 s from boot | main menu over the attract demo; 133,120 draws; every self-check 0 differences |
| `play1` | PC | the script above | the first level plays |
| `mp3` | PC | the multiplayer script | the game-mode menu and the co-op lobby |
| `census1` | PC | 420 s census (`tools/cg13_census.ps1`) | [nplus-near-exact.md](nplus-near-exact.md) |
| `verify1` | PC, 297 machine copies | `tools/run_pc_verify.ps1`, 180 s | all copies reached, 39,996,921 calls compared, 0 differences |
| `emu2`, `emu3` | Switch everyday NRO in Ryujinx | 300 s with the script | menus, the episode select, gameplay at 1080 lines; no error |
| `emu_guard1` | Switch guard NRO in Ryujinx | 360 s, `banjo_cpu_verify`, guard 4000 / 64 | 267 copies reached, 7,670,672 calls compared, 0 differences |

Not reproduced yet: a console run, a scripted two-pad round, the level editor's save and load, the later levels.

## Checks before a change is kept

- The PC run: no error line, the generated-code self-checks 0 differences.
- After any change to the machine copies or the code generation: `tools/run_pc_verify.ps1`, then the guard build in
  Ryujinx (0 differences).
- After a code generation: `python tools/built_ptr_scan.py`, the calling-convention censuses
  (`tools/cc_entry_census.py` says "none"; every read `tools/cc_exit_census.py` lists is value-independent).
- A picture fault: a RenderDoc capture of the PC build and of Ryujinx first (the base's porting prompt, appendix B).
