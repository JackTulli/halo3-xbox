/* xr_sprite.inl: generated from xr_sprite.vp by port/xbox/render/programs/build.sh. Do not edit. */
// XR_SPRITE.VP
//
// The particles' sprites (xr_particles.c, build 98): four corners a sprite, worked out on the processor, with a colour
// for each (the particle's, its fog and its fade already in it) and a second one: red, green and blue the light the
// air adds in front of it, alpha its alpha map's black point. Loaded over the end of the program memory while sprites
// are drawn (xr_state_overlay_program).
//
// c[76] to c[79]  world to clip space, a row each (the game's view and projection)
// c[80]           clip space to the frame buffer: the x, y and depth scales; w 0
// c[81]           the frame buffer's offsets (w 0)
// c[82]           the second texture's coordinate: the frame's (v[TEX0]) times x, plus the sprite's own corner (v[TEX1],
//                 0 or 1) times y; z 0, w 1
0x00000000, 0x00d5801b, 0x0836186c, 0x283007f8,
0x00000000, 0x00d5a01b, 0x0836186c, 0x243007f8,
0x00000000, 0x00d5c01b, 0x0836186c, 0x223007f8,
0x00000000, 0x00d5e01b, 0x0836186c, 0x213007f8,
0x00000000, 0x0056001b, 0x3436186c, 0x2e3007f8,
0x00000000, 0x0600001b, 0x08361300, 0xd01807f8,
0x00000000, 0x0096201b, 0x3400286c, 0x3070e800,
0x00000000, 0x002000ff, 0x3436106c, 0x20701800,
0x00000000, 0x0020121b, 0x0836106c, 0x2070f848,
0x00000000, 0x0056521b, 0x0814186c, 0x2f0007f8,
0x00000000, 0x0096541b, 0x08b4186c, 0x1f0007f8,
0x00000000, 0x0076401b, 0x043612ac, 0x3070f850,
0x00000000, 0x0020061b, 0x0836106c, 0x2070f818,
0x00000000, 0x0020081b, 0x0836106c, 0x2070f821,
