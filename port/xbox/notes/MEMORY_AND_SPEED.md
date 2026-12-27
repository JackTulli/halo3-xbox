# Memory and speed: builds 98 to 100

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
  motion tracker's dots were worked out for it. (The console still draws no dots on the tracker.)
- `render_cameras.cpp`: the display's curved shape was solved again for every widget; the last four are kept.
- `light_volumes.cpp`, `matrix_math.cpp`: the visibility test stops at the first plane that rules an object out; the
  matrix product by an orientation is in SSE. Compared over six million products: no bit different.
- `render/xr_maths.h`: the powers, exponentials and sines of the fog, water and particles use the processor's
  own instructions (F2XM1, FYL2X, FSINCOS). The C library works them out in software, some thousand cycles a call.
  They answer to the last bit or two of a double, and the colours made of them are the same bytes.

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

## Two options to try on a real console: the depth buffer

Both are off, because no emulator models them: xemu shows the same picture with and without, which proves nothing about
a console. In `halo3-xbox.txt` of a hard-disk copy:

- `HALO3_XBOX_DEPTH_TILE=1`: the depth buffer in its own tiled and compressed memory, as commercial games have it. The
  chip then moves less data for every pixel it draws. On 64 MB it also needs `HALO3_XBOX_SHARED_DEPTH=0`, which takes
  1.2 MB more.
- `HALO3_XBOX_DEPTH_CULL=1`: hidden pixels thrown away in blocks before they are drawn.

If the picture has holes, blocks or flicker, take the line out again. Reports with a photo are welcome either way.
