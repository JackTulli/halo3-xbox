/* xr_mesh.inl: generated from xr_mesh.vp by port/xbox/render/programs/build.sh. Do not edit. */
// XR_MESH.VP
//
// The game's world and rigid meshes (xr_mesh.c): one program for all of them,
// with or without a lightmap, with or without a colour a vertex, and with the
// level's atmosphere (fog) for each vertex. (Build 84: xr_mesh_lit.vp and
// xr_mesh_color.vp were folded in here, so that the fog fits the NV2A's 136
// instructions of program memory.)
//
// The vertex as the game's buffers hold it: a position of three floats (world
// vertices) or of four unsigned 16-bit numbers (rigid ones, packed into the
// model's bounding box), and texture coordinates of two floats or two unsigned
// 16-bit numbers. The NV2A reads 16-bit numbers only as signed, so a component
// that was 32768 or more arrives negative: 65536 is added to those (c[82] and
// c[85]; zero for floats), and the scale and offset constants then unpack the
// number (one, and nothing, for floats).
//
// c[65], c[66]    (build 85) the third texture's coordinate: the vertex's own
//                 times c[65] plus c[66] (a material's detail map; ones and
//                 zeros for the coordinate as it is: a terrain's colour map;
//                 w stays one, which the texture unit divides by). Two
//                 instructions: an instruction reads one constant.
// c[67], c[68]    (build 87) the fourth texture's coordinate, likewise (a
//                 second detail map: two_detail; ones and zeros for the
//                 coordinate as it is: a terrain's layer weights).
// c[59] to c[64]  the fog (xr_game.c, "the atmosphere"; zeros give none):
//                 c[59] minus the eye (x, y, z), the distance's bias (w)
//                 c[60] minus the sun's direction (x, y, z), one (w)
//                 c[61] 0.5, half the eye's height less the sea's, then minus
//                       log2(e) over each height scale (Mie's, Rayleigh's)
//                 c[62] minus each extinction times log2(e) (Mie's, Rayleigh's),
//                       minus twice the phase's g, one plus g
//                 c[63] the Rayleigh light's colour for the display (xyz) and
//                       its weight (w); c[64] the Mie light's, likewise
// c[76] to c[79]  world to clip space, a row each (the game's view and projection)
// c[80]           clip space to the frame buffer: the x, y and depth scales; its
//                 w is 0, the program's zero
// c[81]           the frame buffer's offsets (w 0)
// c[82] to c[84]  the position's sign repair, scale (w 0) and offset (w 1)
// c[85] to c[87]  the texture coordinates' sign repair, scale and offset
// c[88]           the vertex colour: the material's
// c[89] to c[91]  the mesh's node: model to world space, a row each
// c[92]           x: 1 with a colour a vertex (v[COL0]), 0 without; y: one less x
// c[93]           a lightmap's coordinates (v[TEX1]): x 65536, y 1 / 65535,
//                 z 0, w 1; zeros without one
// c[94], c[95]    the second texture's scale and offset at the first's
//                 coordinates (change colours, alpha maps); zeros with a lightmap
//
// The position leaves as Direct3D's programs left it on this GPU: scaled to the
// frame buffer, divided by w (RCC: clamped, so a vertex on the eye's plane
// divides by a small number, not by zero), offset, with w itself passed on for
// the clipping and the textures' perspective. (Its instructions are the same as
// before, in the same order: a terrain's second pass, xr_mesh_terrain.vp, must
// land on the same depths.)
//
// The texture coordinates: the first texture's through the material's
// transform; the second's from a lightmap's own coordinates (v[TEX1]) or from
// the first's through c[94] and c[95]; the vertex's own coordinate through
// c[65]/c[66] and c[67]/c[68] in the third and fourth (ones and zeros: a
// terrain's colour map and layer weights lie once over the mesh while its
// detail map repeats; a material's detail maps: their transforms). Without a lightmap c[93] is zero, and
// v[TEX1] (no buffer: the GPU's last value for it) is multiplied away.
//
// The colour: the vertex's (times c[92].x) or one (c[92].y), times the material's.
//
// The fog, as the Xbox 360's atmosphere (render_lightmap_shadows_compute_scattering
// works it out the same way on the processor): the light that reaches the eye
// through the air is the surface's times the transmittance (o[FOGC].x, which the
// final combiner takes as the fog's alpha), plus the light the air scatters
// toward the eye (o[COL1], the fog's colour).
//
// The distance through the air: the eye's distance, less the bias, not below 0.
// The air's density at the middle of the way, above the sea level (each height
// scale's exponential), times each extinction, times the distance: the optical
// depth (in powers of two, negated), and the transmittance.
// The scattered light by the angle between the sun's light and the view: the
// Rayleigh phase (1 + cos^2) and the Mie phase (1 + g - 2 g cos)^-1.5, each
// with its colour; the display's gamma is a square root over their weighted
// sum (xr_game.c scales the colours so that it is exact at the view's middle).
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
0x00000000, 0x0054201b, 0x0436186c, 0x2f5007f8,
0x00000000, 0x0074401b, 0x5436106c, 0x3070f858,
0x00000000, 0x0054601b, 0x0436186c, 0x2f6007f8,
0x00000000, 0x0074801b, 0x6436106c, 0x3070f860,
0x00000000, 0x0176141b, 0x09fe186c, 0x2f1007f8,
0x00000000, 0x0097b41b, 0x1400186c, 0x2f1007f8,
0x00000000, 0x0057a01b, 0x14b6186c, 0x2f1007f8,
0x00000000, 0x0097c01b, 0x0436186c, 0x5f1007f8,
0x00000000, 0x0077e01b, 0x1436106c, 0x3070f850,
0x00000000, 0x0056c01b, 0x0436186c, 0x2f0007f8,
0x00000000, 0x0076e01b, 0x0436106c, 0x3070f848,
0x00000000, 0x0097861b, 0x08001954, 0x3f1007f8,
0x00000000, 0x0057001b, 0x1436186c, 0x2070f818,
0x00000000, 0x0073601b, 0x2436106c, 0x3e4007f8,
0x00000000, 0x00a0001b, 0x4436886c, 0x214007f8,
0x00000000, 0x0800001b, 0x08361301, 0x105807f8,
0x00000000, 0x009360ff, 0x4400abfc, 0x345007f8,
0x00000000, 0x01560055, 0x55fe186c, 0x245007f8,
0x00000000, 0x0093a0aa, 0x24001954, 0x325007f8,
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
0x00000000, 0x0040001b, 0xb4ab486c, 0x2070e821,
