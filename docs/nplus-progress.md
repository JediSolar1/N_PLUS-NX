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
