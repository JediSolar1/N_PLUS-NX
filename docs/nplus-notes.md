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
