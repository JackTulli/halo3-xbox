/*
XR_GAME.C

The renderer as the game's hooked units call it (xr_game.h): the game's own
numbers (its primitive types, blend, filter and address modes, its explicit
shader indices, its texture headers) turned into the renderer's draws.

What each of the game's screen draws needs is known from the game's code
(README.md, "What the game submits"): one texture, a blend mode, a filter
and an address mode, and vertices that carry the colour. What the Xbox 360
shader pair did with them is not in the decompiled game (the shaders are
microcode in the map's tags), so the combiner each explicit shader gets here
is the plain reading of its use: texture times vertex colour. Where that is
known to fall short, the case is named below. (Emblems, which blend two
textures by constants: xr_emblem.h.)
*/

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xr_internal.h"
#include "xr_game.h"
#include "xr_maths.h"

/* the game's explicit shaders (indices into the rasterizer globals' list)
that the screen draws name */
enum
{
	SHADER_DEFAULT_SCREEN = 2,
	SHADER_CUSTOM_BITMAP = 88
};

/* why a mesh part was not drawn: each is logged once */
enum
{
	MESH_SKIPPED_VERTEX_TYPE,      /* a vertex layout this renderer has no program for */
	MESH_SKIPPED_PRIMITIVE,
	MESH_SKIPPED_CONSTANTS,        /* the game's transforms were not given */
	MESH_SKIPPED_TEXTURE,          /* a blended material whose texture is not there */
	MESH_SKIPPED_MEMORY,           /* refused by xr_mesh_draw: its vertices' memory, or its nodes */
	MESH_SKIPPED_COUNT
};

static struct
{
	unsigned long draws, skipped;      /* since the last statistics line */
	unsigned long emblems;             /* (build 111) of the screen draws */
	unsigned long camo_draws, camo_copies;   /* cloaked meshes, and the copies of the picture for them */
	unsigned long mesh_skipped[MESH_SKIPPED_COUNT];
	unsigned long mesh_untextured;
	unsigned long mesh_lit;                /* mesh parts drawn under the lightmap */
	/* (build 85) mesh parts drawn with their material's detail map, with its sheen */
	unsigned long detail_draws, detail2_draws, sheen_draws;
	/* (mpvis: h3_objlight.py) object parts drawn under their own light, without one, and their lights (thousandths;
	the darkest plus one, 0: none yet) */
	unsigned long object_lit, object_unlit, object_light_sum[3], object_light_low, object_light_high;
	/* (h3_fpshade) object parts shaded by the way their surfaces face, and the first-person ones of them; one first-
	person part's light, its boost by the game's minimum and the shading's darkest and brightest over the six axes
	(thousandths), for the statistics line */
	unsigned long object_shaded, object_shaded_fp, fp_seen;
	unsigned long fp_light[3], fp_boost, fp_low, fp_high;
	unsigned long lit_frame, lit_last;     /* of them, in this frame and in the one before */
	unsigned long mesh_reported;       /* a bit a reason */
	float material_scale[XR_GAME_MATERIALS_COUNT];
	int material_scale_set;
	unsigned long frame_draws;         /* in this frame */
	int shown;                         /* the display shows the game's frames */
	/* the view and projection the game last set up (xr_game_set_view_projection) */
	float view_projection[16];
	int view_projection_set;
	/* the exposure the last screen effect asked of the materials (up to two), and what this frame's are drawn with */
	float exposure_materials, exposure_applied;
	/* (build 86) the level's decorators drawn: groups and copies, since the last statistics line */
	unsigned long decorator_groups, decorator_copies;
} game;

void xr_game_set_view_projection(const float *matrix)
{
	if (!matrix)
		return;
	memcpy(game.view_projection, matrix, sizeof(game.view_projection));
	game.view_projection_set = 1;
}

/* the largest side of a 3D surface's texture: HALO3_XBOX_TEXTURE_SIDE (the
console's default is small: xbox_runtime.c) */
static unsigned long mesh_texture_side(void)
{
	static unsigned long side;

	if (!side)
	{
		const char *setting = port_xbox_getenv("HALO3_XBOX_TEXTURE_SIDE");

		side = setting ? strtoul(setting, NULL, 10) : 0;
		if (side < 8 || side > 1024)
			side = 64;
	}
	return side;
}

static void log_untextured(void);
/* (mpvis: h3_objlight.py) objects under the level's light where they stand (HALO3_XBOX_OBJECT_LIGHT: 1 unless set; 0:
every object under one light, 0.8, as before) */
static int object_light_enabled(void)
{
	static int enabled = -1;

	if (enabled < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_OBJECT_LIGHT");

		enabled = text && text[0] == '0' ? 0 : 1;
	}
	return enabled;
}
#define OBJECT_LIGHT_FLOOR 0.12f
/* (build 110) in a cutscene, whose lamps say who is to be seen, less (HALO3_XBOX_CUTSCENE_FLOOR, thousandths) */
static int lamps_cutscene;
static float object_light_floor(void)
{
	static float dark = -1.0f;

	if (dark < 0.0f)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_CUTSCENE_FLOOR");

		dark = text && text[0] >= '0' && text[0] <= '9' ? (float)strtol(text, NULL, 10) * 0.001f : 0.03f;
	}
	return lamps_cutscene ? dark : OBJECT_LIGHT_FLOOR;
}
/* (h3_fpshade) which objects are shaded by the way their surfaces face (HALO3_XBOX_OBJECT_SHADING): 0 none, 1 the
first-person weapon and arms, 2 every object (the default since the night render agent, 2026-12-03: Spartans and
vehicles) */
static int object_shading(void)
{
	static int mode = -1;

	if (mode < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_OBJECT_SHADING");

		mode = text && text[0] >= '0' && text[0] <= '2' ? text[0] - '0' : 2;
		xr_log("game: object shading %d (HALO3_XBOX_OBJECT_SHADING: 0 none, 1 first person, 2 every object)", mode);
	}
	return mode;
}

/* (h3_fpshade) Shading. The light the game works out for an object (s_geometry_sample) is a spherical harmonic
function of the direction a surface faces: nine coefficients a colour, whose first, the constant term, is what
object_light holds (as a lightmap texel would). The game's own evaluation for a surface's normal is
sh_reconstruct_order_3 (spherical_harmonics.cpp, which geometry_sampling.cpp lights surfaces with):

	E(n) = 0.282095 s0 + 0.325735 (-x s3 - y s1 + z s2) + 0.273137 (xy s4 - yz s5 - xz s7)
	       + 0.078848 (3zz - 1) s6 + 0.136568 (xx - yy) s8

The shaded programs (xr_mesh_shaded.vp, xr_mesh_skinned_shaded.vp) take E(n) / (0.282095 s0), the surface's light
over the constant term's, as three dot products a colour, and multiply the part's colour by its square root (about
the display's gamma, as object_light's ^ (1 / 2.2)). Constants (xr_internal.h, XR_MESH_CONSTANT_SHADE on):
	0: the largest the ratio may be, 0, 0, 0
	1: 2, -1, 1, the smallest the ratio may be (the normal's bytes as 0 to 1 to -1 to 1; a one; the floor)
	2 to 4: red, green, blue: (-a s3, -a s1, a s2) with a = 0.325735 / E0, for the normal
	5 to 7: (b s4, -b s5, -b s7), b = 0.273137 / E0, for (xy, yz, xz)
	8 to 10: (c s8, -c s8, 3 d s6, 1 - d s6), c = 0.136568 / E0, d = 0.078848 / E0, for (xx, yy, zz, 1)
Returns 0 when the constant term is too small to divide by (no shading then). */
#define SHADE_FLOOR 0.15f
#define SHADE_CEILING 3.0f
static void shade_set4(float *out, float x, float y, float z, float w)
{
	out[0] = x;
	out[1] = y;
	out[2] = z;
	out[3] = w;
}

static int shade_constants(const float sh[3][9], float constants[XR_MESH_SHADE_CONSTANTS][4])
{
	int channel;

	shade_set4(constants[0], SHADE_CEILING, 0.0f, 0.0f, 0.0f);
	shade_set4(constants[1], 2.0f, -1.0f, 1.0f, SHADE_FLOOR);
	for (channel = 0; channel < 3; channel++)
	{
		const float *s = sh[channel];
		const float e0 = 0.282095f * s[0];
		float a, b, c, d;

		if (!(e0 > 1.0e-6f) || !(e0 < 1.0e9f))
			return 0;
		a = 0.325735271f / e0;
		b = 0.273136914f / e0;
		c = 0.136568457f / e0;
		d = 0.0788479745f / e0;
		shade_set4(constants[2 + channel], -a * s[3], -a * s[1], a * s[2], 0.0f);
		shade_set4(constants[5 + channel], b * s[4], -b * s[5], -b * s[7], 0.0f);
		shade_set4(constants[8 + channel], c * s[8], -c * s[8], 3.0f * d * s[6], 1.0f - d * s[6]);
	}
	return 1;
}

/* the ratio above for a unit normal, on the processor (the statistics line's darkest and brightest of the axes) */
static float shade_ratio(const float constants[XR_MESH_SHADE_CONSTANTS][4], int channel, float x, float y, float z)
{
	const float *l = constants[2 + channel], *q = constants[5 + channel], *s = constants[8 + channel];
	float f = l[0] * x + l[1] * y + l[2] * z + q[0] * x * y + q[1] * y * z + q[2] * x * z +
		s[0] * x * x + s[1] * y * y + s[2] * z * z + s[3];

	return f < SHADE_FLOOR ? SHADE_FLOOR : f > SHADE_CEILING ? SHADE_CEILING : f;
}
/* (h3_terrain.py) */
static int terrain_mode(void);
static int terrain_layers_now(void);

#include "xr_screen.h"

void xr_game_frame_begin(void)
{
	xr_frame_begin();
	if (!xr_in_frame())
		return;
	/* what the pager moved since the last frame, before any texture is asked for */
	xr_bitmap_frame_begin();
	screen_frame_begin();
	game.exposure_applied = game.exposure_materials > 0.0f ? game.exposure_materials : 1.0f;
	game.exposure_materials = 0.0f;
	game.lit_last = game.lit_frame;
	game.lit_frame = 0;
	/* The game clears its own targets through the device it thinks it has;
	ours is one buffer, cleared once: black, the depth to far, stencil 0. */
	xr_clear(XR_CLEAR_COLOR | XR_CLEAR_DEPTH | XR_CLEAR_STENCIL, 0xFF000000UL, 1.0f, 0);
}

/* the pace's lines for the screen (port/xbox/src/nx_pace.c), or NULL */
const char *xbox_pace_overlay(void);
/* LIVE UI: the SlopBox Live screen and its notes (xr_liveui.c) */
void xr_liveui_draw(void);

void xr_game_frame_end(void)
{
	if (!xr_in_frame())
		return;
	/* (h3_terrain.py) HALO3_XBOX_TERRAIN_LAYERS=2: how this frame's terrain was drawn */
	if (terrain_mode() == 2)
	{
		xr_font_print(42.0f, 434.0f, 2.0f, 0xFF000000UL, terrain_layers_now() ? "terrain: layers" : "terrain: one map");
		xr_font_print(40.0f, 432.0f, 2.0f, 0xFFFFFF40UL, terrain_layers_now() ? "terrain: layers" : "terrain: one map");
	}
	/* the pace over the picture (HALO3_XBOX_PACE_SHOW=1), with a shadow, for a tester's photograph */
	{
		const char *pace = xbox_pace_overlay();

		if (pace)
		{
			xr_font_print(42.0f, 34.0f, 2.0f, 0xFF000000UL, pace);
			xr_font_print(40.0f, 32.0f, 2.0f, 0xFFFFFF40UL, pace);
		}
	}
	/* LIVE UI: over everything */
	xr_liveui_draw();
	/* The display stays on the start-up's text console (the load's log)
	until the game draws something: its first frames, while it loads, are
	empty. From the first frame with a draw in it the display shows the
	game's frames; a crash report puts the console back by itself. */
	if (!game.shown && game.frame_draws)
	{
		game.shown = 1;
		xr_log("game: the first frame with draws (%lu): the display shows the game's frames from here", game.frame_draws);
		nx_gpu_show_frames();
	}
	game.frame_draws = 0;
	xr_frame_end();
	if (xr_frame_count() % 600 == 0)
	{
		unsigned long mesh_draws, mesh_indices, mesh_refused;

		xr_mesh_statistics(&mesh_draws, &mesh_indices, &mesh_refused);
		xr_log("game: %lu screen draws and %lu without their texture in the last 600 frames", game.draws, game.skipped);
		/* (two lines: the log's line is 256 characters) */
		xr_log("game: %lu mesh parts drawn (%lu indices), %lu of them grey for want of their texture", mesh_draws,
			mesh_indices, game.mesh_untextured);
		xr_log("game: %lu mesh parts under the lightmap; %lu with their detail map (%lu with two), %lu with their sheen",
			game.mesh_lit, game.detail_draws, game.detail2_draws, game.sheen_draws);
		game.mesh_lit = game.detail_draws = game.detail2_draws = game.sheen_draws = 0;
		/* (build 98) */
		{
			unsigned long gloss, gloss_refused, lamp, lamp_indices;

			xr_mesh_pass_statistics(&gloss, &gloss_refused, &lamp, &lamp_indices);
			if (gloss || gloss_refused || lamp)
				xr_log("game: %lu parts with their polish (%lu without normals); %lu parts under dynamic lights (%lu indices)",
					gloss, gloss_refused, lamp, lamp_indices);
		}
		if (xr_shadows_on())
		{
			unsigned long drawn, triangles, builds, dropped, received;

			xr_shadow_statistics(&drawn, &triangles, &builds, &dropped, &received);
			xr_log("game: shadows: %lu parts of objects cast theirs (%lu triangles, %lu tables made, %lu left out), %lu drawn "
				"again in them", drawn, triangles, builds, dropped, received);
		}
		if (game.decorator_groups)
			xr_log("game: decorators: %lu groups, %lu copies drawn", game.decorator_groups, game.decorator_copies);
		game.decorator_groups = game.decorator_copies = 0;
		if (game.object_lit || game.object_unlit)
			xr_log("game: object light: %lu object parts under their own light (mean %lu %lu %lu, darkest %lu, brightest %lu "
				"thousandths), %lu under the constant%s", game.object_lit,
				game.object_lit ? game.object_light_sum[0] / game.object_lit : 0UL,
				game.object_lit ? game.object_light_sum[1] / game.object_lit : 0UL,
				game.object_lit ? game.object_light_sum[2] / game.object_lit : 0UL,
				game.object_light_low ? game.object_light_low - 1 : 0UL, game.object_light_high, game.object_unlit,
				object_light_enabled() ? "" : " (HALO3_XBOX_OBJECT_LIGHT=0)");
		/* (h3_fpshade) */
		{
			unsigned long shaded_draws, normal_builds, normal_vertices, refused;

			xr_mesh_shade_statistics(&shaded_draws, &normal_builds, &normal_vertices, &refused);
			xr_log("game: shading: %lu object parts asked (%lu first person), %lu drawn shaded, %lu normal builds (%lu "
				"vertices), %lu refused", game.object_shaded, game.object_shaded_fp, shaded_draws, normal_builds,
				normal_vertices, refused);
			if (game.fp_seen)
				xr_log("game: shading: a first-person part's light %lu %lu %lu thousandths (the game's minimum x%lu.%03lu), "
					"its surfaces from %lu to %lu thousandths of it", game.fp_light[0], game.fp_light[1], game.fp_light[2],
					game.fp_boost / 1000, game.fp_boost % 1000, game.fp_low, game.fp_high);
			game.object_shaded = game.object_shaded_fp = game.fp_seen = 0;
		}
		game.object_lit = game.object_unlit = 0;
		game.object_light_sum[0] = game.object_light_sum[1] = game.object_light_sum[2] = 0;
		game.object_light_low = game.object_light_high = 0;
		/* (h3_terrain.py) */
		{
			unsigned long terrain_draws, terrain_passes, terrain_indices;

			xr_mesh_terrain_statistics(&terrain_draws, &terrain_passes, &terrain_indices);
			xr_log("game: %lu terrain parts with their layers' weights, %lu second passes over them (%lu indices again)",
				terrain_draws, terrain_passes, terrain_indices);
		}
		xr_log("game: mesh parts not drawn: %lu vertex type, %lu primitive, %lu constants, %lu texture, %lu memory or nodes",
			game.mesh_skipped[MESH_SKIPPED_VERTEX_TYPE], game.mesh_skipped[MESH_SKIPPED_PRIMITIVE],
			game.mesh_skipped[MESH_SKIPPED_CONSTANTS], game.mesh_skipped[MESH_SKIPPED_TEXTURE],
			game.mesh_skipped[MESH_SKIPPED_MEMORY]);
		/* (the mesh unit's own count of the last is the same draws) */
		(void)mesh_refused;
		log_untextured();
		if (game.emblems || game.camo_draws)
			xr_log("game: %lu emblems; %lu cloaked mesh parts over %lu copies of the picture", game.emblems, game.camo_draws,
				game.camo_copies);
		game.emblems = game.camo_draws = game.camo_copies = 0;
		game.draws = game.skipped = 0;
		game.mesh_untextured = 0;
		memset(game.mesh_skipped, 0, sizeof(game.mesh_skipped));
	}
}

void xr_game_set_window(long x0, long y0, long x1, long y1, long screen_width, long screen_height)
{
	long width = (long)xr_screen_width(), height = (long)xr_screen_height();
	const struct xr_viewport *viewport = xr_viewport();

	if (!xr_in_frame() || screen_width <= 0 || screen_height <= 0 || x1 <= x0 || y1 <= y0)
		return;
	/* (a screen's camera has its corner of the frame buffer: xr_screen.h) */
	if (screen_camera.drawing)
		return;
	/* the game's pixels to the frame buffer's (the same, when the game
	draws at the frame buffer's size), rounded to whole pixels */
	xr_set_viewport((x0 * width + screen_width / 2) / screen_width, (y0 * height + screen_height / 2) / screen_height,
		(x1 * width + screen_width / 2) / screen_width, (y1 * height + screen_height / 2) / screen_height, 0.0f, 1.0f);
	/* Nothing drawn for the window lands outside it. The programs map clip space onto the viewport, and the GPU clips
	only at the surface's edges: what a view's projection puts outside its frustum (the near ground, the first person
	weapon's far side) went on into the neighbouring view of a split screen. The Xbox 360 drew each such view into a
	surface of its own size (c_player_view::setup_camera, window_type), which cut it there. With one view the window is
	the whole screen, as the scissor was. */
	xr_set_scissor(viewport->left, viewport->top, viewport->right, viewport->bottom);
}

/* (build 93) the colours of the next XR_GAME_SHADER_CHUD_SIMPLE draw: primary, secondary, highlight */
static float chud_colors[3][3];

void xr_game_set_chud_colors(const float colors[3][3])
{
	memcpy(chud_colors, colors, sizeof(chud_colors));
}

#include "xr_emblem.h"

void xr_game_draw_screen(long primitive, const void *vertices, long vertex_count, const void *texture_header,
	long blend_mode, long filter_mode, long address_mode, long shader)
{
	struct xr_2d_state state;
	int kind;

	if (!xr_in_frame() || !vertices || vertex_count <= 0)
		return;
	switch (primitive)
	{
	case XR_GAME_TRIANGLE_LIST: kind = XR_TRIANGLES; break;
	case XR_GAME_TRIANGLE_FAN: kind = XR_TRIANGLE_FAN; break;
	case XR_GAME_TRIANGLE_STRIP: kind = XR_TRIANGLE_STRIP; break;
	case XR_GAME_QUAD_LIST: kind = XR_QUADS; break;
	default: return;
	}
	xr_2d_state_default(&state);
	/* Every screen draw of the game's has a texture (a plain colour is the
	rasterizer globals' white texture times the vertex colour). One whose
	texture is not there (none recorded, not paged in yet, of a kind not
	drawn, no room in the cache) is left out: its vertices' colour alone
	would be a solid block where a picture belongs, or over the whole
	screen. */
	if (texture_header && texture_header != (const void *)-1)
		state.texture = xr_bitmap_texture(texture_header);
	if (!state.texture)
	{
		game.skipped++;
		return;
	}
	state.blend = blend_mode >= 0 && blend_mode < XR_BLEND_COUNT ? (int)blend_mode : XR_BLEND_OPAQUE;
	/* the game's filter modes: 0 trilinear, 1 point, 2 bilinear, 3 to 6
	anisotropic (drawn trilinear), 7 bilinear */
	state.filter = filter_mode == 1 ? XR_FILTER_POINT : filter_mode == 2 || filter_mode == 7 ? XR_FILTER_LINEAR :
		XR_FILTER_TRILINEAR;
	/* its address modes: 0 wrap, 1 clamp, 2 mirror, 3 border */
	state.address_u = state.address_v = address_mode == 0 ? XR_ADDRESS_WRAP : address_mode == 2 ? XR_ADDRESS_MIRROR :
		address_mode == 3 ? XR_ADDRESS_BORDER : XR_ADDRESS_CLAMP;
	if (shader == XR_GAME_SHADER_EMBLEM)
	{
		if (emblem_foreground && emblem_foreground != (const void *)-1)
			state.second = xr_bitmap_texture(emblem_foreground);
		if (!state.second)
		{
			game.skipped++;
			return;
		}
		state.stages = &emblem_stages;
		game.emblems++;
		if (state.blend == XR_BLEND_ALPHA)
			state.blend = XR_BLEND_PREMULTIPLIED_ALPHA;
	}
	/* (build 93) XR_GAME_SHADER_CHUD_SIMPLE: the HUD's chud_simple, its three colours the stages' constants. An
	alpha-only texture whose colour the header makes 0 (black on the Xbox 360, white as the NV2A's A8) has green and
	blue 0 there: the secondary colour alone */
	state.combine = shader == XR_GAME_SHADER_TEXTURE_ALPHA ? XR_COMBINE_ALPHA_TEXTURE :
		shader == XR_GAME_SHADER_CHUD_SIMPLE ? XR_COMBINE_CHUD_SIMPLE : XR_COMBINE_MODULATE;
	if (state.combine == XR_COMBINE_CHUD_SIMPLE)
	{
		float colors[3][3];
		int channel;

		for (channel = 0; channel < 3; channel++)
		{
			colors[0][channel] = state.texture->black ? chud_colors[1][channel] : chud_colors[0][channel];
			colors[1][channel] = chud_colors[1][channel];
			colors[2][channel] = state.texture->black ? 0.0f : chud_colors[2][channel];
		}
		xr_state_combine_chud_colors(colors);
	}
	/* a texture whose colour is 0 (the menus' dimming panels): black, however the vertices are tinted */
	if (state.combine == XR_COMBINE_MODULATE && state.texture->black)
		state.combine = XR_COMBINE_BLACK;
	state.space = XR_SPACE_CLIP;
	game.draws++;
	game.frame_draws++;
	xr_2d_draw(&state, kind, vertices, (unsigned long)vertex_count);
}

/* ---------- (build 108) the round counters */

#define COUNTER_SIGNATURE 0x314D3348UL   /* "H3M1" */
#define COUNTER_ROWS 4                   /* the picture's last rows: 256 indices' numbers, greens and alphas */
#define NV097_SET_TEXTURE_PALETTE 0x1B20

static struct
{
	const unsigned char *memory;         /* the picture the table was read from */
	unsigned char entries[256][3];       /* number, green, alpha */
	unsigned long reported;
} counter;

static unsigned long counter_byte(float value)
{
	return !(value > 0.0f) ? 0UL : value >= 1.0f ? 255UL : (unsigned long)(value * 255.0f + 0.5f);
}

/* the table in the picture's last rows, in reading order: the signature, then three bytes an index */
static int counter_table(const struct xr_texture *texture)
{
	const unsigned long width = texture->width, height = texture->height;
	unsigned long mask_x, mask_y, at_x, at_y = 0, row, index, place = 0;
	unsigned char head[4];

	if (texture->format != XR_FORMAT_L8 || texture->linear || width * COUNTER_ROWS < 4 + 256 * 3 || height < 2 * COUNTER_ROWS)
		return 0;
	xr_swizzle_masks(width, height, &mask_x, &mask_y);
	for (row = 0; row < height - COUNTER_ROWS; row++)
		at_y = (at_y - mask_y) & mask_y;
	for (at_x = 0, index = 0; index < 4; index++, at_x = (at_x - mask_x) & mask_x)
		head[index] = texture->memory[at_x | at_y];
	if ((head[0] | (unsigned long)head[1] << 8 | (unsigned long)head[2] << 16 | (unsigned long)head[3] << 24) != COUNTER_SIGNATURE)
		return 0;
	if (counter.memory == texture->memory)
		return 1;
	for (row = 0; row < COUNTER_ROWS; row++, at_y = (at_y - mask_y) & mask_y)
	{
		for (at_x = 0, index = 0; index < width; index++, place++, at_x = (at_x - mask_x) & mask_x)
		{
			if (place >= 4 && place < 4 + 256 * 3)
				counter.entries[(place - 4) / 3][(place - 4) % 3] = texture->memory[at_x | at_y];
		}
	}
	counter.memory = texture->memory;
	return 1;
}

int xr_game_draw_counter(const void *vertices, long vertex_count, const void *texture_header, float amount,
	const float first[3], const float second[3], const float rest[3], float filled_alpha, float rest_alpha)
{
	static struct xr_texture copy;       /* (the state cache keeps its address for a moment) */
	struct xr_2d_state state;
	struct xr_texture *texture;
	unsigned long numbers[6], a = 2166136261UL, b = 0x7F4A7C15UL, palette;
	int index, channel;

	if (!xr_in_frame() || !vertices || vertex_count <= 0 || !texture_header || texture_header == (const void *)-1)
		return 1;
	texture = xr_bitmap_texture(texture_header);
	if (!texture)
	{
		game.skipped++;
		return 1;
	}
	if (!counter_table(texture))
		return 0;
	numbers[0] = numbers[1] = numbers[2] = 0;
	for (channel = 0; channel < 3; channel++)
	{
		numbers[0] |= counter_byte(first[channel]) << (16 - 8 * channel);
		numbers[1] |= counter_byte(second[channel]) << (16 - 8 * channel);
		numbers[2] |= counter_byte(rest[channel]) << (16 - 8 * channel);
	}
	numbers[3] = counter_byte(filled_alpha);
	numbers[4] = counter_byte(rest_alpha);
	/* (the first round past the amount: the numbers are whole) */
	numbers[5] = amount > 254.0f ? 255UL : amount > -0.5f ? (unsigned long)(amount + 0.5f) : 0UL;
	for (index = 0; index < 6; index++)
	{
		const unsigned long mixed = b + numbers[index] * 0x9E3779B1UL;

		a = (a ^ numbers[index]) * 16777619UL;
		b = ((mixed << 13) | (mixed >> 19)) * 5UL + 0xE6546B64UL;
	}
	a |= 1UL;
	palette = xr_palette_find(a, (long)b);
	if (!palette)
	{
		static unsigned long words[256];

		for (index = 0; index < 256; index++)
		{
			const unsigned char *entry = counter.entries[index];
			const int filled = entry[0] < numbers[5];
			const float green = (float)entry[1] * (1.0f / 255.0f);
			unsigned long word = (unsigned long)((float)entry[2] * (filled ? (float)numbers[3] : (float)numbers[4]) *
				(1.0f / 255.0f) + 0.5f) << 24;

			for (channel = 0; channel < 3; channel++)
				word |= counter_byte(filled ? second[channel] + (first[channel] - second[channel]) * green : rest[channel]) <<
					(16 - 8 * channel);
			words[index] = word;
		}
		palette = xr_palette_keep(a, (long)b, words);
		if (!palette)
		{
			if (counter.reported++ < 4)
				xr_log("game: no palette free for a round counter");
			return 1;
		}
	}
	copy = *texture;
	copy.format_word = (copy.format_word & ~0xFF00UL) | 0x0B00UL;   /* (SZ_I8_A8R8G8B8) */
	xr_push_end(xr_push1(xr_push_begin(2), NV097_SET_TEXTURE_PALETTE, palette));
	xr_2d_state_default(&state);
	state.texture = &copy;
	state.blend = XR_BLEND_ALPHA;
	state.filter = XR_FILTER_LINEAR;
	state.address_u = state.address_v = XR_ADDRESS_CLAMP;
	state.combine = XR_COMBINE_MODULATE;
	state.space = XR_SPACE_CLIP;
	game.draws++;
	game.frame_draws++;
	xr_2d_draw(&state, XR_QUADS, vertices, (unsigned long)vertex_count);
	/* (the copy's fence is the texture's) */
	texture->used_frame = copy.used_frame;
	texture->fence = copy.fence;
	return 1;
}

/* ---------- the sky's stand-in */

static unsigned long sky_color(const char *name, unsigned long fallback)
{
	const char *text = port_xbox_getenv(name);
	char *end;
	unsigned long value;

	if (!text || !*text)
		return fallback;
	value = strtoul(text, &end, 16);
	return end != text ? (value & 0xFFFFFFUL) : fallback;
}

/* (build 87) the dome behind the air, a level at a time. On the Xbox 360 a level's sky dome is a mesh with a constant
colour lit by the sky's own light, seen through the atmosphere; the console paints the gradient in its place, and the
air (xr_fog_sky) over it. Fitted to the original's pictures of High Ground: its haze, (155 168 184) just over the far
hills where it hides the dome, wants the light the game's formula gives times fog_light (red, green, blue: xr_fog.c,
with HALO3_XBOX_FOG_LIGHT) at the exposure of the level's converted lightmap (the port's exposure, the lightmap's k /
4, is fitted to the level's surfaces: h3x_lightmap.py --lightmap-k-scale 0.58 once its colour maps are in the
display's terms, h3x_display.py); and its sky, (122 141 173) about 23 degrees up, where the formula lets 45% of the
dome through, wants the dome (82 108 160) there: a gradient from 324d87 overhead to 5f78aa at the horizon. Levels
without an entry keep the old colours; the settings (HALO3_XBOX_SKY_ZENITH, _HORIZON) override both. light
multiplies the light gain (HALO3_XBOX_LIGHT_GAIN, light_gain below), which was fitted to levels whose linear colour
maps the renderer draws as they are (too dark): High Ground's, taken to the display's terms, want 1.5, not 1.8, for the
middle of the original's pictures (a luminance of 124 to 137). */
/* (build 96) Sandtrap. toward_sun: the original's haze is brightest toward the sun: its scattering function takes the
camera first and the surface second (render_lightmap_shadows.cpp calls it so), so its cosine is the sun's direction . the
way from the eye, where the port has had the opposite since build 84. With it one fog_light gives the original's pictures
both their haze over the dunes, (192 179 142) about 10 degrees up, and their far dunes, (175 162 129) at the horizon. The
levels without the flag keep the port's cosine: their looks were fitted with it. light: sunlit sand (217 185 135) 42 units
away through that haze, the map converted with --lightmap-k-scale 0.55 and its colour maps in the display's terms */
/* (build 98) the other levels, each fitted to pictures of the original at the same places, with the haze's light on the
sun's side as Sandtrap's; their maps converted with --linear-colours display and --lightmap-k-scale 0.56 (High Ground and
Guardian keep theirs). gloss: Snowbound's Covenant metal is matte without its reflections. */
static const struct sky_dome
{
	const char *map;
	unsigned long zenith, horizon;
	float fog_light[3];
	float light;
	int toward_sun;
	float gloss;                  /* (build 98) the level's metal with its polish: how much (0 none: 1 as worked out) */
	float fog_density;            /* (build 102) the air's extinction, times this (0: 1): a snowstorm's, which was sheets of mist */
} sky_domes[] =
{
	{ "chill", 0xC8D2DCUL, 0xB4C0CEUL, { 0.39f, 0.48f, 0.58f }, 0.65f, 1 },
	{ "construct", 0x7C8894UL, 0x8C98A4UL, { 1.0f, 1.02f, 1.05f }, 0.66f, 1 },
	{ "cyberdyne", 0x6A727AUL, 0x626C76UL, { 0.72f, 0.72f, 0.74f }, 0.72f, 1 },
	{ "deadlock", 0x324D87UL, 0x5F78AAUL, { 3.5f, 3.9f, 4.25f }, 0.83f, 1 },
	{ "guardian", 0x2F5FA8UL, 0xB9D2ECUL, { 1.0f, 1.0f, 1.0f }, 1.0f, 1 },
	{ "isolation", 0x3C3E64UL, 0x505C7DUL, { 1.0f, 1.0f, 1.0f }, 0.82f, 1 },
	{ "riverworld", 0x5070C4UL, 0x7096E0UL, { 2.5f, 2.5f, 2.5f }, 0.55f, 1 },
	{ "salvation", 0x6E6858UL, 0x6A6454UL, { 7.0f, 7.0f, 7.0f }, 0.82f, 1 },
	{ "shrine", 0xB9AF8DUL, 0xB9AF8DUL, { 4.5f, 4.35f, 4.1f }, 0.82f, 1 },
	{ "snowbound", 0x26305CUL, 0x3C487DUL, { 4.0f, 4.0f, 4.0f }, 0.45f, 1, 1.0f },
	{ "zanzibar", 0x325791UL, 0xA4C7FDUL, { 4.0f, 4.0f, 4.0f }, 0.76f, 1 },
	/* (build 102) the campaign's levels; a level's several skies bring their own gradients (the converter's --sky-dome) */
	{ "005_intro", 0x6F7F92UL, 0xB4BCC2UL, { 1.0f, 1.0f, 1.0f }, 0.60f, 1 },
	{ "010_jungle", 0x7F90A4UL, 0xC0C8CEUL, { 1.0f, 1.0f, 1.0f }, 0.72f, 1 },
	{ "020_base", 0x7A98BCUL, 0xD8DCD8UL, { 1.0f, 1.0f, 1.0f }, 0.40f, 1 },
	{ "030_outskirts", 0x7890AEUL, 0xB1BAD0UL, { 1.0f, 1.0f, 1.0f }, 0.80f, 1 },
	{ "040_voi", 0x4C5270UL, 0x9293AEUL, { 1.0f, 1.0f, 1.0f }, 0.65f, 1 },
	{ "050_floodvoi", 0x26254CUL, 0x6E5F60UL, { 1.0f, 1.0f, 1.0f }, 0.55f, 1 },
	{ "070_waste", 0x56607DUL, 0xA8B4C8UL, { 1.1f, 1.2f, 1.45f }, 0.80f, 1 },
	{ "100_citadel", 0x5C78A8UL, 0x90A8D0UL, { 1.0f, 1.0f, 1.0f }, 0.75f, 1 },
	{ "110_hc", 0x0C0A10UL, 0x2A2030UL, { 1.0f, 1.0f, 1.0f }, 0.80f, 1 },
	{ "120_halo", 0x6A6E80UL, 0x7A7C86UL, { 0.25f, 0.26f, 0.29f }, 0.85f, 1, 0.0f, 4.0f },
	{ "130_epilogue", 0x8E6472UL, 0xF0A458UL, { 1.5f, 1.3f, 1.0f }, 0.40f, 1, 0.0f, 0.15f },
};
static const struct sky_dome *sky_dome_now;
static unsigned long sky_map_changes;

/* (build 98) how much of the light the level's lightmap holds, against --lightmap-k-scale 1: whoever tells sunlight from
shade by a texel (render_mesh.cpp, port_xbox_object_light_direction) has to know it. These are the maps' conversion's
(port/xbox/tools/recipes); a map that is not here is converted at 1 */
static const struct
{
	const char *map;
	float level;
} lightmap_levels[] =
{
	{ "chill", 0.56f }, { "construct", 0.56f }, { "cyberdyne", 0.56f }, { "deadlock", 0.58f }, { "isolation", 0.56f }, { "riverworld", 0.56f },
	{ "salvation", 0.56f }, { "shrine", 0.55f }, { "snowbound", 0.56f }, { "zanzibar", 0.56f },
	{ "005_intro", 0.56f }, { "010_jungle", 0.56f }, { "020_base", 0.56f }, { "030_outskirts", 0.56f }, { "040_voi", 0.56f },
	{ "050_floodvoi", 0.56f }, { "070_waste", 0.56f }, { "100_citadel", 0.56f }, { "110_hc", 0.56f }, { "120_halo", 0.56f }, { "130_epilogue", 0.56f },
};
static float lightmap_level_now = 1.0f;

float xr_game_lightmap_level(void)
{
	return lightmap_level_now;
}

/* (build 98) HALO3_XBOX_LOOK=zenith,horizon,red,green,blue,light,toward_sun,fog_density (the colours in hexadecimal): a look in
place of the table's, for fitting one against the original's pictures without building the program again */
static const struct sky_dome *look_setting(void)
{
	static struct sky_dome look;
	const char *text = port_xbox_getenv("HALO3_XBOX_LOOK");
	double values[6] = { 1.0, 1.0, 1.0, 1.0, 1.0, 1.0 };
	char *end;
	int index;

	if (!text || !*text)
		return NULL;
	look.map = "HALO3_XBOX_LOOK";
	look.zenith = strtoul(text, &end, 16) & 0xFFFFFFUL;
	look.horizon = *end == ',' ? strtoul(end + 1, &end, 16) & 0xFFFFFFUL : look.zenith;
	for (index = 0; index < 6 && *end == ','; index++)
		values[index] = strtod(end + 1, &end);
	for (index = 0; index < 3; index++)
		look.fog_light[index] = (float)values[index];
	look.light = (float)values[3];
	look.toward_sun = values[4] >= 0.5;
	look.fog_density = (float)values[5];
	return &look;
}

/* (build 102) the most light one light for a whole instance (a probe's, a small plant's own) gives, to the display's
gamma: the opening's night is baked with stage lamps a hundred times its moonlight where the marines will stand, and the
bushes and the ivy beside them, lit alike all over, stood out in the night's shots as if they glowed */
static float instance_light_cap(void)
{
	return sky_dome_now && !strcmp(sky_dome_now->map, "005_intro") ? 0.36f : 1.0f;
}

/* ---------- (build 98) the level's polish and the dynamic lights (xr_mesh_passes.h) */

/* the light on the polished metal itself, under its reflections: the snow's warm bounce leaves Snowbound's pink; its
violet is the sky's, which the console's lightmap has no direction for. And how much of the mirror goes over it: the
level's sky alone, at full strength, made the metal blue and hid its own purple. */
static const float polished_tint[3] = { 1.05f, 1.13f, 1.15f };
static const float polished_mirror[3] = { 0.50f, 0.45f, 0.40f };

float xr_game_gloss(void)
{
	static float setting = -2.0f;

	if (setting < -1.0f)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_GLOSS");

		setting = text && *text ? (float)strtod(text, NULL) : -1.0f;
	}
	return setting >= 0.0f ? setting : sky_dome_now ? sky_dome_now->gloss : 0.0f;
}

/* The game's list has each light's colour as it is at the light itself, and its falling off: radius_scale /
(intensity + distance^2) + radius_offset, 1 at the light and 0 at its radius. The Xbox 360 added that in linear light,
under an exposure, to the lightmap's; here the display's terms add: the colour times the exposure to the 1 / 2.2, and
the distance at which the falling off, so taken, is down to exp(-1): where it is 0.111. A cone (angle_scale not 0) is
drawn as a smaller ball in front of its light. */
static void own_light_view(void);
/* (build 102) lamps_cutscene: whether the lamps are a cutscene's (xr_game_lights) */
long xr_grade_shot_changes;

/* (build 110) HALO3_XBOX_CUTSCENE_LAMPS=1: a cutscene's lamps as before build 110 (0: none, render_objects.cpp) */
static int cutscene_lamps(void)
{
	static int on = -1;

	if (on < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_CUTSCENE_LAMPS");

		on = !(text && text[0] == '1');
	}
	return on;
}

/* (build 110) What of a lamp's colour comes to a place, as the game's shaders have it (its simple lights): 1 / (size +
distance^2), scaled and moved to end at its radius, times its cone. */
static float lamp_share_at(const struct xr_lamp *lamp, const float *place)
{
	const float *r = lamp->record;
	const float x = r[0] - place[0], y = r[1] - place[1], z = r[2] - place[2], square = x * x + y * y + z * z;
	float share = 1.0f / (r[3] + square) * r[12] + r[14];

	if (!(share > 0.0001f))
		return 0.0f;
	share = share > 1.0f ? 1.0f : share;
	if (r[13] != 0.0f)
	{
		float cone = (x * r[4] + y * r[5] + z * r[6]) / xr_sqrtf(square + 1.0e-6f) * r[13] + r[15];

		cone = (cone > 0.0001f ? (float)xr_pow(cone, r[11] > 0.01f ? r[11] : 1.0) : 0.0f) + r[7];
		share *= cone > 1.0f ? 1.0f : cone;
	}
	return share;
}

/* (build 110) A person's bones say how far each has moved from the model's pose, so the first one's place is where the
model stands: at the feet, and a lamp turned to a face alone went by (Johnson was black in the control room). They are
lit where their middle is, by the most any lamp gives there, at the head or at the knees: this way up from the middle,
and as far down; nothing for all else */
static float thing_up[3];

static float lamp_share(const struct xr_lamp *lamp, const float *place)
{
	float share = lamp_share_at(lamp, place), other, end[3];
	int side, axis;

	if (thing_up[0] == 0.0f && thing_up[1] == 0.0f && thing_up[2] == 0.0f)
		return share;
	for (side = 0; side < 2; side++)
	{
		for (axis = 0; axis < 3; axis++)
			end[axis] = place[axis] + (side ? -thing_up[axis] : thing_up[axis]);
		other = lamp_share_at(lamp, end);
		share = other > share ? other : share;
	}
	return share;
}

/* where a thing is, for a cutscene's lamps */
static void thing_place(const struct xr_mesh *mesh, int first_person, float at[3])
{
	const float *m = mesh->nodes;
	int axis;

	thing_up[0] = thing_up[1] = thing_up[2] = 0.0f;
	at[0] = m[3];
	at[1] = m[7];
	at[2] = m[11];
	if (!lamps_cutscene || first_person || !cutscene_lamps() || mesh->kind != XR_MESH_SKINNED)
		return;
	for (axis = 0; axis < 3; axis++)
	{
		const float *row = m + 4 * axis;

		at[axis] += row[0] * (mesh->position_shift[0] + 0.5f * mesh->position_scale[0]) +
			row[1] * (mesh->position_shift[1] + 0.5f * mesh->position_scale[1]) +
			row[2] * (mesh->position_shift[2] + 0.55f * mesh->position_scale[2]);
		if (mesh->position_scale[2] < 1.5f)
			thing_up[axis] = row[2] * 0.36f * mesh->position_scale[2];
	}
}

/* (build 110) a lamp smaller than what it lights (a Pelican's red cabin lamp reaches two units) is no one light for all of
a person or a ship: it is added over them, pixel by pixel. The radius under which that is so for the thing being drawn */
static float lamps_close;
#define LAMP_CLOSE(lamp) (lamps_close > 0.0f && (lamp)->record[13] == 0.0f && (lamp)->record[16] < lamps_close)

/* the lamp's light at a place in a cutscene: squares of the display's terms (linear light, near enough) */
static float lamp_square(const struct xr_lamp *lamp, int channel, const float *place, float away, float share)
{
	float value;

	if (cutscene_lamps())
		return lamp->linear[channel] * share;
	value = away < 4.0f ? 1.2f * lamp->color[channel] * (float)xr_exp(-away) : 0.0f;
	(void)place;
	return value * value;
}

void xr_game_lights(const float *lights, long count, float exposure, long objects_only)
{
	static int level_most = -1, debug;
	int most;
	static long logged;
	float scores[XR_LAMP_MAXIMUM];
	const float *eye = xr_view_eye();
	long index;
	int level = 0, shadowed;

	if (level_most < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_DYNAMIC_LIGHTS");

		level_most = text && text[0] >= '0' && text[0] <= '9' ? (int)strtol(text, NULL, 10) : 3;
		level_most = level_most > XR_LAMP_LEVEL_MAXIMUM ? XR_LAMP_LEVEL_MAXIMUM : level_most;
		text = port_xbox_getenv("HALO3_XBOX_LIGHTS_DEBUG");
		debug = text && text[0] >= '1' && text[0] <= '3' ? text[0] - '0' : 0;
		xr_log("lights: at most %d dynamic lights at a time (HALO3_XBOX_DYNAMIC_LIGHTS)", level_most);
	}
	{
		static long shots;

		if (shots != xr_grade_shot_changes)
			logged = 0;
		shots = xr_grade_shot_changes;
	}
	most = objects_only >= 0 && level_most > 0 ? XR_LAMP_MAXIMUM : level_most;
	lamps_cutscene = objects_only >= 0;
	xr_lamp_count = 0;
	xr_lamp_level_count = 0;
	/* (the view begins here for the optional shadows too: none in the menu's shell, which has no lights to give) */
	/* (build 110) nor on a screen's small picture, whose camera the volumes' far ends were cut off by (bars and a flat field over it) */
	xr_shadows_view(lights != NULL && !screen_camera.drawing);
	/* (a cutscene's lights are its own: as they were) */
	shadowed = !lamps_cutscene && xr_lamp_shadows_ready();
	if (xr_shadow_marking)
		own_light_view();
	if (!lights || !(exposure > 0.0f) || most <= 0)
		return;
	for (index = 0; index < count && index < 16; index++, lights += 20)
	{
		const float squared = lights[16], half = lights[3] > 0.0001f ? lights[3] : 0.0001f;
		struct xr_lamp lamp;
		float brightest = 0.0f, reach, score, x, y, z, peak = 0.0f;
		int channel, place;

		if (!(squared > 0.0001f) || !(squared < 1.0e6f))
			continue;
		for (channel = 0; channel < 3; channel++)
		{
			lamp.linear[channel] = lights[8 + channel] > 0.0f ? lights[8 + channel] * exposure : 0.0f;
			peak = lamp.linear[channel] > peak ? lamp.linear[channel] : peak;
		}
		/* (build 110) cut off all together: each by itself, a strong blue lamp (3, 7, 20) was drawn white */
		for (channel = 0; channel < 3; channel++)
		{
			float value = lamp.linear[channel] * (peak > 4.0f ? 4.0f / peak : 1.0f);

			value = value > 0.0f ? (float)xr_pow(value, 1.0 / 2.2) : 0.0f;
			lamp.color[channel] = value;
			brightest = value > brightest ? value : brightest;
		}
		memcpy(lamp.record, lights, sizeof(lamp.record));
		if (!(brightest > 0.04f))
			continue;
		/* (the hue kept where it is brighter than the frame can be; half: the pass doubles) */
		for (channel = 0; channel < 3; channel++)
			lamp.color[channel] *= brightest > 1.6f ? 0.8f / brightest : 0.5f;
		reach = half * (half + squared) / squared / (0.111f + half / squared) - half;
		reach = reach > 0.01f ? xr_sqrtf(reach) : 0.1f;
		/* (build 110) a cutscene's lamp many times over white stays white further out: to where its light is down to a ninth of
		what the frame shows of it */
		if (lamps_cutscene && peak > 2.81f && cutscene_lamps())
		{
			const float far = half * (half + squared) / squared / (0.312f / peak + half / squared) - half;
			const float most = 2.6f * reach;

			reach = far > reach * reach ? xr_sqrtf(far) : reach;
			reach = reach > most ? most : reach;
		}
		memcpy(lamp.position, lights, sizeof(lamp.position));
		/* (with shadows) the game's own lights are small, a muzzle's flash half a unit, where hardly anything casts one: the
		small ones further, the large ones a little */
		if (shadowed)
		{
			const int little = reach < 1.0f;

			reach = little ? reach * 2.5f : reach + 1.5f;
			for (channel = 0; little && channel < 3; channel++)
				lamp.color[channel] *= 1.4f;
		}
		if (lights[13] != 0.0f)
		{
			for (channel = 0; channel < 3; channel++)
				lamp.position[channel] -= lights[4 + channel] * reach * 0.6f;
			reach *= 0.7f;
		}
		lamp.reach = reach;
		x = lamp.position[0] - eye[0];
		y = lamp.position[1] - eye[1];
		z = lamp.position[2] - eye[2];
		score = brightest * reach * reach / (1.0f + x * x + y * y + z * z);
		if (debug && logged < (lamps_cutscene ? 16 : 60))
		{
			logged++;
			xr_log("lights: %ld of %ld at %ld %ld %ld/100, colour %ld %ld %ld/1000 half %ld radius^2 %ld cone %ld/1000: drawn "
				"%ld %ld %ld/1000 reach %ld/1000", index + 1, count, (long)(lights[0] * 100.0f), (long)(lights[1] * 100.0f),
				(long)(lights[2] * 100.0f), (long)(lights[8] * 1000.0f), (long)(lights[9] * 1000.0f),
				(long)(lights[10] * 1000.0f), (long)(half * 1000.0f), (long)(squared * 1000.0f), (long)(lights[13] * 1000.0f),
				(long)(lamp.color[0] * 1000.0f), (long)(lamp.color[1] * 1000.0f), (long)(lamp.color[2] * 1000.0f),
				(long)(reach * 1000.0f));
		}
		if (score < 0.0004f)
			continue;
		/* (build 102) in a cutscene the level's own lights first, so that the first few are the level's */
		if (objects_only >= 0 && index < objects_only)
		{
			if (level >= level_most)
				continue;
			level++;
			score += 1.0e6f;
		}
		for (place = xr_lamp_count < most ? xr_lamp_count : most; place > 0 && scores[place - 1] < score; place--)
		{
			if (place < most)
			{
				xr_lamps[place] = xr_lamps[place - 1];
				scores[place] = scores[place - 1];
			}
		}
		if (place >= most)
			continue;
		xr_lamps[place] = lamp;
		scores[place] = score;
		if (xr_lamp_count < most)
			xr_lamp_count++;
	}
	xr_lamp_level_count = objects_only >= 0 ? level : xr_lamp_count < level_most ? xr_lamp_count : level_most;
	/* (HALO3_XBOX_LIGHTS_DEBUG=2: an explosion's light stays for 90 frames, for a picture of it) */
	if (debug >= 2)
	{
		static struct xr_lamp held;
		static int left;

		if (xr_lamp_count > 0 && (debug == 3 ? left <= 0 || xr_lamps[0].color[0] * xr_lamps[0].reach >= held.color[0] * held.reach :
			xr_lamps[0].reach > 0.9f))
		{
			held = xr_lamps[0];
			left = 90;
		}
		else if (left > 0)
		{
			left--;
			xr_lamps[0] = held;
			xr_lamp_count = 1;
			xr_lamp_level_count = 1;
		}
	}
	/* (HALO3_XBOX_LAMP_AT=x,y,z: a muzzle flash that stays there, to look at) */
	{
		static float at[3];
		static int given = -1;

		if (given < 0)
		{
			const char *text = port_xbox_getenv("HALO3_XBOX_LAMP_AT");
			char *next;
			int axis;

			for (axis = 0, given = 0; text && *text && axis < 3; axis++)
			{
				at[axis] = (float)strtod(text, &next);
				given = axis == 2;
				text = *next == ',' ? next + 1 : next;
			}
		}
		if (given)
		{
			static const float flash[3] = { 0.918f, 0.695f, 0.464f };

			memcpy(xr_lamps[0].position, at, sizeof(at));
			memcpy(xr_lamps[0].color, flash, sizeof(flash));
			xr_lamps[0].reach = 1.042f;
			xr_lamp_count = xr_lamp_level_count = 1;
		}
	}
	xr_lamp_shadows = shadowed && xr_lamp_level_count > 0;
}

void xr_game_shadows(void)
{
	xr_shadows_draw();
	xr_ao_draw();
	xr_sun_lamps();
}

/* which way an object's light comes from, one long: the first band of its spherical harmonics, green the most (as the
eye has it), and never flatter than a shadow of two and a half times its height. 0: it comes from all around, and the
object casts no shadow; else (build 99) how much of the light comes from there, to 1. */
static float caster_direction(const float sh[3][9], float out[3])
{
	const float middle = 0.3f * sh[0][0] + 0.59f * sh[1][0] + 0.11f * sh[2][0];
	float length, strength;

	out[0] = -(0.3f * sh[0][3] + 0.59f * sh[1][3] + 0.11f * sh[2][3]);
	out[1] = -(0.3f * sh[0][1] + 0.59f * sh[1][1] + 0.11f * sh[2][1]);
	out[2] = 0.3f * sh[0][2] + 0.59f * sh[1][2] + 0.11f * sh[2][2];
	length = xr_sqrtf(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
	/* (a single light's first band is 1.73 times its middle) */
	if (!(middle > 1.0e-6f) || !(length > 0.3f * middle))
		return 0.0f;
	strength = (length / middle - 0.25f) * 2.0f;
	out[0] /= length;
	out[1] /= length;
	out[2] = out[2] / length > 0.4f ? out[2] / length : 0.4f;
	length = 1.0f / xr_sqrtf(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
	out[0] *= length;
	out[1] *= length;
	out[2] *= length;
	return strength < 1.0f ? strength : 1.0f;
}

/* (the realtime light: the sun, wherever the object stands. What the level shades already is not darkened twice) */
static float caster_light_of(const float sh[3][9], float out[3])
{
	if (!xr_sun.on)
		return caster_direction(sh, out);
	memcpy(out, xr_sun.direction, sizeof(xr_sun.direction));
	return 1.0f;
}

/* (build 99) Which way the light comes on the player's own body, and so on the weapon and the arms: the game's light for
those has no direction (render_mesh.cpp makes one up for the others alone). One for each view of the frame (a split
screen's players), and eased: a step into the shade is not a jump of the light on the gun. */
static struct own_light
{
	float direction[3], strength;        /* as it is drawn */
	float wanted[3], wanted_strength;    /* the body's, this frame's */
} own_lights[4], *own_light = own_lights;

static void own_light_view(void)
{
	static unsigned long frame;
	static int view;
	struct own_light *light;
	float length = 0.0f;
	int axis;

	view = frame == xr_frame_count() + 1 ? (view + 1) & 3 : 0;
	frame = xr_frame_count() + 1;
	light = own_light = &own_lights[view];
	if (xr_sun.on)
	{
		/* (the realtime light) the sun's, as much of it as reaches the eye */
		memcpy(light->direction, xr_sun.direction, sizeof(light->direction));
		light->strength += (xr_sun_at(xr_view_eye()) - light->strength) * 0.25f;
		light->strength = light->strength < 0.02f ? 0.0f : light->strength;
		light->wanted_strength = 0.0f;
		return;
	}
	if (light->wanted_strength > 0.0f)
	{
		const float step = light->strength > 0.0f ? 0.2f : 1.0f;

		for (axis = 0; axis < 3; axis++)
		{
			light->direction[axis] += (light->wanted[axis] - light->direction[axis]) * step;
			length += light->direction[axis] * light->direction[axis];
		}
		length = length > 0.01f ? 1.0f / xr_sqrtf(length) : 0.0f;
		for (axis = 0; axis < 3; axis++)
			light->direction[axis] = length > 0.0f ? light->direction[axis] * length : light->wanted[axis];
	}
	light->strength += (light->wanted_strength - light->strength) * 0.2f;
	if (light->strength < 0.03f)
		light->strength = 0.0f;
	light->wanted_strength = 0.0f;
}

static void lamps_at(const float *place, float light[3]);
static void lamps_on_person(float lamps[3], const float own[3]);
static float light_gain(void);
/* (nx_pace.c: a test's letters) */
int xbox_probe(int letter);

/* HALO3_XBOX_SHINE=0: no polish on people and things */
static int shine_on(void)
{
	static int on = -1;

	if (on < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_SHINE");

		on = !(text && text[0] == '0');
	}
	return on;
}

/* (after build 108) A cutscene's lamps in an object's shading, each from where it is: they were one flat sum before, so that
a face was as bright on the side away from its key light as on the other, and only the shadows said where the light was.
constants: the shading with the object's own light, over that light (own, in the display's terms); after: with the lamps' in
it, over the sum of both squares, which is what the draw's colour then holds. A lamp's light by the way a surface faces is
the spherical harmonics' of one far light: 3/32 + half the normal along it + 15/32 of that squared. */
static void lamps_shade(float constants[XR_MESH_SHADE_CONSTANTS][4], const float *place, const float own[3])
{
	float whole[3];
	int index, channel, axis;

	for (channel = 0; channel < 3; channel++)
		whole[channel] = own[channel] * own[channel] + 1.0e-5f;
	/* first the sum, then each lamp's share of it */
	for (index = 0; index < xr_lamp_count; index++)
	{
		const struct xr_lamp *lamp = &xr_lamps[index];
		const float x = place[0] - lamp->position[0], y = place[1] - lamp->position[1], z = place[2] - lamp->position[2];
		const float away = (x * x + y * y + z * z) / (lamp->reach * lamp->reach), share = LAMP_CLOSE(lamp) ? 0.0f : lamp_share(lamp, place);

		for (channel = 0; channel < 3; channel++)
			whole[channel] += lamp_square(lamp, channel, place, away, share);
	}
	for (channel = 0; channel < 3; channel++)
	{
		const float share = own[channel] * own[channel] / whole[channel];

		for (axis = 0; axis < 4; axis++)
		{
			constants[2 + channel][axis] *= share;
			constants[5 + channel][axis] *= share;
			constants[8 + channel][axis] *= share;
		}
	}
	for (index = 0; index < xr_lamp_count; index++)
	{
		const struct xr_lamp *lamp = &xr_lamps[index];
		const float share = LAMP_CLOSE(lamp) ? 0.0f : lamp_share(lamp, place);
		float way[3], length;

		for (axis = 0; axis < 3; axis++)
			way[axis] = (cutscene_lamps() ? lamp->record[axis] : lamp->position[axis]) - place[axis];
		length = way[0] * way[0] + way[1] * way[1] + way[2] * way[2];
		if (cutscene_lamps() ? share <= 0.0f : length >= 4.0f * lamp->reach * lamp->reach)
			continue;
		for (channel = 0; channel < 3; channel++)
		{
			const float part = lamp_square(lamp, channel, place, length / (lamp->reach * lamp->reach), share) / whole[channel];
			const float size = 1.0f / xr_sqrtf(length + 1.0e-4f);
			const float d[3] = { way[0] * size, way[1] * size, way[2] * size };

			for (axis = 0; axis < 3; axis++)
			{
				constants[2 + channel][axis] += 0.5f * part * d[axis];
				constants[8 + channel][axis] += 0.46875f * part * d[axis] * d[axis];
			}
			constants[5 + channel][0] += 0.9375f * part * d[0] * d[1];
			constants[5 + channel][1] += 0.9375f * part * d[1] * d[2];
			constants[5 + channel][2] += 0.9375f * part * d[0] * d[2];
			constants[8 + channel][3] += 0.09375f * part;
		}
	}
	constants[1][3] = 0.03f;
}

/* The strongest way the light of a shading comes from (whole: what each channel of it is over, squared), one long and no
flatter than flattest; into direct and rest, what comes from there facing it and all the other light, over the same. The
light over the rest as the eye has them: 0: from all around. */
static float shading_light(const float constants[XR_MESH_SHADE_CONSTANTS][4], const float whole[3], float flattest, float way[3],
	float direct[3], float rest[3])
{
	static const float weight[3] = { 0.3f, 0.59f, 0.11f };
	float length = 0.0f, middle = 0.0f, one = 0.0f, other = 0.0f;
	int channel, axis;

	for (axis = 0; axis < 3; axis++)
	{
		way[axis] = 0.0f;
		for (channel = 0; channel < 3; channel++)
			way[axis] += weight[channel] * whole[channel] * constants[2 + channel][axis];
		length += way[axis] * way[axis];
	}
	length = xr_sqrtf(length);
	if (!(length > 1.0e-7f))
		return 0.0f;
	for (axis = 0; axis < 3; axis++)
		way[axis] /= length;
	for (channel = 0; channel < 3; channel++)
	{
		const float *s = constants[8 + channel];
		const float all = s[3] + (s[0] + s[1] + s[2]) / 3.0f;
		float along = 2.0f * (constants[2 + channel][0] * way[0] + constants[2 + channel][1] * way[1] + constants[2 + channel][2] * way[2]);

		along = along < 0.0f ? 0.0f : along > 3.7f * all ? 3.7f * all : along;
		direct[channel] = along;
		rest[channel] = all - 0.25f * along;
		middle += weight[channel] * whole[channel] * all;
		one += weight[channel] * whole[channel] * along;
		other += weight[channel] * whole[channel] * rest[channel];
	}
	if (!(middle > 1.0e-7f) || !(other > 0.0f))
		return 0.0f;
	if (way[2] < flattest)
	{
		way[2] = flattest;
		length = 1.0f / xr_sqrtf(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
		for (axis = 0; axis < 3; axis++)
			way[axis] *= length;
	}
	return one / other;
}

/* An object's shading with the light its shadow comes from in it, for share of it: least + gain times as bright facing it
(before the square root), least from where it grazes on. In a shadow (xr_shadows.h, shadow_receive) a surface comes down
to that least whichever way it faces, so that an object's own shadow on itself runs into its dark side. */
#define OWN_LIGHT_LEAST 0.6f             /* the weapon and the arms */
#define OWN_LIGHT_GAIN 0.85f
#define OBJECT_LIGHT_LEAST 0.3f          /* people, vehicles, what lies about */
#define OBJECT_LIGHT_GAIN 1.15f
static void shadow_light_shading(float constants[XR_MESH_SHADE_CONSTANTS][4], const float direction[3], float share,
	float least, float gain)
{
	const float rest = 1.0f - share;
	int channel, axis;

	constants[1][3] = rest * constants[1][3] + share * least;
	for (channel = 0; channel < 3; channel++)
	{
		for (axis = 0; axis < 3; axis++)
		{
			constants[2 + channel][axis] = rest * constants[2 + channel][axis] + share * gain * direction[axis];
			constants[5 + channel][axis] *= rest;
			constants[8 + channel][axis] *= rest;
		}
		constants[8 + channel][3] = rest * constants[8 + channel][3] + share * least;
	}
}

/* (after build 108) The light an object's shading comes from, for its polish; and in a cutscene (lamps: own is then its own
light in the display's terms) the lamps in its shading, and its shadow from the strongest of all of them, whose light and all
the rest then make the shading. */
#define SHINE_DISTANCE 14.0f
static void object_light_way(const struct xr_game_mesh *source, struct xr_mesh *mesh, const float own[3], int lamps)
{
	const float *eye = xr_view_eye();
	float at[3], x, y, z;
	float whole[3] = { 1.0f, 1.0f, 1.0f }, way[3], direct[3], rest[3], ratio, bright = 0.0f, mean = 0.0f, all[3];
	int channel, axis;

	thing_place(mesh, source->first_person != 0, at);
	x = at[0] - eye[0];
	y = at[1] - eye[1];
	z = at[2] - eye[2];
	for (channel = 0; channel < 3; channel++)
		all[channel] = light_gain() * (source->object_light[channel] < object_light_floor() ? object_light_floor() : source->object_light[channel]);
	if (lamps)
	{
		lamps_shade(mesh->shade_constants, at, own);
		for (channel = 0; channel < 3; channel++)
			all[channel] = own[channel];
	}
	for (channel = 0; channel < 3; channel++)
	{
		const float *s = mesh->shade_constants[8 + channel];

		mean += (channel == 1 ? 0.59f : channel == 0 ? 0.3f : 0.11f) * (s[3] + (s[0] + s[1] + s[2]) / 3.0f);
	}
	if (lamps)
	{
		float sum[3] = { 0.0f, 0.0f, 0.0f };

		/* (the draw's colour: own and lamps, lamps_on_person's limit in it) */
		lamps_at(at, sum);
		lamps_on_person(sum, own);
		for (channel = 0; channel < 3; channel++)
		{
			all[channel] += sum[channel];
			whole[channel] = all[channel] * all[channel];
		}
		mesh->flat_share = mean > 0.0f ? xr_sqrtf(mean > 1.0f ? 1.0f : mean) : 0.0f;
	}
	ratio = shading_light((const float (*)[4])mesh->shade_constants, whole, lamps ? 0.25f : 0.4f, way, direct, rest);
	if (lamps && xr_shadow_marking && ratio > 0.35f)
	{
		float least = rest[0];

		for (channel = 0; channel < 3; channel++)
		{
			for (axis = 0; axis < 3; axis++)
			{
				mesh->shade_constants[2 + channel][axis] = direct[channel] * way[axis];
				mesh->shade_constants[5 + channel][axis] = 0.0f;
				mesh->shade_constants[8 + channel][axis] = 0.0f;
			}
			mesh->shade_constants[8 + channel][3] = rest[channel];
			least = rest[channel] < least ? rest[channel] : least;
		}
		mesh->shade_constants[1][3] = least;
		memcpy(mesh->caster_light, way, sizeof(mesh->caster_light));
		mesh->caster_strength = 1.0f;
		mesh->caster_ratio = ratio;
		mesh->caster = !source->alpha_test && source->depth_test && source->depth_write;
	}
	else if (lamps && xr_shadow_marking)
	{
		mesh->caster = 0;
		mesh->caster_strength = 0.0f;
	}
	/* (a cutscene's camera is often far off with a long lens) */
	if (!source->shine_set || !(x * x + y * y + z * z < SHINE_DISTANCE * SHINE_DISTANCE * (lamps_cutscene ? 25.0f : 1.0f)) || xbox_probe('v') ||
		!(source->shine_visor || lamps_cutscene || source->first_person) || !shine_on())
		return;
	for (channel = 0; channel < 3; channel++)
	{
		const float light = all[channel] * xr_sqrtf(direct[channel] > 0.0f ? direct[channel] : 0.0f) * (source->shine_mirror[1][1] > 0.02f ? 0.9f : 0.5f);

		mesh->shine_light[channel] = source->shine_light[channel] * light;
		bright += (channel == 1 ? 0.59f : channel == 0 ? 0.3f : 0.11f) * all[channel] * all[channel];
	}
	/* (what is mirrored is as bright as the place: the level's own light, not the lamps' whole) */
	bright = 1.1f * xr_sqrtf(bright);
	{
		/* (build 110: 2: it mirrors the place, xr_game.h) */
		const float least = source->shine_visor == 2 ? 0.2f : source->shine_visor && lamps_cutscene ? 0.6f : 0.3f;

		bright = bright < least ? least : bright > 1.0f ? 1.0f : bright;
	}
	bright *= source->shine_visor == 2 ? 0.5f : source->shine_visor ? 1.25f : 0.95f;
	for (channel = 0; channel < 3; channel++)
	{
		mesh->shine_mirror[0][channel] = source->shine_mirror[0][channel] * bright;
		mesh->shine_mirror[1][channel] = source->shine_mirror[1][channel] * bright;
	}
	memcpy(mesh->shine_way, way, sizeof(mesh->shine_way));
	mesh->shine_rough = source->shine_rough;
	mesh->shine_mask = source->shine_mask != 0;
	mesh->shine_visor = source->shine_visor == 1;
	mesh->shine_set = 1;
	/* (a visor's own colour is dim under what it mirrors) */
	for (channel = 0; mesh->shine_visor && channel < 3; channel++)
		mesh->color[channel] *= 0.42f;
}

/* what the dynamic lights add to the light of an object at a place; a cutscene's: the sum of their squares (lamps_on_person) */
static void lamps_at(const float *place, float light[3])
{
	int index, channel;

	for (index = 0; index < xr_lamp_count; index++)
	{
		const struct xr_lamp *lamp = &xr_lamps[index];
		const float x = place[0] - lamp->position[0], y = place[1] - lamp->position[1], z = place[2] - lamp->position[2];
		const float away = (x * x + y * y + z * z) / (lamp->reach * lamp->reach);

		if (lamps_cutscene)
		{
			const float share = LAMP_CLOSE(lamp) ? 0.0f : lamp_share(lamp, place);

			for (channel = 0; channel < 3; channel++)
				light[channel] += lamp_square(lamp, channel, place, away, share);
			continue;
		}
		if (away >= 4.0f)
			continue;
		for (channel = 0; channel < 3; channel++)
		{
			const float value = 1.2f * lamp->color[channel] * (float)xr_exp(-away);

			light[channel] += value;
		}
	}
}

/* (build 102) a cutscene lights a person with as many as eight lamps over a light of their own that it has turned down.
Added as the display's numbers they went far past white (the marines round the Chief in the opening): here they add up
as light does (its squares, near enough the display's curve), and no further than LAMPS_MOST, or the person's own light
where that is more, with the hue kept. In: the squares' sum and the person's own light; out: what the lamps add to it */
#define LAMPS_MOST 1.05f
static void lamps_on_person(float lamps[3], const float own[3])
{
	float most = 0.0f, limit = LAMPS_MOST;
	int channel;

	for (channel = 0; channel < 3; channel++)
	{
		lamps[channel] = xr_sqrtf(own[channel] * own[channel] + lamps[channel]);
		most = lamps[channel] > most ? lamps[channel] : most;
		limit = own[channel] > limit ? own[channel] : limit;
	}
	/* (build 110: most of the way, so that a very strong lamp's colour pales a little, as the Xbox 360's curve has it) */
	most = most > limit ? cutscene_lamps() ? (float)xr_pow(limit / most, 0.75) : limit / most : 1.0f;
	for (channel = 0; channel < 3; channel++)
	{
		const float bright = lamps[channel] * most, value = bright > limit ? limit : bright;

		lamps[channel] = value > own[channel] ? value - own[channel] : 0.0f;
	}
}

void xr_water_set_map(const char *name);
static void surroundings_set(const char *name);
static float person_tint[3];

void xr_shadows_chosen(void);
void xr_game_set_map(const char *name)
{
	unsigned long index;

	xr_shadows_chosen();         /* (build 110) shadows without memory in the last level may have it in this one */
	xr_water_set_map(name);
	xr_sun_set_map(name);
	lightmap_level_now = 1.0f;
	for (index = 0; name && index < sizeof(lightmap_levels) / sizeof(lightmap_levels[0]); index++)
		if (strncmp(name, lightmap_levels[index].map, 32) == 0)
			lightmap_level_now = lightmap_levels[index].level;
	sky_dome_now = look_setting();
	sky_map_changes++;
	if (sky_dome_now)
	{
		xr_log("game: %s has the setting's look: light gain x%d hundredths", name ? name : "?",
			(int)(sky_dome_now->light * 100.0f + 0.5f));
		return;
	}
	for (index = 0; name && index < sizeof(sky_domes) / sizeof(sky_domes[0]); index++)
	{
		if (strncmp(name, sky_domes[index].map, 32) == 0)
		{
			sky_dome_now = &sky_domes[index];
			xr_log("game: %s's sky dome: %06lx overhead, %06lx at the horizon; the haze's light x(%d %d %d) hundredths",
				name, sky_dome_now->zenith, sky_dome_now->horizon, (int)(sky_dome_now->fog_light[0] * 100.0f + 0.5f),
				(int)(sky_dome_now->fog_light[1] * 100.0f + 0.5f), (int)(sky_dome_now->fog_light[2] * 100.0f + 0.5f));
			xr_log("game: %s's light gain x%d hundredths", name, (int)(sky_dome_now->light * 100.0f + 0.5f));
		}
	}
	surroundings_set(name);
}

/* (after build 108) what visors and armour mirror there (xr_mesh_passes.h, surroundings_fill): the jungle's trunks and the
gaps between its leaves, else the open sky of the level's dome over the ground */
/* and the colour the level's own light is taken with: a night's or a jungle's bake is bluer than the original's picture of it,
where brown earth stays brown (HALO3_XBOX_LIGHT_TINT=red,green,blue, for fitting) */
static float level_tint[3] = { 1.0f, 1.0f, 1.0f };
/* and people's */
static float person_tint[3] = { 1.0f, 1.0f, 1.0f };

static const char *surroundings_map;
static long surroundings_zone = -1;
static void surroundings_place(void);

static void surroundings_set(const char *name)
{
	static const struct { const char *map; float tint[3], person[3]; } tints[] = { { "005_intro", { 1.08f, 1.0f, 0.84f }, { 0.97f, 0.91f, 0.74f } } };
	const char *text = port_xbox_getenv("HALO3_XBOX_LIGHT_TINT");
	int channel;

	level_tint[0] = level_tint[1] = level_tint[2] = 1.0f;
	person_tint[0] = person_tint[1] = person_tint[2] = 1.0f;
	for (channel = 0; name && channel < (int)(sizeof(tints) / sizeof(tints[0])); channel++)
		if (strncmp(name, tints[channel].map, 32) == 0)
		{
			memcpy(level_tint, tints[channel].tint, sizeof(level_tint));
			memcpy(person_tint, tints[channel].person, sizeof(person_tint));
		}
	if (text && *text)
	{
		char *end = (char *)text - 1;

		for (channel = 0; channel < 3 && (channel == 0 || *end == ','); channel++)
			level_tint[channel] = (float)strtod(end + 1, &end);
	}

	surroundings_map = name;
	surroundings_zone = -1;
	surroundings_place();
}

/* (build 110) the places of a level: by its zone sets (a scenario's parts), from first to last, the last line that fits. A
map that is not here is open land under its own sky */
static void surroundings_place(void)
{
	static const struct
	{
		const char *map;
		signed char first, last, kind;
		float cover;
		unsigned long high, middle, low;        /* 0xRRGGBB: struct xr_surroundings */
	} places[] =
	{
		{ "005_intro", -1, 99, 0, 1.0f, 0xDBEBFAUL, 0xF5FFFAUL, 0x30261AUL },
		{ "010_jungle", -1, 99, 0, 1.0f, 0xDBEBFAUL, 0xF5FFFAUL, 0x30261AUL },
		{ "020_base", -1, 99, 1, 0.0f, 0xF2FAFFUL, 0x485058UL, 0x34383AUL },
		{ "030_outskirts", -1, 99, 2, 0.6f, 0x7890AEUL, 0xE0E2E0UL, 0x7A6240UL },
		{ "040_voi", -1, 99, 2, 1.0f, 0x4C5270UL, 0xC8B8C0UL, 0x4A4038UL },
		{ "050_floodvoi", -1, 99, 2, 1.0f, 0x26254CUL, 0xA08078UL, 0x3A302CUL },
		{ "050_floodvoi", 7, 99, 1, 0.0f, 0xA8D0FFUL, 0x2A3460UL, 0x1C2038UL },
		{ "070_waste", -1, 99, 2, 0.8f, 0x56607DUL, 0xD0DCECUL, 0x6A6458UL },
		/* (the cabin on its way there; the Ark's map room, where the Monitor's shell is dark) */
		{ "070_waste", 0, 0, 1, 0.0f, 0x9CB8F0UL, 0x1C2436UL, 0x141A28UL },
		{ "070_waste", 10, 10, 1, 0.0f, 0x80C0D8UL, 0x142420UL, 0x0C1614UL },
		{ "100_citadel", -1, 99, 2, 0.7f, 0x5C78A8UL, 0xC8D8F0UL, 0x4C5450UL },
		{ "110_hc", -1, 99, 1, 0.0f, 0xFFB070UL, 0x4A3428UL, 0x33241CUL },
		{ "120_halo", -1, 99, 2, 0.8f, 0x6A6E80UL, 0xB8BCC8UL, 0x9098A4UL },
		/* (the control room) */
		{ "120_halo", 2, 2, 1, 0.0f, 0x78C8B4UL, 0x16241EUL, 0x0E1814UL },
		{ "130_epilogue", -1, 99, 2, 0.6f, 0x8E6472UL, 0xF0C090UL, 0x483424UL },
	};
	unsigned long high = sky_dome_now ? sky_dome_now->zenith : 0x667084UL, middle = sky_dome_now ? sky_dome_now->horizon : 0xA8B0B7UL;
	unsigned long low = 0x423A33UL, index;
	int channel, kind = 2;
	float cover = 0.6f;

	for (index = 0; surroundings_map && index < sizeof(places) / sizeof(places[0]); index++)
	{
		if (strncmp(surroundings_map, places[index].map, 32) == 0 && surroundings_zone >= places[index].first &&
			surroundings_zone <= places[index].last)
		{
			kind = places[index].kind;
			cover = places[index].cover;
			high = places[index].high;
			middle = places[index].middle;
			low = places[index].low;
		}
	}
	xr_surroundings.kind = kind;
	xr_surroundings.cover = cover;
	for (channel = 0; channel < 3; channel++)
	{
		const int shift = 16 - 8 * channel;

		xr_surroundings.zenith[channel] = (float)((high >> shift) & 255) / 255.0f;
		xr_surroundings.horizon[channel] = (float)((middle >> shift) & 255) / 255.0f;
		xr_surroundings.ground[channel] = (float)((low >> shift) & 255) / 255.0f;
	}
	xr_surroundings.serial++;
}

void xr_game_set_zone(long zone)
{
	const int before = xr_surroundings.serial;
	struct xr_surroundings now;

	if (zone == surroundings_zone)
		return;
	surroundings_zone = zone;
	now = xr_surroundings;
	surroundings_place();
	/* (the same place: its pictures are not made again) */
	now.serial = xr_surroundings.serial;
	if (memcmp(&now, &xr_surroundings, sizeof(now)) == 0)
		xr_surroundings.serial = before;
}

/* (build 87) the sky's colours (0xRRGGBB) for the gradient and the water (xr_water.c): the settings
(HALO3_XBOX_SKY_ZENITH, _HORIZON), read once, where set; else the level's dome; else the old defaults. And a count
that changes with the map, for whoever keeps them */
static unsigned long zenith_setting = 0xFFFFFFFFUL, horizon_setting = 0xFFFFFFFFUL;

/* (build 102) the gradient of the sky object in view (xr_game.h), 0 for none of its own */
static unsigned long sky_object_colors;
/* (build 110) a cutscene's own sky and air (xr_moods.h) */
static int sky_cut_gradient(unsigned long *zenith, unsigned long *horizon);
static float shot_light, shot_air, shot_now, shot_sky;
static float world_light, world_glow;         /* (a shot's exposure: xr_game_set_world_exposure) */

/* a colour (0xRRGGBB) of what glows by itself, at the shot's exposure */
static unsigned long sky_exposed(unsigned long color)
{
	unsigned long out = color & 0xFF000000UL;
	int shift;

	if (world_glow == 1.0f)
		return color;
	for (shift = 0; shift < 24; shift += 8)
	{
		const float value = (float)(color >> shift & 255UL) * world_glow;

		out |= (unsigned long)(value > 255.0f ? 255.0f : value) << shift;
	}
	return out;
}
static float sky_cut_air(int channel);        /* 3: how dense; 0: the level's */

/* (build 110) whether this is a level of the campaign: their names begin with a number */
int xr_game_is_campaign(void)
{
	return sky_dome_now && sky_dome_now->map && sky_dome_now->map[0] >= '0' && sky_dome_now->map[0] <= '9';
}

void xr_game_sky_object_colors(unsigned long colors)
{
	if (colors != sky_object_colors)
	{
		sky_object_colors = colors;
		sky_map_changes++;
	}
}

/* 5, 6 and 5 bits of red, green and blue as 0xRRGGBB */
static unsigned long sky_color_of_565(unsigned long color)
{
	const unsigned long red = color >> 11 & 31UL, green = color >> 5 & 63UL, blue = color & 31UL;

	return (red << 3 | red >> 2) << 16 | (green << 2 | green >> 4) << 8 | (blue << 3 | blue >> 2);
}

static int sky_is_night(void);

void xr_game_sky_colors(unsigned long *zenith, unsigned long *horizon)
{
	static int settings_read;

	if (!settings_read)
	{
		settings_read = 1;
		zenith_setting = sky_color("HALO3_XBOX_SKY_ZENITH", 0xFFFFFFFFUL);
		horizon_setting = sky_color("HALO3_XBOX_SKY_HORIZON", 0xFFFFFFFFUL);
	}
	if (sky_is_night())
	{
		/* (deep blue where the light of dawn stands, black overhead) */
		*zenith = zenith_setting != 0xFFFFFFFFUL ? zenith_setting : 0x010207UL;
		*horizon = horizon_setting != 0xFFFFFFFFUL ? horizon_setting : 0x14244EUL;
		return;
	}
	*zenith = zenith_setting != 0xFFFFFFFFUL ? zenith_setting : sky_dome_now ? sky_dome_now->zenith : 0x2F5FA8UL;
	*horizon = horizon_setting != 0xFFFFFFFFUL ? horizon_setting : sky_dome_now ? sky_dome_now->horizon : 0xB9D2ECUL;
	if (sky_object_colors && !(sky_dome_now && !strcmp(sky_dome_now->map, "HALO3_XBOX_LOOK")))
	{
		if (zenith_setting == 0xFFFFFFFFUL)
			*zenith = sky_color_of_565(sky_object_colors >> 16 & 0xFFFFUL);
		if (horizon_setting == 0xFFFFFFFFUL)
			*horizon = sky_color_of_565(sky_object_colors & 0xFFFFUL);
	}
	sky_cut_gradient(zenith, horizon);
	*zenith = sky_exposed(*zenith);
	*horizon = sky_exposed(*horizon);
}

unsigned long xr_game_sky_changes(void)
{
	return sky_map_changes;
}

/* (build 87) the level's fog light (xr_fog.c): 1 where the table has no entry */
float xr_game_level_fog_light(int channel)
{
	const float cut = channel >= 0 && channel < 3 ? sky_cut_air(channel) : 0.0f;

	if (cut > 0.0f)
		return cut * world_light;
	return world_light * shot_air * (sky_dome_now && channel >= 0 && channel < 3 && sky_dome_now->fog_light[channel] > 0.0f ?
		sky_dome_now->fog_light[channel] : 1.0f);
}

/* (build 102) how much thicker than its own settings the level's air is (xr_fog.c) */
float xr_game_level_fog_density(void)
{
	const float cut = sky_cut_air(3);

	if (cut > 0.0f)
		return cut;
	return sky_dome_now && sky_dome_now->fog_density > 0.0f ? sky_dome_now->fog_density : 1.0f;
}

/* (build 96) whether the level's haze is brightest toward its sun (xr_fog.c), as the original's */
int xr_game_level_fog_toward_sun(void)
{
	return sky_dome_now && sky_dome_now->toward_sun;
}

int xr_game_sky_is_gradient(void)
{
	static int answer = -1;

	if (answer < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_SKY");

		answer = !(text && text[0] == 'm');
	}
	return answer;
}

/* (build 84) the camera the sky is painted for (render_objects.cpp, c_player_view::render): its forward, up and right
vectors and the tangents of half its view across and up */
static struct
{
	int set;
	float forward[3], up[3], right[3];
	float tan_x, tan_y;
} sky_camera;
float xr_game_probe_camera[3];            /* (a test's log: nx_pace.c) */

#define SKY_COLUMNS 9
#define SKY_ROWS 7

/* (after build 108) a dark sky without its bands, and the opening's stars; the sprites they share with the suns */
#include "xr_flare.h"
#include "xr_moods.h"
#include "xr_stars.h"

void xr_game_sky_camera(const float *forward, const float *up, float vertical_field_of_view, float aspect)
{
	float half;

	sky_camera.set = 0;
	/* (radians; degrees taken too) */
	if (vertical_field_of_view >= 3.1f && vertical_field_of_view < 179.0f)
		vertical_field_of_view *= 0.0174532925f;
	if (!forward || !up || !(vertical_field_of_view > 0.01f && vertical_field_of_view < 3.1f) || !(aspect > 0.1f))
		return;
	memcpy(sky_camera.forward, forward, sizeof(sky_camera.forward));
	xr_game_probe_camera[0] = forward[0];
	xr_game_probe_camera[1] = forward[1];
	xr_game_probe_camera[2] = forward[2];
	memcpy(sky_camera.up, up, sizeof(sky_camera.up));
	/* right = forward x up (the game's left is up x forward) */
	sky_camera.right[0] = forward[1] * up[2] - forward[2] * up[1];
	sky_camera.right[1] = forward[2] * up[0] - forward[0] * up[2];
	sky_camera.right[2] = forward[0] * up[1] - forward[1] * up[0];
	half = 0.5f * vertical_field_of_view;
	sky_camera.tan_y = (float)(sin((double)half) / cos((double)half));
	sky_camera.tan_x = sky_camera.tan_y * aspect;
	sky_camera.set = 1;
}

/* the gradient's colour at a row of the screen (as the strip below draws it) */
static unsigned long sky_gradient_at(float y, float upper, float line, unsigned long zenith, unsigned long horizon)
{
	unsigned long color = 0xFF000000UL;
	float share;
	int channel;

	if (y <= upper || line <= upper)
		return y <= upper ? zenith : horizon;
	if (y >= line)
		return horizon;
	share = (y - upper) / (line - upper);
	for (channel = 0; channel < 3; channel++)
	{
		const float a = (float)((zenith >> (8 * channel)) & 0xFFUL), b = (float)((horizon >> (8 * channel)) & 0xFFUL);

		color |= (unsigned long)(a + (b - a) * share + 0.5f) << (8 * channel);
	}
	return color;
}

void xr_game_sky_gradient(float forward_up)
{
	static unsigned long logged_change;
	unsigned long zenith, horizon;
	const struct xr_viewport *viewport = xr_viewport();
	struct xr_2d_state state;
	struct xr_screen_vertex vertices[8];
	float left, right, top, bottom, height, line, upper;
	int count = 0;

	if (!xr_in_frame() || viewport->right <= viewport->left || viewport->bottom <= viewport->top)
		return;
	xr_game_sky_colors(&zenith, &horizon);
	if (screen_camera.drawing && screen_dark)
		zenith = horizon = 0x020808UL;
	zenith |= 0xFF000000UL;
	horizon |= 0xFF000000UL;
	if (logged_change != sky_map_changes + 1)
	{
		logged_change = sky_map_changes + 1;
		xr_log("game: the sky's gradient: %06lx overhead, %06lx at the horizon (%s)", zenith & 0xFFFFFFUL,
			horizon & 0xFFFFFFUL, zenith_setting != 0xFFFFFFFFUL || horizon_setting != 0xFFFFFFFFUL ? "the settings" :
			sky_dome_now ? "the level's dome" : "the default");
	}
	left = (float)viewport->left;
	right = (float)viewport->right;
	top = (float)viewport->top;
	bottom = (float)viewport->bottom;
	height = bottom - top;
	/* the horizon's line on the screen: in the middle when the camera looks level, a screen's height off for
	about 50 degrees of pitch; the gradient runs a screen and a half up from it */
	forward_up = forward_up < -1.0f ? -1.0f : forward_up > 1.0f ? 1.0f : forward_up;
	line = top + height * 0.5f + forward_up * height * 1.3f;
	upper = line - height * 1.5f;
	xr_2d_state_default(&state);
	state.space = XR_SPACE_PIXELS;
	state.blend = XR_BLEND_OPAQUE;
	/* a strip from the top of the view down: zenith above the gradient, the gradient, the horizon's colour below */
#define SKY_ROW(y_value, color_value) \
	do { \
		float row = (y_value) < top ? top : (y_value) > bottom ? bottom : (y_value); \
		vertices[count].x = left; vertices[count].y = row; vertices[count].u = 0.0f; vertices[count].v = 0.0f; \
		vertices[count].color = (color_value); count++; \
		vertices[count].x = right; vertices[count].y = row; vertices[count].u = 0.0f; vertices[count].v = 0.0f; \
		vertices[count].color = (color_value); count++; \
	} while (0)
	/* (build 84) with the level's atmosphere: a grid over the view, each vertex the gradient behind the air in its
	direction and the light the air scatters toward the eye along it (xr_fog_sky); (build 110) without air too where the
	sky has a glow (xr_moods.h) */
	if ((xr_fog_active() || sky_mood_lit()) && sky_camera.set && !(screen_camera.drawing && screen_dark))
	{
		unsigned long brightest = 0, times;
		struct xr_screen_vertex grid[2 * SKY_COLUMNS];
		unsigned long colors[SKY_ROWS][SKY_COLUMNS];
		float ys[SKY_ROWS], xs[SKY_COLUMNS];
		int row, column;

		for (column = 0; column < SKY_COLUMNS; column++)
			xs[column] = left + (right - left) * (float)column / (float)(SKY_COLUMNS - 1);
		for (row = 0; row < SKY_ROWS; row++)
		{
			ys[row] = top + height * (float)row / (float)(SKY_ROWS - 1);
			for (column = 0; column < SKY_COLUMNS; column++)
			{
				/* (the screen's x and y to -1 to 1, right and up) */
				const float sx = 2.0f * (float)column / (float)(SKY_COLUMNS - 1) - 1.0f;
				const float sy = 1.0f - 2.0f * (float)row / (float)(SKY_ROWS - 1);
				float direction[3];
				int axis;

				for (axis = 0; axis < 3; axis++)
					direction[axis] = sky_camera.forward[axis] + sx * sky_camera.tan_x * sky_camera.right[axis] +
						sy * sky_camera.tan_y * sky_camera.up[axis];
				colors[row][column] = sky_gradient_at(ys[row], upper, line, zenith, horizon);
				if (xr_fog_active())
					colors[row][column] = xr_fog_sky(direction, colors[row][column]);
				/* (each channel's largest) */
				for (axis = 0; axis < 24; axis += 8)
					if ((colors[row][column] >> axis & 255UL) > (brightest >> axis & 255UL))
						brightest = (brightest & ~(255UL << axis)) | (colors[row][column] & 255UL << axis);
			}
		}
		sky_mood_grid(colors, &brightest);
		times = sky_smooth_begin(&state, brightest);
		for (row = 0; row + 1 < SKY_ROWS; row++)
		{
			for (column = 0; column < SKY_COLUMNS; column++)
			{
				grid[2 * column].x = xs[column];
				grid[2 * column].y = ys[row];
				grid[2 * column].u = grid[2 * column].v = 0.0f;
				grid[2 * column].color = colors[row][column];
				grid[2 * column + 1].x = xs[column];
				grid[2 * column + 1].y = ys[row + 1];
				grid[2 * column + 1].u = grid[2 * column + 1].v = 0.0f;
				grid[2 * column + 1].color = colors[row + 1][column];
				if (times)
				{
					grid[2 * column].color = sky_smooth_color(grid[2 * column].color, times);
					grid[2 * column + 1].color = sky_smooth_color(grid[2 * column + 1].color, times);
					grid[2 * column].u = grid[2 * column + 1].u = xs[column] * (1.0f / (float)SMOOTH_SIDE);
					grid[2 * column].v = ys[row] * (1.0f / (float)SMOOTH_SIDE);
					grid[2 * column + 1].v = ys[row + 1] * (1.0f / (float)SMOOTH_SIDE);
				}
			}
			xr_2d_draw(&state, XR_TRIANGLE_STRIP, grid, 2 * SKY_COLUMNS);
			game.frame_draws++;
		}
		if (sky_has_deck())
		{
			sky_deck();
			return;
		}
		if (sky_has_swirl())
		{
			sky_swirl_draw(sky_has_swirl());
			return;
		}
		sky_stars();
		return;
	}
	SKY_ROW(top, zenith);
	SKY_ROW(upper, zenith);
	SKY_ROW(line, horizon);
	SKY_ROW(bottom, horizon);
#undef SKY_ROW
	xr_2d_draw(&state, XR_TRIANGLE_STRIP, vertices, (unsigned long)count);
	game.frame_draws++;
}

/* (build 102) the sky model's picture (xr_game.h). A grid over the view: each vertex takes the picture's place from its
direction's azimuth and elevation (across a cell the two run straight to within a texel), and lets the sky through as
the air does (xr_fog.c). The azimuth is measured from the view's middle, so no cell crosses the picture's seam; the
texture wraps there. */
#define PANORAMA_COLUMNS 13
#define PANORAMA_ROWS 9
/* (build 110) the angles the picture holds; the Ark's map room's holds the falls under the sea as well: known by the sky's
gradient (recipes.py: --sky-elevation-for, --sky-dome) */
static float panorama_low = -8.0f, panorama_high = 56.0f;
#define PANORAMA_LOW panorama_low
#define PANORAMA_HIGH panorama_high
/* (build 108) below the picture: mirrored, and gone over so many degrees into the horizon's colour (its last row
stretched down made stripes wherever one looks past the level's edge) */
#define PANORAMA_FADE 12.0f

void xr_game_sky_panorama(const void *texture_header)
{
	static int enabled = -1;
	static float haze = 1.0f;
	static unsigned long logged_change;
	const float two_pi = 6.2831853f, degrees = 57.2957795f;
	const struct xr_viewport *viewport = xr_viewport();
	struct xr_2d_state state;
	struct xr_screen_vertex grid[PANORAMA_ROWS][PANORAMA_COLUMNS], strip[2 * PANORAMA_COLUMNS];
	float left, top, width, height, ahead;
	int row, column;

	if (enabled < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_SKY_PICTURE");

		enabled = !(text && text[0] == '0');
		text = port_xbox_getenv("HALO3_XBOX_SKY_HAZE");
		haze = text && *text ? (float)strtod(text, NULL) : 1.0f;
	}
	if (!enabled || !texture_header || !sky_camera.set || sky_has_deck() || sky_has_swirl() || (screen_camera.drawing && screen_dark) || !xr_in_frame() || viewport->right <= viewport->left ||
		viewport->bottom <= viewport->top)
		return;
	panorama_low = sky_object_colors == 0x7D3ADF3EUL || sky_object_colors == 0x082328A8UL ? -30.0f : -8.0f;
	panorama_high = panorama_low < -20.0f ? 40.0f : 56.0f;
	xr_2d_state_default(&state);
	state.space = XR_SPACE_PIXELS;
	state.blend = XR_BLEND_PREMULTIPLIED_ALPHA;
	state.address_u = XR_ADDRESS_WRAP;
	if (!sky_is_night() && sky_mood_twice())
		state.combine = XR_COMBINE_MODULATE_2X;
	state.texture = xr_bitmap_texture_capped(texture_header, 2048);
	if (!state.texture)
		return; /* (not there yet: the pager has been asked) */
	if (logged_change != sky_map_changes + 1)
	{
		logged_change = sky_map_changes + 1;
		xr_log("game: the sky's picture: %lux%lu", (unsigned long)state.texture->width, (unsigned long)state.texture->height);
	}
	left = (float)viewport->left;
	top = (float)viewport->top;
	width = (float)(viewport->right - viewport->left);
	height = (float)(viewport->bottom - viewport->top);
	ahead = (float)xr_atan2((double)sky_camera.forward[1], (double)sky_camera.forward[0]);
	for (row = 0; row < PANORAMA_ROWS; row++)
	{
		const float across = (float)row / (float)(PANORAMA_ROWS - 1);

		for (column = 0; column < PANORAMA_COLUMNS; column++)
		{
			const float along = (float)column / (float)(PANORAMA_COLUMNS - 1);
			const float sx = (2.0f * along - 1.0f) * sky_camera.tan_x, sy = (1.0f - 2.0f * across) * sky_camera.tan_y;
			struct xr_screen_vertex *vertex = &grid[row][column];
			float direction[3], flat, length, turn, elevation, through;
			unsigned long share;
			int axis;

			for (axis = 0; axis < 3; axis++)
				direction[axis] = sky_camera.forward[axis] + sx * sky_camera.right[axis] + sy * sky_camera.up[axis];
			flat = direction[0] * direction[0] + direction[1] * direction[1];
			length = xr_sqrtf((flat + direction[2] * direction[2]));
			flat = xr_sqrtf(flat);
			turn = (float)xr_atan2((double)direction[1], (double)direction[0]) - ahead;
			if (turn > 0.5f * two_pi)
				turn -= two_pi;
			else if (turn < -0.5f * two_pi)
				turn += two_pi;
			elevation = (float)xr_atan2((double)direction[2], (double)flat) * degrees;
			for (axis = 0; axis < 3; axis++)
				direction[axis] /= length;
			through = 1.0f - haze * (1.0f - xr_fog_sky_through(direction));
			through = through < 0.0f ? 0.0f : through > 1.0f ? 1.0f : through;
			if (elevation < PANORAMA_LOW)
				through *= elevation > PANORAMA_LOW - PANORAMA_FADE ? 1.0f + (elevation - PANORAMA_LOW) / PANORAMA_FADE : 0.0f;
			share = (unsigned long)(through * 255.0f + 0.5f);
			vertex->x = left + width * along;
			vertex->y = top + height * across;
			vertex->u = 0.5f - (ahead + turn) / two_pi;
			vertex->v = (PANORAMA_HIGH - elevation) / (PANORAMA_HIGH - PANORAMA_LOW);
			vertex->color = share << 24 | share << 16 | share << 8 | share;
			if (sky_is_night())
				vertex->color = share << 24 | (share * 150UL >> 8) << 16 | (share * 170UL >> 8) << 8 | (share * 215UL >> 8);
			else
				vertex->color = world_glow == 1.0f ? sky_mood_picture(share, direction) : (sky_exposed(sky_mood_picture(share, direction)) & 0xFFFFFFUL) | share << 24;
		}
	}
	for (row = 0; row + 1 < PANORAMA_ROWS; row++)
	{
		/* (a row wholly above the picture or behind solid air) */
		int seen = 0;

		state.address_v = XR_ADDRESS_CLAMP;
		for (column = 0; column < PANORAMA_COLUMNS; column++)
		{
			if (grid[row + 1][column].v > 1.0f || grid[row][column].v > 1.0f)
				state.address_v = XR_ADDRESS_MIRROR;
			strip[2 * column] = grid[row][column];
			strip[2 * column + 1] = grid[row + 1][column];
			seen |= (grid[row][column].v > 0.0f || grid[row + 1][column].v > 0.0f) &&
				((grid[row][column].color | grid[row + 1][column].color) & 0xFFUL) > 1;
		}
		if (!seen)
			continue;
		xr_2d_draw(&state, XR_TRIANGLE_STRIP, &strip[0], 2 * PANORAMA_COLUMNS);
		game.frame_draws++;
	}
}

/* (build 108: the suns and their flares are above, before the gradient) */

/* ---------- the cutscenes' grades (build 110) */

#include "xr_grade.h"

/* ---------- the screen effect */

void xr_game_screen_filter(const float *channels, const float *filter, const float *floor)
{
	static float logged[6];
	const struct xr_viewport *viewport = xr_viewport();
	struct xr_2d_state state;
	float scale, exposure, brightness, boost, multiply[3], subtract[3], largest = 0.0f, changed = 0.0f, grade[3] = { 1.0f, 1.0f, 1.0f };
	unsigned long color;
	int channel, step;

	if (!xr_in_frame() || !channels || !filter || !floor)
		return;
	/* (build 110) the shot's own grade: its floor off first, its gain with the effect's */
	grade_floor(grade);
	/* as rasterizer_set_hue_saturation_constants and its caller have them: the filter (0 to 1) times a brightness
	scale and the exposure scale; the floor and the square of the brightness come off */
	brightness = channels[5];
	scale = brightness * brightness * 10.0f + 1.0f;
	exposure = channels[6] + 1.0f - channels[7];
	exposure = exposure < 0.01f ? 0.01f : exposure > 10.0f ? 10.0f : exposure;
	/* The effect's light intensity is a boost of the camera's exposure, in stops (c_player_view::
	setup_camera_fx_parameters): the main menu's filter is a dark blue over a view exposed far up. This renderer has
	no exposure of its own, so the boost is all of it: two to its power, held to a sixteenth and to four. The next
	frame's materials are drawn brighter by up to two of it (their colour constants: the frame buffer's eight bits
	keep their steps that way); what is left multiplies the frame here with the filter. */
	boost = 1.0f;
	for (step = 0; step < 4 && channels[0] - (float)step >= 1.0f; step++)
		boost *= 2.0f;
	{
		const float part = channels[0] - (float)step;

		if (channels[0] < 0.0f)
			boost = channels[0] < -4.0f ? 0.0625f : 1.0f / (1.0f - channels[0] * 0.75f);
		else if (step < 4)
			boost *= 1.0f + part * (0.414f + 0.586f * part) * (part > 0.0f ? 1.0f : 0.0f) * (part < 1.0f ? 1.0f : 0.0f);
	}
	/* (build 102) The campaign's levels carry their own exposure in their lightmaps, and the picture here is a display's
	(light to the 1 / 2.2): so many stops are that many divided by 2.2 there. The boost above made the opening's night,
	three stops up, white. (Names of campaign levels begin with their number.) */
	if (sky_dome_now && sky_dome_now->map[0] >= '0' && sky_dome_now->map[0] <= '9')
	{
		float stops = channels[0] / 2.2f;

		boost = 1.0f;
		stops = stops < -4.0f ? -4.0f : stops > 2.0f ? 2.0f : stops;
		for (; stops >= 1.0f; stops -= 1.0f)
			boost *= 2.0f;
		for (; stops < 0.0f; stops += 1.0f)
			boost *= 0.5f;
		boost *= 1.0f + stops * (0.6565f + 0.3435f * stops);
	}
	/* A STAND-IN, until the renderer has the levels' baked lighting and an exposure: a filter that darkens (the
	main menu's is 0.06, 0.10, 0.24) was made for a view lit and exposed well above one; the view here is its
	surfaces' plain colours, a third or so. So a dark filter is brought up until its largest channel is one, by up
	to four: the menu's blue then has the brightness it has on the Xbox 360. */
	{
		float filter_largest = 0.0f;

		for (channel = 0; channel < 3; channel++)
		{
			const float pinned = (filter[channel] < 0.0f ? 0.0f : filter[channel] > 1.0f ? 1.0f : filter[channel]) * scale * exposure;

			if (pinned > filter_largest)
				filter_largest = pinned;
		}
		if (filter_largest > 0.0f && filter_largest < 1.0f)
			boost *= filter_largest < 0.25f ? 4.0f : 1.0f / filter_largest;
	}
	boost = boost > 4.0f ? 4.0f : boost;
	/* (after build 108) The opening's night is as dark as the original's: black trees before a deep blue sky. Three stops
	up, everything was drawn four times over: green trees, and the sky's steps twice as high */
	if (sky_is_night())
		boost = scale = exposure = 1.0f;
	game.exposure_materials = boost > 2.0f ? 2.0f : boost;
	boost /= game.exposure_applied > 0.0f ? game.exposure_applied : 1.0f;
	for (channel = 0; channel < 3; channel++)
	{
		const float pinned = filter[channel] < 0.0f ? 0.0f : filter[channel] > 1.0f ? 1.0f : filter[channel];

		multiply[channel] = pinned * scale * exposure * boost * grade[channel];
		subtract[channel] = floor[channel] + brightness * brightness;
		if (multiply[channel] > largest)
			largest = multiply[channel];
		changed += (multiply[channel] - logged[channel]) * (multiply[channel] - logged[channel]) +
			(subtract[channel] - logged[3 + channel]) * (subtract[channel] - logged[3 + channel]);
	}
	if (changed > 0.0004f)
	{
		/* (each value in thousandths: the log has no floats) */
		xr_log("game: screen effect: the frame times (%ld %ld %ld)/1000 less (%ld %ld %ld)/1000; light intensity %ld/1000 (materials times %ld/1000); saturation %ld/1000, hue %ld (not applied)",
			(long)(multiply[0] * 1000.0f), (long)(multiply[1] * 1000.0f), (long)(multiply[2] * 1000.0f),
			(long)(subtract[0] * 1000.0f), (long)(subtract[1] * 1000.0f), (long)(subtract[2] * 1000.0f),
			(long)(channels[0] * 1000.0f), (long)(game.exposure_applied * 1000.0f),
			(long)((1.0f + channels[3] - channels[4]) * 1000.0f), (long)(channels[2] - channels[1]));
		memcpy(logged, multiply, sizeof(multiply));
		memcpy(logged + 3, subtract, sizeof(subtract));
	}
	xr_2d_state_default(&state);
	state.space = XR_SPACE_PIXELS;
	/* a factor above two: the frame doubled first, as often as it takes (at most twice) */
	for (step = 0; step < 2 && largest > 2.0f; step++)
	{
		state.blend = XR_BLEND_DOUBLE_MULTIPLY;
		xr_2d_rectangle(&state, (float)viewport->left, (float)viewport->top, (float)viewport->right, (float)viewport->bottom,
			0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFFUL);
		for (channel = 0; channel < 3; channel++)
			multiply[channel] *= 0.5f;
		largest *= 0.5f;
	}
	if (largest > 1.004f || multiply[0] < 0.996f || multiply[1] < 0.996f || multiply[2] < 0.996f)
	{
		/* up to one: destination times source; up to two: twice that, of half the factor */
		const float divide = largest > 1.0f ? 2.0f : 1.0f;
		unsigned long bytes[3];

		for (channel = 0; channel < 3; channel++)
		{
			float value = multiply[channel] / divide;

			value = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
			bytes[channel] = (unsigned long)(value * 255.0f + 0.5f);
		}
		color = 0xFF000000UL | (bytes[0] << 16) | (bytes[1] << 8) | bytes[2];
		state.blend = largest > 1.0f ? XR_BLEND_DOUBLE_MULTIPLY : XR_BLEND_MULTIPLY;
		xr_2d_rectangle(&state, (float)viewport->left, (float)viewport->top, (float)viewport->right, (float)viewport->bottom,
			0.0f, 0.0f, 1.0f, 1.0f, color);
	}
	if (subtract[0] > 0.004f || subtract[1] > 0.004f || subtract[2] > 0.004f || subtract[0] < -0.004f || subtract[1] < -0.004f ||
		subtract[2] < -0.004f)
	{
		/* (a negative floor adds) */
		const int adds = subtract[0] + subtract[1] + subtract[2] < 0.0f;
		unsigned long bytes[3];

		for (channel = 0; channel < 3; channel++)
		{
			float value = adds ? -subtract[channel] : subtract[channel];

			value = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
			bytes[channel] = (unsigned long)(value * 255.0f + 0.5f);
		}
		color = 0xFF000000UL | (bytes[0] << 16) | (bytes[1] << 8) | bytes[2];
		state.blend = adds ? XR_BLEND_ADDITIVE : XR_BLEND_SUBTRACT;
		xr_2d_rectangle(&state, (float)viewport->left, (float)viewport->top, (float)viewport->right, (float)viewport->bottom,
			0.0f, 0.0f, 1.0f, 1.0f, color);
	}
}

/* ---------- meshes */

void xr_game_set_material_scale(long family, float scale)
{
	int index;

	if (!game.material_scale_set)
	{
		for (index = 0; index < XR_GAME_MATERIALS_COUNT; index++)
			game.material_scale[index] = 1.0f;
		game.material_scale_set = 1;
	}
	if (family < 0 || family >= XR_GAME_MATERIALS_COUNT)
		return;
	if (scale < 0.0f)
		scale = 0.0f;
	if (scale > 2.0f)
		scale = 2.0f;
	game.material_scale[family] = scale;
}

/* The surfaces drawn grey, or left out, for want of a texture: which materials, and why (the hook's state of its
search for the diffuse map; from 10 up, 10 + xr_bitmap_texture_missing's answer for a header that was found), with
the header's format. The most frequent are logged with the statistics. */
#define UNTEXTURED_COUNT 96
static struct
{
	long material;
	unsigned long reason, format, count;
} untextured[UNTEXTURED_COUNT];

static void note_untextured(const struct xr_game_mesh *source)
{
	unsigned long reason = (unsigned long)source->texture_state, format = 0;
	int index;

	if (source->texture_header && source->texture_header != (const void *)-1)
		reason = 10 + (unsigned long)xr_bitmap_texture_missing(source->texture_header, &format);
	for (index = 0; index < UNTEXTURED_COUNT; index++)
	{
		if (untextured[index].count && untextured[index].material == source->material && untextured[index].reason == reason)
		{
			untextured[index].count++;
			return;
		}
		if (!untextured[index].count)
		{
			untextured[index].material = source->material;
			untextured[index].reason = reason;
			untextured[index].format = format;
			untextured[index].count = 1;
			return;
		}
	}
}

static void log_untextured(void)
{
	int line, index;

	for (line = 0; line < 20; line++)
	{
		int best = -1;

		for (index = 0; index < UNTEXTURED_COUNT; index++)
			if (untextured[index].count && (best < 0 || untextured[index].count > untextured[best].count))
				best = index;
		if (best < 0)
			break;
		xr_log("game: untextured: material %08lx reason %lu format %08lx x%lu", (unsigned long)untextured[best].material,
			untextured[best].reason, untextured[best].format, untextured[best].count);
		untextured[best].count = 0;
	}
	memset(untextured, 0, sizeof(untextured));
}

static void mesh_skipped(int reason, const char *what, long number)
{
	game.mesh_skipped[reason]++;
	if (!(game.mesh_reported & (1UL << reason)))
	{
		game.mesh_reported |= 1UL << reason;
		xr_log("game: a mesh part is not drawn: %s (%ld); others like it are only counted", what, number);
	}
}

static int address_of(long mode)
{
	/* the game's e_sampler_address_mode */
	return mode == 0 ? XR_ADDRESS_WRAP : mode == 2 ? XR_ADDRESS_MIRROR : mode == 3 ? XR_ADDRESS_BORDER : XR_ADDRESS_CLAMP;
}

/* How bright a lit level is drawn (HALO3_XBOX_LIGHT_GAIN, 1.8 unless set): a level's colours are dark by themselves
(Valhalla's grass is about 60, 62, 28 of 255), and the Xbox 360 drew them under a sun several times "one" and an
exposure; the baked lightmap's texels stop at one, so the gain stands in for both. The combiner doubles and the
colour stops at one, so the most a surface gets is twice its texture times its light. */
/* (build 105) xr_game_set_world_exposure: the level's share of its light, linear and as the display shows it */
static float world_exposure = 1.0f, world_light = 1.0f;
/* (build 110) and of what glows by itself (screens, the sky): the Xbox 360 had an exposure of its own for that, which follows the
camera's by three tenths of its stops */
static float world_glow = 1.0f;

void xr_game_set_world_exposure(float exposure, float display, float glow)
{
	if (!(exposure > 0.0f) || !(display > 0.0f) || !(glow > 0.0f) || exposure > 64.0f)
		exposure = display = glow = 1.0f;
	world_glow = glow;
	world_exposure = exposure;
	world_light = display;
	xr_log("game: a cutscene's shot leaves the level %ld thousandths of its light (%ld on the display)",
		(long)(world_exposure * 1000.0f), (long)(world_light * 1000.0f));
}

float xr_game_world_exposure(void)
{
	return world_exposure;
}

/* (after build 108) the level's light in the opening's night, against its own (HALO3_XBOX_NIGHT_LIGHT), and its colour */
static float night_light = 0.9f;
static const float night_tint[3] = { 0.80f, 0.92f, 1.20f };

static float light_tint(int channel)
{
	return sky_is_night() ? night_tint[channel] : level_tint[channel];
}

static float light_gain(void)
{
	static float gain = -1.0f;

	if (gain < 0.0f)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_LIGHT_GAIN");
		double value = text && *text ? strtod(text, NULL) : 1.8;

		gain = value < 0.25 ? 0.25f : value > 4.0 ? 4.0f : (float)value;
		text = port_xbox_getenv("HALO3_XBOX_NIGHT_LIGHT");
		if (text && *text)
			night_light = (float)strtod(text, NULL);
	}
	/* (build 87) times the level's own factor (the sky's table above) */
	return shot_now * (sky_dome_now && sky_dome_now->light > 0.0f ? gain * sky_dome_now->light * (sky_is_night() ? night_light : 1.0f) : gain);
}

/* what glows by itself takes less of the shot's light: the level's lamps and pictures its root, people (Cortana) and
what is on a screen nothing */
static float glow_share(int person)
{
	if (screen_camera.drawing)
		return 1.0f;
	if (person)
		return 1.0f;
	return xr_sqrtf(shot_light);
}

/* (build 110) a light with the shot's share in it stops where it did without: at white, and the share of that (a wall ten
times over white stayed white in a shot of a tenth of the light) */
static float light_stop(float value, float most)
{
	if (shot_now < 1.0f)
		most *= shot_now;
	return value > most ? most : value;
}

static int lightmaps_enabled(void)
{
	static int enabled = -1;

	if (enabled < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_LIGHTMAP");

		enabled = !(text && text[0] == '0');
	}
	return enabled;
}

/* HALO3_XBOX_MESH_DEBUG=1: each skinned vertex buffer the game draws, once: its size, the nodes it was given, the
highest node number its vertices name, how many vertices' weights do not add up to one, and its first vertex. */
static void skinned_debug(const struct xr_game_mesh *source)
{
	static int enabled = -1;
	static const void *seen[160];
	static int seen_count;
	const unsigned char *vertex;
	unsigned long node_offset, weight_offset, index, highest = 0, uneven = 0, zero = 0;
	int entry;

	if (enabled < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_MESH_DEBUG");

		enabled = text && text[0] == '1';
	}
	if (!enabled || seen_count >= 160)
		return;
	for (entry = 0; entry < seen_count; entry++)
	{
		if (seen[entry] == (const void *)((const unsigned char *)source->vertices + (unsigned long)(source->indices - (const unsigned short *)0) % 8191))
			return;
	}
	seen[seen_count++] = (const void *)((const unsigned char *)source->vertices + (unsigned long)(source->indices - (const unsigned short *)0) % 8191);
	node_offset = source->vertex_stride == 20 ? 12 : 24;
	weight_offset = node_offset + 4;
	if (source->vertex_stride < (long)weight_offset + 4)
		return;
	for (index = 0; index < (unsigned long)source->vertex_count; index++)
	{
		unsigned long sum = 0;
		int slot;

		vertex = (const unsigned char *)source->vertices + index * (unsigned long)source->vertex_stride;
		for (slot = 0; slot < 4; slot++)
		{
			if (vertex[weight_offset + slot] && vertex[node_offset + slot] > highest)
				highest = vertex[node_offset + slot];
			sum += vertex[weight_offset + slot];
		}
		if (sum < 250 || sum > 260)
			uneven++;
		if (!sum)
			zero++;
	}
	{
		/* (the first few vertices that blend several nodes; then where each node is: its matrix's last column) */
		char text[400];
		int length = 0, shown = 0;
		long node;

		for (index = 0; index < (unsigned long)source->vertex_count && shown < 6; index++)
		{
			vertex = (const unsigned char *)source->vertices + index * (unsigned long)source->vertex_stride;
			if ((vertex[weight_offset] != 0) + (vertex[weight_offset + 1] != 0) + (vertex[weight_offset + 2] != 0) +
				(vertex[weight_offset + 3] != 0) < 2)
				continue;
			length += snprintf(text + length, sizeof(text) - (size_t)length, " [%u %u %u %u / %u %u %u %u]",
				vertex[node_offset], vertex[node_offset + 1], vertex[node_offset + 2], vertex[node_offset + 3],
				vertex[weight_offset], vertex[weight_offset + 1], vertex[weight_offset + 2], vertex[weight_offset + 3]);
			shown++;
		}
		if (shown)
			xr_log("game: skinned %p: blended vertices (nodes / weights):%s", source->vertices, text);
		if (source->nodes && source->node_count > 8)
		{
			for (node = 0; node < source->node_count && node < 60; node += 6)
			{
				long each;

				length = 0;
				for (each = node; each < node + 6 && each < source->node_count; each++)
				{
					const float *rows = source->nodes + each * 12;

					length += snprintf(text + length, sizeof(text) - (size_t)length, " %ld:(%ld %ld %ld)", each,
						(long)(rows[3] * 1000.0f), (long)(rows[7] * 1000.0f), (long)(rows[11] * 1000.0f));
				}
				xr_log("game: skinned %p: nodes at (thousandths)%s", source->vertices, text);
			}
		}
	}
	if (source->nodes && source->compression && source->indices && source->index_count >= 3)
	{
		/* Every triangle of this draw, skinned here as the vertex program does it (the packed position into the
		model's box, then the nodes' matrices by the weights): how many come out with a side longer than a third
		of a world unit (a metre), and the first of them. */
		unsigned long triangles = 0, long_ones = 0, bad_node = 0, bind_long = 0;
		long first_bad = -1;
		long position;
		long bad_vertex[3] = { 0, 0, 0 };
		float bad_points[3][3];
		const int strip = source->primitive_type == 5;
		const long steps = strip ? source->index_count - 2 : source->index_count / 3;

		memset(bad_points, 0, sizeof(bad_points));
		for (position = 0; position < steps; position++)
		{
			float points[3][3], models[3][3];
			long corners[3];
			int corner, degenerate = 0;

			for (corner = 0; corner < 3; corner++)
			{
				corners[corner] = source->indices[strip ? position + corner : position * 3 + corner];
				if (corners[corner] == 0xFFFF || corners[corner] >= source->vertex_count)
					degenerate = 1;
			}
			if (degenerate || corners[0] == corners[1] || corners[1] == corners[2] || corners[0] == corners[2])
				continue;
			for (corner = 0; corner < 3; corner++)
			{
				const unsigned char *v = (const unsigned char *)source->vertices + corners[corner] * (unsigned long)source->vertex_stride;
				const unsigned short *packed = (const unsigned short *)v;
				float model[3], world[3] = { 0.0f, 0.0f, 0.0f }, total = 0.0f;
				int axis, slot;

				for (axis = 0; axis < 3; axis++)
					model[axis] = (float)packed[axis] * (1.0f / 65535.0f) * source->compression[axis] + source->compression[4 + axis];
				for (slot = 0; slot < 4; slot++)
				{
					const unsigned long node = v[node_offset + slot];
					const float weight = (float)v[weight_offset + slot] * (1.0f / 255.0f);
					const float *rows;

					if (weight == 0.0f)
						continue;
					if ((long)node >= source->node_count)
					{
						bad_node++;
						continue;
					}
					rows = source->nodes + node * 12;
					total += weight;
					for (axis = 0; axis < 3; axis++)
						world[axis] += weight * (rows[axis * 4] * model[0] + rows[axis * 4 + 1] * model[1] +
							rows[axis * 4 + 2] * model[2] + rows[axis * 4 + 3]);
				}
				for (axis = 0; axis < 3; axis++)
				{
					/* (by the weights' sum, as the vertex program: the bytes add up to 255 or to 256) */
					points[corner][axis] = total > 0.0f ? world[axis] / total : world[axis];
					models[corner][axis] = model[axis];
				}
			}
			triangles++;
			/* (the same test on the model's own positions, before any node moves them) */
			for (corner = 0; corner < 3; corner++)
			{
				const float *a = models[corner], *b = models[(corner + 1) % 3];
				const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];

				if (dx * dx + dy * dy + dz * dz > 0.3f * 0.3f)
				{
					bind_long++;
					break;
				}
			}
			for (corner = 0; corner < 3; corner++)
			{
				const float *a = points[corner], *b = points[(corner + 1) % 3];
				const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];

				if (dx * dx + dy * dy + dz * dz > 0.3f * 0.3f)
				{
					long_ones++;
					if (first_bad < 0)
					{
						first_bad = position;
						memcpy(bad_vertex, corners, sizeof(bad_vertex));
						memcpy(bad_points, points, sizeof(bad_points));
					}
					break;
				}
			}
		}
		xr_log("game: skinned %p: on the processor %lu triangles, %lu with a side over 0.3, %lu weights on nodes not given; "
			"model box (thousandths) %ld %ld %ld from %ld %ld %ld",
			source->vertices, triangles, long_ones, bad_node,
			(long)(source->compression[0] * 1000.0f), (long)(source->compression[1] * 1000.0f), (long)(source->compression[2] * 1000.0f),
			(long)(source->compression[4] * 1000.0f), (long)(source->compression[5] * 1000.0f), (long)(source->compression[6] * 1000.0f));
		xr_log("game: skinned %p: %lu of them long before skinning (the model's own positions)", source->vertices, bind_long);
		if (first_bad >= 0)
		{
			int corner;

			for (corner = 0; corner < 3; corner++)
			{
				const unsigned char *v = (const unsigned char *)source->vertices + bad_vertex[corner] * (unsigned long)source->vertex_stride;

				xr_log("game: skinned %p: long triangle %ld corner %d: vertex %ld at (%ld %ld %ld), nodes %u %u %u %u weights %u %u %u %u",
					source->vertices, first_bad, corner, bad_vertex[corner],
					(long)(bad_points[corner][0] * 1000.0f), (long)(bad_points[corner][1] * 1000.0f), (long)(bad_points[corner][2] * 1000.0f),
					v[node_offset], v[node_offset + 1], v[node_offset + 2], v[node_offset + 3],
					v[weight_offset], v[weight_offset + 1], v[weight_offset + 2], v[weight_offset + 3]);
				{
					/* where the model has this corner, and where each of its nodes alone would put it */
					const unsigned short *packed = (const unsigned short *)v;
					float model[3];
					int axis, slot;

					for (axis = 0; axis < 3; axis++)
						model[axis] = (float)packed[axis] * (1.0f / 65535.0f) * source->compression[axis] + source->compression[4 + axis];
					xr_log("game: skinned %p:   corner %d in the model at (%ld %ld %ld), packed %u %u %u %u", source->vertices, corner,
						(long)(model[0] * 1000.0f), (long)(model[1] * 1000.0f), (long)(model[2] * 1000.0f),
						packed[0], packed[1], packed[2], packed[3]);
					for (slot = 0; slot < 4; slot++)
					{
						const unsigned long node = v[node_offset + slot];
						const float *rows;
						float world[3], lengths[3];

						if (!v[weight_offset + slot] || (long)node >= source->node_count)
							continue;
						rows = source->nodes + node * 12;
						for (axis = 0; axis < 3; axis++)
						{
							world[axis] = rows[axis * 4] * model[0] + rows[axis * 4 + 1] * model[1] + rows[axis * 4 + 2] * model[2] +
								rows[axis * 4 + 3];
							lengths[axis] = rows[axis * 4] * rows[axis * 4] + rows[axis * 4 + 1] * rows[axis * 4 + 1] +
								rows[axis * 4 + 2] * rows[axis * 4 + 2];
						}
						xr_log("game: skinned %p:   corner %d by node %lu alone (%ld %ld %ld); rows' squared lengths x1000 %ld %ld %ld, "
							"last column %ld %ld %ld", source->vertices, corner, node,
							(long)(world[0] * 1000.0f), (long)(world[1] * 1000.0f), (long)(world[2] * 1000.0f),
							(long)(lengths[0] * 1000.0f), (long)(lengths[1] * 1000.0f), (long)(lengths[2] * 1000.0f),
							(long)(rows[3] * 1000.0f), (long)(rows[7] * 1000.0f), (long)(rows[11] * 1000.0f));
					}
				}
			}
		}
	}
	vertex = (const unsigned char *)source->vertices;
	xr_log("game: skinned %p: %ld vertices of %ld bytes, %ld nodes given, highest named %lu, weights: %lu not one, %lu none; "
		"first vertex nodes %u %u %u %u weights %u %u %u %u; material %08lx, %ld indices",
		source->vertices, source->vertex_count, source->vertex_stride, source->node_count, highest, uneven, zero,
		vertex[node_offset], vertex[node_offset + 1], vertex[node_offset + 2], vertex[node_offset + 3],
		vertex[weight_offset], vertex[weight_offset + 1], vertex[weight_offset + 2], vertex[weight_offset + 3],
		(unsigned long)source->material, source->index_count);
}

/* ---------- (h3_terrain.py) a terrain's layers

Halo 3's terrain shader ('rmtr') mixes up to four materials by the weights of its blend map, each its base map times
its detail map, tiled at scales of its own. The console's map converter (h3x_terrain.py) bakes the mix into one
colour map (B, tint_texture) laid once over the terrain and points the "diffuse map" at one layer's own map (A), so
the console drew A * B * 4 * lightmap: the grain of that one layer over rock, grass and snow alike. The other layers'
maps are still in the map, and the hook names them (render_mesh.cpp). Now each layer has its own grain:
- the weights: the renderer's texture of the blend map (xr_bitmap_terrain_weights): up to three more layers' shares
  in red, green and blue; in alpha A's weight: the rest (A's layer, and any layer with no map to draw), and the
  layers that keep A's grain under their own (below);
- the first pass: as before by A's weight, A's mean colour by the others';
- a second pass multiplies the frame by (1 - the three shares + the sum of each share times its map over the map's
  mean colour), so that where a layer lies, the colour map (which has the colours) is times that layer's own grain.
A layer whose only map is a small one (64 texels or less: the converter keeps a terrain's detail maps at 32) and more
than twice as coarse as A keeps A's grain under it, its own map over A as the Xbox 360's detail map was over its base
map: on its own it was a blur close up (Valhalla's grass layers: 32 texels 70 times across against A's 256 40 times).
A layer's map is its base map when that has a texture and repeats (more than 1.5 times across: a map laid once over
the terrain is in the colour map already), else its detail map. A material whose second pass would cover under 8% of
its blend map keeps the one pass. Worked out once a material (and again now and then while a map it wanted has no
texture yet); HALO3_XBOX_TERRAIN_LAYERS: 0 the one map (as before), 1 the layers (the default), 2 the two in turn
every 48 frames, named on the screen (a test). */
#define TERRAIN_SETUPS 16
#define TERRAIN_SHARE_MINIMUM 0.08f
#define TERRAIN_RECHECK_FRAMES 64

/* what a setup was worked out from: the hook's fields */
struct terrain_source
{
	const void *blend, *grain, *tint;
	float blend_transform[4];
	long blend_address_mode, mask, grain_layer;
	const void *headers[4][2];
	float transforms[4][2][4];
	long address_modes[4][2], filter_modes[4][2];
	const void *weights;               /* (build 107) the converter's own */
	long places;
};

struct terrain_setup
{
	long material;
	struct terrain_source from;
	unsigned long frame;               /* when it was worked out */
	int complete;                      /* every map it looked at had its texture (else worked out again now and then) */
	int split;                         /* the layers are drawn: the weights and a second pass */
	int count;                         /* the second pass's layers */
	int layers[3], kinds[3];           /* each one's layer (0 to 3) and map (0 its base map, 1 its detail map) */
	const void *headers[3];
	float scales[3][2];
	int filters[3], addresses[3][2];
	float factors[3][3];               /* 0.125 / the map's mean colour */
	float grain_mean[3];               /* the diffuse map's (A) */
	float shares[3];                   /* of the blend map */
	int keeps[3];                      /* the layer keeps A's grain under its own map (its map small and coarse) */
	unsigned long reported;            /* the outcome last logged */
};

static struct terrain_setup terrain_setups[TERRAIN_SETUPS];
static unsigned long terrain_next;

static int terrain_mode(void)
{
	static int mode = -1;

	if (mode < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_TERRAIN_LAYERS");

		mode = text && text[0] >= '0' && text[0] <= '2' ? text[0] - '0' : 1;
		if (mode != 1)
			xr_log("terrain: HALO3_XBOX_TERRAIN_LAYERS=%d (%s)", mode, mode ? "the layers' own maps and the one map in "
				"turn, every 48 frames" : "one map for the whole terrain, as before");
	}
	return mode;
}

static int terrain_layers_now(void)
{
	const int mode = terrain_mode();

	return mode == 1 || (mode == 2 && (xr_frame_count() / 48) % 2 == 1);
}

static void terrain_source_of(const struct xr_game_mesh *source, struct terrain_source *from)
{
	memset(from, 0, sizeof(*from));
	from->blend = source->blend_texture_header;
	from->grain = source->texture_header;
	from->tint = source->tint_texture_header;
	memcpy(from->blend_transform, source->blend_transform, sizeof(from->blend_transform));
	from->blend_address_mode = source->blend_address_mode;
	from->mask = source->terrain_layer_mask;
	from->grain_layer = source->terrain_grain_layer;
	memcpy(from->headers, source->layer_texture_header, sizeof(from->headers));
	memcpy(from->transforms, source->layer_transform, sizeof(from->transforms));
	memcpy(from->address_modes, source->layer_address_mode, sizeof(from->address_modes));
	memcpy(from->filter_modes, source->layer_filter_mode, sizeof(from->filter_modes));
	from->weights = source->terrain_weights_header;
	from->places = source->terrain_places;
}

/* (a number for the log: tenths) */
static long terrain_tenths(float value)
{
	return (long)(value * 10.0f + (value < 0.0f ? -0.5f : 0.5f));
}

/* (build 107, h3x_ground.py) A terrain whose weights the converter made: its places' maps as they are named, each with its
layers' relief lit in, every one of them stored with one half as its mean. */
static void terrain_work_out_places(struct terrain_setup *setup, const struct xr_game_mesh *source, const struct xr_texture *grain)
{
	unsigned long places = (unsigned long)source->terrain_places, outcome;
	int slot, channel;

	setup->split = 0;
	setup->count = 0;
	setup->complete = 1;
	setup->frame = xr_frame_count();
	if (!xr_texture_mean_color(grain, setup->grain_mean))
	{
		setup->complete = 0;
		return;
	}
	for (slot = 0; slot < 3 && (places & 15UL); slot++, places >>= 4)
	{
		const int layer = (int)((places & 15UL) - 1) >> 1 & 3, kind = (int)((places & 15UL) - 1) & 1;
		const void *header = source->layer_texture_header[layer][kind];
		struct xr_texture *texture = header && header != (const void *)-1 ? xr_bitmap_texture_capped(header, mesh_texture_side()) : NULL;
		float mean[3];

		if (!texture || !xr_texture_mean_color(texture, mean))
		{
			/* (its page is not in yet: the ground without its layers until then) */
			setup->complete = 0;
			setup->count = 0;
			return;
		}
		setup->layers[slot] = layer;
		setup->kinds[slot] = kind;
		setup->headers[slot] = header;
		setup->scales[slot][0] = source->layer_transform[layer][kind][0];
		setup->scales[slot][1] = source->layer_transform[layer][kind][1];
		setup->filters[slot] = XR_FILTER_TRILINEAR;
		setup->addresses[slot][0] = setup->addresses[slot][1] = XR_ADDRESS_WRAP;
		for (channel = 0; channel < 3; channel++)
		{
			const float factor = 0.125f / (mean[channel] > 0.004f ? mean[channel] : 0.004f);

			setup->factors[slot][channel] = factor > 1.0f ? 1.0f : factor;
		}
		setup->keeps[slot] = 0;
		setup->shares[slot] = 0.0f;
		setup->count = slot + 1;
	}
	setup->split = 1;
	outcome = 0x10000UL + (unsigned long)source->terrain_places;
	if (outcome == setup->reported)
		return;
	setup->reported = outcome;
	xr_log("terrain: material %08lx: the converter's weights, %d places (%03lx); the diffuse map's mean %ld of 255", (unsigned long)
		source->material, setup->count, (unsigned long)source->terrain_places, (long)(setup->grain_mean[1] * 255.0f + 0.5f));
}

/* (build 107) Which of a converted ground's places covers most of it, 0 to 2, or -1: its grain does (or the weights'
page is not in yet). For its parts without a lightmap (placed rocks), which get one layer. The weights are read at their
smallest level, once in a while. */
int xr_game_ground_main_place(const void *weights_header)
{
	static struct { const void *header; unsigned long frame; int place; } known[6];
	static unsigned long next;
	const unsigned long frame = xr_frame_count() + 1;
	struct xr_texture *texture;
	float mean[3], most;
	int index, place = -1;

	if (!weights_header || weights_header == (const void *)-1)
		return -1;
	for (index = 0; index < 6; index++)
		if (known[index].header == weights_header && frame - known[index].frame < 600)
			return known[index].place;
	texture = xr_bitmap_texture_capped(weights_header, mesh_texture_side());
	if (!texture || !xr_texture_mean_color(texture, mean))
		return -1;
	most = 1.0f - mean[0] - mean[1] - mean[2];
	for (index = 0; index < 3; index++)
		if (mean[index] > most)
		{
			most = mean[index];
			place = index;
		}
	for (index = 0; index < 6 && known[index].header != weights_header; index++)
		;
	if (index == 6)
		index = (int)(next++ % 6);
	known[index].header = weights_header;
	known[index].frame = frame;
	known[index].place = place;
	return place;
}

static void terrain_work_out(struct terrain_setup *setup, const struct xr_game_mesh *source,
	const struct xr_texture *grain)
{
	static const char *const kind_names[2] = { "base", "detail" };
	const long grain_layer = source->terrain_grain_layer;
	const float *blend = source->blend_transform;
	/* A's texels across the terrain (its texels along u times its repeats) */
	const float grain_density = (float)(grain ? grain->width : 0) * (source->texture_transform[0] < 0.0f ?
		-source->texture_transform[0] : source->texture_transform[0]);
	float total = 0.0f;
	unsigned long outcome;
	int layer, kind, index;

	if (source->terrain_weights_header)
	{
		terrain_work_out_places(setup, source, grain);
		return;
	}
	setup->split = 0;
	setup->count = 0;
	setup->complete = 1;
	setup->frame = xr_frame_count();
	/* (the first pass reads the weights at the vertex's own coordinate) */
	if (grain_layer < 0 || grain_layer > 3 || !(source->terrain_layer_mask & (1L << grain_layer)) ||
		!source->blend_texture_header || blend[0] != 1.0f || blend[1] != 1.0f || blend[2] != 0.0f || blend[3] != 0.0f ||
		!xr_texture_mean_color(grain, setup->grain_mean))
		return;
	for (layer = 0; layer < 4 && setup->count < 3; layer++)
	{
		if (layer == grain_layer || !(source->terrain_layer_mask & (1L << layer)))
			continue;
		for (kind = 0; kind < 2; kind++)
		{
			const void *header = source->layer_texture_header[layer][kind];
			const float *transform = source->layer_transform[layer][kind];
			const float across_u = transform[0] < 0.0f ? -transform[0] : transform[0];
			const float across_v = transform[1] < 0.0f ? -transform[1] : transform[1];
			const int slot = setup->count;
			struct xr_texture *texture;
			unsigned long format;
			float mean[3];
			int channel;

			/* a map laid once over the terrain is in the colour map already; the second pass's program has no
			offsets */
			if (!header || header == (const void *)-1 || (across_u > across_v ? across_u : across_v) <= 1.5f ||
				transform[2] != 0.0f || transform[3] != 0.0f)
				continue;
			texture = xr_bitmap_texture_capped(header, mesh_texture_side());
			if (!texture)
			{
				/* (a map without data now: the converter's empty ones stay so, a page may yet come) */
				if (xr_bitmap_texture_missing(header, &format) != 3)
					setup->complete = 0;
				continue;
			}
			if (texture->linear || (texture->width <= 4 && texture->height <= 4) || !xr_texture_mean_color(texture, mean))
				continue;
			setup->layers[slot] = layer;
			setup->kinds[slot] = kind;
			setup->headers[slot] = header;
			setup->scales[slot][0] = transform[0];
			setup->scales[slot][1] = transform[1];
			setup->filters[slot] = source->layer_filter_mode[layer][kind] == 1 ? XR_FILTER_POINT :
				source->layer_filter_mode[layer][kind] == 2 ? XR_FILTER_LINEAR : XR_FILTER_TRILINEAR;
			setup->addresses[slot][0] = address_of(source->layer_address_mode[layer][kind] & 15);
			setup->addresses[slot][1] = address_of((source->layer_address_mode[layer][kind] >> 4) & 15);
			for (channel = 0; channel < 3; channel++)
			{
				const float factor = 0.125f / (mean[channel] > 0.004f ? mean[channel] : 0.004f);

				setup->factors[slot][channel] = factor > 1.0f ? 1.0f : factor;
			}
			/* A layer whose only map is a small one (the converter keeps a terrain's detail maps at 32 texels) and
			more than twice as coarse as A keeps A's grain under it: alone it was a blur close up (Valhalla's grass
			layers: 32 texels 70 times across, against A's 256 40 times); with A it is A times its own map, as the
			Xbox 360's base map times detail map was */
			setup->keeps[slot] = texture->width <= 64 && texture->height <= 64 &&
				2.0f * (float)texture->width * across_u < grain_density;
			setup->count++;
			break;
		}
	}
	if (setup->count)
	{
		int slots[3] = { -1, -1, -1 }, pass, kept;
		unsigned long keep;

		/* the weights; a layer that is next to nowhere in the blend map (under half a percent) is left to the rest
		(A's grain, as before) and the weights made again without it */
		for (pass = 0; pass < 2 && setup->count; pass++)
		{
			for (index = 0, keep = 0; index < 3; index++)
			{
				slots[index] = index < setup->count ? setup->layers[index] : -1;
				if (index < setup->count && setup->keeps[index])
					keep |= 1UL << index;
			}
			if (!xr_bitmap_terrain_weights(source->blend_texture_header, (unsigned long)source->terrain_layer_mask, slots,
				keep, (source->blend_address_mode & 15) == 0, setup->shares))
			{
				/* (no room in the texture cache now, or the blend map's page not in) */
				setup->complete = 0;
				setup->count = 0;
				break;
			}
			for (index = kept = 0; index < setup->count; index++)
			{
				if (setup->shares[index] < 0.005f)
					continue;
				setup->layers[kept] = setup->layers[index];
				setup->kinds[kept] = setup->kinds[index];
				setup->headers[kept] = setup->headers[index];
				memcpy(setup->scales[kept], setup->scales[index], sizeof(setup->scales[kept]));
				setup->filters[kept] = setup->filters[index];
				memcpy(setup->addresses[kept], setup->addresses[index], sizeof(setup->addresses[kept]));
				memcpy(setup->factors[kept], setup->factors[index], sizeof(setup->factors[kept]));
				setup->shares[kept] = setup->shares[index];
				setup->keeps[kept] = setup->keeps[index];
				kept++;
			}
			if (kept == setup->count)
				break;
			setup->count = kept;
		}
		for (index = 0; index < setup->count; index++)
			total += setup->shares[index];
		setup->split = setup->count && total >= TERRAIN_SHARE_MINIMUM;
	}
	/* the outcome, once (a material's setup may be worked out again) */
	outcome = 1 + (unsigned long)setup->split + 2UL * (unsigned long)setup->count;
	for (index = 0; index < setup->count; index++)
		outcome = outcome * 16 + (unsigned long)(setup->layers[index] * 4 + setup->kinds[index] * 2 + setup->keeps[index]);
	if (outcome == setup->reported || (!setup->complete && !setup->count))
		return;
	setup->reported = outcome;
	xr_log("terrain: material %08lx: %s; the diffuse map is layer %ld's, mean %ld %ld %ld of 255", (unsigned long)
		source->material, setup->split ? "each layer its own map" : setup->count ? "one map (the others cover under 8%)" :
		"one map (no other layer has one to draw)", grain_layer, (long)(setup->grain_mean[0] * 255.0f + 0.5f),
		(long)(setup->grain_mean[1] * 255.0f + 0.5f), (long)(setup->grain_mean[2] * 255.0f + 0.5f));
	for (index = 0; index < setup->count; index++)
		xr_log("terrain:   layer %d: its %s map (%p%s), repeats %ld.%ld x %ld.%ld, factor %ld %ld %ld of 255; %ld.%ld%% of "
			"the blend map", setup->layers[index], kind_names[setup->kinds[index]], setup->headers[index],
			setup->keeps[index] ? ", over A's grain" : "",
			terrain_tenths(setup->scales[index][0]) / 10, terrain_tenths(setup->scales[index][0]) % 10,
			terrain_tenths(setup->scales[index][1]) / 10, terrain_tenths(setup->scales[index][1]) % 10,
			(long)(setup->factors[index][0] * 255.0f + 0.5f), (long)(setup->factors[index][1] * 255.0f + 0.5f),
			(long)(setup->factors[index][2] * 255.0f + 0.5f), terrain_tenths(setup->shares[index] * 100.0f) / 10,
			terrain_tenths(setup->shares[index] * 100.0f) % 10);
}

/* the layers onto a terrain part's mesh (its diffuse map and colour map are there already) */
static void terrain_layers(const struct xr_game_mesh *source, struct xr_mesh *mesh)
{
	struct terrain_source from;
	struct terrain_setup *setup = NULL;
	struct xr_texture *weights;
	float shares[3];
	int index, slots[3] = { -1, -1, -1 };
	unsigned long keep = 0;

	if (!terrain_layers_now() || !mesh->texture || !mesh->tint_texture || mesh->kind != XR_MESH_WORLD ||
		!source->blend_texture_header)
		return;
	terrain_source_of(source, &from);
	for (index = 0; index < TERRAIN_SETUPS; index++)
	{
		if (terrain_setups[index].material == source->material && !memcmp(&terrain_setups[index].from, &from, sizeof(from)))
		{
			setup = &terrain_setups[index];
			break;
		}
	}
	if (!setup)
	{
		setup = &terrain_setups[terrain_next++ % TERRAIN_SETUPS];
		memset(setup, 0, sizeof(*setup));
		setup->material = source->material;
		setup->from = from;
		terrain_work_out(setup, source, mesh->texture);
	}
	else if (!setup->complete && xr_frame_count() - setup->frame >= TERRAIN_RECHECK_FRAMES)
		terrain_work_out(setup, source, mesh->texture);
	if (!setup->split)
		return;
	for (index = 0; index < setup->count; index++)
	{
		slots[index] = setup->layers[index];
		if (setup->keeps[index])
			keep |= 1UL << index;
	}
	weights = source->terrain_weights_header ? xr_bitmap_texture_capped(source->terrain_weights_header, mesh_texture_side()) :
		xr_bitmap_terrain_weights(source->blend_texture_header, (unsigned long)source->terrain_layer_mask, slots,
		keep, (source->blend_address_mode & 15) == 0, shares);
	if (!weights)
		return;
	mesh->terrain_weights = weights;
	mesh->terrain_weights_address[0] = address_of(source->blend_address_mode & 15);
	mesh->terrain_weights_address[1] = address_of((source->blend_address_mode >> 4) & 15);
	mesh->terrain_weights_scale[0] = mesh->terrain_weights_scale[1] = 1.0f;
	memcpy(mesh->terrain_grain_mean, setup->grain_mean, sizeof(mesh->terrain_grain_mean));
	for (index = 0; index < setup->count; index++)
	{
		struct xr_texture *texture = xr_bitmap_texture_capped(setup->headers[index], mesh_texture_side());

		if (!texture)
		{
			/* (a map gone from the cache for now: this part's first pass only, A where the rest is) */
			mesh->terrain_layer_count = 0;
			return;
		}
		mesh->terrain_layer_texture[index] = texture;
		mesh->terrain_layer_scale[index][0] = setup->scales[index][0];
		mesh->terrain_layer_scale[index][1] = setup->scales[index][1];
		mesh->terrain_layer_filter[index] = setup->filters[index];
		mesh->terrain_layer_address[index][0] = setup->addresses[index][0];
		mesh->terrain_layer_address[index][1] = setup->addresses[index][1];
		memcpy(mesh->terrain_layer_factor[index], setup->factors[index], sizeof(mesh->terrain_layer_factor[index]));
	}
	mesh->terrain_layer_count = setup->count;
}

/* (build 98) the player's own body in first person: not drawn, but it casts its shadow (xr_game_shadow_only) */
static int shadow_only;
static unsigned long body_parts, body_unlit, body_cut, body_blended, body_all_around, body_cast;
static int body_light;

int xr_game_shadow_only(int on)
{
	static unsigned long times;

	/* (what became of it, for the log: at the first of them, and again when the level is settled) */
	if (shadow_only && !on && (++times == 1 || times == 40))
		xr_log("shadows: the player's own body: %lu parts so far, %lu of them cast a shadow (not: %lu without light of their own, "
			"%lu cut out, %lu see-through, %lu in light from all around); the light on it %d thousandths, the lightmap's level "
			"%d hundredths", body_parts, body_cast, body_unlit, body_cut, body_blended, body_all_around, body_light,
			(int)(lightmap_level_now * 100.0f + 0.5f));
	shadow_only = on && xr_shadow_marking;
	return shadow_only;
}

/* (build 110; a test's picture: HALO3_PROBE_PHASES m) those a cutscene lights itself in plain green, for measuring them alone */
static void people_marked(const struct xr_game_mesh *source, struct xr_mesh *mesh)
{
	int channel;

	if (!xbox_probe('m') || !(source->cut_lit || xr_game_sky_layer_now() >= 0.0f))
		return;
	/* (and the sky's own models in blue, as the sky: xr_game_sky_share) */
	mesh->color[0] = 0.0f;
	mesh->color[1] = source->cut_lit ? 1.0f : 0.0f;
	mesh->color[2] = 1.0f - mesh->color[1];
	mesh->shade = 0;
	for (channel = 0; channel < 3; channel++)
		mesh->sheen[channel] = 0.0f;
	mesh->fog = 0;
	mesh->lamps = 0;
	mesh->lamp_close = 0.0f;
}

static int mesh_far;     /* (build 110: below) */
#include "xr_camo.h"

void xr_game_draw_mesh(const struct xr_game_mesh *source)
{
	float scenery_share[3];             /* (xr_moods.h: a building the cutscene sets up) */
	int scenery;
	/* (fast78) not zeroed here: memset to zero below, before its first use */
	struct xr_mesh mesh __attribute__((uninitialized));
	int family;
	float scale, tint[3];
	/* (the lightmap's second scale: the realtime light has none) */
	const float light_scale = !xr_sun.on && source && source->light_scale > 0.0f ? source->light_scale : 1.0f;
	unsigned long missing_format;
	/* (h3_fx: a layer of the sky takes none of the level's light) */
	/* (fast78) not zeroed: used only after the whole struct copy sky_source = *source */
	struct xr_game_mesh sky_source __attribute__((uninitialized));

	if (source && xr_game_sky_layer_now() >= 0.0f)
	{
		sky_source = *source;
		sky_source.light_kind = 0;
		sky_source.tint_texture_header = NULL;
		sky_source.blend_texture_header = NULL;
		source = &sky_source;
	}

	if (!xr_in_frame() || !source || !source->vertices || !source->indices || source->vertex_count <= 0 ||
		source->index_count <= 0 || source->vertex_stride <= 0)
		return;
	/* (build 110) xr_moods.h draws this sky whole: its models' black sea and white clouds stood before it */
	if (xr_game_sky_drawn_whole() && (xr_game_sky_layer_now() >= 0.0f || (source->material & 0xFFFF) < 0x100 || (source->material & 0xFFFF) == 0xA9D))
		/* (the painted cards of the level's sky, and the sheet of its falls: black under this scene's light) */
		return;
	/* (build 110) the laptop in Halo's cutscenes shows who sits before it, on black: no sky and none of the level */
	/* (Truth's broadcast: the set stands somewhere in the level, whose beams, and a marker of three vertices, stood before him) */
	if (screen_camera.drawing && !screen_dark && (source->vertex_type == 0 || source->vertex_count <= 3))
		return;
	if (screen_camera.drawing && screen_dark && (source->vertex_type == 0 || source->light_kind || xr_game_sky_layer_now() >= 0.0f))
		return;
	/* (and the frigate's bridge behind him is dark but for its edges) */
	if (screen_camera.drawing && screen_dark && source->vertex_type == 1 && source->vertex_count > 5000)
	{
		static struct xr_game_mesh dim;
		int channel, place;

		dim = *source;
		for (channel = 0; channel < 3; channel++)
		{
			dim.object_light[channel] *= 0.08f;
			for (place = 0; place < 9; place++)
				dim.object_sh[channel][place] *= 0.08f;
			dim.color[channel] = (source->color_set ? source->color[channel] : 1.0f) * 0.12f;
		}
		dim.color_set = 1;
		source = &dim;
	}
	{
		static long skip = -2;

		if (skip == -2)
		{
			const char *text = port_xbox_getenv("HALO3_XBOX_SKIP_MATERIAL");

			skip = text && *text ? (long)strtoul(text, NULL, 16) : -1;
		}
		if (skip != -1 && source->material == skip)
			return;
	}
	memset(&mesh, 0, sizeof(mesh));
	/* (the picture of a screen in the scene has the light of where it is, not the shot's) */
	scenery = !screen_camera.drawing && source->cut_lit && xr_game_scenery(source->material, scenery_share);
	shot_now = screen_camera.drawing || scenery ? 1.0f : source->cut_lit && !source->first_person ? shot_people : shot_light;
	{
		int axis;

		for (axis = 0; axis < 3; axis++)
			mesh.share[axis] = shot_now * (scenery ? scenery_share[axis] : source->cut_lit && !screen_camera.drawing ? shot_hue[axis] : 1.0f);
	}
	/* (build 84) the atmosphere's fog over all but the first-person meshes */
	mesh.fog = !source->first_person;
	/* (build 98: the optional shadows) and those have shadows of their own */
	mesh.own = source->first_person != 0;
	mesh.farthest = mesh_far;
	if (mesh_far)
		mesh.fog = 0;

	/* ---------- the vertices: the game's three mesh layouts
	(g_rasterizer_vertex_buffer_declarations 1 to 3). A world vertex is a
	position of three floats, texture coordinates of two, then the normal,
	tangent and binormal packed in a word each (32 bytes); a rigid one has
	the position as four 16-bit numbers and the coordinates as two (24
	bytes); a skinned one adds four node numbers and four weights, a byte
	each (32). */
	switch (source->vertex_type)
	{
	case 0:
		mesh.kind = XR_MESH_WORLD;
		mesh.position_offset = 0;
		mesh.texcoord_offset = 12;
		if (source->vertex_stride < 20)
			mesh.kind = -1;
		break;
	case 1:
		mesh.kind = XR_MESH_RIGID;
		mesh.position_offset = 0;
		mesh.texcoord_offset = 8;
		if (source->vertex_stride < 12)
			mesh.kind = -1;
		break;
	case 2:
		mesh.kind = XR_MESH_SKINNED;
		mesh.position_offset = 0;
		mesh.texcoord_offset = 8;
		mesh.node_offset = 24;
		mesh.weight_offset = 28;
		skinned_debug(source);
		/* a vertex the console's map converter stripped of its normal,
		tangent and binormal (20 bytes): the node numbers and weights follow
		the texture coordinates */
		if (source->vertex_stride == 20)
		{
			mesh.node_offset = 12;
			mesh.weight_offset = 16;
		}
		else if (source->vertex_stride < 32)
			mesh.kind = -1;
		break;
	default:
		mesh.kind = -1;
		break;
	}
	if (mesh.kind < 0)
	{
		mesh_skipped(MESH_SKIPPED_VERTEX_TYPE, "its vertex type has no program here", source->vertex_type);
		return;
	}
	mesh.vertices = source->vertices;
	mesh.vertex_stride = (unsigned long)source->vertex_stride;
	mesh.vertex_count = (unsigned long)source->vertex_count;
	mesh.indices = source->indices;
	mesh.index_count = (unsigned long)source->index_count;
	if (source->primitive_type == 3)
		mesh.primitive = XR_TRIANGLES;
	else if (source->primitive_type == 5)
		mesh.primitive = XR_TRIANGLE_STRIP;
	else
	{
		mesh_skipped(MESH_SKIPPED_PRIMITIVE, "its index buffer is not triangles", source->primitive_type);
		return;
	}

	/* ---------- the transforms */
	mesh.view_projection = source->view_projection ? source->view_projection : game.view_projection_set ?
		game.view_projection : NULL;
	if (!mesh.view_projection || (mesh.kind != XR_MESH_WORLD && (!source->compression || !source->nodes ||
		source->node_count <= 0)))
	{
		mesh_skipped(MESH_SKIPPED_CONSTANTS, "the game set no transform for it", source->vertex_type);
		return;
	}
	/* (the game's camera projection puts the near plane at depth 1 and the
	far one at 0, whatever its depth buffer: render_camera_build_projection) */
	mesh.reversed_depth = 1;
	mesh.texture_scale[0] = source->texture_transform[0];
	mesh.texture_scale[1] = source->texture_transform[1];
	mesh.texture_shift[0] = source->texture_transform[2];
	mesh.texture_shift[1] = source->texture_transform[3];
	if (mesh.kind != XR_MESH_WORLD)
	{
		/* render_mesh_submit_compression's three constants: the bounding
		box's size, its low corner, and the texture rectangle's size (x, y)
		and low corner (z, w) */
		const float *compression = source->compression;

		mesh.position_scale[0] = compression[0];
		mesh.position_scale[1] = compression[1];
		mesh.position_scale[2] = compression[2];
		mesh.position_shift[0] = compression[4];
		mesh.position_shift[1] = compression[5];
		mesh.position_shift[2] = compression[6];
		mesh.texcoord_scale[0] = compression[8];
		mesh.texcoord_scale[1] = compression[9];
		mesh.texcoord_shift[0] = compression[10];
		mesh.texcoord_shift[1] = compression[11];
		mesh.nodes = source->nodes;
		mesh.node_count = mesh.kind == XR_MESH_RIGID ? 1 : (unsigned long)source->node_count;
		mesh.nodes_serial = source->nodes_serial;
	}
	if (shadow_only)
	{
		body_parts++;
		/* (its depth writes are off here whatever its material: the pass before it left them so) */
		if (mesh.kind == XR_MESH_WORLD || !source->object_light_set)
			body_unlit++;
		else if (source->alpha_test)
			body_cut++;
		else if (source->blend_mode > 0 && source->blend_mode < XR_BLEND_COUNT && source->blend_mode != XR_BLEND_OPAQUE)
			body_blended++;
		else if (body_light = (int)(source->object_light[1] * 1000.0f),
			!((mesh.caster_strength = caster_light_of(source->object_sh, mesh.caster_light)) > 0.0f))
		{
			body_all_around++;
			/* (for the dynamic lights alone) */
			mesh.caster_strength = 0.0f;
			if (xr_lamp_shadows)
				xr_shadows_note(&mesh);
		}
		else
		{
			memcpy(own_light->wanted, mesh.caster_light, sizeof(own_light->wanted));
			own_light->wanted_strength = mesh.caster_strength;
			body_cast++;
			xr_shadows_note(&mesh);
		}
		return;
	}

	/* (build 111) a cloaked thing: the picture behind it, and nothing of its material (xr_camo.h) */
	if (source->camo > 0.0f)
	{
		draw_camo(source, &mesh);
		return;
	}

	/* ---------- the material: its diffuse map, how it blends, whether its
	alpha cuts it out. The Xbox 360's shader for it did far more (several
	maps, lighting from the lightmap or from spherical harmonics, specular,
	environment maps, self-illumination); this is the first of those, alone. */
	mesh.blend = source->blend_mode >= 0 && source->blend_mode < XR_BLEND_COUNT ? (int)source->blend_mode :
		XR_BLEND_OPAQUE;
	if (mesh.blend == XR_BLEND_MOTION_BLUR_STATIC || mesh.blend == XR_BLEND_MOTION_BLUR_INHIBIT)
		mesh.blend = XR_BLEND_OPAQUE;
	if (source->texture_header && source->texture_header != (const void *)-1)
		mesh.texture = xr_bitmap_texture_capped(source->texture_header, xr_game_sky_layer_now() >= 0.0f ? 512 : mesh_texture_side());
	/* (build 110) a screen in the scene with the second camera's picture */
	if (source->screen && xr_game_screen_ready() && !screen_camera.drawing)
		mesh.texture = screen_camera.picture;
	/* (build 102) an object's glow from a map too small to draw it with */
	if (source->illum_kind == 4 && (!mesh.texture || (mesh.texture->width < 64 && mesh.texture->height < 64)))
		return;
	/* a glow's own map times its alpha (a screen's "simple with alpha mask" self-illumination): its alpha weighs
	what is added */
	if (source->illum_kind == 2 && mesh.blend == XR_BLEND_ADDITIVE)
		mesh.blend = XR_BLEND_ADD_SOURCE_TIMES_SOURCE_ALPHA;
	/* the armour's change colours: their map at the base map's coordinates (xr_mesh.c) */
	if (source->change_texture_header && source->change_texture_header != (const void *)-1 && mesh.texture &&
		(source->change_count == 2 || source->change_count == 4) && mesh.kind != XR_MESH_WORLD)
	{
		mesh.change_texture = xr_bitmap_texture_capped(source->change_texture_header, mesh_texture_side());
		mesh.change_count = (int)source->change_count;
		memcpy(mesh.change_colors, source->change_colors, sizeof(mesh.change_colors));
		mesh.change_scale[0] = source->change_transform[0];
		mesh.change_scale[1] = source->change_transform[1];
		mesh.change_shift[0] = source->change_transform[2];
		mesh.change_shift[1] = source->change_transform[3];
	}
	switch (mesh.blend)
	{
	case XR_BLEND_OPAQUE:
		family = XR_GAME_MATERIALS_OPAQUE;
		break;
	case XR_BLEND_ALPHA:
	case XR_BLEND_PREMULTIPLIED_ALPHA:
	case XR_BLEND_INVERSE_ALPHA:
		family = XR_GAME_MATERIALS_BLENDED;
		break;
	case XR_BLEND_ADDITIVE:
	case XR_BLEND_MAXIMUM:
	case XR_BLEND_MULTIPLY_ADD:
	case XR_BLEND_ADD_SOURCE_TIMES_DESTINATION_ALPHA:
	case XR_BLEND_ADD_SOURCE_TIMES_SOURCE_ALPHA:
		family = XR_GAME_MATERIALS_ADDED;
		break;
	default:
		/* the multiplying blends darken the frame by the texture as it is */
		family = -1;
		break;
	}
	if (!game.material_scale_set)
		xr_game_set_material_scale(-1, 1.0f);
	scale = family < 0 ? 1.0f : game.material_scale[family];
	/* (the multiplying blends darken what is behind them and are not exposed; the others take the view's exposure) */
	if (family >= 0 && game.exposure_applied > 0.0f)
		scale *= game.exposure_applied;
	if (sky_is_night() && (family == XR_GAME_MATERIALS_ADDED || (family == XR_GAME_MATERIALS_BLENDED && !source->light_kind)))
		scale *= 3.0f;
	/* the material's own colour: what the game's reading of a surface multiplies the map by */
	tint[0] = tint[1] = tint[2] = 1.0f;
	if (source->color_set)
	{
		int channel;

		for (channel = 0; channel < 3; channel++)
			tint[channel] = source->color[channel] < 0.0f ? 0.0f : source->color[channel] > 2.0f ? 2.0f : source->color[channel];
	}
	if (mesh.texture)
	{
		/* twice the texture times the colour, so that a scale above one can
		brighten: the colour carries half the scale */
		int channel;

		mesh.combine = XR_COMBINE_MODULATE_2X;
		for (channel = 0; channel < 3; channel++)
		{
			const float value = scale * 0.5f * tint[channel];

			mesh.color[channel] = value > 1.0f ? 1.0f : value;
		}
		mesh.color[3] = 1.0f;
	}
	else if (mesh.blend == XR_BLEND_OPAQUE && source->color_set && (source->texture_state == 1 ||
		(source->illum_kind == 1 && xr_bitmap_texture_missing(source->texture_header, &missing_format) == 2)))
	{
		/* a material of one plain colour (its template names no diffuse
		map): the colour. (build 105) And a screen the game would fill itself, whose stand-in picture has no pixels in
		the map (Crow's Nest's big screen, a flat grey wall before): its own dim glow, set by the game's side. */
		int channel;

		mesh.combine = XR_COMBINE_MODULATE;
		for (channel = 0; channel < 3; channel++)
		{
			const float value = scale * tint[channel];

			mesh.color[channel] = value > 1.0f ? 1.0f : value;
		}
		mesh.color[3] = 1.0f;
	}
	else if (mesh.blend == XR_BLEND_OPAQUE)
	{
		/* No texture to show yet (not paged in, of a kind not drawn, the
		cache full, or the material has no diffuse map): the surface in a
		middle grey, so the scene's shape is there while its textures arrive.
		A blended surface without its texture would be a block of colour over
		what is behind it, and is left out. */
		mesh.combine = XR_COMBINE_MODULATE;
		mesh.color[0] = mesh.color[1] = mesh.color[2] = 0.5f * (scale > 1.0f ? 1.0f : scale);
		mesh.color[3] = 1.0f;
		game.mesh_untextured++;
		note_untextured(source);
	}
	else
	{
		game.mesh_skipped[MESH_SKIPPED_TEXTURE]++;
		note_untextured(source);
		return;
	}
	/* ---------- the baked light (HALO3_XBOX_LIGHTMAP=0: none): the lightmap as a second texture. The colour
	already carries half the scale, the combiner doubles the product. */
	/* (mpvis: h3_selfillum.py) a self-illuminated surface (illum_kind) takes no light */
	if (source->light_kind == 1 && !source->illum_kind && mesh.texture && mesh.kind != XR_MESH_SKINNED &&
		source->light_texture_header && source->light_vertices && lightmaps_enabled())
	{
		struct xr_texture *light = xr_sun.on ? xr_sun.white : xr_bitmap_texture(source->light_texture_header);

		if (light)
		{
			int channel;

			mesh.light_texture = light;
			mesh.sunlit = xr_sun.on;
			mesh.sun_share = 1.0f;
			mesh.light_coordinates = source->light_vertices;
			mesh.light_coordinate_stride = (unsigned long)source->light_stride;
			mesh.combine = XR_COMBINE_LIGHTMAP;
			if (source->tint_texture_header && mesh.kind == XR_MESH_WORLD)
				mesh.tint_texture = xr_bitmap_texture(source->tint_texture_header);
			/* (mpvis: h3_tintgain.py) the colour map's stored gain */
			mesh.tint_gain = source->tint_gain >= 3.0f ? 4 : source->tint_gain >= 1.5f ? 2 : 1;
			/* (h3_terrain.py) and the terrain's layers under it */
			if (mesh.tint_texture)
				terrain_layers(source, &mesh);
			for (channel = 0; channel < 3; channel++)
			{
				const float value = mesh.color[channel] * light_scale * light_gain() * world_light * light_tint(channel);

				const float tinted = source->gloss_set ? value * polished_tint[channel] : value;

				mesh.color[channel] = light_stop(tinted, 1.0f);
			}
			game.mesh_lit++;
			game.lit_frame++;
		}
	}
	else if ((source->light_kind == 2 || source->light_kind == 3) && !source->illum_kind && mesh.texture &&
		mesh.kind != XR_MESH_SKINNED && mesh.combine == XR_COMBINE_MODULATE_2X && lightmaps_enabled())
	{
		/* an instance's own light: a colour a vertex (from the converter: the lightmap's colour in the light
		buffer's second word), or one colour for all of it */
		const float light_cap = instance_light_cap();
		int channel;

		for (channel = 0; channel < 3; channel++)
		{
			const float value = mesh.color[channel] * light_scale *
				light_gain() * world_light * light_tint(channel) * (source->light_kind != 3 || xr_sun.on ? 1.0f : source->light_color[channel] > light_cap ? light_cap :
				source->light_color[channel]);

			mesh.color[channel] = light_stop(value, 1.0f) * (source->gloss_set ? polished_tint[channel] : 1.0f);
		}
		mesh.sunlit = xr_sun.on;
		mesh.sun_share = 1.0f;
		if (source->light_kind == 2 && source->light_vertices && source->light_stride >= 4 && !xr_sun.on)
		{
			/* (the colour is the second word, or the only one: h3x_geometry.py, --geometry-light-words) */
			mesh.vertex_colors = (const unsigned char *)source->light_vertices + (source->light_stride >= 8 ? 4 : 0);
			mesh.vertex_color_stride = (unsigned long)source->light_stride;
		}
		game.mesh_lit++;
		game.lit_frame++;
	}
	/* (build 110: and in a cutscene, whatever is in sight: in space nothing of the level is, and the ships and people there
	were drawn without any light, in the full brightness of their pictures) */
	else if ((game.lit_last || sky_scene_now != -1) && !source->illum_kind && mesh.texture && mesh.combine == XR_COMBINE_MODULATE_2X &&
		mesh.blend == XR_BLEND_OPAQUE)
	{
		/* (mpvis: h3_objlight.py) an object's own light: the level's light where it stands (source->object_light, as
		the lightmap there would light a surface), at least OBJECT_LIGHT_FLOOR. Without one (an instance without
		light of its own, or HALO3_XBOX_OBJECT_LIGHT=0): the gain and a light of 0.8, a sunlit surface's, so that
		it does not stand out dark against the level. */
		const int own = source->object_light_set && object_light_enabled();
		/* (build 98) and the dynamic lights near it: at its first node, or for the player's own weapon and arms the eye */
		float lamp_light[3] = { 0.0f, 0.0f, 0.0f };
		/* (after build 108) a cutscene's, each from its own side */
		int lamps_shaded = 0, large = 0;
		float lit_by[3] = { 0.0f, 0.0f, 0.0f };
		int channel;

		if (xr_lamp_count && mesh.kind != XR_MESH_WORLD && mesh.nodes)
		{
			float at[3], ball = 0.0f;

			thing_place(&mesh, source->first_person != 0, at);

			/* (build 110) in a cutscene a thing where it is, not where its node is: a Pelican's cabin was lit all over by a lamp
			beside its middle. A large one pixel by pixel (lamp_passes), its own light alone in its first pass */
			if (lamps_cutscene && !source->first_person && cutscene_lamps() && mesh.kind != XR_MESH_SKINNED)
				xr_mesh_part_ball(&mesh, at, &ball);
			large = ball > 1.2f;
			lamps_close = 0.0f;
			if (lamps_cutscene && !source->first_person && cutscene_lamps() && !large && mesh.blend == XR_BLEND_OPAQUE)
			{
				unsigned long node;
				float spread = 0.0f;

				for (node = 1; node < mesh.node_count; node++)
				{
					const float *const row = mesh.nodes + 12 * node;
					const float x = row[3] - mesh.nodes[3], y = row[7] - mesh.nodes[7], z = row[11] - mesh.nodes[11], square = x * x + y * y + z * z;

					spread = square > spread ? square : spread;
				}
				lamps_close = spread > 5.0f ? 1.5f * spread : 6.5f;
				mesh.lamp_close = lamps_close;
				if (port_xbox_getenv("HALO3_XBOX_LAMP_DEBUG"))
				{
					static int told;

					if (told++ < 300)
						xr_log("lamp: thing kind %d of %lu nodes at %ld %ld %ld/100: spread %ld/100, lamps %d", mesh.kind, mesh.node_count,
							(long)(at[0] * 100.0f), (long)(at[1] * 100.0f), (long)(at[2] * 100.0f), (long)(spread * 100.0f), xr_lamp_count);
				}
			}
			/* (with the shadows on, they are added after, with theirs: xr_lamps.h) */
			if (large)
				mesh.lamps = 3;
			else if (xr_lamp_takes(&mesh))
				mesh.lamps = 2;
			else
				lamps_at(source->first_person ? xr_view_eye() : at, lamp_light);
			if (lamps_cutscene && (lamp_light[0] > 0.0f || lamp_light[1] > 0.0f || lamp_light[2] > 0.0f))
			{
				float own_light_now[3];

				for (channel = 0; channel < 3; channel++)
					own_light_now[channel] = light_gain() * (!own ? 0.8f * world_light : source->object_light[channel] < object_light_floor() ?
						object_light_floor() : source->object_light[channel]);
				lamps_on_person(lamp_light, own_light_now);
				memcpy(lit_by, own_light_now, sizeof(lit_by));
				lamps_shaded = !source->first_person;
			}
		}

		/* (build 98) the optional shadows: a solid part of an object casts one */
		if (xr_shadow_marking && own && mesh.kind != XR_MESH_WORLD)
		{
			mesh.caster_strength = mesh.own ? own_light->strength : caster_light_of(source->object_sh, mesh.caster_light);
			mesh.caster = !source->alpha_test && source->depth_test && source->depth_write && (mesh.caster_strength > 0.0f || xr_lamp_shadows);
			if (mesh.own)
				memcpy(mesh.caster_light, own_light->direction, sizeof(mesh.caster_light));
		}

		/* (h3_fpshade) and shaded by the way its surfaces face (above, "shading"): the colour may then go past one,
		the program's product with the shading is what the display gets (and stops at one) */
		if (xr_sun.on)
		{
			mesh.sunlit = mesh.kind == XR_MESH_WORLD ? 1 : 2;
			/* (the player's gun and arms take the light as everything does: the shadows say where the sun is) */
			mesh.sun_share = source->first_person && !xr_shadow_marking ? own_light->strength : 1.0f;
		}
		else if (own && !large && source->object_shade && mesh.kind != XR_MESH_WORLD &&
			(object_shading() == 2 || (object_shading() == 1 && source->first_person) ||
			(xr_shadow_marking && mesh.caster_strength > 0.0f)) &&
			shade_constants(source->object_sh, mesh.shade_constants))
		{
			/* (night render) 2: a first-person part, which the normals' pool serves first (xr_mesh.c) */
			mesh.shade = source->first_person ? 2 : 1;
			mesh.skin = source->skin != 0;
			if (xr_shadow_marking && mesh.caster_strength > 0.0f)
			{
				const float least = source->first_person ? OWN_LIGHT_LEAST : OBJECT_LIGHT_LEAST;
				const float gain = source->first_person ? OWN_LIGHT_GAIN : OBJECT_LIGHT_GAIN;

				/* (after build 108) what of it the shadow takes away: xr_shadows.h, shadow_receive */
				mesh.caster_ratio = mesh.caster_strength * gain / (1.0f - mesh.caster_strength + mesh.caster_strength * least);
				if (!lamps_shaded)
					shadow_light_shading(mesh.shade_constants, mesh.caster_light, mesh.caster_strength, least, gain);
			}
			if (lamps_shaded || source->shine_set)
				object_light_way(source, &mesh, lit_by, lamps_shaded);
			game.object_shaded++;
			if (source->first_person)
			{
				game.object_shaded_fp++;
				if (!game.fp_seen)
				{
					static const float axes[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
					int axis;

					game.fp_seen = 1;
					for (channel = 0; channel < 3; channel++)
						game.fp_light[channel] = (unsigned long)(source->object_light[channel] * 1000.0f);
					game.fp_boost = (unsigned long)(source->object_light_boost * 1000.0f);
					game.fp_low = 1000000;
					game.fp_high = 0;
					for (axis = 0; axis < 6; axis++)
					{
						/* (green: the brightest part of the light, as the luminance weighs it) */
						const unsigned long f = (unsigned long)(shade_ratio((const float (*)[4])mesh.shade_constants, 1,
							axes[axis][0], axes[axis][1], axes[axis][2]) * 1000.0f);

						if (f < game.fp_low)
							game.fp_low = f;
						if (f > game.fp_high)
							game.fp_high = f;
					}
				}
			}
		}
		for (channel = 0; channel < 3; channel++)
		{
			float light = xr_sun.on ? world_light : 0.8f * world_light, value;

			if (own && !xr_sun.on)
			{
				const unsigned long thousandths = (unsigned long)(source->object_light[channel] * 1000.0f);

				light = source->object_light[channel] < object_light_floor() ? object_light_floor() : source->object_light[channel];
				game.object_light_sum[channel] += thousandths;
				if (!game.object_light_low || thousandths + 1 < game.object_light_low)
					game.object_light_low = thousandths + 1;
				if (thousandths > game.object_light_high)
					game.object_light_high = thousandths;
			}
			value = mesh.color[channel] * (light_gain() * light + shot_now * lamp_light[channel]) * person_tint[channel] *
				(scenery ? scenery_share[channel] : source->cut_lit && !screen_camera.drawing ? shot_hue[channel] : 1.0f);
			mesh.color[channel] = light_stop(value, mesh.shade ? 2.0f : 1.0f);
		}
		if (own)
			game.object_lit++;
		else if (source->object_light_set || mesh.kind != XR_MESH_WORLD)
			game.object_unlit++;
	}
	/* (build 105) what takes no light of the level or of its own (screens and glows, glass, the sky's models) goes dark with
	the level in a cutscene's darkened shot; a screen the game would fill itself has its picture's light, not the level's */
	else if ((world_glow != 1.0f || shot_light < 1.0f || shot_sky != 1.0f || sky_scene_now != -1) && family >= 0 && !source->first_person && !(source->illum_kind && !mesh.texture))
	{
		/* (build 110) and with the shot's own share: a sky's model with the sky's, a glow by its root, as an eye sees it */
		/* (the layers of the hologram in Halo's control room: their details are not multiplied here, so all of them together were white) */
		const float holo = mesh.blend == XR_BLEND_ADDITIVE && sky_scene_now != -1 && sky_dome_now && !strcmp(sky_dome_now->map, "120_halo") ? 0.5f : 1.0f;
		const float own = holo * world_glow * (xr_game_sky_layer_now() >= 0.0f ? shot_sky : glow_share(source->cut_lit));
		int channel;

		for (channel = 0; channel < 3; channel++)
		{
			/* (Cortana's own light is past one already: render_mesh.cpp) */
			const float value = mesh.color[channel] * own, most = mesh.color[channel] > 1.0f ? mesh.color[channel] : 1.0f;

			mesh.color[channel] = value > most ? most : value;
		}
	}
	/* ---------- (build 85) the material's detail map and sheen (xr_game.h; render_mesh.cpp, port_xbox_material_look):
	for the mesh program's draws that the light above left as twice the texture times the colour (with the lightmap
	or without), not a terrain's colour map or the change colours. The sheen is the level's alone (a lightmap, a
	colour a vertex, one colour for an instance): it is the stage's constant C0 = sheen / (2 * the material's colour),
	which the combiners add to the texture (times the detail map, or a half) before the colour and the light
	(xr_mesh.c, sheen_combine); a colour too dark to carry it is raised to sheen / 1.8, the constant then 0.9. */
	/* (build 110: or a glow's detail map) */
	if (mesh.texture && mesh.kind != XR_MESH_SKINNED && !mesh.tint_texture &&
		(!source->illum_kind || (source->illum_kind == 1 && source->detail_texture_header && mesh.blend == XR_BLEND_ADDITIVE)) &&
		!source->change_texture_header && (mesh.combine == XR_COMBINE_LIGHTMAP || mesh.combine == XR_COMBINE_MODULATE_2X) &&
		xr_game_sky_layer_now() < 0.0f)
	{
		const int level = !source->illum_kind && (mesh.combine == XR_COMBINE_LIGHTMAP || source->light_kind == 2 || source->light_kind == 3);
		int channel;

		if (source->detail_texture_header)
		{
			mesh.detail_texture = xr_bitmap_texture(source->detail_texture_header);
			if (mesh.detail_texture && mesh.detail_texture->linear)
				mesh.detail_texture = NULL;
			mesh.detail_scale[0] = source->detail_transform[0];
			mesh.detail_scale[1] = source->detail_transform[1];
			mesh.detail_shift[0] = source->detail_transform[2];
			mesh.detail_shift[1] = source->detail_transform[3];
			mesh.detail_address[0] = address_of(source->detail_address_mode & 15);
			mesh.detail_address[1] = address_of((source->detail_address_mode >> 4) & 15);
			if (mesh.detail_texture)
				game.detail_draws++;
			/* (build 87) two_detail's second detail map: with the first only (else neither) */
			if (mesh.detail_texture && source->detail2_texture_header)
			{
				mesh.detail2_texture = xr_bitmap_texture(source->detail2_texture_header);
				if (mesh.detail2_texture && mesh.detail2_texture->linear)
					mesh.detail2_texture = NULL;
				if (!mesh.detail2_texture)
					mesh.detail_texture = NULL;
				mesh.detail2_scale[0] = source->detail2_transform[0];
				mesh.detail2_scale[1] = source->detail2_transform[1];
				mesh.detail2_shift[0] = source->detail2_transform[2];
				mesh.detail2_shift[1] = source->detail2_transform[3];
				mesh.detail2_address[0] = address_of(source->detail2_address_mode & 15);
				mesh.detail2_address[1] = address_of((source->detail2_address_mode >> 4) & 15);
				if (mesh.detail2_texture)
					game.detail2_draws++;
			}
		}
		for (channel = 0; level && channel < 3; channel++)
		{
			const float sheen = source->sheen[channel] > 1.0f ? 1.0f : source->sheen[channel];
			float own = tint[channel];

			if (sheen <= 0.0f)
				continue;
			if (own < sheen / 1.8f)
			{
				/* the colour the light multiplies (as above: the scale's half, the light's scale and gain, an
				instance's one colour) for the raised colour */
				const float light = light_scale * light_gain() * world_light *
					(source->light_kind == 3 && !xr_sun.on && mesh.combine != XR_COMBINE_LIGHTMAP ? source->light_color[channel] : 1.0f);
				const float value = scale * 0.5f * (sheen / 1.8f) * light;

				own = sheen / 1.8f;
				mesh.color[channel] = light_stop(value, 1.0f);
			}
			mesh.sheen[channel] = sheen / (2.0f * own);
			if (mesh.sheen[channel] > 1.0f)
				mesh.sheen[channel] = 1.0f;
		}
		mesh.sheen_mask = source->sheen_mask ? 1 : 0;
		if (mesh.sheen[0] > 0.0f || mesh.sheen[1] > 0.0f || mesh.sheen[2] > 0.0f)
			game.sheen_draws++;
	}
	/* (build 98) the level's own opaque parts: their metal's polish, and the dynamic lights (xr_mesh_passes.h) */
	if (mesh.texture && mesh.blend == XR_BLEND_OPAQUE && !source->illum_kind && mesh.kind != XR_MESH_SKINNED &&
		(mesh.combine == XR_COMBINE_LIGHTMAP || mesh.combine == XR_COMBINE_MODULATE_2X) &&
		(source->light_kind == 1 || source->light_kind == 2 || source->light_kind == 3) && xr_game_sky_layer_now() < 0.0f)
	{
		mesh.lamps = 1;
		if (source->gloss_set)
		{
			const float light = 0.5f * light_scale * light_gain() * world_light;
			int channel, side;

			mesh.gloss_set = 1;
			mesh.gloss_mask = source->gloss_mask != 0 && !mesh.tint_texture;
			for (side = 0; side < 2; side++)
			{
				for (channel = 0; channel < 3; channel++)
				{
					const float value = source->gloss[side][channel] * polished_mirror[channel] * light * (source->light_kind == 3 && !xr_sun.on &&
						mesh.combine != XR_COMBINE_LIGHTMAP ? source->light_color[channel] : 1.0f);

					mesh.gloss[side][channel] = light_stop(value, 1.0f);
				}
			}
		}
	}
	/* the game's e_sampler_filter_mode: 0 trilinear, 1 point, 2 bilinear, 3
	to 6 anisotropic (drawn trilinear) */
	mesh.filter = source->filter_mode == 1 ? XR_FILTER_POINT : source->filter_mode == 2 ? XR_FILTER_LINEAR :
		XR_FILTER_TRILINEAR;
	mesh.address_u = address_of(source->address_mode & 15);
	mesh.address_v = address_of((source->address_mode >> 4) & 15);
	/* the Xbox 360's shaders cut out at half (clip(alpha - 0.5)); without a
	texture there is no alpha to test */
	mesh.alpha_test = source->alpha_test && mesh.texture ? 128 : -1;

	/* ---------- the pass's state */
	mesh.depth = !source->depth_test ? XR_DEPTH_OFF : source->depth_write && !mesh.farthest ? XR_DEPTH_READ_WRITE : XR_DEPTH_READ;
	mesh.cull = source->cull_mode == 2 ? XR_CULL_CLOCKWISE : source->cull_mode == 6 ? XR_CULL_COUNTERCLOCKWISE :
		XR_CULL_NONE;
	/* h3_fx: a layer of the level's sky over the gradient (SKY.md): its texture as it stands, times the material's
	colour; behind everything, so it reads the depth and writes none; an opaque layer (the far mountains) lets
	some of the gradient through, which stands in for the haze the console has no pass for; what the Xbox 360
	added (the sun) is added by the texture's alpha, so that a map that is all alpha is not a white square */
	if (xr_game_sky_layer_now() >= 0.0f)
	{
		const float opacity = xr_game_sky_layer_now();
		int channel;

		if (!mesh.texture)
			return;
		mesh.combine = XR_COMBINE_MODULATE;
		for (channel = 0; channel < 3; channel++)
		{
			const float value = source->color_set ? source->color[channel] : 1.0f;

			mesh.color[channel] = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
		}
		mesh.color[3] = opacity > 1.0f ? 1.0f : opacity;
		if (mesh.blend == XR_BLEND_OPAQUE && opacity < 1.0f)
			mesh.blend = XR_BLEND_ALPHA;
		else if (mesh.blend == XR_BLEND_ADDITIVE)
			mesh.blend = XR_BLEND_ADD_SOURCE_TIMES_SOURCE_ALPHA;
		mesh.alpha_test = -1;
		mesh.depth = XR_DEPTH_READ;
		mesh.cull = XR_CULL_NONE;
	}

	/* (mpvis: h3_falsecolor.py) HALO3_XBOX_FALSE_COLOR=1: each material in one flat colour of its own (logged once);
	=<material id in hex>: that material alone in magenta. A diagnostic for finding what draws a wrong colour. */
	{
		static long false_mode = -2;
		static long false_seen[400];
		static int false_seen_count;

		if (false_mode == -2)
		{
			const char *text = port_xbox_getenv("HALO3_XBOX_FALSE_COLOR");

			false_mode = !text || !*text || (text[0] == '0' && !text[1]) ? -1 : (text[0] == '1' && !text[1]) ? 0 :
				(long)strtoul(text, NULL, 16);
			if (false_mode != -1)
				xr_log("falsecolor: HALO3_XBOX_FALSE_COLOR=%s", text);
		}
		if (false_mode == 0 || (false_mode > 0 && source->material == false_mode))
		{
			const unsigned long hash = ((unsigned long)source->material * 2654435761UL) >> 7;
			const int levels[6] = { 0, 51, 102, 153, 204, 255 };
			int r = levels[hash % 6], g = levels[(hash / 6) % 6], b = levels[(hash / 36) % 6];
			int index;

			if (false_mode > 0)
			{
				r = 255;
				g = 0;
				b = 255;
			}
			for (index = 0; index < false_seen_count && false_seen[index] != source->material; index++)
				;
			if (index == false_seen_count && false_seen_count < 400)
			{
				false_seen[false_seen_count++] = source->material;
				xr_log("falsecolor: material %08lx colour %02x%02x%02x kind %d blend %d light %ld texture %dx%d tint %p",
					(unsigned long)source->material, r, g, b, mesh.kind, mesh.blend, (long)source->light_kind,
					mesh.texture ? (int)mesh.texture->width : 0, mesh.texture ? (int)mesh.texture->height : 0,
					source->tint_texture_header);
			}
			mesh.texture = NULL;
			mesh.light_texture = NULL;
			mesh.tint_texture = NULL;
			mesh.terrain_weights = NULL;
			mesh.terrain_layer_count = 0;
			mesh.change_texture = NULL;
			mesh.vertex_colors = NULL;
			mesh.combine = XR_COMBINE_MODULATE;
			mesh.color[0] = (float)r / 255.0f;
			mesh.color[1] = (float)g / 255.0f;
			mesh.color[2] = (float)b / 255.0f;
			mesh.color[3] = 1.0f;
		}
	}

	if (source->channel_set && source->illum_kind && mesh.texture && mesh.combine == XR_COMBINE_MODULATE_2X)
	{
		/* (build 102) a glow of three channels (half of each colour is in mesh.color already: the combiners double) */
		int part, channel;

		for (part = 0; part < 3; part++)
			for (channel = 0; channel < 3; channel++)
				mesh.channel_colors[part][channel] = mesh.color[channel] * source->channel_colors[part][channel];
		mesh.combine = XR_COMBINE_THREE_CHANNEL;
	}
	if (source->illum_kind == 3 && mesh.texture && mesh.combine == XR_COMBINE_MODULATE_2X)
	{
		/* a meter: the "on" colour where the map's alpha is at most the value (the inverted alpha at least one less
		it), then the "off" colour where it is more; both added, both where the map's red is a half or more */
		struct xr_mesh off = mesh;
		const float value = source->illum_meter_value < 0.0f ? 0.0f : source->illum_meter_value > 1.0f ? 1.0f :
			source->illum_meter_value;
		int channel;

		/* (the colours as they are, times the family's scale: the meter's combiners do not double) */
		for (channel = 0; channel < 3; channel++)
		{
			const float on = scale * tint[channel], other = scale * source->illum_off_color[channel];

			mesh.color[channel] = on > 1.0f ? 1.0f : on < 0.0f ? 0.0f : on;
			off.color[channel] = other > 1.0f ? 1.0f : other < 0.0f ? 0.0f : other;
		}
		mesh.combine = XR_COMBINE_METER_INVERTED;
		mesh.alpha_test = (long)((1.0f - value) * 255.0f + 0.5f);
		off.combine = XR_COMBINE_METER;
		off.alpha_test = (long)(value * 255.0f + 0.5f) + 1;
		people_marked(source, &mesh);
		if (xr_mesh_draw(&mesh))
			game.frame_draws++;
		if (off.alpha_test <= 255 && xr_mesh_draw(&off))
			game.frame_draws++;
		return;
	}
	/* (build 110) a picture of alpha alone is black on the Xbox 360 (the portal's dark middle); the NV2A reads it white */
	if (mesh.blend == XR_BLEND_ALPHA && mesh.texture && mesh.texture->black && !source->illum_kind && !source->first_person &&
		!mesh.change_texture)
		mesh.color[0] = mesh.color[1] = mesh.color[2] = 0.0f;
	people_marked(source, &mesh);
	if (xr_mesh_draw(&mesh))
		game.frame_draws++;
	else
		mesh_skipped(MESH_SKIPPED_MEMORY, mesh.kind == XR_MESH_SKINNED && mesh.node_count > XR_MESH_NODE_MAXIMUM ?
			"it has more nodes than the constant table holds" : "its vertices are not in memory the GPU can read",
			mesh.kind == XR_MESH_SKINNED ? (long)mesh.node_count : (long)source->vertex_type);
}

/* ---------- (build 86) the level's decorators (xr_game.h; render_structure.cpp's render_decorators)

What the Xbox 360's decorator programs did with a copy (decorator_shaded and its kin, read from the retail shader
microcode): its position is the group's origin plus its four numbers times the group's step; its quaternion q, four
signed bytes over 127, turns and scales the model by q p q* (the scale is |q| squared; the programs' model
constants were doubled, so twice that here); its variant of the model is the high byte of its fourth number; its
light is its colour's red, green and blue over 255 times 2 to the (exponent byte - 127) / 4, in the units of the
level's light probes; its fade is saturate(distance * scale + offset), and its pixels are those whose texture alpha
times the fade is at least 0.3. The shaded type lights a vertex by x + y * the sun's share (the set's
pixel_constants_13), taken here at 0.4 of the share for all of it. The renderer lights a copy as an instance lit by
a probe (light kind 3 in xr_game_draw_mesh: the light over the lightmap's first scale, at most one, to the display's
gamma, times its second scale and the gain). Wind (the default and wavy types) is left out. */
/* indices that number count vertices from first (a decorator group's first copy; the others take the arrays' own) */
static const unsigned short *decorator_identity(long first, long count)
{
	static unsigned short identity[4096];
	static int made;

	if (!made)
	{
		long index;

		for (index = 0; index < 4096; index++)
			identity[index] = (unsigned short)index;
		made = 1;
	}
	if (first < 0 || count <= 0 || first + count > 4096)
		return NULL;
	return identity + first;
}

void xr_game_draw_decorators(const struct xr_game_decorators *group)
{
	static float gamma_table[257], exponent_table[256];
	/* (build 94) a signed byte (at least -127) over 127, by its bits, and a byte over 255 */
	static float turn_table[256], byte_table[256];
	static int tables_made;
	static unsigned long serial;
	static int logged;
	struct xr_mesh mesh;
	float node[3][4], base[3], scale, shade, light_cap;
	long instance, variants;
	int drawn = 0, channel, lit;

	if (!xr_in_frame() || !group || !group->vertices || !group->instances || group->instance_count <= 0 ||
		group->index_count < 3 || group->vertex_stride < 12 || group->vertex_stride > 255 ||
		group->vertex_count < group->index_count || !game.view_projection_set)
		return;
	if (!tables_made)
	{
		int index;

		for (index = 0; index <= 256; index++)
			gamma_table[index] = powf((float)index / 256.0f, 1.0f / 2.2f);
		exponent_table[127] = 1.0f;
		for (index = 128; index < 256; index++)
			exponent_table[index] = exponent_table[index - 1] * 1.18920712f;
		for (index = 126; index >= 0; index--)
			exponent_table[index] = exponent_table[index + 1] / 1.18920712f;
		for (index = 0; index < 256; index++)
		{
			const int turn = index < 128 ? index : index - 256;

			turn_table[index] = (float)(turn < -127 ? -127 : turn) / 127.0f;
			byte_table[index] = (float)index / 255.0f;
		}
		tables_made = 1;
	}
	variants = group->vertex_count / group->index_count;
	memset(&mesh, 0, sizeof(mesh));
	mesh.kind = XR_MESH_RIGID;
	mesh.vertices = group->vertices;
	mesh.vertex_stride = (unsigned long)group->vertex_stride;
	mesh.vertex_count = (unsigned long)group->vertex_count;
	mesh.position_offset = 0;
	mesh.texcoord_offset = 8;
	mesh.primitive = XR_TRIANGLE_STRIP;
	mesh.view_projection = game.view_projection;
	mesh.reversed_depth = 1;
	mesh.position_scale[0] = group->compression[0];
	mesh.position_scale[1] = group->compression[1];
	mesh.position_scale[2] = group->compression[2];
	mesh.position_shift[0] = group->compression[4];
	mesh.position_shift[1] = group->compression[5];
	mesh.position_shift[2] = group->compression[6];
	mesh.texcoord_scale[0] = group->compression[8];
	mesh.texcoord_scale[1] = group->compression[9];
	mesh.texcoord_shift[0] = group->compression[10];
	mesh.texcoord_shift[1] = group->compression[11];
	mesh.texture_scale[0] = mesh.texture_scale[1] = 1.0f;
	mesh.nodes = &node[0][0];
	mesh.node_count = 1;
	if (group->texture_header && group->texture_header != (const void *)-1)
		mesh.texture = xr_bitmap_texture_capped(group->texture_header, mesh_texture_side());
	if (!mesh.texture)
		return;
	mesh.filter = XR_FILTER_LINEAR;
	mesh.address_u = mesh.address_v = XR_ADDRESS_WRAP;
	mesh.combine = XR_COMBINE_MODULATE_2X;
	mesh.blend = XR_BLEND_OPAQUE;
	mesh.depth = XR_DEPTH_READ_WRITE;
	mesh.cull = group->two_sided ? XR_CULL_NONE : XR_CULL_CLOCKWISE;
	mesh.fog = 1;
	mesh.color[3] = 1.0f;

	/* the colour before the copy's own light: the opaque materials' scale and the view's exposure (as
	xr_game_draw_mesh), half of it (the combiner doubles), the lightmap's second scale, the gain, the shading */
	if (!game.material_scale_set)
		xr_game_set_material_scale(-1, 1.0f);
	scale = game.material_scale[XR_GAME_MATERIALS_OPAQUE];
	if (game.exposure_applied > 0.0f)
		scale *= game.exposure_applied;
	shade = 1.0f;
	if (group->render_type == 5)
	{
		shade = group->shade[0] + 0.4f * group->shade[1];
		if (!(shade > 0.05f) || shade > 2.0f)
			shade = 1.0f;
	}
	lit = lightmaps_enabled() && group->light_scale0 > 0.0f && group->light_scale1 > 0.0f;
	/* (the realtime light: a plant takes it as the ground does) */
	if (xr_sun.on)
	{
		lit = 0;
		mesh.sunlit = 3;
		mesh.sun_share = 1.0f;
	}
	light_cap = instance_light_cap();
	shot_now = shot_light;
	/* (the opening's second shot shows its light 6.5 times over: the area's second scale, 3.27, and an exposure of 2; there
	the cap itself was full light, and the ivy, whose picture is a bright yellow-green, stood out in the night) */
	if (light_cap < 1.0f && lit && scale * group->light_scale1 * light_cap > 0.35f)
		light_cap = 0.35f / (scale * group->light_scale1);
	for (channel = 0; channel < 3; channel++)
		base[channel] = scale * 0.5f * light_gain() * world_light * light_tint(channel) * shade * (lit ? group->light_scale1 : xr_sun.on ? 1.0f : 0.8f);

	for (instance = 0; instance < group->instance_count; instance++)
	{
		const unsigned char *record = group->instances + instance * 16;
		unsigned short numbers[4];
		const unsigned char *q = record + 8;
		float x, y, z, w, position[3], offset[3], distance, fade, light;
		long variant;

		memcpy(numbers, record, sizeof(numbers));
		variant = numbers[3] >> 8;
		if (variant >= variants)
			variant = 0;
		for (channel = 0; channel < 3; channel++)
		{
			position[channel] = group->origin[channel] + (float)numbers[channel] * group->step[channel];
			offset[channel] = position[channel] - group->eye[channel];
		}
		distance = xr_sqrtf(offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2]);
		fade = distance * group->fade_scale + group->fade_offset;
		if (fade > 1.0f)
			fade = 1.0f;
		if (!(fade > 0.3f))
			continue;
		/* the turn and scale: q p q* for q = (x, y, z, w), twice over for the programs' doubled model constants */
		x = turn_table[q[0]];
		y = turn_table[q[1]];
		z = turn_table[q[2]];
		w = turn_table[q[3]];
		node[0][0] = 2.0f * (w * w + x * x - y * y - z * z);
		node[0][1] = 4.0f * (x * y - w * z);
		node[0][2] = 4.0f * (x * z + w * y);
		node[0][3] = position[0];
		node[1][0] = 4.0f * (x * y + w * z);
		node[1][1] = 2.0f * (w * w - x * x + y * y - z * z);
		node[1][2] = 4.0f * (y * z - w * x);
		node[1][3] = position[1];
		node[2][0] = 4.0f * (x * z - w * y);
		node[2][1] = 4.0f * (y * z + w * x);
		node[2][2] = 2.0f * (w * w - x * x - y * y + z * z);
		node[2][3] = position[2];
		mesh.nodes_serial = ++serial;
		/* its light: blue, green, red, exponent */
		for (channel = 0; channel < 3; channel++)
		{
			float value = 1.0f;

			if (lit)
			{
				/* (build 98) a plant's light is the light that falls on it; the level's texels hold the lightmap's
				constant term, 2.05 times that on the maps with plants (their 90th percentiles) */
				light = 2.05f * byte_table[record[14 - channel]] * exponent_table[record[15]] / group->light_scale0;
				light = light < 0.0f ? 0.0f : light > 1.0f ? 1.0f : light;
				{
					const float at = light * 256.0f;
					const int index = (int)at;
					const float part = at - (float)index;

					value = index >= 256 ? gamma_table[256] :
						gamma_table[index] + (gamma_table[index + 1] - gamma_table[index]) * part;
					value = value > light_cap ? light_cap : value;
				}
			}
			value *= base[channel];
			mesh.color[channel] = light_stop(value, 1.0f);
		}
		/* the texture's alpha times the fade at least 0.3 */
		mesh.alpha_test = (long)(0.3f / fade * 255.0f + 0.5f);
		if (mesh.alpha_test > 255)
			continue;
		if (!drawn)
		{
			mesh.indices = decorator_identity(variant * group->index_count, group->index_count);
			if (!mesh.indices)
				return;
			mesh.index_count = (unsigned long)group->index_count;
			if (!xr_mesh_draw(&mesh))
				return;
			drawn = 1;
		}
		else if (!xr_mesh_draw_again(&mesh, (unsigned long)(variant * group->index_count), (unsigned long)group->index_count))
			return;
		game.frame_draws++;
		game.decorator_copies++;
		/* (the log takes no floats: thousandths) */
		if (logged < 8)
		{
			logged++;
			xr_log("decorators: type %ld, %ld copies, %ld vertices (%ld variants of %ld), texture %dx%d; a copy at %ld %ld "
				"%ld, scale %ld, light %02x%02x%02x e%d over scale0 %ld millionths -> colour %ld %ld %ld, fade %ld",
				group->render_type, group->instance_count, group->vertex_count, variants, group->index_count,
				(int)mesh.texture->width, (int)mesh.texture->height, (long)(position[0] * 1000.0f),
				(long)(position[1] * 1000.0f), (long)(position[2] * 1000.0f),
				(long)(2000.0f * (x * x + y * y + z * z + w * w)), record[14], record[13], record[12], (int)record[15],
				(long)(group->light_scale0 * 1000000.0f), (long)(mesh.color[0] * 1000.0f), (long)(mesh.color[1] * 1000.0f),
				(long)(mesh.color[2] * 1000.0f), (long)(fade * 1000.0f));
		}
	}
	game.decorator_groups++;
}

/* h3_fx: what the effects ask of this unit */
const float *xr_game_view_projection(void)
{
	return game.view_projection_set ? game.view_projection : NULL;
}

void xr_game_count_draw(void)
{
	game.frame_draws++;
}

/* ---------- the sky's middle step (port/xbox/render/SKY.md): HALO3_XBOX_SKY=layers keeps the gradient and lets the
level's sky model draw some of its layers over it (render_mesh.cpp's hook picks them: the matte painting, the far
mountains, the sun). The hook says of each part it is about to draw whether it is such a layer, and how much of the
gradient an opaque one lets through. */

int xr_game_sky_layers(void)
{
	static int answer = -1;

	if (answer < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_SKY");

		answer = text && text[0] == 'l';
		if (answer)
			xr_log("game: the sky is the gradient with the sky model's matte painting, mountains and sun over it (HALO3_XBOX_SKY=layers)");
	}
	return answer;
}

static float sky_layer = -1.0f;

void xr_game_mesh_sky_layer(float opacity)
{
	sky_layer = opacity;
}

/* (build 110) what hangs on the level's sky object: farther than anything, not hazed, never cut off at the far plane */
static int mesh_far;

void xr_game_mesh_far(int far_away)
{
	mesh_far = far_away;
}

/* how much of what hangs there comes through the air: the crater of Voi, seen from the end of Outskirts, lies in the haze */
float xr_game_far_opacity(void)
{
	return sky_dome_now && sky_dome_now->map && !strcmp(sky_dome_now->map, "030_outskirts") ? 0.22f : 1.0f;
}

float xr_game_sky_layer_now(void)
{
	return sky_layer;
}
/* h3_fx: end of what the effects ask of this unit */
