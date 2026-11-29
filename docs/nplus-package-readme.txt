NPlus-nx: N+ (Xbox 360 XBLA, title 5841085C, TU0) on the Nintendo Switch
=========================================================================

Build: {KIND}, built {BUILT}
Commit: {COMMIT}
Uncommitted files at packaging:
    {DIRTY}
NRO SHA-256: {SHA256}
Note: {NOTE}

A ReXGlue static recompilation from renut_nx_ultimate_base, with reNut's Direct3D-level renderer on plume's deko3d back
end (no NVK). Your own game files are needed; nothing of the game is in this package except the recompiled code.

Credits: reNut's renderer by masterspike52 (its author permits its reuse in these ports), the renut_nx_ultimate_base
and the ports whose fixes it carries (its README, THIRD_PARTY_NOTICES.md, docs/ultimate-fixes.md), renut-nx, sa2-nx,
NetherSX2_nx, battd_nx, bejeweled3-nx and the zuma ports. GPL-3.0 where the sources are.

SD card layout
--------------
sdmc:/switch/nplus-nx/nplus-nx.nro     the program (COPY_TO_SD/switch/nplus-nx/)
sdmc:/switch/nplus-nx/renut.toml       settings: the only toml the NRO reads; every other setting is built in
sdmc:/switch/nplus-nx/game_root/       your extracted game: default.xex, Data0.zip, Data1.zip and the rest of the
                                       package's 27 files (tools/stfs_extract.py of the LIVE package)

The tomls
---------
renut.toml (shipped)    log, 10-s reports and stall watchdog on: send back sdmc:/switch/nplus-nx/logs/
renut_play.toml         the same settings with the log, diagnostics and profilers off: for playing
renut_ab.toml           an in-run A/B, 30 s halves, targets 25,28,22,26,33 and 1 (a Vulkan-only key: the do-nothing
                        control on the Switch); read fps from Renut's wall-clock 10-s lines in logs/renut_NNN.log
configs/renut_profile.toml
                        renut.toml with the sampling CPU profiler on (logs/banjo_profiler.log): a console profile for
                        the hot-function work. Copy it over renut.toml, play the scenes that matter (the later
                        levels with many drones and turrets, multiplayer), close the game from HOME, send back logs/.
                        It maps to source lines with nplus-nx.elf and the source zip of this package.

What to test
------------
1. Boot to the main menu (the attract demo plays behind it), Single Player, an episode, a level: the ninja's running,
   jumping, wall jumps and ragdoll, the gold and the timer, the exit door. (Tested: the PC build and Ryujinx.)
2. A level with many drones, turrets, rockets and lasers (the physics- and draw-heaviest scenes).
3. Multiplayer (co-op and race) with two pads; single Joy-Cons held sideways (input_joycon_sideways); a Pro Controller.
4. The level editor: make a level, save it, quit, start the game again, load it (custom level persistence, saves).
5. Audio: music and effects (the game mixes stereo).
6. Handheld and docked (720 lines handheld, 1080 docked).
Online multiplayer is not part of this port (the Xbox Live services are not there).

Known
-----
- No hand-written natives and no machine copies yet: they wait for a console profile (configs/renut_profile.toml).
- Not PGO / LTO: the everyday -O3 build. PGO is trained on the console when the owner says so.
- Never measured on a console: nothing in this package claims a frame rate.
