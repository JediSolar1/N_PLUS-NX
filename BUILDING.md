# Building NPlus-nx

Windows. The base's full build guide is [docs/building.md](docs/building.md) (written for Beautiful Katamari); this is
N+'s order of work with the commands as this port runs them.

## Tools

| Tool | Version used | Where it is expected (override in `tools/local_env.bat`) |
| --- | --- | --- |
| Visual Studio 2022 Build Tools (MSVC, CMake, Ninja) | MSVC 14.44, CMake 3.31, Ninja 1.12 | `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools` |
| LLVM clang | 23.1 | `C:\Program Files\LLVM\bin` |
| Python | 3.13 (with Pillow; `xxhash` optional: `tools/xxhash.py` falls back to `out/python/xxhash.dll`) | `%LOCALAPPDATA%\Programs\Python\Python313` |
| devkitPro: devkitA64, libnx, deko3d, switch-tools, uam | devkitA64 r30 (GCC 16.1), libnx 4.12, deko3d 0.5 | `C:\devkitPro` (`DEVKITPRO=C:/devkitPro`) |
| devkitPro's `switch-curl` (the in-game updater, `app/src/updater`) | `dkp-pacman -S switch-curl` | in devkitPro's portlibs; without it the NRO builds with no updater (a CMake warning) |
| RenderDoc 1.46 (portable) | its `plugins\d3d12\dxcompiler.dll` (SPIR-V) and `plugins\spirv\glslangValidator.exe` | `RENDERDOC_DIR` |
| The DXC binaries (`app/thirdparty/reblue-XenosRecomp/thirdparty/dxc-bin/bin`, `lib`) | the DirectX Shader Compiler release | not committed: copy them in |
| The deko3d host tools (`out/deko3d_tools`: SPIRV-Cross, uam) | | not committed (`tools/deko3d_build_tools.sh`, or devkitPro's uam) |

`tools/pc_env.bat` sets all of this up for the other scripts.

## 1. The game

Extract your LIVE package and link it in (see [docs/local-inputs.md](docs/local-inputs.md)):

```bat
python tools\stfs_extract.py <package> ..\N+_extracted
mklink /J app\assets ..\N+_extracted
```

## 2. The code generator and code generation

```bat
tools\build_host.bat
powershell -ExecutionPolicy Bypass -File tools\codegen.ps1
python tools\post_codegen.py
```

Do not read `app/generated` (scripts, searches) while the generator writes it: its writes fail ("Failed to write
generated\..."). The PC build runs the generator and `post_codegen.py` again by itself whenever `rexglue.exe` relinks.

## 3. The PC build (Renut on Vulkan)

```bat
set RENUT=ON
tools\build_pc.bat
```

A new build folder needs the host shader compilers named once:
`-DBANJO_GLSLANG_VALIDATOR=<RenderDoc>/plugins/spirv/glslangValidator.exe -DRENUT_DXC_SPIRV_DLL=<RenderDoc>/plugins/d3d12/dxcompiler.dll`.

Run it:

```bat
powershell -File tools\run_pc.ps1 -Seconds 120 -Name run1 -Visible -Extra "--banjo_renderer=renut --renut_gpu_backend=vulkan"
```

The shaders N+ makes at run time are captured to `app/out/pc/shader_capture` the first time; copy them into
`out/renut_shader_dump` for the Switch package.

## 4. The Switch shaders and build

```bat
powershell -File tools\switch_shaders.ps1
tools\build_switch.bat
tools\build_switch_guard.bat
```

From PowerShell or CMD (Git Bash mangles `DEVKITPRO`). `build_switch.bat` is deko3d only (`REXGLUE_SWITCH_NVK=OFF`,
`PLUME_SWITCH_NVK_LINK=OFF`). The guard build hooks the machine copies so a run can compare them with the generated
code.

## 5. Ryujinx

```bat
powershell -File tools\run_ryujinx.ps1 -Seconds 300 -Name emu1 -Toml <toml> -Build switch-guard
```

The script uses its own data folder (`%APPDATA%\Ryujinx\nplus`: system, keys and firmware, an SD with
`switch/nplus-nx/game_root` linked to the game), refuses to start while any build or other Ryujinx runs, and puts the
SD's toml back after the run. `-Everyday` runs the everyday NRO for the picture and the logs only.

## 6. The package

```bat
powershell -File tools\package_nplus.ps1 -Note "what this build can do"
```

It writes the NRO, the tomls (`tools/make_nplus_tomls.py`), the ELF, the link map, a source zip and a README into an
archive folder of its own, and refreshes the local SD folders.

## 7. The installer page

[installer/](installer/) is a copy of the ultimate installer with N+'s `game.json`. Its `release/` is made with
`installer/tools/make_release.py --port . --nro app/out/switch/renut.nro --game <game> --version X.Y.Z`. The NRO is
never committed.
