/*
XR_SUN.H

(an experiment after build 105) A level without its baked light: HALO3_XBOX_REALTIME_LIGHT=1. Where the map has a file for
it (maps\<name>.rtl beside the map: the experiment's mkrtl.py makes it), the lightmap, the colours a vertex and the light
probes go unread. The sun, the sky and the ground light every vertex by the way it faces (programs/xr_mesh_sun.vp), and the
sun's shadows are all stencil shadows: the level's own (its hills, rocks, bases and trees, whose volumes are in the file, as
neither they nor the sun move) and the objects' (xr_shadows.h, worked out every frame). Included by xr_mesh.c.

One pass draws a surface: its colour with the sun, and in the frame's alpha what is left of that without the sun. Once the
stencil has counted the volumes, one rectangle multiplies the counted pixels by their alpha.

The file, little-endian: struct sun_header, the volumes' chunks, the list of the level's vertex buffers (each known by its
count and three of its vertices), the map of where the sun reaches, then for the GPU the volumes' corners (four signed
16-bit numbers: a place, and how far from there along the light) and the level's normals (four bytes a vertex).
*/

struct sun_header
{
	char magic[4];
	unsigned long chunk_count, corner_count, buffer_count, normal_count, map_width, map_height;
	float direction[3], low[3], step[3], length_step;
	float sky[3], ground[3], color[3];
	float across[3], up[3], map_u, map_v, map_cell, map_low, map_step;
};

struct sun_chunk
{
	float low[3], high[3];
	unsigned long first, corners;
};

struct sun_buffer
{
	unsigned long hash, count, first;
};

static const unsigned long program_mesh_skinned_sun[] =
{
#include "programs/xr_mesh_skinned_sun.inl"
};

static const unsigned long program_mesh_skinned_lamp[] =
{
#include "programs/xr_mesh_skinned_lamp.inl"
};

static const unsigned long program_volume[] =
{
#include "programs/xr_volume.inl"
};

#define SUN_FOUND 256
#define SUN_CONSTANT 69                  /* c[69] to c[75] */
#define SUN_LENGTH 8.0f                  /* how far below an object its shadow falls */
#define SUN_SHADOW_TINT 0xFF00030BUL     /* what is left of a pixel is a little bluer */

struct xr_sun xr_sun;

/* a part of the view that a dynamic light may reach: drawn again for that light once the shadows are done (sun_lamps) */
#define SUN_NOTES 72
struct sun_note
{
	struct xr_mesh mesh;
	float centre[3], radius;
	float nodes[3][4];                   /* a rigid part's; a skinned one's are the shadows' (row) */
	unsigned long row;
	int view;
};

static struct
{
	unsigned char *file;
	const struct sun_header *header;
	const struct sun_chunk *chunks;
	const struct sun_buffer *buffers;
	const unsigned short *map;
	unsigned long corners, normals;      /* physical */
	/* which buffers the level's meshes were found to be, by where their vertices are */
	struct
	{
		const void *vertices;
		unsigned long count, check, normals, leaves;
	} found[SUN_FOUND];
	unsigned long views, chunks_drawn, corners_drawn, missing, frames;
	float projection[16];                /* the view's, from the first part of the level that was drawn */
	unsigned long leaves;                /* the last buffer looked up has a tree's */
	int view_known, cut, failed;         /* cut: the last draw was sun_cut_out's */
	int lamps_placed;                    /* (xr_lamps.h) the view's lights are where they are seen */
	struct sun_note *notes;
	unsigned long note_count, shadow_parts, notes_lost, lamps_drawn, lamp_parts, lamp_casters;
	float lamp_tint[3];
	float lamp_wide;                     /* a small lamp in a cabin (lamp_close_passes): how much further it is seen (0: no more) */
	unsigned long lamp_normals;          /* physical: those of the part that a light is added to */
} sun;

static unsigned long sun_hash(const unsigned char *vertices, unsigned long stride, unsigned long count)
{
	const unsigned char *parts[4];
	unsigned long hash = 2166136261UL, part, byte;

	parts[0] = (const unsigned char *)&count;
	parts[1] = vertices;
	parts[2] = vertices + (count / 2) * stride;
	parts[3] = vertices + (count - 1) * stride;
	for (part = 0; part < 4; part++)
		for (byte = 0; byte < (part ? 12UL : 4UL); byte++)
			hash = (hash ^ parts[part][byte]) * 16777619UL;
	return hash;
}

/* the normals of a part of the level, from the file: physical; 0: not one of its buffers */
static unsigned long sun_normals(const struct xr_mesh *mesh)
{
	const unsigned char *vertices = mesh->vertices;
	const unsigned long key = (unsigned long)mesh->vertices;
	const unsigned long slot = ((key >> 4) ^ (key >> 12) ^ (key >> 20)) & (SUN_FOUND - 1);
	const unsigned long check = *(const unsigned long *)vertices ^
		*(const unsigned long *)(vertices + (mesh->vertex_count - 1) * mesh->vertex_stride);
	unsigned long hash, index;

	sun.leaves = 0;
	if (!sun.header)
		return 0;
	if (sun.found[slot].vertices == vertices && sun.found[slot].count == mesh->vertex_count && sun.found[slot].check == check)
	{
		sun.leaves = sun.found[slot].leaves;
		return sun.found[slot].normals;
	}
	hash = sun_hash(vertices, mesh->vertex_stride, mesh->vertex_count);
	sun.found[slot].vertices = vertices;
	sun.found[slot].count = mesh->vertex_count;
	sun.found[slot].check = check;
	sun.found[slot].normals = sun.found[slot].leaves = 0;
	for (index = 0; index < sun.header->buffer_count; index++)
		if (sun.buffers[index].hash == hash && sun.buffers[index].count == mesh->vertex_count)
		{
			sun.found[slot].normals = sun.normals + (sun.buffers[index].first & 0x7FFFFFFFUL) * 4UL;
			sun.leaves = sun.found[slot].leaves = sun.buffers[index].first >> 31;
			return sun.found[slot].normals;
		}
	if (sun.missing++ < 12)
		xr_log("sun: no normals in the file for a buffer of %lu vertices of %lu bytes (hash %08lx)", mesh->vertex_count,
			mesh->vertex_stride, hash);
	return 0;
}

/* how much of the sun reaches a place, 0 to 1 (from the file's map: half a unit a cell, smoothed over one) */
float xr_sun_at(const float *place)
{
	const struct sun_header *h = sun.header;
	float u, v, along, share[2][2];
	long column, row, x, y;

	if (!h)
		return 1.0f;
	u = (place[0] * h->across[0] + place[1] * h->across[1] + place[2] * h->across[2] - h->map_u) / h->map_cell;
	v = (place[0] * h->up[0] + place[1] * h->up[1] + place[2] * h->up[2] - h->map_v) / h->map_cell;
	if (!(u >= 0.0f) || !(v >= 0.0f) || u >= (float)(h->map_width - 1) || v >= (float)(h->map_height - 1))
		return 1.0f;
	along = place[0] * h->direction[0] + place[1] * h->direction[1] + place[2] * h->direction[2];
	column = (long)u;
	row = (long)v;
	for (y = 0; y < 2; y++)
		for (x = 0; x < 2; x++)
			share[y][x] = h->map_low + (float)sun.map[(unsigned long)(row + y) * h->map_width + (unsigned long)(column + x)] *
				h->map_step > along + 0.1f ? 0.0f : 1.0f;
	u -= (float)column;
	v -= (float)row;
	return (share[0][0] * (1.0f - u) + share[0][1] * u) * (1.0f - v) + (share[1][0] * (1.0f - u) + share[1][1] * u) * v;
}

int xr_sun_wanted(void)
{
	static int setting = -1;

	if (setting < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_REALTIME_LIGHT");

		setting = text && text[0] == '1';
	}
	return setting;
}

/* a map is being loaded: its file, if the setting asks for it and there is one */
/* (all but the list of parts, which is the dynamic lights' own) */
static void sun_forget(void)
{
	struct sun_note *notes = sun.notes;

	memset(&sun, 0, sizeof(sun));
	sun.notes = notes;
}

/* the memory of that list: asked for with the first view that has shadows */
int xr_lamp_shadows;

int xr_lamp_shadows_ready(void)
{
	static int tried;

	if (!xr_shadow_marking)
		return 0;
	if (!tried)
	{
		const unsigned long bytes = (SUN_NOTES * sizeof(struct sun_note) + 4095UL) & ~4095UL;

		tried = 1;
		sun.notes = (struct sun_note *)nx_physical_alloc(bytes, 0xffffffffUL, 4096, PAGE_READWRITE);
		xr_log(sun.notes ? "lights: with shadows (%lu KB)" : "lights: no %lu KB for their shadows: without them", bytes / 1024UL);
	}
	return sun.notes != NULL;
}

void xr_sun_set_map(const char *name)
{
	const struct sun_header *h;
	unsigned long bytes = 0, chunks, buffers, map, corners, normals;
	char path[96];
	size_t length = name ? strlen(name) : 0;

	if (!xr_sun_wanted())
		return;
	if (sun.file)
	{
		xr_fence_wait(xr_fence_after_draws());
		nx_physical_free(sun.file);
	}
	sun_forget();
	if (!length || length > 40)
		return;
	memcpy(path, "d:\\maps\\", 8);
	memcpy(path + 8, name, length);
	memcpy(path + 8 + length, ".rtl", 5);
	sun.file = xr_load_file(path, 8UL * 1024UL * 1024UL, &bytes);
	h = (const struct sun_header *)sun.file;
	if (!h)
	{
		xr_log("sun: no %s (or no room for it): the level keeps its baked light", path);
		return;
	}
	if (bytes > sizeof(*h) && !memcmp(h->magic, "RTL2", 4))
	{
		chunks = sizeof(struct sun_header);
		buffers = chunks + h->chunk_count * sizeof(struct sun_chunk);
		map = buffers + h->buffer_count * sizeof(struct sun_buffer);
		corners = (map + h->map_width * h->map_height * 2UL + 15UL) & ~15UL;
		normals = corners + h->corner_count * 8UL;
		if (normals + h->normal_count * 4UL == bytes)
		{
			sun.chunks = (const struct sun_chunk *)(sun.file + chunks);
			sun.buffers = (const struct sun_buffer *)(sun.file + buffers);
			sun.map = (const unsigned short *)(sun.file + map);
			sun.corners = xr_physical_run(sun.file + corners, h->corner_count * 8UL);
			sun.normals = xr_physical_run(sun.file + normals, h->normal_count * 4UL);
		}
	}
	if (!sun.corners || !sun.normals)
	{
		xr_log("sun: %s is not usable (%lu bytes at %p): the level keeps its baked light", path, bytes, (void *)sun.file);
		nx_physical_free(sun.file);
		sun_forget();
		return;
	}
	sun.header = h;
	xr_log("sun: %s: %lu KB, %lu chunks of shadow volumes with %lu corners, %lu normals of %lu buffers", path, bytes / 1024,
		h->chunk_count, h->corner_count, h->normal_count, h->buffer_count);
}

/* a frame begins: the light of the map now loaded, its programs in place of the baked light's, or those again */
void xr_sun_frame(void)
{
	const struct sun_header *h = sun.header;
	const int on = h != NULL && !sun.failed;

	if (on == xr_sun.on)
		return;
	if (on && !xr_sun.white)
	{
		static const unsigned long row[4] = { 0xFFFFFFFFUL, 0xFFFFFFFFUL, 0xFFFFFFFFUL, 0xFFFFFFFFUL };
		struct xr_texture *white = xr_texture_create(4, 4, 1, XR_FORMAT_A8R8G8B8);
		unsigned long y;

		if (!white)
		{
			sun.failed = 1;
			xr_log("sun: no room for its texture: the level keeps its baked light");
			return;
		}
		for (y = 0; y < 4; y++)
			xr_texture_write_row(white, 0, y, row);
		xr_texture_cache_written = 1;
		xr_sun.white = white;
	}
	if (on)
	{
		memcpy(xr_sun.direction, h->direction, sizeof(xr_sun.direction));
		memcpy(xr_sun.sky, h->sky, sizeof(xr_sun.sky));
		memcpy(xr_sun.ground, h->ground, sizeof(xr_sun.ground));
		memcpy(xr_sun.color, h->color, sizeof(xr_sun.color));
	}
	xr_sun.on = on;
	xr_state_sun_programs(on);
	xr_log("sun: the level's light is %s", on ? "worked out as it is drawn" : "the baked one");
}

/* the program's light for a draw: c[69] to c[75] */
static void sun_constants(const struct xr_mesh *mesh, int with_normals, int opaque, int leaves)
{
	const unsigned long before = xr_state_node_table_writes();
	float share = mesh->sunlit ? mesh->sun_share : 0.0f, around = 1.0f;
	float c[7][4];
	int channel;

	/* (leaves shade each other, more than the outline of their crown does) */
	if (leaves)
	{
		around = 0.6f;
		share *= 0.8f;
	}
	if (with_normals)
		set4(c[0], -1.0f, -1.0f, -1.0f, 2.0f);
	else
		set4(c[0], 0.0f, 0.0f, 1.0f, 0.0f);
	set4(c[1], xr_sun.direction[0], xr_sun.direction[1], xr_sun.direction[2], 1.0f);
	set4(c[2], share * xr_sun.color[0], share * xr_sun.color[1], share * xr_sun.color[2], 0.0f);
	for (channel = 0; channel < 3; channel++)
	{
		c[3][channel] = mesh->sunlit ? 0.5f * around * (xr_sun.sky[channel] + xr_sun.ground[channel]) : 1.0f;
		c[4][channel] = mesh->sunlit ? 0.5f * around * (xr_sun.sky[channel] - xr_sun.ground[channel]) : 0.0f;
	}
	/* (the file's normals say how open to the sky each vertex is) */
	c[3][3] = with_normals && mesh->sunlit == 1 ? 1.0f : 0.0f;
	c[4][3] = 1.0f - c[3][3];
	set4(c[5], 0.2127f, 0.7152f, 0.0722f, 1.0f);
	if (mesh->kind == XR_MESH_SKINNED)
		set4(c[6], opaque ? fog_left : 0.0f, 0.0f, opaque ? 1.0f - fog_left : mesh->color[3], 0.0f);
	else
		set4(c[6], opaque ? 1.0f : 0.0f, opaque ? 0.0f : 1.0f, 0.0f, 0.0f);
	xr_state_constants(SUN_CONSTANT, &c[0][0], 7);
	/* (they lie above the nodes of any mesh the skinned program here takes) */
	if (meshes.nodes_loaded && meshes.table_writes == before && meshes.node_count <= XR_MESH_SHADE_NODE_MAXIMUM)
		meshes.table_writes = xr_state_node_table_writes();
}

/* a dynamic light's constants for a draw that adds it (programs/xr_mesh_lamp.vp and xr_mesh_skinned_lamp.vp: c[65] to
c[69]), its falling off in the second and third stage and its combiners, as lamp_passes has them */
static int sun_lamp_state(const struct xr_mesh *mesh, int with_normals)
{
	static const unsigned long stages[2][4] =
	{
		{ 0x08040000UL, 0x191A0000UL, 0x000000C0UL, 0x000000C0UL },
		{ 0x0C1C0000UL, 0x18300000UL, 0x000100C0UL, 0x000000C0UL },
	};
	const struct xr_lamp *lamp = &xr_lamps[mesh->lamp - 1];
	const unsigned long before = xr_state_node_table_writes();
	struct xr_texture *falloff = falloff_texture();
	float c[5][4];

	if (!falloff)
		return 0;
	set4(c[0], -lamp->position[0], -lamp->position[1], -lamp->position[2], 1.0f);
	set4(c[1], 0.25f / (sun.lamp_wide > 0.0f ? lamp->reach * sun.lamp_wide : lamp->reach), 0.0f, 0.0f, 0.5f);
	set4(c[2], 2.0f, -1.0f, 0.0f, 1.0f);
	/* (all of it from a tenth of the reach on, less the nearer the surface faces along it) */
	if (with_normals)
		set4(c[3], 2.2f / lamp->reach, mesh->own ? 0.25f : sun.lamp_wide > 0.0f ? 0.18f : 0.0f, 0.0f, 0.0f);     /* (the gun, a cabin: what its flash sends back) */
	else
		set4(c[3], 0.0f, 0.5f, 0.0f, 0.0f);
	{
		const int own = mesh->share[1] > 0.0f;

		set4(c[4], lamp->color[0] * sun.lamp_tint[0] * (own ? mesh->share[0] : 1.0f), lamp->color[1] * sun.lamp_tint[1] * (own ? mesh->share[1] : 1.0f),
			lamp->color[2] * sun.lamp_tint[2] * (own ? mesh->share[2] : 1.0f), 0.0f);
	}
	xr_state_constants(XR_MESH_CONSTANT_DETAIL_SCALE, &c[0][0], 5);
	if (meshes.nodes_loaded && meshes.table_writes == before && meshes.node_count <= XR_MESH_SHADE_NODE_MAXIMUM)
		meshes.table_writes = xr_state_node_table_writes();
	xr_state_texture(1, falloff, XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	xr_state_texture(2, falloff, XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	xr_state_texture(3, NULL, 0, 0, 0);
	xr_state_combiners(0xA10UL, 2, stages, 0x0000000CUL, 0x00001C80UL);
	return 1;
}

/* a skinned part that the program with the sun cannot take (no normals, or too many nodes): one light for all of it, a
surface's that faces up and a little toward the sun */
static void sun_flat_color(const struct xr_mesh *mesh, int opaque, float color[4])
{
	float around, with, dim = 0.0f, bright = 0.0f;
	int channel;

	if (!mesh->sunlit)
		return;
	for (channel = 0; channel < 3; channel++)
	{
		static const float eye[3] = { 0.2127f, 0.7152f, 0.0722f };

		around = 0.7f * xr_sun.sky[channel] + 0.3f * xr_sun.ground[channel];
		with = around + 0.5f * mesh->sun_share * xr_sun.color[channel];
		dim += eye[channel] * around;
		bright += eye[channel] * with;
		color[channel] *= xr_sqrtf(with);
	}
	if (opaque)
		color[3] = xr_sqrtf(dim / bright);
}

/* An opaque cut-out (leaves, grills): the texture's alpha decides whether there is a pixel, and the pixel's alpha is what
a shadow leaves of it. Stage 0: R0 = T0 * V0 (twice for a colour that brightens), R0's alpha = 2 * T0's * C0's, one half
at the reference; stage 1: that alpha at least a half ? V0's alpha : 0. */
static void sun_cut_reference(long reference)
{
	const float at = 0.25f * 255.0f * 255.0f / (float)(reference < 64 ? 64 : reference);

	xr_state_combiner_factors((unsigned long)(at > 255.0f ? 255.0f : at + 0.5f) << 24, 0UL);
}

static void sun_cut_out(int doubled, long reference)
{
	const unsigned long stages[2][4] =
	{
		{ 0x08040000UL, 0x18110000UL, doubled ? 0x000100C0UL : 0x000000C0UL, 0x000100C0UL },
		{ 0x0C200000UL, 0x00001430UL, 0x000000C0UL, 0x00004C00UL },
	};
	xr_state_combiners(doubled ? 0x871UL : 0x870UL, 2UL | XR_COMBINERS_MUX_HIGH, stages, 0x0000000CUL, 0x00001C80UL);
	sun_cut_reference(reference);
}

/* (HALO3_XBOX_SUN_DEBUG=1) nine seconds each: everything, the level's alone, the objects' */
static int sun_debug_step(void)
{
	static int setting = -1;

	if (setting < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_SUN_DEBUG");

		setting = text && text[0] == '1';
	}
	return setting ? (int)(xr_milliseconds() / 9000UL % 3UL) : -1;
}

/* what the stencil counted, as colours: 1 blue, 2 green, 3 cyan, 4 yellow, 127 red, 126 magenta */
static void sun_debug_show(int step)
{
	static const unsigned long shown[7][2] = { { 1, 0xFF0000FF }, { 2, 0xFF00C000 }, { 3, 0xFF00C0C0 }, { 4, 0xFFC0C000 },
		{ 127, 0xFFFF0000 }, { 126, 0xFFFF00FF }, { 125, 0xFFFFFFFF } };
	const struct xr_viewport *viewport = xr_viewport();
	struct xr_2d_state state;
	unsigned long index, *p;

	xr_2d_state_default(&state);
	state.blend = XR_BLEND_OPAQUE;
	xr_state_stencil(XR_STENCIL_WHERE_COUNTED);
	for (index = 0; index < 7; index++)
	{
		p = xr_push_begin(4);
		p = xr_push1(p, NV097_SET_STENCIL_FUNC, 0x0202UL);
		p = xr_push1(p, NV097_SET_STENCIL_FUNC_REF, shown[index][0]);
		xr_push_end(p);
		xr_2d_rectangle(&state, (float)viewport->left, (float)viewport->top, (float)viewport->right, (float)viewport->bottom,
			0.0f, 0.0f, 0.0f, 0.0f, shown[index][1]);
	}
	p = xr_push_begin(4);
	p = xr_push1(p, NV097_SET_STENCIL_FUNC, 0x0205UL);
	p = xr_push1(p, NV097_SET_STENCIL_FUNC_REF, 0UL);
	xr_push_end(p);
	xr_state_stencil(XR_STENCIL_OFF);
	for (index = 0; index <= (unsigned long)step; index++)
		xr_2d_rectangle(&state, 200.0f + 24.0f * (float)index, 8.0f, 216.0f + 24.0f * (float)index, 24.0f, 0.0f, 0.0f, 0.0f, 0.0f,
			0xFFFF8000);
}

/* the level's volumes that can be seen from here, into the stencil: how many corners */
static unsigned long sun_volumes(void)
{
	const struct xr_viewport *viewport = xr_viewport();
	const float *vp = sun.projection;
	const struct sun_header *h = sun.header;
	const float half_width = (float)(viewport->right - viewport->left) * 0.5f;
	const float half_height = (float)(viewport->bottom - viewport->top) * 0.5f;
	const float depth_low = viewport->min_depth * xr_depth_scale();
	const float depth_range = (viewport->max_depth - viewport->min_depth) * xr_depth_scale();
	unsigned long formats[XR_SLOT_COUNT], offsets[XR_SLOT_COUNT], index, total = 0, visible = 0;
	static unsigned char seen[1024];
	float c[9][4];
	int slot, side;

	if (!h)
		return 0;
	for (index = 0; index < h->chunk_count && index < sizeof(seen); index++)
	{
		const struct sun_chunk *chunk = &sun.chunks[index];
		unsigned outside = 0x1F;
		int corner;

		for (corner = 0; corner < 8 && outside; corner++)
		{
			const float x = corner & 1 ? chunk->high[0] : chunk->low[0], y = corner & 2 ? chunk->high[1] : chunk->low[1];
			const float z = corner & 4 ? chunk->high[2] : chunk->low[2];
			const float cx = vp[0] * x + vp[1] * y + vp[2] * z + vp[3], cy = vp[4] * x + vp[5] * y + vp[6] * z + vp[7];
			const float cw = vp[12] * x + vp[13] * y + vp[14] * z + vp[15];

			outside &= (unsigned)(cx > cw) | (unsigned)(cx < -cw) << 1 | (unsigned)(cy > cw) << 2 | (unsigned)(cy < -cw) << 3 |
				(unsigned)(cw <= 0.0f) << 4;
		}
		seen[index] = outside == 0;
		if (seen[index])
		{
			visible++;
			total += chunk->corners;
		}
	}
	sun.views++;
	sun.chunks_drawn += visible;
	sun.corners_drawn += total;
	if (!total)
		return 0;
	memcpy(c[0], vp, 16 * sizeof(float));
	set4(c[4], half_width, -half_height, -depth_range, 0.0f);
	set4(c[5], (float)viewport->left + half_width + PIXEL_CENTER, (float)viewport->top + half_height + PIXEL_CENTER,
		depth_low + depth_range, 0.0f);
	set4(c[6], -h->direction[0], -h->direction[1], -h->direction[2], 0.0f);
	set4(c[7], h->step[0], h->step[1], h->step[2], h->length_step);
	set4(c[8], h->low[0] + 32768.0f * h->step[0], h->low[1] + 32768.0f * h->step[1], h->low[2] + 32768.0f * h->step[2], 1.0f);
	xr_state_constants(XR_MESH_CONSTANT_VIEW_PROJECTION, &c[0][0], 9);
	xr_state_overlay_program(program_volume, sizeof(program_volume) / sizeof(program_volume[0]));
	xr_state_depth(XR_DEPTH_READ);
	xr_state_alpha_test(-1);
	xr_state_blend(XR_BLEND_OPAQUE);
	for (slot = 0; slot < XR_TEXTURE_STAGES; slot++)
		xr_state_texture((unsigned long)slot, NULL, 0, 0, 0);
	xr_state_combine(XR_COMBINE_COLOR, 0);
	xr_state_fog(XR_FOG_NONE, 0);
	for (slot = 0; slot < XR_SLOT_COUNT; slot++)
	{
		formats[slot] = XR_SLOT_DISABLED;
		offsets[slot] = 0;
	}
	formats[XR_SLOT_POSITION] = XR_SLOT_SHORTS(4, 8);
	xr_state_forget_fetched_vertices();
	/* the far sides behind what is seen counted up, then the near sides down */
	for (side = 0; side < 2; side++)
	{
		xr_state_cull(side ? XR_CULL_COUNTERCLOCKWISE : XR_CULL_CLOCKWISE);
		xr_state_stencil(side ? XR_STENCIL_COUNT_DOWN_ALL : XR_STENCIL_COUNT_UP_ALL);
		for (index = 0; index < h->chunk_count && index < sizeof(seen); index++)
		{
			unsigned long count = sun.chunks[index].corners, first = 0;

			if (!seen[index])
				continue;
			/* (each from its own first corner: the GPU takes no number past 0xFFFF) */
			offsets[XR_SLOT_POSITION] = sun.corners + sun.chunks[index].first * 8UL;
			xr_state_vertex_arrays(formats, offsets);
			xr_push_end(xr_push1(xr_push_begin(2), NV097_SET_BEGIN_END, XR_TRIANGLES));
			while (count)
			{
				/* (as xr_mesh_draw_again's) */
				const unsigned long words = (count + 255) / 256 > 1024 ? 1024 : (count + 255) / 256;
				unsigned long word, *p = xr_push_begin(words + 1);

				p[0] = XR_METHOD_SAME(words, NV097_DRAW_ARRAYS);
				for (word = 0; word < words; word++)
				{
					const unsigned long run = count > 256 ? 256 : count;

					p[1 + word] = ((run - 1) << 24) | first;
					first += run;
					count -= run;
				}
				xr_push_end(p + 1 + words);
			}
			xr_push_end(xr_push1(xr_push_begin(2), NV097_SET_BEGIN_END, 0));
		}
	}
	if (sun.views % 150 == 0)
	{
		const float *eye = xr_view_eye();

		xr_log("sun: %lu chunks and %lu corners of the level's shadows a view, each drawn twice; the eye at %ld %ld %ld "
			"(tenths) has %ld hundredths of the sun", sun.chunks_drawn / 150, sun.corners_drawn / 150, (long)(eye[0] * 10.0f),
			(long)(eye[1] * 10.0f), (long)(eye[2] * 10.0f), (long)(xr_sun_at(eye) * 100.0f));
		sun.chunks_drawn = sun.corners_drawn = 0;
	}
	return total;
}

/* the pixels the stencil counted, times their alpha */
static void sun_shade(void)
{
	const struct xr_viewport *viewport = xr_viewport();
	struct xr_2d_state state;

	xr_2d_state_default(&state);
	state.blend = XR_BLEND_SHADOW;
	xr_state_stencil(XR_STENCIL_WHERE_COUNTED);
	xr_2d_rectangle(&state, (float)viewport->left, (float)viewport->top, (float)viewport->right, (float)viewport->bottom,
		0.0f, 0.0f, 0.0f, 0.0f, SUN_SHADOW_TINT);
}
