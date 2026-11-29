# Known issues and next steps

| # | Area | State | Next step |
| --- | --- | --- | --- |
| 1 | Console | never run | the owner's console session: package with renut.toml, then configs/renut_profile.toml in the busier levels and multiplayer |
| 2 | Multiplayer | menus and the co-op lobby draw on the PC; no scripted two-pad round yet | time the scripts from the captures, or the owner's two pads on the console |
| 3 | Level editor | opens; its Mark Area crashed on the XDK's BeginIndexedVertices, now hooked (sub_8226A608), not yet replayed by script | the owner's test: make, save and load a level (custom level persistence) |
| 4 | Census coverage | census1 covers the menus and the first levels | a census in the later levels (drones, turrets, lasers) and in a two-player round |
| 5 | Near-exact switches | #1, #2, #17, #5 cleared by census1, not built as a default | build, PC verify, Ryujinx, console A/B |
| 6 | Register diet | not taken: the non-argument audit lists far more entry reads than Katamari's | read the audit (the helpers' r0 / r12 traffic), then read_before_write.py on a tree generated with non_volatile_as_local |
| 7 | Hooks left unbound | 52 of 358 hook sites (functions N+ does not link or calls only from inside Direct3D: gamma, command buffers, XenonGpu_Initialize ...) | bind one when a run shows its function called with Renut's device |
| 8 | Installer | ready to publish; the NRO is not in the repository | the owner's decision on how players get the NRO (the page names it by SHA-256) |
| 9 | PGO + LTO | not started | after the console profile, when the owner says so |
