/* xr_grade.h (build 110): the cutscenes' shots, graded one by one. The Xbox 360 drew into a picture of far more steps and
brought it to the screen through a film's curve: its shadows are deep and its shots have colours of their own. The picture
here is the display's already, so each shot is brought to the original's with one line a channel: (the frame less a floor)
times a gain, two blended rectangles over the view at most. The numbers (xr_grades.h) are fitted to the original's measured
levels, shot by shot; a shot without numbers is left as it is. A dark shot's lights are turned down themselves first (light; air: the
haze's glow), so nothing of it is cut off at white. HALO3_XBOX_GRADES=0: none. */
struct xr_grade { unsigned short level, scene, shot; unsigned char light, air, people, floor[3], gain[3], hue[3], sky; };   /* light, air, people, gain, hue (of the people's light), sky (0: one): 64 is one */
static const struct xr_grade grades[] =
{
#include "xr_grades.h"
	{ 0xFFFF, 0, 0, 64, 64, 64, { 0, 0, 0 }, { 64, 64, 64 }, { 64, 64, 64 } }
};
static struct
{
	long scene, shot;
	const struct xr_grade *now;
	struct xr_grade test;
} grading = { -1, -1, 0 };

/* the cutscene's scene (its tag's index) and shot that plays; -1: none */
void xr_game_set_shot(long scene, long shot)
{
	static long enabled = -1;
	long level = 0, index;

	if (scene == grading.scene && shot == grading.shot)
		return;
	grading.scene = scene;
	sky_scene_now = scene;
	sky_shot_now = shot;
	grading.shot = shot;
	xr_grade_shot_changes++;
	grading.now = 0;
	shot_light = shot_air = shot_people = shot_now = shot_sky = 1.0f;
	shot_hue[0] = shot_hue[1] = shot_hue[2] = 1.0f;
	if (enabled < 0)
	{
		const char *text = getenv("HALO3_XBOX_GRADES");

		enabled = !(text && text[0] == '0');
	}
	if (scene == -1 || !enabled || !sky_dome_now || !sky_dome_now->map)
		return;
	for (index = 0; index < 3 && sky_dome_now->map[index] >= '0' && sky_dome_now->map[index] <= '9'; index++)
		level = level * 10 + sky_dome_now->map[index] - '0';
	for (index = 0; index < (long)(sizeof(grades) / sizeof(grades[0])) - 1; index++)
		if (grades[index].level == level && grades[index].scene == (unsigned short)(scene & 0xFFFF) && grades[index].shot == shot)
		{
			grading.now = &grades[index];
			shot_light = (float)grades[index].light / 64.0f;
			shot_air = (float)grades[index].air / 64.0f;
			shot_people = (float)grades[index].people / 64.0f;
			shot_hue[0] = (float)grades[index].hue[0] / 64.0f;
			shot_hue[1] = (float)grades[index].hue[1] / 64.0f;
			shot_hue[2] = (float)grades[index].hue[2] / 64.0f;
			shot_sky = grades[index].sky ? (float)grades[index].sky / 64.0f : 1.0f;
			break;
		}
	screen_dark = level == 120 || level == 30;     /* (Lord Hood in the Pelican's monitor) */
	screen_tint[0] = level == 30 ? 160 : screen_dark ? 175 : 150;
	screen_tint[1] = level == 30 ? 222 : screen_dark ? 240 : 182;
	screen_tint[2] = screen_dark ? 250 : 240;
	xr_log("grade: level %ld, scene %lx, shot %ld: %s", level, scene & 0xFFFF, shot, grading.now ? "its own" : "none");
}

/* the shot's share of the sky, over what of it was drawn, before anything else is (a test's picture: the sky in blue) */
void xr_game_sky_share(void)
{
	const struct xr_viewport *viewport = xr_viewport();
	const int marked = xbox_probe('m');
	const float share = shot_sky > 1.0f ? 0.5f * shot_sky : shot_sky;
	struct xr_2d_state state;
	unsigned long part;

	if (!xr_in_frame() || screen_camera.drawing || (shot_sky == 1.0f && !marked))
		return;
	part = (unsigned long)((share > 1.0f ? 1.0f : share) * 255.0f + 0.5f);
	xr_2d_state_default(&state);
	state.space = XR_SPACE_PIXELS;
	state.blend = marked ? XR_BLEND_OPAQUE : shot_sky > 1.0f ? XR_BLEND_DOUBLE_MULTIPLY : XR_BLEND_MULTIPLY;
	xr_2d_rectangle(&state, (float)viewport->left, (float)viewport->top, (float)viewport->right, (float)viewport->bottom,
		0.0f, 0.0f, 1.0f, 1.0f, marked ? 0xFF0000FFUL : 0xFF000000UL | part << 16 | part << 8 | part);
}

/* the grade's floor off the frame; its gain is given back, for the caller's own rectangle. 0: no grade */
static int grade_floor(float gain[3])
{
	const struct xr_viewport *viewport = xr_viewport();
	const struct xr_grade *grade = grading.now;
	struct xr_2d_state state;
	int channel;

	if (!grade || xbox_probe('m'))
		return 0;
	for (channel = 0; channel < 3; channel++)
		gain[channel] = (float)grade->gain[channel] / 64.0f;
	if (grade->floor[0] | grade->floor[1] | grade->floor[2])
	{
		xr_2d_state_default(&state);
		state.space = XR_SPACE_PIXELS;
		state.blend = XR_BLEND_SUBTRACT;
		xr_2d_rectangle(&state, (float)viewport->left, (float)viewport->top, (float)viewport->right, (float)viewport->bottom,
			0.0f, 0.0f, 1.0f, 1.0f, 0xFF000000UL | ((unsigned long)grade->floor[0] << 16) | ((unsigned long)grade->floor[1] << 8) |
			grade->floor[2]);
	}
	return 1;
}

/* how bright a light volume (its tag) is drawn: the cutscenes were exposed for their lamps, so half there; and the light
Cortana stands on in Floodgate's (cortana_beacon\\fx\\beacon_on) hides nothing of her */
float xr_game_volume_share(unsigned long tag)
{
	if (grading.scene == -1)
		return 1.0f;
	if (sky_dome_now && sky_dome_now->map)
	{
		/* (and the one behind her in the Pelican that leaves High Charity: emitter_on) */
		if ((tag & 0xFFFFUL) == 0xA20UL && sky_dome_now->map[0] == '0' && sky_dome_now->map[1] == '5')
			return 0.1f;
		if ((tag & 0xFFFFUL) == 0x1EE3UL && sky_dome_now->map[0] == '1' && sky_dome_now->map[1] == '1')
			return 0.05f;
	}
	return 0.5f;
}

/* the glow round what is bright (xr_ao.h), in cutscenes: over their graded picture. HALO3_XBOX_BLOOM=mode,level,strength: 0 none, 1 in
cutscenes, 2 always; what is darker than the level (of 255) does not glow; how much of it is added (of 255) */
void xr_game_bloom(void)
{
	static int mode = -1;
	static unsigned long level = 140, strength = 120;

	if (mode < 0)
	{
		const char *text = getenv("HALO3_XBOX_BLOOM");
		char *end;

		mode = text && *text ? (int)strtoul(text, &end, 10) : 1;
		if (text && *text && *end == ',')
			level = strtoul(end + 1, &end, 10) & 255UL;
		if (text && *text && *end == ',')
			strength = strtoul(end + 1, &end, 10) & 255UL;
	}
	if ((mode == 2 || (mode == 1 && grading.scene != -1)) && !xbox_probe('m'))
		xr_bloom_draw(level * 0x010101UL, strength * 0x010101UL);
}
