/* xr_moods.h (build 110): the skies' moods. The painted sky picture (h3x_skybake.py) is in the sky model's own colours; the
Xbox 360 brought it to the screen through the level's exposure and colour filter. So a sky has a tint for that picture, and a
broad glow round its sun: how much of the glow's colour stands over the gradient there and how the picture's clouds turn to it.
HALO3_XBOX_SKY_MOOD=red,green,blue,RRGGBB,degrees,strength: one in place of the table's, for fitting. */
struct sky_mood
{
	const char *map;
	unsigned long colors;                /* the sky object's gradient it belongs to; 0: any */
	float picture[3];                    /* the picture times this (at most 2) */
	unsigned long glow;                  /* the glow's colour, how wide (degrees) and how strong */
	float degrees, strength;
	unsigned short scenes[2];            /* only in the cutscene of these scenes (their tags' indices); 0: always */
	unsigned long zenith, horizon;       /* that cutscene's own gradient (0: the level's) */
	float air[4];                        /* and its air: a channel's light, how dense (0: the level's) */
	float clouds;                        /* how much of the picture is seen (0: all) */
	float smoke;                         /* how bright smoke without a light of its own is (0: as it is) */
	float way[3];                        /* the way to the glow (0: the level's sun; the first is 2: a place on the screen,
	                                        across and up from its middle, one at the edges) */
	unsigned char shots[2];              /* in these shots alone: the first and the last, counted from 1 (0: all) */
};
/* the scene of the cutscene that plays (xr_grade.h; -1: none) */
static long sky_scene_now = -1, sky_shot_now;
/* the shot's own share of the lights and of the air's glow (xr_grade.h) */
static float shot_light = 1.0f, shot_air = 1.0f;
/* (and of the lights on those the cutscene lights itself; and the one that goes for the thing being drawn) */
static float shot_people = 1.0f, shot_now = 1.0f, shot_hue[3] = { 1.0f, 1.0f, 1.0f };
/* and the sky's (xr_game_sky_share) */
static float shot_sky = 1.0f;
static const struct sky_mood sky_moods[] =
{
	{ "030_outskirts", 0, { 1.30f, 1.25f, 1.35f }, 0xFFF4E4UL, 50.0f, 0.50f, { 0x1C9E, 0x1C9E }, 0x4C84C8UL, 0xCCC8CCUL, { 1.0f, 1.18f, 1.45f, 0.35f }, 0.8f },
	{ "030_outskirts", 0, { 1.20f, 1.15f, 1.20f }, 0xFFEED0UL, 50.0f, 0.50f, { 0x1F2F, 0x1F2F }, 0x7C98BCUL, 0xD4C4A8UL, { 1.10f, 1.10f, 1.05f, 0.35f }, 0.8f },
	/* (the jungle's mist round the marines) */
	{ "005_intro", 0, { 1.0f, 1.0f, 1.0f }, 0, 0.0f, 0.0f, { 0x0C5F, 0x10AD }, 0, 0, { 0.52f, 0.60f, 0.78f, 6.0f }, 0.0f, 0.30f },
	/* (the fleet over the crater and its towers, far off in the violet air) */
	{ "040_voi", 0, { 0.52f, 0.50f, 0.68f }, 0xF4DAD4UL, 55.0f, 0.80f, { 0x38A1, 0x392B }, 0x1E2240UL, 0x6A6880UL, { 1.0f, 0.95f, 1.32f, 0.55f }, 0.32f },
	/* (and once the portal stands open: the day comes back, violet) */
	{ "040_voi", 0, { 0.62f, 0.57f, 0.72f }, 0xF8DECCUL, 45.0f, 0.12f, { 0x397D, 0x397D }, 0x3C3A54UL, 0x847C94UL, { 0.95f, 0.90f, 1.10f, 0.20f }, 1.0f },
	{ "040_voi", 0, { 0.62f, 0.57f, 0.72f }, 0xF8DECCUL, 45.0f, 0.12f, { 0x395F, 0x395F }, 0x3C3A54UL, 0x847C94UL, { 0.95f, 0.90f, 1.10f, 0.20f }, 1.0f, 0.0f,
		{ 0.0f, 0.0f, 0.0f }, { 3, 3 } },
	{ "040_voi", 0, { 0.52f, 0.50f, 0.68f }, 0xF8D4B0UL, 55.0f, 0.62f, { 0x386C, 0x397D }, 0x1A1C38UL, 0x5A5680UL, { 0.72f, 0.67f, 0.95f, 0.10f }, 0.42f },
	{ "010_jungle", 0, { 1.0f, 1.0f, 0.98f }, 0, 0.0f, 0.0f, { 0x19EF, 0x19EF }, 0x7C8AA6UL, 0xACACB2UL, { 0.0f, 0.0f, 0.0f, 0.0f }, 0.7f },
	{ "010_jungle", 0, { 0.94f, 0.96f, 0.96f }, 0, 0.0f, 0.0f, { 0x184A, 0x184A }, 0x808EACUL, 0xBCBEC6UL, { 0.0f, 0.0f, 0.0f, 0.0f }, 0.7f },
	{ "010_jungle", 0, { 1.0f, 0.93f, 0.82f }, 0, 0.0f, 0.0f, { 0x183A, 0x1A13 }, 0x7C86A0UL, 0xBCB6B8UL, { 0.0f, 0.0f, 0.0f, 0.0f }, 0.7f },
	/* (space over the Ark: no air, and the painted nebula is only a breath of violet) */
	{ "070_waste", 0, { 0.12f, 0.14f, 0.55f }, 0, 0.0f, 0.0f, { 0x3836, 0x3836 }, 0x0C0A30UL, 0x16125AUL, { 0.20f, 0.14f, 0.45f, 0.02f }, 0.22f },
	/* (from the cockpit: the Ark's bright edge ahead) */
	{ "070_waste", 0, { 0.40f, 0.38f, 0.90f }, 0xE0F0FFUL, 42.0f, 1.0f, { 0x38A4, 0x38A4 }, 0x0C0A30UL, 0x16124AUL, { 0.20f, 0.14f, 0.45f, 0.02f }, 0.35f, 0.0f,
		{ 2.0f, 0.62f, -0.78f } },
	/* (over its clouds and its snow, the camera turning down to them; then level with them) */
	{ "070_waste", 0, { 0.50f, 0.42f, 0.80f }, 0, 0.0f, 0.0f, { 0x38BA, 0x38BA }, 0x0C0A26UL, 0xB4BCCCUL, { 0.20f, 0.14f, 0.45f, 0.02f }, 0.30f },
	{ "070_waste", 0, { 0.66f, 0.64f, 0.66f }, 0, 0.0f, 0.0f, { 0x38E3, 0x38E3 }, 0x141C66UL, 0xD0C8C4UL, { 0.20f, 0.14f, 0.45f, 0.02f }, 1.0f },
	{ "070_waste", 0, { 0.50f, 0.42f, 0.80f }, 0, 0.0f, 0.0f, { 0x3837, 0x38E2 }, 0x0A0726UL, 0x180E44UL, { 0.20f, 0.14f, 0.45f, 0.02f }, 0.35f },
	/* (the Pelicans over the Ark's sea: a clear blue day) */
	{ "070_waste", 0, { 0.62f, 0.76f, 1.05f }, 0, 0.0f, 0.0f, { 0x3921, 0x3921 }, 0x3C6CC0UL, 0xB4C4E0UL, { 0.50f, 0.62f, 0.85f, 0.10f }, 0.6f },
	/* (the nebula behind the Pelican on its way to the new ring) */
	{ "120_halo", 0, { 0.50f, 0.24f, 0.58f }, 0, 0.0f, 0.0f, { 0x1C7B, 0x1C7B }, 0x240830UL, 0x46164EUL, { 0.40f, 0.20f, 0.45f, 0.05f }, 0.8f, 0.0f,
		{ 0.0f, 0.0f, 0.0f }, { 2, 2 } },
	/* (the wreck in the snow: thick grey mist) */
	{ "120_halo", 0, { 0.80f, 0.80f, 0.80f }, 0, 0.0f, 0.0f, { 0x1EC6, 0x1EC6 }, 0x6A7078UL, 0x868E92UL, { 1.14f, 1.17f, 1.12f, 6.5f }, 0.0f, 0.0f,
		{ 0.0f, 0.0f, 0.0f }, { 3, 7 } },
	/* (the flight from the ring: a purple nebula, and the ring's end in it, pink and white; darker in the ship and overhead) */
	/* (at its end the burning Ark fills the sky behind the Chief) */
	{ "120_halo", 0, { 0.95f, 0.62f, 0.95f }, 0xE098C8UL, 15.0f, 0.50f, { 0x2117, 0x2117 }, 0x200E2CUL, 0x4A2652UL, { 0.40f, 0.20f, 0.45f, 0.02f }, 1.0f, 0.0f,
		{ 2.0f, 0.62f, 0.30f }, { 9, 9 } },
	{ "120_halo", 0, { 0.95f, 0.62f, 0.95f }, 0xFFCCD4UL, 14.0f, 0.95f, { 0x2117, 0x2117 }, 0x2C1638UL, 0x5C3258UL, { 0.40f, 0.20f, 0.45f, 0.02f }, 1.0f, 0.0f,
		{ 2.0f, 0.60f, -0.15f }, { 10, 10 } },
	{ "120_halo", 0, { 0.95f, 0.52f, 1.05f }, 0x3458FFUL, 20.0f, 0.7f, { 0x2117, 0x2117 }, 0x06040EUL, 0x1C1034UL, { 0.40f, 0.20f, 0.45f, 0.02f }, 1.0f, 0.0f,
		{ 2.0f, -0.45f, 0.10f }, { 7, 7 } },
	{ "120_halo", 0, { 0.95f, 0.52f, 1.05f }, 0xFFD0DCUL, 20.0f, 0.8f, { 0x2117, 0x2117 }, 0x140A28UL, 0x5A3078UL, { 0.40f, 0.20f, 0.45f, 0.02f }, 1.0f, 0.0f,
		{ -0.984f, 0.175f, 0.0f } },
	{ "120_halo", 0, { 0.90f, 0.70f, 0.78f }, 0xFFD0CCUL, 11.0f, 0.8f, { 0x2151, 0x2151 }, 0x3A2440UL, 0x8A6078UL, { 0.40f, 0.20f, 0.45f, 0.02f }, 1.0f, 0.0f,
		{ 0.120f, 0.990f, -0.060f } },
	{ "120_halo", 0, { 0.90f, 0.70f, 0.78f }, 0xFFF0F8UL, 9.0f, 1.0f, { 0x2177, 0x2177 }, 0x1E1628UL, 0x3A2C46UL, { 0.40f, 0.20f, 0.45f, 0.02f }, 1.0f, 0.0f,
		{ 2.0f, 0.35f, 0.15f } },
	/* (the Ark as it bursts, behind Cortana; blue space before the bridge; and pink light through the hatch at the end) */
	{ "120_halo", 0, { 1.75f, 1.55f, 1.90f }, 0xFFDCF8UL, 5.0f, 0.95f, { 0x215B, 0x215B }, 0x05040EUL, 0x120A24UL, { 0.40f, 0.20f, 0.45f, 0.02f }, 1.0f, 0.0f,
		{ 0.990f, 0.134f, 0.030f } },
	{ "120_halo", 0, { 0.35f, 0.40f, 1.00f }, 0, 0.0f, 0.0f, { 0x217F, 0x217F }, 0x06082AUL, 0x0E1658UL, { 0.40f, 0.20f, 0.45f, 0.02f }, 1.0f },
	{ "120_halo", 0, { 1.50f, 1.15f, 1.35f }, 0xFFB4B8UL, 10.0f, 0.25f, { 0x218A, 0x218A }, 0x180A30UL, 0x4A2470UL, { 0.40f, 0.20f, 0.45f, 0.02f }, 1.0f, 0.0f,
		{ 0.970f, 0.240f, 0.030f } },
	{ "120_halo", 0, { 0.60f, 0.32f, 0.75f }, 0, 0.0f, 0.0f, { 0x215C, 0x2189 }, 0x0A0618UL, 0x2A1444UL, { 0.40f, 0.20f, 0.45f, 0.02f }, 0.8f },
	/* (the new ring in the smoke of the burning crater, whose sky reveal_color draws: its air alone) */
	{ "100_citadel", 0, { 1.0f, 1.0f, 1.0f }, 0, 0.0f, 0.0f, { 0x39F7, 0x39F7 }, 0x9C4430UL, 0xD67A4CUL, { 0.86f, 0.52f, 0.46f, 0.22f }, 1.0f, 0.0f,
		{ 0.0f, 0.0f, 0.0f }, { 3, 3 } },
	{ "100_citadel", 0, { 1.0f, 1.0f, 1.0f }, 0, 0.0f, 0.0f, { 0x39F7, 0x39F7 }, 0x9C4430UL, 0xD67A4CUL, { 0.62f, 0.52f, 0.62f, 0.20f }, 1.0f, 0.0f,
		{ 0.0f, 0.0f, 0.0f }, { 7, 7 } },
	{ "100_citadel", 0, { 1.0f, 1.0f, 1.0f }, 0, 0.0f, 0.0f, { 0x39F7, 0x39F7 }, 0x705886UL, 0xD0907CUL, { 0.80f, 0.70f, 0.82f, 0.62f }, 1.0f, 0.0f,
		{ 0.0f, 0.0f, 0.0f }, { 6, 6 } },
	{ "100_citadel", 0, { 1.0f, 1.0f, 1.0f }, 0, 0.0f, 0.0f, { 0x39F7, 0x39F7 }, 0x705886UL, 0xD0907CUL, { 0.92f, 0.72f, 0.78f, 0.26f }, 1.0f, 0.0f,
		{ 0.0f, 0.0f, 0.0f }, { 4, 16 } },
	/* (High Charity falls on the Ark: a red evening sky) */
	{ "100_citadel", 0, { 1.10f, 0.66f, 0.42f }, 0, 0.0f, 0.0f, { 0x37D1, 0x37D1 }, 0x5E6494UL, 0xC87A54UL, { 0.85f, 0.74f, 0.85f, 0.6f }, 0.9f, 0.0f,
		{ 0.0f, 0.0f, 0.0f }, { 1, 2 } },
	/* (the Ark's sea in the sun: a deep blue sky with white clouds) */
	{ "100_citadel", 0, { 1.75f, 1.72f, 1.78f }, 0, 0.0f, 0.0f, { 0x3724, 0x3724 }, 0x3A5890UL, 0x8494BCUL, { 0.55f, 0.76f, 0.90f, 0.45f }, 0.5f },
	/* (the portal from the air: the burning crater's red light on the clouds, then the dark violet storm) */
	{ "050_floodvoi", 0, { 0.95f, 0.78f, 0.98f }, 0xFFB060UL, 0.0f, 0.0f, { 0x3029, 0x3029 }, 0x322A48UL, 0x7E565AUL, { 1.30f, 0.50f, 0.62f, 0.6f }, 0.8f, 0.0f,
		{ 0.0f, 0.0f, 0.0f }, { 1, 1 } },
	{ "050_floodvoi", 0, { 0.46f, 0.34f, 0.54f }, 0, 0.0f, 0.0f, { 0x3029, 0x3029 }, 0x0E0A1CUL, 0x2E2238UL, { 0.38f, 0.28f, 0.48f, 1.2f }, 0.8f, 0.0f,
		{ 0.0f, 0.0f, 0.0f }, { 2, 2 } },
	/* (High Charity from inside: near black, but for the glowing walls of the sky's model behind its holes) */
	{ "110_hc", 0, { 0.10f, 0.08f, 0.08f }, 0xFFC040UL, 9.0f, 1.0f, { 0x1D98, 0x1D98 }, 0x070403UL, 0x120805UL, { 0.30f, 0.20f, 0.16f, 0.6f }, 0.15f, 0.0f,
		{ -0.960f, -0.257f, 0.113f } },
	{ "110_hc", 0, { 0.10f, 0.08f, 0.08f }, 0xFFC860UL, 14.0f, 1.0f, { 0x1E35, 0x1E35 }, 0x070403UL, 0x120805UL, { 0.30f, 0.20f, 0.16f, 0.6f }, 0.15f, 0.0f,
		{ 0.107f, -0.207f, 0.972f } },
};
/* the exposure each level is drawn at, in the game's stops, by its number: what its cutscenes' shots are held at
(the scripts' render_set_exposure) stands against it. Fitted to the original's shots */
static const struct { short level; float stops; } level_stops[] =
{
#include "xr_stops.h"
};

/* what a shot held at so many stops adds to the level's own; a level that is not in the table is left as it is */
float xr_game_forced_stops(float stops)
{
	unsigned long index;
	long level = 0;

	if (sky_scene_now == -1 || !sky_dome_now || !sky_dome_now->map)
		return 0.0f;
	for (index = 0; index < 3 && sky_dome_now->map[index] >= '0' && sky_dome_now->map[index] <= '9'; index++)
		level = level * 10 + sky_dome_now->map[index] - '0';
	for (index = 0; index < sizeof(level_stops) / sizeof(level_stops[0]); index++)
		if (level_stops[index].level == level)
			return stops - level_stops[index].stops;
	return 0.0f;
}

/* Cortana's own light: violet, colder in High Charity, but a pale blue with bright signs in the flight from the ring and after it. Returns 0 where the
material's own numbers stand for the signs */
int xr_game_cortana(float hue[3], float signs[3])
{
	static const float violet[3] = { 1.40f, 1.42f, 1.75f }, cold[3] = { 1.02f, 1.42f, 1.75f }, blue[3] = { 1.30f, 1.55f, 1.75f }, pale[3] = { 0.45f, 0.75f, 1.20f };
	const int away = sky_dome_now && sky_dome_now->map && ((!strncmp(sky_dome_now->map, "120", 3) && sky_scene_now != -1 &&
		(sky_scene_now & 0xFFFF) >= 0x2016) || !strncmp(sky_dome_now->map, "130", 3));

	memcpy(hue, away ? blue : sky_dome_now && sky_dome_now->map && !strncmp(sky_dome_now->map, "110", 3) ? cold : violet, sizeof(violet));
	if (away && signs)
		memcpy(signs, pale, sizeof(pale));
	return away;
}

static struct
{
	const struct sky_mood *now;
	unsigned long map_change;            /* what it was looked up for, plus one */
	long scene, shot;
	float sun[3], narrowest;             /* the way to the sun; the cosine at the glow's edge */
	int lit;
	struct sky_mood test;
} mood;

static const struct sky_mood *sky_mood_now(void)
{
	static int tested = -1;
	unsigned long index;

	if (tested < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_SKY_MOOD");
		char *end;

		tested = text && *text;
		if (tested)
		{
			mood.test.map = "HALO3_XBOX_SKY_MOOD";
			mood.test.picture[0] = (float)strtod(text, &end);
			mood.test.picture[1] = *end == ',' ? (float)strtod(end + 1, &end) : 1.0f;
			mood.test.picture[2] = *end == ',' ? (float)strtod(end + 1, &end) : 1.0f;
			mood.test.glow = *end == ',' ? strtoul(end + 1, &end, 16) & 0xFFFFFFUL : 0;
			mood.test.degrees = *end == ',' ? (float)strtod(end + 1, &end) : 60.0f;
			mood.test.strength = *end == ',' ? (float)strtod(end + 1, &end) : 1.0f;
		}
	}
	if (mood.map_change != sky_map_changes + 1 || mood.scene != sky_scene_now || mood.shot != sky_shot_now)
	{
		const struct level_sun *sun;

		mood.map_change = sky_map_changes + 1;
		mood.scene = sky_scene_now;
		mood.shot = sky_shot_now;
		mood.now = tested ? &mood.test : NULL;
		for (index = 0; !mood.now && sky_dome_now && index < sizeof(sky_moods) / sizeof(sky_moods[0]); index++)
			if (!strcmp(sky_moods[index].map, sky_dome_now->map) && (!sky_moods[index].colors || sky_moods[index].colors == sky_object_colors) &&
				(!sky_moods[index].scenes[0] || (sky_scene_now != -1 && (sky_scene_now & 0xFFFF) >= sky_moods[index].scenes[0] &&
					(sky_scene_now & 0xFFFF) <= sky_moods[index].scenes[1])) && (!sky_moods[index].shots[0] ||
				(sky_shot_now + 1 >= sky_moods[index].shots[0] && sky_shot_now + 1 <= sky_moods[index].shots[1])))
				mood.now = &sky_moods[index];
		sun = mood.now ? flare_level_sun() : NULL;
		index = mood.now && (mood.now->way[0] != 0.0f || mood.now->way[1] != 0.0f || mood.now->way[2] != 0.0f);
		mood.lit = (sun || index) && mood.now->glow && mood.now->degrees > 1.0f;
		if (mood.lit)
		{
			memcpy(mood.sun, index ? mood.now->way : sun->direction, sizeof(mood.sun));
			mood.narrowest = (float)cos((double)mood.now->degrees * 0.0174532925);
		}
	}
	if (mood.lit && mood.now->way[0] > 1.5f && sky_camera.set)
	{
		float length = 0.0f;

		for (index = 0; index < 3; index++)
		{
			mood.sun[index] = sky_camera.forward[index] + mood.now->way[1] * sky_camera.tan_x * sky_camera.right[index] +
				mood.now->way[2] * sky_camera.tan_y * sky_camera.up[index];
			length += mood.sun[index] * mood.sun[index];
		}
		length = xr_sqrtf(length);
		for (index = 0; index < 3; index++)
			mood.sun[index] /= length;
	}
	return mood.now;
}

/* the painted backdrops the cutscenes set up as things (the nebula behind the Ark): times this; nonzero: it has one */
int xr_game_matte(long material, float color[3], long set)
{
	static const struct { unsigned short scene, first, last; float color[3]; } mattes[] =
	{
		{ 0x3836, 0x384F, 0x384F, { 0.22f, 0.27f, 0.62f } },   /* 070_waste: 070la_waypoint_profile_nebula */
		/* 100_citadel: the dais's hologram (citadel_dias, and citadel_dias_holo that the cutscenes set over it) under Truth's
		   red light, which the shot's grade gives the whole picture: blue again */
		{ 0x38D7, 0x1DC0, 0x1DC5, { 0.25f, 0.62f, 0.88f } },
		{ 0x38D7, 0x38FA, 0x3905, { 0.25f, 0.62f, 0.88f } },
		{ 0x391E, 0x1DC0, 0x1DC5, { 0.25f, 0.62f, 0.88f } },
		{ 0x391E, 0x38FA, 0x3905, { 0.25f, 0.62f, 0.88f } },
		{ 0x3938, 0x1DC0, 0x1DC5, { 0.25f, 0.62f, 0.88f } },
		{ 0x3938, 0x38FA, 0x3905, { 0.25f, 0.62f, 0.88f } },
		{ 0x3941, 0x1DC0, 0x1DC5, { 0.25f, 0.62f, 0.88f } },
		{ 0x3941, 0x38FA, 0x3905, { 0.25f, 0.62f, 0.88f } },
		{ 0x395D, 0x1DC0, 0x1DC5, { 0.25f, 0.62f, 0.88f } },
		{ 0x395D, 0x38FA, 0x3905, { 0.25f, 0.62f, 0.88f } },
		{ 0x3982, 0x1DC0, 0x1DC5, { 0.25f, 0.62f, 0.88f } },
		{ 0x3982, 0x38FA, 0x3905, { 0.25f, 0.62f, 0.88f } },
		{ 0x39A1, 0x1DC0, 0x1DC5, { 0.25f, 0.62f, 0.88f } },
		{ 0x39A1, 0x38FA, 0x3905, { 0.25f, 0.62f, 0.88f } },
		{ 0x39A1, 0x1DB6, 0x1DB6, { 0.21f, 0.28f, 0.28f } },     /* the dais's rings and the Flood's arms behind the two, who have a lamp of their own */
		{ 0x39A1, 0x38DF, 0x38DF, { 0.15f, 0.20f, 0.20f } },
		{ 0x39A1, 0x3963, 0x3963, { 0.15f, 0.20f, 0.20f } },
		{ 0x39F7, 0x1DF3, 0x1E02, { 0.14f, 0.42f, 0.90f } },     /* the switch's panel (forerunner_holo_switch_floor) before the Chief */
		{ 0x3A79, 0x1DC0, 0x1DC5, { 0.35f, 0.68f, 0.88f } },
		{ 0x3A79, 0x38FA, 0x3905, { 0.35f, 0.68f, 0.88f } },
		{ 0x3AA9, 0x1DC0, 0x1DC5, { 0.35f, 0.68f, 0.88f } },
		{ 0x3AA9, 0x38FA, 0x3905, { 0.35f, 0.68f, 0.88f } },
		{ 0x3B31, 0x1DC0, 0x1DC5, { 0.35f, 0.68f, 0.88f } },
		{ 0x3B31, 0x38FA, 0x3905, { 0.35f, 0.68f, 0.88f } },
		{ 0x3B62, 0x1DC0, 0x1DC5, { 0.35f, 0.68f, 0.88f } },
		{ 0x3B62, 0x38FA, 0x3905, { 0.35f, 0.68f, 0.88f } },
	};
	unsigned int index, channel;

	if (sky_scene_now == -1)
		return 0;
	for (index = 0; index < sizeof(mattes) / sizeof(mattes[0]); index++)
		if (material >= mattes[index].first && material <= mattes[index].last && mattes[index].scene == (sky_scene_now & 0xFFFF))
		{
			for (channel = 0; channel < 3; channel++)
				color[channel] = (set ? color[channel] : 1.0f) * mattes[index].color[channel];
			return 1;
		}
	return 0;
}

/* a building the cutscene sets up as a thing (the new ring's wall): its own light in each shot, in place of the light the grade gives the people
round it. Returns 0 for anything else */
static int xr_game_scenery(long material, float share[3])
{
	static const struct { unsigned char shots[2]; float share[3]; } ring[] =      /* (counted from 1) */
	{
		{ { 5, 5 }, { 2.00f, 1.80f, 1.70f } },
		{ { 6, 6 }, { 1.30f, 1.40f, 1.80f } },
		{ { 7, 7 }, { 1.00f, 1.35f, 1.75f } },
		{ { 8, 8 }, { 1.90f, 1.75f, 1.75f } },
		{ { 9, 9 }, { 1.78f, 1.80f, 2.00f } },
		{ { 12, 14 }, { 1.40f, 1.60f, 2.00f } },
		{ { 16, 16 }, { 1.50f, 1.60f, 1.90f } },
	};
	unsigned long index;

	material &= 0xFFFF;
	if (sky_scene_now == -1 || (sky_scene_now & 0xFFFF) != 0x39F7 || material < 0x39FD || material > 0x3A2F || material == 0x3A02 || material == 0x3A0B ||
		material == 0x3A0D || material == 0x3A15 || !sky_dome_now || !sky_dome_now->map || strncmp(sky_dome_now->map, "100", 3))
		return 0;
	for (index = 0; index < sizeof(ring) / sizeof(ring[0]); index++)
		if (sky_shot_now + 1 >= ring[index].shots[0] && sky_shot_now + 1 <= ring[index].shots[1])
		{
			memcpy(share, ring[index].share, sizeof(ring[index].share));
			return 1;
		}
	return 0;
}

/* the sky has a glow now: it is drawn as a grid, with air or without */
static int sky_mood_lit(void)
{
	return sky_mood_now() && mood.lit;
}

/* The Ark from its own height, under the ships of the opening cutscene: the original painted it on cards round the one
place its camera stands at. Here a deck of cloud over sea and land, down from a horizon a little over the eye's. */
#define SCENE_FALLS 0x3921                   /* (070ld_pelican_pickup: over the edge of the Ark's sea, where it falls) */
#define SCENE_REVEAL 0x39F7                  /* (100le_halo_reveal: the new ring over the burning crater's clouds) */
static int sky_has_deck(void)
{
	return sky_scene_now != -1 && ((sky_scene_now & 0xFFFF) == 0x38BA || (sky_scene_now & 0xFFFF) == 0x38E3 ||
		(sky_scene_now & 0xFFFF) == SCENE_FALLS || (sky_scene_now & 0xFFFF) == SCENE_REVEAL) && sky_dome_now && sky_dome_now->map &&
		!strncmp(sky_dome_now->map, (sky_scene_now & 0xFFFF) == SCENE_REVEAL ? "100" : "070", 3);
}

static int xr_game_sky_drawn_whole(void)
{
	return sky_has_deck() && (sky_scene_now & 0xFFFF) == SCENE_FALLS;
}

static float deck_noise(float x, float y)
{
	const long ix = (long)(x + 4096.0f) - 4096, iy = (long)(y + 4096.0f) - 4096;
	float fx = x - (float)ix, fy = y - (float)iy, at[4];
	int corner;

	for (corner = 0; corner < 4; corner++)
	{
		unsigned long n = (unsigned long)(ix + (corner & 1)) * 374761393UL + (unsigned long)(iy + (corner >> 1)) * 668265263UL;

		n = (n ^ n >> 13) * 1274126177UL;
		at[corner] = (float)((n ^ n >> 16) & 1023UL) * (1.0f / 1023.0f);
	}
	fx = fx * fx * (3.0f - 2.0f * fx);
	fy = fy * fy * (3.0f - 2.0f * fy);
	at[0] += (at[1] - at[0]) * fx;
	at[2] += (at[3] - at[2]) * fx;
	return at[0] + (at[2] - at[0]) * fy;
}

static float deck_layers(float x, float y)
{
	return 0.5f * deck_noise(x, y) + 0.27f * deck_noise(2.03f * x + 7.0f, 2.03f * y) + 0.15f * deck_noise(4.1f * x, 4.1f * y + 3.0f) +
		0.08f * deck_noise(8.3f * x, 8.3f * y);
}

static float deck_step(float from, float to, float value)
{
	value = (value - from) / (to - from);
	value = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
	return value * value * (3.0f - 2.0f * value);
}

/* a clear day with thin cloud, the sea's line, and under it the water that falls all round, in streaks */
static void falls_color(const float way[3], float value[3])
{
	static const float high[3] = { 84.0f, 138.0f, 226.0f }, low[3] = { 198.0f, 210.0f, 236.0f }, cloud[3] = { 226.0f, 224.0f, 238.0f };
	static const float sea[3] = { 74.0f, 128.0f, 184.0f }, water[3] = { 40.0f, 108.0f, 136.0f }, foam[3] = { 228.0f, 212.0f, 222.0f };
	const float across = way[0] < 0.0f ? -way[0] : way[0], along = way[1] < 0.0f ? -way[1] : way[1], up = way[2];
	int axis;

	if (up >= 0.0f)
	{
		const float far_away = 1.0f / (up + 0.16f), x = way[0] * far_away, y = way[1] * far_away;
		const float over = deck_step(-0.05f, 0.50f, up);
		const float covered = 0.85f * deck_step(0.44f, 0.66f, deck_layers(1.5f * x + 9.0f, 1.5f * y + 2.0f));

		for (axis = 0; axis < 3; axis++)
		{
			value[axis] = low[axis] + (high[axis] - low[axis]) * over;
			value[axis] += (cloud[axis] - value[axis]) * covered;
		}
	}
	else
	{
		const float turn = way[0] / (across + along + 0.0001f), round = 40.0f * (way[1] >= 0.0f ? 1.0f - turn : 3.0f + turn);
		const float streak = 0.62f * deck_noise(round, -2.5f * up) + 0.38f * deck_noise(2.1f * round + 5.0f, -6.0f * up);
		const float falls = deck_step(0.020f, 0.034f, -up), white = deck_step(0.40f, 0.72f, streak) * (0.95f - 0.35f * deck_step(0.05f, 0.5f, -up));

		for (axis = 0; axis < 3; axis++)
		{
			value[axis] = water[axis] + (foam[axis] - water[axis]) * white;
			value[axis] = sea[axis] + (value[axis] - sea[axis]) * falls;
		}
	}
}

/* the smoke of the burning crater: orange past the switch and from inside, violet outside, over a floor of rosy cloud */
static void reveal_color(const float way[3], float value[3])
{
	static const float skies[2][3][3] =
	{
		{ { 196.0f, 146.0f, 126.0f }, { 116.0f, 96.0f, 136.0f }, { 148.0f, 118.0f, 138.0f } },
		{ { 212.0f, 134.0f, 92.0f }, { 162.0f, 86.0f, 68.0f }, { 184.0f, 78.0f, 60.0f } },
	};
	static const float shadow[3] = { 132.0f, 106.0f, 124.0f }, light[3] = { 200.0f, 176.0f, 186.0f }, smoke[3] = { 206.0f, 142.0f, 112.0f };
	const float (*const sky)[3] = skies[sky_shot_now == 2 || sky_shot_now == 6];
	const float up = way[2], far_away = 1.0f / ((up < 0.0f ? -up : up) + (up < 0.0f ? 0.05f : 0.14f)), x = way[0] * far_away, y = way[1] * far_away;
	int axis;

	if (up >= 0.0f)
	{
		const float over = deck_step(0.0f, 0.42f, up), bend = 1.3f * deck_noise(0.9f * x, 0.9f * y);
		const float covered = 0.80f * deck_step(0.44f, 0.66f, deck_layers(1.7f * x + bend, 1.7f * y - bend));

		for (axis = 0; axis < 3; axis++)
		{
			value[axis] = sky[0][axis] + (sky[1][axis] - sky[0][axis]) * over;
			value[axis] += (sky[2][axis] - value[axis]) * covered;
		}
	}
	else
	{
		const float bend = 1.4f * deck_noise(1.3f * x, 1.3f * y), clear = deck_step(0.0f, 0.30f, -up);
		const float puff = deck_step(0.34f, 0.64f, deck_layers(6.0f * x + bend, 6.0f * y - bend));
		const float burning = 0.55f * deck_step(0.48f, 0.70f, deck_layers(1.6f * x + 5.0f, 1.6f * y + 8.0f));

		for (axis = 0; axis < 3; axis++)
		{
			value[axis] = shadow[axis] + (light[axis] - shadow[axis]) * puff;
			value[axis] += (smoke[axis] - value[axis]) * burning;
			value[axis] = sky[0][axis] + (value[axis] - sky[0][axis]) * clear;
		}
	}
}

#define DECK_COLUMNS 57
#define DECK_ROWS 33
static void sky_deck(void)
{
	static const float space[3] = { 10.0f, 14.0f, 40.0f }, edge[3] = { 92.0f, 124.0f, 216.0f }, haze[3] = { 206.0f, 216.0f, 232.0f };
	static const float sea[3] = { 46.0f, 78.0f, 128.0f }, land[3] = { 128.0f, 104.0f, 104.0f }, cloud[3] = { 240.0f, 234.0f, 240.0f };
	static struct xr_screen_vertex rows[2][DECK_COLUMNS];
	static struct xr_screen_vertex strip[2 * DECK_COLUMNS];
	const struct xr_viewport *viewport = xr_viewport();
	const float left = (float)viewport->left, top = (float)viewport->top;
	const float width = (float)(viewport->right - viewport->left), height = (float)(viewport->bottom - viewport->top);
	const float horizon = 0.07f;
	const int falls = (sky_scene_now & 0xFFFF) == SCENE_FALLS, reveal = (sky_scene_now & 0xFFFF) == SCENE_REVEAL;
	struct xr_2d_state state;
	float downs[DECK_ROWS];
	int row, column, axis;

	xr_2d_state_default(&state);
	state.space = XR_SPACE_PIXELS;
	state.blend = XR_BLEND_OPAQUE;
	for (row = 0; row < DECK_ROWS; row++)
		downs[row] = (float)row / (float)(DECK_ROWS - 1);
	if (falls && sky_camera.up[2] * sky_camera.tan_y > 0.05f)
	{
		/* (two rows close together at the sea's line, and two where the water goes over the edge) */
		const float line = 0.5f + 0.5f * sky_camera.forward[2] / (sky_camera.up[2] * sky_camera.tan_y), edge_down = 0.013f / (sky_camera.up[2] * sky_camera.tan_y);

		row = (int)(line * (float)(DECK_ROWS - 1));
		if (line > 0.0f && row >= 1 && row < DECK_ROWS - 4)
		{
			downs[row] = line - 0.0015f;
			downs[row + 1] = line + 0.0015f;
			if (line + edge_down + 0.004f < downs[row + 3])
				downs[row + 2] = line + edge_down;
		}
	}
	for (row = 0; row < DECK_ROWS; row++)
	{
		for (column = 0; column < DECK_COLUMNS; column++)
		{
			const float across = (float)column / (float)(DECK_COLUMNS - 1), down = downs[row];
			const float sx = 2.0f * across - 1.0f, sy = 1.0f - 2.0f * down;
			struct xr_screen_vertex *vertex = &rows[row & 1][column];
			unsigned long color = 0xFF000000UL;
			float direction[3], length, under, value[3];

			for (axis = 0; axis < 3; axis++)
				direction[axis] = sky_camera.forward[axis] + sx * sky_camera.tan_x * sky_camera.right[axis] +
					sy * sky_camera.tan_y * sky_camera.up[axis];
			length = xr_sqrtf((direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2]));
			under = horizon - direction[2] / length;    /* how far under the horizon */
			if (falls || reveal)
			{
				const float way[3] = { direction[0] / length, direction[1] / length, direction[2] / length };

				if (falls)
					falls_color(way, value);
				else
					reveal_color(way, value);
			}
			else if (under <= 0.0f)
			{
				const float over = 1.0f - deck_step(0.0f, 0.16f, -under);

				for (axis = 0; axis < 3; axis++)
					value[axis] = space[axis] + (edge[axis] - space[axis]) * over * over;
			}
			else
			{
				const float far_away = 1.0f / (under + 0.05f);
				const float x = direction[0] / length * far_away + 3.7f, y = direction[1] / length * far_away - 1.9f;
				const float bend = 1.6f * deck_noise(1.1f * x, 1.1f * y);
				const float clear = deck_step(0.0f, 0.22f, under);    /* (far off all runs together in the haze) */
				const float covered = deck_step(0.32f, 0.55f, deck_layers(5.2f * x + bend, 5.2f * y - bend));
				const float ground = deck_step(0.50f, 0.60f, deck_layers(1.7f * x + 11.0f, 1.7f * y + 5.0f));
				const float rough = 0.74f + 0.52f * deck_noise(12.0f * x, 12.0f * y);

				for (axis = 0; axis < 3; axis++)
				{
					float own = (sea[axis] + (land[axis] - sea[axis]) * ground) * rough;

					own += (cloud[axis] * (0.50f + 0.50f * rough) - own) * covered;
					value[axis] = haze[axis] + (own - haze[axis]) * clear;
					value[axis] += (edge[axis] - value[axis]) * (1.0f - deck_step(0.0f, 0.03f, under));
				}
			}
			for (axis = 0; axis < 3; axis++)
				color |= (unsigned long)(value[axis] < 0.0f ? 0.0f : value[axis] > 255.0f ? 255.0f : value[axis]) << (16 - 8 * axis);
			vertex->x = left + width * across;
			vertex->y = top + height * down;
			vertex->u = vertex->v = 0.0f;
			vertex->color = color;
		}
		if (!row)
			continue;
		for (column = 0; column < DECK_COLUMNS; column++)
		{
			strip[2 * column] = rows[(row - 1) & 1][column];
			strip[2 * column + 1] = rows[row & 1][column];
		}
		xr_2d_draw(&state, XR_TRIANGLE_STRIP, strip, 2 * DECK_COLUMNS);
	}
}

/* The nebula round the bursting Ark in the flight from the ring: the original has it as moving layers of smoke. Here a
swirl of cloud about one place of the sky, taken from the screen as a shot begins and kept there while the camera turns. */
struct sky_swirl
{
	unsigned short scene;
	unsigned char shots[2];              /* the first and the last, counted from 1 */
	float x, y;                          /* its middle on the screen, one at the edges */
	float size, twist;                   /* how far its ring is from the middle (in halves of the screen's width), and how it winds */
	unsigned long core, ring, beyond;    /* its colours from the middle out */
	unsigned long hole;                  /* the burst's dark heart, where (in sizes) and how large (0: none) */
	float hole_x, hole_y, hole_size;
	int kind;                            /* 1: the ring is a bright edge round the dark; 2: a pale disc with arms, the Ark */
};
static const struct sky_swirl sky_swirls[] =
{
	{ 0x2117, { 4, 6 }, 0.75f, 0.40f, 0.70f, 1.4f, 0xC4A8F0UL, 0x8C5CC4UL, 0x3E2C74UL, 0, 0.0f, 0.0f, 0.0f, 0 },
	{ 0x2117, { 7, 7 }, -0.30f, 0.22f, 0.34f, 1.2f, 0x040A3AUL, 0x3C78FFUL, 0x4A34A0UL, 0, 0.0f, 0.0f, 0.0f, 1 },
	{ 0x2117, { 9, 9 }, 0.80f, 0.15f, 0.62f, 1.5f, 0xF4C0D8UL, 0xC880B0UL, 0x583470UL, 0x6C1420UL, 0.0f, -0.30f, 0.30f, 0 },
	{ 0x2117, { 10, 10 }, 0.68f, -0.80f, 0.72f, 1.6f, 0xFFF4F8UL, 0xDC7CB4UL, 0x6A4080UL, 0xB45048UL, -0.14f, 0.27f, 0.20f, 0 },
	{ 0x2151, { 1, 9 }, 0.28f, -0.10f, 0.48f, 1.6f, 0xE8D4E0UL, 0xB890ACUL, 0x6C5880UL, 0xC86060UL, 0.0f, 0.0f, 0.20f, 0 },
	{ 0x215B, { 2, 9 }, 0.12f, -0.10f, 0.46f, 0.0f, 0xC8ACDCUL, 0xAC8CC8UL, 0x0A0814UL, 0, 0.0f, 0.0f, 0.0f, 2 },
	{ 0x217F, { 2, 2 }, 0.42f, 0.00f, 0.20f, 1.0f, 0xE7DB8FUL, 0xC3865EUL, 0x54405EUL, 0, 0.0f, 0.0f, 0.0f, 0 },
	{ 0x218A, { 1, 9 }, 0.42f, 0.00f, 0.20f, 1.0f, 0xE6CF9BUL, 0xC5846AUL, 0x5C456AUL, 0, 0.0f, 0.0f, 0.0f, 0 },
	{ 0x2177, { 1, 9 }, 0.32f, 0.12f, 0.40f, 0.0f, 0xF0E4F0UL, 0xC4B4D0UL, 0x0C0A10UL, 0xF09098UL, 0.0f, 0.0f, 0.16f, 2 },
};

static const struct sky_swirl *sky_has_swirl(void)
{
	unsigned int index;

	if (sky_scene_now == -1 || !sky_dome_now || !sky_dome_now->map || strncmp(sky_dome_now->map, "120", 3))
		return NULL;
	for (index = 0; index < sizeof(sky_swirls) / sizeof(sky_swirls[0]); index++)
		if (sky_swirls[index].scene == (sky_scene_now & 0xFFFF) && sky_shot_now + 1 >= sky_swirls[index].shots[0] &&
			sky_shot_now + 1 <= sky_swirls[index].shots[1])
			return &sky_swirls[index];
	return NULL;
}

static void sky_swirl_draw(const struct sky_swirl *swirl)
{
	static float axes[3][3], ahead[3], size = 1.0f;   /* the way to its middle, and across and up from there */
	static long scene = -1, shot = -1;
	static int frames;
	static struct xr_screen_vertex rows[2][DECK_COLUMNS];
	static struct xr_screen_vertex strip[2 * DECK_COLUMNS];
	const struct xr_viewport *viewport = xr_viewport();
	const float left = (float)viewport->left, top = (float)viewport->top;
	const float width = (float)(viewport->right - viewport->left), height = (float)(viewport->bottom - viewport->top);
	struct xr_2d_state state;
	/* (the shot's share of the sky comes over it: these are the colours to be seen) */
	const float share = shot_sky > 0.25f ? 1.0f / shot_sky : 1.0f;
	int row, column, axis;

	if (scene != sky_scene_now || shot != sky_shot_now)
		frames = 0;
	scene = sky_scene_now;
	shot = sky_shot_now;
	/* (a cut's camera can come a frame after its number: so again after a jump) */
	if (frames++ < 3 || ahead[0] * sky_camera.forward[0] + ahead[1] * sky_camera.forward[1] + ahead[2] * sky_camera.forward[2] < 0.97f)
	{
		float length = 0.0f, along = 0.0f;

		for (axis = 0; axis < 3; axis++)
		{
			axes[0][axis] = sky_camera.forward[axis] + swirl->x * sky_camera.tan_x * sky_camera.right[axis] + swirl->y * sky_camera.tan_y * sky_camera.up[axis];
			length += axes[0][axis] * axes[0][axis];
		}
		length = 1.0f / xr_sqrtf(length);
		for (axis = 0; axis < 3; axis++)
		{
			axes[0][axis] *= length;
			along += axes[0][axis] * sky_camera.right[axis];
		}
		length = 0.0f;
		for (axis = 0; axis < 3; axis++)
		{
			axes[1][axis] = sky_camera.right[axis] - along * axes[0][axis];
			length += axes[1][axis] * axes[1][axis];
		}
		length = 1.0f / xr_sqrtf(length);
		for (axis = 0; axis < 3; axis++)
			axes[1][axis] *= length;
		axes[2][0] = axes[1][1] * axes[0][2] - axes[1][2] * axes[0][1];
		axes[2][1] = axes[1][2] * axes[0][0] - axes[1][0] * axes[0][2];
		axes[2][2] = axes[1][0] * axes[0][1] - axes[1][1] * axes[0][0];
		size = 1.0f / (swirl->size * (float)xr_atan2((double)sky_camera.tan_x, 1.0));
	}
	memcpy(ahead, sky_camera.forward, sizeof(ahead));
	xr_2d_state_default(&state);
	state.space = XR_SPACE_PIXELS;
	state.blend = XR_BLEND_OPAQUE;
	for (row = 0; row < DECK_ROWS; row++)
	{
		for (column = 0; column < DECK_COLUMNS; column++)
		{
			const float across = (float)column / (float)(DECK_COLUMNS - 1), down = (float)row / (float)(DECK_ROWS - 1);
			const float sx = 2.0f * across - 1.0f, sy = 1.0f - 2.0f * down;
			struct xr_screen_vertex *vertex = &rows[row & 1][column];
			unsigned long color = 0xFF000000UL;
			float x = 0.0f, y = 0.0f, z = 0.0f, out, turn, cloud, rough, inner, outer, arm = 0.0f, heart = 0.0f;

			for (axis = 0; axis < 3; axis++)
			{
				const float way = sky_camera.forward[axis] + sx * sky_camera.tan_x * sky_camera.right[axis] + sy * sky_camera.tan_y * sky_camera.up[axis];

				z += way * axes[0][axis];
				x += way * axes[1][axis];
				y += way * axes[2][axis];
			}
			out = (float)xr_atan2((double)xr_sqrtf(x * x + y * y), (double)z) * size;
			turn = (float)xr_atan2((double)y, (double)x);
			{
				const float wound = turn + swirl->twist * out;
				const float cx = 1.4f * (float)cos((double)wound), cy = 1.4f * (float)sin((double)wound);

				/* (finer from the middle out than round it: arcs) */
				cloud = deck_layers(cx + 3.6f * out + 9.0f, cy - 2.2f * out + 5.0f);
				rough = 0.36f + 1.28f * deck_layers(1.7f * cx - 5.2f * out + 17.0f, 1.7f * cy + 3.7f * out);
			}
			if (swirl->hole)
			{
				const float hx = out * (float)cos((double)turn) - swirl->hole_x, hy = out * (float)sin((double)turn) - swirl->hole_y;

				heart = 1.0f - deck_step(0.45f, 1.15f, xr_sqrtf(hx * hx + hy * hy) / swirl->hole_size * (0.8f + 0.4f * cloud));
			}
			if (swirl->kind == 1)
			{
				inner = deck_step(0.62f, 1.00f, out);
				outer = deck_step(1.02f, 1.42f, out);
				rough = 1.0f + ((cloud < 0.46f ? 0.0f : 3.4f * (cloud - 0.46f)) - 1.0f) * outer;
			}
			else if (swirl->kind == 2)
			{
				const float petal = (float)cos(7.0 * (double)turn + 0.9), narrow = -0.75f + 0.62f * out;

				inner = deck_step(0.15f, 0.95f, out);
				outer = deck_step(0.96f, 1.12f, out);
				arm = deck_step(narrow - 0.30f, narrow + 0.30f, petal) * (0.62f + 0.26f * rough) * outer;
				/* (smoke between the arms) */
				rough = 1.0f + ((cloud < 0.50f ? 1.0f : 1.0f + 30.0f * (cloud - 0.50f) * (1.0f - deck_step(1.4f, 3.4f, out))) - 1.0f) * outer;
			}
			else
			{
				const float bent = out * (0.55f + 0.90f * cloud);

				inner = deck_step(0.10f, 0.95f, bent);
				outer = deck_step(0.80f, 2.00f, bent);
			}
			for (axis = 0; axis < 24; axis += 8)
			{
				const float core = (float)(swirl->core >> axis & 255UL), ring = (float)(swirl->ring >> axis & 255UL);
				float value = core + (ring - core) * inner;

				value += ((float)(swirl->beyond >> axis & 255UL) - value) * outer;
				value *= 1.0f + (rough - 1.0f) * (inner > outer ? inner : outer);
				value += (0.42f * (core + ring) + (axis == 8 ? 22.0f : 0.0f) - value) * arm;
				value += ((float)(swirl->hole >> axis & 255UL) - value) * heart;
				value *= share;
				color |= (unsigned long)(value < 0.0f ? 0.0f : value > 255.0f ? 255.0f : value) << axis;
			}
			vertex->x = left + width * across;
			vertex->y = top + height * down;
			vertex->u = vertex->v = 0.0f;
			vertex->color = color;
		}
		if (!row)
			continue;
		for (column = 0; column < DECK_COLUMNS; column++)
		{
			strip[2 * column] = rows[(row - 1) & 1][column];
			strip[2 * column + 1] = rows[row & 1][column];
		}
		xr_2d_draw(&state, XR_TRIANGLE_STRIP, strip, 2 * DECK_COLUMNS);
	}
}

static int sky_cut_gradient(unsigned long *zenith, unsigned long *horizon)
{
	const struct sky_mood *now = sky_scene_now != -1 ? sky_mood_now() : NULL;

	if (!now || !(now->zenith | now->horizon))
		return 0;
	*zenith = now->zenith;
	*horizon = now->horizon;
	return 1;
}

static float sky_cut_air(int channel)
{
	const struct sky_mood *now = sky_scene_now != -1 ? sky_mood_now() : NULL;

	return now ? now->air[channel & 3] * ((channel & 3) < 3 ? shot_air : 1.0f) : 0.0f;
}

float xr_game_cut_smoke(void)
{
	const struct sky_mood *now = sky_scene_now != -1 ? sky_mood_now() : NULL;

	return now && now->smoke > 0.0f ? now->smoke : 1.0f;
}

/* how much of the glow stands in a direction (unit) */
static float sky_mood_share(const float *direction)
{
	float cosine, share;

	if (!mood.lit)
		return 0.0f;
	cosine = direction[0] * mood.sun[0] + direction[1] * mood.sun[1] + direction[2] * mood.sun[2];
	share = (cosine - mood.narrowest) / (1.0f - mood.narrowest);
	share = share > 1.0f ? 1.0f : share;
	return share <= 0.0f ? 0.0f : share * share * mood.now->strength;
}

/* the gradient's grid with the glow over it */
static void sky_mood_grid(unsigned long colors[SKY_ROWS][SKY_COLUMNS], unsigned long *brightest)
{
	const struct sky_mood *now = sky_mood_now();
	int row, column, axis;

	if (!now || !mood.lit)
		return;
	for (row = 0; row < SKY_ROWS; row++)
		for (column = 0; column < SKY_COLUMNS; column++)
		{
			const float sx = 2.0f * (float)column / (float)(SKY_COLUMNS - 1) - 1.0f;
			const float sy = 1.0f - 2.0f * (float)row / (float)(SKY_ROWS - 1);
			float direction[3], length, share;
			unsigned long color = colors[row][column], result = color & 0xFF000000UL;

			for (axis = 0; axis < 3; axis++)
				direction[axis] = sky_camera.forward[axis] + sx * sky_camera.tan_x * sky_camera.right[axis] +
					sy * sky_camera.tan_y * sky_camera.up[axis];
			length = xr_sqrtf((direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2]));
			for (axis = 0; axis < 3; axis++)
				direction[axis] /= length;
			share = sky_mood_share(direction);
			if (share <= 0.0f)
				continue;
			for (axis = 0; axis < 24; axis += 8)
			{
				const float own = (float)(color >> axis & 255UL), to = (float)(now->glow >> axis & 255UL);
				const unsigned long value = (unsigned long)(own + (to - own) * share + 0.5f) & 255UL;

				result |= value << axis;
				if (value > (*brightest >> axis & 255UL))
					*brightest = (*brightest & ~(255UL << axis)) | value << axis;
			}
			colors[row][column] = result;
		}
}

/* the picture brighter than it is: its colours are halved and the combiners double them */
static int sky_mood_twice(void)
{
	const struct sky_mood *now = sky_mood_now();

	return now && (now->picture[0] > 1.0f || now->picture[1] > 1.0f || now->picture[2] > 1.0f);
}

/* a vertex of the picture: how much of it comes through the air (0 to 255), tinted; towards the sun its clouds take the
glow's light */
static unsigned long sky_mood_picture(unsigned long share, const float *direction)
{
	const struct sky_mood *now = sky_mood_now();
	unsigned long color;
	float glow, whole = sky_mood_twice() ? 0.5f : 1.0f;
	int axis;

	if (!now)
		return share << 24 | share << 16 | share << 8 | share;
	if (now->clouds > 0.0f)
		share = (unsigned long)((float)share * now->clouds + 0.5f);
	color = share << 24;
	glow = sky_mood_share(direction);
	for (axis = 0; axis < 3; axis++)
	{
		const float value = (now->picture[axis] + (1.0f - now->picture[axis]) * glow) * whole;

		color |= (unsigned long)((float)share * (value > 1.0f ? 1.0f : value) + 0.5f) << (16 - 8 * axis);
	}
	return color;
}
