# The disc converter

A program with a window that turns **your own** Halo 3 for Xbox 360 into a disc for the original Xbox. It
converts every map and sound bank the way the tested discs were made, adds the console program, and writes a
disc image (`.iso`), a folder for the console's hard disk, or both.

No game data comes with the converter. It reads everything from your copy of Halo 3.

![The converter's window](screenshot.png)

## What you need

- **Halo 3 for Xbox 360**: a disc image (`.iso`) of your disc, or a folder with the disc's files
  (`default.xex` and the `maps` folder).
- **A 64-bit PC** with Windows 7, 8, 10 or 11, Linux, or a Mac. Windows 7 needs Service Pack 1 and Microsoft's update
  KB2533623 (or KB3063858, which replaced it); one that was kept up to date has both. 4 GB of memory make one map at a
  time; each further one takes 1 to 3 GB more.
- **Free disk space**: about 8 GB for the whole game as a disc image (11 GB with the hard-disk folder as
  well), or 3 GB for a multiplayer disc. Many maps at once need more: about 12 GB with eight. The converter says how much
  it needs before it starts.
- **Time**: a little under two hours for the whole game on a laptop with two cores (a Core i7-7500U; worked out from the maps
  timed on it), about 20 minutes for multiplayer only. A PC with more cores makes more maps at once: eight cores and 16 GB of
  memory should need about half an hour.
  You can use the PC meanwhile. If you stop it, the maps already converted are kept, and the next run goes on
  from there.

## Running it

**Windows**: unzip `Halo3XboxConverter-<version>-windows.zip` anywhere and run `Halo3XboxConverter.exe`. The
program is not signed, so Windows may say it "protected your PC": click **More info**, then **Run anyway**.

**Linux and macOS**: unzip `Halo3XboxConverter-<version>-linux-macos.zip` and run

```sh
python3 Halo3XboxConverter.py
```

It needs Python 3.8 or newer with Tk (Debian and Ubuntu: `sudo apt install python3-tk`; macOS: the python.org
installer has it). For the campaign and for every multiplayer map but Construct it also needs numpy and Pillow, which paint
the skies and the ground (Debian and Ubuntu: `sudo apt install python3-numpy python3-pil`; elsewhere `python3 -m pip
install numpy pillow`). The two small native libraries come built for Linux. On macOS the converter builds them the first time with the Xcode command line tools (`xcode-select --install`).

## In the window

1. **Your Halo 3 for Xbox 360**: choose the disc image (or drop it on the window), or the folder of its files.
   The line under it says whether all 23 maps were found.
2. **Your console**:
   - **128 MB**: campaign and multiplayer. This is for consoles with upgraded memory, or for xemu set to 128 MB
     (xemu: Machine, Settings, System, Memory 128 MiB).
   - **64 MB**: a console as it came from the shop. Multiplayer with smaller textures and, since 1.13.0, the whole
     campaign: its levels are paged from the hard disk all the time, so they run slower than on 128 MB and stop for a
     moment where something new comes into view. The campaign needs about 220 MB free on the console's hard disk (drives E:
     and Z:) while it runs: 76 MB on E:, the rest on Z:, or on E: as well when Z: is full.
   - **Processor**: keep **733 MHz** unless your console has a CPU upgrade. Then choose its speed, so that the
     game's clock runs at the right rate.
   - **Campaign** and **Multiplayer**: leave one out to make a smaller disc in less time.
   - **720p picture** (128 MB only, off by default): 1280x720 instead of 640x480, at a lower frame rate. The console
     needs the component cable (High Definition AV Pack), an NTSC video region and 720p turned on in its dashboard;
     without one of them the game stays at 480p. In a few areas of the campaign some surfaces are plain grey at 720p,
     because the larger picture leaves less memory for textures. To change it later, edit `HALO3_XBOX_720P` in
     `halo3-xbox.txt` beside `default.xbe`, or make the disc again (minutes, with the same work folder).
3. **Where it goes**:
   - **Disc image**: an `.iso` for xemu, or to burn to a DVD.
   - **Folder for the console's hard disk**: copy it to the console by FTP (for example to `E:\Games\Halo 3`)
     and start `default.xbe` from your dashboard.
   - **Maps at once**: leave it on Automatic. Since 1.16.0 the converter makes several maps side by side: one for every two
     processors, or three for every four cores where a core has one thread, as far as the free memory and disk space go.
     A smaller number leaves more of the PC for other things.
   - **Work folder**: the converted maps are kept here, so a second disc (the other output, or after a stop)
     takes minutes, not hours.

Then click **Convert**. **Show the log** shows what is happening, and each map's full log is in the work folder's
`logs` folder.

## Command line

The same converter without the window:

```sh
python3 Halo3XboxConverter.py --cli halo3.iso --iso "Halo 3 Xbox.iso" --console 128
Halo3XboxConverter.exe --cli halo3.iso --folder "Halo 3 Xbox" --console 64 --log convert.log
```

Options: `--console 128|64`, `--cpu 733|933|1100|1400`, `--720p`, `--iso FILE`, `--folder DIR`, `--work DIR`,
`--no-campaign`, `--no-multiplayer`, `--at-once N` (maps converted at once), `--jobs N` (processes for each map's
own pools; default: the processors shared between the maps),
`--discard-work` (delete the work folder at the end). The Windows program has no console, so give it `--log`
to see its messages.

## How it works

Several maps are made at once ([lanes.py](lanes.py)), the longest first, each with its sound bank made beside it. Inside a map
its textures, skies, lightmaps, animations and pages go to a pool of processes ([h3x_many.py](../tools/h3x_many.py)). A map that
fails beside others gets a second try by itself, in case the memory or the disk was full. The tools run at a lower priority than
your other programs. How many maps and processes there are changes nothing in the maps.

The slowest work, unpacking and packing the textures' blocks, is done many blocks at a time with numpy
([h3x_fast.py](../tools/h3x_fast.py)), with the same bytes as the plain Python it stands for:
[h3x_fastcheck.py](../tools/h3x_fastcheck.py) compares the two, and `H3X_PLAIN=1` in the environment keeps the plain code.

For each map the converter runs the repository's own tools with the options the tested discs were made with
([recipes.py](recipes.py)):

- [h3x_resources.py](../tools/h3x_resources.py) cuts the textures down and re-tiles them for the NV2A, strips
  geometry, re-bakes the lightmaps and repacks the map's resources. On High Ground it also takes the colour and
  detail maps the Xbox 360 stores in linear light to the display's terms, as the console draws every texture
  (`--linear-colours display`, [h3x_display.py](../tools/h3x_display.py)); Guardian's lightmap rolls off where it is
  brightest instead of clipping (`--lightmap-shoulder`). The option sets are in
  [port/xbox/tools/look](../tools/look). A 64 MB console's maps are made by
  [port/xbox/tools64](../tools64), the copy of the tools they were made and tested with, which also cuts objects
  out and trims the tag section (1.0.0 ran the 64 MB recipes with `tools/` and stopped at Valhalla). Since 1.5.0
  the 64 MB maps have the 128 MB game's look (lightmap exposure, Guardian's and High Ground's own), and the sheen
  masks only where they fit (Guardian, Epitaph). Since 1.6.0 they have dual wielding again (its animations page
  from the hard disk like the rest) and the crosshairs at the 128 MB game's sizes; Last Resort's decorators, which
  the 64 MB disc never draws, keep their tags but no data.
- The campaign's people since 1.15.0: [h3x_people.py](../tools/h3x_people.py) lights the relief maps of faces, uniforms and
  armour into their pictures (`--people-relief`), with the colour under the skin and its shine, since the console draws a
  person with one picture; and it gives Sergeant Johnson's head and cap four triangles for one on a curved surface
  (`--people-smooth`). The lists are in [look/b110](../tools/look/b110).
- The campaign levels have the original's colours since 1.10.0 (the Epilogue since 1.13.0): the baked light at the exposure the
  camera has in each part of the level, the colour maps in the display's terms, and their skies.
  [h3x_sky.py](../tools/h3x_sky.py) has [h3x_skybake.py](../tools/h3x_skybake.py) paint each sky's own model (clouds,
  mountains, rings) into one picture as seen from the level, and leaves the model out of the map.
- Each multiplayer map then raises some textures into the memory its smaller animations leave: the guns players
  start with, the arms and the Spartan first, then the level's own (`look/raises`, chosen for each map and console
  by what was left; on 64 MB only Construct, Guardian and Epitaph have room since the crosshairs and dual wielding).
- The campaign's people, vehicles, weapons and props have sharper textures since 1.13.0 (`look/b105`): each level's as
  sharp as the memory its largest area leaves on a 128 MB console. A 64 MB console draws from copies of them on the hard
  disk, so its levels have the same textures.
- [h3x_animpack.py](../tools/h3x_animpack.py) packs the map's animations smaller: multiplayer maps within 2 degrees
  and 10 mm of the original at every frame, first-person animations within a quarter of that (0.5 degree, 2.5 mm)
  (codec 10), the campaign and the main menu without loss (codec 9). On a 64 MB console the campaign's are packed closer
  too: within 2 degrees, cutscenes and first-person ones within 0.5. Its arithmetic is plain Python, float32 step by
  step, so every computer writes the same bytes; the long cutscenes are worked out by the native library, which gives the
  same bytes faster.
- [h3x_plants.py](../tools/h3x_plants.py) thins out the small plants, pebbles and litter: one in four stays on a 128 MB
  disc and fades at 0.6 of its distance, none on a 64 MB disc, whose program never drew them. Trees and the big bushes
  stay as they are, and so does the grass behind the main menu. On Guardian the plants were four of every five things the
  console drew ([more](../notes/MEMORY_AND_SPEED.md)).
- Since 1.12.0 the multiplayer maps leave out what no match can bring up, and on 64 MB, which has no Forge, what only Forge
  could place ([h3x_objcut.py](../tools/h3x_objcut.py), `look/unused104.args`, `look/b104`, `look/mb64`). Narrows keeps no
  vehicle, Isolation only those it places. The room went to the vehicles, the Warthog and the Mongoose first.
- [h3x_paint.py](../tools/h3x_paint.py) gives the Wraith a colour. Its own is black: on the Xbox 360 all of it is reflection,
  which this renderer does not draw on vehicles. In a work folder of 1.11.0 the five campaign levels with a Wraith are kept
  and only this step is done.
- [h3x_ground.py](../tools/h3x_ground.py) makes the blended grounds (sand into grass into rock) layer by layer: a tile for
  each layer from its own detail maps with its bump maps' relief lit into it, a picture of the ground's colours, and the
  weights the layers are mixed by. The recipes are the `ground_*.json` beside it: the multiplayer maps' written by hand, the
  campaign levels' worked out by [h3x_groundplan.py](../tools/h3x_groundplan.py) from their own materials (1.14.0).
- [h3x_meters.py](../tools/h3x_meters.py) puts the HUD's round counters in: the pictures of the rounds left in a magazine,
  exact to the texel, with a table that says in which order they go out. A finished map of 1.13.0 is kept and only this
  step is done, where nothing else of it changed (1.14.0).
- [h3x_masks.py](../tools/h3x_masks.py) halves the base textures whose fourth channel only says how strongly a surface
  shines: the campaign of a 64 MB console, and Tsavo Highway for 128 MB. The shine is then even over the surface (1.14.0).
- [h3x_far.py](../tools/h3x_far.py) takes contrast out of the ground's repeating pictures where they are far away, so that the
  same spot does not come back in rows on a distant hill (1.14.0).
- [h3x_sound.py](../tools/h3x_sound.py) transcodes the map's sounds into a bank the console streams.
- The checksum salt the converted maps need is read from your disc's `default.xex`
  ([xex_salt.py](xex_salt.py)).

The disc is your disc's `shared.map`, fonts, map pictures and map information, the converted maps and banks,
`default.xbe` (the console program for your choice of memory and processor, with Halo 3's title ID 4D5307E6 in its
certificate, as [xbe_flags.py](../tools/xbe_flags.py) writes it at link time), and `halo3-xbox.txt` (its settings).
[xiso_write.py](xiso_write.py) writes the image in the original Xbox's disc format, without other tools.

The pages are compressed with zlib 1.3 ([port/xbox/tools/zlib](../tools/zlib), zlib licence) on every system,
so every copy of the converter writes the same files; only the ten levels' painted skies may differ in a few texels with
another version of numpy. The converted maps and banks are byte for byte those of the build 110 discs (build 108's
multiplayer maps, build 88's main menu), except the 128 MB main menu, where a newer tool keeps one first-person plasma rifle texture a little larger (20 KB).

## Building the packages

The converter runs from this folder as it is: `python3 converter_main.py`. The packages add the console
programs (`port/xbox/programs/<128mb|128mb-933mhz|128mb-1.1ghz|128mb-1.4ghz|64mb>/default.xbe`: since 1.17.0
build 111's, which take the maps of 1.15.0 and later: with 1.14.0's campaign maps the larger pictures of the people, the glows and the shine are missing,
with older ones the new grounds and the round counters too; the 64 MB one goes with the 64 MB maps and the `halo3-xbox.txt` of 1.12.0 or later, and needs the 64 MB
campaign maps of 1.13.0; the 128 MB ones need the campaign maps of 1.10.0 or later, older ones give the wrong light; since 1.5.0 the programs read the packed animations, older ones cannot; the multiplayer maps of 1.8.0 and
the programs of 1.8.0 go together: either with an older one gives the wrong light and colours) and the two
libraries (`port/xbox/lib`: `h3x_sound_dsp` from [h3x_sound_dsp.c](../tools/h3x_sound_dsp.c) with
`port/sdk/audio/xma_decoder.c`, and `h3x_deflate` from [h3x_deflate.c](../tools/h3x_deflate.c) with the zlib
sources). The Windows package is made with Python 3.8, numpy 1.24 and Pillow 10.4, the last ones for Windows 7, and carries the
Universal C Runtime of the Windows SDK, which Windows 7 has only with an update. It is a PyInstaller folder (`--windowed --collect-all tkinterdnd2 --collect-data
sv_ttk --hidden-import numpy --hidden-import PIL.Image`, with `port/` added as data). `tkinterdnd2` (drag and drop) and `sv_ttk` (the dark theme) are optional.
