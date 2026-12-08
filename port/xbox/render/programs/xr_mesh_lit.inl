/* xr_mesh_lit.inl: generated from xr_mesh_lit.vp by port/xbox/render/programs/build.sh. Do not edit. */
// XR_MESH_LIT.VP
//
// The game's world and rigid meshes under a lightmap (xr_mesh.c): xr_mesh.vp,
// and a second texture's coordinates from another vertex buffer (v[TEX1]: two
// unsigned 16-bit numbers, 0 to 65535 across the texture), repaired of their
// sign and scaled as the packed numbers are.
//
// The vertex's own texture coordinate goes out a second time as it is, before
// the material's transform (o[TEX2]): a terrain's colour map lies once over
// the mesh while its detail map (the first texture) repeats.
//
// And a third time (o[TEX3], h3_terrain.py): a terrain's layer weights (the
// renderer's copy of its blend map) lie once over the mesh too.
//
// c[93]  x: 65536, y: 1 / 65535, z: 0, w: 1
// (the others are xr_mesh.vp's)
0x00000000, 0x0176001b, 0x09fe186c, 0x2f1007f8,
0x00000000, 0x0096401b, 0x1436186c, 0x2f0007f8,
0x00000000, 0x0056601b, 0x0436186c, 0x2f0007f8,
0x00000000, 0x0076801b, 0x0436106c, 0x3f0007f8,
0x00000000, 0x00f7201b, 0x0436186c, 0x282007f8,
0x00000000, 0x00f7401b, 0x0436186c, 0x242007f8,
0x00000000, 0x00f7601b, 0x0436186c, 0x222007f8,
0x00000000, 0x002000ff, 0x0436106c, 0x212007f8,
0x00000000, 0x00f5801b, 0x2436186c, 0x283007f8,
0x00000000, 0x00f5a01b, 0x2436186c, 0x243007f8,
0x00000000, 0x00f5c01b, 0x2436186c, 0x223007f8,
0x00000000, 0x00f5e01b, 0x2436186c, 0x213007f8,
0x00000000, 0x0056001b, 0x3436186c, 0x2e3007f8,
0x00000000, 0x0600001b, 0x08361300, 0xd01807f8,
0x00000000, 0x0096201b, 0x3400286c, 0x3070e800,
0x00000000, 0x002000ff, 0x3436106c, 0x20701800,
0x00000000, 0x0176121b, 0x09fe186c, 0x2f1007f8,
0x00000000, 0x0096b21b, 0x1436186c, 0x2f0007f8,
0x00000000, 0x0020001b, 0x0436106c, 0x2070f858,
0x00000000, 0x0020001b, 0x0436106c, 0x2070f860,
0x00000000, 0x0056c01b, 0x0436186c, 0x2f0007f8,
0x00000000, 0x0076e01b, 0x0436106c, 0x3070f848,
0x00000000, 0x0176141b, 0x09fe186c, 0x2f1007f8,
0x00000000, 0x0097b41b, 0x1400186c, 0x2f0007f8,
0x00000000, 0x0057a01b, 0x04b6186c, 0x2070f850,
0x00000000, 0x0037001b, 0x0c36106c, 0x2070f819,
