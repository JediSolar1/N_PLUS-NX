# Local inputs

Everything here stays on your computer. None of it is committed (`.gitignore`), uploaded or shared.

| Input | What | Where the port expects it |
| --- | --- | --- |
| The game | N+ for Xbox 360 (Xbox Live Arcade), title `5841085C`, its LIVE package with no title update; extracted with `tools/stfs_extract.py` to 27 files: `default.xex` (0.0.1.4, SHA-256 `ebeb5652...3f5e`), `Data0.zip`, `Data1.zip`, `ArcadeInfo.xml` and the dashboard's images | `app/assets` (a junction to the extracted folder) |
| The loaded image | written by the code generator (`REXGLUE_DUMP_IMAGE`) | `out/renut_image.bin` |
| The generated code | `app/generated` | made by the build |
| Captured shaders | Renut on the PC writes the shaders the game makes at run time | `app/out/pc/shader_capture`, then `out/renut_shader_dump` |
| The DXC binaries | the DirectX Shader Compiler's `bin` and `lib` | `app/thirdparty/reblue-XenosRecomp/thirdparty/dxc-bin` |
| The deko3d host tools | SPIRV-Cross and uam | `out/deko3d_tools` |
| The offline XXH3 library | `xxhash.dll` built from `sdk/thirdparty/xxHash` | `out/python` |
| Ryujinx's data folder | system, keys and firmware of your own console | `%APPDATA%\Ryujinx\nplus` |

On the Switch, the extracted game goes in `sdmc:/switch/nplus-nx/game_root/` next to `nplus-nx.nro` and `renut.toml`.
