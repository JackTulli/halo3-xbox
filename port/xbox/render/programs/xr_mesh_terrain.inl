/* xr_mesh_terrain.inl: generated from xr_mesh_terrain.vp by port/xbox/render/programs/build.sh. Do not edit. */
// XR_MESH_TERRAIN.VP
//
// A terrain's second pass (xr_mesh.c, h3_terrain.py): the world mesh drawn
// again over its first pass (xr_mesh_lit.vp), with four textures at the
// vertex's own texture coordinate, each times its own scale: the layer weights
// (o[TEX0]) and up to three layers' maps (o[TEX1] to o[TEX3]).
//
// The position is xr_mesh_lit.vp's to the bit, so that the second pass's
// depth equals the first's and the depth test (less or equal) lets it through:
// for a world mesh that program's sign repair adds 0, its scale and offset
// give (x, y, z, 1) and its node is the identity, so the vertex as it is
// (three floats; the GPU makes w 1) goes into the same four dot products.
//
// c[76] to c[81]   xr_mesh.vp's: world to clip space, the frame buffer's
//                  scales and offsets
// c[86], c[87]     the weights' and the first layer's scale: (u, v, 0, 1)
// c[94], c[95]     the second and third layers' scales, likewise
// (a world vertex's texture coordinate is (u, v, 0, 1): each product is the
// scaled coordinate with q 1; no offsets)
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
0x00000000, 0x0057f21b, 0x0836186c, 0x2070f861,
