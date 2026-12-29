# Particles on the original Xbox

`xr_particles.c` and the hook in `hooks/tu/graphicslibxbox/particle_block.cpp`. Setting: `HALO3_XBOX_PARTICLES` =
how many particles are kept and drawn at a time (0 none, up to 512); unset or `auto` is 256, and 96 on a console of
64 MB (`xbox_memory_small()`). `HALO3_XBOX_PARTICLES_DEBUG=1` logs each emitter's look as it first arrives;
`HALO3_XBOX_FX_LOG_FRAMES` sets how many frames lie between the log's `particles:` lines (600).

## Why there were none

Halo 3's particles live on the Xbox 360's GPU. An emitter (`c_particle_emitter::spawn_particle`) works out a new
particle on the processor and writes its start into a vertex buffer (`particle_block_queue_gpu_particle`); a vertex
shader then moves every particle each frame and writes the result back to memory (the Xbox 360's memory export), and
another turns each into a sprite, evaluating the tags' functions for its colour, alpha, size and frame. The console's
renderer has no memory export and runs none of the game's shaders, so the whole of `particle_block.cpp` ran against
the shadow device: explosions, impacts, dust, sparks and mist drew nothing. The same held for the contrails
(`contrail_gpu.cpp`), the light volumes (`light_volume_gpu.cpp`) and the beams ("Trails, beams and light volumes" below).

## What is done

The emitters stay the game's: what is born, where, how fast, how long it lives, its size and its colour are worked
out by the game's own code on the processor, as before. At the seam where a new particle went to the GPU, the hook
hands it to the renderer (`xr_game_particle_spawn`):

- its position, velocity, age and lifespan, its spin, its own tint (`c_particle`);
- its size, its starting turn and (where the tags give a particle one frame for life, as the smoke plates do) its
  frame, evaluated for that particle with the game's own evaluator (`c_editable_property`, `c_particle_state_list`);
- with an emitter's first particle, the emitter's "look" (`xr_game_particle_look`): the particle definition's
  ('prt3') texture, blend mode, billboard style, sprite rectangle and frame rectangles; gravity, drag and spin drag
  from the emitter's physics controller; and the tags' functions for scale, alpha, tint x colour x intensity, frame
  and aspect ratio over a particle's life, sampled at nine ages.

A third of Valhalla's particles belong to systems whose particles live in their emitter's own space (the system
definition's coordinate system; the man cannons' are such): the Xbox 360's shader moved them into the world by the
emitter's matrix every frame (`c_particle_emitter_gpu::render`), and by the camera's too for a first person effect.
The hook puts such a particle into the world once, when it is born, with the emitter's matrix of that moment (and
the last frame's first view's camera for a first person effect): it does not follow an emitter that moves on.

A particle's own alpha (`c_particle::m_color.alpha`) is NOT an opacity: `c_particle_definition::initialize_particle`
starts it at nothing and adds the lightmap tint's alpha to it, for the Xbox 360's shader. The opacity is the product
of the emitter's alpha function and the definition's, both in the look. (Taken as an opacity, it hid every particle.)
The own tint is white, times the lightmap's tint and the diffuse light probe where the definition asks for them;
this console's game has no light probes to give yet, which makes that tint black: a black own tint is drawn as white.

The renderer keeps the particles in a pool, steps them once a frame as the game steps the particles it keeps on the
processor (`c_particle_controller::update_particles_physics`: gravity, drag, spin drag), and draws each as four
vertices: a rectangle turned by the particle's rotation in the plane of the definition's billboard style, as the
engine's vertex shader made it (`billboard_basis`; `sprite_axes` here): facing the screen, facing the eye, along the
flight (sparks, directional dust), upright, flat on the ground, or in the planes of the emitter. Particles the game moves itself (the
ones that collide) are handed over again every frame and drawn as they are.

Which particles are kept: a level's own emitters work everywhere at once (Valhalla's two man cannons and its
waterfall bear about two hundred particles a second between them), so a new particle is kept only if one of the last
frame's views could see it: not behind its camera, inside a field of view of some 110 degrees, and not smaller than
most of a pixel (`xr_game_particle_in_view`). The hook asks that before it evaluates anything for the particle.
When the pool is full a new particle takes the place of the one nearest its end, if any is past half its life; else
it is turned away (both counted in the log's line).

Drawing: after the view's transparents; a look at a time, the alpha-blended looks first, farthest particle first,
then the ones that add light; through the mesh path (`xr_mesh_draw`: world vertices, a colour a vertex, texture times
colour), depth read and not written, both faces, the material's own blend mode. The vertices are written every frame
into two blocks of contiguous memory in turn (the GPU draws the frame before from the other) with non-temporal
stores, as the water's waves are.

Palettes: half of the definitions (328 of 658: blood, fire, plasma, explosions, muzzle flashes) are palettized. Their
base map holds no colours but places in a palette, a second small texture, which the Xbox 360's pixel shader read
next: across by the place, down by the emitter's palette function. (Drawn as they were, they were grey pictures.) The
NV2A's texture units do that look-up themselves: the base map, one byte a texel, is read as a palettized texture
(`xr_state_texture_palette`) with one row of the palette, 256 colours of 32 bits. Sprites with the same row lie
together, a draw a row. It looks up before it filters, the Xbox 360 after: a near sprite's edges between two far
places are a mix of their colours. The converter writes the palettes for this (`tools/h3x_particles.py`: 256 colours a
row, at most eight rows, in the display's terms); a map converted before it draws the palettes that are 256 colours of
32 bits as they come, and the rest grey. The materials with an alpha map of their own (options 3 and 5) read it
beside.

Alpha maps: a sprite's shape. The options with a billboard's (1 and 3) lay it over the whole sprite, whatever frame the
base map shows, so it has coordinates of its own, the sprite's corners (`particles.corners`, in the place of a
lightmap's in the vertex program). The fireballs and the thick smoke, twenty to thirty materials a map, need that:
their frames lie anywhere on one repeating picture (corners up to seven pictures away, some mirrored), not in a grid.
(Drawn with the base map alone, as they were until 2026-12-26, each was a hard-edged square.) A sprite whose alpha map
has no pixels is not drawn, and the log says why.

Colours: the tags' are linear light and go to the display's terms, as the textures are; they are the Xbox 360's, brighter than white where a flash is to bloom (a plasma spark is 1.3, 2.1,
4.8; a grenade's flash 25, 25, 25). They are brought down to what a byte holds with the hue kept; for the blends
that add light, up to four times of what was lost goes into the sprite's alpha.

Blend modes (the material's `alpha_blend_mode`): alpha blend, additive, premultiplied alpha, add source times source
alpha, maximum, inverse alpha as they are; add source times destination alpha as add source times source alpha (the
frame buffer keeps no alpha); opaque as alpha blend. Multiply and double multiply (an explosion's darkening smoke): the
Xbox 360's shader faded such a sprite to white where its alpha ended; with an alpha map it is drawn by a blend that
does the same (`XR_BLEND_MULTIPLY_FADED`), without one it is NOT drawn. Nor are the distortion sprites, whose picture
is a normal map that bends what is behind them.

Costs: 24 bytes a vertex, four a particle, room for two views of every particle (a split screen draws them once a
view, turned to each camera; a third and fourth view get what room is left), two blocks: 104 KB at 256 particles,
40 KB at 96; the pool and the looks are 60 KB of the program's zeroed data.

## Trails, beams and light volumes

What falls burning, a rocket's tail, wingtips ('cntl'); a cannon's beam, sentinels ('beam'); headlights, engines, a plasma
bolt's glow, gravity lifts ('ltvl'). `xr_trails.h`; the hook is at the end of `override/tu/blamlibxbox/contrails.cpp`, which
works out the tags' functions with the game's evaluators. The shapes and numbers are the engine's shaders'
(`contrail_render.hlsl`, `contrail_update.hlsl`, `beam.fx`, `light_volume.fx`). A trail's points are kept and moved here, as the
Xbox 360's memory export kept them; a light volume is a row of round sprites, as many as show no beads. They become quads in
the particles' own vertex blocks after the particles, so a view has room for as many as the particles leave (192 quads for both
on a console of 64 MB): what does not fit is not drawn, and the log's `strips:` line counts it. Of the levels tried only The
Covenant's opening fills it (about 8 of 57 strips a frame left out). 24 KB for the trails' points on a console of 64 MB, 64 KB on
one of 128. Their palettes are the converter's too (`tools/h3x_particles.py`). `HALO3_XBOX_STRIPS=0` leaves them all out.

Seen on a 64 MB console: the headlights of Tsavo Highway, the streaks over The Covenant's island. No beam yet.

## Not done

- Particle models (3D debris: `flags2 & 0x8000`): a GPU path of their own in the game, which would take a seam like this
  one.
- Multiply-blended sprites without an alpha map, and distortion (above).
- The emitter's "alpha black point" (the eighth of its per-particle properties: the Xbox 360's shader ate the
  texture's alpha away from its faint edges inward as that rose, which is how its smoke dissolves): a sprite here
  only fades.
- Lighting of particles from the lightmap: none beyond the game's own tint, which is missing so far (above).
- The soft fade where a sprite meets the scene (it reads the depth buffer), the near and far fades of a particle
  system, per-particle fog.
- A function that depends on a particle's own random numbers is sampled for the emitter's first particle and used
  for all of that emitter's particles (the size, the starting turn and a for-life frame are each particle's own).
- One-shot and backwards animation, and motion blur: no map uses them.
- First person particles are drawn with the view's projection, not the first person model's narrower one.
