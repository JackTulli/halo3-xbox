/*
XR_TRAILS.H

(Build 110) Halo 3's other effects that lived on the Xbox 360's GPU, which nothing drew here: trails (a 'cntl': what
falls burning, a rocket's or a plasma bolt's tail, wingtips), beams (a 'beam': a cannon's, the Ark's light, sentinels) and
light volumes (a 'ltvl': the glow of a plasma bolt, headlights, engines, gravity lifts). The game still decides where
each is and what its tags say of it (the hooks at the end of port/xbox/override/tu/blamlibxbox/contrails.cpp); here each
becomes a strip that faces the eye, in the sprites' vertices, program and combiners. Included by xr_particles.c.

A trail's points are kept here and age here. A light volume was a row of glowing sprites along its way: here one strip
with a round end at each side, as bright as the row was together.

HALO3_XBOX_STRIPS=0: none, as before; HALO3_XBOX_STRIPS_DEBUG=1: each new look in the log.
*/

#define STRIP_LOOKS 40                  /* (the 128 MB console's program: 48) */
#define STRIP_TRAILS 96
#define STRIP_POINTS 768
#define STRIP_RUNS 224
#define STRIP_KNOTS 28                  /* the points one trail is drawn through, at most */

struct strip_point
{
	unsigned char alive, temporary;
	short trail;
	short previous;
	unsigned short serial, previous_serial;
	float position[3], velocity[3];
	float age, inverse_lifespan;
	float length, size, start;
	float color[4];
};

static struct
{
	int setting;                         /* 0 not read, 1 on, 2 off */
	struct strip_point *points;
	long room, next, alive;
	struct
	{
		unsigned long key, used_frame;
		short look, last;
		unsigned short last_serial;
		float alpha, intensity;
	} trails[STRIP_TRAILS];
	struct
	{
		unsigned long key, used_frame;
		struct xr_game_strip_look data;
		int missing_logged;
	} looks[STRIP_LOOKS];
	struct
	{
		short look, row;
		unsigned long first, count;      /* sprites of the block, from its start */
	} runs[STRIP_RUNS];
	long run_count;
	int fires;                           /* the heads of far trails, for their glow (xr_flare.h: xr_game_far_fire) */
	float fire[8][3];
	unsigned short serial;
	unsigned long open;                  /* the frame + 1 whose view the last particles were drawn for */
	float eye[3], forward[3], up[3], left[3], seconds;
	unsigned long quads, trails_drawn, volumes, beams, dropped, unseen, frames;
} strips;

static int strips_on(void)
{
	if (!strips.setting)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_STRIPS");

		strips.setting = text && *text == '0' ? 2 : 1;
	}
	return strips.setting == 1 && xr_game_particle_limit() > 0;
}

/* the sprites' vertices left for strips past the particles'. On 64 MB none (32 KB more in every game): there the strips take
what the view's particles leave, half of the blocks at least in a game for one */
static unsigned long strips_vertices(void)
{
	return !strips_on() ? 0 : xr_game_particle_limit() > 128 ? 1536 : 0;
}

static int strips_debug(void)
{
	static int debug = -1;

	if (debug < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_STRIPS_DEBUG");

		debug = text && *text == '1';
	}
	return debug;
}

static int strips_start(void)
{
	static int tried;

	if (!tried)
	{
		const long room = xr_game_particle_limit() > 128 ? STRIP_POINTS : STRIP_POINTS / 3;

		tried = 1;
		strips.points = nx_physical_alloc(((unsigned long)room * sizeof(struct strip_point) + 4095UL) & ~4095UL, 0xffffffffUL,
			4096, PAGE_READWRITE);
		if (strips.points)
		{
			memset(strips.points, 0, (unsigned long)room * sizeof(struct strip_point));
			strips.room = room;
		}
		xr_log("strips: %ld points for trails (%lu KB; HALO3_XBOX_STRIPS=0: no trails, beams or light volumes)", strips.room,
			(unsigned long)room * sizeof(struct strip_point) / 1024);
	}
	return strips.room > 0;
}

static void strips_forget(void)
{
	if (strips.points)
		memset(strips.points, 0, (unsigned long)strips.room * sizeof(struct strip_point));
	memset(strips.trails, 0, sizeof(strips.trails));
	memset(strips.looks, 0, sizeof(strips.looks));
	strips.alive = strips.run_count = 0;
	strips.open = 0;
}

static int strip_look_find(unsigned long key)
{
	int index;

	for (index = 0; index < STRIP_LOOKS; index++)
	{
		if (strips.looks[index].key == key && strips.looks[index].used_frame)
			return index;
	}
	return -1;
}

int xr_game_strip_wants_look(unsigned long key)
{
	return strips_on() && strip_look_find(key) < 0;
}

static int strip_look_take(unsigned long key, const struct xr_game_strip_look *look)
{
	int index = strip_look_find(key), oldest = 0;

	if (index < 0)
	{
		if (!look)
			return -1;
		for (index = 1; index < STRIP_LOOKS; index++)
		{
			if (strips.looks[index].used_frame < strips.looks[oldest].used_frame)
				oldest = index;
		}
		index = oldest;
		strips.looks[index].key = key;
		strips.looks[index].data = *look;
		strips.looks[index].missing_logged = 0;
		if (strips_debug())
			xr_log("strips: look %d: tag %08lx, kind %ld, blend %ld, texture %s, alpha map %s, palette %s, fogged %ld; along %ld and %ld/1000, "
				"across %ld and %ld/1000; size %ld..%ld/1000, alpha %ld %ld %ld/1000, colour %ld %ld %ld/1000", index,
				(unsigned long)look->tag, look->kind, look->blend_mode, look->texture_header ? "yes" : "no",
				look->alpha_header ? "yes" : "no", look->palette_header ? "yes" : "no", look->fogged, (long)(look->tiling[0] * 1000.0f),
				(long)(look->scroll[0] * 1000.0f), (long)(look->tiling[1] * 1000.0f), (long)(look->scroll[1] * 1000.0f),
				(long)(look->size[0] * 1000.0f), (long)(look->size[SAMPLES - 1] * 1000.0f), (long)(look->alpha[0] * 1000.0f),
				(long)(look->alpha[SAMPLES / 2] * 1000.0f), (long)(look->alpha[SAMPLES - 1] * 1000.0f), (long)(look->color[0][0] * 1000.0f),
				(long)(look->color[1][0] * 1000.0f), (long)(look->color[2][0] * 1000.0f));
	}
	strips.looks[index].used_frame = xr_frame_count() + 1;
	return index;
}

/* a new point at a trail's head (the last one, when it was only there for a tick, makes way) */
void xr_game_trail_point(const struct xr_game_trail_point *source, const struct xr_game_strip_look *look)
{
	struct strip_point *point = NULL, *last = NULL;
	int trail, free_trail = -1, look_index;
	long tries, slot = -1;

	if (!strips_on() || !source || particles.map_generation != map_now() || !strips_start())
		return;
	for (trail = 0; trail < STRIP_TRAILS; trail++)
	{
		if (strips.trails[trail].key == source->trail)
			break;
		if (free_trail < 0 || strips.trails[trail].used_frame < strips.trails[free_trail].used_frame)
			free_trail = trail;
	}
	if (trail == STRIP_TRAILS)
	{
		/* (the one not added to for the longest; another's points end with it) */
		trail = free_trail;
		if (strips.trails[trail].key && strips.trails[trail].used_frame + 4 > xr_frame_count() + 1)
		{
			strips.dropped++;
			return;
		}
		strips.trails[trail].key = 0;
		strips.trails[trail].last = -1;
	}
	look_index = strip_look_take(source->look, look);
	if (look_index < 0)
		return;
	if (strips.trails[trail].key && strips.trails[trail].last >= 0 && strips.trails[trail].last < strips.room)
	{
		last = &strips.points[strips.trails[trail].last];
		if (!last->alive || last->serial != strips.trails[trail].last_serial)
			last = NULL;
	}
	if (last && last->temporary)
	{
		slot = strips.trails[trail].last;
		point = last;
	}
	else
	{
		for (tries = 0; tries < strips.room; tries++)
		{
			const long candidate = (strips.next + tries) % strips.room;

			if (!strips.points[candidate].alive)
			{
				slot = candidate;
				point = &strips.points[slot];
				strips.next = (slot + 1) % strips.room;
				break;
			}
		}
		if (!point)
		{
			strips.dropped++;
			return;
		}
		point->previous = last ? strips.trails[trail].last : (short)-1;
		point->previous_serial = last ? last->serial : 0;
		strips.serial = (unsigned short)(strips.serial + 1);
		point->serial = strips.serial;
		strips.alive++;
	}
	point->temporary = source->temporary != 0;
	/* (points nearer together than a trail seen from here can show: the head moves on instead) */
	if (!point->temporary && point->previous >= 0 && point->previous < strips.room)
	{
		const struct strip_point *before = &strips.points[point->previous];
		const float x = source->position[0] - before->position[0], y = source->position[1] - before->position[1];
		const float z = source->position[2] - before->position[2], a = source->position[0] - strips.eye[0];
		const float b = source->position[1] - strips.eye[1], c = source->position[2] - strips.eye[2];

		if (before->alive && before->serial == point->previous_serial && x * x + y * y + z * z < 0.0001f * (a * a + b * b + c * c))
			point->temporary = 1;
	}
	point->trail = (short)trail;
	memcpy(point->position, source->position, sizeof(point->position));
	memcpy(point->velocity, source->velocity, sizeof(point->velocity));
	point->age = 0.0f;
	point->inverse_lifespan = source->inverse_lifespan;
	point->length = source->length;
	point->size = source->size;
	point->start = source->start;
	memcpy(point->color, source->color, sizeof(point->color));
	point->alive = 1;
	strips.trails[trail].key = source->trail;
	strips.trails[trail].look = (short)look_index;
	strips.trails[trail].last = (short)slot;
	strips.trails[trail].last_serial = point->serial;
	strips.trails[trail].alpha = source->alpha;
	strips.trails[trail].intensity = source->intensity;
	strips.trails[trail].used_frame = xr_frame_count() + 1;
}

/* every point a step on, once a frame */
static void strips_advance(float step)
{
	long index;

	if (!strips.alive)
		return;
	for (index = 0; index < strips.room; index++)
	{
		struct strip_point *point = &strips.points[index];
		int axis;

		if (!point->alive)
			continue;
		point->age += point->inverse_lifespan * step;
		if (!(point->age < 1.0f) || point->trail < 0 || point->trail >= STRIP_TRAILS)
		{
			point->alive = 0;
			strips.alive--;
			continue;
		}
		for (axis = 0; axis < 3; axis++)
		{
			point->velocity[axis] += strips.looks[strips.trails[point->trail].look].data.acceleration[axis] * step;
			point->position[axis] += point->velocity[axis] * step;
		}
	}
}

/* ---------- strips into the sprites' vertices */

/* one place along a strip */
struct strip_knot
{
	float position[3], side[3];          /* side: half its width, across */
	float along;                         /* the texture's coordinate */
	float color[4], row, black;
};

static int strip_way(const struct xr_game_strip_look *look, int *blend)
{
	int mode = look->blend_mode >= 0 && look->blend_mode < XR_BLEND_COUNT ? (int)look->blend_mode : XR_BLEND_ALPHA;

	if (mode == XR_BLEND_ADD_SOURCE_TIMES_DESTINATION_ALPHA)
		mode = XR_BLEND_ADD_SOURCE_TIMES_SOURCE_ALPHA;
	if (mode == XR_BLEND_OPAQUE || mode == XR_BLEND_MOTION_BLUR_STATIC || mode == XR_BLEND_MOTION_BLUR_INHIBIT)
		mode = XR_BLEND_ALPHA;
	*blend = mode == XR_BLEND_ADD_SOURCE_TIMES_SOURCE_ALPHA ? XR_BLEND_ADDITIVE : mode;
	return mode == XR_BLEND_MULTIPLY ? SPRITE_MULTIPLIES : mode == XR_BLEND_DOUBLE_MULTIPLY ? SPRITE_MULTIPLIES_TWICE :
		mode == XR_BLEND_ADDITIVE || mode == XR_BLEND_MAXIMUM || mode == XR_BLEND_MULTIPLY_ADD || mode == XR_BLEND_PREMULTIPLIED_ALPHA ?
		(look->alpha_header ? SPRITE_ADDS_SHAPED : SPRITE_ADDS) : mode == XR_BLEND_ADD_SOURCE_TIMES_SOURCE_ALPHA ? SPRITE_ADDS_SHAPED :
		SPRITE_COVERS;
}

/* the quads between knots, written for the frame and noted as runs of one palette row. What adds more light than a colour
holds is drawn again: its middle goes to white and its edges keep the hue, as the Xbox 360's bright colours came out. */
static void strip_write(int look_index, const struct strip_knot *knots, long count, float down, float up_to)
{
	const struct xr_game_strip_look *look = &strips.looks[look_index].data;
	struct sprite_vertex *vertices = particles.vertices[xr_frame_count() & 1UL];
	unsigned long words[STRIP_KNOTS + 4], seconds[STRIP_KNOTS + 4];
	int blend, way = strip_way(look, &blend), pass, passes = 1;
	float most = 0.0f, base;
	long index;

	if (count < 2 || count > STRIP_KNOTS + 4)
		return;
	if (way == SPRITE_ADDS || way == SPRITE_ADDS_SHAPED)
	{
		for (index = 0; index < count; index++)
		{
			const float *color = knots[index].color;
			float value = color[0] > color[1] ? color[0] : color[1];

			value = (value > color[2] ? value : color[2]) * color[3];
			most = value > most ? value : most;
		}
		passes = most > 2.4f ? 3 : most > 1.3f ? 2 : 1;
	}
	for (index = 0; index < count; index++)
	{
		float color[4];

		memcpy(color, knots[index].color, sizeof(color));
		color[0] /= (float)passes;
		color[1] /= (float)passes;
		color[2] /= (float)passes;
		sprite_colors(color, way, knots[index].black, look->fogged ? xr_fog_at(knots[index].position) : 0xFF000000UL, &words[index],
			&seconds[index]);
	}
	base = (float)(long)knots[0].along;
	for (pass = 0; pass < passes; pass++)
	{
		for (index = 0; index + 1 < count; index++)
		{
			const struct strip_knot *ends[2] = { &knots[index], &knots[index + 1] };
			struct sprite_vertex quad[4] __attribute__((aligned(16)));
			const unsigned long first = particles.vertex_cursor / 4;
			long row;
			int corner, part;

			if (!((words[index] | words[index + 1]) >> 24) && way != SPRITE_ADDS)
				continue;
			if (way == SPRITE_ADDS && !((words[index] | words[index + 1]) & 0xFFFFFFUL))
				continue;
			if (particles.vertex_cursor + 4 > particles.vertex_room)
			{
				strips.dropped++;
				return;
			}
			row = 0;
			if (look->palette_header)
			{
				const float place = 0.5f * (ends[0]->row + ends[1]->row);

				/* (every third of the palette's sixteen rows: fewer draws) */
				row = 3 * (long)((place <= 0.0f ? 0.0f : place >= 1.0f ? 1.0f : place) * 5.0f + 0.5f);
			}
			for (corner = 0; corner < 4; corner++)
			{
				const struct strip_knot *knot = ends[corner == 1 || corner == 2];
				const float which = corner >= 2 ? 1.0f : -1.0f;

				quad[corner].x = knot->position[0] + knot->side[0] * which;
				quad[corner].y = knot->position[1] + knot->side[1] * which;
				quad[corner].z = knot->position[2] + knot->side[2] * which;
				quad[corner].u = knot->along - base;
				quad[corner].v = corner >= 2 ? up_to : down;
				quad[corner].color = words[index + (corner == 1 || corner == 2)];
				quad[corner].second = seconds[index + (corner == 1 || corner == 2)];
				quad[corner].corner[0] = (short)(corner == 1 || corner == 2);
				quad[corner].corner[1] = (short)(corner >= 2);
			}
			for (part = 0; part < 8; part++)
				stream_16((unsigned char *)(vertices + particles.vertex_cursor) + part * 16, (const unsigned char *)quad + part * 16);
			if (!strips.run_count || strips.runs[strips.run_count - 1].look != look_index ||
				(strips.runs[strips.run_count - 1].row != row && strips.run_count < STRIP_RUNS) ||
				strips.runs[strips.run_count - 1].first + strips.runs[strips.run_count - 1].count != first)
			{
				if (strips.run_count >= STRIP_RUNS)
				{
					strips.dropped++;
					return;
				}
				strips.runs[strips.run_count].look = (short)look_index;
				strips.runs[strips.run_count].row = (short)row;
				strips.runs[strips.run_count].first = first;
				strips.runs[strips.run_count].count = 0;
				strips.run_count++;
			}
			strips.runs[strips.run_count - 1].count++;
			particles.vertex_cursor += 4;
			strips.quads++;
		}
	}
}

/* across a way as the eye sees it, half as long as wide; 0: the way points at the eye */
static int strip_side(const float *place, const float *way, float half, float *side)
{
	const float x = strips.eye[0] - place[0], y = strips.eye[1] - place[1], z = strips.eye[2] - place[2];
	const float a = way[1] * z - way[2] * y, b = way[2] * x - way[0] * z, c = way[0] * y - way[1] * x;
	const float squared = a * a + b * b + c * c;

	if (!(squared > 1.0e-10f))
	{
		side[0] = side[1] = side[2] = 0.0f;
		return 0;
	}
	half /= xr_sqrtf(squared);
	side[0] = a * half;
	side[1] = b * half;
	side[2] = c * half;
	return 1;
}

static float strip_clock(float rate)
{
	const float place = strips.seconds * rate;

	return place - (float)(long)place;
}

/* a trail's points, from its head back */
static void strips_trails(void)
{
	int trail;

	strips.fires = 0;
	for (trail = 0; trail < STRIP_TRAILS; trail++)
	{
		const struct xr_game_strip_look *look;
		struct strip_knot knots[STRIP_KNOTS];
		const struct strip_point *chain[STRIP_KNOTS];
		long count = 0, index, slot = strips.trails[trail].last, steps = 0, skip = 1, total = 0;
		unsigned short serial = strips.trails[trail].last_serial;
		int seen = 0;

		if (!strips.trails[trail].key || slot < 0 || strips.trails[trail].look < 0 || strips.trails[trail].look >= STRIP_LOOKS)
			continue;
		look = &strips.looks[strips.trails[trail].look].data;
		/* (how many it has: past the knots' room every second, third... is drawn) */
		for (; slot >= 0 && slot < strips.room && strips.points[slot].alive && strips.points[slot].serial == serial && total < strips.room;
			serial = strips.points[slot].previous_serial, slot = strips.points[slot].previous)
			total++;
		if (total < 2)
			continue;
		skip = (total + STRIP_KNOTS - 2) / (STRIP_KNOTS - 1);
		slot = strips.trails[trail].last;
		serial = strips.trails[trail].last_serial;
		for (; slot >= 0 && slot < strips.room && strips.points[slot].alive && strips.points[slot].serial == serial && steps < total; steps++)
		{
			if ((steps % skip == 0 || steps == total - 1) && count < STRIP_KNOTS)
				chain[count++] = &strips.points[slot];
			serial = strips.points[slot].previous_serial;
			slot = strips.points[slot].previous;
		}
		if (count < 2)
			continue;
		strips.looks[strips.trails[trail].look].used_frame = xr_frame_count() + 1;
		for (index = 0; index < count; index++)
		{
			const struct strip_point *point = chain[index], *ahead = chain[index ? index - 1 : 0];
			const struct strip_point *behind = chain[index + 1 < count ? index + 1 : index];
			const float way[3] = { ahead->position[0] - behind->position[0], ahead->position[1] - behind->position[1],
				ahead->position[2] - behind->position[2] };
			const float width = sample(look->size, point->age);
			float fade = 1.0f;
			int channel;

			if (xr_game_particle_in_view(point->position, width + 1.0f))
				seen = 1;
			memcpy(knots[index].position, point->position, sizeof(knots[index].position));
			strip_side(point->position, way, width * 0.5f, knots[index].side);
			knots[index].along = point->length * look->tiling[0] + strip_clock(look->scroll[0]) + point->start;
			/* (nothing at the emitter, all of it some way behind: the tags' fade of the origin) */
			if (look->fade_range > 0.0f || look->fade_cutoff > 0.0f)
			{
				const float back = point->length;

				fade = look->fade_range > 0.0001f ? (back - look->fade_cutoff) / look->fade_range : back > look->fade_cutoff ? 1.0f : 0.0f;
				fade = fade < 0.0f ? 0.0f : fade > 1.0f ? 1.0f : fade;
			}
			for (channel = 0; channel < 3; channel++)
				knots[index].color[channel] = point->color[channel] * sample(look->color[channel], point->age) *
					strips.trails[trail].intensity;
			knots[index].color[3] = point->color[3] * sample(look->alpha, point->age) * fade * strips.trails[trail].alpha;
			knots[index].row = sample(look->row, point->age);
			knots[index].black = sample(look->black, point->age);
		}
		if (!seen)
		{
			strips.unseen++;
			continue;
		}
		if (strips.fires < 8)
			memcpy(strips.fire[strips.fires++], chain[0]->position, sizeof(strips.fire[0]));
		/* (from the back, whose coordinates are the smallest) */
		for (index = 0; index < count / 2; index++)
		{
			const struct strip_knot swapped = knots[index];

			knots[index] = knots[count - 1 - index];
			knots[count - 1 - index] = swapped;
		}
		strip_write(strips.trails[trail].look, knots, count, strip_clock(look->scroll[1]),
			strip_clock(look->scroll[1]) + look->tiling[1]);
		strips.trails_drawn++;
	}
}

int xr_game_strips_open(void)
{
	return strips_on() && particles.ready && strips.open == xr_frame_count() + 1;
}

/* a beam or a light volume of this view, handed over by the game's hook after xr_game_particles_draw */
void xr_game_strip(const struct xr_game_strip *strip, const struct xr_game_strip_look *look)
{
	struct strip_knot knots[STRIP_KNOTS + 2];
	float origin[3], way[3], tilt[3], middle[3], ahead, sine, bright = 1.0f, scale;
	int look_index, axis;
	long index, count;

	if (!strip || !xr_game_strips_open() || strip->count < 2 || strip->count > XR_GAME_STRIP_PLACES)
		return;
	look_index = strip_look_take(strip->look, look);
	if (look_index < 0)
		return;
	look = &strips.looks[look_index].data;
	memcpy(origin, strip->origin, sizeof(origin));
	memcpy(way, strip->way, sizeof(way));
	if (strip->camera)
	{
		for (axis = 0; axis < 3; axis++)
		{
			origin[axis] = strips.eye[axis] + strips.forward[axis] * strip->origin[0] + strips.left[axis] * strip->origin[1] +
				strips.up[axis] * strip->origin[2];
			way[axis] = strips.forward[axis] * strip->way[0] + strips.left[axis] * strip->way[1] + strips.up[axis] * strip->way[2];
		}
	}
	for (axis = 0; axis < 3; axis++)
		middle[axis] = origin[axis] + way[axis] * (strip->offset + strip->length * 0.5f);
	if (!xr_game_particle_in_view(middle, strip->length * 0.5f + strip->width[0] + strip->profile_length))
	{
		strips.unseen++;
		return;
	}
	count = strip->count;
	if (look->kind == 1)
	{
		for (index = 0; index < count; index++)
		{
			const float share = (float)index / (float)(count - 1), at = strip->length * share;
			struct strip_knot *knot = &knots[index];

			for (axis = 0; axis < 3; axis++)
				knot->position[axis] = origin[axis] + way[axis] * (strip->offset + at);
			strip_side(knot->position, way, strip->width[index] * 0.5f, knot->side);
			knot->along = (strip->offset + at) * look->tiling[0] + strip_clock(look->scroll[0]) + strip->start;
			memcpy(knot->color, strip->color[index], sizeof(knot->color));
			knot->row = strip->row[index];
			knot->black = strip->black[index];
			if (look->fade_range > 0.0f || look->fade_cutoff > 0.0f)
			{
				const float fade = look->fade_range > 0.0001f ? (at - look->fade_cutoff) / look->fade_range : at > look->fade_cutoff;

				knot->color[3] *= fade < 0.0f ? 0.0f : fade > 1.0f ? 1.0f : fade;
			}
		}
		if (strip->reversed)
			for (index = 0; index < count; index++)
				knots[index].along = -knots[index].along;
		scale = knots[0].along < knots[count - 1].along ? knots[0].along : knots[count - 1].along;
		scale = (float)((long)scale - 1);
		for (index = 0; index < count; index++)
			knots[index].along -= scale;
		strip_write(look_index, knots, count, strip_clock(look->scroll[1]), strip_clock(look->scroll[1]) + look->tiling[1]);
		strips.beams++;
		return;
	}
	/* a light volume: how much of its way the eye sees from the side */
	for (axis = 0; axis < 3; axis++)
		tilt[axis] = middle[axis] - strips.eye[axis];
	ahead = xr_sqrtf(tilt[0] * tilt[0] + tilt[1] * tilt[1] + tilt[2] * tilt[2]);
	if (!(ahead > 0.02f))
		return;
	scale = (tilt[0] * way[0] + tilt[1] * way[1] + tilt[2] * way[2]) / ahead;
	sine = xr_sqrtf(scale * scale < 1.0f ? 1.0f - scale * scale : 0.0f);
	/* the way as it lies across the view, for the ends' roundness */
	for (axis = 0; axis < 3; axis++)
		tilt[axis] = way[axis] - tilt[axis] / ahead * scale;
	if (sine < 0.05f)
		memcpy(tilt, strips.up, sizeof(tilt));
	else
		for (axis = 0; axis < 3; axis++)
			tilt[axis] /= sine;
	for (index = 0; index < count; index++)
	{
		const float share = (float)index / (float)(count - 1), width = strip->width[index];
		const float reach = width + (strip->profile_length - width) * sine;
		struct strip_knot *knot = &knots[index + 1];
		float overlap, spacing;

		for (axis = 0; axis < 3; axis++)
			knot->position[axis] = origin[axis] + way[axis] * (strip->offset + strip->length * share);
		/* (across the view and the way; for a way at the eye, across the way the ends lie) */
		strip_side(knot->position, sine < 0.05f ? tilt : way, width * 0.5f, knot->side);
		knot->along = 0.5f;
		memcpy(knot->color, strip->color[index], sizeof(knot->color));
		/* how many of the row's sprites lie over each other here */
		spacing = strip->length * sine / strip->profiles;
		overlap = 0.45f * reach / (spacing > 0.0001f ? spacing : 0.0001f);
		overlap = overlap < 1.0f ? 1.0f : overlap > strip->profiles ? strip->profiles : overlap;
		bright = xr_game_volume_share((unsigned long)look->tag) * overlap * (strip->brightness_ratio + (1.0f - strip->brightness_ratio) * sine);
		knot->color[0] *= bright;
		knot->color[1] *= bright;
		knot->color[2] *= bright;
		knot->row = strip->row[index];
		knot->black = strip->black[index];
	}
	/* the round ends */
	knots[0] = knots[1];
	knots[count + 1] = knots[count];
	knots[0].along = 0.0f;
	knots[count + 1].along = 1.0f;
	{
		const float first = 0.5f * (strip->width[0] + (strip->profile_length - strip->width[0]) * sine);
		const float last = 0.5f * (strip->width[count - 1] + (strip->profile_length - strip->width[count - 1]) * sine);

		for (axis = 0; axis < 3; axis++)
		{
			knots[0].position[axis] -= tilt[axis] * first;
			knots[count + 1].position[axis] += tilt[axis] * last;
		}
	}
	strip_write(look_index, knots, count + 2, 0.0f, 1.0f);
	strips.volumes++;
}

/* the state for a look, and its runs */
static void strips_look_draw(int look_index)
{
	const struct xr_game_strip_look *look = &strips.looks[look_index].data;
	const struct xr_viewport *viewport = xr_viewport();
	const float *view_projection = xr_game_view_projection();
	static struct xr_texture sheet_copy;
	struct xr_texture *texture, *alpha_texture = NULL;
	float constants[SPRITE_CONSTANT_COUNT][4], half_width, half_height, depth_low, depth_range;
	unsigned long formats[XR_SLOT_COUNT], offsets[XR_SLOT_COUNT], base, palette_width = 0, palette_height = 0;
	int blend, way = strip_way(look, &blend), palettized, ramp, address;
	long index;

	if (!view_projection || viewport->right <= viewport->left || viewport->bottom <= viewport->top)
		return;
	texture = look->texture_header ? xr_bitmap_texture_capped(look->texture_header, 256) : NULL;
	if (texture && look->alpha_header)
	{
		alpha_texture = xr_bitmap_texture_capped(look->alpha_header, 256);
		texture = xr_bitmap_texture_capped(look->texture_header, 256);
		if (alpha_texture && alpha_texture->linear)
			alpha_texture = NULL;
	}
	if (!texture || (look->alpha_header && !alpha_texture))
	{
		if (!strips.looks[look_index].missing_logged)
		{
			unsigned long format = 0;
			const void *header = texture ? look->alpha_header : look->texture_header;

			strips.looks[look_index].missing_logged = 1;
			xr_log("strips: no pixels for tag %08lx (%d, format %lu): not drawn", (unsigned long)look->tag,
				header ? xr_bitmap_texture_missing(header, &format) : 1, format);
		}
		return;
	}
	palettized = look->palette_header && !texture->linear && (texture->format == XR_FORMAT_L8 ||
		texture->format == XR_FORMAT_AL8 || texture->format == XR_FORMAT_A8) &&
		xr_bitmap_console_size(look->palette_header, &palette_width, &palette_height) && palette_width <= 256;
	ramp = !palettized && !look->palette_header && look->linear_base && way == SPRITE_COVERS && !texture->linear &&
		(texture->format == XR_FORMAT_L8 || texture->format == XR_FORMAT_AL8);

	memcpy(constants[0], view_projection, 16 * sizeof(float));
	half_width = (float)(viewport->right - viewport->left) * 0.5f;
	half_height = (float)(viewport->bottom - viewport->top) * 0.5f;
	depth_low = viewport->min_depth * xr_depth_scale();
	depth_range = (viewport->max_depth - viewport->min_depth) * xr_depth_scale();
	constants[4][0] = half_width;
	constants[4][1] = -half_height;
	constants[4][2] = -depth_range;
	constants[4][3] = 0.0f;
	constants[5][0] = (float)viewport->left + half_width + SPRITE_PIXEL_CENTER;
	constants[5][1] = (float)viewport->top + half_height + SPRITE_PIXEL_CENTER;
	constants[5][2] = depth_low + depth_range;
	constants[5][3] = 0.0f;
	constants[6][0] = 1.0f;
	constants[6][1] = 0.0f;
	constants[6][2] = 0.0f;
	constants[6][3] = 1.0f;

	xr_state_overlay_program(program_sprite, sizeof(program_sprite) / sizeof(program_sprite[0]));
	xr_state_constants(SPRITE_CONSTANT_FIRST, &constants[0][0], SPRITE_CONSTANT_COUNT);
	xr_state_depth(XR_DEPTH_READ);
	xr_state_cull(XR_CULL_NONE);
	xr_state_alpha_test(-1);
	xr_state_blend(blend);
	xr_state_fog(XR_FOG_NONE, 0);
	sprite_combiners(way, alpha_texture ? 1 : 0);
	for (index = 0; index < XR_SLOT_COUNT; index++)
	{
		formats[index] = XR_SLOT_DISABLED;
		offsets[index] = 0;
	}
	base = particles.vertices_physical[xr_frame_count() & 1UL];
	formats[XR_SLOT_POSITION] = XR_SLOT_FLOATS(3, sizeof(struct sprite_vertex));
	formats[XR_SLOT_TEXCOORD0] = XR_SLOT_FLOATS(2, sizeof(struct sprite_vertex));
	formats[XR_SLOT_DIFFUSE] = XR_SLOT_COLOR(sizeof(struct sprite_vertex));
	formats[XR_SLOT_SPECULAR] = XR_SLOT_COLOR(sizeof(struct sprite_vertex));
	formats[XR_SLOT_TEXCOORD1] = XR_SLOT_SHORTS(2, sizeof(struct sprite_vertex));
	xr_texture_touch(texture);
	if (alpha_texture)
		xr_texture_touch(alpha_texture);
	address = look->kind == 2 || texture->linear ? XR_ADDRESS_CLAMP : XR_ADDRESS_WRAP;
	xr_state_texture(1, alpha_texture, XR_FILTER_LINEAR, address, address == XR_ADDRESS_WRAP && look->tiling[1] > 1.01f ? address :
		XR_ADDRESS_CLAMP);
	xr_state_texture(2, NULL, 0, 0, 0);
	xr_state_texture(3, NULL, 0, 0, 0);
	for (index = 0; index < strips.run_count; index++)
	{
		unsigned long palette, first, left;

		if (strips.runs[index].look != look_index)
			continue;
		palette = palettized ? palette_for(look->palette_header, strips.runs[index].row + (look->linear_palette && way == SPRITE_COVERS ?
			RAMP_ROW : 0), palette_width, palette_height) : ramp ? palette_for(NULL, texture->format == XR_FORMAT_L8, 256, 1) : 0;
		sheet_copy = *texture;
		if (palette)
		{
			sheet_copy.format_word = (sheet_copy.format_word & ~0xFF00UL) | 0x0B00UL;
			xr_push_end(xr_push1(xr_push_begin(2), NV097_SET_TEXTURE_PALETTE, palette));
		}
		xr_state_texture(0, &sheet_copy, XR_FILTER_LINEAR, address, address == XR_ADDRESS_WRAP && look->tiling[1] > 1.01f ? address :
			XR_ADDRESS_CLAMP);
		first = strips.runs[index].first;
		for (left = strips.runs[index].count; left; )
		{
			const unsigned long some = left > PARTICLES_MAXIMUM ? PARTICLES_MAXIMUM : left;

			offsets[XR_SLOT_POSITION] = base + first * 4 * sizeof(struct sprite_vertex);
			offsets[XR_SLOT_TEXCOORD0] = offsets[XR_SLOT_POSITION] + 12;
			offsets[XR_SLOT_DIFFUSE] = offsets[XR_SLOT_POSITION] + 20;
			offsets[XR_SLOT_SPECULAR] = offsets[XR_SLOT_POSITION] + 24;
			offsets[XR_SLOT_TEXCOORD1] = offsets[XR_SLOT_POSITION] + 28;
			xr_state_forget_fetched_vertices();
			xr_state_vertex_arrays(formats, offsets);
			sprite_triangles(0, some);
			xr_game_count_draw();
			first += some;
			left -= some;
		}
	}
}

/* what was handed over since xr_game_particles_draw, and the trails: what covers first, then what adds its light */
void xr_game_strips_draw(void)
{
	unsigned long long before;
	int pass, look_index, blend;

	if (!xr_game_strips_open() || !xr_in_frame())
		return;
	before = nx_microseconds();
	if (strips.alive > 1)
		strips_trails();
	if (strips.run_count)
	{
		unsigned char used[STRIP_LOOKS];
		long index;

		__asm__ __volatile__("sfence" ::: "memory");
		memset(used, 0, sizeof(used));
		for (index = 0; index < strips.run_count; index++)
			used[strips.runs[index].look] = 1;
		for (pass = 0; pass < 2; pass++)
		{
			for (look_index = 0; look_index < STRIP_LOOKS; look_index++)
			{
				if (used[look_index])
				{
					const int way = strip_way(&strips.looks[look_index].data, &blend);

					if ((way == SPRITE_ADDS || way == SPRITE_ADDS_SHAPED) == (pass == 1))
						strips_look_draw(look_index);
				}
			}
		}
	}
	for (pass = 0; pass < strips.fires; pass++)
		xr_game_far_fire(strips.fire[pass]);
	strips.fires = 0;
	strips.run_count = 0;
	strips.open = 0;
	particles.microseconds += (unsigned long)(nx_microseconds() - before);
	if (++strips.frames >= log_frames())
	{
		xr_log("strips: in %lu views: %lu trails, %lu beams, %lu light volumes drawn, %lu quads a view, %lu out of sight, %lu without room; "
			"%ld points alive", strips.frames, strips.trails_drawn, strips.beams, strips.volumes, strips.quads / strips.frames, strips.unseen,
			strips.dropped, strips.alive);
		strips.frames = strips.trails_drawn = strips.beams = strips.volumes = strips.quads = strips.unseen = strips.dropped = 0;
	}
}
