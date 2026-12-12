<p align="center">
  <img src="installer/icon.png" alt="N+" width="256" height="256">
</p>

<h1 align="center">NPlus-nx — N+ for Nintendo Switch</h1>

<p align="center">
  <b>The Xbox 360 version of N+, running as native Nintendo Switch homebrew.</b><br>
  Static recompilation with ReXGlue · Renut renderer · deko3d graphics
</p>

<p align="center">
  <img src="https://img.shields.io/badge/Nintendo_Switch-E60012?style=for-the-badge" alt="Nintendo Switch">
  <img src="https://img.shields.io/badge/status-work_in_progress-orange?style=for-the-badge" alt="Work in progress">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-blue?style=for-the-badge" alt="GPL-3.0"></a>
</p>

<p align="center">
  <a href="#web-installer">Web installer</a> · <a href="#installing">Installation</a> ·
  <a href="#settings-and-controls">Settings</a> · <a href="#troubleshooting">Troubleshooting</a> ·
  <a href="BUILDING.md">Build from source</a>
</p>

---

NPlus-nx is an unofficial port of **N+ for Xbox Live Arcade** (title ID `5841085C`). The game's PowerPC code is
translated into C++ ahead of time and compiled for the Switch's ARM64 CPU. Renut draws the game through deko3d.
A Windows Vulkan build can also be built from source as the development and reference platform.

> [!IMPORTANT]
> **You need your own Xbox 360 copy of N+.** This repository contains no game files or generated game code.
> The web installer reads your files locally and creates the SD package in your browser. Your game files are
> not uploaded. Do not request or share game files here.

## Contents

[Status](#status) · [Web installer](#web-installer) · [Installing](#installing) ·
[Settings and controls](#settings-and-controls) · [Updating and saves](#updating-and-saves) ·
[Troubleshooting](#troubleshooting) · [Building](#building-and-development) · [Credits](#credits-and-license)

## Status

**Work in progress, with gameplay tested on a physical Switch in docked and handheld modes.**
Four console sessions recorded by November 30, 2026 averaged around **59.5–59.9 FPS**, with no error lines
in their logs. These are measurements of those sessions, rather than a guarantee for every level.

| Area | Current state |
| --- | --- |
| Single player | Main menu, episode selection and early levels tested: running, jumping, gold, timer, death and retry |
| Docked and handheld | Both tested on a physical Switch |
| Local multiplayer | Menus and co-op lobby tested on PC; a two-controller round still needs verification |
| Level editor | Opens; Mark Area has a crash fix, but a full create/save/reload cycle still needs verification |
| Audio | No audio errors in the logs; listening checks still needed |
| Online features | Xbox Live services are not supported |
| Web installer | Live at [jedisolar1.github.io/N_PLUS-NX](https://jedisolar1.github.io/N_PLUS-NX/); the deploy serves release 0.1.1's NRO, checked against the manifest |

See the [progress notes](docs/nplus-progress.md) for the supporting evidence. It includes newer console
results than some of the older testing pages.

## Web installer

The installer combines the Switch program, its settings and **your own game files** into **`nplus-nx.zip`**, ready
to extract onto an SD card. It reads your Xbox Live Arcade game file (the LIVE package) directly in the browser, so
nothing needs to be extracted or installed first.

**Open the installer:** [jedisolar1.github.io/N_PLUS-NX](https://jedisolar1.github.io/N_PLUS-NX/)

> [!NOTE]
> **The hosted installer is live.** GitHub Pages serves the page together with `release/nplus-nx.nro` from the
> [release-0.1.1](https://github.com/JediSolar1/N_PLUS-NX/releases/tag/release-0.1.1) GitHub release. Each deploy
> checks the NRO against the SHA-256 in `installer/release/manifest.json`
> (`da7b692e94604bf160da93f790fae98f9d88a72670604fd8d8d61da502eb63b3`) and stops if it does not match, so the page
> always has the program its manifest names. No Switch toolchain or source build is needed to install.

The page downloads the program and supporting files from its host, verifies their SHA-256 hashes and writes the zip
locally. It does not compile the game's CPU code in your browser. N+'s translated shaders are already carried by the
NRO, so there is no browser shader-compilation step. This configuration uses no LZ4 packing, title updates or DLC.

## Installing

### What you need

- Your own **Xbox 360 N+ LIVE/STFS package**, title ID `5841085C`, **with no title update (TU0)**.
- A computer with desktop **Chrome, Edge or Firefox**. Open the page directly; embedded browsers can prevent its workers from starting.
- A Nintendo Switch set up to run homebrew, such as with Atmosphère, and access to its SD card.
- The [hosted installer](https://jedisolar1.github.io/N_PLUS-NX/) (or, for development, a locally built NRO and the [local installer setup](#running-the-installer-locally)).

### 1. Find your game file

N+ is an Xbox Live Arcade game: its **XBLA game file** is a LIVE package with a long name of letters and digits and
**no file extension**, kept in the game's `5841085C\000D0000\` folder (copied from the console's
`Content\<profile>\5841085C\000D0000\`). For example:

```text
...\5841085C\000D0000\6AC90DB8C28AD3284860400B801F8A8C825095C058
```

The installer reads this file as it is. It holds `default.xex`, `Data0.zip`, `Data1.zip` and the rest of the game's
**27 files**.

The supported executable is version **0.0.1.4**, with this SHA-256:

```text
ebeb5652d9de8264df228aac16136d5f0aec5cb91310de0c406982af29a43f5e
```

Every game address in this port belongs to that executable. A different or modified `default.xex` will be refused.
See [local inputs](docs/local-inputs.md) for more detail.

If you have already extracted the package to a folder (for example with
`python tools/stfs_extract.py "<package>" "<folder>"`), the installer also takes that folder: keep all 27 files, and
leave `Data0.zip` and `Data1.zip` intact.

### 2. Create the package

1. Open the installer in your desktop browser.
2. Click **Choose the XBLA game file** and select your LIVE package file (the one with no extension). If you extracted
   it instead, click **Choose an extracted folder** and select the folder containing `default.xex` directly.
3. Wait for the supported-game message. The page reads the package, then checks the executable's SHA-256 and all 27
   expected files' presence and sizes.
4. Click **Create nplus-nx.zip**. Keep the page open until it reports completion and your browser finishes the download.

### 3. Copy it to the SD card

Extract `nplus-nx.zip` to the **root of the SD card**. The zip already contains `switch/`; extracting it inside an
existing `switch/` directory would create the wrong nesting.

```text
sdmc:/
└── switch/
    └── nplus-nx/
        ├── nplus-nx.nro          Switch program
        ├── renut.toml            Settings
        └── game_root/            Your game files
            ├── default.xex
            ├── Data0.zip
            ├── Data1.zip
            └── ...               The remaining game files
```

### 4. Start the game

Hold **R** while launching an installed Switch game to open the Homebrew Menu in **full application mode**, then
start **NPlus-nx**. Album applet mode does not provide the required memory.

Alternatively, the installer page describes creating a forwarder in Sphaira: select the game, press **X** for Options,
choose **Install Forwarder**, set **Address Space** to **39-bit**, and choose **Create Forwarder**. You can then
launch it from the HOME menu.

## Settings and controls

Edit **`sdmc:/switch/nplus-nx/renut.toml`**, next to the NRO, while the game is closed. Restart to apply changes.

| Setting | Default | What it does |
| --- | --- | --- |
| `msaa_level` | `1` | Edge smoothing: `1` disables MSAA; `2` or `4` gives smoother edges with more GPU work |
| `frame_cap` | `"Off"` | Uses the game's own frame pacing; `"30"` selects a 30 FPS cap |
| `input_xbox_layout` | `true` | Face buttons follow Xbox positions; `false` maps them by letter |
| `input_joycon_sideways` | `true` | Uses a sideways grip for single Joy-Cons |
| `input_joycon_sideways_stick` | `true` | Rotates a single Joy-Con's stick input for that grip |
| `update_check` | `true` | At start, checks GitHub for a newer release and asks before downloading it; `false` disables the check |
| `banjo_show_fps` | Optional | Add `banjo_show_fps = true` to show the FPS counter |

With the default positional layout, the bottom Switch **B** button acts as Xbox **A**, and the right Switch **A**
button acts as Xbox **B**. The TOML includes `[input_p1]` and `[input_p2]` sections for custom button mappings.
Single Joy-Con settings are implemented; two-player gameplay still needs verification.

Place any added general setting, such as `banjo_show_fps`, **above the first `[input_p1]` section** so it stays
at the top level of the TOML file.

The shipped settings enable diagnostic logs in `sdmc:/switch/nplus-nx/logs/`. Developer packages also include
`renut_play.toml` with diagnostics disabled; copy it as `renut.toml` if available.

## Updating and saves

### In-game updates

When the console is online, the game checks this repository's latest GitHub release in the background at start
(the boot does not wait). If that release is newer than the installed NRO, a window over the game, in N+'s own style
and font, offers it: **A** installs it, deletes the old NRO and restarts into the new version; **Y** does the same but
keeps the old NRO next to it as `nplus-nx.nro.bak`; **B** asks again next time and **X** skips that version. Nothing
is downloaded unless you press **A** or **Y**, and **B** cancels a download. The download is checked against the
release's SHA-256 and size before it replaces anything. Offline, or when GitHub cannot be reached, nothing is shown.
Set `update_check = false` in `renut.toml` to turn the check off. The updater replaces only the NRO; game files, saves
and `renut.toml` stay as they are. The font is read from your own `game_root/Data0.zip` at start (nothing of the game
is in the NRO); without it the window uses a plain font. `update_ui_preview = true` shows the window with a made-up
release, without any download, to see how it looks.

To roll back after installing with **Y**, rename `nplus-nx.nro.bak` to `nplus-nx.nro` (and add
`update_check = false` if you want to stay on it).

### Updating by hand

Close the game and back up **`sdmc:/switch/nplus-nx/renut/`** and your `renut.toml` before replacing files.
The `renut/` folder holds the port's user/profile data; keep it when updating.

Extract the new package to the SD root and merge its `switch/` directory. The package includes a settings file,
so reapply personal settings afterward. Custom-level save and reload behavior still needs verification.

## Troubleshooting

| Problem | What to check |
| --- | --- |
| Not an Xbox 360 game package, or no `default.xex` found | Choose the LIVE package itself (the file with no extension in `5841085C\000D0000\`), or a folder containing `default.xex` directly |
| Executable not supported | Use the original TU0 executable with the hash above; other builds are not compatible |
| Missing files or wrong sizes | Copy the LIVE package from the console again (it may be incomplete); with a folder, extract the complete package again and keep all 27 files and both data ZIPs intact |
| Game validates, but package creation fails | Reload the page with a hard refresh (an older cached copy may not match the current release); if it persists, open an issue with the error shown on the page |
| Workers or downloads fail to start | Open the page directly in desktop Chrome, Edge or Firefox and allow its download; use the local server below for testing |
| Game fails to start from hbmenu | Use title override with R and check the SD layout for an extra nested `switch/` folder |
| Buttons seem swapped | The default follows Xbox button positions; set `input_xbox_layout = false` for matching letters |
| Multiplayer or editor problems | These features are partially verified; include reproduction steps and logs in an issue |

For help, describe your build, docked or handheld mode, controller, level and the steps that caused the problem.
Include relevant files from `logs/`, and leave game files out of reports.

## Building and development

Start with **[BUILDING.md](BUILDING.md)** for the Windows reference build, Switch NRO, shader preparation and
required tools. Builds need Windows, your own game files, LLVM, Visual Studio Build Tools, Python and devkitPro's
Switch tools.

### Running the installer locally

From `installer/`, run:

```powershell
python serve.py 8193 .
```

Open [http://127.0.0.1:8193/](http://127.0.0.1:8193/) in a desktop browser. Use the server rather than opening
`index.html` as a file. A complete local release still needs `release/nplus-nx.nro`, `release/renut.toml` and a
matching `release/manifest.json`.

### Publishing a release

[.github/workflows/installer-pages.yml](.github/workflows/installer-pages.yml) deploys `installer/` to GitHub Pages
on every push to `main` that touches it and every time a release is published (Settings, Pages, source "GitHub
Actions"). The NRO is excluded from git. The workflow always serves the NRO from the repository's **latest** release,
the one GitHub marks "Latest" (never a draft or prerelease), which is also the one the in-game updater offers. It checks
the file against the SHA-256 digest GitHub records for the asset and fails the deploy on a mismatch or a missing
`nplus-nx.nro`, then writes that release's version and checksum into the page's copy of the manifest.

For a new release that changes only the NRO, publish a GitHub release tagged `release-<version>` with the new build
attached as exactly `nplus-nx.nro`; the page updates by itself. A release that also changes the game files, shaders
or `renut.toml` still needs its manifest change on `main` (`tools/make_release.py`,
[installer documentation](installer/README.md)).

The in-game updater compares the NRO's compiled version, `NPLUS_VERSION` in `app/CMakeLists.txt` (also the NRO's
metadata version), with the latest release's tag. So before building a release, raise `NPLUS_VERSION` to the new
version and tag the release `release-<that version>` (numbers only, such as `release-0.2.0`) with the asset named
exactly `nplus-nx.nro`. Drafts and prereleases are never offered. The updater checks downloads against the asset's
SHA-256 digest reported by GitHub, falling back to `installer/release/manifest.json` at the release's tag. The Switch
build needs devkitPro's `switch-curl` (`dkp-pacman -S switch-curl`); without it the NRO is built without the updater
and CMake prints a warning.

| Documentation | What it covers |
| --- | --- |
| [Progress notes](docs/nplus-progress.md) | Current implementation, evidence and remaining work |
| [N+ notes](docs/nplus-notes.md) | Recompilation, renderer integration and fixes |
| [Testing](docs/testing.md) | PC and emulator checks |
| [Installer documentation](installer/README.md) | Installer internals and tests |
| [Contributing](CONTRIBUTING.md) | Development guidelines |
| [Ultimate base fixes](docs/ultimate-fixes.md) | Shared fixes and their source ports |

## Credits and license

- **N+'s original creators and rights holders** for the game.
- **masterspike52 / reNut** for Renut's Direct3D-level renderer, reused with its author's permission.
- **ReXGlue and Xenia** for the recompilation SDK and Xbox 360 runtime foundations.
- **ChanseyIsTheBest's renut_nx_ultimate_base** and the ports whose fixes it carries, documented in [the shared fixes](docs/ultimate-fixes.md) and [third-party notices](THIRD_PARTY_NOTICES.md).
- **renut-nx, sa2-nx, NetherSX2_nx, battd_nx, bejeweled3-nx and the Zuma ports**, and **burnout-nx** for its shader-build route and emulator tooling.
- **renut_nx_ultimate_installer**, based on the Kameo, Ridge Racer 6 and Katamari installers, with the download flow from **StevensND's nfsmw-nx-installer**. See [installer notices](installer/NOTICES.md).
- **plume, devkitPro, deko3d, uam and switchbrew** for the Switch graphics and homebrew foundations.

Source is licensed under **GPL-3.0** ([LICENSE](LICENSE)). Bundled components retain their own licenses, including
the SDK's BSD-3-Clause and XenosRecomp's MIT license; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

N+ is a trademark of its owners. Nintendo Switch and Xbox 360 are trademarks of Nintendo and Microsoft,
respectively. This project is not affiliated with or endorsed by the game's rights holders, Nintendo or Microsoft.
