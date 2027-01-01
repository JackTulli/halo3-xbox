/*
XR_GLOW.H

A surface that is nothing but its glow: the Xbox 360's holograms (render method 'rmhg') and the common shaders that
only add light. The hook (render_mesh.cpp, which includes this file too) reads the material and says what to draw,
xr_game.c finds the textures, xr_glow.c sets up the NV2A's pixel stages for it. Plain C, nothing else needed.

Every number is in the display's terms, in which the renderer works: the engine's formulas are products and powers of
linear light, and those keep their form under the display's curve ((a * b)^(1/2.2) = a^(1/2.2) * b^(1/2.2)).
*/

#ifndef XR_GLOW_H
#define XR_GLOW_H

enum xr_glow_kind
{
	/* the maps' product: "simple", "from diffuse", "illum detail", the overlays */
	XR_GLOW_PRODUCT,
	/* the first map to the power power[0], times the others: "multilayer additive" (its layers fall on one another
	where a surface faces the eye) */
	XR_GLOW_POWER,
	/* "plasma": d = 1 - |maps[0] - maps[1]|; colors[0] * d^power[0], over it colors[1] by d^power[1] and colors[2] by
	d^power[2] (each power about four times the last, of linear light); times the alpha of maps[2], times the others */
	XR_GLOW_PLASMA,
	/* "three channel": the first map's red times colors[0], its green times colors[1], its blue times colors[2];
	times the others */
	XR_GLOW_CHANNELS,
	/* "times diffuse": the first map times the surface's own colour (maps[1] times maps[2] times colors[1]), which goes
	to white where the first map is at its brightest */
	XR_GLOW_TIMES_DIFFUSE,
	/* "from diffuse" of a surface of two detail maps and an overlay: maps[0] times (maps[1], or maps[2] by the first
	one's alpha) times maps[3] */
	XR_GLOW_DETAIL_BLEND
};

#define XR_GLOW_MAPS 4

struct xr_glow
{
	long kind;
	long map_count;
	const void *header[XR_GLOW_MAPS];      /* texture headers */
	float transform[XR_GLOW_MAPS][4];      /* scale (u, v), offset (u, v) */
	long address_mode[XR_GLOW_MAPS], filter_mode[XR_GLOW_MAPS];
	unsigned long doubled;                 /* bit n: maps[n] is a detail map, taken twice over */
	long alpha_from;                       /* with the alpha blend: the maps from this one on give their alpha, not their colour; 0: none */
	float colors[3][3];                    /* what the glow is multiplied by (it may be over one); for the kinds with several: above */
	float power[3];
	long linear;                           /* bit n: maps[n] holds linear light, not the display's values (heeded of the power's map and
	                                          of the plasma's first two) */
	float alpha;                           /* with the alpha blend: times that of the alpha maps */
	const void *mean_header;               /* one map more than there is room for, taken by its mean; NULL: none */
	/* the "edge fade": the glow times (edge + (center - edge) * (the cosine to the eye) ^ edge_power) */
	float edge[3], center[3], edge_power;
	long blend_mode;                       /* the game's */
};

#endif
