# The original Xbox renderer

Our own renderer on the NV2A, in Direct3D 8 style: a fixed set of NV2A vertex programs and register-combiner setups
over pbkit, after JackTulli/halo-ce-universal's `port/xbox/src/d3d8_nv2a.c`. It is fed from the game's own data at a
few seams in the game's render code. It is not an emulation of the Xbox 360's GPU: the game's Xenos shaders never run.

Materials are simplified to fit 64 MB and a 733 MHz CPU (port/xbox/PLAN.md): base texture × baked lighting, alpha blend
or alpha test, fog. Water is a static semi-transparent surface. There are no dynamic lights, shadows, HDR, bloom,
lens flares, GPU particles or post-processing.

## How the game draws (paths relative to the repository)

- **Frame.** `main_render` (`tu/blamlibxbox/main_render.cpp:1368`): `c_rasterizer::begin_frame`, then
  `main_render_game` or `main_render_pregame`, then `c_rasterizer::end_frame` (`rasterizer_xenon_main.cpp:314`,
  resolve + Swap). The single-thread path is `c_rasterizer::dispose` (`rasterizer_main.cpp:305`): main_loop_body →
  publish → render on one thread, which is what the console uses.
- **Player view.** `c_player_view::render` (`tu/graphicslibxbox/render_objects.cpp:2265`): water part list, tiling,
  albedo pass, static lighting pass, shadows, dynamic lights, first person, composite, water, patchy fog, transparents
  (`render_transparents.cpp:63`), bloom, lens flares, post-processing, then HUD (`chud_draw_screen`) and GUI
  (`user_interface_render_windows`).
- **Sky** is objects (`scenario_sky.cpp:54`), drawn by the object path.
- **One draw function for meshes.** `render_mesh_part` (`render_mesh.cpp:128`), reached through
  `render_method_submit_draw_mesh_part` (`render_method_submit.cpp:373`) from the structure
  (`render_structure.cpp:1631`, `:1711`), objects (`render_objects.cpp:1012`) and first person
  (`render_player_view.cpp:1740`). Transforms and lighting are not parameters; they sit in vertex-shader constants:
  - c0-c3 view-projection and c4-c7 camera, from `render_setup_window` (`render.cpp:429`);
  - c12-c14 position/UV compression (`model_skinning.cpp:162`);
  - c16+ the skinning palette, 3 float4 rows per node (`render_mesh.cpp:97`).
  The mesh (`s_mesh`) gives the vertex buffers (stream 0, lightmap UV stream), the vertex type and the parts (material
  index, index range).
- **Materials.** A render method's diffuse map, frame and UV transform:
  `postprocess->query_texture_transform(_runtime_queryable_property_diffuse_map, ...)`
  (`render_method_definitions.cpp:57`). Blend mode at postprocess +0x68, flags +0x6c (bit 2 alpha test). Terrain
  (rmtr) blends four materials and needs its own rule.
- **Vertex formats** (`rasterizer_vertex_definitions.cpp`): world float3 position / float2 UV / dhenn3 normals;
  rigid and skinned ushort4n position, ushort2n UV, ubyte4 indices + ubyte4n weights; lightmap UVs ushort2n in a
  second stream. The NV2A has no normalized ushort, dhenn3/dec3n or half floats: the converter rewrites them.
- **UI, HUD, text** use no render methods:
  - GUI bitmap widgets: four 20-byte `rasterizer_vertex_screen` (x, y, u, v, ARGB) in pixels,
    `rasterizer_draw_dynamic_screen_quad` (`rasterizer_dx9_dynamic_geometry.cpp:1055`), explicit `rasg` shader
    (2 default, 63 emblem, 88 custom bitmap), widget blend mode 0-12, depth off.
  - Text: glyphs in a 512×512 texture (bitmap format 17, `rasterizer_text.cpp:652`, `LockRect` at `:1071`), two
    triangles per glyph in clip space (`:1205`), SRCALPHA/INVSRCALPHA.
  - HUD: `chud_apply_render_data` (`chud_draw.cpp:719`, colours PS c24-c29, scalars c30-c31, texture transform VS
    c32) and `chud_draw_widget_geometry` (`:1844`, 16-byte `chud_simple` quads, anchor basis VS c19-c22 = the curved
    HUD transform, done by our vertex program instead).
  - Model widgets draw through the texture camera into a render target: blank without targets.
- **Resources.** `tag_d3d_vertex_buffer_fixup` / `tag_d3d_index_buffer_fixup` (`tag_vertex_buffers.cpp:11`/`:25`),
  `tag_d3d_texture_fixup` / `_interleaved_fixup` (`bitmap_group_xenon_interop.cpp:145`/`:156`); texture headers live in
  52-byte slots (an Xbox D3D8 header is 20 bytes). Runtime creation: `c_rasterizer_texture_ref::allocate`
  (`rasterizer_textures_cache.cpp`), `c_d3d_resource_allocator::create_*` (`rasterizer_d3d_allocations.cpp`).

## The seams we replace

Upstream's null device (the Xenon `d3d9.h` plus a shadow `D3DDevice`) stays: nine game units write the device structure
directly, and their writes land there harmlessly. Only the replaced functions drive the NV2A.

| Seam | What the Xbox version does |
|---|---|
| `c_player_view::render` | forward pass: viewport, clear, fog, opaque structure, opaque objects, first person, decals, static water, transparents (the game's sort), HUD and GUI; no tiling, shadows, lights, bloom, flares or post-processing |
| `create_frame_textures`, GPU simulations and blits in `main_render_game` | removed |
| `rasterizer_xenon_main.cpp` (whole unit) | NV2A start, begin/end frame (flip), clear, no tiling or command-buffer cache |
| `rasterizer_render_targets.cpp` setters | one back buffer and one depth buffer; resolves do nothing |
| `render_mesh.cpp` (whole unit) + `render_setup_window`, `render_mesh_submit_compression`, `render_method_submit_draw_mesh_part`, `render_objects_set_lighting_constants` | read the mesh part, its material and the constants; draw with our programs |
| material cache (new) | per render-method tag: base bitmap, frame, UV transform, blend mode, alpha test, lightmap |
| `rasterizer_states.cpp` setters, `rasterizer_primitives.cpp`, `set_vertex_stream` | NV2A state; `set_explicit_shaders` → combiner presets |
| screen quads (`rasterizer_dx9_dynamic_geometry.cpp`, ~200 lines), text (`rasterizer_text.cpp` begin_rendering + glyph upload) | textured quads and glyph triangles |
| HUD (`chud_apply_render_data`, `chud_draw_widget_geometry`, `chud_draw_set_shaders`, blips) | quads with the curved-HUD transform in a vertex program; meters by alpha test |
| resource fix-ups (`tag_vertex_buffers.cpp`, `bitmap_group_xenon_interop.cpp`, `bitmap_xenon.cpp`, `rasterizer_textures_cache.cpp`, `rasterizer_d3d_allocations.cpp`) | NV2A texture and buffer headers over converted data |
| stubbed | `particle_block.cpp`, `contrail_gpu.cpp`, `light_volume_gpu.cpp`, most of `render_water.cpp`, lens flares, lightmap shadows, screen post-processing, depth of field, patchy fog, occlusion queries |

Kept as the game has it: visibility, object and structure submission, transparency sorting, CPU object lighting
(reduced to ambient + dominant light), decal geometry, chud and GUI widget logic, the font cache, draw_string,
tag-resource paging, `render_method_definitions.cpp`.

## Risks

- The skinning palette uses up to 70 nodes (c16-c227); the NV2A has 192 vertex constants: big skeletons are split or
  skinned on the CPU.
- Converting vertex and lightmap formats costs memory; the converter does it offline.
- The single-thread path still mirrors game-state region 3 every frame (memory and time).

## Decisions (the user's, 2026-11-27)

- **640x480.** The game renders at the console's resolution (`HALO3_RESOLUTION=640x480`, upstream's custom
  resolution; `c_rasterizer::render_globals`), not the Xbox 360's 1152x640.
- **No shadows, for now.** The objects' shadow pass is off at the game's own switch
  (`render_lightmap_shadows_enabled`, set in the shell override) and the shadow map has no memory.
- **No HDR.** The Xbox 360 draws the scene into two targets of different exposure and combines them (with bloom,
  the tone curve and exposure adaptation). The console draws one ordinary 8-bit frame straight to the NV2A's
  back buffer: none of those targets, passes or post-processes exists here, and a material that relied on the
  tone curve gets a plain scale in its combiners instead.
- **The game's render surfaces have no memory.** Every one of them lies on the console layer's scratch window
  (`port/xbox/override/tu/graphicslibxbox/rasterizer_render_targets.cpp`, `xbox_scratch_window` in
  `port/xbox/src/nx_kernel.c`): never read one as a texture. Effects that draw to a surface and then sample it
  (distortion, water, depth of field) are dropped or get a small NV2A target of their own.
