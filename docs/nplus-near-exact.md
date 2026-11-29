# N+ (NPlus-nx): the not-exact census

The brief's step 1 census run and step 7's switches, from N+'s own play. Each row: what was counted, the counts, the
verdict, and whether the switch is on. Every switch is off in the base and stays off here unless its census is clean on
this game; one that can change the picture is the owner's decision.

## The run

`census1` (2026-11-29, 420 s, the PC build, Renut on Vulkan, minimised):

    tools/cg13_census.ps1 -Seconds 420 -Name census1 -Script <menus, then the first levels: A presses, runs right
    and left with jumps> -Extra "--banjo_renderer=renut --renut_gpu_backend=vulkan --ssasr_renut_host50_census=true
    --ssasr_submit_worker=true --banjo_renut_snapshot_deltas_verify=true --renut_delta_layout_guard_looks=32
    --audio_channel_census=true --banjo_diag_indirect_census=D:/Codex/N+/Source-repo/out/indirect_gameplay.txt"

40 windows of 10 s with the census on (the census build runs at a fraction of the plain speed). The scripted presses
reach the main menu, the single-player menus and the first levels, with the attract demo's physics behind the menus.
A longer census in the later, physics- and enemy-heavy levels and in multiplayer is still to do.

## CG-13: one flush mode (BLUR_FPCR_ONE_MODE)

| Count | N+ |
|---|---|
| flush-mode switches a second in the game code (each an `msr fpcr` the Switch build leaves out) | about 73,800 |
| FPU-mode regions a second | about 36,900 |
| regions that met a scalar denormal, any-mode cold paths | **0 in every one of 40 windows** |

Verdict: keep `BLUR_FPCR_ONE_MODE` ON for the Switch build (the base's default).

## The near-exact counters (step 7 a, BLUR_NEAR_EXACT)

| # | What | Count | Verdict |
|---|---|---|---|
| 1 | signalling NaNs at float copy stores | 0 | clean |
| 2 | NaNs into float-to-integer conversions | 0 | clean |
| 17 | divisions by zero, INT_MIN / -1 | 0 / 0 / 0 | clean |
| 5 | integer compares copying XER[SO] = 1 | 0 | clean |
| 41 | float compares with a NaN | **50** | keeps it off |
| 42 | vector max/min with a differing lane | 0 of 0 (no vector max/min ran) | not exercised: off |

The cleared set is #1, #2, #17 and #5 (`BLUR_NEAR_EXACT=ON` with `BLUR_NX_ONLY` / `BLUR_NX_SKIP` building exactly
those). Not built yet: each needs its own build, a PC verify and an emulator run before the console A/B.

## The float copies and relaxed floats

| Count | N+ | Verdict |
|---|---|---|
| denormal singles through float copies (REX_SSASR_PURE_FLUSH, step 7 h) | **1,606** | off (a small integer moved through a float copy is a denormal single: ssasr-nx's finding) |
| single operations with an input that is not a single | 29,376 of 383,287,441 | the relaxed-floats switch (step 7 g) changes the picture: the owner's decision; its guard build is not run yet |

## The delta chain and the calls

| Line | N+ |
|---|---|
| delta layout guard | "32 clean looks (4096 marked groups, 51 changed, every change marked): retired": the float constants sit where d3d.h's Device puts them (Katamari's +0x480 layout) |
| snapshot deltas verify | 0 differ |
| r1 mirror | 3,254,057,876 calls checked, 0 differences |
| stack forwards against the real load | 448,206, 0 differences |
| indirect calls | about 90,700 a second, 516 sites, 404 of them always to one target (`out/indirect_gameplay.txt`, for `tools/indirect_promotions.py`) |

## The audio

"[audio] channels with sound": FL and FR in every frame, C, LFE and the rears 0 (speaker config 0x00010001). N+ mixes
stereo already: the stereo-mix check of step 5 has nothing to gain.

## The four keys decided from the log (step 5)

| Key | The line in gameplay windows | Setting |
|---|---|---|
| `ultimate_renut_replay_inherit_same` | no replays (no "replays with the inherited words" line: N+ records no command buffers) | false |
| `sasrt_gpu_skip_inert_draws` | "sasrt_gpu_skip_inert_draws 0" | false |
| `banjo_renut_tags_check` | no "recording from marks" line (nothing recorded) | the base's 32 (nothing to decide) |
| `banjo_renut_stream_redeem` | no line | false |

## Switches on

None of step 7's switches is on yet: `BLUR_FPCR_ONE_MODE` stays on (the base's Switch default, its census clean).

## The cleared set as a candidate (2026-11-29)

`BLUR_NEAR_EXACT=ON` with `BLUR_NX_ONLY=REX_NX_SNAN_PASS;REX_NX_FCTI_NO_NAN;REX_NX_DIV_NO_CHECK;REX_NX_XER_SO_ZERO`
(#1, #2, #17, #5: the four census1 found at 0).

- PC verify (`verify_nx1`, 180 s, the same script as `verify1`): all 297 copies reached, 50,569,487 calls compared, 0
  differences; the r1 mirror 378 M calls, 0 differences. The start-up forms self-check reports 4 of 44,534 results
  "not as expected": `fctid / fctiw / fctidz / fctiwz` of a NaN, exactly what #2 changes on purpose (the census counted
  0 NaN conversions in N+'s play).
- The Switch build of it: `app/out/switch-nx` (CMAKE_EXTRA above). Not the default: an A/B candidate for the console,
  the same picture expected (the census counted none of the inputs these forms change).
