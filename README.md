# Halo 3 PC Port

Native 64-bit (`x86_64`) PC port of retail **Halo 3 (2007)** built from a 100% byte-matching decompilation of the original retail image (`default.xex`, Title ID `4D5307E6`).

No SDKs, MCC files, or redistributed assets are required — building and running requires only this repository and your own retail Halo 3 Xbox 360 disc.

## Highlights

- **Native 64-Bit PC Runtime:** Pure `x86_64` Linux (Wayland/X11, `GLIBC 2.31+`) and Windows executables with zero function stubs and zero third-party DLL dependencies.
- **Vulkan 1.3 Renderer:** Ahead-of-time shader compilation (`xenos_spirv` / `shaderpack`), `VK_EXT_graphics_pipeline_library`, persistent pipeline caches, 4K & ultrawide resolutions, up to 240+ Hz / uncapped frame interpolation, Cleanroom HD Fonts, shadows up to 2048, draw distance up to 4×, and 16× anisotropic filtering.
- **Native PC Settings & Input:** PC settings integrated directly into the in-game Start Menu (`F1` / Start → Settings), full rebindable keyboard & mouse with dynamic KBM prompts and raw mouse-look, plus 1–4P gamepad with rumble.
- **Audio & Voice:** Native WASAPI (Windows) and PulseAudio/ALSA (Linux) stereo/5.1 output, XMA2 decoding, reverb/EQ/limiter DSP, and microphone voice chat.
- **Co-op & Multiplayer:** 1–4P local split-screen, 4P Campaign co-op, System Link LAN over UDP, and online multiplayer via **SlopBoxLive** (or a self-hosted server) with NAT hole-punching, UDP relay fallback, and host migration.
- **Retail Assets & DLC:** Load-time conversion of unmodified retail `.map` files and STFS DLC packages.

## Prebuilt Releases

Download from [Releases](https://github.com/summers-aaron/halo-3/releases):

- **Windows (`x86_64`):** `Halo3-Setup.exe` (per-user installer) or `Halo3-Windows-Portable.zip` (extract and run `Halo3.exe`).
- **Linux (`x86_64`):**
  ```bash
  # AppImage
  chmod +x Halo3-x86_64.AppImage
  ./Halo3-x86_64.AppImage [/path/to/Halo3.iso]

  # Flatpak
  flatpak install --user Halo3-x86_64.flatpak
  flatpak run io.github.summers_aaron.Halo3
  ```

On first launch, point the launcher at your retail Halo 3 `.iso` (XGD2/Redump, XGD3, or raw XISO) or extracted disc folder. It unpacks the disc, builds the local Vulkan shader pack, and boots the game.

## Building from Source

Provide an extracted retail Halo 3 disc (`default.xex`, `maps/`, `bink/`). No copyrighted assets, maps, shaders, or binaries are stored in this repository.

Build inside the pinned container image (Debian 11 + LLVM 22 + MinGW-w64 + Odin) using `podman` or `docker`:

```bash
HALO3_DISC=/path/to/halo3-disc ./port/build/container/build.sh linux
HALO3_DISC=/path/to/halo3-disc ./port/build/container/build.sh windows
HALO3_DISC=/path/to/halo3-disc ./port/build/container/build.sh release
```

Individual package targets: `appimage`, `flatpak`, `windows-exe`, `windows-zip`. Pass `CLEAN=1` for a full rebuild.

## Configuration

Settings are saved in `halo3.ini` and editable in-game under **Start Menu → Settings** (or the in-game Guide). Common launch flags (run with `--help` for the full list):

- `--iso PATH` / `--disc PATH` — Retail `.iso` or extracted disc directory (`HALO3_DISC`)
- `--data PATH` — Saves, profiles, `dlc/`, and caches (`%LOCALAPPDATA%\halo3` on Windows, `~/.local/share/halo3` on Linux)
- `--res WxH` / `--window-mode windowed|borderless|fullscreen` / `--fps N`
- `--players 1..4` / `--coop-4p` — Local split-screen and 4-player Campaign co-op
- `--live URL` / `--lan` — Online server URL or System Link LAN

## Repository Layout

```text
halo-3/
├── tu/               # Decompiled Halo 3 C++ translation units
├── include/          # Game C++ headers
├── metadata/         # Link-time symbol and data-owner tables
└── port/
    ├── build/        # CMake build, toolchains, link scripts, container build
    ├── probe/        # PC port runtime hooks and UI/input extensions
    ├── sdk/          # Native PC platform layer (Vulkan 1.3, audio, input, networking, Guide)
    ├── data/         # Load-time .map byte-swapper, texture converter, cleanroom HD fonts
    ├── shaders/      # Shader pack loader and HLSL sources
    ├── packaging/    # Linux/Windows GUI launchers, AppImage, Flatpak, NSIS installer
    └── tools/        # Build and asset tools (xiso, xex2pe, shaderpack, xenos_spirv, stubgen, datagen)
```
