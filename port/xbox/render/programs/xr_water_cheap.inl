/* xr_water_cheap.inl: generated from xr_water_cheap.vp by port/xbox/render/programs/build.sh. Do not edit. */
// XR_WATER_CHEAP.VP
//
// A level's water, the cheap way (xr_water.c): the water's colour mixed with
// the sky's by the angle it is seen at, worked out a vertex at a time here,
// under one small ripple texture read twice at two scales and speeds. No
// texture shader, no cube map.
//
// The vertex is a world position (three floats) and a colour whose alpha is
// how much of the water's own colour covers what lies under it there. The
// colour leaves with that cover in red, green and blue and the mirror's share
// in alpha: f0 + (1 - f0) * (1 - cos)^3, cos the angle between the way to the
// eye and straight up.
//
// c[76] to c[81]  as xr_water.vp
// c[82]           the first reading's coordinates: x, y scale; z, w offset
// c[83]           the eye's position (w 0)
// c[84]           the second reading's coordinates, of the position's y and x (a quarter turn from the first, so
//                 that the two readings' repeats do not line up)
// c[85]           x -1, y 1, z 1 - f0, w f0
0x00000000, 0x00d5801b, 0x0836186c, 0x283007f8,
0x00000000, 0x00d5a01b, 0x0836186c, 0x243007f8,
0x00000000, 0x00d5c01b, 0x0836186c, 0x223007f8,
0x00000000, 0x00d5e01b, 0x0836186c, 0x213007f8,
0x00000000, 0x0056001b, 0x3436186c, 0x2e3007f8,
0x00000000, 0x0600001b, 0x08361300, 0xd01807f8,
0x00000000, 0x0096201b, 0x3400286c, 0x3070e800,
0x00000000, 0x002000ff, 0x3436106c, 0x20701800,
0x00000000, 0x0096401b, 0x08361aec, 0x3070c848,
0x00000000, 0x0096804b, 0x08361aec, 0x3070c850,
0x00000000, 0x0076601b, 0x0c36146c, 0x2f0007f8,
0x00000000, 0x00a0001b, 0x0436086c, 0x211007f8,
0x00000000, 0x0800001b, 0x08361300, 0x501107f8,
0x00000000, 0x004000aa, 0x05fe286c, 0x281007f8,
0x00000000, 0x01400000, 0x1600286c, 0x281007f8,
0x00000000, 0x0096a000, 0x14001954, 0x381007f8,
0x00000000, 0x00400000, 0x1400286c, 0x241007f8,
0x00000000, 0x00400055, 0x1400286c, 0x241007f8,
0x00000000, 0x002006ff, 0x0836106c, 0x2070e818,
0x00000000, 0x0096a055, 0x15541bfc, 0x30701819,
