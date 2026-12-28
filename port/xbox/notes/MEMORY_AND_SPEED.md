# Memory and speed: builds 98 to 105

What the console's programs do to need less memory and less processor time, for whoever changes them next. Everything
here gives the same game and the same picture as before, unless a line says otherwise. The figures are from the
emulator (xemu), not from a console.

Build 100 against build 99, standing at the start of the map (the processor's time in the log's "pace:" line): on 64 MB
Valhalla takes the processor 33 ms a frame instead of 37; on 128 MB, High Ground's game thread takes 7.3 ms a pass
instead of 9.0. The frame rate itself moves only where the processor is what holds it back: the emulator's graphics chip,
drawn in software here, kept that view of Valhalla at 19 frames a second with both programs.

One thing none of this touches: the pool that the graphics chip reads. A 128 MB console gives the game one block of
47,104 KB that the chip can address and about 38 MB of single 4 KB pages that only the processor can use across, and
the page cache has to be in the block (build 97: levels lost their ground when it was not). Run a changed program over
every map with `HALO3_XBOX_POOL_TEST=1`, which lays the emulator's memory out in the same way.

## Memory on demand (build 98 on 64 MB, build 99 on both) - `nx_demand.c`, `tools/xbe_demand_table.py`

- The game's zeroed data (11 MB on 128 MB, 7.4 MB on 64 MB) goes back to the kernel at the start and is committed a
  page at a time, by the page fault, at its first touch. About 4 MB is ever touched in a match.
- The code that a profile never saw running (2.9 MB) is dropped from memory and read again from the program's file when
  something calls it. On 64 MB it goes out again when memory runs short.
- `HALO3_XBOX_DEMAND=0` turns all of it off. `HALO3_XBOX_DEMAND_LIST=1` logs each page taken, for finding out what the
  memory is used for.

## 720p (build 101, the 128 MB game) - `nx_video.c`, `nx_kernel.c`, "720p"

`HALO3_XBOX_720P=1` (off by default): 1280x720 progressive on a console with 128 MB, the component cable, 720p on in the
dashboard and an NTSC region. Refused, the picture stays at 480 lines and the log says why ("720P IS ASKED FOR ... BUT").
The game goes on laying out 854x480 (`HALO3_RESOLUTION` "auto"); `xr_game_set_window` scales every window to the buffer.

- The picture: 480 lines take three frame buffers, the text screen and a depth buffer below 64 MB, 1,200 KB each. 720
  lines take two frame buffers and the text screen, which is the depth buffer too, 3,600 KB each: 4,800 KB more.
- The order at start-up: the mode is set right after the 480-line text screen, the two frame buffers are set aside
  (`nx_hd_frames_reserve`), then the pool is laid out; `nx_gpu_start` gives them back right before `pb_init` takes them.
- The pool's contiguous part is smaller by the difference and nothing else is: 41,600 KB and a block of 1,152 KB (where
  the 480-line text screen was) instead of 47,104 KB. What stays free for the kernel and the heaps is the same.
- A multiplayer map's page cache holds the GPU's pages (at most 38,912 KB, Sandtrap) and the processor's (4,852 to
  12,680 KB). At 720 lines 4 MB more single pages lie in front of the contiguous part, the cache is 6.5 MB
  larger than its pages (`xbox_page_cache_spare`), and a processor's page goes to the single pages in front, else to the
  highest gap of the cache, across the run's end if need be. Each map has one processor's page of 2.6 to 10.4 MB: put
  anywhere, it cut the run in two and Last Resort's largest texture page (7 MB) had no room left in one piece.
- Campaign: the memory for the maps' frames keeps to the pool's last single pages, so the GPU's part of the page cache is
  the whole contiguous part. Zone sets of The Storm, Floodgate and Tsavo Highway want more than that (next section).
- At 480 lines every one of these is 0: the layout is build 100's.
- Checked with `HALO3_XBOX_POOL_TEST=1` (the real console's layout) and by running `reserve_pool_gathered` itself over a
  model of a 128 MB console's memory on a PC.
- A 64 MB console: the same two buffers and shared depth would take 7,200 KB more than now. 16-bit colour and depth would
  take 1,800 KB more, with banding and without a stencil buffer; Last Resort has 12 KB of the GPU's memory left. Not done.

## A zone set that does not fit (build 101, the 128 MB game) - `tag_resource_cache_paging.cpp`, `xbox_page_cache_place_again`

Going from one area of a campaign level into the next keeps the pages both have where they are. The new area's geometry
is one page of 5 to 10 MB, and it may find no run of memory left. The game went on without it, and the renderer read the
geometry through a null pointer: Tsavo Highway's zone set 3 stopped with an exception, at 480 lines (49,784 KB wanted, 47,104
KB in one run) and at 720 lines (41,600 KB).

When a page of the GPU's finds no room, and only then, all of the GPU's pages are unloaded and placed again: the geometry
first, the largest first (32,124 KB at most, so it always fits), then the textures, the smallest first. The baked light,
the HUD, the weapons, the player and the sky go before the rest, the menus' art after it
(`xbox_page_cache_texture_kinds`, from the tags' names). What has no room then is a few textures. The renderer draws
their surfaces grey. The log says "all placed again ... without room now: N textures".

Zone sets that want more than the contiguous part:

| Level | At 480 lines | At 720 lines |
|---|---|---|
| Tsavo Highway | 3, 4 | 2, 3, 4 |
| The Storm | none | 1, 3, 4, 5, 8 |
| Floodgate | none | 1 |
| Sierra 117 | none | 11 (by 96 KB) |

## Tag blocks that share their bytes (build 101, the 128 MB game) - `port/data/cache_swap.cpp`, `own_copy_from_owner`

The cache files store equal bytes once: a list of one 16-bit number and a block of one 32-bit number may have the same
address. A big-endian console reads both. Here the first block to be converted turned the bytes round in its own layout,
and the second read them so. The PC port gives the second a copy, converted from a copy of all the tags in the file's
order. A console has no room for that, and every block kept the first one's form.

The bytes of the file are still known, though: the first owner's layout, applied once more, gives them back. So a block of
another layout now gets its own copy (a fixed 2 KB for the map), unless it would come out the same. Checked on a computer
against the pass with a copy of all the tags, over the 23 maps: 5 to 34 blocks a map, 20 to 162 bytes, came out different
before, and none do now.

What was wrong: animations' frame and sound events, rigid bodies' numbers, sound clusters, social settings of the game
types, and in The Storm a cluster's list of one portal, number 1, which read as 256: the exception on the way into zone set 3.
The log says "blocks that share their bytes with another layout, given a copy: number, bytes".

## Cold data (build 100) - `nx_demand.c`, "the cold data"

About 1.8 MB of what was touched is filled once, at the start, and never looked at in a match: default game variants of
the online sessions, the saved preferences, the menus' error lists. A page of those tables that nothing has touched for
some twenty seconds goes to `TDATA\4d5307e6\halo3d.swp` on the hard disk, or straight back to the kernel if it is all
zeros. The next touch reads it again, checked by its sum.

- Which tables: `COLD` in `tools/xbe_demand_table.py`. Only data that the game's own threads use at passive level, and
  that holds no kernel object (an event, a critical section): the kernel touches those where no page can be read.
- Whether a page is in use is the processor's accessed bit in its page table entry, looked at every four seconds.
- A page that came back twice stays for good.
- `HALO3_XBOX_COLD=0` turns it off. The log says "cold data: ... KB went to the hard disk".

## Empty texture memory lent (build 99, 128 MB) - `nx_pager.c`

A level's texture memory is as large as its largest part needs. While some of it is empty (13 to 26 MB in The
Covenant), the pager keeps tag pages in it, and gives it back when the game wants it. `HALO3_XBOX_LEND=0`: off.

## The renderer's copy of the game state (build 100) - `restricted_memory.cpp`, `rasterizer_main.cpp`

The game copies its state for the renderer every frame, comparing 3.4 MB on 64 MB and twice that on 128 MB against the
copy. The pages that were written since the last copy are now known from the processor's dirty bits, so only those are
copied (about 11 % of them). A copy of the emulator's checked byte for byte over 2,203 frames had no difference. After a
load everything is copied.

## Work whose result nothing read (build 100)

- `objects.cpp`: the falling leaves were simulated every tick, and the console draws none.
- `chud_draw.cpp`: the heads-up display talked to the Xbox 360's graphics device, which does nothing here, and the
  motion tracker's dots were worked out for it. (Since build 108 the renderer draws the dots.)
- `render_cameras.cpp`: the display's curved shape was solved again for every widget; the last four are kept.
- `light_volumes.cpp`, `matrix_math.cpp`: the visibility test stops at the first plane that rules an object out; the
  matrix product by an orientation is in SSE. Compared over six million products: no bit different.
- `render/xr_maths.h`: the powers, exponentials and sines of the fog, water and particles use the processor's
  own instructions (F2XM1, FYL2X, FSINCOS). The C library works them out in software, some thousand cycles a call.
  They answer to the last bit or two of a double, and the colours made of them are the same bytes.

## The campaign's big fights (build 102, the 128 MB game) - `nx_pace.c`, `objects.cpp`, `actors.cpp`, `hkPoweredChainSolverUtil.cpp`

A frame costs its game steps (30 a second) and one drawing. At 15 frames a second nearly all the time goes into the steps,
so that is where most of this is. It works in campaign levels only, and a line in `halo3-xbox.txt` turns each part off.

- Vehicles farther than about 40 m move their wings, wheels and turrets in small steps (`HALO3_XBOX_VEHICLE_POSES=0`: every
  step). Hands far off are not fitted to the weapon at every step (`HALO3_XBOX_FAR_HANDS=0`).
- Pilots and drivers farther than about 40 m, and scripted people farther than 60 m, decide every second step
  (`HALO3_XBOX_AI_DRIVERS=1`, `HALO3_XBOX_AI_SCRIPTED=0`).
- Limp and carried bodies: Halo lets one joint motor past its strength go at a time and factors the whole chain again for
  each. Now all of them go at once, with one look a pass (`HALO3_XBOX_CHAIN_PASSES=0`: Halo's way). Their 6x6 matrices
  are worked out in SSE, with the same bits.
- The governor (`HALO3_XBOX_GOVERNOR=0`: off): while the game stays under about 22 frames a second, first people farther away
  think less often, then the distances above shrink, then small plants, props and detailed models give way nearer to the
  viewer, by up to 30%. It goes back when the game is fast again, and does nothing in cinematics.
- Cutscenes: Halo runs up to 150 steps in one go to catch up with the sound. When a step takes nearly as long as the time it
  stands for, that never ends, and the picture stood still for seconds. Now it runs what fits in 120 ms
  (`HALO3_XBOX_CUTSCENE_BUDGET_MS`), at least 3 steps, and draws.

Measured in the emulator, at the same place in the same fight, against build 101: a step takes 6 to 32% less, a whole frame
5 to 24% less. Nothing has been measured on a console.

## Waiting for another thread (build 102, the 128 MB game) - `port_abi.h`, `ppc_intrinsics.c`, `resource_swap.cpp`

The console has one processor. A thread that waits in a loop (`pause`, `YieldProcessor`) for a lock that a thread of lower
priority holds never ends, because the other one never runs: the game stood still, with no exception. All those waits
sleep now (`nx_spin_wait`). It was met when the network's update and the page reader wanted the same lock. The 64 MB branch
still has it.

## The campaign's light and skies (build 102, the 128 MB game) - `xr_game.c`, `render_mesh.cpp`, `render_objects.cpp`

- Every part of a level has its own exposure, and an object's light is relative to that of the part it stands in
  (`port_xbox_object_bsp`). An object that was moved to another place took the old place's light along.
- The skies are pictures: the converter paints each sky's model as seen from the level (`tools/h3x_skybake.py`), and one
  quad draws it over the sky's two colours. The models themselves, dozens of blended surfaces, are not in the maps.
- Self-lit surfaces of Halo's kinds "3 channel" and "from diffuse", and the lamps on weapons, are drawn
  (`HALO3_XBOX_OBJECT_GLOW`: how far the second go, in units of 3 m; 0: not at all).
- In cutscenes the lamps that cast shadows light the people too, without the shadows (`HALO3_XBOX_CUTSCENE_LAMPS=0`: off).

## The small plants (build 103, maps only) - `tools/h3x_plants.py`

Halo 3's "decorators" are grass, ferns, creepers, pebbles and litter: thousands of copies a map, each drawn as a piece of its
own, two-sided and alpha tested. On Guardian they were 884 of the 1,055 pieces in a frame: they fade at 12 to 20 units, and
the map is only about 25 units across, so nearly all in front of the player were always drawn.

- 128 MB: one copy in four stays, evenly over the ground, and fades at 0.6 of its distance. 64 MB: none stays, nor the models,
  textures and lists only they use; that program never drew them (`HALO3_XBOX_DECORATORS=0`).
- Trees stay, all of them. So do High Ground's scrub bushes, sets that are drawn from 40 units or more, and sets taller than
  1.4 units: they are cover, or part of how a level looks from afar.
- Lists of copies that no part of a level names are left out. Some campaign levels have a lot of them (The Storm: 1.3 MB).
- Guardian from six places in the emulator, the drawing thread's time for a frame: 46 ms before, 33 ms now, 31 ms with no
  plants at all. A map needs 8 to 328 KB less on 128 MB, a campaign area up to 1.2 MB, a 64 MB map up to 752 KB.

## The multiplayer maps' speed, unused things, vehicles (build 104) - `saved_film.cpp`, `first_person_weapons.cpp`, `converter/recipes.py`

- Theater is out of both programs. On 128 MB every match started from a lobby recorded a film: each step of the game was
  encoded and written to the hard disk, for a menu this port could not play back. The recorder, its buffers (131 KB of
  globals and more) and the menu entries are gone. On 64 MB it had been out before.
- Forge stays on 128 MB. On 64 MB its editor was a stub already. What is left of its code there (map variants, which place
  a match's weapons, and dead menus) is cold code: it is not in memory unless it runs (`nx_demand.c`).
- The first person's node matrices are built only for the step of the game the next picture shows (`nx_ticks_left`): when
  several steps run between two pictures the ones between were thrown away.
- The governor that lets small pieces fade a little nearer while frames are slow (`nx_pace.c`, build 102) works in
  multiplayer too, its drawing half only: nothing that changes how a match plays.
- The 64 MB program has the speed work of builds 101 and 102 that concerns multiplayer, and waits asleep (`nx_spin_wait`).
- Assets no match can bring up are out of the maps (`--drop`, `--cut`, `--cut-forge-only`: `look/unused104.args`,
  `look/mb64/*104.args`, `look/b104/*.dead.args`). On 64 MB also what only Forge could place, so a custom game's vehicle
  set cannot bring a vehicle there that the map does not have.
- `h3x_objcut.py` is in `tools/` now and cuts objects out of 128 MB maps too (`look/b104/chill.dead.args`,
  `isolation.dead.args`): Narrows keeps no vehicle, Isolation only those it places; Forge's list there loses the others.
  An AI character's references (`generic.char` names every vehicle; Isolation's flood pods lead to it) are left out of the
  walk: no AI runs in multiplayer.
- The room went to the vehicles a map places, the Warthog and the Mongoose first (`look/b104/<map>.<console>.args`).
- Processor time a picture, build 103 against 104, in the emulator from the same spot: 64 MB Isolation -35%, Sandtrap
  -31%, Snowbound -30%, Guardian -12%, Construct -6%, High Ground and Epitaph -4%, The Pit -2%, the rest even. 128 MB The Pit
  -17%, Isolation -10%, Construct -8%, Guardian and Snowbound -4%, Last Resort -2%, the rest even (two runs of one program
  differ by up to about 6%). The film's recording cost a lobby match about 5% of its pictures (Sandtrap, one player).
- The black shape beside a base of Valhalla was the Wraith, on both games and in build 103 too. The Wraith's materials
  (hull, torn parts, mortar, small turret) have black as `albedo_color`: on the Xbox 360 all of their colour is the
  two-lobed reflection's, `normal_specular_tint` (0.353 0.824 0.698) seen head on and `glancing_specular_tint` (0.510
  0.275 0.953) from the side, and this renderer draws no reflection on a jointed model. `tools/h3x_paint.py` gives such a
  material the mean of the two tints as its colour (12 bytes a material and the file's checksum, nothing else moves); the
  converter runs it on the maps with a Wraith (`recipes.paint_options`).
- The menu's pictures of the maps (Select Map, the lobby) came out as noise after a match. `xr_bitmap_texture` takes a
  texture between the lowest and the highest streamed address for a streamed one, whose bytes are the Xbox 360's; after a
  match that span reached over the interface's own pool, where the game decodes those pictures itself. The pool's place is
  told to the renderer now (`xr_game_own_memory`). And a picture decoded into the memory of the one before it kept showing
  the old one: `D3DXLoadSurfaceFromFileInMemory` announces its texture as changed.
- The emulator's hidden rig draws on the NVIDIA card (`MESA_D3D12_DEFAULT_ADAPTER_NAME`): on the Intel one, which also
  draws Windows' screen, Windows reset the graphics driver about every quarter of an hour, which blacks out or stops the
  emulator while the game goes on. Look for event 4101 before taking a black picture for the game's fault.

## The campaign on 64 MB (build 105, the 64 MB game) - `nx_pager.c`, `xr_texture.c`, `cache_files.cpp`, `tag_resource_cache_paging.cpp`

A campaign level has 14 to 53 MB of tags and up to 80 MB of resources in one zone set. A console of 64 MB has some 25 MB
for them past the game's fixed blocks. All 11 levels start and play since build 105, on what the source calls the deep paging:

- The tags are never all in memory. They are read a megabyte at a time, written to a swap file on the hard disk and put into
  the processor's order through the pager's frames.
- The whole page cache is the pager's, the pages the GPU would read too. The renderer has memory of its own, the view cache:
  copies of the textures and vertices that are in view, the least recently drawn going out first. What it has free is lent to
  the pager.
- A copy that is not in memory is asked of a loader, a thread of its own, which takes the next one on in the file and reads
  its neighbours along. What is still missing is not drawn for a moment. At a level's start the picture waits for up to two
  seconds, later for up to an eighth of a second.
- Learned pages: for each level and zone set the pager writes down which pages the first 45 seconds use, and reads them in one
  sweep the next time. The disc carries such lists in `hot`. With a disk simulated at 9 ms a seek The Storm's start went from
  22 to 13 seconds of waiting, the longest wait from 7 to 3. `HALO3_XBOX_LEARN=0`: none.
- The swap files take about 220 MB: 144 on Z:, or in the title's folder on E: when Z: is full, and 76 on E:.
- A checkpoint is written from a buffer of its own. Through the frames it had put out most of what the game was using.
- A session started from the lobby waits, in the original, for a 4 MB block that consoles joining later need. It is not there,
  so the session starts without it, and nobody can join a 64 MB console's campaign over the network.
- Havok's pool grows as it is used (3.6 MB of addresses). The Covenant's fights ran out of the 512 KB a match needs.

The levels are converted with the 128 MB game's options, without small plants and with their animations within 2 degrees of
the original (cutscenes and first person 0.5). Textures come from the disk when they are drawn, so smaller ones would save no
memory that is always taken, only reads.

`HALO3_XBOX_DISK_TEST=<microseconds>` makes every seek of the swap files take that long, for the emulator, whose disk image
is in the PC's memory. A real console's hard disk has not been measured.

**Lists in the wrong byte order.** The fix of build 101 for tag blocks that share their bytes never worked in the 64 MB
program, whose tree leaves out the table the fix reads: 5 to 34 short lists a map, in multiplayer too, stayed in another
block's form. A compact table takes its place (`cache_swap.cpp`, FIRST OWNERS).

## The campaign's pictures (build 105, both games) - `xr_game.c`, `render_mesh.cpp`, `xr_particles.c`, `xr_water.c`

- Many shots of a cutscene carry an exposure of their own. The level's light goes down by it and the people's lamps go up by
  the same, so that the people stay as they are in a dark room. That was ignored. `HALO3_XBOX_CUTSCENE_DARK=0` turns it off.
- A variant's permutation of a region was ignored, and every soldier had the wounded face.
- Smoke sheets whose bitmaps are in linear light came out black. They go through a palette in the display's terms now.
- Skin (material model 6) has its diffuse and ambient coefficients.
- A skinned part with more bones than the vertex program's table holds is drawn as two lists, each with its own window of the
  bones. Lord Hood's uniform has 58.
- Water: an area's new water stayed missing while any older water was in view, because its memory was only emptied as a whole.
- The Epilogue was in none of the tables the other levels' looks come from (build 102, above). It has three skies of its own.
- A picture the original's game fills with a camera's view (Crow's Nest's screens) has no pixels in the map. It is drawn as the
  screen's own dim glow.

## Blended grounds (build 107 multiplayer, build 108 the campaign; maps, and the program that draws them) - `tools/h3x_ground.py`

- The original mixes up to four repeating pictures on a ground, each with a finer one and a relief. Here each layer is a
  tile that already holds all of that, the relief lit from the level's own sun. The console draws up to three layers in
  one place with its four texture stages, so the relief costs it nothing.
- The campaign's recipes (`ground_<level>.json`) come from `tools/h3x_groundplan.py`: the layers' own bitmaps and repeats,
  materials with the same layers share their tiles, and a tile's side goes down with `--ground-side`.
- What it takes: 0.5 to 1.6 MB of a level's largest area on 128 MB. On 64 MB the tiles page from the hard disk like the
  other textures.

## Grounds seen from afar (build 108, maps) - `tools/h3x_far.py`

A ground's tile repeats every few steps, and on a distant hill that showed as rows of the same spots. The tiles' smaller
mip levels, which only distant ground uses, now have less and less contrast about their own mean colour. No bytes added.
All campaign levels and the ten multiplayer maps with blended ground, both games.

## The sheen's masks (build 108, maps) - `tools/h3x_masks.py`

- Most of a campaign level's base textures were DXT5 only for the mask of their specular in the alpha, which this renderer
  uses for a faint even sheen. As DXT1 they have the same colours in half the bytes: 3 to 7 MB a level. The sheen then goes
  on evenly, at a third (`xr_mesh.c`, `sheen_unmasked`).
- 64 MB: every campaign level, so less is read from the hard disk while playing. 128 MB: Tsavo Highway only. Its largest
  area needed 46.2 MB of the graphics chip's memory, which has 46.3 MB for everything: rocks were drawn plain grey. Now
  42.3 MB.

## Pages that hold textures of different areas (build 108, both games) - `tag_resource_cache_control.cpp`

A page of the map holds several resources. When a campaign level goes from one area (a zone set) to the next, the game
walks all resources once, in the order of their numbers: one the new area needs claims its page, one it does not need
releases its page, whoever claimed it before. So a texture lost its page to a neighbour with a higher number, and what
it covers was drawn in plain grey: Tsavo Highway's boulders in its last area. The original maps have such pages too (66
of Crow's Nest's 1,109; whether it ever showed there was not looked into), and the converter's borrowed entries
(`h3x_zones.py`), which load with what they stand for, add 8 to 30 a level. Every
resource that is needed now claims its page once more after the pass. The bytes such pages load for nothing were counted:
0.4 to 1.7 MB of an area's 20 to 72 MB.

## Two options to try on a real console: the depth buffer

Both are off, because no emulator models them: xemu shows the same picture with and without, which proves nothing about
a console. In `halo3-xbox.txt` of a hard-disk copy:

- `HALO3_XBOX_DEPTH_TILE=1`: the depth buffer in its own tiled and compressed memory, as commercial games have it. The
  chip then moves less data for every pixel it draws. On 64 MB it also needs `HALO3_XBOX_SHARED_DEPTH=0`, which takes
  1.2 MB more.
- `HALO3_XBOX_DEPTH_CULL=1`: hidden pixels thrown away in blocks before they are drawn.

If the picture has holes, blocks or flicker, take the line out again. Reports with a photo are welcome either way.
