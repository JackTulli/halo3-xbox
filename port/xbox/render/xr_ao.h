/*
XR_AO.H

(Build 110) The glow round what is bright in a cutscene, and the few things it needs to draw into pictures of its own. The
128 MB console's file of this name is ambient occlusion before that, which has no place here. Included by xr_mesh.c.
*/

static const unsigned long program_quad[] =
{
#include "programs/xr_quad.inl"
};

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

/* ---------- the glow round what is bright. The Xbox 360 took what was brighter than a level out of its picture, smoothed it
far out and added it back: every lamp, screen, hologram and white uniform of its cutscenes stands in a haze of its own light.
The same here from the finished frame, at a quarter of its size: what is over a level (C0) times four, four smoothings, added
over the view.

Its pictures (154 KB at 480 lines) are taken from the kernel when a cutscene first draws it, and given back when none has for
some seconds: the game played outside them has all of its memory. */
#define BLOOM_PASSES 4
#define BLOOM_KEPT 300                   /* frames they are kept without a draw, and before room is asked for again */
#define BLOOM_MEMORY_LEFT (512UL * 1024UL) /* of the kernel's, once they are taken */

static struct
{
	unsigned char *memory;
	unsigned long width, height;
	unsigned long drawn, refused;        /* frames + 1 */
	struct xr_texture picture[2];
} bloom;

static int bloom_ready(void)
{
	const unsigned long frame = xr_frame_count() + 1;
	unsigned long width, height, pitch, bytes, physical, total = 0, left = 0;

	if (bloom.memory)
	{
		bloom.drawn = frame;
		return 1;
	}
	if (bloom.refused && frame - bloom.refused < BLOOM_KEPT)
		return 0;
	xr_screen_size(&width, &height, &pitch);
	bloom.width = width / 4;
	bloom.height = height / 4;
	pitch = (bloom.width * 4 + 63UL) & ~63UL;
	bytes = (pitch * bloom.height + 4095UL) & ~4095UL;
	/* (the rest of the game's memory comes first) */
	xbox_memory_numbers(&total, &left);
	if (left >= 2 * bytes + BLOOM_MEMORY_LEFT)
		bloom.memory = nx_physical_alloc(2 * bytes, 0xffffffffUL, 4096, PAGE_READWRITE);
	physical = bloom.memory ? xr_physical_run(bloom.memory, 2 * bytes) : 0;
	if (!physical)
	{
		if (bloom.memory)
			nx_physical_free(bloom.memory);
		bloom.memory = NULL;
		if (!bloom.refused)
			xr_log("glow: no room for its pictures (%lu KB; %lu KB free)", 2 * bytes / 1024, left / 1024);
		bloom.refused = frame;
		return 0;
	}
	ao_wrap(&bloom.picture[0], physical, bloom.width, bloom.height, pitch, 0x12UL);
	ao_wrap(&bloom.picture[1], physical + bytes, bloom.width, bloom.height, pitch, 0x12UL);
	bloom.drawn = frame;
	xr_log("glow: %lu by %lu, %lu KB (HALO3_XBOX_BLOOM); %lu KB were free", bloom.width, bloom.height, 2 * bytes / 1024, left / 1024);
	return 1;
}

void xr_bloom_frame_begin(void)
{
	if (!bloom.memory || xr_frame_count() + 1 - bloom.drawn < BLOOM_KEPT)
		return;
	xr_fence_wait(xr_fence_after_draws());
	nx_physical_free(bloom.memory);
	bloom.memory = NULL;
	xr_log("glow: its pictures' memory given back");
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
