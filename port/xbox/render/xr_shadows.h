/*
XR_SHADOWS.H

(build 98) Stencil shadows of the objects on the level, on each other and on themselves, an option
(HALO3_XBOX_SHADOWS=stencil, off without it: they cost the processor a few milliseconds a frame with a few people in
sight). Included by xr_mesh.c.

While a view's opaque meshes are drawn, each notes in the stencil whether the pixel is the player's own weapon's or
arms' (0x80: first person, with a projection of their own) or the world's (0), and the objects near the eye are written
down with their nodes; the player's own body too, which first person does not draw (xr_game_shadow_only). Then, before
anything see-through: each one's vertices are put where they stand, its triangles that face away from the light are
drawn out away from it a short way into a closed volume, and the volume's far and near sides behind the surfaces count
up and down in the low seven bits of the pixels (depth-fail: right from inside a volume too). Where the count is not
nothing the surface is in the shadow, and one rectangle over the view darkens it.

The volume begins at the triangles that face away, a little below them, and not at those that face the light: the
outline is the same, but no part of an object lies in the volume that part itself makes. So what an object takes of its
own shadow is what another part of it throws (an arm on the chest, a gun on the hands, a turret on the hood), without
speckles on its lit side, and its dark side, which its own light already darkens, is not darkened again.

(build 99) A shadow takes away the light a surface has from the sun, and a surface the sun only grazes has little of it.
One rectangle does not know which way a pixel's surface faces: on a gun's side along the light it left hard shards that
ended where a triangle did. So the objects near the eye are drawn again themselves where they are shadowed
(shadow_receive), darkened by the way they face; the rectangle does the level and the rest.
*/

#define SHADOW_PARTS 96
#define SHADOW_TABLES 128
#define SHADOW_VIEWS 4                   /* the world's projection, and the first-person parts' */
#define SHADOW_DISTANCE 20.0f            /* world units (3 metres each) from the eye */
#define SHADOW_LENGTH 2.5f               /* how far below its object a shadow falls */
#define SHADOW_LENGTH_OWN 0.6f           /* the same for a first-person part, on the first-person parts */
#define SHADOW_INSET 0.008f              /* and how far below its triangles its volume begins */
#define SHADOW_TRIANGLES (SHADOW_SMALL ? 24000UL : 36000UL)           /* a view's, the nearest objects' first */
#define SHADOW_PART_VERTICES 4096
#define SHADOW_PART_TRIANGLES (SHADOW_SMALL ? 3000 : 6000)
#define SHADOW_DARKNESS 0xFF929292UL     /* what a shaded surface is multiplied by */
#define SHADOW_RECEIVE_DISTANCE 8.0f     /* objects nearer than this take their shadows by the way they face */
#define SHADOW_SMALL (NORMAL_LARGE_ENTRIES < 256)   /* the 64 MB game's sizes */
#define SHADOW_POOL_SHORTS (160UL * 1024UL)       /* one person with a rifle: 110K */
#define SHADOW_POOL_LARGE (352UL * 1024UL)        /* (build 99) as many parts as a view holds, about 3.5K each */
#define SHADOW_RING_VERTICES (SHADOW_SMALL ? 18432UL : 28672UL)      /* the three vehicles of a base and a person */
#define SHADOW_RING_LEAST (SHADOW_SMALL ? 12288UL : 20480UL)         /* where the memory has no room for that */
#define SHADOW_POOL_PATIENCE 30UL        /* frames before a full pool of tables is begun again */
#define SHADOW_NODE_ROWS 1800UL
#define SHADOW_NODE_SETS 48               /* a view's different sets of nodes */

/* a part's vertices, one for each place (its texture's seams closed), its triangles, and beside each of their edges the
triangle on its other side (0xFFFF: none): kept, as they never change */
struct shadow_table
{
	const unsigned short *indices;       /* NULL: free */
	const void *vertices;
	unsigned long index_count, check, offset;
	unsigned short vertex_count, triangle_count, refused;
};

struct shadow_part
{
	int kind, primitive, view, own, hidden, cull;
	const unsigned char *vertices;
	unsigned long stride, vertex_count, position_offset, node_offset, weight_offset;
	const unsigned short *indices;
	unsigned long index_count, node_row, node_count;
	float scale[3], shift[3], light[3], strength, ratio, away;
};

/* the memory of it, asked for with the first shadow */
struct shadow_room
{
	float nodes[SHADOW_NODE_ROWS][4];
	float place[SHADOW_PART_VERTICES][3];
	unsigned short of_vertex[8192];      /* while a table is made: the buffer's vertex to the table's; then the table's to
	                                        the volume's */
	unsigned short heads[4096];
	unsigned short next[SHADOW_PART_TRIANGLES * 3];      /* (and the volume's vertices, by the table's numbers) */
	unsigned short indices[SHADOW_PART_TRIANGLES * 6];
	unsigned char faces[SHADOW_PART_TRIANGLES];
};

int xr_shadow_marking;
/* (nx_pace.c: a test's letters) */
int xbox_probe(int letter);
/* (xr_ao.h) the shadows' edges smoothed: HALO3_XBOX_SHADOWS=hard leaves them as the stencil has them */
static int soft_ready(void);
static void soft_draw(void);

static struct
{
	int tried, setting;
	struct shadow_room *room;
	unsigned short *pool;
	unsigned long pool_used, pool_shorts, ring_vertices;
	float *ring[2];
	struct shadow_table tables[SHADOW_TABLES];
	struct shadow_part parts[SHADOW_PARTS];
	unsigned long part_count, node_rows;
	const float *nodes_from;
	unsigned long nodes_serial, nodes_row, nodes_count;
	unsigned short set_row[SHADOW_NODE_SETS], set_count[SHADOW_NODE_SETS];
	int set_total;
	struct
	{
		float projection[16];
		int reversed_depth;
	} views[SHADOW_VIEWS];
	int view_count;
	unsigned long frame, ring_used, pool_again;
	unsigned long drawn, triangles, builds, dropped, received;   /* since the statistics were last read */
} shadows = { 0, -1 };

/* (build 110) the menu's choice (src/xbox_shadows.c): Settings > Screen Settings > STENCIL SHADOWS; -1: none, the disc's setting counts */
int port_xbox_shadows_choice(void);

/* it has just been made: memory that could not be had before is asked for again */
void xr_shadows_chosen(void)
{
	if (!shadows.room)
		shadows.tried = 0;
}

int xr_shadows_on(void)
{
	const int chosen = port_xbox_shadows_choice();

	if (chosen >= 0 && !xr_sun_wanted())
		return chosen;
	if (shadows.setting < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_SHADOWS");

		shadows.setting = (text && (text[0] == '1' || text[0] == 's' || text[0] == 'S' || text[0] == 'h' || text[0] == 'H')) || xr_sun_wanted() ? 1 : 0;
		if (shadows.setting)
			xr_log("shadows: stencil shadows of the objects (HALO3_XBOX_SHADOWS)");
	}
	return shadows.setting;
}

void xr_shadow_statistics(unsigned long *drawn, unsigned long *triangles, unsigned long *builds, unsigned long *dropped,
	unsigned long *received)
{
	*received = shadows.received;
	shadows.received = 0;
	*drawn = shadows.drawn;
	*triangles = shadows.triangles;
	*builds = shadows.builds;
	*dropped = shadows.dropped;
	shadows.drawn = shadows.triangles = shadows.builds = shadows.dropped = 0;
}

static int shadow_memory(void)
{
	if (!shadows.tried)
	{
		const unsigned long room = (sizeof(struct shadow_room) + 4095UL) & ~4095UL;
		unsigned long ring = SHADOW_RING_VERTICES * 12UL;
		unsigned char *work, *rings, *pool = NULL;

		/* (three blocks: a console's free memory is not always one run. Only the rings are the GPU's) */
		shadows.tried = 1;
		work = nx_physical_alloc(room, 0xffffffffUL, 4096, PAGE_READWRITE);
		rings = nx_physical_alloc(2UL * ring, 0xffffffffUL, 4096, PAGE_READWRITE);
		if (!rings)
		{
			ring = SHADOW_RING_LEAST * 12UL;
			rings = nx_physical_alloc(2UL * ring, 0xffffffffUL, 4096, PAGE_READWRITE);
		}
		shadows.ring_vertices = ring / 12UL;
		shadows.pool_shorts = SHADOW_SMALL ? SHADOW_POOL_SHORTS : SHADOW_POOL_LARGE;
		if (work && rings)
		{
			pool = nx_physical_alloc(shadows.pool_shorts * 2UL, 0xffffffffUL, 4096, PAGE_READWRITE);
			if (!pool && !SHADOW_SMALL)
			{
				shadows.pool_shorts = SHADOW_POOL_SHORTS;
				pool = nx_physical_alloc(shadows.pool_shorts * 2UL, 0xffffffffUL, 4096, PAGE_READWRITE);
			}
		}
		if (pool)
		{
			shadows.room = (struct shadow_room *)work;
			shadows.pool = (unsigned short *)pool;
			shadows.ring[0] = (float *)rings;
			shadows.ring[1] = (float *)(rings + ring);
		}
		else
		{
			if (work)
				nx_physical_free(work);
			if (rings)
				nx_physical_free(rings);
		}
		xr_log(pool ? "shadows: %lu KB for them" : "shadows: no %lu KB of memory for them: none are drawn",
			(room + shadows.pool_shorts * 2UL + 2UL * ring) / 1024UL);
	}
	return shadows.room != NULL;
}

/* a view begins: with its objects' shadows, or without (the menu's shell) */
void xr_shadows_view(int on)
{
	shadows.part_count = shadows.node_rows = 0;
	shadows.view_count = shadows.set_total = 0;
	shadows.nodes_from = NULL;
	xr_shadow_marking = on && xr_shadows_on() && shadow_memory();
	sun.view_known = sun.lamps_placed = 0;
	sun.note_count = sun.shadow_parts = 0;
	xr_lamp_shadows = 0;
	xr_ao_view(on);
}

/* the number of a projection among the view's; -1: too many */
static int shadow_view_of(const struct xr_mesh *mesh)
{
	int view;

	for (view = 0; view < shadows.view_count; view++)
		if (shadows.views[view].reversed_depth == mesh->reversed_depth &&
			!memcmp(shadows.views[view].projection, mesh->view_projection, sizeof(shadows.views[view].projection)))
			return view;
	if (view >= SHADOW_VIEWS)
		return -1;
	memcpy(shadows.views[view].projection, mesh->view_projection, sizeof(shadows.views[view].projection));
	shadows.views[view].reversed_depth = mesh->reversed_depth;
	return shadows.view_count++;
}

/* a part's nodes, which are the game's only until its next: from shadows.nodes_row on; 0: no room for them */
static int shadow_nodes(const struct xr_mesh *mesh, unsigned long rows)
{
	if (shadows.nodes_from != mesh->nodes || shadows.nodes_serial != mesh->nodes_serial || shadows.nodes_count != rows)
	{
		int set;

		/* (a body's parts come with the same nodes again and again: each set is kept once. The newest first; another
		object's differs in its first number) */
		for (set = shadows.set_total - 1; set >= 0; set--)
			if (shadows.set_count[set] >= rows &&
				!memcmp(shadows.room->nodes[shadows.set_row[set]], mesh->nodes, rows * 4 * sizeof(float)))
				break;
		if (set >= 0)
			shadows.nodes_row = shadows.set_row[set];
		else
		{
			if (shadows.node_rows + rows > SHADOW_NODE_ROWS)
			{
				shadows.dropped++;
				return 0;
			}
			shadows.nodes_row = shadows.node_rows;
			memcpy(shadows.room->nodes[shadows.node_rows], mesh->nodes, rows * 4 * sizeof(float));
			shadows.node_rows += rows;
			if (shadows.set_total < SHADOW_NODE_SETS)
			{
				shadows.set_row[shadows.set_total] = (unsigned short)shadows.nodes_row;
				shadows.set_count[shadows.set_total++] = (unsigned short)rows;
			}
		}
		shadows.nodes_from = mesh->nodes;
		shadows.nodes_serial = mesh->nodes_serial;
		shadows.nodes_count = rows;
	}
	return 1;
}

/* an object's part that was just drawn (or the player's own body's, which is not): written down, its nodes with it
(they are the game's only until its next) */
void xr_shadows_note(const struct xr_mesh *mesh)
{
	const float *eye = xr_view_eye();
	struct shadow_part *part;
	float x, y, z, away;
	unsigned long rows = mesh->node_count * 3UL;
	int view;

	/* (build 105: of a part drawn in two windows of its nodes, the first one's triangles alone) */
	if (!mesh->nodes || !mesh->node_count || mesh->node_first || mesh->index_count < 3 || mesh->vertex_count > 65535UL)
		return;
	x = mesh->nodes[3] - eye[0];
	y = mesh->nodes[7] - eye[1];
	z = mesh->nodes[11] - eye[2];
	away = x * x + y * y + z * z;
	if (!(away < SHADOW_DISTANCE * SHADOW_DISTANCE))
		return;
	view = shadow_view_of(mesh);
	if (view < 0)
	{
		shadows.dropped++;
		return;
	}
	if (mesh->kind != XR_MESH_SKINNED)
		rows = 3;
	if (!shadow_nodes(mesh, rows))
		return;
	if (shadows.part_count < SHADOW_PARTS)
		part = &shadows.parts[shadows.part_count++];
	else
	{
		/* full: in place of the farthest, if that is farther */
		unsigned long index, farthest = 0;

		shadows.dropped++;
		for (index = 1; index < SHADOW_PARTS; index++)
			farthest = shadows.parts[index].away > shadows.parts[farthest].away ? index : farthest;
		part = &shadows.parts[farthest];
		if (part->away <= away)
			return;
	}
	part->kind = mesh->kind;
	part->view = view;
	part->own = mesh->own;
	part->hidden = !mesh->caster;        /* (the player's own body: it is not drawn) */
	part->cull = mesh->cull;
	part->strength = mesh->caster_strength;
	part->ratio = mesh->caster_ratio;
	part->primitive = mesh->primitive;
	part->vertices = mesh->vertices;
	part->stride = mesh->vertex_stride;
	part->vertex_count = mesh->vertex_count;
	part->position_offset = mesh->position_offset;
	part->node_offset = mesh->node_offset;
	part->weight_offset = mesh->weight_offset;
	part->indices = mesh->indices;
	part->index_count = mesh->index_count;
	part->node_row = shadows.nodes_row;
	part->node_count = rows / 3;
	memcpy(part->scale, mesh->position_scale, sizeof(part->scale));
	memcpy(part->shift, mesh->position_shift, sizeof(part->shift));
	memcpy(part->light, mesh->caster_light, sizeof(part->light));
	part->away = away;
}

static int shadow_same_place(const struct shadow_part *part, unsigned long a, unsigned long b)
{
	const unsigned char *p = part->vertices + a * part->stride, *q = part->vertices + b * part->stride;

	return memcmp(p + part->position_offset, q + part->position_offset, 6) == 0 && (part->kind != XR_MESH_SKINNED ||
		(memcmp(p + part->node_offset, q + part->node_offset, 4) == 0 &&
		memcmp(p + part->weight_offset, q + part->weight_offset, 4) == 0));
}

/* the table of a part, from its indices; 0: too large for one, or no triangles */
static int shadow_build(struct shadow_table *table, const struct shadow_part *part)
{
	struct shadow_room *room = shadows.room;
	unsigned short *list = shadows.pool + shadows.pool_used, *triangles, *beside;
	unsigned long low = 0xFFFFUL, high = 0, i, n = 0, count = 0, bound;
	int odd = 0, flip = 0;

	for (i = 0; i < part->index_count; i++)
	{
		const unsigned long index = part->indices[i];

		if (index == 0xFFFFUL || index >= part->vertex_count)
			continue;
		low = index < low ? index : low;
		high = index > high ? index : high;
	}
	if (low > high || high - low >= 8192)
		return 0;
	/* (at most a vertex for each used, a triangle for each index) */
	bound = high - low + 1 > SHADOW_PART_VERTICES ? SHADOW_PART_VERTICES : high - low + 1;
	if (shadows.pool_used + bound > shadows.pool_shorts)
		return -1;
	/* the vertices, those in one place once */
	memset(room->of_vertex, 0xFF, (high - low + 1) * sizeof(room->of_vertex[0]));
	memset(room->heads, 0xFF, sizeof(room->heads));
	for (i = 0; i < part->index_count; i++)
	{
		const unsigned long index = part->indices[i];
		const unsigned short *p;
		unsigned long hash, at;

		if (index == 0xFFFFUL || index >= part->vertex_count || room->of_vertex[index - low] != 0xFFFF)
			continue;
		p = (const unsigned short *)(part->vertices + index * part->stride + part->position_offset);
		hash = ((unsigned long)p[0] * 31UL + (unsigned long)p[1] * 1009UL + (unsigned long)p[2] * 7919UL) & 0xFFFFFFUL;
		hash = (hash ^ (hash >> 11)) & 4095UL;
		for (at = room->heads[hash]; at != 0xFFFF; at = room->next[at])
			if (shadow_same_place(part, index, list[at]))
				break;
		if (at == 0xFFFF)
		{
			if (n >= bound)
				return 0;
			at = n++;
			list[at] = (unsigned short)index;
			room->next[at] = room->heads[hash];
			room->heads[hash] = (unsigned short)at;
		}
		room->of_vertex[index - low] = (unsigned short)at;
	}
	/* the triangles */
	triangles = list + n;
	for (i = 0; i + 2 < part->index_count; i += part->primitive == XR_TRIANGLE_STRIP ? 1 : 3)
	{
		const unsigned long ia = part->indices[i], ib = part->indices[i + 1], ic = part->indices[i + 2];
		unsigned short a, b, c;

		/* (every second triangle of a strip is wound the other way) */
		if (part->primitive == XR_TRIANGLE_STRIP)
		{
			if (ia == 0xFFFFUL)
			{
				odd = 0;
				continue;
			}
			flip = odd;
			odd ^= 1;
		}
		if (ia == 0xFFFFUL || ib == 0xFFFFUL || ic == 0xFFFFUL || ia >= part->vertex_count || ib >= part->vertex_count ||
			ic >= part->vertex_count)
			continue;
		a = room->of_vertex[ia - low];
		b = room->of_vertex[ib - low];
		c = room->of_vertex[ic - low];
		if (a == b || b == c || a == c)
			continue;
		if (count >= SHADOW_PART_TRIANGLES)
			return 0;
		if (shadows.pool_used + n + count * 3 + 3 > shadows.pool_shorts)
			return -1;
		triangles[count * 3 + 0] = flip ? b : a;
		triangles[count * 3 + 1] = flip ? a : b;
		triangles[count * 3 + 2] = c;
		count++;
	}
	if (!count)
		return 0;
	/* the edges: the triangle that goes along one, and the one that comes back */
	if (shadows.pool_used + n + count * 6 > shadows.pool_shorts)
		return -1;
	beside = triangles + count * 3;
	memset(beside, 0xFF, count * 3 * sizeof(beside[0]));
	memset(room->heads, 0xFF, sizeof(room->heads));
	for (i = 0; i < count * 3; i++)
	{
		const unsigned short from = triangles[i], to = triangles[i % 3 == 2 ? i - 2 : i + 1];
		const unsigned long small = from < to ? from : to, large = from < to ? to : from;
		const unsigned long hash = (small * 37UL + large * 1201UL) & 4095UL;
		unsigned long at;

		for (at = room->heads[hash]; at != 0xFFFF; at = room->next[at])
			if (triangles[at] == to && triangles[at % 3 == 2 ? at - 2 : at + 1] == from && beside[at] == 0xFFFF)
				break;
		if (at != 0xFFFF)
		{
			beside[at] = (unsigned short)(i / 3);
			beside[i] = (unsigned short)(at / 3);
			continue;
		}
		room->next[i] = room->heads[hash];
		room->heads[hash] = (unsigned short)i;
	}
	table->offset = shadows.pool_used;
	table->vertex_count = (unsigned short)n;
	table->triangle_count = (unsigned short)count;
	shadows.pool_used += n + count * 6;
	shadows.builds++;
	return 1;
}

static const struct shadow_table *shadow_table_of(const struct shadow_part *part)
{
	const unsigned long key = (unsigned long)part->indices;
	const unsigned long first = ((key >> 2) ^ (key >> 9) ^ (key >> 17)) & (SHADOW_TABLES - 1);
	struct shadow_table *table = NULL;
	const unsigned long check = ((unsigned long)part->indices[0] | ((unsigned long)part->indices[part->index_count / 2] << 16)) ^
		((unsigned long)part->indices[part->index_count - 1] << 7);
	int built, probe;

	/* one of four places */
	for (probe = 0; probe < 4; probe++)
	{
		struct shadow_table *at = &shadows.tables[(first + probe) & (SHADOW_TABLES - 1)];

		if (at->indices == part->indices && at->vertices == part->vertices && at->index_count == part->index_count &&
			at->check == check)
			return at->refused ? NULL : at;
		if (!at->indices && !table)
			table = at;
	}
	if (!table)
		table = &shadows.tables[(first + (shadows.frame & 3)) & (SHADOW_TABLES - 1)];
	built = shadow_build(table, part);
	if (built < 0)
	{
		/* the pool is full: begin it again, but not over and over where it cannot hold them all */
		if (shadows.frame - shadows.pool_again < SHADOW_POOL_PATIENCE)
		{
			shadows.dropped++;
			return NULL;
		}
		shadows.pool_again = shadows.frame;
		memset(shadows.tables, 0, sizeof(shadows.tables));
		shadows.pool_used = 0;
		built = shadow_build(table, part);
	}
	table->indices = part->indices;
	table->vertices = part->vertices;
	table->index_count = part->index_count;
	table->check = check;
	table->refused = built != 1;
	return built == 1 ? table : NULL;
}

/* the table's vertices where they stand in the world */
static void shadow_places(const struct shadow_part *part, const unsigned short *list, unsigned long count)
{
	const float (*rows)[4] = (const float (*)[4])shadows.room->nodes[part->node_row];
	const float scale_x = part->scale[0] * UNSIGNED_SHORT_SCALE, scale_y = part->scale[1] * UNSIGNED_SHORT_SCALE;
	const float scale_z = part->scale[2] * UNSIGNED_SHORT_SCALE;
	unsigned long index;

	for (index = 0; index < count; index++)
	{
		const unsigned char *vertex = part->vertices + list[index] * part->stride;
		const unsigned short *packed = (const unsigned short *)(vertex + part->position_offset);
		const float x = (float)packed[0] * scale_x + part->shift[0], y = (float)packed[1] * scale_y + part->shift[1];
		const float z = (float)packed[2] * scale_z + part->shift[2];
		float *out = shadows.room->place[index];

		if (part->kind != XR_MESH_SKINNED)
		{
			out[0] = rows[0][0] * x + rows[0][1] * y + rows[0][2] * z + rows[0][3];
			out[1] = rows[1][0] * x + rows[1][1] * y + rows[1][2] * z + rows[1][3];
			out[2] = rows[2][0] * x + rows[2][1] * y + rows[2][2] * z + rows[2][3];
		}
		else
		{
			const unsigned char *node = vertex + part->node_offset, *weight = vertex + part->weight_offset;
			float sum = 0.0f;
			int which;

			out[0] = out[1] = out[2] = 0.0f;
			for (which = 0; which < 4; which++)
			{
				const float (*m)[4];
				float share;

				if (!weight[which] || node[which] >= part->node_count)
					continue;
				share = (float)weight[which];
				m = rows + node[which] * 3;
				sum += share;
				out[0] += share * (m[0][0] * x + m[0][1] * y + m[0][2] * z + m[0][3]);
				out[1] += share * (m[1][0] * x + m[1][1] * y + m[1][2] * z + m[1][3]);
				out[2] += share * (m[2][0] * x + m[2][1] * y + m[2][2] * z + m[2][3]);
			}
			if (sum > 0.0f)
			{
				sum = 1.0f / sum;
				out[0] *= sum;
				out[1] *= sum;
				out[2] *= sum;
			}
		}
	}
}

/* (xr_lamps.h) the dynamic light whose shadows are drawn; NULL: the sun's */
static const struct xr_lamp *shadow_lamp;
#define LAMP_SKIP 0.08f                  /* what is nearer than this to such a light is the gun it comes from: no shadow */
#define LAMP_HELD 0.3f

/* a volume's corner: a place moved some way along the light */
static void shadow_put(float *out, const float *at, const struct shadow_part *part, float along)
{
	if (shadow_lamp)
	{
		const float x = at[0] - shadow_lamp->position[0], y = at[1] - shadow_lamp->position[1], z = at[2] - shadow_lamp->position[2];
		const float share = along / (xr_sqrtf(x * x + y * y + z * z) + 1.0e-4f);

		out[0] = at[0] + x * share;
		out[1] = at[1] + y * share;
		out[2] = at[2] + z * share;
		return;
	}
	out[0] = at[0] - part->light[0] * along;
	out[1] = at[1] - part->light[1] * along;
	out[2] = at[2] - part->light[2] * along;
}

/* a closed volume into the stencil: its far sides behind what is seen counted up, its near ones down */
static void shadow_push_volume(const float *ring, unsigned long vertices, const unsigned short *out, unsigned long count, int view,
	int own, int all)
{
	struct xr_mesh mesh;

	xr_texture_cache_written = 1;
	passes_flush();
	memset(&mesh, 0, sizeof(mesh));
	mesh.kind = XR_MESH_WORLD;
	mesh.vertices = ring;
	mesh.vertex_stride = 12;
	mesh.vertex_count = vertices;
	mesh.indices = out;
	mesh.index_count = count;
	mesh.primitive = XR_TRIANGLES;
	mesh.view_projection = shadows.views[view].projection;
	mesh.reversed_depth = shadows.views[view].reversed_depth;
	mesh.texture_scale[0] = mesh.texture_scale[1] = 1.0f;
	mesh.color[0] = mesh.color[1] = mesh.color[2] = mesh.color[3] = 1.0f;
	mesh.combine = XR_COMBINE_MODULATE;
	mesh.blend = XR_BLEND_OPAQUE;
	mesh.alpha_test = -1;
	mesh.depth = XR_DEPTH_READ;
	mesh.cull = XR_CULL_CLOCKWISE;
	xr_state_stencil(own ? XR_STENCIL_COUNT_UP_OWN : all ? XR_STENCIL_COUNT_UP_ALL : XR_STENCIL_COUNT_UP);
	xr_mesh_draw(&mesh);
	mesh.cull = XR_CULL_COUNTERCLOCKWISE;
	xr_state_stencil(own ? XR_STENCIL_COUNT_DOWN_OWN : all ? XR_STENCIL_COUNT_DOWN_ALL : XR_STENCIL_COUNT_DOWN);
	xr_mesh_draw(&mesh);
}

/* one part's volume, into the stencil; 0: no room left this frame */
static int shadow_draw_part(const struct shadow_part *part)
{
	const struct shadow_table *table = shadow_table_of(part);
	const unsigned short *list, *triangles, *beside;
	const float (*place)[3] = (const float (*)[3])shadows.room->place;
	unsigned short *out = shadows.room->indices, *slot = shadows.room->of_vertex, *used = shadows.room->next;
	unsigned long count = 0, index, n, m = 0;
	const float light_x = part->light[0], light_y = part->light[1], light_z = part->light[2];
	const float length = shadow_lamp ? 2.1f * shadow_lamp->reach : part->own ? SHADOW_LENGTH_OWN : xr_sun.on ? SUN_LENGTH : SHADOW_LENGTH;
	float *ring;

	if (!table)
		return 1;
	n = table->vertex_count;
	list = shadows.pool + table->offset;
	triangles = list + n;
	beside = triangles + table->triangle_count * 3UL;
	shadow_places(part, list, n);
	/* (a flash at the muzzle of the weapon in the player's own third-person hands, which the player does not see: that
	weapon would shade all there is) */
	if (shadow_lamp && part->hidden)
	{
		float nearest = 1.0e6f;

		for (index = 0; index < n; index++)
		{
			const float x = place[index][0] - shadow_lamp->position[0], y = place[index][1] - shadow_lamp->position[1];
			const float z = place[index][2] - shadow_lamp->position[2], apart = x * x + y * y + z * z;

			nearest = apart < nearest ? apart : nearest;
		}
		if (nearest < LAMP_HELD * LAMP_HELD)
			return 1;
	}
	memset(slot, 0xFF, n * sizeof(slot[0]));
	/* the triangles that face away from the light (by some degrees: those along it would lie in the volume's own
	beginning): turned over, and drawn out as they are */
	for (index = 0; index < table->triangle_count; index++)
	{
		const unsigned short a = triangles[index * 3], b = triangles[index * 3 + 1], c = triangles[index * 3 + 2];
		const float *p = place[a], *q = place[b], *r = place[c];
		const float ux = q[0] - p[0], uy = q[1] - p[1], uz = q[2] - p[2], vx = r[0] - p[0], vy = r[1] - p[1], vz = r[2] - p[2];
		const float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
		const float to_x = shadow_lamp ? shadow_lamp->position[0] - p[0] : light_x;
		const float to_y = shadow_lamp ? shadow_lamp->position[1] - p[1] : light_y;
		const float to_z = shadow_lamp ? shadow_lamp->position[2] - p[2] : light_z;
		const float along = nx * to_x + ny * to_y + nz * to_z;
		const float away = shadow_lamp ? to_x * to_x + to_y * to_y + to_z * to_z : 1.0f;
		const int faces = along < 0.0f && along * along > 0.01f * (nx * nx + ny * ny + nz * nz) * away &&
			(!shadow_lamp || away > LAMP_SKIP * LAMP_SKIP);

		shadows.room->faces[index] = (unsigned char)faces;
		if (!faces)
			continue;
		/* (the volume has the vertices of these alone, about half the part's) */
		if (slot[a] == 0xFFFF)
			slot[a] = (unsigned short)m, used[m++] = a;
		if (slot[b] == 0xFFFF)
			slot[b] = (unsigned short)m, used[m++] = b;
		if (slot[c] == 0xFFFF)
			slot[c] = (unsigned short)m, used[m++] = c;
	}
	if (!m)
		return 1;
	if (shadows.ring_used + 2 * m > shadows.ring_vertices)
		return 0;
	/* and a wall along each of their edges with none of them on the other side */
	for (index = 0; index < table->triangle_count; index++)
	{
		unsigned short corner[3];
		int side;

		if (!shadows.room->faces[index])
			continue;
		if (count + 24 > SHADOW_PART_TRIANGLES * 6)
			return 1;
		corner[0] = slot[triangles[index * 3]];
		corner[1] = slot[triangles[index * 3 + 1]];
		corner[2] = slot[triangles[index * 3 + 2]];
		out[count + 0] = corner[0];
		out[count + 1] = corner[2];
		out[count + 2] = corner[1];
		out[count + 3] = (unsigned short)(corner[0] + m);
		out[count + 4] = (unsigned short)(corner[1] + m);
		out[count + 5] = (unsigned short)(corner[2] + m);
		count += 6;
		for (side = 0; side < 3; side++)
		{
			const unsigned short other = beside[index * 3 + side], to = corner[side], from = corner[side == 2 ? 0 : side + 1];

			if (other != 0xFFFF && shadows.room->faces[other])
				continue;
			out[count + 0] = to;
			out[count + 1] = from;
			out[count + 2] = (unsigned short)(from + m);
			out[count + 3] = to;
			out[count + 4] = (unsigned short)(from + m);
			out[count + 5] = (unsigned short)(to + m);
			count += 6;
		}
	}
	ring = shadows.ring[shadows.frame & 1] + shadows.ring_used * 3;
	for (index = 0; index < m; index++)
	{
		const float *at = place[used[index]];

		shadow_put(ring + index * 3, at, part, SHADOW_INSET);
		shadow_put(ring + (m + index) * 3, at, part, length);
	}
	shadows.ring_used += 2 * m;
	shadow_push_volume(ring, 2 * m, out, count, part->view, part->own, (xr_sun.on || shadow_lamp) && !part->hidden);
	shadows.drawn++;
	shadows.triangles += table->triangle_count;
	return 1;
}

/* (build 99) An object's part drawn again over itself where the stencil counted a shadow, and the count there taken
away: times what is left of its light without the light the shadow comes from. (after build 108) That is all of the rest of
its light, rest / (rest + direct * the normal along the light), its square root in the display's terms: nothing goes where the
surface faces away already, so that a shadow runs into its dark side. 0: it has no normals (the rectangle then darkens it as
it does the level). */
static int shadow_receive(const struct shadow_part *part, unsigned long serial)
{
	struct xr_mesh mesh;

	if (part->hidden || (part->kind != XR_MESH_RIGID && part->kind != XR_MESH_SKINNED) ||
		!(part->away < SHADOW_RECEIVE_DISTANCE * SHADOW_RECEIVE_DISTANCE))
		return 0;
	memset(&mesh, 0, sizeof(mesh));
	mesh.kind = part->kind;
	mesh.vertices = part->vertices;
	mesh.vertex_stride = part->stride;
	mesh.vertex_count = part->vertex_count;
	mesh.position_offset = part->position_offset;
	mesh.node_offset = part->node_offset;
	mesh.weight_offset = part->weight_offset;
	mesh.indices = part->indices;
	mesh.index_count = part->index_count;
	mesh.primitive = part->primitive;
	mesh.nodes = &shadows.room->nodes[part->node_row][0];
	mesh.node_count = part->node_count;
	mesh.nodes_serial = serial;
	memcpy(mesh.position_scale, part->scale, sizeof(part->scale));
	memcpy(mesh.position_shift, part->shift, sizeof(part->shift));
	mesh.view_projection = shadows.views[part->view].projection;
	mesh.reversed_depth = shadows.views[part->view].reversed_depth;
	mesh.texture_scale[0] = mesh.texture_scale[1] = 1.0f;
	mesh.color[0] = mesh.color[1] = mesh.color[2] = mesh.color[3] = 1.0f;
	mesh.combine = XR_COMBINE_MODULATE;
	mesh.blend = XR_BLEND_MULTIPLY;
	mesh.alpha_test = -1;
	mesh.depth = XR_DEPTH_READ;
	mesh.cull = part->cull;
	mesh.own = part->own;
	mesh.receive = 1;
	set4(mesh.shade_constants[0], part->ratio > 0.0f ? part->ratio : 3.8f, 1.0f, 0.0f, 0.0f);
	set4(mesh.shade_constants[1], 2.0f, -1.0f, 1.0f, 0.0f);
	set4(mesh.shade_constants[2], part->light[0], part->light[1], part->light[2], 0.0f);
	xr_state_stencil(XR_STENCIL_WHERE_COUNTED_ONCE);
	return xr_mesh_draw(&mesh);
}

/* the shadows of what the view's opaque meshes noted, over them */
void xr_shadows_draw(void)
{
	const unsigned long noted = shadows.part_count;
	unsigned long triangles = 0, done = 0, level = 0;

	if (!xr_shadow_marking)
		return;
	xr_shadow_marking = 0;
	if (shadows.frame != xr_frame_count() + 1)
	{
		shadows.frame = xr_frame_count() + 1;
		shadows.ring_used = 0;
	}
	/* (the realtime light) the level's own first */
	if (xr_sun.on && sun.view_known)
	{
		const int step = sun_debug_step();

		passes_flush();
		level = step == 2 ? 0 : sun_volumes();
		if (step == 1)
			shadows.part_count = 0;
	}
	if (xbox_probe('s'))
		shadows.part_count = 0;
	while (shadows.part_count)
	{
		unsigned long index, nearest = 0;
		struct shadow_part part;

		for (index = 1; index < shadows.part_count; index++)
			nearest = shadows.parts[index].away < shadows.parts[nearest].away ? index : nearest;
		part = shadows.parts[nearest];
		/* (the drawn ones are kept behind the others, for shadow_receive) */
		shadows.parts[nearest] = shadows.parts[--shadows.part_count];
		shadows.parts[shadows.part_count] = part;
		/* (xr_lamps.h) an object in light from all around, or the gun in the shade: for the dynamic lights alone */
		if (!(part.strength > 0.0f))
			continue;
		triangles += part.index_count / 3;
		if (triangles > SHADOW_TRIANGLES || !shadow_draw_part(&part))
		{
			shadows.dropped += shadows.part_count + 1;
			break;
		}
		done++;
	}
	shadows.part_count = 0;
	sun.shadow_parts = noted;
	if (xr_sun.on)
	{
		if (sun_debug_step() >= 0)
			sun_debug_show(sun_debug_step());
		else if (level || done)
			sun_shade();
	}
	else if (done)
	{
		static unsigned long serial;
		const struct xr_viewport *viewport = xr_viewport();
		struct xr_2d_state state;
		unsigned long index;

		const int soft = soft_ready();

		serial++;
		/* (after build 108) the shadows into the frame's alpha, which is then smoothed and multiplies the picture (xr_ao.h) */
		if (soft)
		{
			xr_state_alpha_only(1);
			xr_2d_state_default(&state);
			state.blend = XR_BLEND_OPAQUE;
			xr_state_stencil(XR_STENCIL_OFF);
			xr_2d_rectangle(&state, (float)viewport->left, (float)viewport->top, (float)viewport->right,
				(float)viewport->bottom, 0.0f, 0.0f, 0.0f, 0.0f, 0xFFFFFFFFUL);
		}
		for (index = 0; index < noted; index++)
			if (shadows.parts[index].strength > 0.0f)
				shadows.received += (unsigned long)shadow_receive(&shadows.parts[index], 0x80000000UL | serial);
		xr_2d_state_default(&state);
		state.blend = XR_BLEND_MULTIPLY;
		xr_state_stencil(XR_STENCIL_WHERE_COUNTED);
		xr_2d_rectangle(&state, (float)viewport->left, (float)viewport->top, (float)viewport->right,
			(float)viewport->bottom, 0.0f, 0.0f, 0.0f, 0.0f, soft ? SHADOW_DARKNESS & 0x00FFFFFFUL | SHADOW_DARKNESS << 24 : SHADOW_DARKNESS);
		if (soft)
		{
			xr_state_stencil(XR_STENCIL_OFF);
			xr_state_alpha_only(0);
			xr_state_stencil(XR_STENCIL_OFF);
			soft_draw();
		}
	}
	xr_state_stencil(XR_STENCIL_OFF);
}
