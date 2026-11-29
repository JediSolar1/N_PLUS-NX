# Contributing to NPlus-nx

- **No game data.** Never commit anything made from the game: the extracted files, `app/generated`, captured shaders,
  logs with game paths, NROs, ELFs. `.gitignore` covers the usual places; check `git status` before a commit.
- **Pixel-identical by default.** A change that alters the picture is a separate setting, off unless the owner decides.
- **The console decides performance.** The PC and Ryujinx are proxies: a change that does less work there is a
  candidate until a console A/B (the same NRO both ways, a control from the same session, fps from Renut's 10-s lines).
- **Remove work, do not move it** to another thread or core.
- **Every machine copy is checked**: `tools/run_pc_verify.ps1` and the guard build in Ryujinx, 0 differences, with the
  counts showing it was reached. Hand-written natives only from a console profile, with the evidence in
  `app/src/cpu/hot/hand.txt`.
- **Write it down**: findings in [docs/nplus-notes.md](docs/nplus-notes.md), the run in
  [docs/nplus-progress.md](docs/nplus-progress.md), what was reproduced in [docs/testing.md](docs/testing.md).
- Source is GPL-3.0 (the SDK BSD-3-Clause). Credit the ports a fix comes from, as the base does.
