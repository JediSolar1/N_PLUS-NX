# Working on NPlus-nx as an AI agent

Read, in order: [README.md](README.md), [docs/nplus-notes.md](docs/nplus-notes.md) to the end,
[docs/nplus-progress.md](docs/nplus-progress.md) to the end, [BUILDING.md](BUILDING.md), [docs/testing.md](docs/testing.md),
then the base's [docs/porting-a-360-game-prompt.md](docs/porting-a-360-game-prompt.md) for the method.

Rules that each cost a build or a run here:

- Do not read `app/generated` while the code generator runs (its writes fail). The PC build re-runs it when
  `rexglue.exe` relinks.
- One build at a time on the machine; no emulator run while anything compiles (a starved run is void); one Ryujinx at
  a time, its own data folder, and put the SD's toml back after.
- Hook addresses come from `tools/renut_hook_map_nplus.txt` through `tools/nplus_hook_remap.py`; the state hooks from
  N+'s state tables by index. After moving a hook, run `tools/post_codegen.py` in full.
- The guest data Renut reads (state tables, D3DCAPS9, the format table, the full viewport, the VdGlobalDevice slot,
  XMemFree, GetCurrentThreadId, the HiZ owner, the XDK qword, XPhysicalAlloc's flag) are N+'s addresses in
  `app/src/renut_engine/gpu/d3d`: a new one is checked against the code that forms it.
- No game data, NRO, ELF or log in a commit; no push, console run or publication without the owner's word.
- Bash heredocs mangle backslashes: write files with an editor tool or a Python script.
