/*
XR_AO.H

(after build 105) Ambient occlusion from the depth buffer: corners, creases and what stands on the ground get a soft
darkness, nothing drawn again for it. HALO3_XBOX_AO=0 turns it off, 2 shows it alone. Included by xr_mesh.c.

The depth is near / z off its far end, so a flat surface is a straight line across the screen in it, and nearly one in z's
logarithm. A place whose two neighbours, the same way off on either side, are together nearer to the eye than it is lies
in a hollow. What the console has for that is a texture read by another's bytes and dot products of texels:

1. The depth buffer read as a texture; its bytes look z's logarithm up as an angle: (cosine, sine) of it in red and green,
   and roughly, for the whole range, in alpha. Half the screen's size each way. A second picture has the same turned a
   quarter: (sine, minus cosine). Two tables: one by the high and the middle byte (near the eye), one by the middle and the
   low one (from two units on, where the high byte is always 255).
2. For each pair of neighbours a rectangle: the dot product of a place's turned angle with a neighbour's is the sine of
   how much nearer the neighbour is. Their sum, where it is over nothing, is the hollow; a neighbour much nearer or
   farther (another object, the sky) takes the pair away. Four distances, two pairs each, added up.
3. The sum over the frame, smoothed: one less so much of it multiplies the opaque picture.

The angles shrink to nothing in the distance, and with them the darkness.
*/

#include "xr_maths.h"

static const unsigned long program_quad[] =
{
#include "programs/xr_quad.inl"
};

#define AO_PERIOD 0.7                    /* z's logarithm in one turn */
#define AO_NEAR (1.0 / 128.0)            /* the projection's */
#define AO_FADE_FROM 30.0
#define AO_FADE_TO 85.0
#define AO_PAIRS 8
#define AO_DEFAULT 1
#define AO_MEMORY_LEFT (2048UL * 1024UL) /* of the kernel's, once its pictures are taken */
#define AO_STRENGTH 0xFFC4C0B8UL       /* the most it takes, of red, green and blue */

static struct
{
	int setting, tried, view;
	unsigned long width, height, pitch;  /* of its pictures: half the screen's */
	struct xr_texture *table[2][2];      /* near the eye, far; the angle, turned a quarter */
	struct xr_texture picture[3];        /* the angle, turned; the sum */
	struct xr_texture depth[2];          /* the depth buffer, its high two bytes first or its low two */
} ao = { -1 };

/* a texel of the tables: what a depth is (0 to 0xFFFFFF) */
static unsigned long ao_texel(unsigned long depth, int turned)
{
	const double left = (double)(0xFFFFFFUL - depth) + 0.5;
	const double z = AO_NEAR * 16777215.0 / left;
	const double log_z = log(z);
	double sine, cosine, size, rough, x, y;

	xr_sine_cosine(log_z * (6.283185307179586 / AO_PERIOD), &sine, &cosine);
	size = z <= AO_FADE_FROM ? 1.0 : z >= AO_FADE_TO ? 0.0 : (AO_FADE_TO - z) / (AO_FADE_TO - AO_FADE_FROM);
	x = (turned ? sine : cosine) * size;
	y = (turned ? -cosine : sine) * size;
	rough = (log_z + 4.2) / 9.5;         /* from 0.015 units to 200 */
	rough = rough < 0.0 ? 0.0 : rough > 1.0 ? 1.0 : rough;
	return (unsigned long)(1.0 + 253.0 * rough + 0.5) << 24 | (unsigned long)(127.5 + 127.0 * x + 0.5) << 16 |
		(unsigned long)(127.5 + 127.0 * y + 0.5) << 8 | 128UL;
}

static struct xr_texture *ao_table(int far, int turned)
{
	const unsigned long rows = far ? 64 : 128;
	struct xr_texture *texture = xr_texture_create(256, rows, 1, XR_FORMAT_A8R8G8B8);
	unsigned long row[256], x, y;

	if (!texture)
		return NULL;
	for (y = 0; y < rows; y++)
	{
		for (x = 0; x < 256; x++)
			row[x] = far ? ao_texel(0xFF0000UL | x << 8 | (y * 4 + 2), turned) :
				x == 255 ? 0UL : ao_texel(x << 16 | (y * 2 + 1) << 8, turned);
		xr_texture_write_row(texture, 0, y, row);
	}
	xr_texture_cache_written = 1;
	return texture;
}

/* a picture in memory as a texture addressed in texels */
static void ao_wrap(struct xr_texture *texture, unsigned long physical, unsigned long width, unsigned long height,
	unsigned long pitch, unsigned long code)
{
	memset(texture, 0, sizeof(*texture));
	texture->physical = physical;
	texture->format_word = 0x29UL | code << 8 | 1UL << 16;
	texture->width = (unsigned short)width;
	texture->height = (unsigned short)height;
	texture->format = XR_FORMAT_A8R8G8B8;
	texture->levels = 1;
	texture->linear = 1;
	texture->wrapped = 1;
	texture->pitch = pitch;
	texture->in_use = 1;
}

/* the three half-size pictures, for the occlusion and the shadows' smoothing */
static int ao_pictures(void)
{
	static int tried;
	unsigned long width, height, pitch, bytes, physical, index, total = 0, left = 0;
	unsigned char *memory;

	if (tried)
		return tried > 0;
	tried = -1;
	xr_screen_size(&width, &height, &pitch);
	ao.width = width / 2;
	ao.height = height / 2;
	ao.pitch = (ao.width * 4 + 63UL) & ~63UL;
	bytes = (ao.pitch * ao.height + 4095UL) & ~4095UL;
	/* (the rest of the game's memory comes first) */
	xbox_memory_numbers(&total, &left);
	if (left < 3 * bytes + (xr_sun.on ? AO_MEMORY_LEFT / 4 : AO_MEMORY_LEFT))
	{
		xr_log("half-size pictures: too little memory (%lu KB free, %lu KB for them)", left / 1024, 3 * bytes / 1024);
		return 0;
	}
	memory = nx_physical_alloc(3 * bytes, 0xffffffffUL, 4096, PAGE_READWRITE);
	physical = memory ? xr_physical_run(memory, 3 * bytes) : 0;
	if (!physical)
	{
		if (memory)
			nx_physical_free(memory);
		xr_log("half-size pictures: no room for them (%lu KB)", 3 * bytes / 1024);
		return 0;
	}
	for (index = 0; index < 3; index++)
		ao_wrap(&ao.picture[index], physical + index * bytes, ao.width, ao.height, ao.pitch, 0x12UL);
	tried = 1;
	return 1;
}

static int ao_ready(void)
{
	unsigned long width, height, pitch, index;

	if (ao.setting < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_AO");

		ao.setting = text && text[0] >= '0' && text[0] <= '2' ? text[0] - '0' : AO_DEFAULT;
	}
	if (!ao.setting || ao.tried)
		return ao.setting && ao.tried > 0;
	ao.tried = -1;
	if (nx_gpu_depth_tiled() || !ao_pictures())
	{
		xr_log("ambient occlusion: off%s", nx_gpu_depth_tiled() ? ": the depth buffer is compressed" : "");
		return 0;
	}
	for (index = 0; index < 4; index++)
	{
		if (!(ao.table[index >> 1][index & 1] = ao_table((int)(index >> 1), (int)(index & 1))))
		{
			xr_log("ambient occlusion: no room for its tables");
			return 0;
		}
	}
	xr_screen_size(&width, &height, &pitch);
	/* red, green, blue, alpha from the word's top down: green and blue are the depth's middle and low bytes; and alpha, red
	from the top: its high and middle ones */
	ao_wrap(&ao.depth[0], xr_depth_buffer(), width, height, pitch, 0x12UL);
	ao_wrap(&ao.depth[1], xr_depth_buffer(), width, height, pitch, 0x41UL);
	ao.tried = 1;
	xr_log("ambient occlusion: %lu by %lu, %lu KB (HALO3_XBOX_AO)", ao.width, ao.height, (3 * ao.pitch * ao.height + 384UL * 1024UL) / 1024);
	return 1;
}

/* a rectangle: in the target's pixels, its corner's coordinate in the texture's texels, and how many of them a pixel is */
static void ao_quad(long left, long top, long right, long bottom, float u, float v, float step)
{
	const float at[4][2] = { { (float)left, (float)top }, { (float)right, (float)top }, { (float)right, (float)bottom },
		{ (float)left, (float)bottom } };
	unsigned long *p = xr_push_begin(4 + 4 * 8);
	int corner;

	p = xr_push1(p, NV097_SET_BEGIN_END, XR_QUADS);
	for (corner = 0; corner < 4; corner++)
	{
		const float texel[2] = { u + step * (at[corner][0] - at[0][0]), v + step * (at[corner][1] - at[0][1]) };

		p[0] = XR_METHOD(2, NV097_SET_VERTEX_DATA2F_M + XR_SLOT_TEXCOORD0 * 8);
		memcpy(p + 1, texel, 8);
		p[3] = XR_METHOD(4, NV097_SET_VERTEX4F);
		memcpy(p + 4, at[corner], 8);
		p[6] = 0;
		p[7] = 0x3f800000UL;
		p += 8;
	}
	p = xr_push1(p, NV097_SET_BEGIN_END, 0);
	xr_push_end(p);
}

/* how far each stage's coordinate is moved, in texels */
static void ao_program(float x1, float y1, float x2, float y2, float x3, float y3, float x4, float y4)
{
	float c[5][4];

	set4(c[0], 0.03125f, 0.03125f, 0.0f, 0.0f);
	set4(c[1], x1, y1, 0.0f, 0.0f);
	set4(c[2], x2, y2, 0.0f, 0.0f);
	set4(c[3], x3, y3, 0.0f, 0.0f);
	set4(c[4], x4, y4, 0.0f, 0.0f);
	xr_state_overlay_program(program_quad, sizeof(program_quad) / sizeof(program_quad[0]));
	xr_state_constants(0, &c[0][0], 5);
}

static void ao_draw(void)
{
	/* the angle: the second stage's texel */
	static const unsigned long look_up[1][4] = { { 0x09200000UL, 0x19300000UL, 0x000000C0UL, 0x000000C0UL } };
	/* a pair (T0 the place, turned; T1, T2 its neighbours): the two sines, and four times how much the rough depths are
	apart; the sines' sum times the pair's gain (C0, times four), and the other's; again four times, both; four times the
	squares' sum; the sum times one less that, less a little (C1) for the texels' coarseness; times its share (C0's alpha) */
	static const unsigned long pair[6][4] =
	{
		{ 0x4849484AUL, 0x1830F930UL, 0x000030CDUL, 0x00020C00UL },
		{ 0xCC01CD01UL, 0x1830FA30UL, 0x00020C00UL, 0x00020D00UL },
		{ 0xDC200000UL, 0xDD300000UL, 0x00020090UL, 0x000200D0UL },
		{ 0xC9C9DDDDUL, 0x00000000UL, 0x00020400UL, 0x00000000UL },
		{ 0x0C24E220UL, 0x00000000UL, 0x00000C00UL, 0x00000000UL },
		{ 0x0C110000UL, 0x30300000UL, 0x000000C0UL, 0x000000C0UL },
	};
	/* four readings' middle, and one less C0 times that */
	static const unsigned long over[4][4] =
	{
		{ 0x08200920UL, 0x00000000UL, 0x00030C00UL, 0x00000000UL },
		{ 0x0A200B20UL, 0x00000000UL, 0x00030D00UL, 0x00000000UL },
		{ 0x0C200D20UL, 0x00000000UL, 0x00030C00UL, 0x00000000UL },
		{ 0xE10C2020UL, 0x30300000UL, 0x00000C00UL, 0x000000C0UL },
	};
	/* in the half-size picture's texels, at 240 rows; the gain is a quarter of what the sines' sum is multiplied by */
	static const struct { signed char x, y; float gain, floor; } pairs[AO_PAIRS] =
	{
		{ 3, 0, 0.85f, 0.05f }, { 0, 3, 0.85f, 0.05f }, { 4, 4, 0.43f, 0.04f }, { 4, -4, 0.43f, 0.04f },
		{ 11, 5, 0.22f, 0.03f }, { -5, 11, 0.22f, 0.03f }, { 8, 18, 0.15f, 0.03f }, { 18, -8, 0.15f, 0.03f },
	};
	const struct xr_viewport *viewport = xr_viewport();
	const long left = viewport->left / 2, top = viewport->top / 2, right = viewport->right / 2, bottom = viewport->bottom / 2;
	int which, table;

	if (right - left < 64 || bottom - top < 64)
		return;
	xr_state_immediate_vertices();
	xr_state_stencil(XR_STENCIL_OFF);
	xr_state_depth(XR_DEPTH_OFF);
	xr_state_cull(XR_CULL_NONE);
	xr_state_fog(XR_FOG_NONE, 0);
	/* ---------- the angles */
	for (which = 0; which < 2; which++)
	{
		xr_state_render_target(ao.picture[which].physical, ao.width, ao.height, ao.pitch);
		xr_state_blend(XR_BLEND_OPAQUE);
		ao_program(-0.5f, -0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
		for (table = 1; table >= 0; table--)
		{
			xr_state_alpha_test(table ? -1 : 1);
			xr_state_stage_modes_hold();
			xr_state_texture(0, &ao.depth[table], XR_FILTER_POINT, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
			xr_state_texture(1, ao.table[table][which], XR_FILTER_POINT, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
			xr_state_texture(2, NULL, 0, 0, 0);
			xr_state_texture(3, NULL, 0, 0, 0);
			xr_state_stage_modes(0x01UL | (table ? 0x10UL : 0x0FUL) << 5, 0UL, 0UL);
			xr_state_combiners(0xA20UL, 1, look_up, 0x0000000CUL, 0x00001C80UL);
			ao_quad(left, top, right, bottom, 2.0f * (float)left + 1.0f, 2.0f * (float)top + 1.0f, 2.0f);
			xr_state_stage_modes_release();
		}
	}
	xr_state_alpha_test(-1);
	/* ---------- the pairs, added up */
	xr_state_render_target(ao.picture[2].physical, ao.width, ao.height, ao.pitch);
	xr_state_clear_target();
	xr_state_blend(XR_BLEND_ADDITIVE);
	xr_state_texture(0, &ao.picture[1], XR_FILTER_POINT, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	xr_state_texture(1, &ao.picture[0], XR_FILTER_POINT, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	xr_state_texture(2, &ao.picture[0], XR_FILTER_POINT, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	xr_state_combiners(0xA21UL, 6, pair, 0x0000000CUL, 0x00001C80UL);
	for (which = 0; which < AO_PAIRS; which++)
	{
		const long x = pairs[which].x * (long)ao.height / 240, y = pairs[which].y * (long)ao.height / 240;
		const long in_x = x < 0 ? -x : x, in_y = y < 0 ? -y : y;
		const unsigned long gain = (unsigned long)(pairs[which].gain * 255.0f + 0.5f);
		const unsigned long floor_ = (unsigned long)(pairs[which].floor * 255.0f + 0.5f);

		ao_program(0.0f, 0.0f, (float)x, (float)y, (float)-x, (float)-y, 0.0f, 0.0f);
		xr_state_combiner_factors(0x20000000UL | gain * 0x010101UL, floor_ * 0x010101UL);
		/* (where both neighbours are in the picture) */
		ao_quad(left + in_x, top + in_y, right - in_x, bottom - in_y, (float)(left + in_x), (float)(top + in_y), 1.0f);
	}
	/* ---------- over the frame */
	xr_state_render_target(0, 0, 0, 0);
	xr_state_blend(ao.setting == 2 ? XR_BLEND_OPAQUE : XR_BLEND_MULTIPLY);
	ao_program(-0.75f, -0.75f, 0.75f, -0.75f, -0.75f, 0.75f, 0.75f, 0.75f);
	for (which = 0; which < 4; which++)
		xr_state_texture((unsigned long)which, &ao.picture[2], XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	xr_state_combiners(0xA22UL, 4, over, 0x0000000CUL, 0x00001C80UL);
	xr_state_combiner_factors(AO_STRENGTH, 0UL);
	ao_quad(viewport->left, viewport->top, viewport->right, viewport->bottom, 0.5f * (float)viewport->left,
		0.5f * (float)viewport->top, 0.5f);
	for (which = 1; which < 4; which++)
		xr_state_texture((unsigned long)which, NULL, 0, 0, 0);
}

/* (after build 108) The shadows' edges. The stencil's are as hard as knives, which on a face looked like shards of
something broken. The shadows are drawn into the frame's alpha instead, how much of the light they leave, and that is
taken down to half the size, smoothed with a cross that is turned a little, and multiplies the picture. */
static int soft_ready(void)
{
	static int wanted = -1;

	if (wanted < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_SHADOWS");

		wanted = !(text && (text[0] == 'h' || text[0] == 'H'));
	}
	return wanted && !xr_sun.on && !xbox_probe('h') && ao_pictures();
}

static void soft_draw(void)
{
	/* four readings' middle: of their alpha, and of their colour */
	static const unsigned long middle[2][3][4] =
	{
		{
			{ 0x18201920UL, 0x00000000UL, 0x00030C00UL, 0x00000000UL },
			{ 0x1A201B20UL, 0x00000000UL, 0x00030D00UL, 0x00000000UL },
			{ 0x0C200D20UL, 0x30300000UL, 0x00030C00UL, 0x000000C0UL },
		},
		{
			{ 0x08200920UL, 0x00000000UL, 0x00030C00UL, 0x00000000UL },
			{ 0x0A200B20UL, 0x00000000UL, 0x00030D00UL, 0x00000000UL },
			{ 0x0C200D20UL, 0x30300000UL, 0x00030C00UL, 0x000000C0UL },
		},
	};
	const struct xr_viewport *viewport = xr_viewport();
	const long left = viewport->left / 2, top = viewport->top / 2, right = viewport->right / 2, bottom = viewport->bottom / 2;
	struct xr_texture frame;
	unsigned long width, height, pitch;
	int which;

	if (right - left < 16 || bottom - top < 16)
		return;
	xr_screen_size(&width, &height, &pitch);
	ao_wrap(&frame, nx_gpu_back_buffer(), width, height, pitch, 0x12UL);
	xr_state_immediate_vertices();
	xr_state_stencil(XR_STENCIL_OFF);
	xr_state_depth(XR_DEPTH_OFF);
	xr_state_cull(XR_CULL_NONE);
	xr_state_alpha_test(-1);
	xr_state_fog(XR_FOG_NONE, 0);
	xr_state_blend(XR_BLEND_OPAQUE);
	/* half the size: the middle of sixteen */
	xr_state_render_target(ao.picture[0].physical, ao.width, ao.height, ao.pitch);
	ao_program(-1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f);
	for (which = 0; which < 4; which++)
		xr_state_texture((unsigned long)which, &frame, XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	xr_state_combiners(0xA24UL, 3, middle[0], 0x0000000CUL, 0x00001C80UL);
	ao_quad(left, top, right, bottom, 2.0f * (float)left + 1.0f, 2.0f * (float)top + 1.0f, 2.0f);
	/* smoothed */
	xr_state_render_target(ao.picture[1].physical, ao.width, ao.height, ao.pitch);
	ao_program(1.5f, 0.5f, -0.5f, 1.5f, -1.5f, -0.5f, 0.5f, -1.5f);
	for (which = 0; which < 4; which++)
		xr_state_texture((unsigned long)which, &ao.picture[0], XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	xr_state_combiners(0xA25UL, 3, middle[1], 0x0000000CUL, 0x00001C80UL);
	ao_quad(left, top, right, bottom, (float)left + 0.5f, (float)top + 0.5f, 1.0f);
	/* over the frame */
	xr_state_render_target(0, 0, 0, 0);
	xr_state_blend(XR_BLEND_MULTIPLY);
	ao_program(-0.75f, -0.75f, 0.75f, -0.75f, -0.75f, 0.75f, 0.75f, 0.75f);
	for (which = 0; which < 4; which++)
		xr_state_texture((unsigned long)which, &ao.picture[1], XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	xr_state_combiners(0xA25UL, 3, middle[1], 0x0000000CUL, 0x00001C80UL);
	ao_quad(viewport->left, viewport->top, viewport->right, viewport->bottom, 0.5f * (float)viewport->left + 0.25f,
		0.5f * (float)viewport->top + 0.25f, 0.5f);
	for (which = 1; which < 4; which++)
		xr_state_texture((unsigned long)which, NULL, 0, 0, 0);
}

/* ---------- (build 110) the glow round what is bright. The Xbox 360 took what was brighter than a level out of its picture,
smoothed it far out and added it back: every lamp, screen, hologram and white uniform of its cutscenes stands in a haze of
its own light. The same here from the finished frame, at a quarter of its size: what is over a level (C0) times four, four
smoothings, added over the view. */
#define BLOOM_PASSES 4

static struct
{
	int tried;
	unsigned long width, height;
	struct xr_texture picture[2];
} bloom;

static int bloom_ready(void)
{
	unsigned long width, height, pitch, bytes, physical;
	unsigned char *memory;

	if (bloom.tried)
		return bloom.tried > 0;
	bloom.tried = -1;
	xr_screen_size(&width, &height, &pitch);
	bloom.width = width / 4;
	bloom.height = height / 4;
	pitch = (bloom.width * 4 + 63UL) & ~63UL;
	bytes = (pitch * bloom.height + 4095UL) & ~4095UL;
	memory = nx_physical_alloc(2 * bytes, 0xffffffffUL, 4096, PAGE_READWRITE);
	physical = memory ? xr_physical_run(memory, 2 * bytes) : 0;
	if (!physical)
	{
		if (memory)
			nx_physical_free(memory);
		xr_log("glow: no room for its pictures (%lu KB)", 2 * bytes / 1024);
		return 0;
	}
	ao_wrap(&bloom.picture[0], physical, bloom.width, bloom.height, pitch, 0x12UL);
	ao_wrap(&bloom.picture[1], physical + bytes, bloom.width, bloom.height, pitch, 0x12UL);
	bloom.tried = 1;
	xr_log("glow: %lu by %lu, %lu KB (HALO3_XBOX_BLOOM)", bloom.width, bloom.height, 2 * bytes / 1024);
	return 1;
}

/* level: what is darker does not glow; strength: how much of the glow is added (each 0xRRGGBB) */
void xr_bloom_draw(unsigned long level, unsigned long strength)
{
	static const unsigned long bright[4][4] =
	{
		{ 0x08200920UL, 0x00000000UL, 0x00030C00UL, 0x00000000UL },
		{ 0x0A200B20UL, 0x00000000UL, 0x00030D00UL, 0x00000000UL },
		{ 0x0C200D20UL, 0x00000000UL, 0x00030C00UL, 0x00000000UL },
		{ 0x0C20E120UL, 0x30300000UL, 0x00020C00UL, 0x000000C0UL },
	};
	static const unsigned long middle[3][4] =
	{
		{ 0x08200920UL, 0x00000000UL, 0x00030C00UL, 0x00000000UL },
		{ 0x0A200B20UL, 0x00000000UL, 0x00030D00UL, 0x00000000UL },
		{ 0x0C200D20UL, 0x30300000UL, 0x00030C00UL, 0x000000C0UL },
	};
	static const unsigned long added[1][4] = { { 0x08010000UL, 0x30300000UL, 0x00000C00UL, 0x000000C0UL } };
	const struct xr_viewport *viewport = xr_viewport();
	const long left = viewport->left / 4, top = viewport->top / 4, right = viewport->right / 4, bottom = viewport->bottom / 4;
	struct xr_texture frame;
	unsigned long width, height, pitch;
	int which, pass;

	if (!xr_in_frame() || right - left < 16 || bottom - top < 16 || !bloom_ready())
		return;
	xr_screen_size(&width, &height, &pitch);
	ao_wrap(&frame, nx_gpu_back_buffer(), width, height, pitch, 0x12UL);
	xr_state_immediate_vertices();
	xr_state_stencil(XR_STENCIL_OFF);
	xr_state_depth(XR_DEPTH_OFF);
	xr_state_cull(XR_CULL_NONE);
	xr_state_alpha_test(-1);
	xr_state_fog(XR_FOG_NONE, 0);
	xr_state_blend(XR_BLEND_OPAQUE);
	/* a quarter of the size: the middle of sixteen, what is over the level */
	xr_state_render_target(bloom.picture[0].physical, bloom.width, bloom.height, bloom.picture[0].pitch);
	ao_program(-1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f);
	for (which = 0; which < 4; which++)
		xr_state_texture((unsigned long)which, &frame, XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	xr_state_combiners(0xA44UL, 4, bright, 0x0000000CUL, 0x00001C80UL);
	xr_state_combiner_factors(level, 0UL);
	ao_quad(left, top, right, bottom, 4.0f * (float)left + 2.0f, 4.0f * (float)top + 2.0f, 4.0f);
	/* wider and wider crosses */
	for (pass = 0; pass < BLOOM_PASSES; pass++)
	{
		const float way = (float)pass + 0.5f;

		xr_state_render_target(bloom.picture[~pass & 1].physical, bloom.width, bloom.height, bloom.picture[0].pitch);
		ao_program(-way, -way, way, -way, -way, way, way, way);
		for (which = 0; which < 4; which++)
			xr_state_texture((unsigned long)which, &bloom.picture[pass & 1], XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
		xr_state_combiners(0xA46UL, 3, middle, 0x0000000CUL, 0x00001C80UL);
		ao_quad(left, top, right, bottom, (float)left + 0.5f, (float)top + 0.5f, 1.0f);
	}
	/* over the view */
	for (which = 1; which < 4; which++)
		xr_state_texture((unsigned long)which, NULL, 0, 0, 0);
	xr_state_render_target(0, 0, 0, 0);
	xr_state_blend(XR_BLEND_ADDITIVE);
	ao_program(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
	xr_state_texture(0, &bloom.picture[BLOOM_PASSES & 1], XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	xr_state_combiners(0xA45UL, 1, added, 0x0000000CUL, 0x00001C80UL);
	xr_state_combiner_factors(strength, 0UL);
	ao_quad(viewport->left, viewport->top, viewport->right, viewport->bottom, 0.25f * (float)viewport->left + 0.125f,
		0.25f * (float)viewport->top + 0.125f, 0.25f);
}

/* a view with a level in it begins */
void xr_ao_view(int on)
{
	ao.view = on;
}

/* over the view's opaque picture */
void xr_ao_draw(void)
{
	if (!ao.view || !xr_in_frame() || xr_scissor_empty() || !ao_ready())
		return;
	ao.view = 0;
	ao_draw();
}
