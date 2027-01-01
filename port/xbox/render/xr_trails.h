/*
XR_TRAILS.H

Trails ('cntl': what falls burning, a rocket's or a plasma bolt's tail, wingtips), beams ('beam': a cannon's, the Ark's
light, sentinels) and light volumes ('ltvl': a plasma bolt's glow, headlights, engines, gravity lifts). The Xbox 360 moved
and drew them on its GPU; here the game hands them over (the hook at the end of
port/xbox/override/tu/blamlibxbox/contrails.cpp) and each becomes quads among the sprites' vertices, drawn as sprites are.
Included by xr_particles.c.

The shapes and the numbers are the engine's shaders' (contrail_render.hlsl, contrail_update.hlsl, beam.fx,
light_volume.fx). A trail's points are kept and moved here, as the memory export kept them there. A light volume is a row
of round sprites whose alpha its shader divides by how many lie over each other, so that it is as bright from every side
and at any density: the row drawn here is as thin as that allows.

HALO3_XBOX_STRIPS=0: none; HALO3_XBOX_PARTICLES_DEBUG=1 logs each new look.
*/

#define STRIP_LOOKS 24
#define STRIP_TRAILS 64
#define STRIP_KNOTS 28                  /* the points one trail is drawn through, at most */
#define STRIP_SIDES 8                   /* ponytail: a tube of more sides is drawn with these */
#define STRIP_VOLUME_SPRITES 16
#define STRIP_VOLUME_OVERDRAW 3.0f      /* sprites over each other along a light volume: enough for no beads to show */

struct strip_point
{
	unsigned char alive, temporary;
	short trail, previous;
	unsigned short serial, previous_serial;
	float position[3], velocity[3];
	float age, inverse_lifespan, length;
	float color[4];
};

struct strip_trail
{
	unsigned long key, used_frame;
	short look, last;
	unsigned short last_serial;
	float alpha, intensity, offset[2];
};

struct strip_look
{
	unsigned long key, used_frame;
	struct xr_game_strip_look data;
	int missing_logged;
};

struct strip_memory
{
	struct strip_look looks[STRIP_LOOKS];
	struct strip_trail trails[STRIP_TRAILS];
	struct strip_point points[];
};

static struct
{
	int setting;                         /* 0 not read, 1 on, 2 off (or no memory) */
	struct strip_memory *memory;         /* of the first one's making */
	long room, next, alive;
	unsigned short serial;
	unsigned long open;                  /* the frame + 1 whose view the last particles were drawn for */
	float eye[3], forward[3], left[3], up[3];
	const float *view_projection;
	/* the quads written and not yet drawn, all of one look */
	int look;                            /* -1: none */
	struct sprite_source source;
	unsigned long first, count;
	unsigned char rows[PARTICLES_MAXIMUM];
	unsigned long frames, quads, trails, beams, volumes, dropped;
} strips = { .look = -1 };

static int strips_on(void)
{
	if (!strips.setting)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_STRIPS");

		strips.setting = (text && *text == '0') || xr_game_particle_limit() <= 0 ? 2 : 1;
	}
	return strips.setting == 1;
}

static int strips_start(void)
{
	if (!strips.memory)
	{
		const unsigned long bytes = particles.limit > 128 ? 64UL * 1024 : 24UL * 1024;

		strips.memory = nx_physical_alloc(bytes, 0xffffffffUL, 4096, PAGE_READWRITE);
		if (!strips.memory)
		{
			strips.setting = 2;
			xr_log("strips: no memory for %lu KB of trails: no trails, beams or light volumes", bytes / 1024);
			return 0;
		}
		memset(strips.memory, 0, bytes);
		strips.room = (long)((bytes - sizeof(struct strip_memory)) / sizeof(struct strip_point));
		xr_log("strips: %lu KB for %ld points of trails (HALO3_XBOX_STRIPS=0: no trails, beams or light volumes)", bytes / 1024,
			strips.room);
	}
	return 1;
}

/* another map's */
static void strips_forget(void)
{
	if (strips.memory)
		memset(strips.memory, 0, sizeof(struct strip_memory) + (unsigned long)strips.room * sizeof(struct strip_point));
	strips.alive = 0;
	strips.open = 0;
	strips.look = -1;
	strips.count = 0;
}

static int strip_look_find(unsigned long key)
{
	int index;

	for (index = 0; strips.memory && index < STRIP_LOOKS; index++)
	{
		if (strips.memory->looks[index].key == key && strips.memory->looks[index].used_frame)
			return index;
	}
	return -1;
}

int xr_game_strip_wants_look(unsigned long key)
{
	return strips_on() && strip_look_find(key) < 0;
}

/* a look's place, made of what the hook brought if it is new; -1: none (all are in use) */
static int strip_look_take(unsigned long key, const struct xr_game_strip_look *data)
{
	const unsigned long now = xr_frame_count() + 1;
	int index = strip_look_find(key), oldest = 0;

	if (index < 0)
	{
		struct strip_look *look;

		if (!data)
			return -1;
		for (index = 1; index < STRIP_LOOKS; index++)
		{
			if (strips.memory->looks[index].used_frame < strips.memory->looks[oldest].used_frame)
				oldest = index;
		}
		index = oldest;
		look = &strips.memory->looks[index];
		if (look->used_frame && look->used_frame + 1 >= now)
			return -1;
		look->key = key;
		look->data = *data;
		look->missing_logged = 0;
		if (debug_looks())
			xr_log("strips: look %d: tag %08lx, kind %ld, shape %ld of %ld sides, blend %ld, alpha map %s, palette %s; along %ld and %ld/1000, "
				"across %ld and %ld/1000; size %ld..%ld, alpha %ld %ld %ld, colour %ld %ld %ld/1000", index, (unsigned long)data->tag,
				data->kind, data->shape, data->sides, data->blend_mode, data->alpha_header ? "yes" : "no",
				data->palette_header ? "yes" : "no", (long)(data->tiling[0] * 1000.0f), (long)(data->scroll[0] * 1000.0f),
				(long)(data->tiling[1] * 1000.0f), (long)(data->scroll[1] * 1000.0f), (long)(data->size[0] * 1000.0f),
				(long)(data->size[SAMPLES - 1] * 1000.0f), (long)(data->alpha[0] * 1000.0f), (long)(data->alpha[SAMPLES / 2] * 1000.0f),
				(long)(data->alpha[SAMPLES - 1] * 1000.0f), (long)(data->color[0][0] * 1000.0f), (long)(data->color[1][0] * 1000.0f),
				(long)(data->color[2][0] * 1000.0f));
	}
	strips.memory->looks[index].used_frame = now;
	return index;
}

/* a new point at a trail's head (the last one, when it was only there for a tick, makes way) */
void xr_game_trail_point(const struct xr_game_trail_point *source, const struct xr_game_strip_look *look)
{
	const unsigned long now = xr_frame_count() + 1;
	struct strip_point *point = NULL, *last = NULL;
	struct strip_trail *trail = NULL, *oldest = NULL;
	int look_index, index;
	long tries, slot = -1;

	if (!source || !strips_on() || particles.map_generation != map_now() || !strips_start())
		return;
	for (index = 0; index < STRIP_TRAILS && !trail; index++)
	{
		struct strip_trail *candidate = &strips.memory->trails[index];

		if (candidate->key == source->trail)
			trail = candidate;
		else if (!oldest || candidate->used_frame < oldest->used_frame)
			oldest = candidate;
	}
	if (!trail)
	{
		/* (the one not added to for the longest; its points end with it) */
		if (oldest->key && oldest->used_frame + 4 > now)
		{
			strips.dropped++;
			return;
		}
		trail = oldest;
		trail->key = 0;
		trail->last = -1;
	}
	look_index = strip_look_take(source->look, look);
	if (look_index < 0)
		return;
	if (trail->key && trail->last >= 0)
	{
		last = &strips.memory->points[trail->last];
		if (!last->alive || last->serial != trail->last_serial)
			last = NULL;
	}
	if (last && last->temporary)
	{
		slot = trail->last;
		point = last;
	}
	else
	{
		for (tries = 0; tries < strips.room && !point; tries++)
		{
			const long candidate = (strips.next + tries) % strips.room;

			if (!strips.memory->points[candidate].alive)
			{
				slot = candidate;
				point = &strips.memory->points[slot];
			}
		}
		if (!point)
		{
			strips.dropped++;
			return;
		}
		strips.next = (slot + 1) % strips.room;
		point->previous = last ? trail->last : (short)-1;
		point->previous_serial = last ? last->serial : 0;
		point->serial = ++strips.serial;
		strips.alive++;
	}
	point->alive = 1;
	point->temporary = source->temporary != 0;
	/* (nearer the point before than the eye could tell apart, a hundredth of the way to it: the head moves on instead) */
	if (!point->temporary && point->previous >= 0)
	{
		const struct strip_point *before = &strips.memory->points[point->previous];
		const float x = source->position[0] - before->position[0], y = source->position[1] - before->position[1];
		const float z = source->position[2] - before->position[2], a = source->position[0] - strips.eye[0];
		const float b = source->position[1] - strips.eye[1], c = source->position[2] - strips.eye[2];

		if (before->alive && before->serial == point->previous_serial && x * x + y * y + z * z < 0.0001f * (a * a + b * b + c * c))
			point->temporary = 1;
	}
	point->trail = (short)(trail - strips.memory->trails);
	memcpy(point->position, source->position, sizeof(point->position));
	memcpy(point->velocity, source->velocity, sizeof(point->velocity));
	point->age = 0.0f;
	point->inverse_lifespan = source->inverse_lifespan;
	point->length = source->length;
	memcpy(point->color, source->color, sizeof(point->color));
	trail->key = source->trail;
	trail->look = (short)look_index;
	trail->last = (short)slot;
	trail->last_serial = point->serial;
	trail->alpha = source->alpha;
	trail->intensity = source->intensity;
	memcpy(trail->offset, source->offset, sizeof(trail->offset));
	trail->used_frame = now;
}

/* every point a step on, once a frame (contrail_update.hlsl) */
static void strips_advance(float step)
{
	long index;

	if (++strips.frames >= log_frames())
	{
		if (strips.quads || strips.dropped)
			xr_log("strips: %lu trails, %lu beams and %lu light volumes in %lu frames, %lu quads a frame, %lu without room; %ld points alive",
				strips.trails, strips.beams, strips.volumes, strips.frames, strips.quads / strips.frames, strips.dropped, strips.alive);
		strips.frames = strips.quads = strips.trails = strips.beams = strips.volumes = strips.dropped = 0;
	}
	for (index = 0; strips.alive && index < strips.room; index++)
	{
		struct strip_point *point = &strips.memory->points[index];
		const float *acceleration;
		int axis;

		if (!point->alive)
			continue;
		point->age += point->inverse_lifespan * step;
		if (!(point->age < 1.0f))
		{
			point->alive = 0;
			strips.alive--;
			continue;
		}
		acceleration = strips.memory->looks[strips.memory->trails[point->trail].look].data.acceleration;
		for (axis = 0; axis < 3; axis++)
		{
			point->position[axis] += point->velocity[axis] * step;
			point->velocity[axis] += acceleration[axis] * step;
		}
	}
}

/* a view whose particles were drawn: its strips may come */
static void strips_view(const float *eye, const float *forward, const float *left, const float *up, const float *view_projection)
{
	if (!strips_on())
		return;
	memcpy(strips.eye, eye, sizeof(strips.eye));
	memcpy(strips.forward, forward, sizeof(strips.forward));
	memcpy(strips.left, left, sizeof(strips.left));
	memcpy(strips.up, up, sizeof(strips.up));
	strips.view_projection = view_projection;
	strips.open = xr_frame_count() + 1;
}

int xr_game_strips_open(void)
{
	return strips.open == xr_frame_count() + 1 && xr_in_frame();
}

/* ---------- quads */

/* what was written, drawn */
static void strips_flush(void)
{
	if (strips.count)
		strips.quads += sprites_submit(&strips.source, 0, particles.vertices[xr_frame_count() & 1UL] + strips.first, strips.rows,
			strips.count, strips.view_projection);
	strips.count = 0;
	strips.look = -1;
}

/* the quads that follow are this look's; 0: it cannot be drawn */
static int strips_begin(int index)
{
	static struct look material;       /* (its headers and blend, as the particles' own code asks for them) */
	struct strip_look *look = &strips.memory->looks[index];

	if (strips.look == index)
		return 1;
	strips_flush();
	material.data.particle_tag = look->data.tag;
	material.data.bitmap_tag = -1;
	material.data.blend_mode = look->data.blend_mode;
	material.data.texture_header = material.data.base_header = look->data.texture_header;
	material.data.alpha_header = look->data.alpha_header;
	material.data.palette_header = look->data.palette_header;
	material.missing_logged = look->missing_logged;
	if (!sprite_source_find(&material, 1, &strips.source))
	{
		look->missing_logged = material.missing_logged;
		return 0;
	}
	strips.look = index;
	strips.first = particles.vertex_cursor;
	return 1;
}

static void strip_quad(const struct sprite_vertex quad[4], unsigned char row)
{
	int part;

	if (particles.vertex_cursor + 4 > particles.vertex_room)
	{
		strips.dropped++;
		return;
	}
	if (strips.count == PARTICLES_MAXIMUM)
	{
		const int look = strips.look;

		strips_flush();
		if (!strips_begin(look))
			return;
	}
	/* (96 bytes: six lots of sixteen) */
	for (part = 0; part < 6; part++)
		stream_16((unsigned char *)(particles.vertices[xr_frame_count() & 1UL] + particles.vertex_cursor) + part * 16,
			(const unsigned char *)quad + part * 16);
	strips.rows[strips.count++] = row;
	particles.vertex_cursor += 4;
}

static unsigned long strip_word(const float color[4])
{
	const float light = xr_game_view_light();
	const float lit[4] = { color[0] * light, color[1] * light, color[2] * light, color[3] };

	return color_of(lit, strips.source.premultiplied, blend_adds(strips.source.blend));
}

/* across b, a unit long; 0: they lie along each other */
static int strip_across(const float a[3], const float b[3], float out[3])
{
	const float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
	const float squared = x * x + y * y + z * z;
	float scale;

	if (!(squared > 1.0e-10f))
		return 0;
	scale = 1.0f / xr_sqrtf(squared);
	out[0] = x * scale;
	out[1] = y * scale;
	out[2] = z * scale;
	return 1;
}

/* ---------- trails and beams */

/* one place along a strip */
struct strip_knot
{
	float position[3], way[3];           /* way: along the strip there, of any length */
	float width, along;                  /* along: the texture's coordinate */
	float color[4], row;
};

/* how far the texture has moved on: the part of it that shows */
static float strip_clock(float rate)
{
	const float place = particles.seconds * rate;

	return place - (float)(long)place;
}

/* the faces of a strip through these places: a ribbon turned to the eye, a cross of two that lie in the world, or a tube's
sides that face the eye (contrail_render.hlsl and beam.fx; the tags' turn and offset of a profile are not applied) */
static void strip_write(const struct xr_game_strip_look *look, const struct strip_knot *knots, long count, float across)
{
	const int sides = look->sides < 3 ? 3 : look->sides > STRIP_SIDES ? STRIP_SIDES : (int)look->sides;
	const int faces = look->shape == XR_GAME_STRIP_CROSS ? 2 : look->shape == XR_GAME_STRIP_TUBE ? sides : 1;
	const float middle = 0.5f + strip_clock(look->scroll[1]) + across, base = (float)(long)knots[0].along;
	struct sprite_vertex ends[STRIP_KNOTS][2];
	unsigned char rows[STRIP_KNOTS];
	int face;
	long index;

	for (face = 0; face < faces; face++)
	{
		int facing = look->shape != XR_GAME_STRIP_TUBE;

		for (index = 0; index < count; index++)
		{
			const struct strip_knot *knot = &knots[index];
			const unsigned long word = strip_word(knot->color);
			const float to[3] = { knot->position[0] - strips.eye[0], knot->position[1] - strips.eye[1], knot->position[2] - strips.eye[2] };
			static const float world_up[3] = { 0.0f, 0.0f, 1.0f };
			float basis[2][3] = { { 0.0f, 1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f } }, place[2][2] = { { -0.5f, 0.0f }, { 0.5f, 0.0f } };
			float v[2] = { -0.5f, 0.5f };
			int end;

			if (look->shape == XR_GAME_STRIP_RIBBON)
			{
				if (!strip_across(to, knot->way, basis[0]))
					basis[0][1] = 0.0f;        /* (it points at the eye: no width) */
			}
			else if (strip_across(knot->way, world_up, basis[0]))
				strip_across(basis[0], knot->way, basis[1]);
			if (look->shape == XR_GAME_STRIP_CROSS && face)
			{
				place[0][1] = -0.5f;
				place[1][1] = 0.5f;
				place[0][0] = place[1][0] = 0.0f;
			}
			else if (look->shape == XR_GAME_STRIP_TUBE)
			{
				const float half = 3.14159265f / (float)sides, angle = half * (float)(2 * face + 1);
				const float x = (float)cos((double)angle), y = -(float)sin((double)angle);

				for (end = 0; end < 2; end++)
				{
					const float corner = half * (float)(2 * (face + end));

					place[end][0] = 0.5f * (float)cos((double)corner);
					place[end][1] = -0.5f * (float)sin((double)corner);
					v[end] = (float)(face + end) / (float)sides - 0.5f;
				}
				/* (its other side is not drawn: outward along (x, y), against the way from the eye) */
				if ((x * basis[0][0] + y * basis[1][0]) * to[0] + (x * basis[0][1] + y * basis[1][1]) * to[1] +
					(x * basis[0][2] + y * basis[1][2]) * to[2] < 0.0f)
					facing = 1;
			}
			for (end = 0; end < 2; end++)
			{
				struct sprite_vertex *vertex = &ends[index][end];

				vertex->x = knot->position[0] + (basis[0][0] * place[end][0] + basis[1][0] * place[end][1]) * knot->width;
				vertex->y = knot->position[1] + (basis[0][1] * place[end][0] + basis[1][1] * place[end][1]) * knot->width;
				vertex->z = knot->position[2] + (basis[0][2] * place[end][0] + basis[1][2] * place[end][1]) * knot->width;
				vertex->u = knot->along - base;
				vertex->v = v[end] * look->tiling[1] + middle;
				vertex->color = word;
			}
			end = (int)(knot->row * (float)strips.source.palette_rows);
			rows[index] = (unsigned char)(end < 0 ? 0 : end < strips.source.palette_rows ? end : strips.source.palette_rows - 1);
		}
		for (index = 0; facing && index + 1 < count; index++)
		{
			const struct sprite_vertex quad[4] = { ends[index][0], ends[index + 1][0], ends[index + 1][1], ends[index][1] };

			/* (nothing of it shows: every blend but the plain sum goes by the alpha, and that one's colour has it in it) */
			if (((quad[0].color | quad[1].color) >> 24) || ((quad[0].color | quad[1].color) && strips.source.premultiplied))
				strip_quad(quad, rows[index]);
		}
	}
}

/* a trail's points, from its head back */
static void strip_trail_draw(struct strip_trail *trail)
{
	const struct xr_game_strip_look *look = &strips.memory->looks[trail->look].data;
	const struct strip_point *points = strips.memory->points, *chain[STRIP_KNOTS];
	struct strip_knot knots[STRIP_KNOTS];
	const float scrolled = strip_clock(look->scroll[0]) + trail->offset[0];
	long count = 0, index, slot, steps, skip, total = 0;
	unsigned short serial = trail->last_serial;
	int seen = 0;

	/* (how many it has: past the knots' room every second, third... is drawn) */
	for (slot = trail->last; slot >= 0 && points[slot].alive && points[slot].serial == serial && total < strips.room; total++)
	{
		serial = points[slot].previous_serial;
		slot = points[slot].previous;
	}
	if (total < 2)
		return;
	strips.memory->looks[trail->look].used_frame = xr_frame_count() + 1;
	skip = (total + STRIP_KNOTS - 3) / (STRIP_KNOTS - 1);
	skip = skip < 1 ? 1 : skip;
	for (steps = 0, slot = trail->last; steps < total; steps++, slot = points[slot].previous)
	{
		if ((steps % skip == 0 || steps == total - 1) && count < STRIP_KNOTS)
			chain[count++] = &points[slot];
	}
	/* (written from its back, whose coordinates are the smallest) */
	for (index = 0; index < count; index++)
	{
		const struct strip_point *point = chain[count - 1 - index];
		const struct strip_point *ahead = chain[index + 1 < count ? count - 2 - index : 0], *behind = chain[index ? count - index : count - 1];
		struct strip_knot *knot = &knots[index];
		float fade = 1.0f;
		int axis;

		knot->width = sample(look->size, point->age);
		if (!seen && xr_game_particle_in_view(point->position, knot->width + 1.0f))
			seen = 1;
		for (axis = 0; axis < 3; axis++)
		{
			knot->position[axis] = point->position[axis];
			knot->way[axis] = ahead->position[axis] - behind->position[axis];
			knot->color[axis] = point->color[axis] * sample(look->color[axis], point->age) * trail->intensity;
		}
		knot->along = point->length * look->tiling[0] + scrolled;
		if (look->origin_scale > 0.0f)
		{
			const float value = look->origin_scale * (point->length - look->origin_cutoff);

			fade = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
		}
		if (look->edge_scale > 0.0f)
		{
			const float squared = knot->way[0] * knot->way[0] + knot->way[1] * knot->way[1] + knot->way[2] * knot->way[2];
			float value = knot->way[0] * strips.forward[0] + knot->way[1] * strips.forward[1] + knot->way[2] * strips.forward[2];

			value = squared > 0.0f ? value / xr_sqrtf(squared) : 1.0f;
			value = value < 0.0f ? -value : value;
			value = look->edge_scale * ((float)acos((double)(value > 1.0f ? 1.0f : value)) - look->edge_cutoff);
			fade *= value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
		}
		knot->color[3] = point->color[3] * sample(look->alpha, point->age) * trail->alpha * fade;
		knot->row = sample(look->row, point->age);
	}
	if (!seen || !strips_begin(trail->look))
		return;
	strip_write(look, knots, count, trail->offset[1]);
	strips.trails++;
}

static void strip_beam_draw(const struct xr_game_strip *strip, const struct xr_game_strip_look *look, const float *origin, const float *way)
{
	struct strip_knot knots[XR_GAME_STRIP_PLACES];
	const float scrolled = strip_clock(look->scroll[0]);
	long index;
	int axis;

	for (index = 0; index < strip->count; index++)
	{
		const float at = strip->length * (float)index / (float)(strip->count - 1);
		struct strip_knot *knot = &knots[index];

		for (axis = 0; axis < 3; axis++)
		{
			knot->position[axis] = origin[axis] + way[axis] * (strip->offset + at);
			knot->way[axis] = way[axis];
		}
		knot->width = strip->width[index];
		knot->along = at * look->tiling[0] + scrolled;
		memcpy(knot->color, strip->color[index], sizeof(knot->color));
		knot->row = strip->row[index];
		if (look->origin_scale > 0.0f)
		{
			const float value = look->origin_scale * ((strip->offset + at < 0.0f ? -strip->offset - at : strip->offset + at) - look->origin_cutoff);

			knot->color[3] *= value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
		}
	}
	strip_write(look, knots, strip->count, 0.0f);
	strips.beams++;
}

/* a strip's value at a share of its way */
static float strip_between(const float *values, long stride, long count, float share)
{
	const float place = share * (float)(count - 1);
	const long index = (long)place < count - 1 ? (long)place : count - 2;

	return values[index * stride] + (values[(index + 1) * stride] - values[index * stride]) * (place - (float)index);
}

/* light_volume.fx: sprites as wide as the volume, seen from the side as long as its profiles, turned to the eye and along the
way; each as faint as so many lie over each other */
static void strip_volume_draw(const struct xr_game_strip *strip, const float *origin, const float *way)
{
	static const float corners[4][2] = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } };
	float ahead[3], basis[2][3], thickness, reach, sine, squared, dot, spacing;
	long index, count;
	int axis, corner;

	for (axis = 0; axis < 3; axis++)
		ahead[axis] = origin[axis] + way[axis] * (strip->offset + strip->length * 0.5f) - strips.eye[axis];
	squared = ahead[0] * ahead[0] + ahead[1] * ahead[1] + ahead[2] * ahead[2];
	if (!(squared > 0.0004f))
		return;
	dot = ahead[0] * way[0] + ahead[1] * way[1] + ahead[2] * way[2];
	sine = 1.0f - dot * dot / squared;
	sine = sine > 0.0f ? xr_sqrtf(sine) : 0.0f;
	thickness = strip_between(strip->width, 1, strip->count, 0.5f);
	reach = thickness + (strip->profile_length - thickness) * sine;
	/* (seen from its end they all lie on one spot: a few will do) */
	count = 2 + (long)(reach > 0.001f && strip->length * sine < reach * STRIP_VOLUME_SPRITES ?
		STRIP_VOLUME_OVERDRAW * strip->length * sine / reach : (float)STRIP_VOLUME_SPRITES);
	count = count > STRIP_VOLUME_SPRITES ? STRIP_VOLUME_SPRITES : count;
	count = (float)count > strip->profiles ? (long)strip->profiles : count;
	spacing = count > 1 ? strip->length / (float)(count - 1) : 0.0f;
	for (index = 0; index < count; index++)
	{
		const float share = count > 1 ? (float)index / (float)(count - 1) : 0.5f;
		struct sprite_vertex quad[4];
		float position[3], to[3], color[4], overdraw;
		unsigned long word;

		for (axis = 0; axis < 3; axis++)
		{
			position[axis] = origin[axis] + way[axis] * (strip->offset + strip->length * share);
			to[axis] = position[axis] - strips.eye[axis];
		}
		squared = to[0] * to[0] + to[1] * to[1] + to[2] * to[2];
		if (!(squared > 0.0004f) || to[0] * strips.forward[0] + to[1] * strips.forward[1] + to[2] * strips.forward[2] < 0.08f)
			continue;
		dot = to[0] * way[0] + to[1] * way[1] + to[2] * way[2];
		sine = 1.0f - dot * dot / squared;
		sine = sine > 0.0f ? xr_sqrtf(sine) : 0.0f;
		thickness = strip_between(strip->width, 1, strip->count, share);
		reach = thickness + (strip->profile_length - thickness) * sine;
		/* (fewer than the tags' where it is long and thin: then each reaches the next but one, or it would be beads) */
		if ((float)count < strip->profiles && reach < 2.0f * spacing * sine)
			reach = 2.0f * spacing * sine;
		overdraw = reach > (float)count * spacing * sine ? (float)count : reach / (spacing * sine);
		for (axis = 0; axis < 3; axis++)
			color[axis] = strip_between(&strip->color[0][axis], 4, strip->count, share);
		color[3] = strip_between(&strip->color[0][3], 4, strip->count, share) *
			(strip->brightness_ratio + (1.0f - strip->brightness_ratio) * sine) / overdraw;
		word = strip_word(color);
		if (!strip_across(to, way, basis[1]))
			memcpy(basis[1], strips.left, sizeof(basis[1]));
		if (!strip_across(to, basis[1], basis[0]))
			continue;
		for (corner = 0; corner < 4; corner++)
		{
			const float x = (corners[corner][0] - 0.5f) * reach, y = (corners[corner][1] - 0.5f) * thickness;

			quad[corner].x = position[0] + basis[0][0] * x + basis[1][0] * y;
			quad[corner].y = position[1] + basis[0][1] * x + basis[1][1] * y;
			quad[corner].z = position[2] + basis[0][2] * x + basis[1][2] * y;
			quad[corner].u = corners[corner][0];
			quad[corner].v = corners[corner][1];
			quad[corner].color = word;
		}
		strip_quad(quad, 0);
	}
	strips.volumes++;
}

/* a beam or a light volume of this view, handed over by the game's hook after xr_game_particles_draw */
void xr_game_strip(const struct xr_game_strip *strip, const struct xr_game_strip_look *look)
{
	float origin[3], way[3], middle[3], widest = 0.0f;
	int look_index, axis;
	long index;

	if (!strip || !xr_game_strips_open() || strip->count < 2 || strip->count > XR_GAME_STRIP_PLACES || !strips_start())
		return;
	look_index = strip_look_take(strip->look, look);
	if (look_index < 0)
	{
		strips.dropped++;
		return;
	}
	look = &strips.memory->looks[look_index].data;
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
	for (index = 0; index < strip->count; index++)
		widest = strip->width[index] > widest ? strip->width[index] : widest;
	if (!(widest > 0.0f) || !xr_game_particle_in_view(middle, strip->length * 0.5f + widest + strip->profile_length) ||
		!strips_begin(look_index))
		return;
	if (look->kind == XR_GAME_STRIP_BEAM)
		strip_beam_draw(strip, look, origin, way);
	else
		strip_volume_draw(strip, origin, way);
}

/* the view's trails after them: what covers first, then what adds its light */
void xr_game_strips_draw(void)
{
	unsigned long long before;
	int adds, index;

	if (!xr_game_strips_open())
		return;
	before = nx_microseconds();
	for (adds = 0; adds < 2 && strips.alive > 1; adds++)
	{
		for (index = 0; index < STRIP_TRAILS; index++)
		{
			struct strip_trail *trail = &strips.memory->trails[index];

			if (trail->key && blend_adds(strips.memory->looks[trail->look].data.blend_mode) == adds)
				strip_trail_draw(trail);
		}
	}
	strips_flush();
	strips.open = 0;
	particles.microseconds += (unsigned long)(nx_microseconds() - before);
}
