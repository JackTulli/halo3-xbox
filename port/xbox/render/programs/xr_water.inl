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
// c[83]           the eye's position; how far from it the waves begin to flatten (w)
// c[84] to c[86]  the matrix's rows (w 0)
// c[87]           (0, 0, 0, 1) (an instruction reads one constant: it is copied to a register first)
// c[88]           the normal map's v, as c[82]
//
// (build 108) The air between the water and the eye: xr_mesh.vp's fog, line for line (c[59] to c[64]).
//
// The way to the eye, and the rows of the matrix from the map to the world. (Build 108) Past a distance the waves
// flatten, by one over it: from afar their texture's repeats stood in rows.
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
0x00000000, 0x0020061b, 0x0836106c, 0x2070f818,
0x00000000, 0x0073601b, 0x0836106c, 0x3e4007f8,
0x00000000, 0x00a0001b, 0x4436886c, 0x214007f8,
0x00000000, 0x0800001b, 0x08361301, 0x105807f8,
0x00000000, 0x009360ff, 0x4400abfc, 0x345007f8,
0x00000000, 0x01560055, 0x55fe186c, 0x245007f8,
0x00000000, 0x0093a0aa, 0x08001954, 0x325007f8,
0x00000000, 0x015600aa, 0x55fe186c, 0x225007f8,
0x00000000, 0x0053a0aa, 0x5576186c, 0x2c6007f8,
0x00000000, 0x0a00001b, 0x08361001, 0x907207f8,
0x00000000, 0x0a00001b, 0x08361101, 0x908207f8,
0x00000000, 0x0053c0aa, 0x7400186c, 0x227007f8,
0x00000000, 0x0093c0aa, 0x84aa1aa9, 0xd27007f8,
0x00000000, 0x004000aa, 0x74aaa86c, 0x227007f8,
0x00000000, 0x0a00001b, 0x08361201, 0xd07207f8,
0x00000000, 0x002000aa, 0x7436106c, 0x20708828,
0x00000000, 0x00b3801b, 0x4436186c, 0x289007f8,
0x00000000, 0x00400000, 0x9400a86c, 0x289007f8,
0x00000000, 0x00938000, 0x94012bfc, 0x349007f8,
0x00000000, 0x0093c000, 0x95541bfc, 0x329007f8,
0x00000000, 0x0800001b, 0x08361202, 0x509107f8,
0x00000000, 0x004000ff, 0x95ff286c, 0x28a007f8,
0x00000000, 0x00400000, 0xa5ff286c, 0x229007f8,
0x00000000, 0x0053e055, 0x95fe186c, 0x28a007f8,
0x00000000, 0x009400aa, 0x95fe1802, 0x98a007f8,
0x00000000, 0x0800001b, 0x08361002, 0x90a407f8,
0x00000000, 0x0053e055, 0x9436186c, 0x2eb007f8,
0x00000000, 0x009400aa, 0x9436186e, 0xdeb007f8,
0x00000000, 0x0040001b, 0xb4ab486c, 0x2070e820,
0x00000000, 0x0036e01b, 0x0c36106c, 0x2f4007f8,
0x00000000, 0x0076601b, 0x0c36146c, 0x2f0007f8,
0x00000000, 0x00a0001b, 0x0436086c, 0x241007f8,
0x00000000, 0x0800001b, 0x08361100, 0x501407f8,
0x00000000, 0x00566055, 0x15fe186c, 0x241007f8,
0x00000000, 0x01200055, 0x15fe886c, 0x241007f8,
0x00000000, 0x00568055, 0x1436186c, 0x2f6007f8,
0x00000000, 0x00800000, 0x0436886d, 0x9070f850,
0x00000000, 0x0056a055, 0x1436186c, 0x2f6007f8,
0x00000000, 0x00800055, 0x0436886d, 0x9070f858,
0x00000000, 0x0096c0aa, 0x0436886c, 0x3070f861,
