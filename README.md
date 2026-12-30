# Halo 3 for the original Xbox

A port of retail **Halo 3** (Xbox 360, 2007) back to the **original Xbox** (2001). It is built from
[Aaron Summers' Halo 3 decompilation and PC port](https://github.com/summers-aaron/halo-3), with
[nxdk](https://github.com/XboxDev/nxdk) and no Microsoft XDK. The game's code is the decompiled game, compiled for
a 733 MHz Pentium III. The console layer and the NV2A renderer are new.

**No game data is in this repository.** You need your own retail Halo 3 disc. The tools here convert its maps
offline into something a console with 64 or 128 MB can load, and pack a disc image from your copy.

This is a work in progress. The builds are tested in [xemu](https://xemu.app) and on a real 128 MB console.

## Making a disc

Download the **disc converter** from the [releases](https://github.com/JackTulli/halo3-xbox/releases). It is a
program with a window: give it your Halo 3 for Xbox 360 disc image, choose your console (128 MB, or a stock
64 MB), and it converts every map and sound bank and writes a disc image for xemu (or to burn), a folder for the
console's hard disk, or both. It runs on 64-bit Windows from Windows 7 on (unzip, run `Halo3XboxConverter.exe`), Linux and macOS
(`python3 Halo3XboxConverter.py`). The whole game takes about half an hour on a fast PC (it converts several maps
at once) and a few hours on a slow one, and about 8 GB of free space (multiplayer alone: 3 GB). No game data comes with it.

<img src="port/xbox/converter/screenshot.png" alt="The disc converter's window" width="560">

[port/xbox/converter/README.md](port/xbox/converter/README.md) has the details. The sections under
[Building](#building) do the same by hand.

| | |
|---|---|
| ![Title menu](port/xbox/screenshots/title-menu.jpg) | ![Campaign lobby](port/xbox/screenshots/campaign-lobby.jpg) |
| Title menu | Campaign lobby: every level on the disc can be picked |
| ![Sierra 117](port/xbox/screenshots/sierra-117.jpg) | ![Crow's Nest](port/xbox/screenshots/crows-nest.jpg) |
| Sierra 117 | Crow's Nest |
| ![The Ark](port/xbox/screenshots/the-ark.jpg) | ![The Covenant](port/xbox/screenshots/the-covenant.jpg) |
| The Ark | The Covenant |
| ![The Epilogue: the ceremony](port/xbox/screenshots/epilogue-ceremony.jpg) | ![The Epilogue: Lord Hood](port/xbox/screenshots/epilogue.jpg) |
| The Epilogue: the ceremony | The Epilogue: Lord Hood |

The campaign on a stock 64 MB console:

| | |
|---|---|
| ![The Covenant at 64 MB](port/xbox/screenshots/64mb-the-covenant.jpg) | ![The Ark at 64 MB](port/xbox/screenshots/64mb-the-ark.jpg) |
| The Covenant | The Ark |
| ![Crow's Nest at 64 MB](port/xbox/screenshots/64mb-crows-nest.jpg) | ![Sierra 117 at 64 MB](port/xbox/screenshots/64mb-sierra-117.jpg) |
| Crow's Nest | Sierra 117 |

All pictures are from the emulator, at the 640x480 pixels a console draws.

## What works

- **128 MB consoles** (upgraded memory, or xemu set to 128 MB): the main menu, the multiplayer maps and every
  campaign level, from Arrival to the Epilogue. The campaign is CPU-bound, so the AI thinks less often than on the
  Xbox 360: every third tick near you and less often farther away (`HALO3_XBOX_AI_EVERY`, `_STEP`, `_MOST`,
  `_PERCEPTION` and `_LOD` in `halo3-xbox.txt` change it; `HALO3_XBOX_AI_LOD=0` gives every actor every tick), and
  what is far away moves in small steps. When the game is slow it eases further
  ([how](port/xbox/notes/MEMORY_AND_SPEED.md)).
- **Stock 64 MB consoles**: the main menu, the multiplayer maps with smaller textures, and every campaign level. A level's
  data is up to twice what the console holds, so the campaign is paged from the hard disk all the time: it runs slower
  than on 128 MB and stops for a moment where something new comes into view. A few features are cut to fit.
  [port/xbox/SMALL_CONSOLE.md](port/xbox/SMALL_CONSOLE.md) has the details. This build lives on the
  [`xbox-64mb`](https://github.com/JackTulli/halo3-xbox/tree/xbox-64mb) branch.
- **Rendering**: the renderer in [port/xbox/render](port/xbox/render) is an NV2A renderer fed from the game's own
  data. It uses baked lightmaps, simplified shaders, Halo CE-sized textures, particles, effects that light up what is
  around them, active camouflage, water, skies and their suns with lens flares, with the colours of every multiplayer map and campaign
  level fitted to the original's. Blended ground (sand into grass into rock) has a picture and a lit relief for each of
  its layers. Stencil shadows of people, weapons and vehicles are an option: Settings > Screen Settings > STENCIL SHADOWS, in the
  main menu and in the pause menu (off until you turn them on). It renders at 640x480 with 480p and 16:9, on 128 MB also at
  [1280x720](port/xbox/screenshots/valhalla-720p.jpg) (`HALO3_XBOX_720P=1`, with the component cable).
- **Controls**: all six button layouts and four stick layouts of Halo 3, with the bumpers on the WHITE (left) and BLACK
  (right) buttons, and Halo 2's four layouts with places for equipment and for a second weapon. They are under Settings >
  Game Controls, in the main menu and in the pause menu, and so is the field of view (60 to 110 degrees).
- **Memory and speed**: the program and its data are in memory only where something uses them, and campaign levels are
  paged from the hard disk. [port/xbox/notes/MEMORY_AND_SPEED.md](port/xbox/notes/MEMORY_AND_SPEED.md) describes how,
  and two options for the graphics chip's depth buffer that need trying on real consoles.
- **Sound**: XMA is transcoded offline into sound banks (`.h3s`) that the console streams.
- **Network**: System Link, also with the PC port on the same network. A SlopBox Live account screen opens with
  BACK+START. It is off unless `HALO3_LIVE_SERVER` names a server.
- **Saves**: profiles, settings and the campaign's checkpoints are kept on the console's hard disk: Resume Solo Game goes on
  from the last one, also after the console was off.

Multiplayer on a 128 MB console:

| | |
|---|---|
| ![Isolation](port/xbox/screenshots/isolation.jpg) | ![Sandtrap](port/xbox/screenshots/sandtrap.jpg) |
| Isolation | Sandtrap |
| ![High Ground](port/xbox/screenshots/high-ground.jpg) | ![Narrows](port/xbox/screenshots/narrows.jpg) |
| High Ground | Narrows |
| ![The Pit](port/xbox/screenshots/the-pit.jpg) | ![Construct](port/xbox/screenshots/construct.jpg) |
| The Pit | Construct |
| ![Snowbound](port/xbox/screenshots/snowbound.jpg) | ![Guardian](port/xbox/screenshots/guardian.jpg) |
| Snowbound | Guardian |

Multiplayer on a stock 64 MB console:

| | |
|---|---|
| ![Last Resort at 64 MB](port/xbox/screenshots/64mb-last-resort.jpg) | ![Snowbound at 64 MB](port/xbox/screenshots/64mb-snowbound.jpg) |
| Last Resort | Snowbound |

## The two machines

|                | Xbox 360 (Halo 3's target)       | Original Xbox (this port)                 |
|----------------|----------------------------------|-------------------------------------------|
| CPU            | 3 PowerPC cores, 3.2 GHz, VMX128 | 1 Pentium III-class core, 733 MHz, SSE1   |
| Memory         | 512 MB shared                    | 64 MB shared (128 MB on upgraded consoles) |
| GPU            | Xenos, unified shaders, EDRAM    | NV2A: vertex programs, register combiners |

The 34,725 Xenos shader permutations cannot run on the NV2A, so the renderer draws the game's meshes, terrain,
water, particles, skies and HUD with its own programs. Maps are too big to convert at load time on the console:
textures are cut down and re-tiled for the NV2A, sounds banked, geometry stripped and resources repacked offline.
The game pages its streamed resources in and out of a fixed block. [port/xbox/PLAN.md](port/xbox/PLAN.md) and
[port/xbox/RENDERER.md](port/xbox/RENDERER.md) describe the design.

## Building

You need Linux (or WSL2) with Docker, and the retail disc image (`.iso`). Extract `default.xex` from it into a
folder such as `~/halo3-disc`. Skies and blended ground are painted with
numpy and Pillow (`python3-numpy python3-pil`).

```bash
# 1. The upstream build image, then the Xbox image (nxdk pinned, with the Halo CE Xbox port's patches)
docker build -t localhost/halo3-pc-build:debian11-llvm22 -f port/build/container/Containerfile port/build/container
docker build -t localhost/halo3-xbox-build -f port/xbox/container/Containerfile port/xbox/container

# 2. default.pe from the disc's default.xex
docker run --rm -v "$PWD:/src" -v ~/halo3-disc:/retail -w /src localhost/halo3-xbox-build bash -c '
  odin build port/tools/xex2pe -out:/tmp/xex2pe -o:speed && /tmp/xex2pe /retail/default.xex /retail/default.pe'

# 3. Configure, build the libraries and link build-xbox/xbe/default.xbe
docker run --rm -v "$PWD:/src" -v ~/halo3-disc:/retail -w /src localhost/halo3-xbox-build bash -c '
  cmake -S port/build -B build-xbox -G Ninja --toolchain port/build/toolchains/i686-xbox-nxdk.cmake \
        -DCMAKE_BUILD_TYPE=Release -DHALO3_RETAIL_PE=/retail/default.pe &&
  ninja -C build-xbox halo3_game halo3_runtime halo3_sdk halo3_data halo3_xbox &&
  port/xbox/build/link-xbox.sh build-xbox /retail/default.pe'
```

### Converting maps

Copy the retail maps you want out of the disc image into a folder (`python3 port/xbox/tools/iso_get.py get
halo3.iso <folder> maps/010_jungle.map`, or any xISO tool). Then run the converter on each map, and the sound
banker on each map whose sounds you want. Both read `HALO3_DISC` for `default.xex`, which holds the maps'
checksum salt. For example, a campaign level for a 128 MB console, with the options the campaign discs use
([recipes.py](port/xbox/converter/recipes.py) has every map's):

```bash
cd port/xbox/tools
export HALO3_DISC=~/halo3-disc
R=~/halo3-maps        # the retail maps
python3 h3x_resources.py $R/010_jungle.map ../../../local/h3x/010_jungle.map --jobs 3 \
  --sound=none --ui-side=128 --ui-halve=1 --policy=bump=none \
  "--side=ui\halox\common\common_bitmaps\emblems=32" \
  "--side=ui\halox\start_menu\panes\common\start_menu_emblems_ui=32" \
  --drop-flocks "--drop=objects\characters\dervish\fp\*" \
  @look/b102/010_jungle.args @look/b105/rich.args @look/tier_a.args --geometry-strip all --geometry-light-words 1 --half-pairs none \
  --lightmap-exposure=camera --lightmap-k-scale=0.56 --sky-panorama=2048x256 --sky-eye=-9,175,5 \
  --sky-skip=skydome,sky_dome,fx_,lightning --drop-painted-skies --fp-budget=3 --policy=terrain=512
python3 h3x_sound.py $R/010_jungle.map ../../../local/h3x/010_jungle.h3s
```

[port/xbox/tools/H3X_RESOURCES.md](port/xbox/tools/H3X_RESOURCES.md) explains the converter and its checkers
(`h3x_verify.py`, `h3x_swapcheck.py`, `h3x_nativecheck.py`, `h3x_geometry_check.py`).
[port/xbox/tools/look](port/xbox/tools/look) has the option sets for the main menu, the multiplayer maps and the
campaign. A 64 MB console's multiplayer maps are converted with their own ([SMALL_CONSOLE.md](port/xbox/SMALL_CONSOLE.md)).

### Packing a disc

Run this inside the Xbox image, which has nxdk's `extract-xiso`:

```bash
python3 port/xbox/tools/xbox_disc.py --xbe build-xbox/xbe/default.xbe --retail halo3.iso --out halo3-xbox.iso \
  --replace maps/mainmenu.map=local/h3x/mainmenu.map     --replace maps/mainmenu.h3s=local/h3x/mainmenu.h3s \
  --replace maps/riverworld.map=local/h3x/riverworld.map --replace maps/riverworld.h3s=local/h3x/riverworld.h3s \
  --replace maps/010_jungle.map=local/h3x/010_jungle.map --replace maps/010_jungle.h3s=local/h3x/010_jungle.h3s
```

Each `--replace` puts a converted file on the disc in place of the retail one. A map outside the default list
(main menu, Valhalla) is added together with its `.mapinfo`. Everything else (`shared.map`, the fonts, the map
pictures) comes straight from your retail image. `--setting NAME=VALUE` writes console settings into the disc's
`halo3-xbox.txt` (for example `HALO3_XBOX_FPS_COUNTER=1`, `HALO3_XBOX_FOV=90`, `HALO3_XBOX_AI_THROTTLE=1`). A
`halo3.ini` beside `default.xbe` works too, as on the PC port. To run from the hard disk, copy the disc's files
to a folder such as `E:\Games\Halo3`.

## Credits

- [Aaron Summers](https://github.com/summers-aaron/halo-3): the decompilation and the PC port this is built on.
  The rest of this file is that project's README.
- [nxdk](https://github.com/XboxDev/nxdk) and pbkit: the original Xbox toolchain and GPU push buffer library.
- The console layer follows [halo-ce-universal](https://github.com/JackTulli/halo-ce-universal)'s port of Halo CE
  back to the Xbox.
- [JeBobs](https://github.com/JeBobs): active camouflage, emblems in their colours, the on-screen keyboard, saving the campaign
  and several other fixes of build 111, taken from [pull request 2](https://github.com/JackTulli/halo3-xbox/pull/2).
- [xemu](https://xemu.app): the emulator used for most of the testing.
- The UI lettering is the Ubuntu font, under the Ubuntu Font Licence
  ([port/xbox/render/UIFONT_LICENCE.txt](port/xbox/render/UIFONT_LICENCE.txt)).

Halo is a trademark of Microsoft. This project is not affiliated with or endorsed by Microsoft, Bungie or 343
Industries.

---

# Halo 3 PC Port

Native 64-bit (`x86_64`) PC port of retail **Halo 3 (Xbox 360, 2007)** built from a **100% byte-matching decompilation** of the original Xbox 360 retail image (`default.xex`, Title ID `4D5307E6`, SHA-256 `98743335129649210f5ef8b1c11b20e9d68beb441e563b7f7369842a5a140899`) and a clean-room implementation of the Xbox 360 runtime.

No Xbox 360 XDK, MCC files, or redistributed assets are required. Building and running requires only this repository and a retail Halo 3 Xbox 360 disc.

## Overview

- **Runtime:** Native 64-bit (`x86_64`) Linux and Windows executables (0 function stubs), clean-room Xbox 360 API layer (`port/sdk/xbox-api/`), VMX128-to-SSE2 intrinsics, Bink 1 playback, D3DX image encoding, and an in-game Xbox Guide (`Profiles`, `Achievements`, `Friends`, `Messages`, `Lobby Codes`, `Settings`).
- **Graphics:** Vulkan 1.3 renderer with ahead-of-time Xenos microcode-to-SPIR-V translation (`port/tools/xenos_spirv`, `port/tools/shaderpack`), `VK_EXT_graphics_pipeline_library`, persistent pipeline caches, texture memexport (1080p Theater screenshots), high-resolution UI typography (`HD Text`), shadow resolution up to 2048, draw distance up to 4x, and anisotropic filtering up to 16x.
- **Assets & DLC:** Load-time conversion of unmodified retail `.map` files and STFS (`LIVE`/`PIRS`/`CON`) DLC packages (big-endian byte-swapping, vertex/index unpacking, Xenos texture untiling and transcoding).
- **Audio & Voice:** XMA2 software decoder, XAudio voice/submix mixer, I3DL2 reverb, Waves Q10 EQs, L360 master limiter (stereo or 5.1), and XHV microphone voice chat.
- **PC & Multiplayer:** Frame interpolation up to 240+ Hz or uncapped, arbitrary resolutions up to 4K and ultrawide (`2560x1080`, `3440x1440`, `3840x2160`), raw mouse-look and rebindable keyboard/mouse, 1-4P gamepad with rumble, 1-4P local split-screen, 4-player local/LAN Campaign co-op, System Link LAN over UDP, and online multiplayer via **SlopBoxLive** (or a self-hosted Live server) with NAT hole-punching and UDP relay fallback.

## Prebuilt Releases

Packages are published on the [Releases](https://github.com/summers-aaron/halo-3/releases) page.

### Windows (`x86_64`)
- **Installer:** `Halo3-Setup.exe` (per-user install, Start Menu and Desktop shortcuts).
- **Portable:** Extract `Halo3-Windows-Portable.zip` and run `Halo3.exe`.

On first launch, select your retail Halo 3 Xbox 360 `.iso` or extracted disc folder. The launcher extracts the disc, compiles the local Vulkan 1.3 shader pack into `%LOCALAPPDATA%\halo3`, and boots the game.

### Linux (`x86_64`)
Pure 64-bit (`GLIBC_2.31+`). No 32-bit or multilib packages required.

- **AppImage:**
  ```bash
  chmod +x Halo3-x86_64.AppImage
  ./Halo3-x86_64.AppImage [/path/to/Halo3.iso]
  ```
- **Flatpak:**
  ```bash
  flatpak install --user Halo3-x86_64.flatpak
  flatpak run io.github.summers_aaron.Halo3
  ```

First launch extracts the ISO (raw XISO, XGD2/Redump, or XGD3), unpacks `default.xex`, compiles shaders into `~/.local/share/halo3`, and boots the game.

## Building from Source

### Retail Disc Layout
Provide an extracted retail Halo 3 Xbox 360 disc (Title ID `4D5307E6`):

```text
halo3-disc/
├── default.xex
├── maps/
│   ├── mainmenu.map
│   ├── shared.map
│   ├── campaign.map
│   └── *.map
└── bink/
```

No copyrighted assets, maps, shaders, or binaries are included in this repository.

### Container Build (Recommended)
Builds Linux `x86_64`, Windows `x86_64`, and release packages (`build-pc/dist/`) inside a pinned Debian 11 + LLVM 22 + MinGW-w64 + Odin image (`podman` or `docker`):

```bash
HALO3_DISC=/path/to/halo3-disc ./port/build/container/build.sh linux
HALO3_DISC=/path/to/halo3-disc ./port/build/container/build.sh windows
HALO3_DISC=/path/to/halo3-disc ./port/build/container/build.sh release
```

Individual package targets: `appimage`, `flatpak`, `windows-exe`, `windows-zip`.

## Configuration & Launch Options

Settings are persisted in `halo3.ini` and editable in-game via **Xbox Guide -> Settings**. Any option can be overridden per launch via CLI flags or `HALO3_*` environment variables.

| Flag | Environment Variable | Description |
|---|---|---|
| `--iso PATH` | | Retail Halo 3 Xbox 360 `.iso` (XGD2/Redump/raw XISO) |
| `--disc PATH` | `HALO3_DISC` | Extracted Halo 3 disc directory |
| `--dlc PATH` | `HALO3_DLC` | STFS DLC map pack directory (default: `<data>/dlc`) |
| `--data PATH` | `HALO3_DATA` | Saves, profiles, caches, and pipeline cache directory |
| `--config PATH` | `HALO3_CONFIG` | Path to `halo3.ini` |
| `--shader-pack PATH` | `HALO3_SHADER_PACK` | Path to compiled shader pack |
| `--res WxH` | `HALO3_RES` | Output resolution (e.g. `1920x1080`, `3440x1440`, `3840x2160`) |
| `--window-mode MODE` | `HALO3_WINDOW_MODE` | `windowed`, `borderless`, or `fullscreen` |
| `--scale 1\|2\|3` | `HALO3_RES_SCALE` | Internal EDRAM scale when `resolution = native` (`1`=720p, `2`=1440p, `3`=4K) |
| `--fps N` | `HALO3_FPS` | Frame cap (`30`, `60`, `120`, `240`, or `0` uncapped) |
| `--interpolate 0\|1` | `HALO3_INTERPOLATE` | High-Hz frame interpolation (default: `1`) |
| `--vsync 0\|1` | `HALO3_VSYNC` | `auto`, `1`, or `0` |
| `--gamma N` | `HALO3_DISPLAY_GAMMA` | Gamma curve (`1`=TV, `2`=sRGB, `3`=power, `0`=linear) |
| `--gpu N` | `HALO3_VULKAN_DEVICE` | Vulkan GPU device index |
| `--raw-mouse` | `HALO3_RAW_MOUSE=1` | Raw mouse-look |
| `--mouse-capture` | `HALO3_MOUSE_CAPTURE=1` | Lock cursor to window |
| `--mouse-sens F` | `HALO3_MOUSE_SENS` | Mouse sensitivity multiplier (default: `1.0`) |
| `--players 1..4` | `HALO3_LOCAL_PLAYERS` | Local split-screen players (default: `1`) |
| `--guests 0..3` | `HALO3_LOCAL_GUESTS` | Local guest players |
| `--coop-4p` | `HALO3_COOP_4P=1` | Enable 4-player local/LAN Campaign co-op |
| `--gamertag NAME` | `HALO3_GAMERTAG` | Player gamertag (max 15 chars) |
| `--audio-backend NAME` | `HALO3_AUDIO_BACKEND` | `auto`, `pulse`, `alsa`, `pipe`, `winmm`, or `null` |
| `--audio-channels 2\|6` | `HALO3_AUDIO_CHANNELS` | Stereo (`2`) or 5.1 surround (`6`) |
| `--no-audio` | `HALO3_NO_AUDIO=1` | Disable audio output |
| `--voice` / `--no-voice` | `HALO3_VOICE=1\|0` | Toggle XHV microphone voice chat |
| `--lan` | `HALO3_LAN=1` | Enable System Link LAN over UDP |
| `--lan-port N` | `HALO3_LAN_PORT` | System Link UDP port (default: `3074`) |
| `--lan-addr IP` | `HALO3_LAN_ADDRESS` | System Link bind address |
| `--lan-slots N` | `HALO3_LAN_SLOTS` | Multi-instance LAN slot count |
| `--lan-peer IP[:PORT]` | `HALO3_LAN_PEER` | Direct System Link peer(s) |
| `--live URL` | `HALO3_LIVE_SERVER` | Live server URL (e.g. `https://slopboxlive.com`) |
| `--live-account PATH` | `HALO3_LIVE_ACCOUNT` | Live account token JSON path |
| `--map NAME` | `HALO3_PROBE_MAP` | Boot directly into a map (e.g. `010_jungle`) |
| `--frame-stats N` | `HALO3_FRAME_STATS` | Log frame timing every `N` frames |
| `--version` | | Print release version and shader ABI |

## Directory Layout

```text
halo-3/
├── tu/                       # Decompiled Halo 3 C++ translation units
├── include/                  # Game C++ headers
├── metadata/                 # Link-time symbol and data-owner tables
└── port/
    ├── build/                # CMake build, toolchains, link scripts, container build
    ├── probe/                # PC port unit/header overrides, retail data fillers, extras
    ├── sdk/                  # Clean-room Xbox 360 runtime (Vulkan 1.3, audio, networking, Guide)
    ├── data/                 # Load-time .map byte-swapper and Xenos texture converter
    ├── shaders/              # Shader pack loader and clean-room HLSL sources
    ├── packaging/            # Linux/Windows GUI launchers, AppImage, Flatpak, NSIS installer
    └── tools/                # Build/asset tools (xiso, xex2pe, shaderpack, xenos_spirv, stubgen, datagen)
```

## Troubleshooting

- **Vulkan initialization failure on Linux:** Verify 64-bit Vulkan loader and GPU ICD packages (`mesa-vulkan-drivers` or `nvidia-vulkan-icd`) are installed.
- **User data location:** Saves, profiles, `halo3.ini`, `dlc/`, and caches are stored in `%LOCALAPPDATA%\halo3` (Windows) or `$XDG_DATA_HOME/halo3` / `~/.local/share/halo3` (Linux). Override with `--data` or `HALO3_DATA`.
- **Incremental rebuilds:** Re-run `HALO3_DISC=/path/to/halo3-disc ./port/build/container/build.sh release` (or `linux` / `windows`). Pass `CLEAN=1` for a full rebuild.
