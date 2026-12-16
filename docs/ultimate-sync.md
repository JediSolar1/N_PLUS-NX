# Ultimate base sync

N+ is at the ultimate base ([renut_nx_ultimate_base](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base))
commit **f4ee8fea0aa1c6d7e7c41fb24e23538a18c8b05f** ("Ports 794-795", 2026-12-16), with every one of its 150
commits in N+'s history (merged 2026-12-16; checked again before the push: no newer commit, `main` is its only
branch). Later base commits come in the same way: `git fetch <base> main` and `git merge` (the base is an ancestor
now), or `tools/ult_port_sync.py --range f4ee8fea..<newer>`.

## The proof

For each of the base's 24874 tracked files, the file at f4ee8fea against this branch: **24039 identical**, 36 differ, 799
not here. Every one of those has its reason below; none is missing or older for any other reason. Check it with
`git diff --stat f4ee8fea HEAD -- . ':!app/generated'` (files only in N+ show as added; they are not the base's).

### Files that differ (36)

| File | Why |
|---|---|
| `.gitignore` | N+'s lines: the DXC binaries copied in locally are not committed |
| `README.md` | N+'s README (the base's is docs/ultimate-base-readme.md, byte for byte) |
| `app/CMakeLists.txt` | N+'s lines: game name, NPLUS_VERSION, the updater, port credits, UI font, fallback NRO path, nplus tomls (also in RENUT_TOML_CHECK), icon, author; Katamari's WMV hook behind RENUT_KATAMARI_WMV_HOOK (OFF) |
| `app/config/hot_edges.txt` | Katamari's data gone: header kept, no entries until N+'s own profile |
| `app/config/hot_functions.txt` | Katamari's data gone: header kept, no entries until N+'s own profile |
| `app/config/renut_funcs.toml` | N+'s game layer: its function boundaries |
| `app/config/renut_hooks.toml` | N+'s game layer: its hooks at XDK 2.0.6274 |
| `app/indirect_no_cache.txt` | Katamari's data gone: header kept, no entries until N+'s own census |
| `app/indirect_promotions.txt` | N+'s own census (64 lines) in place of Katamari's |
| `app/overrides.toml` | N+'s game layer: its overrides |
| `app/renut_config.toml` | N+'s game layer: its code generation config |
| `app/src/cpu/hot/hand.txt` | Katamari's data gone (N+ has no hand-written natives) |
| `app/src/cpu/hot/localized.txt` | Katamari's data gone: empty until N+'s own profile |
| `app/src/cpu/hot/localized_bulk.txt` | Katamari's data gone: N+'s own bulk list |
| `app/src/cpu/hot/prefetch_ahead.txt` | Katamari's data gone: header kept, no entries until N+'s own census |
| `app/src/cpu/hot/silent_stores.txt` | Katamari's data gone: header kept, no entries until N+'s own census |
| `app/src/renut_app.h` | N+'s lines: the updater, its UI font, port credits, renut.toml as the player's toml |
| `app/src/renut_engine/gpu/d3d/d3d.h` | N+'s lines: its device layout at XDK 2.0.6274 (per-XDK file) |
| `app/src/renut_engine/gpu/d3d/d3d_native_state.cpp` | N+'s lines: its state tables' addresses (per-XDK file) |
| `app/src/renut_engine/gpu/d3d/hooks/device.cpp` | N+'s lines: its hook addresses and guest data (per-XDK file) |
| `app/src/renut_engine/gpu/d3d/hooks/draw.cpp` | N+'s lines: its hook addresses (per-XDK file) |
| `app/src/renut_engine/gpu/d3d/hooks/resource.cpp` | N+'s lines: its hook addresses, XPhysicalAlloc flag and HiZ owner (per-XDK file) |
| `app/src/renut_engine/gpu/d3d/hooks/shader.cpp` | N+'s lines: its hook addresses (per-XDK file) |
| `app/src/renut_engine/gpu/d3d/hooks/state.cpp` | N+'s lines: its state hooks by record index (per-XDK file) |
| `app/src/renut_engine/gpu/gpu.cmake` | graft: RENUT_DXC_SPIRV_DLL (dxc.exe without SPIR-V; the base has it in no form) |
| `sdk/include/rex/kernel/xam/module.h` | graft: SwitchLoadNroAndExit for N+'s updater |
| `sdk/src/kernel/xam/xam_info.cpp` | graft: port 205's reload made callable (SwitchLoadNroAndExit) for N+'s updater |
| `tools/build_host.bat` | N+'s lines: this PC's paths |
| `tools/build_switch.bat` | N+'s lines: this PC's toolchain (pc_env.bat), deko3d only, RenderDoc's glslang and dxcompiler |
| `tools/cfg_host.bat` | N+'s lines: this tree's sdk/ in place of another PC's path |
| `tools/deko3d_host_shader.py` | graft: --dxc-dll (the same DXC library path as gpu.cmake) |
| `tools/pc_env.bat` | N+'s lines: this PC's toolchain locations |
| `tools/run_pc.ps1` | N+'s lines: N+'s game folder and license mask |
| `tools/run_pc_verify.ps1` | N+'s lines: Katamari's hand-native verify keys left out of $runKeys |
| `tools/run_ryujinx.ps1` | N+'s lines: N+'s Ryujinx data and SD folder |
| `tools/switch_shaders.ps1` | N+'s lines: this PC's Python |

### Base files not here (799): Beautiful Katamari's own data

| Files | Count |
|---|---|
| app/katamari_switch.toml (Katamari's own) | 1 |
| app/katamari_switch_defaults.toml (Katamari's own) | 1 |
| dist/switch/katamari-nx/ (Katamari's player folder) | 9 |
| pgo-inplace/ (Katamari's in-place PGO profile) | 567 |
| pgo/ (Katamari's PGO profile) | 219 |
| tools/make_katamari_tomls.py (Katamari's own) | 1 |
| tools/switch/icon/katamari_icon.jpg (Katamari's own) | 1 |

The reasons are in [nplus-ultimate-notes.md](nplus-ultimate-notes.md).
