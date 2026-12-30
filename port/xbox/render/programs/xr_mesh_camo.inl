/* xr_mesh_camo.inl: generated from xr_mesh_camo.vp by port/xbox/render/programs/build.sh. Do not edit. */
// XR_MESH_CAMO.VP
//
// (build 111; from JeBobs' pull request 2) Active camouflage (the Xbox 360's active_camo pass): a mesh that shows a copy of
// the picture behind it, shifted by the way its surface faces. Up to the normal it is xr_mesh_shaded.vp, instruction for
// instruction, so that it lies on the body drawn under it while the camouflage fades.
//
// c[66]            2, -1, 1 (the normal's bytes as 0 to 1 to -1 to 1; a one)
// c[67], c[68]     the camera's left and up, each times the copy's texels a unit of normal shifts at a distance of 1;
//                  w: from the screen to the copy, the offset in texels
// c[69]            xy: texels of the copy a pixel of the screen; w: 1 over the nearest distance heeded
// c[70]            the colour: white, and how far the camouflage is in
// c[71]            the eye in the world
// how far the picture shifts: the normal's share to the camera's left and up, over the distance (half a unit at least)
// the texel behind the pixel, and the shift: times w, which the texture stage divides by again at every pixel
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
0x00000000, 0x0094561b, 0x08001954, 0x3f4007f8,
0x00000000, 0x00b7201b, 0x4436186c, 0x285007f8,
0x00000000, 0x00b7401b, 0x4436186c, 0x245007f8,
0x00000000, 0x00b7601b, 0x4436186c, 0x225007f8,
0x00000000, 0x00a0001b, 0x5436a86c, 0x215007f8,
0x00000000, 0x0800001b, 0x08361301, 0x505107f8,
0x00000000, 0x0040001b, 0x55fea86c, 0x2e5007f8,
0x00000000, 0x0074e01b, 0x0c36146c, 0x9ea007f8,
0x00000000, 0x00b4601b, 0x5436186c, 0x287007f8,
0x00000000, 0x00b4801b, 0x5436186c, 0x247007f8,
0x00000000, 0x00a0001b, 0xa437486c, 0x21a007f8,
0x00000000, 0x0800001b, 0x08361302, 0x90a107f8,
0x00000000, 0x0134a0ff, 0xa5fe186c, 0x21a007f8,
0x00000000, 0x0040001b, 0x75ff486c, 0x2c7007f8,
0x00000000, 0x00746000, 0x743613fc, 0x387007f8,
0x00000000, 0x00748055, 0x743613fc, 0x347007f8,
0x00000000, 0x0040001b, 0x75fe686c, 0x2c7007f8,
0x00000000, 0x0094a01b, 0x3436186d, 0xd070c848,
0x00000000, 0x002000ff, 0x3436106c, 0x20703848,
0x00000000, 0x0034c01b, 0x0c36106c, 0x2070f819,
