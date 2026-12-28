/*
XR_FOG.C

The level's atmosphere on the NV2A (build 84): the Xbox 360's fog, from the
map's own 'skya' tag, which the port had left out (every map stood in clear
air under one blue sky).

The game weighs the atmosphere's settings by the clusters around the camera
(render_objects_update_element_weights, populate_atmosphere_parameters) as
it did on the Xbox 360; c_player_view::render (render_objects.cpp) hands the
weighted values to xr_game_atmosphere once a view. The model is the one the
Xbox 360's shaders used, as the game's own processor copy of it works it out
(render_lightmap_shadows_compute_scattering):

  the distance through the air  s = clamp(distance + bias, 0, thickness)
  the optical depth             tau = s * (beta_p * rho_p + beta_m * rho_m),
                                each rho the air's mean density between the
                                eye and the point above the sea level, for its
                                own height scale
  the transmittance             T = exp(-tau)
  the scattered light           L = sun / (beta_m + beta_p) * (prefix_m *
                                (1 + cos^2) + prefix_p * (1 - g^2) *
                                (1 + g - 2 g cos)^-1.5) * (1 - T)
  cos                           -(the sun light's direction . the view's); the light's own way, not
                                the way to the sun: see toward_sun in xr_game.c (build 96)

and the eye sees the surface times T plus L. The port draws in the display's
gamma (the lightmaps are baked to texel = (k / 4 * light)^(1 / 2.2):
h3x_lightmap.py), so the scattered light goes to the display as
(E * L / (1 - T))^(1 / 2.2), E the view's exposure (port_xbox_view_exposure,
k / 4), and the surface fades toward it by T: that is the fog unit's linear
blend in the final combiner (xr_core.c, xr_state_fog).

On the GPU (programs/xr_mesh.vp, xr_mesh_terrain.vp) each vertex works out T
and the colour: the density at the middle of the way (exact for a density
that changes linearly; within a few percent over these heights), one
extinction (the colours' luminance) rather than three, and the display's
gamma as a square root over a weighted sum of the two lights, which the
constants below scale to be exact at the view's middle. The skinned and the
shaded programs have no room for that: their draws take one fog for the
whole mesh, at its node (xr_fog_at, the model above as it is). The sky's
stand-in (xr_game.c) takes the light at the end of the way in each direction.

Settings (halo3-xbox.txt): HALO3_XBOX_FOG=0 turns it off;
HALO3_XBOX_FOG_DENSITY scales the air's extinction (1); HALO3_XBOX_FOG_LIGHT
the scattered light's brightness (1).
*/

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "xr_internal.h"
#include "xr_game.h"
#include "xr_maths.h"

#define LOG2E 1.44269504f
#define GAMMA (1.0 / 2.2)

static struct
{
	int active;
	int sky_log;
	unsigned long sky_calls;
	float constants[XR_MESH_FOG_CONSTANTS][4];
	/* the model, for the processor's own fog */
	float eye[3];
	float sun[3];                    /* the sun light's direction (unit) */
	float bias, thickness;
	float beta_p, beta_m;            /* the extinctions (the colours' luminance), times the density setting */
	float height_p, height_m, sea;
	float eye_height;                /* the eye over the sea level, at least 0 */
	double eye_p, eye_m;             /* (build 94) exp(-eye_height / each height): the same for every way of a view */
	float g;
	float rayleigh[3], mie[3];       /* E * sun * prefix / (beta_m + beta_p), the Mie one times 1 - g^2 */
	unsigned long views, logged_view;
	int logged;
	float logged_eye[3];
} fog;

static double setting(const char *name, double fallback, double low, double high)
{
	const char *text = port_xbox_getenv(name);
	double value = text && *text ? strtod(text, NULL) : fallback;

	return value < low ? low : value > high ? high : value;
}

static int fog_enabled(void)
{
	static int answer = -1;

	if (answer < 0)
		answer = setting("HALO3_XBOX_FOG", 1.0, 0.0, 1.0) >= 0.5;
	return answer;
}

static float density_setting(void)
{
	static float value = -1.0f;

	if (value < 0.0f)
		value = (float)setting("HALO3_XBOX_FOG_DENSITY", 1.0, 0.0, 16.0);
	return value;
}

static float light_setting(void)
{
	static float value = -1.0f;

	if (value < 0.0f)
		value = (float)setting("HALO3_XBOX_FOG_LIGHT", 1.0, 0.0, 16.0);
	return value;
}

static float luminance(const float *color)
{
	return 0.2126f * color[0] + 0.7152f * color[1] + 0.0722f * color[2];
}

/* the two phases at a cosine: Rayleigh's (1 + cos^2) and Mie's (1 + g - 2 g cos)^-1.5 (the game's own: g + 1, not
1 + g^2) */
static void phases(float cosine, float *rayleigh, float *mie)
{
	float base = 1.0f + fog.g - 2.0f * fog.g * cosine;

	if (base < 1e-4f)
		base = 1e-4f;
	*rayleigh = 1.0f + cosine * cosine;
	*mie = 1.0f / (base * xr_sqrtf(base));
}

/* the scattered light in a direction (unit), for the display: 0 to 1 a channel */
static void light_toward(const float *direction, float *color)
{
	const float cosine = -(fog.sun[0] * direction[0] + fog.sun[1] * direction[1] + fog.sun[2] * direction[2]);
	float rayleigh, mie;
	int channel;

	phases(cosine, &rayleigh, &mie);
	for (channel = 0; channel < 3; channel++)
	{
		const float linear = fog.rayleigh[channel] * rayleigh + fog.mie[channel] * mie;
		const float display = linear > 0.0f ? (float)xr_pow((double)linear, GAMMA) : 0.0f;

		color[channel] = display > 1.0f ? 1.0f : display;
	}
}

/* the transmittance along the way from the eye, of length distance (and direction unit), to its end */
static float transmittance(const float *direction, float distance)
{
	float s = distance + fog.bias, eye_height, end_height, difference, integral_p, integral_m;

	s = s < 0.0f ? 0.0f : s > fog.thickness ? fog.thickness : s;
	if (s <= 0.0f)
		return 1.0f;
	eye_height = fog.eye_height;
	end_height = fog.eye[2] + direction[2] * distance - fog.sea;
	end_height = end_height < 0.0f ? 0.0f : end_height;
	difference = end_height - eye_height;
	if (difference * difference > 0.001f)
	{
		integral_p = (float)((fog.eye_p - xr_exp(-end_height / fog.height_p)) * fog.height_p / difference * s);
		integral_m = (float)((fog.eye_m - xr_exp(-end_height / fog.height_m)) * fog.height_m / difference * s);
	}
	else
	{
		integral_p = (float)xr_exp(-end_height / fog.height_p) * s;
		integral_m = (float)xr_exp(-end_height / fog.height_m) * s;
	}
	return (float)xr_exp(-(double)(fog.beta_p * integral_p + fog.beta_m * integral_m));
}

static unsigned long channel_byte(float value)
{
	value = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
	return (unsigned long)(value * 255.0f + 0.5f);
}

/* every float a number (by its bits: the compiler may assume floats are never NaN) */
static int all_finite(const float *values, int count)
{
	int index;

	for (index = 0; index < count; index++)
	{
		unsigned long bits;

		memcpy(&bits, &values[index], sizeof(bits));
		if ((bits & 0x7F800000UL) == 0x7F800000UL)
			return 0;
	}
	return 1;
}

static int refused_view(const char *what, const float *values, int count)
{
	static unsigned long refused;
	unsigned long bits[3] = { 0, 0, 0 };

	refused++;
	memcpy(bits, values, sizeof(unsigned long) * (size_t)(count < 3 ? count : 3));
	if (refused <= 3 || (refused & 1023) == 0)
		xr_log("fog: view %lu without fog: %s not a number (%lu views so; of %d values the first %08lx %08lx %08lx)",
			fog.views, what, refused, count, bits[0], bits[1], bits[2]);
	return 0;
}

/* (build 98) the view's eye, fog or none */
static float view_eye[3];

const float *xr_view_eye(void)
{
	return view_eye;
}

void xr_game_atmosphere(const float *values, int valid, const float *eye, const float *forward, float exposure)
{
	static const float weights[3] = { 0.2126f, 0.7152f, 0.0722f };
	float sun_length, light, scale, a, b, rayleigh, mie, cosine;
	float rayleigh_display[3], mie_display[3];
	int channel;

	fog.views++;
	fog.active = 0;
	if (eye && all_finite(eye, 3))
		memcpy(view_eye, eye, sizeof(view_eye));
	if (!fog_enabled() || !valid || !values || !eye || !forward)
		return;
	if (!all_finite(values, 24))
	{
		refused_view("the atmosphere", values, 24);
		return;
	}
	if (!all_finite(eye, 3) || !all_finite(forward, 3) || !all_finite(&exposure, 1))
	{
		refused_view("the camera", eye, 3);
		return;
	}
	/* the values (render_objects.cpp): sun colour (3), the sun light's direction (3), distance bias, thickness,
	beta_m (3), beta_p (3), the Rayleigh prefix (3), the Mie prefix (3), g, sea level, beta_p's height scale,
	beta_m's height scale */
	sun_length = xr_sqrtf((values[3] * values[3] + values[4] * values[4] + values[5] * values[5]));
	if (sun_length > 1e-6f)
	{
		fog.sun[0] = values[3] / sun_length;
		fog.sun[1] = values[4] / sun_length;
		fog.sun[2] = values[5] / sun_length;
	}
	else
	{
		fog.sun[0] = 0.0f;
		fog.sun[1] = 0.0f;
		fog.sun[2] = -1.0f;
	}
	/* (build 96) fog.sun is the way the light goes in every cosine here; the tag's vector points at the sun, so a
	level that asks for the original's haze (brightest toward the sun) has it turned round: xr_game.c's table */
	if (xr_game_level_fog_toward_sun())
		for (channel = 0; channel < 3; channel++)
			fog.sun[channel] = -fog.sun[channel];
	fog.bias = values[6];
	fog.thickness = values[7] > 0.1f ? values[7] : 0.1f;
	fog.g = values[20] < 0.0f ? 0.0f : values[20] > 0.95f ? 0.95f : values[20];
	fog.sea = values[21];
	fog.height_p = values[22] > 0.01f ? values[22] : 0.01f;
	fog.height_m = values[23] > 0.01f ? values[23] : 0.01f;
	fog.beta_m = luminance(values + 8) * density_setting() * xr_game_level_fog_density();
	fog.beta_p = luminance(values + 11) * density_setting() * xr_game_level_fog_density();
	if (fog.beta_m < 0.0f)
		fog.beta_m = 0.0f;
	if (fog.beta_p < 0.0f)
		fog.beta_p = 0.0f;
	if (fog.beta_m + fog.beta_p <= 1e-7f)
		return;
	memcpy(fog.eye, eye, sizeof(fog.eye));
	fog.eye_height = fog.eye[2] - fog.sea;
	fog.eye_height = fog.eye_height < 0.0f ? 0.0f : fog.eye_height;
	fog.eye_p = xr_exp(-fog.eye_height / fog.height_p);
	fog.eye_m = xr_exp(-fog.eye_height / fog.height_m);
	light = (exposure > 0.0f ? exposure : 1.0f) * light_setting();
	for (channel = 0; channel < 3; channel++)
	{
		const float sum = values[8 + channel] + values[11 + channel];

		/* ((build 87) times the level's own fog light, a channel: xr_game.c) */
		scale = sum > 1e-7f ? light * xr_game_level_fog_light(channel) * values[channel] / sum : 0.0f;
		fog.rayleigh[channel] = scale * values[14 + channel];
		fog.mie[channel] = scale * values[17 + channel] * (1.0f - fog.g * fog.g);
		if (fog.rayleigh[channel] < 0.0f)
			fog.rayleigh[channel] = 0.0f;
		if (fog.mie[channel] < 0.0f)
			fog.mie[channel] = 0.0f;
	}

	/* the programs' colours: each light's weight its luminance, and each channel sqrt(weight * light), so that
	(rayleigh_phase * colour_r + mie_phase * colour_m) / sqrt(weights' sum) is the square root of the light where one
	of them is alone; then scaled, a channel, to the gamma's own answer in the view's middle */
	a = 0.0f;
	b = 0.0f;
	for (channel = 0; channel < 3; channel++)
	{
		a += weights[channel] * fog.rayleigh[channel];
		b += weights[channel] * fog.mie[channel];
	}
	a = a > 1e-9f ? a : 1e-9f;
	b = b > 1e-9f ? b : 1e-9f;
	for (channel = 0; channel < 3; channel++)
	{
		rayleigh_display[channel] = xr_sqrtf((a * fog.rayleigh[channel]));
		mie_display[channel] = xr_sqrtf((b * fog.mie[channel]));
	}
	cosine = -(fog.sun[0] * forward[0] + fog.sun[1] * forward[1] + fog.sun[2] * forward[2]);
	phases(cosine, &rayleigh, &mie);
	for (channel = 0; channel < 3; channel++)
	{
		const float linear = fog.rayleigh[channel] * rayleigh + fog.mie[channel] * mie;
		const float exact = linear > 0.0f ? (float)xr_pow((double)linear, GAMMA) : 0.0f;
		const float near = (rayleigh_display[channel] * rayleigh + mie_display[channel] * mie) /
			xr_sqrtf((a * rayleigh + b * mie));
		float ratio = near > 1e-6f ? exact / near : 1.0f;

		ratio = ratio < 0.25f ? 0.25f : ratio > 4.0f ? 4.0f : ratio;
		rayleigh_display[channel] *= ratio;
		mie_display[channel] *= ratio;
	}

	/* c[59] to c[64] (programs/xr_mesh.vp) */
	fog.constants[0][0] = -eye[0];
	fog.constants[0][1] = -eye[1];
	fog.constants[0][2] = -eye[2];
	fog.constants[0][3] = fog.bias;
	fog.constants[1][0] = -fog.sun[0];
	fog.constants[1][1] = -fog.sun[1];
	fog.constants[1][2] = -fog.sun[2];
	fog.constants[1][3] = 1.0f;
	fog.constants[2][0] = 0.5f;
	fog.constants[2][1] = 0.5f * (eye[2] - fog.sea > 0.0f ? eye[2] - fog.sea : 0.0f) - 0.5f * fog.sea;
	fog.constants[2][2] = -LOG2E / fog.height_p;
	fog.constants[2][3] = -LOG2E / fog.height_m;
	fog.constants[3][0] = -fog.beta_p * LOG2E;
	fog.constants[3][1] = -fog.beta_m * LOG2E;
	fog.constants[3][2] = -2.0f * fog.g;
	fog.constants[3][3] = 1.0f + fog.g;
	for (channel = 0; channel < 3; channel++)
	{
		fog.constants[4][channel] = rayleigh_display[channel];
		fog.constants[5][channel] = mie_display[channel];
	}
	fog.constants[4][3] = a;
	fog.constants[5][3] = b;
	if (!all_finite(&fog.constants[0][0], XR_MESH_FOG_CONSTANTS * 4) || !all_finite(fog.rayleigh, 3) ||
		!all_finite(fog.mie, 3))
	{
		refused_view("the fog's constants", &fog.constants[0][0], XR_MESH_FOG_CONSTANTS * 4);
		return;
	}
	fog.active = 1;

	/* (logged at the first view, then once a minute or so, and (build 87) when the eye has gone 30 units) */
	if (!fog.logged || fog.views - fog.logged_view >= 1800 ||
		(eye[0] - fog.logged_eye[0]) * (eye[0] - fog.logged_eye[0]) + (eye[1] - fog.logged_eye[1]) * (eye[1] - fog.logged_eye[1]) +
		(eye[2] - fog.logged_eye[2]) * (eye[2] - fog.logged_eye[2]) > 900.0f)
	{
		float color[3], horizon[3];
		const float level[3] = { forward[0], forward[1], 0.0f };
		const float flat = xr_sqrtf((level[0] * level[0] + level[1] * level[1]));
		float direction[3];

		fog.logged = 1;
		fog.logged_view = fog.views;
		fog.sky_calls = 0;
		fog.sky_log = 1;
		memcpy(fog.logged_eye, eye, sizeof(fog.logged_eye));
		light_toward(forward, color);
		direction[0] = flat > 1e-4f ? level[0] / flat : 1.0f;
		direction[1] = flat > 1e-4f ? level[1] / flat : 0.0f;
		direction[2] = 0.0f;
		light_toward(direction, horizon);
		/* two lines: xr_log keeps 256 characters */
		xr_log("fog: the atmosphere at (%d %d %d): sun (%d %d %d) toward (%d %d %d), bias %d, thickness %d, sea %d, "
			"heights %d / %d tenths, extinctions %d / %d millionths (Mie / Rayleigh), g %d hundredths",
			(int)eye[0], (int)eye[1], (int)eye[2],
			(int)(values[0] * 1000.0f), (int)(values[1] * 1000.0f), (int)(values[2] * 1000.0f),
			(int)(fog.sun[0] * 1000.0f), (int)(fog.sun[1] * 1000.0f), (int)(fog.sun[2] * 1000.0f),
			(int)fog.bias, (int)fog.thickness, (int)fog.sea, (int)(fog.height_p * 10.0f), (int)(fog.height_m * 10.0f),
			(int)(fog.beta_p * 1e6f), (int)(fog.beta_m * 1e6f), (int)(fog.g * 100.0f));
		xr_log("fog: exposure %d hundredths; the fog's colour ahead (%lu %lu %lu), at the horizon ahead (%lu %lu %lu); "
			"50 units ahead lets %d thousandths through, 200 units %d",
			(int)(light * 100.0f),
			channel_byte(color[0]), channel_byte(color[1]), channel_byte(color[2]),
			channel_byte(horizon[0]), channel_byte(horizon[1]), channel_byte(horizon[2]),
			(int)(transmittance(forward, 50.0f) * 1000.0f), (int)(transmittance(forward, 200.0f) * 1000.0f));
	}
}

/* (build 108) the way to the air's sun, as its tag has it (xr_flare.h) */
void xr_fog_sun_direction(float direction[3])
{
	const float sign = xr_game_level_fog_toward_sun() ? -1.0f : 1.0f;

	direction[0] = sign * fog.sun[0];
	direction[1] = sign * fog.sun[1];
	direction[2] = sign * fog.sun[2];
}

unsigned long xr_fog_view(void)
{
	return fog.views;
}

int xr_fog_active(void)
{
	return fog.active;
}

const float *xr_fog_constants(void)
{
	return &fog.constants[0][0];
}

unsigned long xr_fog_at(const float *point)
{
	float direction[3], distance, color[3], through;

	if (!fog.active || !point || !all_finite(point, 3))
		return 0xFF000000UL;
	direction[0] = point[0] - fog.eye[0];
	direction[1] = point[1] - fog.eye[1];
	direction[2] = point[2] - fog.eye[2];
	distance = xr_sqrtf((direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2]));
	if (distance < 1e-4f)
		return 0xFF000000UL;
	direction[0] /= distance;
	direction[1] /= distance;
	direction[2] /= distance;
	through = transmittance(direction, distance);
	light_toward(direction, color);
	return (channel_byte(through) << 24) | (channel_byte(color[0]) << 16) | (channel_byte(color[1]) << 8) |
		channel_byte(color[2]);
}

float xr_fog_sky_through(const float *direction)
{
	return fog.active ? transmittance(direction, fog.thickness - fog.bias) : 1.0f;
}

unsigned long xr_fog_sky(const float *direction, unsigned long background)
{
	float unit[3], length, color[3], through, mixed[3];
	int channel;

	if (!fog.active || !direction)
		return background;
	length = xr_sqrtf((direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2]));
	if (length < 1e-6f)
		return background;
	unit[0] = direction[0] / length;
	unit[1] = direction[1] / length;
	unit[2] = direction[2] / length;
	/* the whole way: as far as the air goes (the bias given back) */
	through = transmittance(unit, fog.thickness - fog.bias);
	light_toward(unit, color);
	for (channel = 0; channel < 3; channel++)
	{
		const float behind = (float)((background >> (16 - 8 * channel)) & 0xFFUL) / 255.0f;

		mixed[channel] = through * behind + (1.0f - through) * color[channel];
	}
	/* (build 87) with the atmosphere's log: the sky's grid at the top left, top middle, middle and bottom middle */
	if (fog.sky_log)
	{
		const unsigned long call = fog.sky_calls++;

		if (call == 0 || call == 4 || call == 31 || call == 58)
			xr_log("fog: the sky's point %lu: toward (%d %d %d) thousandths, %d degrees up; %d thousandths through; behind "
				"%06lx, drawn %02lx%02lx%02lx", call, (int)(unit[0] * 1000.0f), (int)(unit[1] * 1000.0f),
				(int)(unit[2] * 1000.0f), (int)(asin((double)unit[2]) * 57.29578), (int)(through * 1000.0f),
				background & 0xFFFFFFUL, channel_byte(mixed[0]), channel_byte(mixed[1]), channel_byte(mixed[2]));
		if (call >= 58)
			fog.sky_log = 0;
	}
	return (background & 0xFF000000UL) | (channel_byte(mixed[0]) << 16) | (channel_byte(mixed[1]) << 8) |
		channel_byte(mixed[2]);
}
