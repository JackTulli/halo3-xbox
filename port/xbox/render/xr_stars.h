/*
XR_STARS.H

(after build 108) The opening's night. Included by xr_game.c.

The night's sky is thirty steps of the display from black to the horizon, a band of ten to twenty rows each, and the
opening's exposure doubled the finished picture, bands and all; its stars were a texel of a picture 2048 wide round the
whole horizon, a grey smudge three pixels long. Here:

  sky_smooth_begin   a dark sky's gradient is drawn several times too bright, a pattern of less than one step added, and
                     brought back down where it is rounded, so that neighbouring pixels share a step between them (any
                     level's sky that is dark enough);
  sky_stars          stars as points of light at fixed places of the sky, more of them along the Milky Way, behind the
                     sky model's own picture (its hills and clouds stand before them).

HALO3_XBOX_STARS=0 leaves the stars out, HALO3_XBOX_SKY_SMOOTH=0 the pattern.
*/

#define NIGHT_COLORS SKY_PAIR(0x000000UL, 0x14131AUL)   /* recipes.py, _SKY_DOMES */
#define SMOOTH_SIDE 8UL
#define STARS 1700
#define STARS_IN_BAND 700                               /* of them along the Milky Way, the faint ones first */
#define STARS_AT_ONCE 24

/* whether the sky in view is the opening's night (xr_game_sky_object_colors comes before anything of a view is drawn) */
static int sky_is_night(void)
{
	return sky_object_colors == NIGHT_COLORS && sky_dome_now && !strcmp(sky_dome_now->map, "005_intro");
}

/* how many times too bright a gradient up to this colour can be drawn; 0: it is too bright for the pattern, or there is none */
static unsigned long sky_smooth_begin(struct xr_2d_state *state, unsigned long brightest)
{
	/* stage 0: R0 = V0 + T0 * C0; 1: R0 = R0 * C1 */
	static const unsigned long stages[2][4] =
	{
		{ 0x04200801UL, 0x30300000UL, 0x00000C00UL, 0x000000C0UL },
		{ 0x0C020000UL, 0x30300000UL, 0x000000C0UL, 0x000000C0UL },
	};
	static struct xr_texture *pattern;
	static int state_of = -1;
	static unsigned long texels[SMOOTH_SIDE * SMOOTH_SIDE];
	unsigned long times, channel, largest = 0, x, y;

	if (state_of < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_SKY_SMOOTH");

		state_of = !(text && text[0] == '0');
		pattern = state_of ? xr_texture_create(SMOOTH_SIDE, SMOOTH_SIDE, 1, XR_FORMAT_A8R8G8B8) : NULL;
		for (y = 0; pattern && y < SMOOTH_SIDE; y++)
		{
			for (x = 0; x < SMOOTH_SIDE; x++)
			{
				unsigned long *const texel = &texels[y * SMOOTH_SIDE + x];

				*texel = 0xFF000000UL;
				for (channel = 0; channel < 3; channel++)
				{
					/* (Bayer's order of 64 steps, each channel's elsewhere in it) */
					const unsigned long a = x + channel * 3, b = (y + channel * 5) ^ a;
					const unsigned long step = (b & 1UL) << 5 | (a & 1UL) << 4 | (b & 2UL) << 2 | (a & 2UL) << 1 | (b & 4UL) >> 1 |
						(a & 4UL) >> 2;

					*texel |= (step * 4 + 2) << (8 * channel);
				}
			}
		}
		if (pattern)
			xr_texture_write(pattern, 0, texels, SMOOTH_SIDE * 4);
	}
	if (!pattern)
		return 0;
	for (channel = 0; channel < 3; channel++)
		largest = (brightest >> (8 * channel) & 255UL) > largest ? brightest >> (8 * channel) & 255UL : largest;
	times = 240UL / (largest + 1);
	if (times < 2)
		return 0;
	times = times > 8 ? 8 : times;
	state->texture = pattern;
	state->filter = XR_FILTER_POINT;
	state->address_u = state->address_v = XR_ADDRESS_WRAP;
	state->combine = XR_COMBINE_AS_SET;
	xr_state_combiners(0xA40UL, 2, stages, 0x0000000CUL, 0x00001C80UL);
	xr_state_combiner_factors(times * 0x010101UL | 0xFF000000UL, (255UL / times) * 0x010101UL | 0xFF000000UL);
	return times;
}

static unsigned long sky_smooth_color(unsigned long color, unsigned long times)
{
	unsigned long result = 0xFF000000UL, channel;

	for (channel = 0; channel < 24; channel += 8)
	{
		const unsigned long value = (color >> channel & 255UL) * times;

		result |= (value > 255UL ? 255UL : value) << channel;
	}
	return result;
}

/* ---------- the stars */

static struct
{
	int tried;
	struct xr_texture *point;
	float (*way)[3];
	unsigned char (*look)[4];    /* red, green, blue, size in eighths of a pixel */
} stars;

static float stars_random(unsigned long *seed)
{
	*seed = *seed * 1664525UL + 1013904223UL;
	return (float)(*seed >> 8 & 0xFFFFUL) / 65536.0f;
}

static int stars_ready(void)
{
	/* the Milky Way's pole */
	static const float pole[3] = { 0.62f, -0.35f, 0.70f };
	const char *text;
	unsigned long seed = 117UL, star;

	if (stars.tried)
		return stars.point != NULL;
	stars.tried = 1;
	text = port_xbox_getenv("HALO3_XBOX_STARS");
	if (text && text[0] == '0')
		return 0;
	stars.way = (float (*)[3])malloc(STARS * sizeof(*stars.way));
	stars.look = (unsigned char (*)[4])malloc(STARS * sizeof(*stars.look));
	if (stars.way && stars.look)
		stars.point = flare_sprite(1);
	if (!stars.point)
	{
		free(stars.way);
		free(stars.look);
		xr_log("the stars: no memory for them");
		return 0;
	}
	for (star = 0; star < STARS; star++)
	{
		float *way = stars.way[star], length, bright, warm;
		int axis;

		/* (a place on the ball, from the cube; the lower half's are turned up) */
		do
		{
			for (axis = 0; axis < 3; axis++)
				way[axis] = 2.0f * stars_random(&seed) - 1.0f;
			length = way[0] * way[0] + way[1] * way[1] + way[2] * way[2];
		} while (length > 1.0f || length < 0.05f);
		if (star < STARS_IN_BAND)
		{
			const float off = (way[0] * pole[0] + way[1] * pole[1] + way[2] * pole[2]) * 0.86f;

			for (axis = 0; axis < 3; axis++)
				way[axis] -= off * pole[axis];
		}
		length = xr_sqrtf((way[0] * way[0] + way[1] * way[1] + way[2] * way[2]));
		for (axis = 0; axis < 3; axis++)
			way[axis] /= length;
		if (way[2] < 0.0f)
			way[2] = -way[2];
		/* most are faint, one in thirty bright */
		bright = stars_random(&seed);
		bright *= bright;
		bright *= bright * bright;
		bright = star < STARS_IN_BAND ? 0.20f + 0.35f * bright : 0.32f + 0.68f * bright;
		warm = stars_random(&seed);
		stars.look[star][0] = (unsigned char)(255.0f * bright * (warm > 0.8f ? 1.0f : 0.80f + 0.15f * warm));
		stars.look[star][1] = (unsigned char)(255.0f * bright * (warm > 0.8f ? 0.86f : 0.90f));
		stars.look[star][2] = (unsigned char)(255.0f * bright * (warm > 0.8f ? 0.70f : 1.0f));
		stars.look[star][3] = (unsigned char)(8.0f * (1.35f + 1.5f * bright) + 0.5f);
	}
	xr_log("the stars: %d of them", STARS);
	return 1;
}

static void sky_stars(void)
{
	const struct xr_viewport *viewport = xr_viewport();
	const float half_width = (float)(viewport->right - viewport->left) * 0.5f, half_height = (float)(viewport->bottom - viewport->top) * 0.5f;
	const float middle_x = (float)viewport->left + half_width, middle_y = (float)viewport->top + half_height;
	/* (sizes are 480 lines' ) */
	const float size = half_height > 300.0f ? half_height * (1.0f / 240.0f) : 1.0f;
	struct xr_screen_vertex corners[4 * STARS_AT_ONCE];
	struct xr_2d_state state;
	unsigned long star, count = 0;

	if (!sky_is_night() || !sky_camera.set || !stars_ready())
		return;
	xr_2d_state_default(&state);
	state.space = XR_SPACE_PIXELS;
	state.blend = XR_BLEND_ADDITIVE;
	state.texture = stars.point;
	for (star = 0; star < STARS; star++)
	{
		const float *way = stars.way[star];
		const float ahead = way[0] * sky_camera.forward[0] + way[1] * sky_camera.forward[1] + way[2] * sky_camera.forward[2];
		float across, up, x, y, side, through;
		unsigned long color = 0xFF000000UL;
		int channel;

		if (ahead < 0.3f)
			continue;
		across = way[0] * sky_camera.right[0] + way[1] * sky_camera.right[1] + way[2] * sky_camera.right[2];
		if (across > ahead * sky_camera.tan_x || across < -ahead * sky_camera.tan_x)
			continue;
		up = way[0] * sky_camera.up[0] + way[1] * sky_camera.up[1] + way[2] * sky_camera.up[2];
		if (up > ahead * sky_camera.tan_y || up < -ahead * sky_camera.tan_y)
			continue;
		/* (the air takes those near the horizon, where mountains and clouds stand too, which let light through) */
		through = way[2] > 0.42f ? 1.0f : (way[2] - 0.13f) * (1.0f / 0.29f);
		if (through < 0.08f)
			continue;
		for (channel = 0; channel < 3; channel++)
			color |= (unsigned long)((float)stars.look[star][channel] * through) << (16 - 8 * channel);
		x = middle_x + half_width * across / (ahead * sky_camera.tan_x);
		y = middle_y - half_height * up / (ahead * sky_camera.tan_y);
		side = (float)stars.look[star][3] * 0.125f * size;
		for (channel = 0; channel < 4; channel++)
		{
			struct xr_screen_vertex *corner = &corners[4 * count + channel];

			corner->u = channel == 1 || channel == 2 ? 1.0f : 0.0f;
			corner->v = channel >= 2 ? 1.0f : 0.0f;
			corner->x = x + (2.0f * corner->u - 1.0f) * side;
			corner->y = y + (2.0f * corner->v - 1.0f) * side;
			corner->color = color;
		}
		if (++count == STARS_AT_ONCE)
		{
			xr_2d_draw(&state, XR_QUADS, corners, 4 * count);
			game.frame_draws++;
			count = 0;
		}
	}
	if (count)
	{
		xr_2d_draw(&state, XR_QUADS, corners, 4 * count);
		game.frame_draws++;
	}
}
