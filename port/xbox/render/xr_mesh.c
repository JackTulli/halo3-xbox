/*
XR_MESH.C

The game's meshes on the NV2A: indexed triangles whose vertices the GPU
reads where the game keeps them, one texture, the material's colour.

Vertices. The game's vertex buffers are in the layouts the Xbox 360's
shaders declared (in the processor's byte order once the game has loaded
them): a world vertex has its position and texture coordinates as floats; a
rigid or skinned one has them as unsigned 16-bit numbers packed into the
model's bounding box and its texture rectangle, and a skinned one adds four
node numbers and four weights as bytes. The NV2A fetches floats, bytes and
signed 16-bit numbers, so nothing is copied or converted: the vertex
programs (programs/xr_mesh.vp, xr_mesh_skinned.vp) repair the sign of the
16-bit numbers and unpack them with constants. The normals and tangents the
buffers also hold (three 10/11/11-bit vectors a vertex) are not read: there
is no lighting here yet, and the NV2A's packed vector has its fields the
other way round (11/11/10), so they will need converting when there is.

The GPU reads physical memory: a vertex buffer is drawn only if it is one
run of physical memory the GPU's window covers (xr_physical_run), which the
game's pool is. Its memory is the game's: a page the game's pager reuses
while a frame that drew from it is still in the push buffer shows as wrong
triangles for that frame. Nothing here holds the pager back yet.

Indices go into the push buffer, two to a word, as the retail runtime sent
them. A triangle strip's index of 0xFFFF ends one strip and starts the next
(the Xbox 360's primitive restart; no buffer has that many vertices).

Nodes. A rigid mesh's one node is three of the mesh constants. A skinned
mesh's nodes fill the constant table from its entry 0 up to the mesh
constants (XR_MESH_NODE_MAXIMUM of them), where the skinned program's address
register reaches; they are sent again only when they changed (the caller's
serial number), when something else wrote into those entries (the 2D
program's constants are among them), and at each frame's first use.

Depth. The game's projection gives clip depth 0 at the near plane and 1 at
the far one, or the reverse when its "floating point" depth mode is on; the
programs' depth constants turn either into the depth buffer's units with the
near plane at 0, so the one depth test (less or equal, the core's baseline)
serves both.

NOT RUN YET: nothing here has drawn a triangle. In particular the address
register's range on the console (the skinned program gives it -32 to 136),
the sign repair's exactness, and the triangles' facing for the cull modes
are from reading, not from a picture.
*/

#include <string.h>

#include "xr_internal.h"

/* 16-bit numbers as 0 to 1 */
#define UNSIGNED_SHORT_SCALE (1.0f / 65535.0f)
/* the retail runtime's offset from clip space to pixel centres (xr_2d.c) */
#define PIXEL_CENTER 0.53125f

static struct
{
	unsigned long frame;        /* of the last draw, + 1 (0: none yet) */
	/* the nodes the table holds */
	int nodes_loaded;
	const float *nodes;
	unsigned long node_count, nodes_serial, table_writes;
	/* since the statistics were last read */
	unsigned long draws, indices, refused;
	/* (h3_terrain.py) terrain parts drawn with their layers, the second passes, their indices */
	unsigned long terrain_draws, terrain_passes, terrain_indices;
} meshes;

void xr_mesh_statistics(unsigned long *draws, unsigned long *indices, unsigned long *refused)
{
	*draws = meshes.draws;
	*indices = meshes.indices;
	*refused = meshes.refused;
	meshes.draws = meshes.indices = meshes.refused = 0;
}

static void set4(float *out, float x, float y, float z, float w)
{
	out[0] = x;
	out[1] = y;
	out[2] = z;
	out[3] = w;
}

/* the indices of one primitive run, between its begin and end */
static void push_indices(int primitive, const unsigned short *indices, unsigned long count)
{
	unsigned long *p;

	xr_push_end(xr_push1(xr_push_begin(2), NV097_SET_BEGIN_END, (unsigned long)primitive));
	while (count >= 2)
	{
		/* two indices a word; a method header counts up to 2047 words */
		unsigned long batch = count / 2 > 2047 ? 2047 : count / 2;

		p = xr_push_begin(batch + 1);
		p[0] = XR_METHOD_SAME(batch, NV097_ARRAY_ELEMENT16);
		memcpy(p + 1, indices, batch * 2 * sizeof(unsigned short));
		xr_push_end(p + 1 + batch);
		indices += batch * 2;
		count -= batch * 2;
	}
	p = xr_push_begin(4);
	if (count)
		p = xr_push1(p, NV097_ARRAY_ELEMENT32, indices[0]);
	p = xr_push1(p, NV097_SET_BEGIN_END, 0);
	xr_push_end(p);
}

/* (h3_vbcopy.py) Vertices the GPU cannot read where they lie (a buffer across a join of the pool's pieces, on a
console whose kernel manages 128 MB): copied for the frame into a block of the renderer's own, which the GPU reaches.
The block's halves are taken frame by frame; a half is written again only once the GPU has passed the fence after
the last draw that read it. HALO3_XBOX_VERTEX_COPY=0: never (such a mesh is left out, as before). */
#define VERTEX_COPY_MEMO 8
char *port_xbox_getenv(const char *name);
extern int xr_texture_cache_written;   /* xr_texture.c */
int xr_texture_cache_vertex_space(unsigned char **memory, unsigned long *physical, unsigned long *bytes);
int xr_texture_cache_normal_space(unsigned char **memory, unsigned long *physical, unsigned long *bytes);

static struct
{
	unsigned char *block;
	unsigned long physical, half_bytes, used, frame, fence[2];
	int mode, failed, pending, dirty;
	/* this frame's copies, so that a buffer drawn part after part is copied once */
	struct
	{
		const void *data;
		unsigned long bytes, physical;
	} memo[VERTEX_COPY_MEMO];
	int memo_count, memo_next;
	unsigned long copies, refused;
} vertex_copy;

/* 1 copies when needed (the default), 2 never (HALO3_XBOX_VERTEX_COPY=0), 3 also every skinned mesh's vertices
whether needed or not (HALO3_XBOX_VERTEX_COPY=2: a test of the copies on a console where nothing straddles a join) */
static int vertex_copy_mode(void)
{
	if (!vertex_copy.mode)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_VERTEX_COPY");

		vertex_copy.mode = text && text[0] == '0' ? 2 : text && text[0] == '2' ? 3 : 1;
		if (vertex_copy.mode == 2)
			xr_log("vertex copies: off (HALO3_XBOX_VERTEX_COPY=0): a mesh the GPU cannot read where it lies is left out");
		else if (vertex_copy.mode == 3)
			xr_log("vertex copies: every skinned mesh drawn from a copy (HALO3_XBOX_VERTEX_COPY=2, a test)");
	}
	return vertex_copy.mode;
}

static unsigned long copy_for_gpu(const void *data, unsigned long bytes)
{
	unsigned long frame, aligned, at;
	int index;

	if (!data || !bytes)
		return 0;
	if (vertex_copy_mode() == 2)
		return 0;
	if (!vertex_copy.block && !vertex_copy.failed)
	{
		/* (disc 61) the texture cache's last part, set aside at its start (xr_texture.c): memory the renderer has had
		since it started. Disc 60 asked the kernel for a block of its own at the first copy, and on consoles whose
		kernel had little left by then the game could no longer open the main menu's map (the "dirty disc" stop). */
		unsigned char *memory = NULL;
		unsigned long physical = 0, bytes = 0;

		if (xr_texture_cache_vertex_space(&memory, &physical, &bytes) && bytes >= 2UL * 64UL * 1024UL)
		{
			vertex_copy.block = memory;
			vertex_copy.physical = physical;
			vertex_copy.half_bytes = (bytes / 2) & ~4095UL;
			xr_log("vertex copies: 2 x %lu KB of the texture cache at physical %08lx, for vertices the GPU cannot read "
				"where they lie", vertex_copy.half_bytes / 1024, vertex_copy.physical);
		}
		else
		{
			vertex_copy.failed = 1;
			xr_log("vertex copies: the texture cache set no room aside: such meshes stay undrawn");
		}
	}
	if (!vertex_copy.block)
		return 0;
	frame = xr_frame_count();
	if (frame != vertex_copy.frame)
	{
		vertex_copy.frame = frame;
		vertex_copy.used = 0;
		vertex_copy.memo_count = vertex_copy.memo_next = 0;
		/* the half this frame takes: the GPU past the last draw that read it (at once, almost always) */
		xr_fence_wait(vertex_copy.fence[frame & 1]);
	}
	for (index = 0; index < vertex_copy.memo_count; index++)
	{
		if (vertex_copy.memo[index].data == data && vertex_copy.memo[index].bytes >= bytes)
		{
			vertex_copy.pending = 1;
			return vertex_copy.memo[index].physical;
		}
	}
	aligned = (bytes + 63UL) & ~63UL;
	if (aligned > vertex_copy.half_bytes - vertex_copy.used)
	{
		if (vertex_copy.refused++ < 8)
			xr_log("vertex copies: %lu bytes at %p do not fit this frame's half (%lu of %lu KB taken): left out", bytes,
				data, vertex_copy.used / 1024, vertex_copy.half_bytes / 1024);
		return 0;
	}
	at = (frame & 1) * vertex_copy.half_bytes + vertex_copy.used;
	memcpy(vertex_copy.block + at, data, bytes);
	/* (the texture cache's memory is cached: written back before the draw reads it, xr_mesh_draw) */
	xr_texture_cache_written = 1;
	vertex_copy.dirty = 1;
	vertex_copy.used += aligned;
	vertex_copy.memo[vertex_copy.memo_next].data = data;
	vertex_copy.memo[vertex_copy.memo_next].bytes = bytes;
	vertex_copy.memo[vertex_copy.memo_next].physical = vertex_copy.physical + at;
	vertex_copy.memo_next = (vertex_copy.memo_next + 1) % VERTEX_COPY_MEMO;
	if (vertex_copy.memo_count < VERTEX_COPY_MEMO)
		vertex_copy.memo_count++;
	vertex_copy.pending = 1;
	if (vertex_copy.copies++ < 16)
		xr_log("vertices at %p (%lu bytes): not one run of memory the GPU reads, drawn from a copy", data, bytes);
	return vertex_copy.physical + at;
}

/* after a draw: the fence the half of the copies it read waits for before it is written again */
static void copy_draw_done(void)
{
	if (vertex_copy.pending)
	{
		vertex_copy.fence[vertex_copy.frame & 1] = xr_fence_after_draws();
		vertex_copy.pending = 0;
	}
}

/* (h3_fpshade) Normals for the shaded programs (xr_mesh_shaded.vp, xr_mesh_skinned_shaded.vp). The console's maps
carry no normals (the converter's geometry strip took them out: only the Xbox 360's shaders read them), so they are
worked out here from the mesh's own triangles, as a modelling tool does: each vertex the sum of the faces around it,
weighted by their areas. Halo's models split their vertices along hard edges, so those stay hard. A mesh's normals
are kept, four bytes a vertex (x, y, z as 0 to 255 for -1 to 1, then 255), in a pool the GPU reads, for as long as
its vertices are where they were and the same (a few of them are compared at every draw: the game's pager may put
other vertices there); a part the mesh had not drawn before adds its triangles and the normals are worked out again.
Which side is out: the one that gives the triangles a positive volume around the mesh's middle. */
/* (night render) 512 KB and 48 meshes where the title has 128 MB (every object is shaded now), 256 KB and 32 on
64 MB, as before */
#define NORMAL_POOL_BYTES normal_pool_bytes()
#define NORMAL_ENTRIES 48
#define NORMAL_ENTRIES_NOW (nx_physical_top() > 0x4000000UL ? 48 : 32)
/* a pool that fills again this soon after its last refill is not refilled for third-person parts */
#define NORMAL_REFILL_FRAMES 30
#define NORMAL_PARTS 24
#define NORMAL_VERTEX_MAXIMUM 32768UL
#ifndef PAGE_READWRITE
#define PAGE_READWRITE 0x04
#endif
#include <math.h>
#include <stdlib.h>

static struct normal_entry
{
	const void *vertices;
	unsigned long vertex_count, stride, position_offset, check, offset, used_frame;
	float scale[3];
	int part_count;
	struct
	{
		const unsigned short *indices;
		unsigned long count;
		int strip;
	} parts[NORMAL_PARTS];
} normal_entries[NORMAL_ENTRIES];

static unsigned long normal_pool_bytes(void)
{
	return nx_physical_top() > 0x4000000UL ? 512UL * 1024UL : 256UL * 1024UL;
}

static struct
{
	unsigned char *pool;
	unsigned long physical, used, refill_frame;
	int tried;
	/* since the statistics were last read: shaded draws, builds and their vertices, shaded draws made unshaded */
	unsigned long draws, builds, vertices, refused;
	unsigned long logged, resets;
} normals;

void xr_mesh_shade_statistics(unsigned long *draws, unsigned long *builds, unsigned long *vertices, unsigned long *refused)
{
	*draws = normals.draws;
	*builds = normals.builds;
	*vertices = normals.vertices;
	*refused = normals.refused;
	normals.draws = normals.builds = normals.vertices = normals.refused = 0;
}

/* a few of the mesh's positions, folded into a word */
static unsigned long normal_check(const struct xr_mesh *mesh)
{
	const unsigned char *base = (const unsigned char *)mesh->vertices + mesh->position_offset;
	const unsigned long n = mesh->vertex_count, stride = mesh->vertex_stride;
	const unsigned long picks[4] = { 0, n / 3, (2 * n) / 3, n - 1 };
	unsigned long check = n * 2654435761UL;
	int i;

	for (i = 0; i < 4; i++)
	{
		const unsigned short *p = (const unsigned short *)(base + picks[i] * stride);

		check = ((check << 5) | (check >> 27)) ^ ((unsigned long)p[0] | ((unsigned long)p[1] << 16));
		check = ((check << 5) | (check >> 27)) ^ ((unsigned long)p[2] | ((unsigned long)p[3] << 16));
	}
	return check;
}

/* a packed vertex's position in the model's units (the bounding box's corner left out: only differences count) */
static void normal_position(const struct normal_entry *entry, unsigned long vertex, float out[3])
{
	const unsigned short *p = (const unsigned short *)((const unsigned char *)entry->vertices + vertex * entry->stride +
		entry->position_offset);

	out[0] = (float)p[0] * entry->scale[0];
	out[1] = (float)p[1] * entry->scale[1];
	out[2] = (float)p[2] * entry->scale[2];
}

static void normal_triangle(const struct normal_entry *entry, float *sum, float *volume, unsigned long a, unsigned long b,
	unsigned long c)
{
	float p0[3], p1[3], p2[3], e1[3], e2[3], face[3], middle[3];
	int axis;

	if (a >= entry->vertex_count || b >= entry->vertex_count || c >= entry->vertex_count || a == b || b == c || a == c)
		return;
	normal_position(entry, a, p0);
	normal_position(entry, b, p1);
	normal_position(entry, c, p2);
	for (axis = 0; axis < 3; axis++)
	{
		e1[axis] = p1[axis] - p0[axis];
		e2[axis] = p2[axis] - p0[axis];
		/* (the box's middle: the positions run 0 to 65535 times the scale) */
		middle[axis] = 32767.5f * entry->scale[axis];
		p0[axis] -= middle[axis];
	}
	face[0] = e1[1] * e2[2] - e1[2] * e2[1];
	face[1] = e1[2] * e2[0] - e1[0] * e2[2];
	face[2] = e1[0] * e2[1] - e1[1] * e2[0];
	/* (six times the volume of the tetrahedron from the middle: p0 . (e1 x e2)) */
	*volume += p0[0] * face[0] + p0[1] * face[1] + p0[2] * face[2];
	for (axis = 0; axis < 3; axis++)
	{
		sum[a * 3 + axis] += face[axis];
		sum[b * 3 + axis] += face[axis];
		sum[c * 3 + axis] += face[axis];
	}
}

static int normals_build(struct normal_entry *entry)
{
	const unsigned long n = entry->vertex_count;
	unsigned char *out = normals.pool + entry->offset;
	float *sum = (float *)malloc(n * 3 * sizeof(float));
	float volume = 0.0f, side;
	unsigned long vertex;
	int part;

	if (!sum)
		return 0;
	memset(sum, 0, n * 3 * sizeof(float));
	for (part = 0; part < entry->part_count; part++)
	{
		const unsigned short *indices = entry->parts[part].indices;
		const unsigned long count = entry->parts[part].count;

		if (entry->parts[part].strip)
		{
			const unsigned short *run = indices, *end = indices + count;

			while (run < end)
			{
				const unsigned short *stop = run;
				long j;

				while (stop < end && *stop != 0xFFFF)
					stop++;
				/* (a strip's every other triangle runs the other way round) */
				for (j = 0; j + 2 < stop - run; j++)
				{
					if (j & 1)
						normal_triangle(entry, sum, &volume, run[j + 1], run[j], run[j + 2]);
					else
						normal_triangle(entry, sum, &volume, run[j], run[j + 1], run[j + 2]);
				}
				run = stop + 1;
			}
		}
		else
		{
			unsigned long i;

			for (i = 0; i + 2 < count; i += 3)
				normal_triangle(entry, sum, &volume, indices[i], indices[i + 1], indices[i + 2]);
		}
	}
	side = volume < 0.0f ? -1.0f : 1.0f;
	for (vertex = 0; vertex < n; vertex++)
	{
		const float *s = sum + vertex * 3;
		const float length = s[0] * s[0] + s[1] * s[1] + s[2] * s[2];
		unsigned char *bytes = out + vertex * 4;

		if (length > 1.0e-20f)
		{
			const float scale = side * 127.5f / sqrtf(length);
			int axis;

			for (axis = 0; axis < 3; axis++)
			{
				const float value = s[axis] * scale + 128.0f;

				bytes[axis] = (unsigned char)(value < 0.0f ? 0.0f : value > 255.0f ? 255.0f : value);
			}
		}
		else
		{
			/* (a vertex no triangle drawn so far uses: up) */
			bytes[0] = 128;
			bytes[1] = 128;
			bytes[2] = 255;
		}
		bytes[3] = 255;
	}
	free(sum);
	normals.builds++;
	normals.vertices += n;
	if (normals.logged < 24)
	{
		normals.logged++;
		xr_log("normals: %lu vertices at %p (%d parts), outward %s, %lu of %lu KB of the pool taken", n, entry->vertices,
			entry->part_count, side > 0.0f ? "as wound" : "against the winding", normals.used / 1024,
			NORMAL_POOL_BYTES / 1024);
	}
	/* (the pool is cached memory: written back before the draw reads it, below) */
	xr_texture_cache_written = 1;
	vertex_copy.dirty = 1;
	return 1;
}

/* the physical address of the mesh's normals, worked out if need be; 0: none (the draw is then made unshaded) */
static unsigned long normals_for(const struct xr_mesh *mesh)
{
	struct normal_entry *entry = NULL, *oldest = NULL;
	const unsigned long frame = xr_frame_count() + 1;
	unsigned long check;
	int index, part;

	if (!mesh->indices || mesh->index_count < 3 || mesh->vertex_count < 3 || mesh->vertex_count > NORMAL_VERTEX_MAXIMUM ||
		mesh->vertex_stride < mesh->position_offset + 8)
		return 0;
	if (!normals.pool)
	{
		if (normals.tried)
			return 0;
		normals.tried = 1;
		{
			/* (main session, 2026-12-03) the space the texture cache took for the pool at the start (128 MB) */
			unsigned char *space = NULL;
			unsigned long space_physical = 0, space_bytes = 0;

			if (xr_texture_cache_normal_space(&space, &space_physical, &space_bytes) && space_bytes >= NORMAL_POOL_BYTES)
			{
				normals.pool = space;
				normals.physical = space_physical;
			}
		}
		if (!normals.pool)
		{
			normals.pool = nx_physical_alloc(NORMAL_POOL_BYTES, 0xffffffffUL, 4096, PAGE_READWRITE);
			normals.physical = normals.pool ? xr_physical_run(normals.pool, NORMAL_POOL_BYTES) : 0;
		}
		if (!normals.physical)
		{
			xr_log("normals: no memory the GPU reads for %lu KB of normals: objects are drawn unshaded",
				NORMAL_POOL_BYTES / 1024);
			if (normals.pool)
				nx_physical_free(normals.pool);
			normals.pool = NULL;
			return 0;
		}
		xr_log("normals: %lu KB at physical %08lx for the shaded objects' normals", NORMAL_POOL_BYTES / 1024,
			normals.physical);
	}
	check = normal_check(mesh);
	for (index = 0; index < NORMAL_ENTRIES_NOW; index++)
	{
		struct normal_entry *e = &normal_entries[index];

		if (e->vertices == mesh->vertices && e->vertex_count == mesh->vertex_count && e->stride == mesh->vertex_stride)
		{
			entry = e;
			break;
		}
		if (!oldest || e->used_frame < oldest->used_frame)
			oldest = e;
	}
	/* other vertices where these were: worked out again from this part on */
	if (entry && (entry->check != check || entry->position_offset != mesh->position_offset ||
		entry->scale[0] != mesh->position_scale[0] * UNSIGNED_SHORT_SCALE ||
		entry->scale[1] != mesh->position_scale[1] * UNSIGNED_SHORT_SCALE ||
		entry->scale[2] != mesh->position_scale[2] * UNSIGNED_SHORT_SCALE))
	{
		entry->check = check;
		entry->position_offset = mesh->position_offset;
		entry->scale[0] = mesh->position_scale[0] * UNSIGNED_SHORT_SCALE;
		entry->scale[1] = mesh->position_scale[1] * UNSIGNED_SHORT_SCALE;
		entry->scale[2] = mesh->position_scale[2] * UNSIGNED_SHORT_SCALE;
		entry->part_count = 0;
	}
	if (!entry)
	{
		const unsigned long need = (mesh->vertex_count * 4UL + 63UL) & ~63UL;

		if (need > NORMAL_POOL_BYTES - normals.used)
		{
			/* (night render) full again soon after the last refill: a third-person part goes unshaded this
			time rather than the GPU being waited for every few frames */
			if (mesh->shade != 2 && normals.refill_frame && frame - normals.refill_frame < NORMAL_REFILL_FRAMES)
				return 0;
			normals.refill_frame = frame;
			/* the pool is full: all of it is taken again, once the GPU has drawn from what it holds */
			xr_fence_wait(xr_fence_after_draws());
			memset(normal_entries, 0, sizeof(normal_entries));
			normals.used = 0;
			oldest = &normal_entries[0];
			if (normals.resets++ < 8)
				xr_log("normals: the pool is full: all of it taken again");
		}
		entry = oldest;
		memset(entry, 0, sizeof(*entry));
		entry->vertices = mesh->vertices;
		entry->vertex_count = mesh->vertex_count;
		entry->stride = mesh->vertex_stride;
		entry->position_offset = mesh->position_offset;
		entry->check = check;
		entry->scale[0] = mesh->position_scale[0] * UNSIGNED_SHORT_SCALE;
		entry->scale[1] = mesh->position_scale[1] * UNSIGNED_SHORT_SCALE;
		entry->scale[2] = mesh->position_scale[2] * UNSIGNED_SHORT_SCALE;
		entry->offset = normals.used;
		normals.used += need;
	}
	entry->used_frame = frame;
	for (part = 0; part < entry->part_count; part++)
	{
		if (entry->parts[part].indices == mesh->indices && entry->parts[part].count == mesh->index_count)
			return normals.physical + entry->offset;
	}
	/* (a mesh of more parts than are kept: the normals of the first ones serve) */
	if (entry->part_count >= NORMAL_PARTS)
		return entry->part_count ? normals.physical + entry->offset : 0;
	entry->parts[entry->part_count].indices = mesh->indices;
	entry->parts[entry->part_count].count = mesh->index_count;
	entry->parts[entry->part_count].strip = mesh->primitive == XR_TRIANGLE_STRIP;
	entry->part_count++;
	if (!normals_build(entry))
	{
		entry->part_count--;
		return 0;
	}
	return normals.physical + entry->offset;
}

/* the mesh's triangles: its strips, or its list */
static void push_triangles(const struct xr_mesh *mesh)
{
	if (mesh->primitive == XR_TRIANGLE_STRIP)
	{
		const unsigned short *run = mesh->indices, *end = mesh->indices + mesh->index_count;

		while (run < end)
		{
			const unsigned short *stop = run;

			while (stop < end && *stop != 0xFFFF)
				stop++;
			if (stop - run >= 3)
				push_indices(XR_TRIANGLE_STRIP, run, (unsigned long)(stop - run));
			run = stop + 1;
		}
	}
	else if (mesh->index_count >= 3)
	{
		push_indices(XR_TRIANGLES, mesh->indices, mesh->index_count - mesh->index_count % 3);
	}
}

/* (h3_terrain.py) a colour as the combiners' constants take it: 0xAARRGGBB, each channel 0 to 1 */
static unsigned long combiner_color(const float *rgb)
{
	unsigned long word = 0xFF000000UL;
	int channel;

	for (channel = 0; channel < 3; channel++)
	{
		const float value = rgb[channel] < 0.0f ? 0.0f : rgb[channel] > 1.0f ? 1.0f : rgb[channel];

		word |= (unsigned long)(value * 255.0f + 0.5f) << (16 - 8 * channel);
	}
	return word;
}

void xr_mesh_terrain_statistics(unsigned long *draws, unsigned long *passes, unsigned long *indices)
{
	*draws = meshes.terrain_draws;
	*passes = meshes.terrain_passes;
	*indices = meshes.terrain_indices;
	meshes.terrain_draws = meshes.terrain_passes = meshes.terrain_indices = 0;
}

/* (h3_terrain.py) A terrain's second pass, over the first one's pixels (xr_mesh_terrain.vp puts them at the same
depth; the depth is tested, not written): the frame times the weights' rest plus each layer's share times its map
over the map's mean colour (xr_state_combine_terrain), so that every layer has its own grain where it lies. The
vertex arrays are the first pass's (the lightmap's coordinates go unread). */
static void terrain_second_pass(const struct xr_mesh *mesh)
{
	float first[2][4], second[2][4];
	unsigned long factors[2][8];
	int slot;

	set4(first[0], mesh->terrain_weights_scale[0], mesh->terrain_weights_scale[1], 0.0f, 1.0f);
	for (slot = 0; slot < 3; slot++)
	{
		float *scale = slot == 0 ? first[1] : second[slot - 1];

		if (slot < mesh->terrain_layer_count)
			set4(scale, mesh->terrain_layer_scale[slot][0], mesh->terrain_layer_scale[slot][1], 0.0f, 1.0f);
		else
			set4(scale, 1.0f, 1.0f, 0.0f, 1.0f);
	}
	xr_state_constants(XR_MESH_CONSTANT_TEXCOORD_SCALE, &first[0][0], 2);
	xr_state_constants(XR_MESH_CONSTANT_TEXCOORD1_SCALE, &second[0][0], 2);
	xr_state_program(XR_PROGRAM_MESH_TERRAIN);
	xr_state_depth(XR_DEPTH_READ);
	xr_state_alpha_test(-1);
	xr_state_blend(XR_BLEND_DOUBLE_MULTIPLY);
	xr_state_texture(0, mesh->terrain_weights, XR_FILTER_TRILINEAR, mesh->terrain_weights_address[0],
		mesh->terrain_weights_address[1]);
	for (slot = 0; slot < 3; slot++)
	{
		/* (an unused stage reads as black, and its share is 0) */
		if (slot < mesh->terrain_layer_count)
			xr_state_texture(1 + slot, mesh->terrain_layer_texture[slot], mesh->terrain_layer_filter[slot],
				mesh->terrain_layer_address[slot][0], mesh->terrain_layer_address[slot][1]);
		else
			xr_state_texture(1 + slot, NULL, 0, 0, 0);
	}
	memset(factors, 0, sizeof(factors));
	/* stage 0's (1, 0, 0) and (0, 1, 0), stage 1's (1, 1, 1), stage 3's and 4's the layers' factors */
	factors[0][0] = 0xFFFF0000UL;
	factors[1][0] = 0xFF00FF00UL;
	factors[0][1] = 0xFFFFFFFFUL;
	if (mesh->terrain_layer_count > 0)
		factors[0][3] = combiner_color(mesh->terrain_layer_factor[0]);
	if (mesh->terrain_layer_count > 1)
		factors[1][3] = combiner_color(mesh->terrain_layer_factor[1]);
	if (mesh->terrain_layer_count > 2)
		factors[0][4] = combiner_color(mesh->terrain_layer_factor[2]);
	xr_state_combine_terrain(1, factors);
	push_triangles(mesh);
	meshes.terrain_passes++;
	meshes.terrain_indices += mesh->index_count;
}

/* (h3_fpshade) the shaded programs (programs/xr_mesh_shaded.vp, xr_mesh_skinned_shaded.vp): loaded at the end of the
program memory when wanted, as the effects' are (xr_state_overlay_program) */
static const unsigned long program_mesh_shaded[] =
{
#include "programs/xr_mesh_shaded.inl"
};

static const unsigned long program_mesh_skinned_shaded[] =
{
#include "programs/xr_mesh_skinned_shaded.inl"
};

int xr_mesh_draw(const struct xr_mesh *mesh)
{
	const struct xr_viewport *viewport = xr_viewport();
	/* the constants every mesh draw sets: the view and projection down to
	the colour (CONSTANT: one of them, by its number in the programs) */
	float constants[XR_MESH_CONSTANT_NODE - XR_MESH_CONSTANT_FIRST][4];
#define CONSTANT(number) constants[(number) - XR_MESH_CONSTANT_FIRST]
	unsigned long formats[XR_SLOT_COUNT], offsets[XR_SLOT_COUNT];
	unsigned long physical, stride, light_physical = 0, color_physical = 0, normal_physical = 0;
	float half_width, half_height, depth_low, depth_range;
	float texture_width = 1.0f, texture_height = 1.0f;
	int slot, packed, lit, colored, combine, terrain, shade;

	if (!xr_in_frame() || xr_scissor_empty() || !mesh || !mesh->vertices || !mesh->vertex_count || !mesh->indices ||
		!mesh->index_count || !mesh->view_projection || mesh->kind < 0 || mesh->kind >= XR_MESH_KIND_COUNT ||
		(mesh->primitive != XR_TRIANGLES && mesh->primitive != XR_TRIANGLE_STRIP))
		return 0;
	if (viewport->right <= viewport->left || viewport->bottom <= viewport->top)
		return 0;
	stride = mesh->vertex_stride;
	/* (the stride has eight bits of an array's format) */
	if (!stride || stride > 255)
		return 0;
	physical = xr_physical_run(mesh->vertices, mesh->vertex_count * stride);
	/* (h3_vbcopy.py) not one run the GPU reads: a copy that is (and, as a test, every skinned mesh's) */
	if (!physical || (mesh->kind == XR_MESH_SKINNED && vertex_copy_mode() == 3))
		physical = copy_for_gpu(mesh->vertices, mesh->vertex_count * stride);
	if (!physical || (mesh->kind == XR_MESH_SKINNED && (!mesh->nodes || !mesh->node_count ||
		mesh->node_count > XR_MESH_NODE_MAXIMUM)))
	{
		meshes.refused++;
		return 0;
	}
	packed = mesh->kind != XR_MESH_WORLD;
	/* a second texture with its own coordinates: only where the GPU can read them too */
	lit = mesh->light_texture && mesh->texture && mesh->light_coordinates && mesh->kind != XR_MESH_SKINNED &&
		mesh->light_coordinate_stride >= 4 && mesh->light_coordinate_stride <= 255;
	if (lit)
	{
		light_physical = xr_physical_run(mesh->light_coordinates, mesh->vertex_count * mesh->light_coordinate_stride);
		if (!light_physical)
			light_physical = copy_for_gpu(mesh->light_coordinates, mesh->vertex_count * mesh->light_coordinate_stride);
		lit = light_physical != 0;
	}
	/* (h3_terrain.py) a terrain's layers: their weights in the fourth stage, and a second pass (below) */
	terrain = lit && mesh->tint_texture && mesh->terrain_weights && mesh->kind == XR_MESH_WORLD;
	combine = mesh->combine;
	if (combine == XR_COMBINE_LIGHTMAP && !lit)
		combine = XR_COMBINE_MODULATE_2X;
	/* a colour a vertex, likewise */
	colored = !lit && mesh->vertex_colors && mesh->kind != XR_MESH_SKINNED && mesh->vertex_color_stride >= 4 &&
		mesh->vertex_color_stride <= 255;
	/* (h3_fpshade) shaded by the way its surfaces face: with its normals, and (skinned) nodes that end below the
	shaded programs' constants */
	shade = mesh->shade && packed && !lit && !colored && (mesh->kind == XR_MESH_RIGID ||
		(mesh->kind == XR_MESH_SKINNED && mesh->node_count <= XR_MESH_SHADE_NODE_MAXIMUM));
	if (shade)
		normal_physical = normals_for(mesh);
	if (mesh->shade && !normal_physical)
	{
		normals.refused++;
		shade = 0;
	}
	/* the change colours: their map at the vertex's own coordinates through its own transform (constants 94, 95) */
	if (!lit && !colored && mesh->change_texture && mesh->texture && combine == XR_COMBINE_MODULATE_2X &&
		mesh->kind != XR_MESH_WORLD)
	{
		/* (a linear texture is addressed in texels) */
		const float width = mesh->change_texture->linear ? (float)mesh->change_texture->width : 1.0f;
		const float height = mesh->change_texture->linear ? (float)mesh->change_texture->height : 1.0f;
		float second[2][4];

		combine = mesh->change_count > 2 ? XR_COMBINE_CHANGE_COLOR_4 : XR_COMBINE_CHANGE_COLOR_2;
		set4(second[0], mesh->texcoord_scale[0] * UNSIGNED_SHORT_SCALE * mesh->change_scale[0] * width,
			mesh->texcoord_scale[1] * UNSIGNED_SHORT_SCALE * mesh->change_scale[1] * height, 0.0f, 0.0f);
		set4(second[1], (mesh->texcoord_shift[0] * mesh->change_scale[0] + mesh->change_shift[0]) * width,
			(mesh->texcoord_shift[1] * mesh->change_scale[1] + mesh->change_shift[1]) * height, 0.0f, 1.0f);
		xr_state_constants(XR_MESH_CONSTANT_TEXCOORD1_SCALE, &second[0][0], 2);
	}
	if (colored)
	{
		color_physical = xr_physical_run((const unsigned char *)mesh->vertex_colors - 0,
			(mesh->vertex_count - 1) * mesh->vertex_color_stride + 4);
		if (!color_physical)
			color_physical = copy_for_gpu(mesh->vertex_colors, (mesh->vertex_count - 1) * mesh->vertex_color_stride + 4);
		colored = color_physical != 0;
	}
	/* (mpvis: h3_particle_alpha.py) an alpha map in the second stage at the first texture's coordinates (the colour
	program writes them for it too): with a colour a vertex and no lightmap, both textures addressed alike */
	if (combine >= XR_COMBINE_ALPHA_MAP && combine <= XR_COMBINE_ALPHA_MAP_PRODUCT_ADD &&
		(lit || !colored || !mesh->texture || !mesh->alpha_texture || mesh->kind == XR_MESH_SKINNED ||
		mesh->alpha_texture->linear != mesh->texture->linear || (mesh->texture->linear &&
		(mesh->alpha_texture->width != mesh->texture->width || mesh->alpha_texture->height != mesh->texture->height))))
		combine = XR_COMBINE_MODULATE;

	/* ---------- the constants */
	memcpy(CONSTANT(XR_MESH_CONSTANT_VIEW_PROJECTION), mesh->view_projection, 16 * sizeof(float));
	half_width = (float)(viewport->right - viewport->left) * 0.5f;
	half_height = (float)(viewport->bottom - viewport->top) * 0.5f;
	depth_low = viewport->min_depth * xr_depth_scale();
	depth_range = (viewport->max_depth - viewport->min_depth) * xr_depth_scale();
	/* (the scale's w is the programs' zero, the offset's w adds nothing to
	the position's) */
	if (mesh->reversed_depth)
	{
		set4(CONSTANT(XR_MESH_CONSTANT_SCREEN_SCALE), half_width, -half_height, -depth_range, 0.0f);
		set4(CONSTANT(XR_MESH_CONSTANT_SCREEN_OFFSET), (float)viewport->left + half_width + PIXEL_CENTER,
			(float)viewport->top + half_height + PIXEL_CENTER, depth_low + depth_range, 0.0f);
	}
	else
	{
		set4(CONSTANT(XR_MESH_CONSTANT_SCREEN_SCALE), half_width, -half_height, depth_range, 0.0f);
		set4(CONSTANT(XR_MESH_CONSTANT_SCREEN_OFFSET), (float)viewport->left + half_width + PIXEL_CENTER,
			(float)viewport->top + half_height + PIXEL_CENTER, depth_low, 0.0f);
	}
	/* a linear texture is addressed in texels (and cannot repeat: xr_core.c) */
	if (mesh->texture && mesh->texture->linear)
	{
		texture_width = (float)mesh->texture->width;
		texture_height = (float)mesh->texture->height;
	}
	if (packed)
	{
		set4(CONSTANT(XR_MESH_CONSTANT_POSITION_UNSIGN), 65536.0f, 65536.0f, 65536.0f, 65536.0f);
		set4(CONSTANT(XR_MESH_CONSTANT_POSITION_SCALE), mesh->position_scale[0] * UNSIGNED_SHORT_SCALE,
			mesh->position_scale[1] * UNSIGNED_SHORT_SCALE, mesh->position_scale[2] * UNSIGNED_SHORT_SCALE, 0.0f);
		set4(CONSTANT(XR_MESH_CONSTANT_POSITION_OFFSET), mesh->position_shift[0], mesh->position_shift[1],
			mesh->position_shift[2], 1.0f);
		set4(CONSTANT(XR_MESH_CONSTANT_TEXCOORD_UNSIGN), 65536.0f, 65536.0f, 0.0f, 0.0f);
		/* (the packed number to the model's texture coordinate, then the
		material's transform of that, then texels for a linear texture) */
		set4(CONSTANT(XR_MESH_CONSTANT_TEXCOORD_SCALE),
			mesh->texcoord_scale[0] * UNSIGNED_SHORT_SCALE * mesh->texture_scale[0] * texture_width,
			mesh->texcoord_scale[1] * UNSIGNED_SHORT_SCALE * mesh->texture_scale[1] * texture_height, 0.0f, 0.0f);
		set4(CONSTANT(XR_MESH_CONSTANT_TEXCOORD_OFFSET),
			(mesh->texcoord_shift[0] * mesh->texture_scale[0] + mesh->texture_shift[0]) * texture_width,
			(mesh->texcoord_shift[1] * mesh->texture_scale[1] + mesh->texture_shift[1]) * texture_height, 0.0f, 1.0f);
	}
	else
	{
		set4(CONSTANT(XR_MESH_CONSTANT_POSITION_UNSIGN), 0.0f, 0.0f, 0.0f, 0.0f);
		set4(CONSTANT(XR_MESH_CONSTANT_POSITION_SCALE), 1.0f, 1.0f, 1.0f, 0.0f);
		set4(CONSTANT(XR_MESH_CONSTANT_POSITION_OFFSET), 0.0f, 0.0f, 0.0f, 1.0f);
		set4(CONSTANT(XR_MESH_CONSTANT_TEXCOORD_UNSIGN), 0.0f, 0.0f, 0.0f, 0.0f);
		set4(CONSTANT(XR_MESH_CONSTANT_TEXCOORD_SCALE), mesh->texture_scale[0] * texture_width,
			mesh->texture_scale[1] * texture_height, 0.0f, 0.0f);
		set4(CONSTANT(XR_MESH_CONSTANT_TEXCOORD_OFFSET), mesh->texture_shift[0] * texture_width,
			mesh->texture_shift[1] * texture_height, 0.0f, 1.0f);
	}
	memcpy(CONSTANT(XR_MESH_CONSTANT_COLOR), mesh->color, 4 * sizeof(float));
	xr_state_constants(XR_MESH_CONSTANT_FIRST, &constants[0][0], XR_MESH_CONSTANT_NODE - XR_MESH_CONSTANT_FIRST);

	/* ---------- the nodes */
	if (mesh->kind == XR_MESH_SKINNED)
	{
		static const float skinning[4] = { 765.0f, -31.5f, 1.0f, 0.0f };   /* (z: the one the weights' sum is taken with) */

		xr_state_constants(XR_MESH_CONSTANT_SKINNING, skinning, 1);
		if (!meshes.nodes_loaded || meshes.frame != xr_frame_count() + 1 || meshes.nodes != mesh->nodes ||
			meshes.node_count != mesh->node_count || meshes.nodes_serial != mesh->nodes_serial ||
			meshes.table_writes != xr_state_node_table_writes())
		{
			xr_state_table_constants(0, mesh->nodes, mesh->node_count * 3);
			meshes.nodes_loaded = 1;
			meshes.nodes = mesh->nodes;
			meshes.node_count = mesh->node_count;
			meshes.nodes_serial = mesh->nodes_serial;
			meshes.table_writes = xr_state_node_table_writes();
		}
	}
	else if (mesh->nodes && mesh->node_count)
	{
		xr_state_constants(XR_MESH_CONSTANT_NODE, mesh->nodes, 3);
	}
	else
	{
		static const float identity[3][4] = { { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 0.0f } };

		xr_state_constants(XR_MESH_CONSTANT_NODE, &identity[0][0], 3);
	}

	if (lit)
	{
		static const float light[4] = { 65536.0f, UNSIGNED_SHORT_SCALE, 0.0f, 1.0f };

		xr_state_constants(XR_MESH_CONSTANT_LIGHT, light, 1);
	}

	/* (h3_fpshade) the light's spherical harmonics, in the entries just under the mesh programs' constants: above
	the nodes of any mesh that is shaded, so the nodes loaded need not be sent again for them */
	if (shade)
	{
		const unsigned long before = xr_state_node_table_writes();

		xr_state_constants(XR_MESH_CONSTANT_SHADE, &mesh->shade_constants[0][0], XR_MESH_SHADE_CONSTANTS);
		if (meshes.nodes_loaded && meshes.table_writes == before && meshes.node_count <= XR_MESH_SHADE_NODE_MAXIMUM)
			meshes.table_writes = xr_state_node_table_writes();
	}

	/* ---------- the state */
	if (shade)
	{
		normals.draws++;
		if (mesh->kind == XR_MESH_SKINNED)
			xr_state_overlay_program(program_mesh_skinned_shaded,
				sizeof(program_mesh_skinned_shaded) / sizeof(program_mesh_skinned_shaded[0]));
		else
			xr_state_overlay_program(program_mesh_shaded, sizeof(program_mesh_shaded) / sizeof(program_mesh_shaded[0]));
	}
	else
		xr_state_program(mesh->kind == XR_MESH_SKINNED ? XR_PROGRAM_MESH_SKINNED : lit ? XR_PROGRAM_MESH_LIT :
			colored ? XR_PROGRAM_MESH_COLOR : XR_PROGRAM_MESH);
	xr_state_depth(mesh->depth);
	xr_state_cull(mesh->cull);
	xr_state_alpha_test(mesh->alpha_test);
	xr_state_blend(mesh->blend);
	xr_state_texture(0, mesh->texture, mesh->filter, mesh->address_u, mesh->address_v);
	if (lit)
		xr_state_texture(1, mesh->light_texture, XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	else if (combine == XR_COMBINE_CHANGE_COLOR_2 || combine == XR_COMBINE_CHANGE_COLOR_4)
	{
		xr_state_texture(1, mesh->change_texture, XR_FILTER_LINEAR, mesh->address_u, mesh->address_v);
		xr_state_combine_change_colors(mesh->change_count, mesh->change_colors);
	}
	/* (mpvis: h3_particle_alpha.py) the alpha map */
	else if (combine >= XR_COMBINE_ALPHA_MAP && combine <= XR_COMBINE_ALPHA_MAP_PRODUCT_ADD)
	{
		/* (mpvis: h3_particle_frames.py) its coordinates (xr_mesh_color.vp, constants 94 and 95): the first
		texture's, times the alpha map's scale (an animated sheet's frame to the whole alpha map) */
		const float *offset = CONSTANT(XR_MESH_CONSTANT_TEXCOORD_OFFSET);
		const float scale_u = mesh->alpha_scale[0] > 0.0f ? mesh->alpha_scale[0] : 1.0f;
		const float scale_v = mesh->alpha_scale[1] > 0.0f ? mesh->alpha_scale[1] : 1.0f;
		float second[2][4];

		set4(second[0], scale_u, scale_v, 0.0f, 0.0f);
		set4(second[1], offset[0] * scale_u, offset[1] * scale_v, 0.0f, 1.0f);
		xr_state_constants(XR_MESH_CONSTANT_TEXCOORD1_SCALE, &second[0][0], 2);
		xr_state_texture(1, mesh->alpha_texture, mesh->filter, mesh->address_u, mesh->address_v);
	}
	else
		xr_state_texture(1, NULL, 0, 0, 0);
	if (lit && mesh->tint_texture)
		xr_state_texture(2, mesh->tint_texture, XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	else
		xr_state_texture(2, NULL, 0, 0, 0);
	/* (mpvis: h3_tintgain.py) the colour map's gain, for the combiners below */
	xr_state_terrain_gain(lit && mesh->tint_texture ? mesh->tint_gain : 1);
	/* (h3_terrain.py) the weights in the fourth stage, or nothing */
	xr_state_texture(3, terrain ? mesh->terrain_weights : NULL, XR_FILTER_TRILINEAR,
		terrain ? mesh->terrain_weights_address[0] : 0, terrain ? mesh->terrain_weights_address[1] : 0);
	if (terrain)
	{
		unsigned long factors[2][8];

		memset(factors, 0, sizeof(factors));
		factors[0][0] = combiner_color(mesh->terrain_grain_mean);
		xr_state_combine_terrain(0, factors);
	}
	else
		xr_state_combine(lit && mesh->tint_texture ? XR_COMBINE_TERRAIN : lit ? XR_COMBINE_LIGHTMAP : combine,
			mesh->texture != NULL);

	/* (h3_vbcopy.py) this draw's copies written back from the processor's cache before the GPU reads them (a
	textured draw's bind above has already done it) */
	if (vertex_copy.dirty)
	{
		if (xr_texture_cache_written)
		{
			__asm__ __volatile__("wbinvd" ::: "memory");
			xr_texture_cache_written = 0;
		}
		vertex_copy.dirty = 0;
	}

	/* ---------- the vertices, where they are */
	if (meshes.frame != xr_frame_count() + 1)
	{
		/* once a frame: the game's pager may have put other vertices where
		the GPU last fetched some */
		meshes.frame = xr_frame_count() + 1;
		xr_state_forget_fetched_vertices();
	}
	for (slot = 0; slot < XR_SLOT_COUNT; slot++)
	{
		formats[slot] = XR_SLOT_DISABLED;
		offsets[slot] = 0;
	}
	if (packed)
	{
		formats[XR_SLOT_POSITION] = XR_SLOT_SHORTS(4, stride);
		formats[XR_SLOT_TEXCOORD0] = XR_SLOT_SHORTS(2, stride);
	}
	else
	{
		formats[XR_SLOT_POSITION] = XR_SLOT_FLOATS(3, stride);
		formats[XR_SLOT_TEXCOORD0] = XR_SLOT_FLOATS(2, stride);
	}
	offsets[XR_SLOT_POSITION] = physical + mesh->position_offset;
	offsets[XR_SLOT_TEXCOORD0] = physical + mesh->texcoord_offset;
	if (lit)
	{
		formats[XR_SLOT_TEXCOORD1] = XR_SLOT_SHORTS(2, mesh->light_coordinate_stride);
		offsets[XR_SLOT_TEXCOORD1] = light_physical;
	}
	if (colored)
	{
		formats[XR_SLOT_DIFFUSE] = XR_SLOT_COLOR(mesh->vertex_color_stride);
		offsets[XR_SLOT_DIFFUSE] = color_physical;
	}
	if (mesh->kind == XR_MESH_SKINNED)
	{
		/* (the skinned program reads the node numbers where the fixed
		pipeline had normals, the weights where it had weights) */
		formats[XR_SLOT_NORMAL] = XR_SLOT_BYTES(4, stride);
		offsets[XR_SLOT_NORMAL] = physical + mesh->node_offset;
		formats[XR_SLOT_WEIGHT] = XR_SLOT_BYTES(4, stride);
		offsets[XR_SLOT_WEIGHT] = physical + mesh->weight_offset;
	}
	if (shade)
	{
		/* (h3_fpshade) the normals worked out for this part (normals_for): four bytes a vertex */
		formats[XR_SLOT_TEXCOORD2] = XR_SLOT_BYTES(4, 4);
		offsets[XR_SLOT_TEXCOORD2] = normal_physical;
	}
	xr_state_vertex_arrays(formats, offsets);

	/* ---------- the triangles */
	push_triangles(mesh);
	/* (h3_terrain.py) and a terrain's second pass over them */
	if (terrain && mesh->terrain_layer_count > 0 && mesh->alpha_test < 0 && mesh->blend == XR_BLEND_OPAQUE &&
		mesh->depth != XR_DEPTH_OFF)
		terrain_second_pass(mesh);
	if (terrain)
	{
		meshes.terrain_draws++;
		/* (the fourth stage is no other draw's) */
		xr_state_texture(3, NULL, 0, 0, 0);
	}
	meshes.draws++;
	meshes.indices += mesh->index_count;
	/* (h3_vbcopy.py) */
	copy_draw_done();
	return 1;
}
