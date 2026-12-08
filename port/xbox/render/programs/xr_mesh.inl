/* xr_mesh.inl: generated from xr_mesh.vp by port/xbox/render/programs/build.sh. Do not edit. */
// XR_MESH.VP
//
// The game's world and rigid meshes (xr_mesh.c).
//
// The vertex as the game's buffers hold it: a position of three floats (world
// vertices) or of four unsigned 16-bit numbers (rigid ones, packed into the
// model's bounding box), and texture coordinates of two floats or two unsigned
// 16-bit numbers. The NV2A reads 16-bit numbers only as signed, so a component
// that was 32768 or more arrives negative: 65536 is added to those (c[82] and
// c[85]; zero for floats), and the scale and offset constants then unpack the
// number (one, and nothing, for floats).
//
// c[76] to c[79]  world to clip space, a row each (the game's view and projection)
// c[80]           clip space to the frame buffer: the x, y and depth scales; its
//                 w is 0, the program's zero
// c[81]           the frame buffer's offsets (w 0)
// c[82] to c[84]  the position's sign repair, scale (w 0) and offset (w 1)
// c[85] to c[87]  the texture coordinates' sign repair, scale and offset
// c[88]           the vertex colour: the material's
// c[89] to c[91]  the mesh's node: model to world space, a row each
//
// The position leaves as Direct3D's programs left it on this GPU: scaled to the
// frame buffer, divided by w (RCC: clamped, so a vertex on the eye's plane
// divides by a small number, not by zero), offset, with w itself passed on for
// the clipping and the textures' perspective.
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
0x00000000, 0x0057c01b, 0x0436186c, 0x2f2007f8,
0x00000000, 0x0077e01b, 0x2436106c, 0x3070f850,
0x00000000, 0x0056c01b, 0x0436186c, 0x2f0007f8,
0x00000000, 0x0076e01b, 0x0436106c, 0x3070f848,
0x00000000, 0x0037001b, 0x0c36106c, 0x2070f819,
