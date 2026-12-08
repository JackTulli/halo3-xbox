/* xr_water.inl: generated from xr_water.vp by port/xbox/render/programs/build.sh. Do not edit. */
// XR_WATER.VP
//
// A level's water, the full way (xr_water.c): a moving normal map over the
// surface, and through it the reflection of a cube map of the sky, a pixel at a
// time (the NV2A's dot-product reflection: Direct3D 8's texm3x3vspec).
//
// The vertex is a world position (three floats) and a colour whose alpha is
// how much of the water's own colour covers what lies under it there.
//
// Stage 0 reads the normal map at the world position's x and y, turned so that
// the map's x lies along the wind, scaled and moved. Stages 1 to 3 get the rows
// of the matrix that turns the map's normal into a world direction (the water
// lies flat: the map's x and y turned back and scaled by the waves' height, z
// as it is) with the vector from the vertex to the eye in their fourth
// components, as that reflection wants them.
//
// c[76] to c[79]  world to clip space, a row each (the game's view and projection)
// c[80]           clip space to the frame buffer: the x, y and depth scales (w 0)
// c[81]           the frame buffer's offsets (w 0)
// c[82]           the normal map's u: the world position's x, y, z scales, and the offset
// c[83]           the eye's position (w 0)
// c[84] to c[86]  the matrix's rows (w 0)
// c[87]           (0, 0, 0, 1) (an instruction reads one constant: it is copied to a register first)
// c[88]           the normal map's v, as c[82]
0x00000000, 0x00d5801b, 0x0836186c, 0x283007f8,
0x00000000, 0x00d5a01b, 0x0836186c, 0x243007f8,
0x00000000, 0x00d5c01b, 0x0836186c, 0x223007f8,
0x00000000, 0x00d5e01b, 0x0836186c, 0x213007f8,
0x00000000, 0x0056001b, 0x3436186c, 0x2e3007f8,
0x00000000, 0x0600001b, 0x08361300, 0xd01807f8,
0x00000000, 0x0096201b, 0x3400286c, 0x3070e800,
0x00000000, 0x002000ff, 0x3436106c, 0x20701800,
0x00000000, 0x00d6401b, 0x0836186c, 0x20708848,
0x00000000, 0x00d7001b, 0x0836186c, 0x20704848,
0x00000000, 0x0076601b, 0x0c36146c, 0x2f0007f8,
0x00000000, 0x0036e01b, 0x0c36106c, 0x2f4007f8,
0x00000000, 0x00968000, 0x0436886c, 0x3070f850,
0x00000000, 0x0096a055, 0x0436886c, 0x3070f858,
0x00000000, 0x0096c0aa, 0x0436886c, 0x3070f860,
0x00000000, 0x0020061b, 0x0836106c, 0x2070f819,
