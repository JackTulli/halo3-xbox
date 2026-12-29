/*
XR_FLARE.H

(build 108) The levels' suns and their lens flares. Included by xr_game.c.

The console paints a level's sky (a gradient, and on the campaign's levels the sky model's picture over it), and the sun
was lost on the way: a disc of one or two degrees that the Xbox 360 drew far brighter than white and its bloom spread.
Here it is drawn in two steps:

  xr_game_sky_sun     the disc, its corona and (under the Forerunner skies, whose models have them) its rays: added to
                      the sky before anything else is drawn, so that hills, trees and walls stand before it;
  xr_game_sun_flare   over the finished view: a veil of light round it and a row of faint ghosts through the middle of
                      the picture, by how much of the disc can be seen.

How much of the disc can be seen is counted by the GPU: a black square, added at the far plane where the disc is, with
the depth test's pixel counter on (the Halo CE port's visibility tests). The answer is read a frame or two later, never
waited for.

Where each sun stands is the sky models' own (the middle of their sun or sundisk part as seen from the level). A map or
a sky without one (Guardian, Epitaph, Cortana, the opening's night, space) has none here.
HALO3_XBOX_SUN=0 leaves all of it out, 1 (the default) draws it, 2 draws the suns without the flares.
*/

struct level_sun
{
	const char *map;
	unsigned long colors;        /* the sky object's gradient (xr_game_sky_object_colors) this sun belongs to; 0: any */
	float direction[3];
	unsigned long color;
	float disc;                  /* its radius, degrees */
	float glow, rays, flare;     /* how strong, 0 to 1 */
};

#define SKY_565(rgb) ((((((rgb) >> 16) & 255UL) * 31UL + 127UL) / 255UL) << 11 | ((((rgb) >> 8 & 255UL) * 63UL + 127UL) / 255UL) << 5 | \
	(((rgb) & 255UL) * 31UL + 127UL) / 255UL)
#define SKY_PAIR(zenith, horizon) (SKY_565(zenith) << 16 | SKY_565(horizon))

static const struct level_sun level_suns[] =
{
	{ "riverworld", 0, { 0.6454f, 0.2984f, 0.7031f }, 0xFFF4E2UL, 1.2f, 0.50f, 0.22f, 1.0f },
	{ "chill", 0, { 0.3950f, -0.5491f, 0.7366f }, 0xE2EDFFUL, 1.4f, 0.45f, 0.22f, 0.7f },
	{ "construct", 0, { -0.3455f, -0.6537f, 0.6733f }, 0xFFF1DEUL, 1.4f, 0.45f, 0.22f, 0.8f },
	{ "cyberdyne", 0, { -0.3725f, 0.6582f, 0.6542f }, 0xFFE8C6UL, 1.3f, 0.45f, 0.0f, 0.7f },
	{ "deadlock", 0, { -0.5190f, -0.2391f, 0.8207f }, 0xFFE8C2UL, 1.0f, 0.50f, 0.0f, 0.9f },
	{ "isolation", 0, { -0.1212f, -0.7650f, 0.6325f }, 0xE9ECFFUL, 1.4f, 0.45f, 0.22f, 0.8f },
	{ "shrine", 0, { -0.5219f, 0.3807f, 0.7633f }, 0xFFF2D4UL, 1.5f, 0.55f, 0.0f, 1.0f },
	{ "snowbound", 0, { 0.3723f, 0.9214f, 0.1115f }, 0xC4D0FFUL, 2.2f, 0.45f, 0.0f, 0.5f },
	{ "zanzibar", 0, { -0.7937f, 0.1005f, 0.6000f }, 0xFFF0D8UL, 1.0f, 0.50f, 0.0f, 1.0f },
	{ "005_intro", SKY_PAIR(0x000000UL, 0x14131AUL), { 0.0f, 0.0f, 0.0f }, 0, 0.0f, 0.0f, 0.0f, 0.0f },
	{ "005_intro", 0, { -0.3841f, -0.8045f, 0.4531f }, 0xFFE2B6UL, 1.3f, 0.45f, 0.0f, 0.8f },
	{ "010_jungle", 0, { -0.3841f, -0.8045f, 0.4531f }, 0xFFE2B6UL, 1.3f, 0.45f, 0.0f, 0.8f },
	{ "020_base", 0, { 0.6479f, -0.3222f, 0.6902f }, 0xFFDCAAUL, 1.4f, 0.45f, 0.0f, 0.8f },
	{ "020_base", 0, { -0.5588f, 0.2075f, 0.8029f }, 0xFFDCAAUL, 1.4f, 0.45f, 0.0f, 0.8f },
	{ "030_outskirts", 0, { 0.7331f, -0.4291f, 0.5277f }, 0xFFDCA8UL, 1.3f, 0.50f, 0.0f, 1.0f },
	{ "040_voi", 0, { -0.4380f, -0.8016f, 0.4069f }, 0xFFCE9AUL, 1.3f, 0.45f, 0.0f, 0.7f },
	{ "050_floodvoi", 0, { -0.5066f, -0.8474f, 0.1586f }, 0xFFB478UL, 2.2f, 0.45f, 0.0f, 0.5f },
	{ "070_waste", 0, { -0.2388f, 0.6783f, 0.6949f }, 0xF4F1FFUL, 1.5f, 0.45f, 0.22f, 0.9f },
	{ "100_citadel", SKY_PAIR(0x64789EUL, 0x8E9AACUL), { 0.3623f, -0.6925f, 0.6239f }, 0xEAEEFFUL, 1.3f, 0.45f, 0.22f, 0.8f },
	{ "120_halo", SKY_PAIR(0x5C3A34UL, 0xA05A44UL), { 0.8701f, 0.4648f, 0.1639f }, 0xFFA878UL, 1.6f, 0.50f, 0.0f, 0.7f },
	{ "120_halo", 0, { 0.3271f, 0.5759f, 0.7492f }, 0xEEE6FFUL, 1.2f, 0.45f, 0.0f, 0.6f },
	{ "130_epilogue", SKY_PAIR(0x6E7898UL, 0xB4B2C8UL), { 0.9386f, -0.0583f, 0.3399f }, 0xFFE4D2UL, 1.6f, 0.45f, 0.0f, 0.8f },
};

#define FLARE_VIEWS 4
#define FLARE_SLOTS 3                /* answers on their way, a view */
#define FLARE_SIDE 64UL
#define FLARE_FAR_DEPTH 16777200.0f  /* just before the cleared depth, behind the farthest hill */
#define FLARE_CLEAR_REPORT 0x17C8
#define FLARE_COUNT_ENABLE 0x17CC

struct flare_report                  /* (the GPU's, 16 bytes) */
{
	unsigned long time_low, time_high, pixels;
	volatile unsigned long status;   /* 0 when it is written */
};

static struct
{
	int mode;                        /* -1: the setting has not been read */
	int failed;
	struct xr_texture *disc, *glow, *ghost, *rays;
	const struct level_sun *sun;     /* this view's, NULL: none in view */
	float x, y;                      /* its place on the screen, -1 to 1 */
	float pixels_x, pixels_y;        /* pixels a degree across and up */
	unsigned long frame;
	int view;
	unsigned long logged;
	struct
	{
		float seen;                  /* eased, 0 to 1 */
		float target;
		unsigned long used_frame;
		const struct level_sun *sun;
		int next;
		float asked[FLARE_SLOTS];    /* the square's pixels; 0: no answer due */
	} views[FLARE_VIEWS];
} flare = { -1 };

/* the sprites: 8 bits, brightest in the middle */
static struct xr_texture *flare_sprite(int kind)
{
	static unsigned char texels[FLARE_SIDE * FLARE_SIDE];
	struct xr_texture *texture = xr_texture_create(FLARE_SIDE, FLARE_SIDE, 1, XR_FORMAT_AL8);
	unsigned long x, y;

	if (!texture)
		return NULL;
	for (y = 0; y < FLARE_SIDE; y++)
	{
		for (x = 0; x < FLARE_SIDE; x++)
		{
			const float across = ((float)x + 0.5f) * (2.0f / (float)FLARE_SIDE) - 1.0f;
			const float up = ((float)y + 0.5f) * (2.0f / (float)FLARE_SIDE) - 1.0f;
			const float r = xr_sqrtf((across * across + up * up));
			const float left = r < 1.0f ? 1.0f - r : 0.0f;
			float value;

			if (kind == 0)          /* the disc, a quarter of the sprite, and the light that runs over its edge */
				value = r < 0.22f ? 1.0f : left * left * left * 1.75f * (1.0f - 0.35f * r);
			else if (kind == 1)     /* a glow */
				value = left * left * (0.35f + 0.65f * left);
			else if (kind == 2)     /* a ghost: a pale disc with a brighter rim */
			{
				const float rim = r > 0.55f && r < 0.94f ? 1.0f - (r > 0.82f ? (r - 0.82f) * (1.0f / 0.12f) : (0.82f - r) * (1.0f / 0.27f)) : 0.0f;

				value = (r < 0.82f ? 0.42f : r < 0.94f ? 0.42f * (0.94f - r) * (1.0f / 0.12f) : 0.0f) + 0.55f * rim * rim;
			}
			else                    /* rays: twelve of two lengths */
			{
				const float turn = (float)xr_atan2((double)up, (double)across);
				float wide = (float)cos((double)(turn * 3.0f)), fine = (float)cos((double)(turn * 6.0f + 0.7f));

				wide *= wide;
				wide *= wide;
				wide *= wide;
				wide *= wide;
				fine *= fine;
				fine *= fine;
				fine *= fine;
				fine *= fine;
				value = (0.75f * wide + 0.45f * fine) * left * left * (r < 0.12f ? r * (1.0f / 0.12f) : 1.0f);
			}
			texels[y * FLARE_SIDE + x] = (unsigned char)(value <= 0.0f ? 0.0f : value >= 1.0f ? 255.0f : value * 255.0f + 0.5f);
		}
	}
	xr_texture_write(texture, 0, texels, FLARE_SIDE);
	return texture;
}

static int flare_ready(void)
{
	if (flare.mode < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_SUN");

		flare.mode = text && text[0] >= '0' && text[0] <= '2' && !text[1] ? text[0] - '0' : 1;
		xr_log("the suns: %s (HALO3_XBOX_SUN)", flare.mode == 0 ? "not drawn" : flare.mode == 1 ? "drawn with their flares" : "drawn");
	}
	if (!flare.mode || flare.failed)
		return 0;
	if (!flare.rays)
	{
		if (!flare.disc)
			flare.disc = flare_sprite(0);
		if (!flare.glow)
			flare.glow = flare_sprite(1);
		if (!flare.ghost)
			flare.ghost = flare_sprite(2);
		flare.rays = flare_sprite(3);
		if (!flare.disc || !flare.glow || !flare.ghost || !flare.rays)
		{
			flare.failed = 1;
			xr_log("the suns: no memory for their sprites");
			return 0;
		}
	}
	return 1;
}

/* the sun of the sky in view: of the level's, the one for this sky; of several, the nearest to the air's own light */
static const struct level_sun *flare_level_sun(void)
{
	const struct level_sun *best = NULL;
	float nearest = -4.0f;
	unsigned long index;

	if (!sky_dome_now)
		return NULL;
	for (index = 0; index < sizeof(level_suns) / sizeof(level_suns[0]); index++)
	{
		const struct level_sun *sun = &level_suns[index];
		float air[3], close;

		if (strcmp(sun->map, sky_dome_now->map) || (sun->colors && sun->colors != sky_object_colors))
			continue;
		if (sun->colors)
			return sun->color ? sun : NULL;
		xr_fog_sun_direction(air);
		close = sun->direction[0] * air[0] + sun->direction[1] * air[1] + sun->direction[2] * air[2];
		if (close > nearest)
		{
			nearest = close;
			best = sun;
		}
	}
	return best;
}

static unsigned long flare_color(unsigned long color, float strength)
{
	unsigned long result = 0xFF000000UL;
	int shift;

	strength = strength < 0.0f ? 0.0f : strength > 1.0f ? 1.0f : strength;
	for (shift = 0; shift < 24; shift += 8)
		result |= (unsigned long)((float)(color >> shift & 255UL) * strength + 0.5f) << shift;
	return result;
}

/* a sprite round a place on the screen (-1 to 1), its radius in degrees */
static void flare_draw(struct xr_texture *texture, float x, float y, float degrees, unsigned long color)
{
	const struct xr_viewport *viewport = xr_viewport();
	const float middle_x = (float)viewport->left + (float)(viewport->right - viewport->left) * 0.5f * (1.0f + x);
	const float middle_y = (float)viewport->top + (float)(viewport->bottom - viewport->top) * 0.5f * (1.0f - y);
	const float across = degrees * flare.pixels_x, up = degrees * flare.pixels_y;
	struct xr_2d_state state;

	if (!(color & 0xFFFFFFUL) || middle_x + across <= (float)viewport->left || middle_x - across >= (float)viewport->right ||
		middle_y + up <= (float)viewport->top || middle_y - up >= (float)viewport->bottom)
		return;
	xr_2d_state_default(&state);
	state.space = XR_SPACE_PIXELS;
	state.blend = XR_BLEND_ADDITIVE;
	state.texture = texture;
	xr_2d_rectangle(&state, middle_x - across, middle_y - up, middle_x + across, middle_y + up, 0.0f, 0.0f, 1.0f, 1.0f, color);
	game.frame_draws++;
}

/* the disc's square at the far plane, its pixels that nothing stands before counted into a slot of the report page */
static void flare_count(const float corners[4], unsigned long slot)
{
	float constants[XR_2D_CONSTANT_COUNT][4];
	unsigned long *p;
	int index;

	memset(constants, 0, sizeof(constants));
	constants[XR_2D_CONSTANT_POSITION_SCALE][0] = constants[XR_2D_CONSTANT_POSITION_SCALE][1] = 1.0f;
	constants[XR_2D_CONSTANT_POSITION_SCALE][3] = 1.0f;
	constants[XR_2D_CONSTANT_POSITION_OFFSET][0] = constants[XR_2D_CONSTANT_POSITION_OFFSET][1] = 0.03125f;
	constants[XR_2D_CONSTANT_POSITION_OFFSET][2] = FLARE_FAR_DEPTH;
	xr_state_program(XR_PROGRAM_2D);
	xr_state_constants(0, constants[0], XR_2D_CONSTANT_COUNT);
	xr_state_depth(XR_DEPTH_READ);
	xr_state_cull(XR_CULL_NONE);
	xr_state_alpha_test(-1);
	xr_state_blend(XR_BLEND_ADDITIVE);
	xr_state_texture(0, NULL, 0, 0, 0);
	xr_state_texture(1, NULL, 0, 0, 0);
	xr_state_combine(XR_COMBINE_MODULATE, 0);
	xr_state_fog(XR_FOG_NONE, 0);
	xr_state_immediate_vertices();
	p = xr_push_begin(6 + 4 * 7 + 6);
	*p++ = XR_METHOD(2, FLARE_CLEAR_REPORT);
	*p++ = 1;
	*p++ = 1;
	p = xr_push1(p, NV097_SET_BEGIN_END, XR_QUADS);
	for (index = 0; index < 4; index++, p += 7)
	{
		union { float value; unsigned long word; } x, y;

		x.value = corners[index == 1 || index == 2 ? 2 : 0];
		y.value = corners[index >= 2 ? 3 : 1];
		p[0] = XR_METHOD(1, NV097_SET_VERTEX_DATA4UB + XR_SLOT_DIFFUSE * 4);
		p[1] = 0;
		p[2] = XR_METHOD(4, NV097_SET_VERTEX4F);
		p[3] = x.word;
		p[4] = y.word;
		p[5] = 0;
		p[6] = 0x3f800000UL;
	}
	p = xr_push1(p, NV097_SET_BEGIN_END, 0);
	*p++ = XR_METHOD(2, FLARE_COUNT_ENABLE);
	*p++ = 0;
	*p++ = slot * sizeof(struct flare_report) | 0x01000000UL;
	xr_push_end(p);
}

void xr_game_sky_sun(void)
{
	const struct xr_viewport *viewport = xr_viewport();
	const struct level_sun *sun;
	float ahead, across, up, through;
	int axis;

	flare.sun = NULL;
	if (!xr_in_frame() || !sky_camera.set || !flare_ready())
		return;
	if (flare.frame != xr_frame_count())
	{
		flare.frame = xr_frame_count();
		flare.view = 0;
	}
	else
		flare.view++;
	sun = flare_level_sun();
	if (flare.logged != sky_map_changes + 1)
	{
		flare.logged = sky_map_changes + 1;
		if (sun)
			xr_log("the sun of %s: toward (%d %d %d), colour %06lx", sun->map, (int)(sun->direction[0] * 1000.0f),
				(int)(sun->direction[1] * 1000.0f), (int)(sun->direction[2] * 1000.0f), sun->color);
		else
			xr_log("no sun in this sky (its gradient %08lx)", sky_object_colors);
	}
	if (!sun || viewport->right <= viewport->left || viewport->bottom <= viewport->top)
		return;
	ahead = across = up = 0.0f;
	for (axis = 0; axis < 3; axis++)
	{
		ahead += sun->direction[axis] * sky_camera.forward[axis];
		across += sun->direction[axis] * sky_camera.right[axis];
		up += sun->direction[axis] * sky_camera.up[axis];
	}
	if (ahead < 0.2f)
		return;
	flare.x = across / (ahead * sky_camera.tan_x);
	flare.y = up / (ahead * sky_camera.tan_y);
	flare.pixels_x = (float)(viewport->right - viewport->left) * 0.5f * 0.0174532925f / sky_camera.tan_x;
	flare.pixels_y = (float)(viewport->bottom - viewport->top) * 0.5f * 0.0174532925f / sky_camera.tan_y;
	if (flare.x < -2.0f || flare.x > 2.0f || flare.y < -2.0f || flare.y > 2.0f)
		return;
	flare.sun = sun;
	/* (what the air takes from it: it shines through more of it than the sky does) */
	through = 0.45f + 0.55f * (xr_fog_active() ? xr_fog_sky_through(sun->direction) : 1.0f);
	flare_draw(flare.glow, flare.x, flare.y, 15.0f, flare_color(sun->color, sun->glow * through));
	if (sun->rays > 0.0f)
		flare_draw(flare.rays, flare.x, flare.y, 17.0f, flare_color(sun->color, sun->rays * through));
	flare_draw(flare.disc, flare.x, flare.y, sun->disc * 4.0f, flare_color(sun->color, through));
}

/* (build 110) what falls burning thousands of units away (xr_trails.h: the head of its trail) shines far over white on the
Xbox 360, with a glow round it: here a white-hot point and that glow */
void xr_game_far_fire(const float *place)
{
	const struct xr_viewport *viewport = xr_viewport();
	const float *eye = xr_view_eye();
	float way[3], ahead = 0.0f, across = 0.0f, up = 0.0f, distance, size;
	int axis;

	if (!xr_in_frame() || !sky_camera.set || !flare_ready() || viewport->right <= viewport->left || viewport->bottom <= viewport->top)
		return;
	for (axis = 0; axis < 3; axis++)
	{
		way[axis] = place[axis] - eye[axis];
		ahead += way[axis] * sky_camera.forward[axis];
		across += way[axis] * sky_camera.right[axis];
		up += way[axis] * sky_camera.up[axis];
	}
	distance = (float)sqrt((double)(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]));
	if (distance < 900.0f || ahead < 0.2f * distance)
		return;
	size = 1500.0f / distance;
	size = size > 1.6f ? 1.6f : size < 0.5f ? 0.5f : size;
	flare.pixels_x = (float)(viewport->right - viewport->left) * 0.5f * 0.0174532925f / sky_camera.tan_x;
	flare.pixels_y = (float)(viewport->bottom - viewport->top) * 0.5f * 0.0174532925f / sky_camera.tan_y;
	across /= ahead * sky_camera.tan_x;
	up /= ahead * sky_camera.tan_y;
	if (port_xbox_getenv("HALO3_XBOX_STRIPS_DEBUG"))
	{
		static int told;

		if (told++ < 80)
			xr_log("a far fire %ld units away at %ld %ld/100, a degree is %ld/100 pixels", (long)distance, (long)(across * 100.0f), (long)(up * 100.0f),
				(long)(flare.pixels_x * 100.0f));
	}
	flare_draw(flare.glow, across, up, 3.4f * size, 0xFF9A3C10UL);
	flare_draw(flare.glow, across, up, 1.1f * size, 0xFFFF8A38UL);
	flare_draw(flare.disc, across, up, 0.55f * size, 0xFFFFF0D0UL);
}

void xr_game_sun_flare(void)
{
	/* the ghosts: how far along the way from the sun through the picture's middle (1 there), radius (degrees), strength */
	static const struct { float place, size, strength; unsigned long color; int soft; } ghosts[] =
	{
		{ 0.45f, 1.6f, 0.10f, 0xFFD8A0UL, 0 },
		{ 0.70f, 0.9f, 0.14f, 0xA8FFD0UL, 1 },
		{ 1.30f, 2.6f, 0.09f, 0x9CC8FFUL, 0 },
		{ 1.55f, 1.2f, 0.12f, 0xFFB890UL, 1 },
		{ 1.85f, 4.6f, 0.07f, 0xB0A8FFUL, 0 },
		{ 2.30f, 7.5f, 0.05f, 0x90E0FFUL, 0 },
	};
	const struct xr_viewport *viewport = xr_viewport();
	const struct level_sun *sun = flare.sun;
	const volatile struct flare_report *reports = (const volatile struct flare_report *)nx_gpu_reports();
	float corners[4], pixels, whole, middle_x, middle_y, side_x, side_y, strength, centre;
	unsigned long slot, index;
	int view = flare.view, step;

	flare.sun = NULL;
	if (!sun || flare.mode != 1 || !xr_in_frame() || !reports || view >= FLARE_VIEWS)
		return;
	if (flare.views[view].sun != sun || xr_frame_count() - flare.views[view].used_frame > 4)
	{
		/* (another sky, or it comes into view: unseen until counted) */
		flare.views[view].sun = sun;
		flare.views[view].seen = flare.views[view].target = 0.0f;
		for (step = 0; step < FLARE_SLOTS; step++)
			flare.views[view].asked[step] = 0.0f;
	}
	flare.views[view].used_frame = xr_frame_count();
	/* the answers that have come, the oldest first */
	for (step = 0; step < FLARE_SLOTS; step++)
	{
		const int at = (flare.views[view].next + step) % FLARE_SLOTS;
		const volatile struct flare_report *report = &reports[view * FLARE_SLOTS + at];

		if (flare.views[view].asked[at] <= 0.0f || report->status == 0xFFFFFFFFUL)
			continue;
		flare.views[view].target = (float)report->pixels / flare.views[view].asked[at];
		if (flare.views[view].target > 1.0f)
			flare.views[view].target = 1.0f;
		flare.views[view].asked[at] = 0.0f;
	}
	flare.views[view].seen += (flare.views[view].target - flare.views[view].seen) * 0.35f;

	/* this frame's question: the part of the disc's square that is on the screen */
	middle_x = (float)viewport->left + (float)(viewport->right - viewport->left) * 0.5f * (1.0f + flare.x);
	middle_y = (float)viewport->top + (float)(viewport->bottom - viewport->top) * 0.5f * (1.0f - flare.y);
	side_x = sun->disc * flare.pixels_x;
	side_y = sun->disc * flare.pixels_y;
	side_x = side_x < 4.0f ? 4.0f : side_x > 40.0f ? 40.0f : side_x;
	side_y = side_y < 4.0f ? 4.0f : side_y > 40.0f ? 40.0f : side_y;
	whole = 4.0f * side_x * side_y;
	corners[0] = middle_x - side_x < (float)viewport->left ? (float)viewport->left : middle_x - side_x;
	corners[1] = middle_y - side_y < (float)viewport->top ? (float)viewport->top : middle_y - side_y;
	corners[2] = middle_x + side_x > (float)viewport->right ? (float)viewport->right : middle_x + side_x;
	corners[3] = middle_y + side_y > (float)viewport->bottom ? (float)viewport->bottom : middle_y + side_y;
	for (index = 0; index < 4; index++)
		corners[index] = (float)(long)(corners[index] + 0.5f);
	pixels = corners[2] > corners[0] && corners[3] > corners[1] ? (corners[2] - corners[0]) * (corners[3] - corners[1]) : 0.0f;
	step = flare.views[view].next;
	slot = (unsigned long)(view * FLARE_SLOTS + step);
	if (pixels < 8.0f)
		flare.views[view].target = 0.0f;
	else if (flare.views[view].asked[step] <= 0.0f)
	{
		((volatile struct flare_report *)reports)[slot].status = 0xFFFFFFFFUL;
		flare_count(corners, slot);
		flare.views[view].asked[step] = whole;
		flare.views[view].next = (step + 1) % FLARE_SLOTS;
	}
	if (flare.views[view].seen < 0.02f)
		return;
	/* the flare is strongest with the sun near the middle of the picture */
	centre = xr_sqrtf((flare.x * flare.x + flare.y * flare.y));
	strength = flare.views[view].seen * sun->flare * (centre < 1.3f ? 1.0f - 0.45f * centre : 0.415f);
	flare_draw(flare.glow, flare.x, flare.y, 24.0f, flare_color(sun->color, 0.30f * strength));
	for (index = 0; index < sizeof(ghosts) / sizeof(ghosts[0]); index++)
		flare_draw(ghosts[index].soft ? flare.glow : flare.ghost, flare.x * (1.0f - ghosts[index].place),
			flare.y * (1.0f - ghosts[index].place), ghosts[index].size, flare_color(ghosts[index].color, ghosts[index].strength * strength));
}
