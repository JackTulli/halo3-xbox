/*
XR_EMBLEM.H

(build 111; from JeBobs' pull request 2) A player's emblem as the engine's player_emblem shader draws it: the blue of the
background's picture is the background's shape; the green of the foreground's is the foreground's, its red a second
one's over it, each in a colour of its own. Before this an emblem was its background's picture alone. Included by
xr_game.c.
*/

/* the pixel stages' registers and input mappings: ALPHA for the alpha (in an alpha input, blue without it) */
#define E_C0 0x01UL
#define E_C1 0x02UL
#define E_V0 0x04UL
#define E_T0 0x08UL
#define E_T1 0x09UL
#define E_R0 0x0CUL
#define E_R1 0x0DUL
#define E_ALPHA 0x10UL
#define E_LESS 0x20UL       /* one less it */
#define E_ONE 0x20UL        /* (one less nothing) */
#define E_IN(a, b, c, d) ((a) << 24 | (b) << 16 | (c) << 8 | (d))
/* the outputs: a * b, c * d, their sum; the colours' products may be dot products */
#define E_AB(r) ((r) << 4)
#define E_CD(r) (r)
#define E_SUM(r) ((r) << 8)
#define E_DOTS 0x3000UL

static unsigned long emblem_color(float r, float g, float b)
{
	const float rgb[3] = { r, g, b };
	unsigned long word = 0xFF000000UL;
	int channel;

	for (channel = 0; channel < 3; channel++)
		word |= (unsigned long)((rgb[channel] < 0.0f ? 0.0f : rgb[channel] > 1.0f ? 1.0f : rgb[channel]) * 255.0f + 0.5f) <<
			(16 - 8 * channel);
	return word;
}

static void emblem_stage(struct xr_stage_setup *s, unsigned long color_in, unsigned long color_out, unsigned long alpha_in,
	unsigned long alpha_out)
{
	unsigned long *const words = s->stages[s->count++];

	words[0] = color_in;
	words[1] = alpha_in;
	words[2] = color_out;
	words[3] = alpha_out;
}

/* colors: the background's, the foreground's, the second foreground's. flags, as the game's emblem_info has them: 1 the
second foreground is left out, 2 the foregrounds are inverted, 4 the background is. The colour comes out times its alpha
(XR_BLEND_PREMULTIPLIED_ALPHA), where the engine divides by it for its alpha blend. The vertices' alpha: the opacity. */
static void emblem_setup(const float colors[3][3], long flags, struct xr_stage_setup *s)
{
	const unsigned long fore = E_T1 + (flags & 2 ? E_LESS : 0), back = E_T0 + (flags & 4 ? E_LESS : 0);

	memset(s, 0, sizeof(*s));
	/* R0: the foreground's shape, R1: the second's, R0.a: the background's */
	s->factors[0][0] = emblem_color(0.0f, 1.0f, 0.0f);
	s->factors[1][0] = emblem_color(flags & 1 ? 0.0f : 1.0f, 0.0f, 0.0f);
	emblem_stage(s, E_IN(fore, E_C0, fore, E_C1), E_AB(E_R0) | E_CD(E_R1) | E_DOTS, E_IN(back, E_ONE, 0, 0), E_AB(E_R0));
	/* R0: the foreground coloured, R1.a: what the two cover */
	s->factors[0][1] = emblem_color(colors[1][0], colors[1][1], colors[1][2]);
	emblem_stage(s, E_IN(E_C0, E_R0, 0, 0), E_AB(E_R0), E_IN(E_R0, E_ONE, E_R1, E_ONE), E_SUM(E_R1));
	/* R0: the second over it, T0.a: what they leave of the background */
	s->factors[0][2] = emblem_color(colors[2][0], colors[2][1], colors[2][2]);
	emblem_stage(s, E_IN(E_R0, E_R1 | E_LESS, E_C0, E_R1), E_SUM(E_R0),
		E_IN(E_R0 | E_ALPHA, E_R1 | E_ALPHA | E_LESS, 0, 0), E_AB(E_T0));
	s->factors[0][3] = emblem_color(colors[0][0], colors[0][1], colors[0][2]);
	emblem_stage(s, E_IN(E_C0, E_T0 | E_ALPHA, E_R0, E_ONE), E_SUM(E_R0),
		E_IN(E_R0 | E_ALPHA, E_ONE, E_R1 | E_ALPHA, E_ONE), E_SUM(E_R0));
	emblem_stage(s, E_IN(E_R0, E_V0 | E_ALPHA, 0, 0), E_AB(E_R0), E_IN(E_R0 | E_ALPHA, E_V0 | E_ALPHA, 0, 0), E_AB(E_R0));
	s->final0 = 0x0000000CUL;
	s->final1 = 0x00001C80UL;
}

static const void *emblem_foreground;
static struct xr_stage_setup emblem_stages;

void xr_game_set_emblem(const void *foreground_header, const float colors[3][3], long flags)
{
	emblem_foreground = foreground_header;
	emblem_setup(colors, flags, &emblem_stages);
}
