# N+ port (NPlus-nx): notes

The findings, decisions and game-specific fixes of the N+ port, from the ultimate base (renut_nx_ultimate_base
b724b9f6, ports up to 393). The chronological log is [nplus-progress.md](nplus-progress.md); the not-exact census table
is [nplus-near-exact.md](nplus-near-exact.md).

## Decisions (2026-11-29, made without asking, as the brief said)

| What | Decision | Why |
|---|---|---|
| Port folder | `D:\Codex\N+\Source-repo`, a new git repository made from `git archive` of the base's HEAD (files, not history); local commits only, the owner's GitHub noreply address | the brief; the base folder `ubase-latest` has only its `.git` (its work tree is deleted), so its files were read through git, never written |
| `app/assets` | a junction to `D:\Codex\N+\N+_extracted` | the manifest reads `assets/default.xex`; the game data stays outside the repository |
| Internal project name | `renut` (as the base) | the base's CMake, post-codegen passes and renderer glue name `renut_*` files and targets; the NRO and the SD folder are `nplus-nx` |
| Toolchain scripts | `tools/pc_env.bat`, `cfg_host.bat`, `build_host.bat` rewritten for this PC (VS 2022 Build Tools, LLVM 23.1.1 in Program Files, Python 3.13), after burnout-nx's working `pc_env.bat`, without its game's liveness switches | the base's name another PC's paths (VS 18, MSYS2 clang, Python 3.14, `D:/Banjo kazooie port`) |
| Ryujinx data folder | `%APPDATA%\Ryujinx\nplus`: `system\` (keys, profiles), `bis\system` (firmware 20.5.0, system saves), `Config.json` and `gamecontrollerdb.txt` copied from the burnout profile; an empty `sdcard\` and `bis\user` | the brief: its system folders, keys and firmware, not its sdcard |
| Codegen keys | the base's keys that need no per-game audit only; the register diet (non_volatile_as_local, elide_lr_stores, non_argument_as_local) waits for N+'s audits | Katamari's keep lists, split pieces and setjmp addresses were that game's |
| Katamari's lists | emptied: hand.txt, localized.txt, localized_bulk.txt, indirect_promotions.txt, renut_funcs.toml, overrides.toml; pgo/ taken out | the brief's step 1 |

## The game (2026-11-29)

- Package: STFS, title `5841085C`, content type `000D0000` (Xbox Live Arcade), display name "N+", 3,290 blocks.
  `tools/stfs_extract.py` of the package into `D:\Codex\N+\verify_extract` gives the same 27 files, byte for byte (SHA-256),
  as the supplied extraction `D:\Codex\N+\N+_extracted`.
- `default.xex` (2,891,776 bytes, SHA-256 `EBEB5652D9DE8264DF228AAC16136D5F0AEC5CB91310DE0C406982AF29A43F5E`):
  original PE name `Game.exe`, title `5841085C`, media id `6F676B1B`, version **0.0.1.4, base version 0.0.1.4: TU0** (no
  title update applied), disc 0/0; base `0x82000000`, entry `0x82314D58`, image `0x7C0000`; encrypted, compressed.
- XDK: every static library **2.0.6274** (D3D9LTCG, D3DX9, XAPILIB, XGRAPHC, XAUD, XBOXKRNL, XONLINE, XRNMS, XHV,
  LIBCPMT). Between Katamari's 2.0.5632 and Poker Smash / TFU's 2.0.6534. **D3D9LTCG**: Direct3D is linked with
  link-time code generation, so hooked functions may drop constant arguments (xdk-notes.md: Sonic 4, Asura).
- Data: `Data0.zip` (2.2 MB) and `Data1.zip` (8.1 MB), plus the dashboard's PNGs and `ArcadeInfo.xml`.
- No title update and no DLC (the brief).

## Code generation (2026-11-29)

- Config: `app/renut_config.toml`, the base's codegen keys that need no per-game audit. The register diet waits for N+'s audits.
- First run: one "target not in any function", `0x82414688`, an adjustor thunk's tail reached only by `b` from
  `0x824154EC` (`app/config/renut_funcs.toml`).
- `tools/built_ptr_scan.py`: 16 code addresses built in code (lis + addi) with no function: all whole functions handed
  out as callbacks (getters returning them, comparators stored in objects, ten vcall thunks), registered in
  `app/overrides.toml` with their evidence.
- `tools/pointer_fixpoint.py`: 51 functions reached only through pointers in data (pass 2: fixpoint). One of its
  "built at" candidates, `0x8252061C`, was the base of a byte-table jump just before its `bctr` (katamari-notes.md's
  trap) and is taken out by hand. The tool also stopped once on a duplicate key when overrides.toml already held a
  candidate the generated tree did not yet know (run codegen after editing overrides.toml, before the sweep).
- `tools/gap_sweep.py`: 282 more (281 in pass 1, 1 in pass 2), mostly one-instruction stubs in 0x820F-0x8214.
- `tools/switch_check.py --code 820F0000:8271277C`: 355 switches, none truncated, none with wrong targets, none missed;
  seven tables with no bound in the code (generated with their table's count), three odd shapes to look at if a run
  stops in them, one table jump in code no function covers (`0x82520618`, the byte table above).
- 42,700 functions; the code range is `0x820F0000-0x8271277C`.
- Trap on this PC: reading `app/generated` while the code generator writes it (an analysis script, a search) makes its
  writes fail ("Failed to write generated\renut_recomp.N.cpp"). The PC build runs the code generator and post_codegen
  itself whenever `rexglue.exe` relinks.

## Renut's renderer at N+'s addresses (2026-11-29)

N+ links XDK 2.0.6274's Direct3D with link-time code generation (D3D9LTCG). There is no hook table for this XDK, so
the hooks were placed in this order (the map with each one's evidence is `tools/renut_hook_map_nplus.txt`; the
rewrite of the hook files is `tools/nplus_hook_remap.py`):

1. `tools/xdk_sigmatch.py find` with the 2.0.6534 (Poker Smash) and 2.0.5632 (Katamari) tables: 206 / 231 leads,
   none exact (another XDK); 156 taken where they keep the link order (`tools/nplus_hook_windows.py`).
2. The state tables (`tools/nplus_state_tables.py`): render states at `0x8274D980` (101 records), sampler states at
   `0x8274DE40` (20), as Katamari's counts; every state hook by its record index. Records 0-9 share one stub: unhooked.
3. Exact instruction counts (`tools/nplus_size_place.py`): the two tables agree on nearly every function's size, so
   N+ (between the two XDKs) has the same; one candidate of that size between placed neighbours is a placement.
4. Burnout's hook map through `tools/d3d_match.py` (shape), and reading the code (`tools/nplus_fn.py`,
   `tools/nplus_argregs.py`, `tools/nplus_find_imm.py` for the PM4 draw packet halves).
5. The game's own frame (sub_822E3738): BeginTiling `sub_822918B0`, the scene, EndTiling `sub_82291C58`,
   SynchronizeToPresentationInterval `sub_82285948`, Swap `sub_82285E68` (the only VdSwap caller). The game calls Swap
   itself; Present is linked but not on that path.

LTCG forms (hooked through adapters that pass the dropped constants):

| Function | N+ | What LTCG dropped |
|---|---|---|
| Direct3D_CreateDevice | sub_8227E270 | everything but pPresentationParameters r7 and the out pointer r8; flags 0x0C000001 stored inside |
| BeginTiling | sub_822918B0 | Flags (0) and ClearStencil |
| EndTiling | sub_82291C58 | ResolveFlags (0x300), clear colour, stencil, parameters |
| CreateVertexBuffer | sub_8226C938 | usage and pool |

The rest take their documented arguments (checked at their call sites): DrawVertices `sub_8226AB78`, BeginVertices
`sub_8226A110` (EndVertices is inlined: Ring = VerticesRingEnd), DrawVerticesUP `sub_8226A5C0`, Resolve `sub_8228D3C0`
(the full 2.0.5632 form), Lock2DSurface `sub_8227CB38`.

### The device layout

N+'s fields sit where Katamari's do from the start through the clear values (+0x3394): SetIndices +0x308C, the
targets +0x3090, depth +0x30A0, the shaders +0x318C / +0x3190, the viewport +0x3160, the tile count +0x31C4 and rects
+0x31C8, the resolve flags +0x337C, ClearZ +0x3390, VerticesRingEnd +0x3474, InKickOff +0x33A0. Later fields move: the
auto surfaces read by Present at +0x39DC / +0x39E0 (Katamari +0x39D4 / +0x39D8), the side buffer +0x4148, and the
allocation is 0x5780 (Katamari 0x5700) with the behaviour flags at +22280 (Katamari +22264). d3d.h has N+'s
allocation size and flags offset.

### Shaders

`default.xex` holds no shader container: N+ compiles its 13 HLSL effects (`Data0.zip`, `Shaders/*.fx`,
`globals.inc`) at run time with the statically linked D3DX9, then creates the shaders from that microcode. Renut on
the PC captures each one the first time it is created; the captures are the Switch package's input.

## The calling convention (2026-11-29, the brief's step 2)

- `tools/cc_entry_census.py`: of 7,056 pointer-reached functions none reads v0 or v32-v63 on entry ("none").
- `tools/cc_exit_census.py`: 87 of 5,476 indirect call sites read an EXIT_DEAD register after the call, all r0;
  `tools/cc_exit_reads.py` puts all 322 reads in one form, `twi 31,r0,22`: an unconditional trap (TO = 31) whose
  operand value does not matter. Value-independent: the base's liveness ABI stays on (no SASRT_REG_LIVENESS_EXIT_ABI=0).

## First runs on the PC (2026-11-29, Renut on Vulkan)

- `boot1`: the device made, D3DX compiled the effects; a worker died a second later in an image decoder's error path
  (sub_823DA2C0: "r1 mirror" differences, then a call to 0): setjmp / longjmp were missing (now `app/renut_config.toml`).
- `boot2`: a call to 0 at `0x822F58A8`, the game's inlined SetRenderState through the device's call table at +0x40:
  Renut filled it from Katamari's state table addresses (d3d_native_state.cpp), now N+'s.
- `boot3` (120 s, visible window): the main menu over the attract demo (ninja physics, turrets, drones), 133,120 draws,
  every self-check 0 differences (655 M calls through the r1 mirror, 67,127 stack forwards).
- `play1`: the input script `8:A,12:A,15:A,18:A,21:A,24:A` reaches the first level by about 25 s; the ninja runs and
  the timer counts.
- Shaders: 17 captured (9 vertex, 8 pixel), all translated for deko3d (17 of 17; a 28 KB package).

## Round 2: machine copies and indirect promotions (2026-11-29)

- A 140 s PC gameplay profile (`nfsmw_perfil_pc_desde_s = 30`, `_duracion_s = 140`; the sampler's CSV turned into
  pc_profile.log by `tools/nplus_pc_profile.py`): 532 guest functions sampled; `tools/pc_hot_bulk.py` took 297 (left out:
  23 hooked, 208 small, 3 tiny leaves, 1 that the copy tool refuses) into `app/src/cpu/hot/localized_bulk.txt`.
- census1's indirect census: `tools/indirect_promotions.py` promoted 56 call sites (8 with two or three targets).
- PC verify (`verify1`, 180 s, menus and the first levels): all 297 copies reached, 39,996,921 calls compared with the
  generated code, 0 differences; 9.9 M promoted indirect calls, every self-check 0 differences.
- The Switch NRO (50.0 MB) runs the same in Ryujinx (`emu3`). Package 2.
- N+ is light on the PC: the game's threads spend about 90 % of their samples waiting. The console decides whether any of
  this is a gain; no console run yet.

## Multiplayer on the PC (2026-11-29)

`mp3`: Multiplayer from the main menu (the input script's `LSDOWN`), the game-mode menu (Co-op, Co-op MP campaign,
Race, Survival) and the co-op lobby, drawn right, with player 2's slot asking to join. A scripted two-pad round is not
done yet: the menus' timing moves from run to run (the presses count from the first input poll, the menu from the
loading), and `mp4` went into single player. Two pads on the console are the owner's test.

## The guard on ARM (2026-11-29, step 7 f's half and the copies' check)

`app/out/switch-guard` (the copies hooked, their guard forms), `emu_guard1` in Ryujinx (360 s, `banjo_cpu_verify`,
`banjo_hot_guard_calls = 4000`, `banjo_hot_guard_period = 64`): 267 of the 297 copies reached, 7,670,672 calls compared
with the generated code, **0 differences** (12 differed once and not when repeated: another thread's store between the
two runs; 0 NaN-sign-only).

## The register diet: not taken (2026-11-29)

`tools/non_argument_audit.py app/generated --noreturn=824836B0` on the tree without the options reports ENTRY 16,464 and
RET 6,001 functions (almost all r0 around the save / restore helpers, e.g. `__imp__sub_82387470`), far more than
Katamari's 6,595 / 14: N+'s tree needs the audit read properly (which of these are the helpers' own r0 and r12
traffic) before non_argument_as_local, and read_before_write.py on a tree generated with non_volatile_as_local before
that option. Left for after the console's first profile shows how much the helpers cost on the A57.

## The level editor (2026-11-29)

- `ed1`: the editor opens (an empty level, "Objects / Test Level / Mark Area"); its "Mark Area" stopped the game in
  KeBugCheck: sub_821DBA68 (the editor's area marks) -> sub_8226A608 -> sub_8227A970, the XDK's own
  BeginIndexedVertices running on Renut's device. N+'s BeginIndexedVertices is sub_8226A608 (LTCG: it reads r3, r7, r10
  and sp+84; its two callers pass the full form's other arguments as constants: triangle list, base 0, 16 vertices,
  16-bit indices, 24 bytes a vertex). Bound with asura-nx's raw body (draw.cpp; `raw:8226A608` in the hook map).
- A hook moved by hand needs `tools/post_codegen.py` again (here through `out/discover.ps1`): until then the editor's
  direct calls (`__imp__sub_8226A608`) skipped it. `tools/hook_bypass_check.py`: 351 hooked addresses, 0 bypassed.
- The scripted retest did not reach "Mark Area" again: the menus take the stick taps differently from run to run.

## The first console run (the owner's, 2026-11-29 afternoon)

Package 3 (commit 2571cdbd, everyday NRO), docked, the owner playing; logs sent back (renut_002.log, rex_stderr.log):
20 windows of 10 s, 59.86 fps on average (Renut's wall-clock frame pacing lines), the slowest window 57.32 fps, one
window's 1 % low 7.59 fps (a load); the slowest frame's render thread 1.1 ms and GPU 1.9 ms; no error line. N+ is
light for the A57: the game holds its 60. The hot-function work and the not-exact switches have little to gain here
except headroom (handheld, battery).
