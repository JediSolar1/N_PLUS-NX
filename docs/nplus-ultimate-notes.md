# N+ on the ultimate base: what is turned off, kept, or left behind

The owner's rule for taking the ultimate base ([renut_nx_ultimate_base](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base)):
every commit of the base comes in, from its first to its newest; on a conflict the base's form wins and only N+'s own
lines are put back; what N+ does not want is turned off with its key in N+'s own toml or with its build option, with
the reason here, never removed or left unmerged. The only base files left behind are Beautiful Katamari's own data.
The base commit N+ is at, and the proof file by file, are in [ultimate-sync.md](ultimate-sync.md).

## Merged on 2026-12-16 (base f4ee8fea, ports up to 795)

N+ was made from the base at b724b9f6 (ports up to 393), copied as files without the base's history. The merge takes
b724b9f6 as the merge base, so all 150 base commits are now in N+'s history and every change after b724b9f6 came in.
Before the merge, the base's files were put back to the base's own bytes (the Windows copy had given 1,191 of them CRLF
line ends, lost nine FFmpeg configure-made files to an ignore rule and renamed one vulkan-loader test file).

## Turned off for N+

| What | How it is off | Why |
|---|---|---|
| Katamari's WMV movie hook, `app/src/cpu/katamari_wmv_ffmpeg.cpp` (keys `katamari_wmv_ffmpeg`, `katamari_movie_*`) | CMake option `RENUT_KATAMARI_WMV_HOOK`, OFF (the file stays in the tree) | Its `REX_HOOK_RAW` hooks replace the guest functions at Beautiful Katamari's addresses (`sub_82594988` and four more) at link time. In N+'s generated code those addresses are other functions or none, so a toml key cannot make it safe; N+ has no WMV movies. Before the merge N+ had taken the file out of the source list; it is now an option instead. |

No other key of the base is turned off in N+'s tomls by this merge: the base's new keys keep the defaults the base
gives them (the base's own rule: a key that changes some game's picture is off in the base, and a game turns it on).
Each one N+'s runs show a fault with goes in this table, with its key set in `app/nplus_switch_defaults.toml` or
`app/nplus_switch.toml`.

## Base features that need N+'s own measurements (on, with an empty list)

The base added per-game lists after b724b9f6, measured on Beautiful Katamari. Their features are on, but their lists
hold Katamari's addresses, so N+ has each list with its header and no entries until N+'s own census or profile:

| List | Made by | Feature (on) |
|---|---|---|
| `app/config/hot_functions.txt` | `tools/hot_layout.py --make-list-pgo` from a PGO run | the hot functions laid out together |
| `app/config/hot_edges.txt` | `tools/pgo_hot_edges.py` from a PGO run | hot leaves inlined into their callers |
| `app/src/cpu/hot/prefetch_ahead.txt` | `tools/prefetch_tune.py` on a cache-miss trace | `RENUT_PREFETCH_AHEAD` |
| `app/src/cpu/hot/silent_stores.txt` | `tools/silent_stores.py` from a cache census | `RENUT_SILENT_STORES` |
| `app/indirect_no_cache.txt` | `tools/indirect_no_cache.py` from an indirect call census | the site cache left off at polymorphic sites |

The same holds for the lists N+ already had empty (`hand.txt`, `localized.txt`, `localized_bulk.txt`) and its own
`indirect_promotions.txt` (N+'s census).

## Left behind: Beautiful Katamari's own data

The base names these itself as Katamari's (the brief's step 1, and `tools/ult_port_sync.py`'s SKIP_PREFIX, port 716):

- `pgo/` and `pgo-inplace/`: Katamari's PGO profiles, trained on Katamari's generated code at Katamari's path (port 753
  refuses a profile from another path). N+ builds without PGO (`tools/build_switch.bat`); a release with PGO needs N+'s
  own profile (docs/building.md, section 4). `pgo-inplace/` was still in N+'s tree from the import and goes now.
- `dist/switch/katamari-nx/`, `app/katamari_switch.toml`, `app/katamari_switch_defaults.toml`,
  `tools/make_katamari_tomls.py`, `tools/switch/icon/katamari_icon.jpg`: Katamari's player folder, tomls and icon
  (out since N+'s first commits; N+'s are `app/nplus_switch*.toml` and `dist/switch/nplus-nx`).
- The Katamari entries of the census lists above.

Katamari's code that the base keeps in its general files (`app/src/katamari_keys.cpp`, its hand-written natives, the
`katamari_*` tools, the forwarder files) is merged like every other file.

## Two base tests that test Katamari's data

`tools/tests/localize_batch1_test.py` (it looks for Katamari's `KickOff_hook` at `sub_824E0298`) and
`tools/tests/switch_hot_bulk_pgo_test.py` (it wants PGO rows in Katamari's bulk list) pass on the base and fail here,
because N+ has its own hooks and lists. Of the other Python tests, 77 pass and 17 fail the same way on the clean base on
a Linux machine (they call devkitPro or MSYS2 at Windows paths, or want an argument).
