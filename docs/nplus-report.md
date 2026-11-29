# NPlus-nx: report (2026-11-29)

The state of the N+ port at the brief's stop time. Details: [nplus-notes.md](nplus-notes.md), the log
[nplus-progress.md](nplus-progress.md), the census table [nplus-near-exact.md](nplus-near-exact.md).

## What works

| Where | State | Evidence |
|---|---|---|
| PC (Renut on Vulkan) | boots to the main menu (the attract demo with its physics behind it), the single-player menus, the first levels (running, jumping, gold, timer, death and retry), the multiplayer game-mode menu and the co-op lobby | out/pc_runs boot3, play1, mp3; every self-check 0 differences (3.25 billion calls through the r1 mirror in census1) |
| Ryujinx (the Switch NRO, deko3d, isolated `nplus` profile) | the same menus and gameplay at 1080 lines docked, no error in 300 s runs | out/emu_runs emu2, emu3 |
| The package | `D:\Codex\N+\Archive\<build>`: the NRO, renut.toml, renut_play.toml, renut_ab.toml, configs/renut_profile.toml, the ELF, the link map, a source zip, README (what to test, how to take a console profile) | tools/package_nplus.ps1 |
| SD folders | `D:\Codex\N+\sd_folder\switch\nplus-nx` (NRO, renut.toml) and `D:\Codex\N+\sd\switch\nplus-nx` (the same with game_root) | |
| Web installer | `installer/` in the repository (and the working copy `D:\Codex\N+\NPlus-nx-installer`): the ultimate installer with N+'s game.json and release 0.1.0; the NRO not committed; `.github/workflows/installer-pages.yml` publishes it once the repository is public | |
| Console | the owner's run of package 3, docked: 59.9 fps on average over 20 windows, the slowest window 57.3, no error | renut_002.log (notes, The first console run) |

## What was measured, and how

On the console: the owner's run of package 3 (no A/B: one build, Renut's wall-clock 10-s lines): 59.86 fps mean, the slowest 10-s window 57.32, render thread 1.1 ms and GPU 1.9 ms in the slowest frame. On the PC and in the emulator only correctness: the generated code's self-checks, the PC verify
of every machine copy (40 M calls, 0 differences), the guard on ARM in Ryujinx (7.67 M calls, 0 differences), the census
(no same-session control needed: counts, not speed). No PC or emulator frame rate here is a measurement.

## Switches

| Switch | State | Why |
|---|---|---|
| BLUR_FPCR_ONE_MODE (CG-13) | on (the base's Switch default) | census1: 0 in every one of 40 windows |
| near-exact #1, #2, #17, #5 | cleared by the census, **not built yet** | each needs its own build and checks |
| near-exact #41, #42 | off | #41 counted 50; #42 never exercised |
| pure flush (REX_SSASR_PURE_FLUSH) | off | 1,606 denormal singles through float copies |
| relaxed floats | off | changes the picture: the owner's decision |
| machine copies | 297 in place (everyday NRO) | PC profile; PC verify and ARM guard 0 differences |
| indirect promotions | 56 | census1's indirect census |

## The media

N+ has no movies; its sound is 51 Ogg Vorbis streams inside Data1.zip and its whole data is 10.4 MB (two zips). Nothing
to re-encode: Ogg is already compressed, and LZ4 packing of 10 MB of zips saves nothing that matters. No media
stand-ins were made.

## What is next

1. The console: package 4 with renut.toml, then configs/renut_profile.toml in the later, busier levels
   and multiplayer; the profile feeds the hand-written natives and more machine copies.
2. The cleared near-exact set (#1, #2, #17, #5) as a build, PC verify, Ryujinx, then the console A/B.
3. A census in the later levels (drones, turrets, lasers) and two-player co-op / race.
4. The register diet (non_volatile_as_local, elide_lr_stores, non_argument_as_local) after its audits.
5. PGO + LTO when the owner says so.

## Handed off for the ultimate base

`D:\Codex\N+\out\ultimate-base-handoff`: the pointer sweep's duplicate fix, the DXC SPIR-V API route (burnout-nx's),
run_pc_verify without Katamari's keys, the XDK 2.0.6274 hook table, the PC profile CSV converter, the hook-move tools,
and notes for docs/xdk-notes.md (N+'s device layout, the LTCG forms, the guest data list including the state tables).

## Needs the owner's decision

- The next console run (package 4 with the icon, then configs/renut_profile.toml in the busier levels).
- MSAA: the base's 1 (off) ships; N+'s own count is the owner's choice.
- Relaxed floats (changes the picture).
- Whether the installer page is published at all (its release holds the NRO).
