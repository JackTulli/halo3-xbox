# Halo 3 for the original Xbox

Retail Halo 3 (Xbox 360, 2007), from this repository's decompiled game, built
for the original Xbox (2001) over nxdk. No XDK. The player supplies the retail
disc; nothing of the game's data is in the repository.

**First goal:** the full main menu, then Valhalla (`riverworld.map`), on a
**stock 64 MB console**. Everything that does not fit is cut: textures to
Halo CE-like sizes, simple shaders, baked lighting, simple water, lighter
physics.

## The two machines

|                | Xbox 360 (Halo 3's target)       | Original Xbox (our target)              |
|----------------|----------------------------------|-----------------------------------------|
| CPU            | 3 PowerPC cores, 3.2 GHz, VMX128 | 1 Pentium III-class, 733 MHz, SSE1, x87 |
| Memory         | 512 MB shared                    | 64 MB shared (128 MB on upgraded units) |
| GPU            | Xenos, unified shaders, EDRAM    | NV2A: vertex programs, register combiners |
| Retail picture | 1152x640, HDR                    | 640x480 (480p and 16:9 as Halo CE does) |

## What this repository already gives us

- **The port began 32-bit.** `port/build/toolchains/i686-*.cmake` and
  `port/probe/winprobe.sh` still link `i686-pc-windows-msvc`, the triple the
  Halo CE Xbox port uses. 64-bit is the add-on (`HALO3_64BIT`), and 1,833 of
  the retail layout checks are live only on 32-bit. Released builds are 64-bit
  only, so the 32-bit branches may need repair.
- **Memory** is one `XPhysicalAlloc(0x1a790000)` (423.6 MB) split into
  stages (`tu/blamlibxbox/physical_memory_map.cpp`): game state 16 MB
  (triple-buffered for the render thread), sound cache 8 MB, the map's tag
  data at the address it was built for (`tag_memory_base`, 0xBC..-0xBF..),
  and every byte left over for streamed resources.
- **Rendering** reaches the device through about 115 `D3DDevice_*` entry
  points (`port/sdk/d3d/null_device.cpp`). That is where an NV2A device goes,
  as `d3d8_nv2a.c` did for Halo CE. The 34,725 Xenos shader permutations
  cannot run on the NV2A, and particles, contrails, light volumes and water
  use memexport.
- **Assets** are converted at load (`port/sdk/kernel/map_swap.c`,
  `port/data/*_swap.cpp`, `texture_convert.cpp`). A 733 MHz console with
  64 MB cannot do that: converting has to happen offline.
- **Threads:** main, render, async I/O, audio. Havok runs single-threaded.

## The maps (measured from the retail disc)

| Map | File | Resident tags | Streamed resources |
|---|---|---|---|
| `mainmenu.map` | 52.7 MB | 6.1 MB | 44.2 MB |
| `riverworld.map` (Valhalla) | 104.1 MB | 17.7 MB | 84.4 MB |
| `shared.map` | 186.8 MB | none | 186.8 MB (shared by all) |
| other multiplayer maps | 79-124 MB | 14.2-19.3 MB | 63-104 MB |
| campaign levels | 136-484 MB | 14.4-52.6 MB | 120-428 MB (+ `campaign.map` 518 MB) |

`port/xbox/tools/map_sizes.py <iso>` prints this table;
`port/xbox/tools/iso_get.py` lists the disc or copies single files from the
ISO without extracting it.

## The 64 MB budget (first estimate)

| Item | Retail | Target |
|---|---|---|
| Kernel, nxdk, stacks | | ~3 MB |
| Code (XBE) | 6.6 MB PPC `.text` | ~6 MB, without Bink, voice chat, Guide, Live |
| Frame buffers, 640x480 | | ~3.5 MB |
| Game state | 16 MB | ~8 MB: rendering on the main thread drops the mirrors |
| Valhalla's tag data | 17.7 MB | ~8 MB: Xenos shaders, unused LODs and editor data stripped offline |
| Streamed textures, geometry, sound | 300+ MB | ~15 MB: Halo CE-size textures, Xbox ADPCM sound |
| Havok | 3.8 MB | ~1.5 MB |
| Sound cache | 8 MB | ~3 MB |

## Milestones

**M0, toolchain (done).** Docker in WSL:
`localhost/halo3-pc-build:debian11-llvm22` is upstream's pinned image
(`port/build/container/Containerfile`, LLVM 22.1.8), and
`localhost/halo3-xbox-build` adds nxdk at the Halo CE Xbox port's tested
commit with that port's pbkit, lwIP and USB patches, built `-O2`
(`port/xbox/container/`).

**M1 and M2 (a 32-bit PC build, an "Xbox profile" on the PC): skipped** at the
user's request. The game compiles for the console directly (all 1,096 units,
`port/build/toolchains/i686-xbox-nxdk.cmake`).

**Memory model (decided while building M4).** The console keeps the 360's
addresses: its pool is a contiguous block mapped with page tables of the
console layer's own at the top of the 360's window, where every map's tags
were prelinked (`port/xbox/include/xbox_memory.h`). Retail maps then load
as they are, with every absolute pointer inside them (Havok objects, shader
microcode) still right. The alternative, rebasing the tags offline
(`port/xbox/tools/h3x_convert.py`, verified to move every pointer the layouts
know), stays as the fallback for a kernel that uses that range: the layouts
type some pointers as plain integers.

**M3, the offline converter.** It reads the retail ISO and writes the
console's maps for `mainmenu`, `shared` and `riverworld`:
- tags pruned by cuts A-D (port/xbox/analysis/TAGS_AND_TEXTURES.md);
- Xenos shaders replaced by a small set of templates;
- textures as NV2A formats at Halo CE sizes;
- geometry as NV2A vertex formats, LODs trimmed;
- XMA sound transcoded to Xbox ADPCM;
- lighting baked to simple lightmaps or vertex colour;
- water as a scrolling surface;
- physics data trimmed.

The M2 build checks the output.

**M4, the console platform layer.** Upstream's `port/sdk` kernel, XAM, input
and audio pieces over nxdk, reusing the Halo CE Xbox port's layer: memory,
files from DVD with a hard-disk cache, a thread shim, USB pads, APU audio,
lwIP, video modes and a UDP log. Exit: the console boots to the main menu
with a null device and logs it.

**M5, the NV2A device.** The `D3DDevice_*` entry points over pbkit, after
Halo CE's `d3d8_nv2a.c`. A fixed set of NV2A vertex programs and combiner
setups covers the template families the menu and Valhalla use: UI and text,
opaque world, terrain blends, decals, CPU particles, sky, water and HUD.
Exit: the main menu drawn on the console.

**M6, Valhalla.** Playable on the console, then speed (Havok, AI, animation
and LOD budgets), sound and System Link.

## Testing

The user tests every build, on xemu (64 MB by default) and on a console. Each
build is packed as a disc image and handed over.
