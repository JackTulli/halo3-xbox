# Halo 3 PC Port

Native 64-bit port of **Halo 3** for Linux, Windows, and Android, compiled directly from C++ game source with a clean-room Xbox 360 SDK replacement, load-time retail `.map` conversion, and Vulkan 1.3 / Direct3D 12 renderers.

No proprietary game assets or Microsoft XDK files are included. Supply your own retail Xbox 360 Halo 3 disc as an ISO or extracted folder containing `default.xex` and `maps/`, plus an optional **Halo 3: ODST Disc 2** ISO for all 13 multiplayer DLC maps.

## Highlights

- **Platforms:** Linux x86-64 AppImage/Flatpak/tarball, Windows x86-64 installer/portable ZIP, Android ARM64 APK, and macOS Apple Silicon cross-build support.
- **Graphics:** Native Vulkan 1.3 and Direct3D 12 on Windows, render resolution up to 4K and ultrawide, draw distance, shadow resolution, anisotropic filtering, and HD Assets with 4K UI fonts, menu logos, and lobby map banners.
- **Dual shader packs:** Switch live in Settings or with `F10`.
  - **Performance Shaders:** Clean-room 38-map pack in `port/shaders/cleanroom/` with GPU water tessellation, runtime alpha-test specialization, and integrated/mobile GPU compatibility.
  - **Original Shaders:** Ahead-of-time Xenos microcode translator in `port/tools/xenos_spirv` targeting SPIR-V ABI 5/6 and DXIL, built from your retail disc.
- **High frame rate:** 30, 60, 120, 144, 240 FPS, or uncapped rendering with bit-exact 30 Hz simulation and 240 Hz Saved Film determinism.
- **Controls and split-screen:** Raw mouse input, MCC Modern and Classic presets, full keyboard/mouse rebinding across gameplay, vehicles, Forge, Theater, and menus, plus 1-4 player local split-screen and controllers.
- **Multiplayer and media:** System Link over UDP, SlopBox Live, voice chat, Theater films/clips/screenshots, Bink video, and XMA2 audio.

## Install & Play

### RecompLauncher

Install **Halo 3 PC Port** in RecompLauncher. Open Easy Setup, select your retail Halo 3 ISO or extracted disc folder, optionally add your Halo 3: ODST Disc 2 ISO, select **Set Up**, then **Play**. Keep an extracted disc folder on disk.

### Linux

Download from the [releases page](https://github.com/summers-aaron/halo-3/releases) or run the user installer:

```bash
curl -fLO https://github.com/summers-aaron/halo-3/releases/latest/download/install-linux.sh && bash install-linux.sh
```

From a local checkout, run `bash port/packaging/install-linux.sh`.

| Flag | Effect |
|---|---|
| `--from-file ./Halo3-x86_64.AppImage` | Offline install |
| `--version TAG` | Install a specific release |
| `--uninstall` | Remove installation while keeping disc files, saves, profiles, shaders, and settings |

Other Linux packages:
- **AppImage:** `chmod +x Halo3-x86_64.AppImage && ./Halo3-x86_64.AppImage`, or prefix with `APPIMAGE_EXTRACT_AND_RUN=1` if FUSE is unavailable.
- **Flatpak:** `flatpak install --user ./Halo3-x86_64.flatpak`, then launch **Halo 3** from Applications.
- **Tarball:** Extract `Halo3-*-Linux-x86_64.tar.gz` and run the launcher inside.

### Windows

Download `Halo3-Setup.exe` or `Halo3-Windows-Portable.zip` from the [releases page](https://github.com/summers-aaron/halo-3/releases), run `Halo3.exe`, and point Easy Setup at your retail Halo 3 ISO or extracted disc folder.

### Android

Download `Halo3-Android-arm64.apk` from the [releases page](https://github.com/summers-aaron/halo-3/releases), install it, and import your retail disc in the setup screen.

## Configuration & Controls

Settings save automatically to `halo3.ini` under `~/.config/halo3/` on Linux, `%APPDATA%\Halo3\` on Windows, or beside the executable in portable mode. Open **Start Menu > Settings** in-game with `F1` in menus, `Esc` in play, or `Home` / `` ` `` for the Guide.

Common CLI flags (pass `--help` for all options):

| Flag | Description |
|---|---|
| `--iso PATH` / `--disc PATH` | Retail `.iso` or extracted disc directory (`HALO3_DISC`) |
| `--data PATH` | Saves, profiles, `dlc/`, and caches (`~/.local/share/halo3` or `%LOCALAPPDATA%\halo3`) |
| `--res WxH` | Render resolution |
| `--window-mode MODE` | `windowed`, `borderless`, or `fullscreen` |
| `--fps N` | Frame rate cap |
| `--players 1..4` / `--coop-4p` | Local split-screen and 4-player Campaign co-op |
| `--live URL` / `--lan` | Online server URL or System Link LAN |

## Building from Source

### Container Build

The pinned container build uses `podman` or `docker` with Debian 11 glibc 2.31, LLVM/Clang/LLD 22, MinGW-w64, Odin, AppImage, Flatpak, and NSIS:

```bash
# Playable 0-stub 64-bit binaries
HALO3_DISC=/path/to/halo3-disc ./port/build/container/build.sh linux      # build-pc/lin64/probe/halo3_probe
HALO3_DISC=/path/to/halo3-disc ./port/build/container/build.sh windows    # build-pc/win64/probe/halo3_probe.exe

# Release packages under build-pc/dist/
HALO3_DISC=/path/to/halo3-disc ./port/build/container/build.sh appimage
HALO3_DISC=/path/to/halo3-disc ./port/build/container/build.sh flatpak
HALO3_DISC=/path/to/halo3-disc ./port/build/container/build.sh windows-exe
HALO3_DISC=/path/to/halo3-disc ./port/build/container/build.sh windows-zip
HALO3_DISC=/path/to/halo3-disc ./port/build/container/build.sh release    # all desktop packages
```

Pass `CLEAN=1` for a fresh rebuild. Run Linux and Windows container builds sequentially, not concurrently.

### Native Build & Shader Packs

Native Linux builds require `clang`, `lld`, `cmake`, `ninja`, `odin`, `gawk`, Python 3.9+ with `Pillow` and `fontTools`, `inkscape`, and `mingw-w64` for Windows cross-builds:

```bash
# Linux 64-bit binary -> tmp/probe64/halo3_probe
cmake -S port/build -B build-pc/lin64 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=port/build/toolchains/x86_64-linux-gnu.cmake \
  -DHALO3_RETAIL_PE=/path/to/default.pe
ninja -C build-pc/lin64
bash port/probe/probe64.sh

# Windows 64-bit binary -> build-pc/win64/probe/halo3_probe.exe
cmake -S port/build -B build-pc/win64 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=port/build/toolchains/x86_64-windows-msvc.cmake \
  -DHALO3_RETAIL_PE=/path/to/default.pe
ninja -C build-pc/win64
bash port/probe/winprobe.sh

# Shader packs from your retail disc
odin build port/tools/shaderpack -o:speed -out:build-pc/shaderpack
build-pc/shaderpack --xenos --xenos-abi 5 --all --executable /path/to/default.pe \
  --maps-dir /path/to/maps --out halo3_shaders_xenos.pack
build-pc/shaderpack --cleanroom --all --executable /path/to/default.pe \
  --maps-dir /path/to/maps --out halo3_shaders_performance.pack
```

Android and macOS cross-toolchains live in `port/build/toolchains/` with packaging scripts in `port/packaging/android/` and `port/packaging/macos/`.

## Repository Layout

| Path | Description |
|---|---|
| `tu/` | Halo 3 C++ game source |
| `include/` | Shared engine headers |
| `port/sdk/` | Clean-room Xbox 360 SDK replacement: Vulkan/D3D12/Metal, audio, Bink, input, kernel, networking, VMX, XAM, XHV |
| `port/data/` | Load-time `.map` endian swapper, texture untiler/transcoder, and HD fonts |
| `port/shaders/` | Shader pack loader, Xenos SPIR-V ABI header, and Performance HLSL |
| `port/build/` | CMake/Ninja build, cross-toolchains, stage-1 linker, and container build script |
| `port/probe/` | Playable 0-stub linkers and PC title hooks |
| `port/packaging/` | Desktop launchers, AppImage/Flatpak/NSIS packaging, Android APK, and macOS bundle scripts |
| `port/tools/` | Build and packaging tools: `shaderpack`, `xenos_spirv`, `xex2pe`, `xiso`, `extract-odst-dlc`, `stubgen`, `datagen`, `png2ico` |
| `metadata/` | Retail symbol and data-owner tables used by CMake and the stage-1 linker |
| `recomplauncher.json` | RecompLauncher integration manifest |

## Origin

This codebase began as a 100% byte-matching decompilation of retail Xbox 360 **Halo 3** (`4D5307E6`, 17,945 functions across 1,095 translation units, 0 post-header byte differences against retail `default.pe`). Active development is now exclusively on the multi-platform native port.
