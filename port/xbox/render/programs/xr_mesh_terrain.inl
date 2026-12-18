/* xr_mesh_terrain.inl: generated from xr_mesh_terrain.vp by port/xbox/render/programs/build.sh. Do not edit. */
// XR_MESH_TERRAIN.VP
//
// A terrain's second pass (xr_mesh.c, h3_terrain.py): the world mesh drawn
// again over its first pass (xr_mesh.vp), with four textures at the
// vertex's own texture coordinate, each times its own scale: the layer weights
// (o[TEX0]) and up to three layers' maps (o[TEX1] to o[TEX3]).
//
// The position is xr_mesh.vp's to the bit, so that the second pass's
// depth equals the first's and the depth test (less or equal) lets it through:
// for a world mesh that program's sign repair adds 0, its scale and offset
// give (x, y, z, 1) and its node is the identity, so the vertex as it is
// (three floats; the GPU makes w 1) goes into the same four dot products.
//
// c[59] to c[62]   xr_mesh.vp's fog: this pass fades to grey (its blend's
//                  "nothing") as the first pass fades to the fog's colour, so
//                  it takes only the transmittance
// c[76] to c[81]   xr_mesh.vp's: world to clip space, the frame buffer's
//                  scales and offsets
// c[86], c[87]     the weights' and the first layer's scale: (u, v, 0, 1)
// c[94], c[95]     the second and third layers' scales, likewise
// (a world vertex's texture coordinate is (u, v, 0, 1): each product is the
// scaled coordinate with q 1; no offsets)
// the transmittance, as xr_mesh.vp works it out
0x00000000, 0x00f5801b, 0x0836186c, 0x283007f8,
0x00000000, 0x00f5a01b, 0x0836186c, 0x243007f8,
0x00000000, 0x00f5c01b, 0x0836186c, 0x223007f8,
0x00000000, 0x00f5e01b, 0x0836186c, 0x213007f8,
0x00000000, 0x0056001b, 0x3436186c, 0x2e3007f8,
0x00000000, 0x0600001b, 0x08361300, 0xd01807f8,
0x00000000, 0x0096201b, 0x3400286c, 0x3070e800,
0x00000000, 0x002000ff, 0x3436106c, 0x20701800,
0x00000000, 0x0056d21b, 0x0836186c, 0x2070f848,
0x00000000, 0x0056f21b, 0x0836186c, 0x2070f850,
0x00000000, 0x0057d21b, 0x0836186c, 0x2070f858,
0x00000000, 0x0057f21b, 0x0836186c, 0x2070f860,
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
0x00000000, 0x002000aa, 0x7436106c, 0x20708829,
