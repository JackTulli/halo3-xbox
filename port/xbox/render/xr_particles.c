/*
XR_PARTICLES.C

The game's particles on the NV2A (port/xbox/render/PARTICLES.md).

Halo 3 keeps its particles on the GPU: an emitter writes a new particle's
start into a vertex buffer, a vertex shader moves every particle each frame
and writes it back (the Xbox 360's memory export), and another shader turns
each into a sprite, working out its colour, size and frame from the tags'
functions. None of that exists here, so nothing of an explosion, a muzzle
flash, an impact or a mist was drawn.

Here the particles live on the processor. The game's emitters still decide
what is born, where and how (the hook of particle_block.cpp hands each new
particle over at the seam where it went to the GPU); this unit moves them
(gravity, drag, spin: the numbers of the emitter's physics), ages them, and
draws each as a sprite: four vertices a particle, written every frame into
memory of this unit's own that the GPU reads, drawn through the mesh path
with the particle's texture, its blend mode and a colour a vertex.

What a particle looks like over its life (its scale, alpha, colour, frame,
aspect) is the tags' own functions, which the hook samples at
XR_GAME_PARTICLE_SAMPLES ages when an emitter's first particle arrives: a
"look", shared by that emitter's particles.

Not here: particle models (3D debris), lighting from the lightmap, the soft
fade against the depth buffer, distortion, collisions of GPU particles.
*/

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <xboxkrnl/xboxkrnl.h>
#include <windows.h>

#include "xr_internal.h"
#include "xr_game.h"

#define PARTICLES_MAXIMUM 512
#define LOOKS_MAXIMUM 64
#define VIEWS_MAXIMUM 4
#define SAMPLES XR_GAME_PARTICLE_SAMPLES
/* the vertices a block has for trails, beams and light volumes, past the particles' (xr_trails.h): on 64 MB what fills its
pages */
#define STRIP_VERTICES(limit) ((limit) > 128 ? 1536UL : 528UL)

/* a console of 64 MB (port/xbox/src/nx_kernel.c, where the tree has it) */
extern int xbox_memory_small(void);
/* the count of maps loaded (port/xbox/src/nx_pager.c) */
extern unsigned long xbox_map_generation(void);

struct particle
{
	unsigned char alive, transient;
	unsigned char flips;       /* its picture mirrored: 1 across, 2 upside down */
	unsigned char look;
	float position[3], velocity[3];
	float age, inverse_lifespan;
	float rotation, spin;
	float size;
	float frame;               /* its own frame, 0 to 1 across the look's frames; negative: the look's, by age */
	float frame_rate;          /* times through the frames a second, on top of that */
	float color[4];
	float depth;               /* along the view, for the sort (or its palette's row: draw_look) */
};

struct look
{
	unsigned long key;
	unsigned long used_frame;
	struct xr_game_particle_look data;
	int missing_logged;
};

/* a sprite's vertex: what xr_mesh.c's world vertices with a colour a vertex are */
struct sprite_vertex
{
	float x, y, z;
	float u, v;
	unsigned long color;
};

static struct
{
	long limit;                               /* -1: not read yet */
	struct particle *pool;                     /* limit of them, of memory of their own */
	unsigned long next;                        /* where the search for a free slot starts */
	unsigned long alive;
	struct look looks[LOOKS_MAXIMUM];
	/* the sprites' vertices: two blocks, a frame each in turn (the GPU draws the frame before while this one is
	written) */
	struct sprite_vertex *vertices[2];
	unsigned long vertices_physical[2];
	unsigned long vertex_room;                 /* vertices a block */
	short *corners;                            /* (0, 0) to (1, 1), a sprite's four after another's */
	unsigned long vertex_cursor;
	unsigned short indices[PARTICLES_MAXIMUM * 6];
	int tried, ready;
	unsigned long frame;                       /* of the last update, + 1 */
	unsigned long map_generation;              /* the map the particles and looks belong to (xbox_map_generation) */
	float seconds;
	/* where the last frame's views stood and looked: a particle none of them could see is not kept */
	struct
	{
		float eye[3], forward[3], left[3], up[3];
	} views[VIEWS_MAXIMUM];
	unsigned long view_count;
	/* since the last line in the log */
	unsigned long frames, spawned, dropped, unseen, drawn, untextured, microseconds, most;
} particles = { .limit = -1 };

/* (mpvis: h3_particle_alpha.py) whether a material's alpha map is drawn with its base map
(HALO3_XBOX_PARTICLE_ALPHA_MAPS=0: the first texture over 2x2 alone, as before) */
static int alpha_maps(void)
{
	static int known = -1;

	if (known < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_PARTICLE_ALPHA_MAPS");

		known = !(text && *text == '0');
		xr_log("particles: alpha maps %s (HALO3_XBOX_PARTICLE_ALPHA_MAPS)", known ? "drawn" : "not drawn");
	}
	return known;
}

long xr_game_particle_limit(void)
{
	if (particles.limit < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_PARTICLES");
		long limit;

		if (text && *text >= '0' && *text <= '9')
		{
			limit = strtol(text, NULL, 10);
		}
		else
		{
			int small = xbox_memory_small ? xbox_memory_small() : xbox_gpu_memory_top() <= 0x04000000UL;

			limit = small ? 96 : 256;
		}
		limit = limit < 0 ? 0 : limit > PARTICLES_MAXIMUM ? PARTICLES_MAXIMUM : limit;
		if (limit)
		{
			const unsigned long bytes = ((unsigned long)limit * sizeof(struct particle) + 4095UL) & ~4095UL;

			particles.pool = nx_physical_alloc(bytes, 0xffffffffUL, 4096, PAGE_READWRITE);
			if (particles.pool)
				memset(particles.pool, 0, bytes);
			else
				limit = 0;
		}
		particles.limit = limit;
		xr_log("particles: at most %ld at a time (HALO3_XBOX_PARTICLES; 0: none)", particles.limit);
	}
	return particles.limit;
}

/* which map's load came last: a look holds a texture header in its own map's page cache */
static unsigned long map_now(void)
{
	return xbox_map_generation ? xbox_map_generation() : 0;
}

/* sixteen bytes to memory, past the caches (xr_water.c): the destination on a 16-byte boundary, the source anywhere */
static inline void stream_16(void *destination, const void *source)
{
	__asm__ __volatile__("movups (%1), %%xmm0\n\tmovntps %%xmm0, (%0)" : : "r"(destination), "r"(source) : "xmm0", "memory");
}

static int start(void)
{
	unsigned long index, bytes;

	if (particles.tried)
		return particles.ready;
	particles.tried = 1;
	/* (every view of a split screen draws the particles again, turned to its own camera: room for two views of
	every particle; a third and fourth view get what is left) */
	particles.vertex_room = (unsigned long)xr_game_particle_limit() * 8UL;
	/* (and behind the first block a sprite's corners, once for each of the most sprites a draw can have: a billboard
	alpha map's coordinates. With 96 particles they lie in what the page has left over) */
	bytes = particles.vertex_room * 2UL;
	particles.vertex_room += STRIP_VERTICES(particles.limit);
	bytes = (particles.vertex_room * sizeof(struct sprite_vertex) + bytes + 4095UL) & ~4095UL;
	for (index = 0; index < 2; index++)
	{
		particles.vertices[index] = nx_physical_alloc(bytes, 0xffffffffUL, 4096, PAGE_READWRITE);
		particles.vertices_physical[index] = particles.vertices[index] ? xr_physical_run(particles.vertices[index], bytes) : 0;
		/* (the sprites are written with stores that fault off a 16-byte boundary: a block starts on a page, and a
		sprite's four vertices are 96 bytes) */
		if (!particles.vertices_physical[index] || ((unsigned long)particles.vertices[index] & 15UL))
		{
			xr_log("particles: no memory the GPU can read for %lu KB of sprites: none are drawn", bytes / 1024);
			return 0;
		}
	}
	particles.corners = (short *)(particles.vertices[0] + particles.vertex_room);
	for (index = 0; index < (unsigned long)particles.limit; index++)
	{
		static const short corners[8] = { 0, 0, 1, 0, 1, 1, 0, 1 };   /* (draw_look's order) */

		stream_16(particles.corners + index * 8, corners);
	}
	__asm__ __volatile__("sfence" ::: "memory");
	for (index = 0; index < PARTICLES_MAXIMUM; index++)
	{
		unsigned short first = (unsigned short)(index * 4);

		particles.indices[index * 6] = first;
		particles.indices[index * 6 + 1] = (unsigned short)(first + 1);
		particles.indices[index * 6 + 2] = (unsigned short)(first + 2);
		particles.indices[index * 6 + 3] = first;
		particles.indices[index * 6 + 4] = (unsigned short)(first + 2);
		particles.indices[index * 6 + 5] = (unsigned short)(first + 3);
	}
	xr_log("particles: %lu KB of sprite vertices (two blocks of %lu)", 2 * bytes / 1024, particles.vertex_room);
	particles.ready = 1;
	return 1;
}

/* how many frames between the log's lines (HALO3_XBOX_FX_LOG_FRAMES: 600 unless set), and whether each new look is
logged (HALO3_XBOX_PARTICLES_DEBUG=1) */
static unsigned long log_frames(void)
{
	static unsigned long frames;

	if (!frames)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_FX_LOG_FRAMES");

		frames = text && *text ? strtoul(text, NULL, 10) : 0;
		if (frames < 30)
			frames = 600;
	}
	return frames;
}

static int debug_looks(void)
{
	static int debug = -1;

	if (debug < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_PARTICLES_DEBUG");

		debug = text && text[0] == '1';
	}
	return debug;
}

static int look_find(unsigned long key)
{
	int index;

	for (index = 0; index < LOOKS_MAXIMUM; index++)
	{
		if (particles.looks[index].key == key && particles.looks[index].used_frame)
			return index;
	}
	return -1;
}

int xr_game_particle_wants_look(unsigned long key)
{
	return xr_game_particle_limit() > 0 && look_find(key) < 0;
}

/* a look's slot: its own, or the one unused the longest whose particles are gone */
static int look_take(unsigned long key)
{
	int index, oldest = -1;
	unsigned long alive[LOOKS_MAXIMUM];

	index = look_find(key);
	if (index >= 0)
		return index;
	memset(alive, 0, sizeof(alive));
	for (index = 0; index < particles.limit; index++)
	{
		if (particles.pool[index].alive)
			alive[particles.pool[index].look]++;
	}
	for (index = 0; index < LOOKS_MAXIMUM; index++)
	{
		if (alive[index])
			continue;
		if (oldest < 0 || particles.looks[index].used_frame < particles.looks[oldest].used_frame)
			oldest = index;
	}
	return oldest;
}

/* Whether any of the last frame's views could see a sprite of that half size there: in front of its camera (with
room for a turn of the head before the particle dies), within a field of view of up to 110 degrees or so, and not
smaller than most of a pixel. A level's own emitters (Valhalla's man cannons and waterfall bear two hundred
particles a second) would otherwise fill the pool from where nobody is looking. Before any view was drawn: yes. */
int xr_game_particle_in_view(const float *position, float size)
{
	unsigned long view;

	if (!particles.view_count)
		return 1;
	for (view = 0; view < particles.view_count; view++)
	{
		const float *eye = particles.views[view].eye, *forward = particles.views[view].forward;
		const float x = position[0] - eye[0], y = position[1] - eye[1], z = position[2] - eye[2];
		const float depth = x * forward[0] + y * forward[1] + z * forward[2];
		const float distance_squared = x * x + y * y + z * z;
		float reach;

		if (depth < -(size + 1.0f))
			continue;
		reach = (depth > 0.0f ? depth * 1.6f : 0.0f) + size + 1.5f;
		if (distance_squared - depth * depth > reach * reach)
			continue;
		/* (a pixel is about a 600th of the distance wide) */
		if (size * size * (850.0f * 850.0f) < distance_squared)
			continue;
		return 1;
	}
	particles.unseen++;
	return 0;
}

/* A point and a direction of a camera's own space (the game's: forward, left, up) into the world, for the particles
of a first person effect: the last frame's first view's camera (a split screen's other players' first person effects
land in the first player's view: not told apart yet). 0: no view has been drawn. */
int xr_game_particle_from_camera(float *position, float *velocity)
{
	const float *eye = particles.views[0].eye, *forward = particles.views[0].forward, *left = particles.views[0].left;
	const float *up = particles.views[0].up;
	const float x = position[0], y = position[1], z = position[2], i = velocity[0], j = velocity[1], k = velocity[2];
	int axis;

	if (!particles.view_count)
		return 0;
	for (axis = 0; axis < 3; axis++)
	{
		position[axis] = eye[axis] + forward[axis] * x + left[axis] * y + up[axis] * z;
		velocity[axis] = forward[axis] * i + left[axis] * j + up[axis] * k;
	}
	return 1;
}

void xr_game_particle_spawn(const struct xr_game_particle *source, const struct xr_game_particle_look *look)
{
	struct particle *particle = NULL;
	unsigned long tries;
	int look_index;

	if (!source || xr_game_particle_limit() <= 0)
		return;
	/* (a map was loaded since the last frame: the looks here are the old map's, and one of them could answer to this
	emitter's key; nothing is born until the next frame lets them go) */
	if (particles.map_generation != map_now())
		return;
	if (!xr_game_particle_in_view(source->position, source->size))
		return;
	look_index = look_find(source->key);
	if (look_index < 0)
	{
		if (!look)
			return;
		look_index = look_take(source->key);
		if (look_index < 0)
		{
			particles.dropped++;
			return;
		}
		particles.looks[look_index].key = source->key;
		particles.looks[look_index].data = *look;
		particles.looks[look_index].missing_logged = 0;
		if (debug_looks())
			xr_log("particles: look %d: tag %08lx, bitmap %08lx (%s), blend %ld, style %ld, %ld frames, size %ld/1000, life %ld ms, scale %ld..%ld/1000, alpha %ld..%ld/1000, colour %ld %ld %ld/1000, gravity %ld/1000, own colour %ld %ld %ld %ld/1000",
				look_index, (unsigned long)look->particle_tag, (unsigned long)look->bitmap_tag, look->texture_header ? "header" : "none",
				look->blend_mode, look->billboard, look->frame_count, (long)(source->size * 1000.0f),
				source->inverse_lifespan > 0.0f ? (long)(1000.0f / source->inverse_lifespan) : 0L, (long)(look->scale[0] * 1000.0f),
				(long)(look->scale[SAMPLES - 1] * 1000.0f), (long)(look->alpha[0] * 1000.0f), (long)(look->alpha[SAMPLES / 2] * 1000.0f),
				(long)(look->color[0][0] * 1000.0f), (long)(look->color[1][0] * 1000.0f), (long)(look->color[2][0] * 1000.0f),
				(long)(look->gravity * 1000.0f), (long)(source->color[0] * 1000.0f), (long)(source->color[1] * 1000.0f),
				(long)(source->color[2] * 1000.0f), (long)(source->color[3] * 1000.0f));
	}
	particles.looks[look_index].used_frame = xr_frame_count() + 1;
	if (particles.alive >= (unsigned long)particles.limit)
	{
		/* full: the new one takes the place of the one nearest its end, which has the least left to show, if any
		is past half its life; else it is turned away */
		float most = 0.5f;

		for (tries = 0; tries < (unsigned long)particles.limit; tries++)
		{
			struct particle *candidate = &particles.pool[tries];

			if (candidate->alive && !candidate->transient && candidate->age > most)
			{
				most = candidate->age;
				particle = candidate;
			}
		}
		particles.dropped++;
		if (!particle)
			return;
		particles.alive--;
	}
	for (tries = 0; !particle && tries < (unsigned long)particles.limit; tries++)
	{
		struct particle *candidate = &particles.pool[(particles.next + tries) % (unsigned long)particles.limit];

		if (!candidate->alive)
		{
			particle = candidate;
			particles.next = (particles.next + tries + 1) % (unsigned long)particles.limit;
			break;
		}
	}
	if (!particle)
	{
		particles.dropped++;
		return;
	}
	particle->alive = 1;
	particle->transient = source->transient != 0;
	particle->look = (unsigned char)look_index;
	memcpy(particle->position, source->position, sizeof(particle->position));
	memcpy(particle->velocity, source->velocity, sizeof(particle->velocity));
	particle->age = source->age;
	particle->inverse_lifespan = source->inverse_lifespan;
	particle->rotation = source->rotation;
	particle->spin = source->spin;
	particle->size = source->size;
	particle->frame = source->frame;
	particle->frame_rate = source->frame_rate;
	particle->flips = (unsigned char)source->flips;
	memcpy(particle->color, source->color, sizeof(particle->color));
	particles.alive++;
	particles.spawned++;
	if (particles.alive > particles.most)
		particles.most = particles.alive;
}

/* a look's value at an age (0 to 1), between its two nearest samples */
static float sample(const float values[SAMPLES], float age)
{
	float place = age * (float)(SAMPLES - 1);
	int index;

	if (place <= 0.0f)
		return values[0];
	if (place >= (float)(SAMPLES - 1))
		return values[SAMPLES - 1];
	index = (int)place;
	place -= (float)index;
	return values[index] + (values[index + 1] - values[index]) * place;
}

/* every particle a step on: once a frame, whatever the views; the step */
static float advance(float seconds)
{
	float step = seconds - particles.seconds;
	unsigned long index;

	particles.seconds = seconds;
	/* (the first frame, a new map's clock: no step) */
	if (step < 0.0f || step > 2.0f)
		step = 0.0f;
	for (index = 0; index < (unsigned long)particles.limit; index++)
	{
		struct particle *particle = &particles.pool[index];
		const struct xr_game_particle_look *look;
		float drag, spin_drag;

		if (!particle->alive)
			continue;
		if (particle->transient)
		{
			/* the game moves this one itself and hands it over again every frame: it was drawn once */
			if (particle->transient > 1)
			{
				particle->alive = 0;
				particles.alive--;
			}
			else
				particle->transient = 2;
			continue;
		}
		particle->age += particle->inverse_lifespan * step;
		if (!(particle->age < 1.0f))
		{
			particle->alive = 0;
			particles.alive--;
			continue;
		}
		look = &particles.looks[particle->look].data;
		drag = look->drag * step;
		drag = drag < 0.0f ? 0.0f : drag > 1.0f ? 1.0f : drag;
		spin_drag = look->spin_drag * step;
		spin_drag = spin_drag < 0.0f ? 0.0f : spin_drag > 1.0f ? 1.0f : spin_drag;
		/* (the game's own step for the particles it keeps on the processor: particle_movement_definitions.cpp) */
		particle->velocity[2] -= look->gravity * step;
		particle->velocity[0] *= 1.0f - drag;
		particle->velocity[1] *= 1.0f - drag;
		particle->velocity[2] *= 1.0f - drag;
		particle->spin *= 1.0f - spin_drag;
		particle->position[0] += particle->velocity[0] * step;
		particle->position[1] += particle->velocity[1] * step;
		particle->position[2] += particle->velocity[2] * step;
		particle->rotation += particle->spin * step;
	}
	return step;
}

static unsigned long color_of(const float color[4], int premultiplied, int adds)
{
	float alpha = color[3] < 0.0f ? 0.0f : color[3];
	/* the tags' colours are the Xbox 360's, brighter than white where a flash is to bloom (a plasma spark is 1.3,
	2.1, 4.8; a grenade's flash 25): brought down to the brightest a byte holds with the hue kept, not each channel
	cut off at one, which would turn every such colour white. Where the sprite adds its light, up to four times of
	what was lost goes into its alpha, so that a faint flash is still a flash. */
	float most = color[0] > color[1] ? color[0] : color[1], scale;
	unsigned long word;
	int channel;

	most = most > color[2] ? most : color[2];
	scale = most > 1.0f ? 1.0f / most : 1.0f;
	if (adds && most > 1.0f)
		alpha *= most > 4.0f ? 4.0f : most;
	alpha = alpha > 1.0f ? 1.0f : alpha;
	word = (unsigned long)(alpha * 255.0f + 0.5f) << 24;
	for (channel = 0; channel < 3; channel++)
	{
		float value = (premultiplied ? color[channel] * alpha : color[channel]) * scale;

		value = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
		word |= (unsigned long)(value * 255.0f + 0.5f) << (16 - 8 * channel);
	}
	return word;
}

/* sprites that add their light to the frame: drawn after the ones that cover it */
static int blend_adds(long blend)
{
	return blend == XR_BLEND_ADDITIVE || blend == XR_BLEND_ADD_SOURCE_TIMES_SOURCE_ALPHA ||
		blend == XR_BLEND_ADD_SOURCE_TIMES_DESTINATION_ALPHA || blend == XR_BLEND_MAXIMUM;
}

static int look_adds(int index)
{
	return blend_adds(particles.looks[index].data.blend_mode);
}

/* a x b, one long; 0, and nothing written, where the two lie along each other */
static int cross_unit(const float a[3], const float b[3], float out[3])
{
	const float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
	const float length = xr_sqrtf(x * x + y * y + z * z);

	if (!(length > 0.00001f))
		return 0;
	out[0] = x / length;
	out[1] = y / length;
	out[2] = z / length;
	return 1;
}

/* The plane a sprite lies in, by its definition's billboard style: the Xbox 360's own ways (its particle shader's
billboard_basis), before the sprite's turn. 0 and whatever cannot be told (a particle that stands still has no
flight): the screen's plane. */
static void sprite_axes(const struct xr_game_particle_look *look, const struct particle *particle, const float eye[3],
	const float left[3], const float up[3], float axis_x[3], float axis_y[3])
{
	static const float across[3] = { 1.0f, 0.0f, 0.0f }, upright[3] = { 0.0f, 0.0f, 1.0f };
	const float view[3] = { particle->position[0] - eye[0], particle->position[1] - eye[1], particle->position[2] - eye[2] };
	const float *velocity = particle->velocity;
	const float speed = xr_sqrtf(velocity[0] * velocity[0] + velocity[1] * velocity[1] + velocity[2] * velocity[2]);
	const float still = speed > 0.0001f ? 1.0f / speed : 0.0f;
	const float flight[3] = { velocity[0] * still, velocity[1] * still, velocity[2] * still };
	int known = 0, axis;

	switch (look->billboard)
	{
	case 1:   /* faces the camera's place, whichever way the camera turns */
		known = cross_unit(view, upright, axis_x) && cross_unit(axis_x, view, axis_y);
		break;
	case 2:   /* along its flight, turned to the camera */
		memcpy(axis_x, flight, sizeof(flight));
		known = cross_unit(flight, view, axis_y);
		break;
	case 3:   /* square to its flight: a ring, a shock */
		known = cross_unit(flight, flight[2] < 0.99f && flight[2] > -0.99f ? upright : across, axis_x) &&
			cross_unit(flight, axis_x, axis_y);
		break;
	case 4:   /* standing, turned to the camera */
	case 6:
		memcpy(axis_x, look->axes[0], sizeof(look->axes[0]));
		known = cross_unit(axis_x, view, axis_y);
		break;
	case 5:   /* lying flat */
	case 7:
	case 8:
		memcpy(axis_x, look->axes[0], sizeof(look->axes[0]));
		memcpy(axis_y, look->axes[1], sizeof(look->axes[1]));
		known = 1;
		break;
	case 9:   /* along its flight, as near to flat as that goes */
		memcpy(axis_x, flight, sizeof(flight));
		known = cross_unit(flight[0] < 0.99f && flight[0] > -0.99f ? across : upright, flight, axis_y);
		break;
	}
	for (axis = 0; axis < 3 && !known; axis++)
	{
		axis_x[axis] = -left[axis];
		axis_y[axis] = up[axis];
	}
}

/* the row of its look's palette (one of so many) a particle has its colours from, at its age */
static int palette_row(const struct xr_game_particle_look *look, const struct particle *particle, int rows)
{
	const int row = (int)(sample(look->palette, particle->age) * (float)rows);

	return row < 0 ? 0 : row < rows ? row : rows - 1;
}

/* sprites that are not drawn, for want of a texture: counted, and the reason logged once a look */
static void look_untextured(struct look *slot, const void *header, long bitmap_tag, int count)
{
	unsigned long format = 0;
	int why;

	particles.untextured += count;
	if (slot->missing_logged)
		return;
	slot->missing_logged = 1;
	why = header ? xr_bitmap_texture_missing(header, &format) : 1;
	xr_log("particles: no pixels for the particles of tag %08lx (bitmap %08lx: %s, format %lu): they are not drawn",
		(unsigned long)slot->data.particle_tag, (unsigned long)bitmap_tag, why == 1 ? "no texture header" :
		why == 2 ? "its data is not in the map" : why == 3 ? "a format this renderer does not read" :
		why == 4 ? "no room" : "it is there, but rows of texels", format);
}

/* what a look's sprites are drawn with */
struct sprite_source
{
	struct xr_texture *texture;
	struct xr_texture *alpha_texture;          /* (mpvis: h3_particle_alpha.py) */
	struct xr_texture *palette;
	struct xr_texture indexed;                 /* the base map again, read through the palette (texture points here: not to be copied) */
	int palette_rows, blend, premultiplied;
};

/* a look's textures and blend, for so many sprites; 0: they cannot be drawn */
static int sprite_source_find(struct look *slot, unsigned long count, struct sprite_source *source)
{
	const struct xr_game_particle_look *look = &slot->data;

	source->alpha_texture = source->palette = NULL;
	source->palette_rows = 1;
	source->blend = look->blend_mode >= 0 && look->blend_mode < XR_BLEND_COUNT ? (int)look->blend_mode : XR_BLEND_ALPHA;
	/* Sprites that multiply what is behind them (an explosion's darkening smoke): the Xbox 360's shader fades such a
	sprite to white, which multiplies by one, where its alpha ends. With an alpha map the blend does it
	(XR_BLEND_MULTIPLY_FADED); no material of the maps is without one. */
	if ((source->blend == XR_BLEND_MULTIPLY && !look->alpha_header) || source->blend == XR_BLEND_DOUBLE_MULTIPLY)
		return 0;
	source->texture = look->texture_header && look->texture_header != (const void *)-1 ?
		xr_bitmap_texture(look->texture_header) : NULL;
	if (!source->texture)
	{
		look_untextured(slot, look->texture_header, look->bitmap_tag, count);
		return 0;
	}
	/* (mpvis: h3_particle_alpha.py) the base map's colour and the alpha map's shape (each texture asked again after
	the other: a texture made for one may have cleared the renderer's table of the other) */
	if (look->alpha_header && look->base_header && alpha_maps())
	{
		struct xr_texture *base = xr_bitmap_texture(look->base_header);
		struct xr_texture *alpha = base ? xr_bitmap_texture(look->alpha_header) : NULL;

		base = alpha ? xr_bitmap_texture(look->base_header) : NULL;
		/* (a linear texture is addressed in texels, and does not repeat) */
		if (base && alpha && !(look->alpha_billboard && (base->linear || alpha->linear)))
		{
			source->texture = base;
			source->alpha_texture = alpha;
		}
	}
	/* (the shape is all in the alpha map: while its data is still on its way, the base map alone is a bright square) */
	if (look->alpha_header && !source->alpha_texture && (alpha_maps() || source->blend == XR_BLEND_MULTIPLY))
	{
		look_untextured(slot, look->alpha_header, look->bitmap_tag, count);
		return 0;
	}
	if (source->blend == XR_BLEND_MULTIPLY)
		source->blend = XR_BLEND_MULTIPLY_FADED;
	/* A palettized material: the base map's byte is a place in the palette, which the GPU looks up itself (its
	palettized texture format, 256 colours). A palette of one texel is one colour, whatever the byte. (Another palette
	than the converter's: the base map as it is, a grey.) */
	if (look->palette_header && (source->alpha_texture || !look->alpha_header))
	{
		source->palette = xr_bitmap_texture(look->palette_header);
		/* (asked again: see above) */
		source->texture = xr_bitmap_texture(look->base_header);
		if (source->alpha_texture)
			source->alpha_texture = xr_bitmap_texture(look->alpha_header);
		if (!source->texture || (source->alpha_texture == NULL && look->alpha_header))
			return 0;
		if (source->palette && source->palette->width == 1 && source->palette->height == 1)
		{
			source->texture = source->palette;
			source->palette = NULL;
		}
		else if (source->palette && (source->palette->format != XR_FORMAT_A8R8G8B8 || source->palette->linear || source->palette->width != 256 ||
			source->texture->linear || (source->texture->format != XR_FORMAT_AL8 && source->texture->format != XR_FORMAT_L8)))
			source->palette = NULL;
		if (source->palette)
		{
			xr_texture_touch(source->texture);
			xr_texture_touch(source->palette);
			source->indexed = *source->texture;
			source->indexed.format = XR_FORMAT_P8;
			source->indexed.format_word = (source->texture->format_word & ~0xFF00UL) | 0x0B00UL;
			source->texture = &source->indexed;
			source->palette_rows = source->palette->height;
		}
	}
	if (source->blend == XR_BLEND_OPAQUE || source->blend == XR_BLEND_MOTION_BLUR_STATIC || source->blend == XR_BLEND_MOTION_BLUR_INHIBIT)
		source->blend = XR_BLEND_ALPHA;
	/* (the frame keeps no alpha of its own to multiply by: added by the sprite's alpha instead) */
	if (source->blend == XR_BLEND_ADD_SOURCE_TIMES_DESTINATION_ALPHA)
		source->blend = XR_BLEND_ADD_SOURCE_TIMES_SOURCE_ALPHA;
	/* the blends that take no account of alpha get it in the colour; the ones whose order shows are sorted */
	source->premultiplied = source->blend == XR_BLEND_ADDITIVE || source->blend == XR_BLEND_PREMULTIPLIED_ALPHA || source->blend == XR_BLEND_MAXIMUM ||
		source->blend == XR_BLEND_MULTIPLY_ADD || source->blend == XR_BLEND_MULTIPLY_FADED;
	return 1;
}

/* sprites written one after another into this frame's block, drawn: a draw for each run of the same palette row. How many */
static unsigned long sprites_submit(const struct sprite_source *source, long billboard, const struct sprite_vertex *vertices,
	const unsigned char *rows, unsigned long written, const float *view_projection)
{
	/* (fast78) not zeroed here: memset to zero below, before its first use */
	struct xr_mesh mesh __attribute__((uninitialized));
	unsigned long index, count, drawn = 0;

	__asm__ __volatile__("sfence" ::: "memory");
	memset(&mesh, 0, sizeof(mesh));
	mesh.kind = XR_MESH_WORLD;
	mesh.vertex_stride = sizeof(struct sprite_vertex);
	mesh.position_offset = 0;
	mesh.texcoord_offset = 12;
	mesh.indices = particles.indices;
	mesh.primitive = XR_TRIANGLES;
	mesh.view_projection = view_projection;
	mesh.reversed_depth = 1;
	mesh.texture_scale[0] = mesh.texture_scale[1] = 1.0f;
	mesh.texture = source->texture;
	mesh.filter = XR_FILTER_LINEAR;
	mesh.address_u = mesh.address_v = XR_ADDRESS_WRAP;
	mesh.color[0] = mesh.color[1] = mesh.color[2] = mesh.color[3] = 1.0f;
	mesh.combine = XR_COMBINE_MODULATE;
	/* (mpvis: h3_particle_alpha.py) with the alpha map in the second stage */
	if (source->alpha_texture)
	{
		mesh.alpha_texture = source->alpha_texture;
		mesh.alpha_coordinates = billboard ? particles.corners : NULL;
		mesh.combine = source->premultiplied ? XR_COMBINE_ALPHA_MAP_ADD : XR_COMBINE_ALPHA_MAP;
	}
	mesh.vertex_color_stride = sizeof(struct sprite_vertex);
	mesh.blend = source->blend;
	mesh.alpha_test = -1;
	mesh.depth = XR_DEPTH_READ;
	mesh.cull = XR_CULL_NONE;
	/* (build 84) in the air, as the rest of the world */
	mesh.fog = 1;
	/* (the GPU keeps vertices it fetched by their index: these are new ones at old addresses) */
	xr_state_forget_fetched_vertices();
	/* (one draw, or one for each run of sprites that look their colours up in the same row of the palette) */
	for (index = 0; index < written; index += count)
	{
		for (count = 1; index + count < written && rows[index + count] == rows[index]; count++)
			;
		mesh.vertices = vertices + index * 4;
		mesh.vertex_colors = &vertices[index * 4].color;
		mesh.vertex_count = count * 4;
		mesh.index_count = count * 6;
		mesh.palette = source->palette ? source->palette->physical + rows[index] * 1024UL : 0;
		if (xr_mesh_draw(&mesh))
		{
			drawn += count;
			xr_game_count_draw();
		}
	}
	return drawn;
}

/* one look's particles, farthest first, as sprites */
static void draw_look(int look_index, int first, const short *next, const float eye[3], const float forward[3],
	const float left[3], const float up[3], const float *view_projection)
{
	struct look *slot = &particles.looks[look_index];
	const struct xr_game_particle_look *look = &slot->data;
	/* (fast78) not zeroed: order[0, count) is written by the gathering loop and only those are read (the sort and
	the quads stay below count, which only shrinks) */
	unsigned short order[PARTICLES_MAXIMUM] __attribute__((uninitialized));
	unsigned long count = 0, index, written = 0, first_vertex;
	int member;
	struct sprite_vertex *vertices;
	struct sprite_source source __attribute__((uninitialized));
	unsigned char rows[PARTICLES_MAXIMUM] __attribute__((uninitialized));   /* each sprite's palette row */
	int blend, sorted, block = (int)(xr_frame_count() & 1UL);

	for (member = first; member >= 0; member = next[member])
	{
		struct particle *particle = &particles.pool[member];

		particle->depth = (particle->position[0] - eye[0]) * forward[0] + (particle->position[1] - eye[1]) * forward[1] +
			(particle->position[2] - eye[2]) * forward[2];
		/* (behind the eye, or so near that it would fill the screen) */
		if (particle->depth < 0.08f)
			continue;
		order[count++] = (unsigned short)member;
	}
	if (!count)
		return;
	if (!sprite_source_find(slot, count, &source))
		return;
	blend = source.blend;
	sorted = blend == XR_BLEND_ALPHA || blend == XR_BLEND_PREMULTIPLIED_ALPHA || blend == XR_BLEND_INVERSE_ALPHA ||
		blend == XR_BLEND_MULTIPLY_ADD;
	/* (where the order does not show, the sprites of a palette's row lie together: a draw a row) */
	for (index = 0; index < count && !sorted && source.palette_rows > 1; index++)
		particles.pool[order[index]].depth = (float)palette_row(look, &particles.pool[order[index]], source.palette_rows);
	if (sorted || source.palette_rows > 1)
	{
		/* (an insertion sort: a look has a few dozen particles, mostly in order from the frame before) */
		for (index = 1; index < count; index++)
		{
			const unsigned short moved = order[index];
			const float depth = particles.pool[moved].depth;
			unsigned long place = index;

			while (place > 0 && particles.pool[order[place - 1]].depth < depth)
			{
				order[place] = order[place - 1];
				place--;
			}
			order[place] = moved;
		}
	}
	if (particles.vertex_cursor + count * 4 > particles.vertex_room)
		count = (particles.vertex_room - particles.vertex_cursor) / 4;
	if (!count)
		return;
	first_vertex = particles.vertex_cursor;
	vertices = particles.vertices[block] + first_vertex;
	for (index = 0; index < count; index++)
	{
		const struct particle *particle = &particles.pool[order[index]];
		const float age = particle->age < 0.0f ? 0.0f : particle->age;
		struct sprite_vertex quad[4];
		const float turn = particle->rotation + (look->bitmap_vertical ? 1.5707963f : 0.0f);
		const float turn_cos = (float)cos((double)turn), turn_sin = (float)sin((double)turn);
		float axis_x[3], axis_y[3], color[4], size, aspect;
		float u0 = 0.0f, v0 = 0.0f, du = 1.0f, dv = 1.0f;
		unsigned long word;
		int corner, channel;

		size = particle->size * sample(look->scale, age);
		if (!(size > 0.0005f))
			continue;
		aspect = sample(look->aspect, age);
		aspect = aspect < 0.05f ? 0.05f : aspect > 20.0f ? 20.0f : aspect;
		color[3] = particle->color[3] * sample(look->alpha, age);
		if (!(color[3] > 0.004f))
			continue;
		for (channel = 0; channel < 3; channel++)
			color[channel] = particle->color[channel] * sample(look->color[channel], age) * xr_game_view_light();
		word = color_of(color, source.premultiplied, look_adds(look_index));
		if (look->frame_count > 0)
		{
			long frame = 0;

			if (look->frame_count > 1)
			{
				/* its place among the frames, the first again after the last: the tags' and what it has moved on
				since its birth */
				float place = (particle->frame >= 0.0f ? particle->frame : sample(look->frame, age)) +
					particle->frame_rate * age / particle->inverse_lifespan;

				place -= (float)floor((double)place);
				frame = (long)(place * (float)look->frame_count);
				frame = frame < 0 ? 0 : frame < look->frame_count ? frame : look->frame_count - 1;
			}
			u0 = (float)look->frames[frame][0] * (1.0f / XR_GAME_PARTICLE_FRAME_ONE);
			v0 = (float)look->frames[frame][1] * (1.0f / XR_GAME_PARTICLE_FRAME_ONE);
			du = (float)look->frames[frame][2] * (1.0f / XR_GAME_PARTICLE_FRAME_ONE);
			dv = (float)look->frames[frame][3] * (1.0f / XR_GAME_PARTICLE_FRAME_ONE);
		}
		/* the sprite's two axes in the world, and its turn in their plane */
		sprite_axes(look, particle, eye, left, up, axis_x, axis_y);
		for (channel = 0; channel < 3; channel++)
		{
			const float x = axis_x[channel], y = axis_y[channel];

			axis_x[channel] = x * turn_cos + y * turn_sin;
			axis_y[channel] = y * turn_cos - x * turn_sin;
		}
		for (corner = 0; corner < 4; corner++)
		{
			/* round the quad: (0, 0), (1, 0), (1, 1), (0, 1) of the sprite's rectangle */
			const float s = corner == 1 || corner == 2 ? 1.0f : 0.0f, t = corner >= 2 ? 1.0f : 0.0f;
			/* (a mirrored picture, its alpha map with it: the same texture corners on the other sides) */
			const float x = (look->sprite[0] + (particle->flips & 1 ? 1.0f - s : s) * look->sprite[2]) * size * aspect;
			const float y = (look->sprite[1] + (particle->flips & 2 ? 1.0f - t : t) * look->sprite[3]) * size;

			quad[corner].x = particle->position[0] + axis_x[0] * x + axis_y[0] * y;
			quad[corner].y = particle->position[1] + axis_x[1] * x + axis_y[1] * y;
			quad[corner].z = particle->position[2] + axis_x[2] * x + axis_y[2] * y;
			quad[corner].u = u0 + s * du;
			/* (the picture's first row at the sprite's foot, as the Xbox 360 lays it: what is to stand upright is a
			vertical one, a quarter turn on) */
			quad[corner].v = v0 + t * dv;
			quad[corner].color = word;
		}
		/* (96 bytes: six lots of sixteen) */
		for (corner = 0; corner < 6; corner++)
			stream_16((unsigned char *)(vertices + written * 4) + corner * 16, (const unsigned char *)quad + corner * 16);
		rows[written++] = (unsigned char)(source.palette_rows > 1 ? palette_row(look, particle, source.palette_rows) : 0);
	}
	if (!written)
		return;
	particles.vertex_cursor += written * 4;
	particles.drawn += sprites_submit(&source, look->alpha_billboard, vertices, rows, written, view_projection);
}

#include "xr_trails.h"

void xr_game_particles_draw(const float *eye, const float *forward, const float *left, const float *up, float seconds)
{
	const float *view_projection = xr_game_view_projection();
	unsigned long long before;
	int index;

	if (xr_game_particle_limit() <= 0 || !xr_in_frame() || !eye || !forward || !left || !up || !view_projection)
		return;
	if (!start())
		return;
	before = nx_microseconds();
	if ((particles.frame && xr_frame_count() + 1 > particles.frame + 30) || particles.map_generation != map_now())
	{
		/* no view was drawn for a while (the menus), or a map was loaded since the last frame: what is kept here is
		another map's. (BUILD 75: a map's load draws no frame, so the old map's particles were drawn over the next map
		with texture headers where that map's page cache had been: build 74's crash on the way to the main menu.) */
		memset(particles.pool, 0, (unsigned long)particles.limit * sizeof(struct particle));
		memset(particles.looks, 0, sizeof(particles.looks));
		particles.alive = 0;
		particles.view_count = 0;
		particles.map_generation = map_now();
		strips_forget();
	}
	if (particles.frame != xr_frame_count() + 1)
	{
		particles.frame = xr_frame_count() + 1;
		particles.vertex_cursor = 0;
		particles.view_count = 0;
		strips_advance(advance(seconds));
		if (++particles.frames >= log_frames())
		{
			xr_log("particles: %lu kept, %lu out of sight and %lu turned away or put in an old one's place (the pool full) in %lu frames, %lu sprites a frame (%lu without pixels), at most %lu alive; %lu microseconds a frame",
				particles.spawned, particles.unseen, particles.dropped, particles.frames, particles.drawn / particles.frames,
				particles.untextured / particles.frames, particles.most, particles.microseconds / particles.frames);
			particles.frames = particles.spawned = particles.dropped = particles.unseen = particles.drawn = particles.untextured = 0;
			particles.microseconds = particles.most = 0;
		}
	}
	/* where this view stands and looks, for the particles born before the next frame (xr_game_particle_in_view) */
	if (particles.view_count < VIEWS_MAXIMUM)
	{
		memcpy(particles.views[particles.view_count].eye, eye, 3 * sizeof(float));
		memcpy(particles.views[particles.view_count].forward, forward, 3 * sizeof(float));
		memcpy(particles.views[particles.view_count].left, left, 3 * sizeof(float));
		memcpy(particles.views[particles.view_count].up, up, 3 * sizeof(float));
		particles.view_count++;
	}
	if (particles.alive)
	{
		/* each look's particles as a list, made in one pass over the pool */
		/* (fast78) next not zeroed: next[slot] is written for every live slot, and draw_look reads it only for the
		members of a look's list, which are live slots */
		short first[LOOKS_MAXIMUM], next[PARTICLES_MAXIMUM] __attribute__((uninitialized));
		long slot;

		memset(first, -1, sizeof(first));
		for (slot = particles.limit - 1; slot >= 0; slot--)
		{
			if (particles.pool[slot].alive)
			{
				next[slot] = first[particles.pool[slot].look];
				first[particles.pool[slot].look] = (short)slot;
			}
		}
		/* the blended looks first (smoke, dust), then the ones that add light (flashes, sparks) over them */
		for (index = 0; index < LOOKS_MAXIMUM; index++)
		{
			if (first[index] >= 0 && !look_adds(index))
				draw_look(index, first[index], next, eye, forward, left, up, view_projection);
		}
		for (index = 0; index < LOOKS_MAXIMUM; index++)
		{
			if (first[index] >= 0 && look_adds(index))
				draw_look(index, first[index], next, eye, forward, left, up, view_projection);
		}
	}
	strips_view(eye, forward, left, up, view_projection);
	particles.microseconds += (unsigned long)(nx_microseconds() - before);
}
