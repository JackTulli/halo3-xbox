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

(Build 98) The sprites have a vertex program and register combiners of their
own, with the sheets' palettes and the alpha maps' black points (below).

Not here: particle models (3D debris), lighting from the lightmap, distortion,
blending between frames, collisions of GPU particles.
*/

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <xboxkrnl/xboxkrnl.h>
#include <windows.h>

#include "xr_internal.h"
#include "xr_maths.h"
#include "xr_game.h"

#define PARTICLES_MAXIMUM 512
#define LOOKS_MAXIMUM 64
#define VIEWS_MAXIMUM 4
#define SAMPLES XR_GAME_PARTICLE_SAMPLES

/* a console of 64 MB (port/xbox/src/nx_kernel.c, where the tree has it) */
extern int xbox_memory_small(void) __attribute__((weak));
/* the count of maps loaded (port/xbox/src/nx_pager.c) */
extern unsigned long xbox_map_generation(void) __attribute__((weak));

struct particle
{
	unsigned char alive, transient;
	short look;
	float position[3], velocity[3];
	float age, inverse_lifespan;
	float rotation, spin;
	float size;
	float frame;               /* its own frame, 0 to 1 across the look's frames; negative: the look's, by age */
	float color[4];
	float depth;               /* along the view, for the sort */
};

struct look
{
	unsigned long key;
	unsigned long used_frame;
	struct xr_game_particle_look data;
	int missing_logged;
};

/* a sprite's vertex (build 98: xr_sprite.vp's): the place, the frame's coordinates, the colour, the second colour (the
air's light in red, green and blue, the black point in alpha) and which corner it is */
struct sprite_vertex
{
	float x, y, z;
	float u, v;
	unsigned long color;
	unsigned long second;
	short corner[2];
};

static struct
{
	long limit;                               /* -1: not read yet */
	struct particle pool[PARTICLES_MAXIMUM];
	unsigned long next;                        /* where the search for a free slot starts */
	unsigned long alive;
	struct look looks[LOOKS_MAXIMUM];
	/* the sprites' vertices: two blocks, a frame each in turn (the GPU draws the frame before while this one is
	written) */
	struct sprite_vertex *vertices[2];
	unsigned long vertices_physical[2];
	unsigned long vertex_room;                 /* vertices a block */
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
		particles.limit = limit < 0 ? 0 : limit > PARTICLES_MAXIMUM ? PARTICLES_MAXIMUM : limit;
		xr_log("particles: at most %ld at a time (HALO3_XBOX_PARTICLES; 0: none)", particles.limit);
	}
	return particles.limit;
}

/* which map's load came last: a look holds a texture header in its own map's page cache */
static unsigned long map_now(void)
{
	return xbox_map_generation ? xbox_map_generation() : 0;
}

static unsigned long strips_vertices(void);

static int start(void)
{
	unsigned long index, bytes;

	if (particles.tried)
		return particles.ready;
	particles.tried = 1;
	/* (every view of a split screen draws the particles again, turned to its own camera: room for two views of
	every particle; a third and fourth view get what is left) */
	particles.vertex_room = (unsigned long)xr_game_particle_limit() * 8UL + strips_vertices();
	bytes = (particles.vertex_room * sizeof(struct sprite_vertex) + 4095UL) & ~4095UL;
	for (index = 0; index < 2; index++)
	{
		particles.vertices[index] = nx_physical_alloc(bytes, 0xffffffffUL, 4096, PAGE_READWRITE);
		particles.vertices_physical[index] = particles.vertices[index] ? xr_physical_run(particles.vertices[index], bytes) : 0;
		/* (the sprites are written with stores that fault off a 16-byte boundary: a block starts on a page, and a
		sprite's four vertices are 128 bytes) */
		if (!particles.vertices_physical[index] || ((unsigned long)particles.vertices[index] & 15UL))
		{
			xr_log("particles: no memory the GPU can read for %lu KB of sprites: none are drawn", bytes / 1024);
			return 0;
		}
	}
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
	for (index = 0; index < PARTICLES_MAXIMUM; index++)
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
/* (build 110) xr_game_particle_seen: -1 for what is in front of a camera and only too small at that size (Truth's
burning ship over Africa is thousands of units away, and its fire hundreds wide) */
int xr_game_particle_seen(const float *position, float size)
{
	unsigned long view;
	int small = 0;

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
		{
			small = 1;
			continue;
		}
		return 1;
	}
	if (small)
		return -1;
	particles.unseen++;
	return 0;
}

int xr_game_particle_in_view(const float *position, float size)
{
	return xr_game_particle_seen(position, size) > 0;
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
	if (look && debug_looks())
		xr_log("particles: look %d: palette %s row %ld..%ld/1000, black %ld..%ld/1000, alpha map %s, soft %ld, air %ld, bends %ld",
			look_index, look->palette_header ? "yes" : "no", (long)(look->palette_row[0] * 1000.0f),
			(long)(look->palette_row[SAMPLES - 1] * 1000.0f), (long)(look->black_point[0] * 1000.0f),
			(long)(look->black_point[SAMPLES - 1] * 1000.0f), look->alpha_header ? "yes" : "no", look->soft, look->fogged,
			look->distortion);
	if (particles.alive >= (unsigned long)particles.limit)
	{
		/* full: the new one takes the place of the one nearest its end, which has the least left to show, if any
		is past half its life; else it is turned away */
		float most = 0.5f;

		for (tries = 0; tries < PARTICLES_MAXIMUM; tries++)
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
	for (tries = 0; !particle && tries < PARTICLES_MAXIMUM; tries++)
	{
		struct particle *candidate = &particles.pool[(particles.next + tries) % PARTICLES_MAXIMUM];

		if (!candidate->alive)
		{
			particle = candidate;
			particles.next = (particles.next + tries + 1) % PARTICLES_MAXIMUM;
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
	particle->look = (short)look_index;
	memcpy(particle->position, source->position, sizeof(particle->position));
	memcpy(particle->velocity, source->velocity, sizeof(particle->velocity));
	particle->age = source->age;
	particle->inverse_lifespan = source->inverse_lifespan;
	particle->rotation = source->rotation;
	particle->spin = source->spin;
	particle->size = source->size;
	particle->frame = source->frame;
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

/* every particle a step on: once a frame, whatever the views */
static void advance(float seconds)
{
	float step = seconds - particles.seconds;
	unsigned long index;

	particles.seconds = seconds;
	/* (the first frame, a new map's clock: no step) */
	if (step < 0.0f || step > 2.0f)
		step = 0.0f;
	for (index = 0; index < PARTICLES_MAXIMUM; index++)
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
}

/* sixteen bytes to memory, past the caches (xr_water.c): the destination on a 16-byte boundary, the source anywhere */
static inline void stream_16(void *destination, const void *source)
{
	__asm__ __volatile__("movups (%1), %%xmm0\n\tmovntps %%xmm0, (%0)" : : "r"(destination), "r"(source) : "xmm0", "memory");
}

/* ---------- (build 98) the sprites' own vertex program, register combiners and palettes

The Xbox 360's particle shader, as far as this GPU goes. Many of Halo 3's particle sheets are grey: the material looks
their numbers up in a palette (a row of 256 colours: a fire's goes from black through red and yellow to white), and
moves down the palette's rows as the particle ages (an explosion cools into smoke). Drawn without it an explosion was
grey. The NV2A reads an 8-bit texture through a palette itself: the same texels in place, bound as palette numbers.

The shape comes from an alpha map less a black point that rises over the particle's life (smoke thins out from its
edges instead of fading as a whole); without it the haze that fills a sheet's empty corners showed as a square. The
Xbox 360's remap is min(a, (a - b) (1 + b) / (1 - b)); here it is (a - b) / (1 - b), the slope in the colour's alpha.

A sprite that multiplies what is behind it is taken to white (which multiplies by one) where its alpha ends. */

static const unsigned long program_sprite[] =
{
#include "programs/xr_sprite.inl"
};

#define NV097_SET_TEXTURE_PALETTE 0x1B20
#define SPRITE_CONSTANT_FIRST 76
#define SPRITE_CONSTANT_COUNT 7
#define SPRITE_PIXEL_CENTER 0.53125f
#define PALETTES_MAXIMUM 64
#define PALETTE_BYTES 1024
#define PALETTE_ROWS 16              /* the rows a palette taller than one is taken at */
#define RUNS_MAXIMUM 48

/* how the sprite's colour and alpha come out (the combiners' last stage) */
enum
{
	SPRITE_COVERS,                   /* the colour under the air, the alpha for the blend */
	SPRITE_ADDS,                     /* the colour as it is (the particle's alpha already in it) */
	SPRITE_ADDS_SHAPED,              /* the colour times the alpha */
	SPRITE_MULTIPLIES,               /* toward white by the alpha */
	SPRITE_MULTIPLIES_TWICE,         /* toward grey */
	SPRITE_WAYS
};

static struct
{
	unsigned char *memory;
	unsigned long physical;
	long count;
	int tried;
	struct
	{
		const void *header;
		long row;
		unsigned long used_frame;
		int ramp;
	} entries[PALETTES_MAXIMUM];
	unsigned long built, missed;
} palettes;

static void palettes_forget(void)
{
	memset(palettes.entries, 0, sizeof(palettes.entries));
}

/* a texel of a palette (0 to 1 across and down), between its neighbours as the Xbox 360's filter had it */
static int palette_line(const void *header, float down, unsigned long width, unsigned long height, float (*line)[4])
{
	float rows[2] = { 0.5f, 0.5f }, share = 0.0f;
	unsigned long index, pass, passes = 1;
	int channel;

	if (height > 1)
	{
		const float place = down * (float)(height - 1);
		const unsigned long upper = place >= (float)(height - 1) ? height - 1 : (unsigned long)place;

		share = place - (float)upper;
		rows[0] = ((float)upper + 0.5f) / (float)height;
		if (share > 0.01f && upper + 1 < height)
		{
			rows[1] = ((float)upper + 1.5f) / (float)height;
			passes = 2;
		}
	}
	for (pass = 0; pass < passes; pass++)
	{
		for (index = 0; index < width; index++)
		{
			float texel[4];

			if (!xr_bitmap_console_texel(header, ((float)index + 0.5f) / (float)width, rows[pass], 0, 1, texel))
				return 0;
			for (channel = 0; channel < 4; channel++)
				line[index][channel] = pass ? line[index][channel] + (texel[channel] - line[index][channel]) * share :
					texel[channel];
		}
	}
	return 1;
}

static void palettes_start(void)
{
	if (!palettes.tried)
	{
		palettes.tried = 1;
		palettes.count = xr_game_particle_limit() > 128 ? PALETTES_MAXIMUM : PALETTES_MAXIMUM / 2;
		palettes.memory = nx_physical_alloc((unsigned long)palettes.count * PALETTE_BYTES, 0xffffffffUL, 4096, PAGE_READWRITE);
		palettes.physical = palettes.memory ?
			xr_physical_run(palettes.memory, (unsigned long)palettes.count * PALETTE_BYTES) : 0;
		if (!palettes.physical)
			xr_log("particles: no memory the GPU reads for %ld palettes: the sheets are drawn grey", palettes.count);
	}
}

/* the physical address of a palette's row as the NV2A reads one (256 words, blue in the low byte); 0: none */
/* (build 105) with no header: a ramp from linear light to the display's terms, for a grey sheet whose own colour the sprite
shows (a rocket's smoke: drawn as it is stored it was a black ball); the row 0 with the number as its alpha too, 1 opaque.
RAMP_ROW more than a row: that row with its colours taken there. */
#define RAMP_ROW 64
static unsigned long palette_for(const void *header, long row, unsigned long width, unsigned long height)
{
	static float shown[256];
	static float line[256][4];           /* (one thread draws) */
	unsigned long words[4] __attribute__((aligned(16)));
	const unsigned long frame = xr_frame_count() + 1;
	unsigned char *out;
	long index, oldest = -1;

	palettes_start();
	if (!palettes.physical || !width || width > 256)
		return 0;
	for (index = 0; index < palettes.count; index++)
	{
		if (palettes.entries[index].header == header && palettes.entries[index].row == row &&
			(header || palettes.entries[index].ramp))
		{
			palettes.entries[index].used_frame = frame;
			return palettes.physical + (unsigned long)index * PALETTE_BYTES;
		}
		/* (the GPU may be two frames behind: a row used since then keeps its place) */
		if (((!palettes.entries[index].header && !palettes.entries[index].ramp) || palettes.entries[index].used_frame + 3 < frame) &&
			(oldest < 0 || palettes.entries[index].used_frame < palettes.entries[oldest].used_frame))
			oldest = index;
	}
	if (shown[255] == 0.0f)
		for (index = 0; index < 256; index++)
			shown[index] = powf((float)index * (1.0f / 255.0f), 1.0f / 2.2f);
	if (!header)
		for (index = 0; index < 256; index++)
		{
			line[index][0] = line[index][1] = line[index][2] = shown[index];
			line[index][3] = row ? 1.0f : (float)index * (1.0f / 255.0f);
		}
	if (oldest < 0 || (header && !palette_line(header, (float)(row % RAMP_ROW) / (float)(PALETTE_ROWS - 1), width, height, line)))
	{
		palettes.missed++;
		return 0;
	}
	out = palettes.memory + (unsigned long)oldest * PALETTE_BYTES;
	for (index = 0; index < 256; index++)
	{
		const float place = (float)index * (1.0f / 255.0f) * (float)width - 0.5f;
		const long left = place <= 0.0f ? 0 : (long)place >= (long)width - 1 ? (long)width - 1 : (long)place;
		const long right = left + 1 < (long)width ? left + 1 : left;
		const float share = place <= 0.0f ? 0.0f : place - (float)left > 1.0f ? 1.0f : place - (float)left;
		unsigned long word = 0;
		int channel;

		for (channel = 0; channel < 4; channel++)
		{
			float value = line[left][channel] + (line[right][channel] - line[left][channel]) * share;

			if (header && row >= RAMP_ROW && channel != 3)
				value = shown[(long)(value * 255.0f + 0.5f) & 255];
			word |= (unsigned long)(value * 255.0f + 0.5f) << (channel == 3 ? 24 : 16 - 8 * channel);
		}
		words[index & 3] = word;
		if ((index & 3) == 3)
			stream_16(out + (index - 3) * 4, words);
	}
	__asm__ __volatile__("sfence" ::: "memory");
	palettes.entries[oldest].header = header;
	palettes.entries[oldest].row = row;
	palettes.entries[oldest].ramp = !header;
	palettes.entries[oldest].used_frame = frame;
	palettes.built++;
	return palettes.physical + (unsigned long)oldest * PALETTE_BYTES;
}

/* (build 108) palettes of other units' (xr_game.c's round counters) in the same memory: the one kept under a key (odd,
which no header's address is) and a check, or 0; and 256 words kept under them, or 0 where every place is in use */
unsigned long xr_palette_find(unsigned long key, long check)
{
	long index;

	for (index = 0; index < palettes.count; index++)
	{
		if (palettes.entries[index].header == (const void *)key && palettes.entries[index].row == check)
		{
			palettes.entries[index].used_frame = xr_frame_count() + 1;
			return palettes.physical + (unsigned long)index * PALETTE_BYTES;
		}
	}
	return 0;
}
unsigned long xr_palette_keep(unsigned long key, long check, const unsigned long words[256])
{
	const unsigned long frame = xr_frame_count() + 1;
	unsigned long four[4] __attribute__((aligned(16)));
	long index, oldest = -1;

	palettes_start();
	if (!palettes.physical)
		return 0;
	for (index = 0; index < palettes.count; index++)
	{
		if (((!palettes.entries[index].header && !palettes.entries[index].ramp) || palettes.entries[index].used_frame + 3 < frame) &&
			(oldest < 0 || palettes.entries[index].used_frame < palettes.entries[oldest].used_frame))
			oldest = index;
	}
	if (oldest < 0)
		return 0;
	for (index = 0; index < 256; index += 4)
	{
		memcpy(four, words + index, sizeof(four));
		stream_16(palettes.memory + (unsigned long)oldest * PALETTE_BYTES + (unsigned long)index * 4, four);
	}
	__asm__ __volatile__("sfence" ::: "memory");
	palettes.entries[oldest].header = (const void *)key;
	palettes.entries[oldest].row = check;
	palettes.entries[oldest].ramp = 0;
	palettes.entries[oldest].used_frame = frame;
	return palettes.physical + (unsigned long)oldest * PALETTE_BYTES;
}

/* The register combiners. Each input byte: the register (4 the first colour, 5 the second, 8 and 9 the textures, C R0,
0 zero), 0x10 its alpha, 0x20 one less it, 0xE0 minus it. shape: where the alpha comes from (0 the first texture, 1 the
alpha map, 2 their product). */
static void sprite_combiners(int way, int shape)
{
	unsigned long stages[4][4];
	unsigned long count = 3;

	/* the first texture times the colour; the shape */
	stages[0][0] = 0x08040000UL;
	stages[0][1] = shape == 2 ? 0x18190000UL : shape == 1 ? 0x19300000UL : 0x18300000UL;
	stages[0][2] = 0xC0UL;
	stages[0][3] = 0xC0UL;
	/* plus the air's light; less the black point */
	stages[1][0] = way == SPRITE_COVERS ? 0x0C200520UL : 0UL;
	stages[1][1] = 0x1C30F530UL;
	stages[1][2] = way == SPRITE_COVERS ? 0xC00UL : 0UL;
	stages[1][3] = 0xC00UL;
	/* times the particle's alpha over the shape's range, four times over */
	stages[2][0] = 0UL;
	stages[2][1] = 0x1C140000UL;
	stages[2][2] = 0UL;
	stages[2][3] = 0x200C0UL;
	if (way >= SPRITE_ADDS_SHAPED)
	{
		stages[3][0] = way == SPRITE_ADDS_SHAPED ? 0x0C1C0000UL : way == SPRITE_MULTIPLIES ? 0x0C1C203CUL : 0x0C1C013CUL;
		stages[3][1] = 0UL;
		stages[3][2] = way == SPRITE_ADDS_SHAPED ? 0xC0UL : 0xC00UL;
		stages[3][3] = 0UL;
		count = 4;
	}
	xr_state_combiners(0x980UL + (unsigned long)way * 4 + (unsigned long)shape, count,
		(const unsigned long (*)[4])stages, 0x0000000CUL, 0x00001C80UL);
	xr_state_combiner_factors(0x80808080UL, 0x80808080UL);
}

/* first to first + count of the block's sprites from the vertex the arrays start at */
static void sprite_triangles(unsigned long first, unsigned long count)
{
	const unsigned short *indices = particles.indices + first * 6;
	unsigned long *p;

	xr_push_end(xr_push1(xr_push_begin(2), NV097_SET_BEGIN_END, XR_TRIANGLES));
	count *= 3;                          /* (six indices a sprite, two a word) */
	while (count)
	{
		const unsigned long batch = count > 1024 ? 1024 : count;

		p = xr_push_begin(batch + 1);
		p[0] = XR_METHOD_SAME(batch, NV097_ARRAY_ELEMENT16);
		memcpy(p + 1, indices, batch * 4);
		xr_push_end(p + 1 + batch);
		indices += batch * 2;
		count -= batch;
	}
	xr_push_end(xr_push1(xr_push_begin(2), NV097_SET_BEGIN_END, 0));
}

/* the two colours of a sprite: the tags' colours are the Xbox 360's, brighter than white where a flash is to bloom (a
plasma spark is 1.3, 2.1, 4.8; a grenade's flash 25): brought down to the brightest a byte holds with the hue kept, not
each channel cut off at one, which would turn every such colour white. Where the sprite adds its light, up to four
times of what was lost goes into its alpha, so that a faint flash is still a flash. */
static void sprite_colors(const float color[4], int way, float black, unsigned long air, unsigned long *first,
	unsigned long *second)
{
	const float through = (float)(air >> 24) * (1.0f / 255.0f);
	float alpha = color[3] < 0.0f ? 0.0f : color[3], most, scale, slope;
	int channel;

	most = color[0] > color[1] ? color[0] : color[1];
	most = most > color[2] ? most : color[2];
	scale = most > 1.0f ? 1.0f / most : 1.0f;
	if ((way == SPRITE_ADDS || way == SPRITE_ADDS_SHAPED) && most > 1.0f)
		alpha *= most > 2.0f ? 2.0f : most;
	alpha = alpha > 1.0f ? 1.0f : alpha;
	/* the air: a sprite that covers fades toward the air's light, one that adds loses what the air takes, one that
	multiplies multiplies less */
	if (way == SPRITE_ADDS)
		scale *= alpha * through;
	else if (way == SPRITE_COVERS || way == SPRITE_ADDS_SHAPED)
		scale *= through;
	else
		alpha *= through;
	black = black < 0.0f ? 0.0f : black > 0.9f ? 0.9f : black;
	slope = alpha * 0.25f / (1.0f - black);
	*first = (unsigned long)((slope > 1.0f ? 1.0f : slope) * 255.0f + 0.5f) << 24;
	for (channel = 0; channel < 3; channel++)
	{
		float value = color[channel] * scale;

		value = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
		*first |= (unsigned long)(value * 255.0f + 0.5f) << (16 - 8 * channel);
	}
	*second = (air & 0xFFFFFFUL) | (unsigned long)(black * 255.0f + 0.5f) << 24;
}

/* a texture of the converted maps as a sheet of frames: only the levels whose frames are still 8 texels across or
more (a smaller one mixes a frame with its neighbours), and as palette numbers when it is to be */
static const struct xr_texture *sheet_of(const struct xr_texture *texture, const struct xr_game_particle_look *look,
	int palettized, struct xr_texture *copy)
{
	float across = look->frame_count > 1 ? look->frames[0][2] * (float)texture->width : (float)texture->width;
	const float down = look->frame_count > 1 ? look->frames[0][3] * (float)texture->height : (float)texture->height;
	unsigned long levels = 1;

	*copy = *texture;
	across = across < down ? across : down;
	if (!texture->linear && look->frame_count > 1)
	{
		while (across >= 16.0f && levels < texture->levels)
		{
			across *= 0.5f;
			levels++;
		}
		copy->levels = (unsigned char)levels;
		copy->format_word = (copy->format_word & ~0xF0000UL) | (levels << 16);
	}
	if (palettized)
		copy->format_word = (copy->format_word & ~0xFF00UL) | 0x0B00UL;   /* (SZ_I8_A8R8G8B8) */
	return copy;
}

/* a look whose sprites add their light to the frame: drawn after the ones that cover it */
static int look_adds(int index)
{
	const long blend = particles.looks[index].data.blend_mode;

	return blend == XR_BLEND_ADDITIVE || blend == XR_BLEND_ADD_SOURCE_TIMES_SOURCE_ALPHA ||
		blend == XR_BLEND_ADD_SOURCE_TIMES_DESTINATION_ALPHA || blend == XR_BLEND_MAXIMUM;
}

/* one look's particles, farthest first, as sprites */
static void draw_look(int look_index, int first, const short *next, const float eye[3], const float forward[3],
	const float left[3], const float up[3], const float *view_projection)
{
	struct look *slot = &particles.looks[look_index];
	const struct xr_game_particle_look *look = &slot->data;
	const struct xr_viewport *viewport = xr_viewport();
	/* (fast78) not zeroed: order[0, count) is written by the gathering loop and only those are read (the sort and
	the quads stay below count, which only shrinks) */
	unsigned short order[PARTICLES_MAXIMUM] __attribute__((uninitialized));
	unsigned char rows[PARTICLES_MAXIMUM] __attribute__((uninitialized));   /* (by the particle's slot) */
	struct
	{
		unsigned long first, count;
		long row;
	} runs[RUNS_MAXIMUM];
	unsigned long count = 0, index, written = 0, first_vertex, palette_width = 0, palette_height = 0, run_count = 0;
	int member;
	struct sprite_vertex *vertices;
	struct xr_texture *texture, *alpha_texture = NULL;
	const struct xr_texture *sheet, *shape = NULL;
	static struct xr_texture sheet_copy, shape_copy;   /* (the state cache keeps their addresses for a moment) */
	int blend = look->blend_mode >= 0 && look->blend_mode < XR_BLEND_COUNT ? (int)look->blend_mode : XR_BLEND_ALPHA;
	int way, sorted, palettized, ramp, block = (int)(xr_frame_count() & 1UL);
	float constants[SPRITE_CONSTANT_COUNT][4], half_width, half_height, depth_low, depth_range, inset_u, inset_v;
	unsigned long formats[XR_SLOT_COUNT], offsets[XR_SLOT_COUNT], base;

	/* (what only bends the frame behind it needs that frame as a texture: a heat haze drawn as it is was a square) */
	if (look->distortion || viewport->right <= viewport->left || viewport->bottom <= viewport->top)
		return;
	for (member = first; member >= 0; member = next[member])
	{
		struct particle *particle = &particles.pool[member];

		particle->depth = (particle->position[0] - eye[0]) * forward[0] + (particle->position[1] - eye[1]) * forward[1] +
			(particle->position[2] - eye[2]) * forward[2];
		/* (behind the eye, or so near that it would fill the screen) */
		if (particle->depth < 0.08f)
			continue;
		rows[member] = 0;
		order[count++] = (unsigned short)member;
	}
	if (!count)
		return;
	/* (mpvis: h3_particle_alpha.py) the base map's colour and the alpha map's shape, each texture asked again after
	the other: a texture made for one may have cleared the renderer's table of the other */
	texture = NULL;
	if (look->alpha_header && look->base_header && alpha_maps())
	{
		texture = xr_bitmap_texture_capped(look->base_header, 256);
		alpha_texture = texture ? xr_bitmap_texture_capped(look->alpha_header, 256) : NULL;
		texture = alpha_texture ? xr_bitmap_texture_capped(look->base_header, 256) : NULL;
		if (!texture || texture->linear || alpha_texture->linear)
			texture = alpha_texture = NULL;
	}
	if (!texture)
		texture = look->texture_header && look->texture_header != (const void *)-1 ?
			xr_bitmap_texture_capped(look->texture_header, 256) : NULL;
	if (!texture)
	{
		particles.untextured += count;
		if (!slot->missing_logged)
		{
			unsigned long format = 0;
			int why = look->texture_header ? xr_bitmap_texture_missing(look->texture_header, &format) : 1;

			slot->missing_logged = 1;
			xr_log("particles: no pixels for the particles of tag %08lx (bitmap %08lx: %s, format %lu): they are not drawn",
				(unsigned long)look->particle_tag, (unsigned long)look->bitmap_tag, why == 1 ? "no texture header" :
				why == 2 ? "its data is not in the map" : why == 3 ? "a format this renderer does not read" : "no room",
				format);
		}
		return;
	}
	/* an 8-bit sheet's numbers through the palette; a sheet stored another way is drawn as it is */
	palettized = look->palette_header && !texture->linear && (texture->format == XR_FORMAT_L8 ||
		texture->format == XR_FORMAT_AL8 || texture->format == XR_FORMAT_A8) &&
		xr_bitmap_console_size(look->palette_header, &palette_width, &palette_height) && palette_width <= 256;
	ramp = !palettized && !look->palette_header && look->linear_base && !texture->linear &&
		(texture->format == XR_FORMAT_L8 || texture->format == XR_FORMAT_AL8);
	/* (the frame keeps no alpha of its own to multiply by: added by the sprite's alpha instead) */
	if (blend == XR_BLEND_ADD_SOURCE_TIMES_DESTINATION_ALPHA)
		blend = XR_BLEND_ADD_SOURCE_TIMES_SOURCE_ALPHA;
	if (blend == XR_BLEND_OPAQUE || blend == XR_BLEND_MOTION_BLUR_STATIC || blend == XR_BLEND_MOTION_BLUR_INHIBIT)
		blend = XR_BLEND_ALPHA;
	way = blend == XR_BLEND_MULTIPLY ? SPRITE_MULTIPLIES : blend == XR_BLEND_DOUBLE_MULTIPLY ? SPRITE_MULTIPLIES_TWICE :
		blend == XR_BLEND_ADDITIVE || blend == XR_BLEND_MAXIMUM || blend == XR_BLEND_MULTIPLY_ADD ||
		blend == XR_BLEND_PREMULTIPLIED_ALPHA ? (alpha_texture ? SPRITE_ADDS_SHAPED : SPRITE_ADDS) :
		blend == XR_BLEND_ADD_SOURCE_TIMES_SOURCE_ALPHA ? SPRITE_ADDS_SHAPED : SPRITE_COVERS;
	/* (the shaped colour is added as it is: the blend that would take the alpha a second time becomes plain) */
	if (blend == XR_BLEND_ADD_SOURCE_TIMES_SOURCE_ALPHA)
		blend = XR_BLEND_ADDITIVE;
	sorted = way != SPRITE_ADDS && way != SPRITE_ADDS_SHAPED;
	if (sorted || blend == XR_BLEND_PREMULTIPLIED_ALPHA)
	{
		/* (an insertion sort: a look has a few dozen particles, mostly in order from the frame before) */
		sorted = 1;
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
	/* the palette's row for each; where the order does not show, the same rows together (a draw for each row) */
	if (palettized && palette_height > 1)
	{
		for (index = 0; index < count; index++)
		{
			const float down = sample(look->palette_row, particles.pool[order[index]].age);

			rows[order[index]] = (unsigned char)((down <= 0.0f ? 0.0f : down >= 1.0f ? 1.0f : down) *
				(float)(PALETTE_ROWS - 1) + 0.5f);
		}
		for (index = 1; !sorted && index < count; index++)
		{
			const unsigned short moved = order[index];
			unsigned long place = index;

			while (place > 0 && rows[order[place - 1]] > rows[moved])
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
	/* (half a texel in from a frame's edges: the filter would take the next frame's) */
	inset_u = look->frame_count > 1 && !texture->linear ? 0.5f / (float)texture->width : 0.0f;
	inset_v = look->frame_count > 1 && !texture->linear ? 0.5f / (float)texture->height : 0.0f;
	for (index = 0; index < count; index++)
	{
		const struct particle *particle = &particles.pool[order[index]];
		const float age = particle->age < 0.0f ? 0.0f : particle->age;
		struct sprite_vertex quad[4];
		float axis_x[3], axis_y[3], color[4], place[3], size, aspect, frame_value, nearer = 1.0f;
		float u0 = 0.0f, v0 = 0.0f, du = 1.0f, dv = 1.0f;
		unsigned long word, second;
		int corner, channel;

		size = particle->size * sample(look->scale, age);
		if (!(size > 0.0005f))
			continue;
		aspect = sample(look->aspect, age);
		aspect = aspect < 0.05f ? 0.05f : aspect > 20.0f ? 20.0f : aspect;
		color[3] = particle->color[3] * sample(look->alpha, age);
		/* (a cloud the camera is about to pass through thins out before it) */
		if (way == SPRITE_COVERS && size > 0.25f && particle->depth < 1.0f)
			color[3] *= particle->depth;
		if (!(color[3] > 0.004f))
			continue;
		for (channel = 0; channel < 3; channel++)
			color[channel] = particle->color[channel] * sample(look->color[channel], age);
		sprite_colors(color, way, sample(look->black_point, age), look->fogged ? xr_fog_at(particle->position) :
			0xFF000000UL, &word, &second);
		if (look->frame_count > 0)
		{
			long frame = 0;

			if (look->frame_count > 1)
			{
				/* (a value up to one is a place among the frames; a larger one a frame's number) */
				frame_value = particle->frame >= 0.0f ? particle->frame : sample(look->frame, age);
				frame = (long)(frame_value <= 1.0f ? frame_value * (float)look->frame_count : frame_value);
				frame = frame < 0 ? 0 : frame % look->frame_count;
			}
			u0 = look->frames[frame][0] + inset_u;
			v0 = look->frames[frame][1] + inset_v;
			du = look->frames[frame][2] - 2.0f * inset_u;
			dv = look->frames[frame][3] - 2.0f * inset_v;
		}
		if (texture->linear)
		{
			u0 *= (float)texture->width;
			du *= (float)texture->width;
			v0 *= (float)texture->height;
			dv *= (float)texture->height;
		}
		/* the sprite's two axes in the world */
		if (look->billboard == 2 || look->billboard == 3)
		{
			/* along the particle's flight: its long axis the velocity, its other square to that and to the view */
			float to_eye[3], length;

			memcpy(axis_x, particle->velocity, sizeof(axis_x));
			length = xr_sqrtf((axis_x[0] * axis_x[0] + axis_x[1] * axis_x[1] + axis_x[2] * axis_x[2]));
			if (length < 0.0001f)
			{
				axis_x[0] = -left[0];
				axis_x[1] = -left[1];
				axis_x[2] = -left[2];
				length = 1.0f;
			}
			axis_x[0] /= length;
			axis_x[1] /= length;
			axis_x[2] /= length;
			to_eye[0] = eye[0] - particle->position[0];
			to_eye[1] = eye[1] - particle->position[1];
			to_eye[2] = eye[2] - particle->position[2];
			axis_y[0] = to_eye[1] * axis_x[2] - to_eye[2] * axis_x[1];
			axis_y[1] = to_eye[2] * axis_x[0] - to_eye[0] * axis_x[2];
			axis_y[2] = to_eye[0] * axis_x[1] - to_eye[1] * axis_x[0];
			length = xr_sqrtf((axis_y[0] * axis_y[0] + axis_y[1] * axis_y[1] + axis_y[2] * axis_y[2]));
			if (length < 0.0001f)
			{
				memcpy(axis_y, up, sizeof(axis_y));
				length = 1.0f;
			}
			axis_y[0] /= length;
			axis_y[1] /= length;
			axis_y[2] /= length;
		}
		else
		{
			double sine, cosine;
			float turn_cos, turn_sin;

			xr_sine_cosine((double)particle->rotation, &sine, &cosine);
			turn_cos = (float)cosine;
			turn_sin = (float)sine;

			if (look->billboard == 5 || look->billboard == 7)
			{
				/* flat on the ground */
				axis_x[0] = turn_cos;
				axis_x[1] = turn_sin;
				axis_x[2] = 0.0f;
				axis_y[0] = -turn_sin;
				axis_y[1] = turn_cos;
				axis_y[2] = 0.0f;
			}
			else
			{
				/* facing the screen, turned about the view */
				for (channel = 0; channel < 3; channel++)
				{
					axis_x[channel] = -left[channel] * turn_cos + up[channel] * turn_sin;
					axis_y[channel] = left[channel] * turn_sin + up[channel] * turn_cos;
				}
			}
		}
		/* The Xbox 360 faded a cloud out where it met the ground or a wall, from the depth buffer, which this GPU
		cannot read while it draws. Taken a part of its size nearer to the eye, along the lines of sight (so that it
		covers the same of the screen), a cloud that touches the ground is no longer cut off along a line. */
		if (look->soft && look->billboard != 5 && look->billboard != 7)
		{
			const float pull = size * 0.4f / particle->depth;

			nearer = 1.0f - (pull > 0.35f ? 0.35f : pull);
		}
		for (channel = 0; channel < 3; channel++)
			place[channel] = eye[channel] + (particle->position[channel] - eye[channel]) * nearer;
		size *= nearer;
		for (corner = 0; corner < 4; corner++)
		{
			/* round the quad: (0, 0), (1, 0), (1, 1), (0, 1) of the sprite's rectangle */
			const float s = corner == 1 || corner == 2 ? 1.0f : 0.0f, t = corner >= 2 ? 1.0f : 0.0f;
			const float x = (look->sprite[0] + s * look->sprite[2]) * size * aspect;
			const float y = (look->sprite[1] + t * look->sprite[3]) * size;

			quad[corner].x = place[0] + axis_x[0] * x + axis_y[0] * y;
			quad[corner].y = place[1] + axis_x[1] * x + axis_y[1] * y;
			quad[corner].z = place[2] + axis_x[2] * x + axis_y[2] * y;
			quad[corner].u = u0 + s * du;
			quad[corner].v = v0 + (1.0f - t) * dv;
			quad[corner].color = word;
			quad[corner].second = second;
			quad[corner].corner[0] = (short)s;
			quad[corner].corner[1] = (short)(1.0f - t);
		}
		/* (128 bytes: eight lots of sixteen) */
		for (corner = 0; corner < 8; corner++)
			stream_16((unsigned char *)(vertices + written * 4) + corner * 16, (const unsigned char *)quad + corner * 16);
		if (!run_count || (runs[run_count - 1].row != rows[order[index]] && run_count < RUNS_MAXIMUM))
		{
			runs[run_count].first = written;
			runs[run_count].count = 0;
			runs[run_count].row = rows[order[index]];
			run_count++;
		}
		runs[run_count - 1].count++;
		written++;
	}
	__asm__ __volatile__("sfence" ::: "memory");
	if (!written)
		return;
	particles.vertex_cursor += written * 4;

	/* ---------- the constants: the view, as xr_mesh.c's draws have it (the near plane at depth 1) */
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
	constants[6][0] = look->alpha_billboard ? 0.0f : 1.0f;
	constants[6][1] = look->alpha_billboard ? 1.0f : 0.0f;
	constants[6][2] = 0.0f;
	constants[6][3] = 1.0f;

	/* ---------- the state */
	xr_state_overlay_program(program_sprite, sizeof(program_sprite) / sizeof(program_sprite[0]));
	xr_state_constants(SPRITE_CONSTANT_FIRST, &constants[0][0], SPRITE_CONSTANT_COUNT);
	xr_state_depth(XR_DEPTH_READ);
	xr_state_cull(XR_CULL_NONE);
	xr_state_alpha_test(-1);
	xr_state_blend(blend);
	xr_state_fog(XR_FOG_NONE, 0);        /* (the air is in the colours) */
	sprite_combiners(way, !alpha_texture ? 0 : look->alpha_product ? 2 : 1);
	for (index = 0; index < XR_SLOT_COUNT; index++)
	{
		formats[index] = XR_SLOT_DISABLED;
		offsets[index] = 0;
	}
	base = particles.vertices_physical[block] + first_vertex * sizeof(struct sprite_vertex);
	formats[XR_SLOT_POSITION] = XR_SLOT_FLOATS(3, sizeof(struct sprite_vertex));
	offsets[XR_SLOT_POSITION] = base;
	formats[XR_SLOT_TEXCOORD0] = XR_SLOT_FLOATS(2, sizeof(struct sprite_vertex));
	offsets[XR_SLOT_TEXCOORD0] = base + 12;
	formats[XR_SLOT_DIFFUSE] = XR_SLOT_COLOR(sizeof(struct sprite_vertex));
	offsets[XR_SLOT_DIFFUSE] = base + 20;
	formats[XR_SLOT_SPECULAR] = XR_SLOT_COLOR(sizeof(struct sprite_vertex));
	offsets[XR_SLOT_SPECULAR] = base + 24;
	formats[XR_SLOT_TEXCOORD1] = XR_SLOT_SHORTS(2, sizeof(struct sprite_vertex));
	offsets[XR_SLOT_TEXCOORD1] = base + 28;
	/* (the GPU keeps vertices it fetched by their index: these are new ones at old addresses) */
	xr_state_forget_fetched_vertices();
	xr_state_vertex_arrays(formats, offsets);
	xr_texture_touch(texture);
	if (alpha_texture)
	{
		xr_texture_touch(alpha_texture);
		shape = look->alpha_billboard ? alpha_texture : sheet_of(alpha_texture, look, 0, &shape_copy);
	}
	xr_state_texture(1, shape, XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	xr_state_texture(2, NULL, 0, 0, 0);
	xr_state_texture(3, NULL, 0, 0, 0);
	for (index = 0; index < run_count; index++)
	{
		const unsigned long palette = palettized ?
			palette_for(look->palette_header, runs[index].row + (look->linear_palette ? RAMP_ROW : 0), palette_width, palette_height) :
			ramp ? palette_for(NULL, texture->format == XR_FORMAT_L8, 256, 1) : 0;

		sheet = sheet_of(texture, look, palette != 0, &sheet_copy);
		if (palette)
			xr_push_end(xr_push1(xr_push_begin(2), NV097_SET_TEXTURE_PALETTE, palette));
		xr_state_texture(0, sheet, XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
		sprite_triangles(runs[index].first, runs[index].count);
		xr_game_count_draw();
	}
	particles.drawn += written;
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
		memset(particles.pool, 0, sizeof(particles.pool));
		memset(particles.looks, 0, sizeof(particles.looks));
		palettes_forget();
		strips_forget();
		particles.alive = 0;
		particles.view_count = 0;
		particles.map_generation = map_now();
	}
	if (particles.frame != xr_frame_count() + 1)
	{
		particles.frame = xr_frame_count() + 1;
		particles.vertex_cursor = 0;
		particles.view_count = 0;
		strips_advance(seconds > strips.seconds && seconds < strips.seconds + 2.0f ? seconds - strips.seconds : 0.0f);
		advance(seconds);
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
	/* (the trails, beams and light volumes of this view: xr_trails.h) */
	memcpy(strips.eye, eye, sizeof(strips.eye));
	memcpy(strips.forward, forward, sizeof(strips.forward));
	memcpy(strips.left, left, sizeof(strips.left));
	memcpy(strips.up, up, sizeof(strips.up));
	strips.seconds = seconds;
	strips.run_count = 0;
	strips.open = xr_frame_count() + 1;
	if (particles.alive)
	{
		/* each look's particles as a list, made in one pass over the pool */
		/* (fast78) next not zeroed: next[slot] is written for every live slot, and draw_look reads it only for the
		members of a look's list, which are live slots */
		short first[LOOKS_MAXIMUM], next[PARTICLES_MAXIMUM] __attribute__((uninitialized));
		long slot;

		memset(first, -1, sizeof(first));
		for (slot = PARTICLES_MAXIMUM - 1; slot >= 0; slot--)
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
	particles.microseconds += (unsigned long)(nx_microseconds() - before);
}
