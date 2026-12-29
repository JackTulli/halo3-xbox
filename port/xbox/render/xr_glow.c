/*
XR_GLOW.C

The NV2A's pixel stages for a surface that is nothing but its glow (xr_glow.h): the Xbox 360's holograms and the
common shaders that only add light, by the engine's own formulas (its self-illumination, overlay and edge fade
shaders). check/glow_check.c runs the stages below against those formulas in linear light.

Every formula is a product and powers of linear light, so it is worked out on the display's values as it stands, with
two exceptions. Where the engine adds two lights (the three channels) the second goes over what the first leaves
(a + b * (1 - a)), which is near what the display shows of their sum, where a + b is far above it. The plasma's
difference is one of linear light: its noise maps are squared first unless they hold linear light.
*/

#include <string.h>

#include "xr_internal.h"

float powf(float base, float exponent);

/* the stages' registers and input mappings: red, green, blue as they are, ALPHA for the alpha (in an alpha input, blue
without it) */
#define ZERO 0x00UL
#define C0 0x01UL
#define C1 0x02UL
#define V0 0x04UL
#define T0 0x08UL      /* to T0 + 3 */
#define R0 0x0CUL
#define R1 0x0DUL
#define ALPHA 0x10UL
#define ONE_LESS 0x20UL
#define EXPAND 0x40UL  /* twice, less one */
#define ONE (ZERO | ONE_LESS)
#define MINUS_ONE (ZERO | EXPAND)
#define IN(a, b, c, d) ((a) << 24 | (b) << 16 | (c) << 8 | (d))
/* the outputs: a * b, c * d, their sum; the products of a stage's colours may be dot products */
#define AB_TO(r) ((r) << 4)
#define CD_TO(r) (r)
#define SUM_TO(r) ((r) << 8)
#define CD_DOT 0x1000UL
#define DOTS 0x3000UL
#define TIMES_2 0x10000UL
#define TIMES_4 0x20000UL
#define STAGES 8

/* the smallest cosine to the eye the edge fade takes (c[66].w), and what stands for the cosine without normals: a
sphere's mean */
#define FACING_LEAST 0.05f
#define FACING_MEAN (2.0f / 3.0f)

static void stage(struct xr_glow_setup *s, unsigned long color_in, unsigned long color_out, unsigned long alpha_in,
	unsigned long alpha_out)
{
	unsigned long *w = s->stages[s->count];

	if (s->count >= STAGES)
		return;
	w[0] = color_in;
	w[1] = alpha_in;
	w[2] = color_out;
	w[3] = alpha_out;
	s->count++;
}

/* the constants of the stage that comes next: a colour, 0 to 1 */
static void constant(struct xr_glow_setup *s, int which, float r, float g, float b)
{
	const float rgb[3] = { r, g, b };
	unsigned long word = 0xFF000000UL;
	int channel;

	for (channel = 0; channel < 3; channel++)
		word |= (unsigned long)((rgb[channel] < 0.0f ? 0.0f : rgb[channel] > 1.0f ? 1.0f : rgb[channel]) * 255.0f + 0.5f) <<
			(16 - 8 * channel);
	if (s->count < STAGES)
		s->factors[which][s->count] = word;
}

/* R0 (or, with first, the first map) times the vertex's colour, times the maps from map on, times factor: its doublings
as late as they can be, so that nothing is cut off at one before it is dimmed. The alpha: the alpha maps' product */
static void multiply(struct xr_glow_setup *s, const struct xr_glow *glow, int first, long map, unsigned long factor)
{
	const long colors = glow->alpha_from ? glow->alpha_from : glow->map_count;
	long left = 1 + (colors > map ? colors - map : 0), alpha = glow->alpha_from;
	unsigned long scales[STAGES], least;
	unsigned long other = V0;
	long step;

	for (step = map; step < colors; step++)
		if (glow->doubled >> step & 1)
			factor *= 2;
	/* (a stage more, times one, for what those cannot bring back) */
	for (step = 0, least = 1; step < left; step++)
		least *= 4;
	if (factor > least)
		left++;
	for (step = left - 1; step >= 0; step--)
	{
		scales[step] = factor >= 4 ? TIMES_4 : factor >= 2 ? TIMES_2 : 0;
		factor /= factor >= 4 ? 4 : factor >= 2 ? 2 : 1;
	}
	for (step = 0; step < left; step++)
	{
		unsigned long alpha_in = 0;

		if (alpha && alpha < glow->map_count)
		{
			alpha_in = IN(step ? R0 | ALPHA : V0 | ALPHA, (T0 + (unsigned long)alpha) | ALPHA, 0, 0);
			alpha++;
		}
		else if (!alpha && !step && glow->blend_mode == 3)
			alpha_in = IN(V0 | ALPHA, ONE, 0, 0);
		stage(s, IN(first && !step ? T0 : R0, other, 0, 0), AB_TO(R0) | scales[step], alpha_in, alpha_in ? AB_TO(R0) : 0);
		other = map + step < colors ? T0 + (unsigned long)(map + step) : ONE;
	}
	/* (more alpha maps than colour ones) */
	while (alpha && alpha < glow->map_count)
	{
		stage(s, 0, 0, IN(R0 | ALPHA, (T0 + (unsigned long)alpha) | ALPHA, 0, 0), AB_TO(R0));
		alpha++;
	}
}

/* R0: the first map to a power: between the two of 1 - (1 - m)^4 (for the powers below one), m, m^2, m^3, m^4 and m^8 it
lies between, mixed so that the middle of the range is right */
static void raise(struct xr_glow_setup *s, float power)
{
	const float x = power < 1.0f ? 0.25f : 0.7f;
	const float low = power < 1.0f ? 0.68359f : power < 2.0f ? x : power < 3.0f ? x * x : power < 4.0f ? x * x * x : x * x * x * x;
	const float high = power < 1.0f ? x : power < 2.0f ? x * x : power < 3.0f ? x * x * x : power < 4.0f ? x * x * x * x :
		x * x * x * x * x * x * x * x;
	float weight = (low - powf(x, power)) / (low - high);
	unsigned long from, to;     /* the lower power, the higher */

	weight = weight < 0.0f ? 0.0f : weight > 1.0f ? 1.0f : weight;
	if (power < 1.0f)
	{
		stage(s, IN(T0 | ONE_LESS, T0 | ONE_LESS, 0, 0), AB_TO(R0), 0, 0);
		stage(s, IN(R0, R0, 0, 0), AB_TO(R0), 0, 0);
		from = R0 | ONE_LESS;
		to = T0;
	}
	else
	{
		stage(s, IN(T0, T0, 0, 0), AB_TO(R0), 0, 0);
		from = T0;
		to = R0;
		if (power >= 2.0f && power < 4.0f)
		{
			/* the cube, and (from three on) the fourth power */
			stage(s, IN(R0, T0, R0, R0), AB_TO(R1) | (power >= 3.0f ? CD_TO(R0) : 0), 0, 0);
			from = power >= 3.0f ? R1 : R0;
			to = power >= 3.0f ? R0 : R1;
		}
		else if (power >= 4.0f)
		{
			stage(s, IN(R0, R0, 0, 0), AB_TO(R1), 0, 0);
			stage(s, IN(R1, R1, 0, 0), AB_TO(R0), 0, 0);
			from = R1;
			to = R0;
		}
	}
	constant(s, 0, weight, weight, weight);
	stage(s, IN(to, C0, from, C0 | ONE_LESS), SUM_TO(R0), 0, 0);
}

static int nearest_log2(float value, int least, int most)
{
	int k = 0;

	while (value > 1.41421356f && k < 16)
	{
		value *= 0.5f;
		k++;
	}
	return k > most ? most : k < least ? least : k;
}

/* the plasma, all eight stages at the most: d in R0's alpha, squared once a stage; as it reaches each colour's power
that colour goes over R1; in the two stages between, R0 becomes the mask (its square root, near enough:
1 - (1 - a)^2) times the vertex's colour. The final combiner multiplies the two, and a fourth map.
ponytail: the powers are the nearest a power of two reaches, at most 16 (32) for the thinnest line; the thinnest of all
(128 of linear light) are drawn a little wide */
static void plasma(struct xr_glow_setup *s, const struct xr_glow *glow, const float colors[3][3], unsigned long scale)
{
	unsigned long a = T0, b = T0 + 1;
	int at[3], last, step, color = 0, shared = 0;

	if ((glow->linear & 3) != 3)
	{
		stage(s, IN(T0, glow->linear & 1 ? ONE : T0, T0 + 1, glow->linear & 2 ? ONE : T0 + 1), AB_TO(R0) | CD_TO(R1), 0, 0);
		a = R0;
		b = R1;
	}
	/* a - b in the colour, b - a in the alpha (each input clamps below zero), then (1 - one) * (1 - the other) */
	stage(s, IN(a, ONE, b, MINUS_ONE), SUM_TO(R0), IN(a, MINUS_ONE, b, ONE), SUM_TO(R0));
	stage(s, 0, 0, IN(R0 | ONE_LESS, R0 | ALPHA | ONE_LESS, 0, 0), AB_TO(R0));
	last = STAGES - 1 - (int)s->count;
	at[2] = nearest_log2(glow->power[2] / 2.2f, 2, last);
	at[1] = nearest_log2(glow->power[1] / 2.2f, 1, at[2] - 1);
	at[0] = nearest_log2(glow->power[0] / 2.2f, 0, at[1] - 1);
	for (step = 0; color < 3 || shared < 2; step++)
	{
		unsigned long in = 0, out = 0;

		if (color < 3 && step == at[color])
		{
			constant(s, 0, colors[color][0], colors[color][1], colors[color][2]);
			in = color ? IN(R1, R0 | ALPHA | ONE_LESS, C0, R0 | ALPHA) : IN(C0, R0 | ALPHA, 0, 0);
			out = color ? SUM_TO(R1) : AB_TO(R1);
			color++;
		}
		else if (shared < 2)
		{
			in = shared ? IN(R0 | ONE_LESS, V0, 0, 0) : IN((T0 + 2) | ALPHA | ONE_LESS, (T0 + 2) | ALPHA | ONE_LESS, 0, 0);
			out = AB_TO(R0) | (shared ? scale : 0);
			shared++;
		}
		stage(s, in, out, IN(R0 | ALPHA, R0 | ALPHA, 0, 0), AB_TO(R0));
	}
	/* (0x0F: the product of the final combiner's fifth and sixth inputs) */
	s->final0 = IN(glow->map_count > 3 ? 0x0FUL : R0, R1, 0, 0);
	s->final1 = IN(R0, T0 + 3, R0 | ALPHA, 0x80UL);
}

void xr_glow_setup(const struct xr_glow *glow, float scale, int faces, struct xr_glow_setup *s)
{
	const int several = glow->kind == XR_GLOW_PLASMA || glow->kind == XR_GLOW_CHANNELS;
	const float power = glow->edge_power < -8.0f ? -8.0f : glow->edge_power > 32.0f ? 32.0f : glow->edge_power;
	const float most = powf(power < 0.0f && faces ? FACING_LEAST : faces ? 1.0f : FACING_MEAN, power);
	float colors[3][3], gain[3], largest = 0.0f;
	unsigned long factor;
	int channel, k;

	memset(s, 0, sizeof(*s));
	s->final0 = R0;
	s->final1 = 0x00001C80UL;

	/* ---------- the vertex's colour: the glow's at the edge, and what it gains toward the middle; over one, the stages
	bring it back twice or four times. The kinds of several colours keep those, brought under one, for the stages. */
	for (k = 0; k < 3; k++)
		for (channel = 0; channel < 3; channel++)
		{
			colors[k][channel] = glow->colors[k][channel] > 0.0f ? glow->colors[k][channel] : 0.0f;
			if (several && colors[k][channel] > largest)
				largest = colors[k][channel];
		}
	for (channel = 0; channel < 3; channel++)
	{
		gain[channel] = scale * (several ? largest : colors[0][channel]);
		for (k = 0; several && largest > 0.0f && k < 3; k++)
			colors[k][channel] /= largest;
	}
	largest = 0.0f;
	for (channel = 0; channel < 3; channel++)
	{
		const float middle = glow->edge[channel] + (glow->center[channel] - glow->edge[channel]) * most;

		s->edge[channel] = gain[channel] * (faces ? glow->edge[channel] : middle);
		s->difference[channel] = faces ? gain[channel] * (glow->center[channel] - glow->edge[channel]) : 0.0f;
		if (gain[channel] * middle > largest)
			largest = gain[channel] * middle;
		if (s->edge[channel] > largest)
			largest = s->edge[channel];
	}
	s->power = faces ? power : 0.0f;
	s->least = FACING_LEAST;
	/* (sixteen where multiply() takes it: a detail or two, and stages of its own; the other kinds bring back four) */
	for (factor = 1; largest > (float)factor && factor < (glow->kind == XR_GLOW_PLASMA || glow->kind >= XR_GLOW_TIMES_DIFFUSE ? 4UL : 16UL);)
		factor *= 2;
	for (channel = 0; channel < 3; channel++)
	{
		s->edge[channel] /= (float)factor;
		s->difference[channel] /= (float)factor;
	}

	/* ---------- the stages */
	switch (glow->kind)
	{
	case XR_GLOW_POWER:
		/* (a map of linear light: its power is that much less on the display) */
		{
			const float raised = glow->linear & 1 ? glow->power[0] / 2.2f : glow->power[0];
			const int plain = raised > 0.97f && raised < 1.03f;

			if (!plain)
				raise(s, raised);
			multiply(s, glow, plain, 1, factor);
		}
		break;
	case XR_GLOW_PLASMA:
		plasma(s, glow, (const float (*)[3])colors, factor > 2 ? TIMES_4 : factor > 1 ? TIMES_2 : 0);
		break;
	case XR_GLOW_CHANNELS:
		constant(s, 0, 1.0f, 0.0f, 0.0f);
		constant(s, 1, 0.0f, 1.0f, 0.0f);
		stage(s, IN(T0, C0, T0, C1), AB_TO(R0) | CD_TO(R1) | DOTS, IN(T0, ONE, 0, 0), AB_TO(R0));
		constant(s, 0, colors[0][0], colors[0][1], colors[0][2]);
		constant(s, 1, colors[1][0], colors[1][1], colors[1][2]);
		stage(s, IN(R0, C0, R1, C1), AB_TO(R0) | CD_TO(R1), 0, 0);
		stage(s, IN(R0, ONE, R1, R0 | ONE_LESS), SUM_TO(R0), 0, 0);
		constant(s, 0, colors[2][0], colors[2][1], colors[2][2]);
		stage(s, IN(C0, R0 | ALPHA, 0, 0), AB_TO(R1), 0, 0);
		stage(s, IN(R0, ONE, R1, R0 | ONE_LESS), SUM_TO(R0), 0, 0);
		multiply(s, glow, 0, 1, factor);
		break;
	case XR_GLOW_TIMES_DIFFUSE:
		/* the surface's own colour in R0; in its alpha how near white it goes: the glow's map (its green) twice less one,
		four times over: 0 to 15/16, 1 at 1 (the engine's ten times less nine, of linear light) */
		constant(s, 0, 0.0f, 1.0f, 0.0f);
		stage(s, IN(glow->map_count > 1 ? T0 + 1 : ONE, glow->map_count > 2 ? T0 + 2 : ONE, T0, C0), AB_TO(R0) | CD_TO(R1) | CD_DOT, 0, 0);
		constant(s, 0, colors[1][0], colors[1][1], colors[1][2]);
		stage(s, IN(R0, C0, 0, 0), AB_TO(R0) | (glow->doubled & 4 ? TIMES_2 : 0), IN(R1 | EXPAND, ONE, 0, 0), AB_TO(R0));
		stage(s, IN(T0, V0, 0, 0), AB_TO(R1), IN(R0 | ALPHA | EXPAND, ONE, 0, 0), AB_TO(R0));
		stage(s, 0, 0, IN(R0 | ALPHA | EXPAND, ONE, 0, 0), AB_TO(R0));
		stage(s, IN(R0, R0 | ALPHA | ONE_LESS, ONE, R0 | ALPHA), SUM_TO(R0), 0, 0);
		if (glow->map_count > 3)
			stage(s, IN(R0, T0 + 3, 0, 0), AB_TO(R0), 0, 0);
		stage(s, IN(R0, R1, 0, 0), AB_TO(R0) | (factor > 2 ? TIMES_4 : factor > 1 ? TIMES_2 : 0), 0, 0);
		break;
	case XR_GLOW_DETAIL_BLEND:
		stage(s, IN(T0 + 1, T0 | ALPHA | ONE_LESS, T0 + 2, T0 | ALPHA), SUM_TO(R0), 0, 0);
		/* (both details' doublings with the last) */
		stage(s, IN(R0, V0, 0, 0), AB_TO(R0), 0, 0);
		stage(s, IN(R0, T0, 0, 0), AB_TO(R0) | (factor > 2 ? TIMES_4 : factor > 1 ? TIMES_2 : 0), 0, 0);
		stage(s, IN(R0, T0 + 3, 0, 0), AB_TO(R0) | TIMES_4, 0, 0);
		break;
	default:
		multiply(s, glow, 1, 1, factor);
		break;
	}
}

/* A player's emblem (the engine's player_emblem shader): the blue of T0 is the background's shape; the green of T1 the
foreground's, its red a second one's over it. colors: the background's, the foreground's, the second's. flags, as the
game's emblem_info has them: 1 the second foreground is left out, 2 the foregrounds are inverted, 4 the background is.
The colour comes out times its alpha (XR_BLEND_PREMULTIPLIED_ALPHA), where the engine divides by it for its alpha
blend. V0.a: the opacity; it dims a half covered edge too, where the engine takes the smaller of the two. */
void xr_emblem_setup(const float colors[3][3], long flags, struct xr_glow_setup *s)
{
	const unsigned long fore = T0 + 1 + (flags & 2 ? ONE_LESS : 0), back = T0 + (flags & 4 ? ONE_LESS : 0);

	memset(s, 0, sizeof(*s));
	/* R0: the foreground's shape, R1: the second's, R0.a: the background's */
	constant(s, 0, 0.0f, 1.0f, 0.0f);
	constant(s, 1, flags & 1 ? 0.0f : 1.0f, 0.0f, 0.0f);
	stage(s, IN(fore, C0, fore, C1), AB_TO(R0) | CD_TO(R1) | DOTS, IN(back, ONE, 0, 0), AB_TO(R0));
	/* R0: the foreground coloured, R1.a: what the two cover */
	constant(s, 0, colors[1][0], colors[1][1], colors[1][2]);
	stage(s, IN(C0, R0, 0, 0), AB_TO(R0), IN(R0, ONE, R1, ONE), SUM_TO(R1));
	/* R0: the second over it, T0.a: what they leave of the background */
	constant(s, 0, colors[2][0], colors[2][1], colors[2][2]);
	stage(s, IN(R0, R1 | ONE_LESS, C0, R1), SUM_TO(R0), IN(R0 | ALPHA, R1 | ALPHA | ONE_LESS, 0, 0), AB_TO(T0));
	constant(s, 0, colors[0][0], colors[0][1], colors[0][2]);
	stage(s, IN(C0, T0 | ALPHA, R0, ONE), SUM_TO(R0), IN(R0 | ALPHA, ONE, R1 | ALPHA, ONE), SUM_TO(R0));
	stage(s, IN(R0, V0 | ALPHA, 0, 0), AB_TO(R0), IN(R0 | ALPHA, V0 | ALPHA, 0, 0), AB_TO(R0));
	s->final0 = 0x0000000CUL;
	s->final1 = 0x00001C80UL;
}
