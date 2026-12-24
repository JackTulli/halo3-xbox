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
the shadow device: explosions, impacts, dust, sparks and mist drew nothing. The same holds for the contrails
(`contrail_gpu.cpp`), the light volumes (`light_volume_gpu.cpp`) and the beams, which are still not drawn.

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
vertices: a rectangle facing the screen and turned by the particle's rotation, or lying along its flight (sparks,
directional dust), or flat on the ground, by the definition's billboard style. Particles the game moves itself (the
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

Colours: the tags' are the Xbox 360's, brighter than white where a flash is to bloom (a plasma spark is 1.3, 2.1,
4.8; a grenade's flash 25, 25, 25). They are brought down to what a byte holds with the hue kept; for the blends
that add light, up to four times of what was lost goes into the sprite's alpha.

Blend modes (the material's `alpha_blend_mode`): alpha blend, additive, premultiplied alpha, add source times source
alpha, maximum, inverse alpha as they are; add source times destination alpha as add source times source alpha (the
frame buffer keeps no alpha); opaque as alpha blend. Multiply and double multiply: build 98,
below.

Costs: 24 bytes a vertex, four a particle, room for two views of every particle (a split screen draws them once a
view, turned to each camera; a third and fourth view get what room is left), two blocks: 96 KB at 256 particles,
40 KB at 96; the pool and the looks are 60 KB of the program's zeroed data.

## Build 98: smoke that is smoke, not squares

The sprites have a vertex program and register combiners of their own (`xr_sprite.vp`, `xr_particles.c`), because the
mesh path's texture-times-colour drew many of them as squares:

- Palettes: most of Halo 3's smoke, fire and dust sheets are numbers into a palette (the material's albedo options
  2, 3 and 5), whose row moves with the particle's age. The numbers were drawn as grey pictures. They now go through
  the NV2A's own palettes, a few rows of each kept in GPU memory.
- The black point (the eighth per-particle property): the texture's alpha is eaten from its faint edges inward, which
  is how the smoke dissolves; the combiners take it off and stretch what is left.
- The multiplying blends (an explosion's darkening smoke) fade toward white, or grey for the double one, by the alpha.
- Frames do not bleed into each other: a frame's rectangle is taken half a texel in.
- The Xbox 360 faded a cloud where it met the ground, from the depth buffer; this GPU cannot read its own. A cloud's
  corners below the ground it was born on fade instead, and one the camera is about to pass through thins out.
- The air's fog is in the sprites' colours.
- What only bends the picture behind it (a heat haze) is not drawn: without that picture it was a square.
- The maps carry the sheets larger (the smoke plates' frames 128 texels on 128 MB, 64 on 64 MB; before: 32).

## Not done

- Particle models (3D debris: `flags2 & 0x8000`), contrails, light volumes, beams. Each has its own GPU path in the
  game (`contrail_gpu.cpp`, `light_volume_gpu.cpp`: rows written to the GPU and moved there, as the particles were)
  and would take a seam of its own like this one.
- Lighting of particles from the lightmap: none beyond the game's own tint, which is missing so far (above).
- The soft fade against the scene's own depth, distortion, the far fade of a particle system.
- A function that depends on a particle's own random numbers is sampled for the emitter's first particle and used
  for all of that emitter's particles (the size, the starting turn and a for-life frame are each particle's own).
- The animated frame rate (`m_animation_rate`): a particle's frame is its for-life frame or the frame function of
  its age.
- First person particles are drawn with the view's projection, not the first person model's narrower one.
