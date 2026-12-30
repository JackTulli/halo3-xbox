/* xr_2d.inl: generated from xr_2d.vp by port/xbox/render/programs/build.sh. Do not edit. */
// XR_2D.VP
//
// The 2D vertex program (xr_2d.c): screen quads for the menus, the HUD and text.
//
// v[OPOS] the position (clip space as the game's screen vertices give it, or
// pixels: the two constants below decide), v[COL0] the colour, v[TEX0] the
// texture coordinate, of both stages.
//
// c[0] and c[1] the position's scale and offset to the NV2A's screen (a vertex
// program outputs pixels and depth units itself: xr_core.c, the viewport), with
// c[0].w 1 and c[1].w 0 so the vertex's w (1) passes through; c[2] the tint;
// c[3] and c[4] the texture coordinate scales of stages 0 and 1 (1, or the
// texture's size for a linear texture, which is addressed in texels).
//
// One constant and one vertex attribute an instruction: the NV2A's limit.
0x00000000, 0x004c001b, 0x0836186c, 0x2f0007f8,
0x00000000, 0x006c201b, 0x0436106c, 0x3070f800,
0x00000000, 0x004c461b, 0x0836186c, 0x2070f818,
0x00000000, 0x004c721b, 0x0836186c, 0x2070f848,
0x00000000, 0x004c921b, 0x0836186c, 0x2070f851,
