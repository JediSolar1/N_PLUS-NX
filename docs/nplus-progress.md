# N+ port (NPlus-nx): progress log

Times are UTC. The findings are in [nplus-notes.md](nplus-notes.md).

## 2026-11-29

- 04:10 Toolchain checked (devkitA64 r30 gcc 16.1.0, libnx 4.12.0, deko3d 0.5.0, uam 1.1.0, clang 23.1.1, MSVC
  14.44.35207, CMake 3.31.6, Ninja 1.12.1, Python 3.13.15, Git 2.55.0, Node 24.19.0, .NET 10.0.404). Deadline
  23:00 UTC checked: about 19 hours left.
- 04:15 Game verified: the package's fresh extraction equals `N+_extracted` byte for byte; `default.xex` is TU0
  (0.0.1.4 / base 0.0.1.4), title 5841085C, XDK 2.0.6274.
- 04:20 `Source-repo` made from `git archive` of the base's b724b9f6 (24,348 files), commit 457a3d60.
- 04:25 Ryujinx data folder `nplus` made from burnout's system, keys and firmware (no sdcard).
- 04:35 The host SDK (rexglue.exe) built in `out\host` (804 steps, about 9 minutes).
- 04:45 Code generation: one "target not in any function" (an adjustor thunk's tail, 0x82414688, declared in
  `app/config/renut_funcs.toml`); the second run wrote 207 files in 176 s.
- 05:10 Pointer sweep (51) and gap sweep (282) functions; jump tables checked. Commit 2f09ea93.
- 05:30-06:40 The PC build's in-build code generation failed three times with "Failed to write generated\...": my own
  scans of app/generated during the generator's write. Stopped reading the tree while it runs.
- 06:00-07:25 Renut's hooks placed at N+'s functions (signature leads, the state tables, exact sizes in link order,
  Burnout's map by shape, the game's own frame code); LTCG adapters for CreateDevice, BeginTiling, EndTiling and
  CreateVertexBuffer; N+'s device allocation 0x5780 and the guest data Renut reads (GetCurrentThreadId 0x82315790,
  XMemFree 0x82315760, D3DCAPS9 0x8208DDA0, the full viewport 0x82086714, the XDK qword 0x82753990, the VdGlobalDevice
  slot 0x82000854, the format table 0x82086688, the HiZ owner 0x82775FC0, XPhysicalAlloc's no-large-pages word
  0x827539B4). Commit c8d33e65.
- 07:20 The Renut PC build needed the DXC binaries (copied from burnout-nx's tree, not committed), the host
  glslangValidator (RenderDoc's) and SPIR-V through RenderDoc's dxcompiler.dll API (burnout-nx's tools/dxc_spirv_api.py
  and gpu.cmake change, ported).
- 07:34 First PC boot (out/pc_runs/boot1): the device made by the CreateDevice adapter, D3DX compiled the effects, 18
  shaders captured; a second later a worker thread died ("r1 mirror" differences, then a call to 0 in sub_823DA2C0's
  error path). setjmp 0x824839D0 / longjmp 0x824836B0 found by shape and added to the codegen config.
- 08:05 boot2: a call to 0 through the device's state-call table (Renut filled it from Katamari's state tables); fixed.
- 08:06 boot3: the main menu over the attract demo, 120 s, no error; play1 reaches the first level by script.
- 08:15 The Switch shader package: 17 of 17 captured shaders compiled (28 KB).
- 08:20 cc_entry_census "none"; cc_exit_census's 322 reads all `twi 31,r0,22` (value-independent).
- 08:27 census1 (420 s): CG-13 0 in 40 windows, delta layout guard retired clean, 0 differences everywhere; table in
  docs/nplus-near-exact.md.
- 08:41 The first Switch NRO (48.7 MB, everyday). emu1 voided (another session's PC build started); emu2 (300 s):
  menus, the episode select and gameplay at 1080 lines, no error.
- 08:55 Console package 1: D:\Codex\N+\Archive\20261129_0241_everyday_c80271bbd449 (tools/package_nplus.ps1); SD
  staging and SD output folders filled.
- 09:00 The web installer copy D:\Codex\N+\NPlus-nx-installer (its own local git repo, the NRO not committed):
  game.json for N+ ("shaders": false: the shaders are made at run time, the NRO carries them), release 0.1.0.
- 09:00 Round 2 started: 297 machine copies from a 140 s PC gameplay profile (tools/nplus_pc_profile.py,
  tools/pc_hot_bulk.py), 56 indirect promotions from census1's indirect census.
