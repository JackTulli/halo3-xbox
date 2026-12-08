# h3x_resources: a retail map's streamed resources, rewritten for the console

Notes of the converter in this folder: what the format is (with the evidence), what the tool
rewrites, how the result is checked, what the console needs. Stage 1 (the repack) is done and
passes its offline checks; stages 2 and 3 are notes for now.

| file | what |
|---|---|
| `h3x_resources.py` | the converter (stage 1: repack) |
| `h3x_verify.py` | checks a converted map against the retail one, with the older tools' readers (`h3tags.Map`, `h3res.Resources`) |
| `h3x_swapcheck.py` | runs the port's own byte-order code (`port/data`) over both maps on this computer and compares |
| `h3x_map.py`, `h3x_hash.py` | the map's layouts; page checksums, the file's checksum, deflate |
| `xbox_disc.py` | gained `--replace DISC_PATH=LOCAL_FILE` and `--without DISC_PATH` |

## The inputs must be the disc's files

`~/halo3-maps/mainmenu.map` and `riverworld.map` are **not** retail: they are the
output of the old rebaser (`h3x_convert.py`, tags moved to end at 0x83C00000). 42,309 and
133,392 bytes differ from the disc's files, all in the header and the tag section; the
resource sections are the retail bytes, so every figure `h3res.py` gave from them stands. The
game refuses such a map (`cache_file_header_verify`: the tags must end at 0xBFC00000), and so
does the converter. The disc's own files are in `~/halo3-maps/retail/` (copied with
`iso_get.py`; `shared.map` there is a link to the one above, which is the disc's).

## Use

    cd port/xbox/tools
    export HALO3_DISC=~/halo3-disc        # default.xex and default.pe: the checksums' salt
    python3 h3x_resources.py ~/halo3-maps/retail/mainmenu.map ../../../local/h3x/mainmenu.map
    python3 h3x_verify.py    ~/halo3-maps/retail/mainmenu.map ../../../local/h3x/mainmenu.map
    python3 h3x_swapcheck.py ~/halo3-maps/retail/mainmenu.map ../../../local/h3x/mainmenu.map

The shared maps a map reads from (`shared.map`, `mainmenu.map`) are looked for beside the
input (`--maps-dir`). `--page-size` (262144), `--optional-page-size` (0: one optional part a
page), `--sound-page-size` (1048576), `--level` (9), `--jobs`. `--keep-pages` does not repack:
every retail page in use becomes one page of the output, stored byte for byte as the retail
file stores it, and only the tables that name pages are rewritten (see "Testing").

The main menu takes about 10 s, Valhalla about a minute.

## What a map's resources are made of (established, with how)

Everything below is in `h3x_map.py`'s head comment with the functions that use each field.

- **Header** (0x3000). File offsets are section addresses plus `section_address_to_offsets[i]`
  (+0x46c; 0 debug, 1 resources, 2 tags, 3 localization): the game uses nothing else
  (`cached_map_file_read_header`, the resource manager's `file_offset`). `+0x2c4` is the XOR of
  the big-endian 32-bit words of everything after the header: the game computes it while it
  copies a map to the hard disk and throws the copy away if it differs
  (`cache_files_windows.cpp`, `_cache_file_copy_stream_finished`). Reproduced on the retail
  mainmenu, riverworld and shared maps. `+0x142` says the header carries a "tag resource file
  header" at +0x4ac (page count, 320 page records of 28 bytes, a required-pages bit vector per
  insertion point): riverworld has one (2 pages, 1 zone), mainmenu and shared have none. Its
  only readers are `game_state_xenon_try_and_get_data` and
  `tag_resource_initialize_map_definitions`, both behind that byte. `+0x168 level_mask` and
  `+0x174 level_timestamps` tie a map to mainmenu/shared/campaign.map by their `+0x16c
  timestamp` (`game_state_xenon_compare_file_times`); riverworld has mask 3.
- **'play' tag**: codecs, shared files, pages (0x58), sizes (0x10), segments (0x10). The page
  table is one global table: its first 3268 entries are the same in every map (mainmenu.map's
  346 pages, shared.map's 2922), a map's own pages follow (riverworld: 379). The resource table
  of the 'zone' tag is global in the same way. A map's segments cover every part on every page
  it uses: the parts tile each used page from offset 0 to its end, and no fixup of any
  resource points past its part.
- **Page record**: flags 1 = hashes valid; codec index (-1: stored as it is); shared file
  index (-1: this map); offset in its file's resource section; compressed and uncompressed
  size; `+0x14` the inverse of CRC-32 of the page; three SHA-1 over salt + page, salt + first
  1024 bytes, salt + last 1024 bytes, where salt is the first 34 bytes of resource section "00"
  of the Xbox 360 executable. All four reproduced on every retail page the two maps use (2,166
  pages over the three files, read and checked at every conversion). `+0x54` is the number of
  segment parts on the page (true of all 3,647 entries of riverworld): it is the room the cache
  gives the page in its inverse page table (`tag_resource_cache_track_element`), so it must
  not be less than the number of resources on the page.
- **Compressed pages** are raw deflate (zlib inflates all of them). Retail streams hold
  dynamic, fixed and stored blocks, none marked final, and end with an empty fixed block that
  is. `h3x_hash.deflate` writes that shape with zlib (`Z_BLOCK`, then `Z_FINISH`).
- **Segment**: primary page and offset, secondary page and offset, a size record for each
  (only sounds have them). One segment a resource. A part without a size record has no stated
  length: it runs to the next part on its page. A size record's spans map a sound's own offset
  space onto the part (`find_span`); a part of total 0 has a page but no bytes.
- **Alignment**: the least alignment any retail part of a type has is the type's declared
  one (textures 4096 both tiers, geometry 4, animations 16, sound first halves 2048); sound
  second halves always start a page.
- Sound data is read straight from the file by offset when the hard disk cache is in use
  (`submit_resource_read`), so sound pages are never compressed; they are paged only when the
  game streams from the disc.

## What stage 1 writes

Every part of every segment is copied into new pages; the output's page table holds only
those, all in this file (shared file -1, flags 1, hashes recomputed). Pages are grouped:

1. required: primary parts of non-sound resources, one group per resource type and per set of
   zone manifests that require the resource, sorted by tag path, packed up to `--page-size`
   (a larger part has a page to itself);
2. primary parts nothing requires; 3. parts of segments no resource uses (none in these maps);
4. optional: each secondary part on its own page, as in the retail maps;
5. sound first halves, 6. sound second halves, stored as they are, up to `--sound-page-size`.

That is also the order in the file, so the required pages are read in one run (the pager
sorts its requests by file offset).

Rewritten, and nothing else:

- 'play': the page table where it lies (count lowered, the rest of the old table zeroed; the
  tags do not move, so the new table must fit the old one's room, and does: 481 of 3268 for the
  menu, 1563 of 3647 for Valhalla); every segment's pages and offsets; the shared file list
  (emptied).
- header: file size; section offsets; resource section size; `+0x142` cleared and the area
  from +0x49c zeroed (the old page list would describe pages that are gone, and cannot list
  more than 320); `level_mask` and `level_timestamps` cleared (the map streams from no other
  file); `+0x2c4` recomputed; digest and timestamp new (see "Stale copies").

Not rewritten: the 'zone' tag (resources, control data, fixups, manifests), every other tag,
the debug and localization sections, the signature.

### Figures

| | pages | largest page | bytes necessary (zone set 0) | file |
|---|---|---|---|---|
| mainmenu retail | 346 used of 3268 | 17.49 MB | 44,212,224 (0x02a2a000) on 30 pages | 55,234,560 |
| mainmenu repacked | 481 | 1.16 MB required, 6.42 MB (one sound) | 44,384,256 (0x02a54000) on 194 pages | 54,853,632 |
| riverworld retail | 3330 used of 3647 | 56.83 MB | 139,386,880 on 168 pages | 109,146,112 + shared files |
| riverworld repacked | 1563 | 8.00 MB (one texture) | 139,984,896 (0x08580000) on 499 pages | 305,475,584 |

The repack needs 172 KB more than the retail menu: half is rounding (each page counts to 4
KB), half is the room after textures, which start on 4 KB and which the retail pages fill
with geometry and animation parts. One kind a page gives that up.

## Checks (all run; results for the menu and for Valhalla)

`h3x_verify.py` (reads both maps with `h3tags`/`h3res`, not with the converter's code):
sections contiguous and on 4 KB, header size right, body checksum right; header differs only
in the fields above; **tag section differs only inside the page table, the segments and the
shared file list**; every page is this file's, apart from the others, inflates to its size,
has the right CRC and three hashes, the right count of parts, the retail deflate shape (a
sample is walked block by block); **every part of every resource reads back as the retail
bytes** (menu: 1,123 parts, 86,478,772 bytes; Valhalla: 7,393 parts, 414,038,320 bytes), with
only zero padding after it, at its type's alignment; every fixup target lies inside its part.
Menu: all pass. Valhalla: all pass but the file size limit (below).

`h3x_swapcheck.py`: `port_cache_swap_header`, `port_cache_swap_tags` and
`port_resource_swap_page` (the code the console runs on every page it reads) over both maps:
no bounds or layout error in either, the same counters, and **after conversion every part
holds the same bytes in both maps**.

Also: `h3res.py` reads the output and gives the same "bytes necessary" as the converter;
converting a converted map again gives the same file, bit for bit; `--keep-pages` passes the
same checks and leaves the menu's resource section byte-identical to the retail one.

## What the console must do differently

For the converted main menu, by the code: **nothing**. What was looked at:

- *Page hashes*: recomputed with the real salt, so `tag_resource_page_is_hash_valid` and the
  reader's own check pass as for retail pages. No switch.
- *The header's 320-entry page list*: zeroed and switched off (+0x142). Readers:
  `game_state_xenon_try_and_get_data` (game_state_xenon.cpp), used by
  `cache_file_tag_resource_definition_initialize`, `tag_resource_set_active_map_file`,
  `page_is_necessary`, `tag_resource_load_playlist_entry`; and
  `tag_resource_initialize_map_definitions`. With the byte clear they get NULL, as they do for
  the retail main menu. What is lost: the lobby's read-ahead of the next map's shared pages
  (there are none), and the hash cross-check when a page of the last map is taken over.
- *Codec indices*: unchanged (one codec, index 0, deflate; -1 stored).
- *Shared files*: the map lists none and `level_mask` is 0, so loading it opens no other file.
  The game itself still wants `shared.map` in its cache: `loading_get_next_scenario_path`
  (loading.cpp) asks for `levels\shared\shared\shared` before anything else whenever its status
  is 0. Keep `shared.map` on the disc for the first test. By the code its absence is survived:
  a copy that cannot be opened is counted (`cache_file_map_has_failed`), after three failures
  the map's status is 4 (`cache_files_windows_get_map_status`) and the idle loader goes on to
  the next. That is reading, not a run: try `xbox_disc.py --without maps/shared.map` second
  (196 MB less on the disc and in the cache).
- *Stale copies on the hard disk*: the game keeps copies of the maps in its cache
  (`cache0:\cacheNNN.map` for slots 0-9, `cache1:` for 10-14; on the console under the data
  root, T:). The main menu's copy (slot 0) is compared with the disc's header at every start
  (digest and timestamp: `cache_files_windows_scan_cached_maps`), which is why the converter
  changes both; a copy of the retail menu is dropped and the converted one copied. **Other
  maps are found by their path alone** (`cache_files_windows_get_map_status`; slots 3-12 for
  multiplayer). A cached retail map is dropped at the next start all the same, because its
  `level_timestamps` no longer match the converted menu's; but a cached *converted* map is
  not told from a newer conversion of it: after replacing `riverworld.map` on a disc, delete
  the cached copies (`cache003.map` .. `cache012.map`), or the old one is loaded. (A check of
  the digest for every slot, as slot 0 to 2 have, would be a few lines in
  `cache_files_windows_scan_cached_maps`.)
- *The copy to the hard disk checks the file*: `+0x2c4` (above). A map that fails it is
  copied three times and then refused (status 4): if a converted map never starts loading,
  look there first.
- *A retail multiplayer map beside a converted main menu no longer loads*: it reads its pages
  from mainmenu.map at the retail offsets. With the new timestamp it fails the level check
  early instead of failing page hashes. All maps on a disc must be converted.
- *Size limits*: `cache_file_get_max_file_size` (cache_files.cpp) and `k_cache_file_ranges`
  (cache_files_windows.cpp): main menu 65 MB (the repack is 52.3), multiplayer 150 MB.
  **Valhalla repacked is 291 MB** (133 MB of it sound, which is not compressed; without any
  sound it would still be 158 MB before the textures are cut). It cannot be loaded as it is;
  stage 2 brings the textures down, the sound needs its own decision (stage 3).
- *The renderer's note of streamed memory* (`xr_game_memory_streamed`, xr_bitmap.c): 64 ranges
  a frame, then it forgets every converted texture. A map load now streams some 200 to 500
  pages at once instead of 30 to 170: the overflow is harmless (nothing is converted yet) but
  it is one line to raise.
- *Load requests*: `load_required_pages` takes 1500 pages a pass and loops; 194 and 499 here.

## Testing on the emulator

1. `mainmenu.kept.map` as `maps/mainmenu.map` (`--keep-pages`: retail pages, new tables and
   header). If this fails, the fault is in the tables or the header.
2. `mainmenu.map` (repacked). If 1 works and this fails, the fault is in the new pages: the
   game's inflater on zlib's streams, or the layout.

Both with the retail `shared.map`, `default.xex` and the rest as now:

    xbox_disc.py ... --replace maps/mainmenu.map=local/h3x/mainmenu.kept.map
    xbox_disc.py ... --replace maps/mainmenu.map=local/h3x/mainmenu.map

Expected in the console's log: `resources: the page cache was sized: bytes necessary 02a2a000`
for 1 and `02a54000` for 2, then `the required pages are loaded`, and the menu as today.
A hash failure would show as the game's disc-unreadable exit after `THE REQUIRED PAGES ARE NOT
LOADED`; a failed copy to the hard disk as the menu never starting to load.

## Not verified, or assumed

- That the game's inflater takes zlib's streams. Same format, same shape as the retail
  streams, all three block types occur in retail pages; not run through the game's code.
- That pages of this map's own file (shared file -1) work for a main menu: retail does it for
  multiplayer maps, the menu's retail pages name mainmenu.map as shared file 0.
- That nothing else on the disc or the hard disk keys on the menu's timestamp or digest.
- Sound: audio is off on the console, so the sound pages are untested there by any map.
- Whether optional pages are loaded on the console when there is room: `m_allow_optional` is
  always true (the 'zone' tag's `optional_resource_size` only ever turns it on), so the pager
  should take them as far as the cache reaches; never seen.

## Stage 2: textures (built: h3x_cut.py, h3x_native.py, h3x_policy.py, h3x_pixels.py, h3x_xenos.py)

`h3x_resources.py` now cuts the textures down as it repacks. `--layout console` (the default)
is stage 2b, `--layout xbox360` is stage 2a, `--texture-side 0` is stage 1 alone.

### The facts both stages rest on

- A texture resource's control data is `s_render_texture_descriptor`, 0x40 bytes: primary data
  (size +0x00, address fix-up +0x0c), secondary data (size +0x14, address +0x20), then at +0x28
  width, height (shorts), depth, level count, type (0 2D, 1 3D, 2 cube, 3 array), the "packed"
  byte (the texture is split: level 0 is the secondary part, levels 1.. the primary), the
  Xbox 360 D3DFORMAT (+0x30), the interop at +0x34. An interleaved pair has two such formats
  (+0x28, +0x34) and is 0x4c bytes. `tag_d3d_texture_fixup` builds the D3D header from exactly
  these; the console's renderer and the D3D layer read only the header, never `bitmap_data`.
- `bitmap_data` (48 bytes an image in the 'bitm' tag): +4 width, +6 height, +8 depth, +9 runtime
  flags (8 tiled, 0x40 one of a pair), +0xa type, +0xc format, +0x14 mipmap_count, +0x16/+0x17
  the pair's index and the texture's place in it. Who reads it:
    - width, height: the HUD (`chud_draw.cpp` chud_bitmap_widget_compute_bitmap_info: on-screen
      size = width x the sprite's bounds) and the menus (`c_gui_bitmap_widget`); sprites,
      antennas, lens flares and light gels (ratios only); and the processor's texel reader
      `bitmap_2d_xenon_get_real_pixel`, which mixes them with the D3D header;
    - depth: the lightmap sampler (8 or 4 layers of coefficients, 2 or 1 of dominant light) and
      `render_method_submit.cpp` (depth 8 turns the packed lightmap shader path on);
    - mipmap_count, the pixel offsets and sizes: nothing in a map build.
  So: an interface bitmap keeps its authored width and height, every other changed texture
  gets the new ones, and mipmap_count is kept in step.
- **bitmap tags share `bitmap_data` records.** The map's builder stores equal blocks once, so two
  tags whose images are described alike point at the same record (Valhalla: `mp_cobra` and
  `mp_intruder`). When the textures of a record are allowed different sizes, each gets its own
  and the record keeps the retail width and height (nothing the console runs reads them for a
  texture in its own layout); a record that an interface bitmap shares keeps them too. Only a
  record shared by a texture the game reads on the processor (a terrain blend map) forces all
  its textures to the largest size any of them is allowed (`h3x_cut.allowances`); each keeps
  its own class, and a texture that gets no data takes no part. (Until 2026-11-30 they took
  the largest one's class too: Valhalla's `riverworld_cliff_blend`, whose record two colour
  maps share (`riverworld_cliff_distant_dif`, `riverworld_ground_riversand_dif`), was written
  as a 256x256 texture in the console's layout, which the processor cannot read.
  `h3x_nativecheck.py` now checks every terrain's blend map.)
- The processor's texel reader (`bitmap_group_2d_get_real_pixel`) has three callers: the
  lightmap sampler (`geometry_sampling.cpp`), the bounce light's reads of a level material's
  diffuse maps (`sample_diffuse_textures`), and `collisions.cpp` collision_get_surface_material,
  which samples a material's "diffuse weights" texture (the terrain's blend map) at level 1 to
  find the material under a foot or a bullet: that one is gameplay.
- The Xbox 360 layout (h3x_xenos.py, transcribed from port/data/texture_convert.cpp and checked
  against the stated sizes of every texture of five retail maps): every level is a surface
  padded to 32x32 blocks and 4 KB, tiled; levels whose shorter side is 16 or less share one
  such surface, the packed tail; arrays and cubes repeat the surface for every layer. So a
  mipmapped 64x64 texture is three tiles (20 KB DXT1, 36 KB DXT5) and a 4x4 DXT5 cube is still
  82 KB. A lone texture's resource holds bytes only up to its last block; an interleaved
  pair's holds whole tiles (what `XGSetTextureHeaderPair` reports).
- A retail split texture's required part is already "level 1 down": cutting 128 to 64 saves
  no required bytes. Savings come from levels above that and from the layout.
- A port fault found on the way (not in these tools): a mipmapped texture whose level 0 is
  already in the packed tail keeps its mips in the same tile, but
  `port/sdk/d3d/xgraphics.cpp` init_base_texture_header sets MipAddress = base + base_size, so
  `port_d3d_texture_get_source` gives `xr_bitmap.c` a mip pointer one tile too far for every
  small or thin mipmapped texture in the 360 layout. `--tail-mips drop` (default) gives such
  a texture one level when the converter writes it in that layout.

### Stage 2a (`--layout xbox360`)

A texture over its limit gets its own first level that fits as level 0; the blocks of the
levels that stay are copied between the two layouts, untouched. All levels go to the primary
part; the resource record is rewritten to look exactly like a retail one-part texture (flags 1,
the fix-up list a retail one-part texture has: the lists are shared by all textures of a
shape, so the address of one is reused; secondary fix-up offset -1; the segment's secondary
page -1). A texture that fits is left exactly as retail. Too few levels: decoded, box filtered,
encoded again in the same format (one level). Interleaved pairs are cut and laid out as pairs
again (`h3x_xenos.Pair`, the XDK's placement, checked against all retail pairs).

### Stage 2b (`--layout console`): the console's own layout

A lone 2D texture the console can draw is written as `port/xbox/render/xr_texture.c` keeps
textures, and `xr_bitmap.c` wrap_console() draws it from the page it was read into:

- sides that are powers of two: the full chain of levels down to 1x1, one straight after
  another; texel formats swizzled (x and y bits in turn from the lowest, x first, the longer
  side's other bits on top), DXT1/3/5 as rows of standard blocks (a level under 4 texels is
  one block);
- any other size: one level, rows with a pitch of (width x texel bytes) rounded up to 64;
- the part starts on 4 KB and is exactly as long as its texels;
- the format word says which NV2A format the bytes are, as `direct_format()` reads it (the
  Xbox 360 format number and the four channel fields), and carries the mark: **tiled 0,
  endian none, the number-format bit (17) set, all signs unsigned**. Tiled 0 with endian none
  alone is not unique: `fx\particles\_gradients\grayscale*` (256x1, format 8, 0x28007e02) have
  it in every retail map; the number-format bit is set in retail only on format 29.

What becomes what (h3x_native.py `target`): DXT1/3/5 and their "as 16" twins, the 8_8_8_8 up
to 64x64 texels, 4_4_4_4, 8 and 8_8 keep their blocks or texels, only in the new order; DXN
read as (x, x, x, y) becomes DXT5 (alpha block = the y block; colour block = greys from the x
block's largest and smallest values, each texel the nearest of the four); DXT5A/DXT3A become
L8, AL8 or A8 (exact); a block format that must be decoded (sides not powers of two) goes to
16 bits; a 32-bit texture over 64x64 texels to DXT5/DXT1 or 16 bits; 16-bit floats to
A8R8G8B8. Levels the retail texture lacks are made by halving.

What stays in the 360 layout: textures with signed channels (normal maps), cubes, arrays,
pairs, the terrain's blend maps and the lightmaps (the game's own texel reader reads the last
two). `bitmap_data`'s format and tiled flag are not rewritten, and
`bitmap_2d_xenon_get_real_pixel` cannot read a texture in the console's layout.

### The policy (h3x_policy.py)

A bitmap is classed by how the tags use it: through a material ('rm..' tag) by the name of the
parameter (the template 'rmt2' block at +0x6c gives the names as string ids; a set-0 id's
string is at index + 0x75A of the table in these maps, found again per map from `base_map`),
else interface / lightmap / other. Defaults: base, other = `--texture-side` (64); interface =
`--ui-side` (256, an area: a 374x24 meter strip is not halved); terrain (an 'rmtr' material's
colour maps) 256; detail, self_illum, change_color, alpha_test 32; bump, material 4;
environment, cube none; blend, lightmap = side, in the 360 layout. `--policy class=N|side|ui|
none|0`. "none" is no data at all: the segment names no page and the control data stays, the
state four textures of the retail main menu are in. A 2D texture with signed channels is
"bump" whatever uses it; a cube or array stand-in becomes "none" (a tile a face otherwise).
`--side 'GLOB=N'` overrides by tag name; `--pair-side` (32) caps pairs.

### Textures made powers of two (`--npot`, 2026-12-01: on for every console)

A 3D surface's texture whose sides are not powers of two (768, 640, 384, 96x192...) used to be written as "any other
size" above: one level of plain rows, a block format decoded to 16 bits a texel (A4R4G4B4 for DXT5), which the
renderer draws in texel coordinates that cannot repeat and with no smaller levels (xr_mesh.c, xr_texture.c: the
NV2A's linear textures). That layout is meant for the interface's bitmaps, drawn texel for pixel. On a mesh it
smears a repeating texture (the trees' bark), shimmers at a distance, and bands (16 levels a channel); and it is
the one thing the first-person arms (768), the plasma pistol (384) and the trees' leaves (768x512, 384x256) have in
common, which a tester's console drew in rainbow blocks, white and white on 2026-11-30 while their neighbours were
right. That link is a guess: no console has run a map converted this way yet.

`--npot power2` (the default) resamples such a texture to sides that are powers of two and writes it like any other:
every level, DXT blocks where the retail texture has blocks, swizzled texels otherwise.

- The size (`h3x_native.power2_size`): the longer side is the largest power of two within the texture's limit and
  the side itself (768 at a limit of 128: 128; at 512 or 1024: 512); the other side the power of two nearest, by
  ratio, to what keeps the texture's shape (768x512 at 128: 128x64).
- The texels (`h3x_native.build_power2`, `h3x_pixels.resize`): level 0 from the smallest retail level that is no
  smaller on either side, each new texel the mean of the texels it covers (two to one is the box filter); the
  levels below by halving; encoded by `h3x_pixels.encode`.
- `bitmap_data` keeps the retail width and height (sprites, lens flares and light gels take a bitmap's proportions
  from them; nothing reads them for a texture in the console's layout).
- Interface bitmaps (limits by area: `--ui-side`) stay rows in every mode. After a conversion with power2 no bitmap
  that anything but the interface uses is rows (Valhalla: 69 resampled, 111 interface bitmaps rows; Epitaph with the
  64 MB set: 16 and 73), so the renderer's linear path should then only ever see HUD and menu art.
- `--npot power2-down`: within the level the limit leaves instead (768 at 128: its level of 96, so 64): never more
  texels than rows had. `--npot rows`: as before, the bytes of a conversion made before 2026-12-01.
- What it costs, in planned texture bytes (parts rounded to 4 KB, as the page cache counts them):

  | | rows | power2 | power2-down |
  |---|---|---|---|
  | Valhalla, the shipping 128 MB options | 17,420,288 | +32,768 | -204,800 |
  | Valhalla, tier a (look/tier_a.args) | 20,713,472 | +65,536 | -626,688 |
  | Epitaph, the 64 MB set's sizes and drops | 12,296,192 | +0 | -49,152 |

  (128x128 DXT5 with its levels is 21.9 KB, the 96x96 rows it replaces 18.4; 64x64 DXT5 5.5 KB, 48x48 rows 6.1.)
- `h3x_nativecheck.py` compares each resampled level with the retail texture by its own sampling (a 4x4 grid of
  points a texel, every third texel); the 128 MB main menu and Valhalla pass all four checkers with it.

### No optional part of a texture or of geometry (2026-12-01)

A map in the console's layout has no optional page but the sounds' second halves (which are empty with `--sound
none`): what a texture needs is all in "bytes necessary", the one number a level is budgeted by. The console's own
cache for optional pages is the pool `memory_pool_new` makes in the override of `async_xoverlapped_memory.cpp`:
1,281 KB on a 128 MB console, 193 KB on 64 MB, of the 31,321 KB the game asks for, and it is the buffer the game
copies maps to the hard disk with.

This is a precaution, not the cure of a fault that was seen. A main menu converted with ONE optional texture page
of 768 KB (an array texture that fitted its limit and so kept the retail split, top level apart) was first blamed
for a Custom Games lobby that sat at "Loading... 0%"; that was the Xbox Live client's sign-in blocking the game's
main thread for 40 s at a time (off with `HALO3_LIVE_SERVER=` on the test disc). With Live off the same menu, page
and all, loads the lobby and shows its Spartan 8 s after the button (rig, 2026-12-01): the log has "the page cache
was sized: bytes necessary, bytes more wanted: 0152d000, 000c0000" and "the page cache holds: 015ed000", so the
page cache took the optional page as well, the menu's block having 26 MB to spare. What happens to an optional
texture page in a level whose block has no room beyond bytes necessary was not tried.

- `h3x_cut.py` writes a texture (or a pair) that fits its limit as ONE part when the retail texture has two, as if
  cut down by no levels. No shipping conversion had such a texture: their bytes do not change.
- `h3x_resources.py` (`refuse_optional_parts`) stops with "the console layout cannot carry an optional part of a
  texture: NAME" if any part but a sound's is still optional when the pages are laid out (`--layout console`,
  textures being cut): what could bring one is a texture left whole on purpose (`--policy CLASS=0`) or a kind the
  tool cannot lay out again (a volume texture with two parts).
- `h3x_verify.py` fails a map that has a texture in the console's layout and a second part of anything but a sound.

### Sizes by path, the first person's floor, option files (2026-12-01, for 128 MB consoles)

These are off unless asked for.

- `--fp-floor N`: the first-person colour maps of the weapons `--fp-budget` leaves out may be N a side. Without it
  they get what any texture of their class gets (64), which is less than the 128 every first-person weapon had
  while `--fp-side` was 128 and the budget covered them all: with `--fp-side 256 --fp-budget 1.5 --fp-floor 128` the
  eight most used weapons are 256 and the rest stay 128.
- `--raise 'GLOB=N'`: the colour maps (classes base and other: what the console draws on a 3D surface; 2D textures
  only) of the bitmap tags that match may be N a side. It names a family of models by its path
  (`objects\vehicles\*`, `levels\multi\*`, or `*` for all) and leaves the family's bump, specular, detail and
  self-illumination maps, and its arrays and cubes, to their classes; `--side` takes a tag whatever its class, and
  `--texture-side` every base and other texture whatever its kind, so either, used for a family, also gives data in
  the Xbox 360's layout to textures the console never reads. Use `--side` for single tags (a change-colour mask) and
  `--raise` for families. The first matching `--raise` counts; it never lowers a limit.
- `@FILE` among the arguments: the file's lines are arguments, one a line (`--side=GLOB=N`: no quoting, backslashes
  as they are), blank lines and `#` lines left out. The option sets of `port/xbox/tools/look/` are such files, made
  to be combined (`look/README.md`).

### A dropped player character is shown as one that stays (`--drop-alias`, h3x_alias.py, 2026-12-01)

A map converted with `--drop 'objects\characters\elite\*'` (and `dervish`, whose first-person animations the
multiplayer Elite uses) keeps the Elite's tags and none of its data. A player whose profile says Elite then had the
Elite's HUD, no first-person arms and a weapon hanging unposed (seen on the rig), and a body with no render model.
`--drop-alias spartan`, the default, makes such a character a copy of the one that stays. It changes tag data only,
in the three places the game reads a player's look from, all keyed by the player's own choice of species
(`game_get_player_character_type`), not by the biped:

- the globals' `player_representations` (`matg` +0x164, 0x54 an element; 2 the multiplayer Spartan, 3 the
  multiplayer Elite): a representation that leads to a render model or an animation graph without data becomes a
  copy of one that is whole (3 takes 2): first-person arms and body, the unit, its variant. The console as host
  therefore makes the Spartan's biped for a player who chose the Elite, and every machine in that game, a PC too,
  sees a Spartan (the PC still draws its own Elite arms for its own Elite player: its tags are whole);
- every weapon's `first_person_interfaces` (`weap` +0x41c, 0x20 an element: element 0 the Spartan's, 1 the
  Elite's; they differ in the animation graph only): an element 1 without data becomes element 0;
- the unit the representation named (`mp_elite.biped`): its model reference (+0x34) becomes the other unit's. This
  is for the console that JOINED a game: the host makes the Elite's biped and names it by tag index. A model
  ('hlmt') is a render model, a collision model, an animation graph and a physics model over one list of nodes, so
  all four change together: mp_masterchief has 51 nodes and mp_elite 55, so the Elite's collision and physics
  models cannot be kept under the Spartan's skeleton. Everything else in the biped's tag stays the Elite's, and
  that is where a living biped's own movement comes from (`s_character_physics_definition` in the 'bipd': the
  standing and crouching heights, radius, mass, pills; the camera heights). The console then draws and animates a
  Spartan where the host has an Elite. What the host decides (hits, damage) is decided on the Elite's shape there;
  the console's own copy of that shape is the Spartan's, so its aim assistance pulls towards the Spartan it draws
  (a head shot aimed at that head may land lower on the host's Elite), and whatever the game times by the unit's
  animation graph (reload, melee, entering a vehicle) runs by the Spartan's animations on the console and by the
  Elite's on the host: not compared, to be watched in a System Link game with a PC as host.

What each machine sees in a mixed game on a map converted without the Elite:

- the console hosts: every player who chose the Elite, on a PC too, is given the Spartan's biped; all machines see
  a Spartan. A PC still draws its own Elite arms and HUD for its own Elite player (its tags are whole);
- a PC hosts: the PC makes real Elite bipeds and PCs see Elites. The console draws each as a Spartan, and its own
  player, if an Elite by choice, has the Spartan's arms and weapon animations and the Elite's HUD colours.

Nothing is changed in a map where every representation is whole (the 128 MB tiers that keep the Elite); a map
without `--drop` is untouched. `--drop-alias none` leaves the character as dropped. `--drop-alias view` is a test:
all of the above but the representation keeps its unit, so that the console as host still makes the Elite's biped
and a split-screen game shows what a console that joined a PC's game would see.

`h3x_verify.py` fails any converted map in which a player representation, a unit a retail representation names, or
a weapon's second first-person interface (when its first has data) leads to a render model or animation graph that
had pages in the retail map and has none now; it names each. The copies are the only bytes of those tags it lets
differ, and only when they are the retail bytes of the element they were copied from. It says nothing about models
dropped on purpose that no player wears (the sky, the flocks, first-person graphs of weapons not on the map).

Not changed: the HUD (the Elite's colours stay for a player who chose the Elite: `chud_get_user_skin_key`), the
binocular zoom sounds, and the armour permutations an Elite's profile names (the Spartan's model has none of those
names; by the code's look-up by name it should show its default armour: not looked at on the rig).

Seen on the rig (Valhalla, tier a without the Elite, the player an Elite by a rig-only switch): without the alias,
no arms, the weapon unposed at the top right, and from outside a weapon floating where the player stands; with it,
the Spartan's arms and weapon exactly (324 draws in the first frame, as a Spartan's; 278 without).

### Other options

- `--sound all|first|none`: sound parts left out get a retail size record of total 0 and
  keep a page to name. By the code (`submit_resource_read`, `find_with_offset`, `find_span`,
  `sound_cache_allocate_and_read_block`) such a part is never read and the sound cache takes
  its own failure path; what the callers above it do with a sound that never arrives was not
  traced.
- `--drop GLOB`: no data for every resource (not sound) of the tags that match. A dropped
  resource keeps its control data; pointers into its parts are fixed up from an empty buffer
  (`get_value_from_fixup`), so they are not clean nulls: whatever follows one faults.
  Animation data is reached only per played animation (`get_animation_data`); no walk over
  all animations at map load was found, but the precache and lobby paths were not traced.

### Checks

- `h3x_texcheck.py`: both maps through the port's own `texture_convert.cpp` compiled for the
  PC: an untouched texture converts to the same bytes; a cut one is, level by level, the
  retail texture's levels; a resampled one is compared with the halved retail level.
- `h3x_nativecheck.py`: a reader of the console's layout written from `xr_texture.c` and
  `xr_bitmap.c` (not from the writer): the word must be one `direct_format` takes, the part
  exactly as long as the layout, and every level the retail level it came from: byte for
  byte when only the order changed, by mean difference when converted.
- `h3x_verify.py` knows which bytes of a changed texture may differ and which parts were left
  out on purpose; `h3x_swapcheck.py` runs the console's byte-order code over every page.

### Figures (retail riverworld; required bytes as the game counts them)

| | bytes necessary | textures | models | animations | BSP | file |
|---|---|---|---|---|---|---|
| retail | 132.93 MB | 93.67 | 21.08 | 14.99 | 3.76 | 109 MB + shared |
| stage 1 | 133.2 MB | 93.5 | 21.0 | 14.9 | 3.8 | 305 MB |
| 2a, 64 | 72.52 MB | 32.69 | 21.08 | 14.99 | 3.76 | 182 MB |
| 2b, see the command | 39.98 MB | 8.02 | 20.21 | 7.99 | 3.76 | 40.7 MB |

The 2b row: `--sound none --ui-side 128 --policy bump=none --side '<the two emblem
sheets>=32' --drop 'objects\characters\elite\*' --drop 'objects\characters\dervish\*'`.
Main menu: 42.16 MB retail, 22.79 MB in 2a.

## The lightmap (for stage 2L and the console's renderer)

- The level is drawn from the lightmap's `render_geometry` ('sLdT' -> per BSP
  `s_scenario_lightmap_bsp_data`, 0x1b4 bytes, +0x130), not the BSP's own: the BSP's
  resource has no data in retail, the two structs share one meshes block, and
  `scenario_structure_bsp_get_render_geometry` picks the lightmap's when the checksums
  match, the mesh counts are equal and both bitmap references are set (keep both).
- A cluster's mesh: `vertex_buffer_indices[0]` declaration 1 (32 bytes), `[1]` declaration 4,
  the lightmap texture coordinate (USHORT2N, value / 65535), same count and order.
- Instanced geometry is lit per placement: `instanced_geometry_lighting[i]` (bucket, probe) ->
  `static_per_vertex_lighting[bucket]` -> a declaration 6 buffer (five 32-bit words a
  vertex: file bytes e, b, g, r, signed; value = byte / 127 x 2^(e/4); word 1 the constant
  term), or one probe of 36 half floats, or `per_instance_lightmap_texcoords` -> a
  declaration 4 buffer. Valhalla: clusters 35,256 vertices per pixel; instances 30,227 per
  pixel, 64,922 per vertex (1.3 MB), 3,121 by probe. The main menu's lightmap is a stand-in.
- The texture: 8 layers = four coefficients in pairs; coefficient i = ((a.rgb + b.rgb - 0.5)
  x 2 - 1) x scale[i] x a.alpha x b.alpha (`geometry_sampling_decode_lightprobe`).
- The five-word buffer is read on the processor too (`geometry_sampling_compute_triangle_sample`
  takes stride / 4 words and uses all five), from the object lighting sampler and from
  `collision_get_surface_material`'s geometry test, so it cannot shrink to one word without
  a change there.

### Stage 2L: the bake (h3x_lightmap.py; on with `--layout console`, `--lightmap-side 0` turns it off)

Every image of a lightmap's coefficients bitmap becomes one 2D texture in the console's layout
(DXT1 with all its levels, or `--lightmap-format r5g6b5`), its side at most `--lightmap-side`
(256): texel = min(1, k x coefficient0 / 4) ^ (1 / 2.2) a colour channel (`--lightmap-gamma`).
Texels no surface uses (both alphas 0) take no part in the reduction and are filled from their
neighbours. k makes the brightest 1% of the lit texels clip; `coefficients_map_scale[0]`
becomes 4 / k (coefficient0 = t x scale[0]) and `coefficients_map_scale[1]` the factor that
makes the 90th percentile of the lit texels 1.0 (the renderer's multiplier). The bitmap's
`bitmap_data` and the resource's description become 2D (depth 1, type 0). The dominant light
bitmap becomes one black 4x4 DXT5 block, 2D, in the 360 layout. A picture of level 0 is
written beside the map (`<map>.lightmap<N>.png`).

Valhalla: 1024x1024x8 -> 256x256 DXT1, 43,704 bytes (10.00 MB required -> 0.05); 84% of the
texels are used; k = 2.689, scale[0] 4.692 -> 1.488, scale[1] 1.085. Its light is not spread
wide: t at the 50th / 75th / 90th / 99th percentile is 0.47 / 0.76 / 0.84 / 1.00, so the
texture is nearly the display's light as it stands (sunlit 0.88 to 0.92, shadows 0.3 to 0.5
as texels): base x texel x scale[1], not x 4.

What still looks at the coefficients bitmap: `render_method_submit.cpp` binds image 0 and,
depth not being 8, sets the packed-lightmap shader switch off (no harm);
`geometry_sampling_sample_lightprobe_bitmaps` decodes only depth 8 or 4, so with depth 1 it
reads nothing and objects get zero coefficients from the level's lightmap until it learns
this texture; `scenario_structure_bsp_has_valid_lightmap_geometry` wants only the references.

`h3x_nativecheck.py` checks the bake: level 0, read with the console's layout, against the
constant term of the retail layers recomputed there (every third texel).

### Per-vertex lighting as colours (h3x_lightmap.rewrite_vertices; on with the bake)

In every 20-byte vertex of the declaration 6 buffers of a baked lightmap's geometry, word 1
(the constant term in the game's packed form) is rewritten as the colour a lightmap texel would
have: file bytes a, r, g, b = 255, min(1, k x c / 4) ^ (1 / 2.2) x 255. The console's loader
reverses each word of that declaration, so in memory it is b, g, r, a at offset 4, stride 20:
an NV2A D3DCOLOR where it lies, scaled by scale[1] like a texel. Words 0, 2, 3, 4 are the
retail words. The game's own decoder of word 1 no longer applies; the linear term is
(byte / 255) ^ 2.2 x scale[0]. `h3x_nativecheck.py` recomputes every vertex from the retail
words. Valhalla: 64,922 vertices in 59 buffers.

### Terrain materials (h3x_terrain.py, `--terrain-side` 256, `--terrain-tiling` 100)

The console draws a terrain material ('rmtr') as A x B x 4 x lightmap x constant: A is the entry
its "diffuse map" query names (postprocess +0x76), tiled by that entry's own scale; B the entry
the "diffuse map green" query names (+0x78), at scale 1, 1. The tool chooses A, makes B and
rewrites the two queries.

The terrain's colour C is the mix of its layers: sum of weight x base map x detail map x 2 over
the sum of the weights. Layers and weights are the game's own (`sample_diffuse_textures`: the
blend map's r, g, b, a over the entries the retail queries at +0x76, +0x78, +0x7a, +0x7e name);
the detail maps (detail_map_m_N for base_map_m_N) are added because in Valhalla the base maps
are grey and the colour is the detail map's. A texture entry (0x18 bytes) names its scale by
its byte +0x15: an index into the real constants (+0x1c, four floats). Maps that repeat go in
as their mean colour (a retail texture's last level is often 4x4 or 8x8, not one texel).

A is the base map of the layer with the largest total weight; where that base map is a
placeholder (4x4 texels or less: the shared `gray_50_percent`), the layer's detail map, with
the detail map's own entry and scale. A layer whose map repeats more than `--terrain-tiling`
times is passed over. The entry and its scale stay retail. B = C / (4 x the mean of A) a colour
channel, a 256x256 DXT1 with all levels in the console's layout, held by a bitmap tag the
console never draws (a bump map without data: `--policy bump=none`), reached through the
lightest other layer's base-map entry, whose scale constant becomes 1, 1, 0, 0. If more than 1%
of B would clip it is divided further and the factor reported. A material whose postprocess
block or constants are shared with another is reported and left, and so are the materials for
which no bitmap tag is free (with the default policy bump maps keep 4x4 texels: none is).
Pictures: `<map>.terrainN.png` (C), `...Nb.png` (B). The colours are not checked independently.
Besides the renderer, only `sample_diffuse_textures` reads those queries of a terrain
(`collision_get_surface_material` uses the blend map's query and the tag's own material list).

The sizes follow from the choice (`h3x_terrain.prepare` runs before the textures are planned,
`h3x_cut.allowances` reads `options.terrain_grain` and `terrain_undrawn`): a bitmap that is A
of some material gets the terrain's size (256) whatever else it is; the other base maps of the
rewritten materials are drawn by nothing and get no data ("terrain undrawn" in the report),
unless a material that is no terrain uses the bitmap too (then what that use allows: 64 as a
base map) or a terrain the tool left as it was does. Blend maps are not touched: they are read
on the processor and stay in the Xbox 360's layout. `h3x_nativecheck.py` checks that every
terrain's blend map has data in that layout and that the two entries a rewritten material's
queries name have data in the console's, the second at scale 1, 1.

Valhalla (6 materials): A is `cliff_rock_base` (riverworld_cliff_blend x4, _ground_water
x15,30), `snow_fluffy` (_distant x40,80 as the detail map of its placeholder layer;
_ground_cliff x15,30), `riverworld_ground_grass_overlay` (_ground x40,80) and `snow_blue_tint`
(_ground_snow x6,12). No data: `cliff_snow_distant_dif`, `riverworld_ground_riversand_dif`.
At 64 through another use: `cliff_rock_base_brown`, `riverworld_cliff_distant_dif`,
`cliff_rock_detail`. The terrains' detail maps (32 a side) are drawn by nothing either, apart
from the one that is A; they were left, about 1 KB each.

### First person (`--fp-side` 128, `--fp-budget` 1.5, `--drop-unplaced-fp`, `--keep-weapons`)

The colour maps (classes base, self_illum, change_color, other) of the first-person arms
(`objects\characters\masterchief\...\fp\fp`) and weapons (`objects\weapons\...\fp_<weapon>`),
found through the models' shaders, may be 128 a side; the arms and the weapons that fill most
of the screen come first while the estimate of what they add stays within the budget.
`--drop-unplaced-fp` gives no data to the first-person animation graphs of weapons the scenario
places nowhere (placements: scenario +0x11c, 0xa8 an element, first short an index into the
weapon palette at +0x128) and `--keep-weapons` does not name. Valhalla: needler, beam rifle and
sentinel beam, 0.33 MB; 48 textures at 128, +0.61 MB.

### Interface art at half size (`--ui-halve N`)

After the `--ui-side` area limit an interface bitmap loses N more levels while its longer side
is over 32 (the console shows 640x480; the art was drawn for 1280x720). A bitmap whose tag
name has "meter" in it is made by the box filter from level 0 at every size (the HUD's meter
shaders compare against its gradient). Valhalla's interface class 2.22 -> 0.92 MB, the main
menu's 10.89 -> 3.25 MB.

### Flocks (`--drop-flocks`)

The scenario's flocks block (+0x60c, 0x48 an element, the creature's palette index at +0x40;
palette at +0x634, 0x30 an entry) is emptied, and the resources of the tags only the flocks'
creatures lead to (walking the tag references from every root but those palette entries; the
'zone' tag's list of resource owners is not a use) get no data. Valhalla: 6 flocks of
butterflies and a fish, 39 tags, 0.17 MB of retail data.

### Valhalla as delivered (local/h3x/riverworld.map)

    h3x_resources.py retail/riverworld.map local/h3x/riverworld.map --sound none --ui-side 128
        --ui-halve 1 --policy bump=none --side '<emblems>=32' --side '<start_menu_emblems_ui>=32'
        --drop 'objects\characters\elite\*' --drop 'objects\characters\dervish\*'
        --drop 'levels\multi\riverworld\sky\*' --drop '<snowbound stars>' --drop '<clouds_altocumulus>'
        --drop-flocks --drop-unplaced-fp

30.95 MB necessary (retail 132.93): models 12.65, animations 7.65, textures 6.89, BSP 3.76;
the file is 36.5 MB. The main menu (`--ui-halve 1` alone): 11.36 MB (retail 42.16).
Conversions are deterministic (the same command gives the same bytes).

`local/h3x/riverworld.next.map` (2026-11-30, the same command with the terrain rules above and
the blend map fix; new deliveries are written as `<map>.next.map` and picked up by whoever
packs the disc): 30.70 MB necessary, textures 6.64; 36,339,712 bytes. The main menu comes out
byte for byte as `mainmenu.map` with the changed tools.

### Not done, and what was found instead

- **Render models have no levels of detail.** Every permutation of every render model of
  Valhalla (682) has mesh_count 1 (region -> permutation, 16 bytes: name, short mesh_index,
  short mesh_count). The permutations are variants: mp_masterchief's armour sets, the
  vehicles' damage states. Retail bytes of vertex and index buffers: first permutations
  10.84 MB, the others 6.39 MB. Two possible cuts, neither built: pointing the other
  permutations at the first one's mesh and emptying the meshes nothing points at (about 3 MB
  after the strip; damaged vehicles look whole, every Spartan wears the default armour), or a
  mesh simplifier.
- Trimming animations inside a graph (masterchief's is 229 resources, 5.27 MB): a substitute
  animation has to agree with the tag's frame count and codec; the 'jmad' layout was not read.
- An independent check of the terrain textures' colours; the callers above the sound cache
  and the precache paths for dropped resources were not traced; no starting-weapon table was
  found to check `--keep-weapons` against.

## Stage 3: what else Valhalla needs

After 2b the textures are a fifth of what is required. The geometry strip is another tool's
(h3x_geometry.py, notes in H3X_GEOMETRY.md); h3x_resources.py calls its plan, build and patches
(`strip_geometry`) and its default classes are on. Valhalla with everything (the command of
the figures above, the strip and the bake): 32.48 MB necessary: models 12.82, animations 7.99,
textures 7.91, BSP 3.76; file 35.3 MB.
