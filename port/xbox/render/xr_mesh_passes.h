/*
XR_MESH_PASSES.H

(build 98) Passes over the level's own surfaces after their first one: the polish of shiny metal, and the game's
dynamic lights. Included by xr_mesh.c, whose triangles, normals and state it uses.

Both draw a part again where it stands (their vertex programs place a vertex as xr_mesh.vp does, to the bit), with the
depth tested and not written, adding to the frame.
*/

/* a table of parts: which of their buffer's vertices they use, and the ball around those. (build 104) Four places for
each number a part's address comes to: with one, two polished parts of a frame that came to the same place worked each
other's vertices out again every frame (the hottest loop of Snowbound's drawing). */
#define PART_RANGES (NORMAL_LARGE_ENTRIES >= 256 ? 512 : 256)
#define PART_RANGE_WAYS 4
struct part_range
{
	const unsigned short *indices; /* NULL: free */
	const void *vertices;
	unsigned long index_count, check;
	unsigned long first, count;    /* the vertices */
	float centre[3], radius;       /* in the buffer's own space */
};

static struct
{
	struct part_range ranges[PART_RANGES];
	struct xr_texture *mirror, *falloff;
	int mirror_tried, falloff_tried;
	unsigned long next_way;        /* (part_range_of) the place given up next */
	/* since the statistics were last read */
	unsigned long gloss_draws, gloss_refused, lamp_draws, lamp_indices;
	unsigned long object_gloss_draws;
} passes;

struct xr_lamp xr_lamps[XR_LAMP_MAXIMUM];
int xr_lamp_count, xr_lamp_level_count;

#include "xr_maths.h"

static const unsigned long program_mesh_object_receive[] =
{
#include "programs/xr_mesh_object_receive.inl"
};
static const unsigned long program_mesh_skinned_receive[] =
{
#include "programs/xr_mesh_skinned_receive.inl"
};
static const unsigned long program_mesh_object_gloss[] =
{
#include "programs/xr_mesh_object_gloss.inl"
};
static const unsigned long program_mesh_skinned_gloss[] =
{
#include "programs/xr_mesh_skinned_gloss.inl"
};
static const unsigned long program_mesh_gloss[] =
{
#include "programs/xr_mesh_gloss.inl"
};

static const unsigned long program_mesh_lamp[] =
{
#include "programs/xr_mesh_lamp.inl"
};

void xr_mesh_pass_statistics(unsigned long *gloss, unsigned long *gloss_refused, unsigned long *lamp, unsigned long *lamp_indices)
{
	*gloss = passes.gloss_draws;
	*gloss_refused = passes.gloss_refused;
	*lamp = passes.lamp_draws;
	*lamp_indices = passes.lamp_indices;
	passes.gloss_draws = passes.gloss_refused = passes.lamp_draws = passes.lamp_indices = 0;
}

static const unsigned char *part_vertex(const struct xr_mesh *mesh, unsigned long vertex)
{
	return (const unsigned char *)mesh->vertices + mesh->position_offset + vertex * mesh->vertex_stride;
}

static void part_position(const struct xr_mesh *mesh, unsigned long vertex, float out[3])
{
	int axis;

	if (mesh->kind == XR_MESH_WORLD)
	{
		memcpy(out, part_vertex(mesh, vertex), 3 * sizeof(float));
		return;
	}
	for (axis = 0; axis < 3; axis++)
		out[axis] = (float)((const unsigned short *)part_vertex(mesh, vertex))[axis] * mesh->position_scale[axis] *
			UNSIGNED_SHORT_SCALE + mesh->position_shift[axis];
}

static const struct part_range *part_range_of(const struct xr_mesh *mesh)
{
	const unsigned long key = (unsigned long)mesh->indices;
	struct part_range *const ways = &passes.ranges[(((key >> 2) ^ (key >> 11) ^ (key >> 19)) &
		(PART_RANGES / PART_RANGE_WAYS - 1)) * PART_RANGE_WAYS];
	struct part_range *range;
	const unsigned short *indices = mesh->indices;
	const unsigned long count = mesh->index_count;
	const unsigned long check = ((unsigned long)indices[0] | ((unsigned long)indices[count / 2] << 16)) ^
		((unsigned long)indices[count - 1] << 7);
	unsigned long low = 0xFFFFUL, high = 0, i;
	float least[3], most[3], point[3];
	int axis;

	for (range = ways; range < ways + PART_RANGE_WAYS; range++)
	{
		if (range->indices == indices && range->vertices == mesh->vertices && range->index_count == count &&
			range->check == check)
			return range;
	}
	/* (the free places first, then each in turn) */
	for (range = ways; range < ways + PART_RANGE_WAYS && range->indices; range++)
		;
	if (range == ways + PART_RANGE_WAYS)
		range = ways + (passes.next_way++ & (PART_RANGE_WAYS - 1));
	for (i = 0; i < count; i++)
	{
		const unsigned long index = indices[i];

		/* (a strip's 0xFFFF ends it) */
		if (index == 0xFFFFUL || index >= mesh->vertex_count)
			continue;
		low = index < low ? index : low;
		high = index > high ? index : high;
	}
	if (low > high)
		return NULL;
	part_position(mesh, low, least);
	memcpy(most, least, sizeof(most));
	for (i = low + 1; i <= high; i++)
	{
		part_position(mesh, i, point);
		for (axis = 0; axis < 3; axis++)
		{
			least[axis] = point[axis] < least[axis] ? point[axis] : least[axis];
			most[axis] = point[axis] > most[axis] ? point[axis] : most[axis];
		}
	}
	range->indices = indices;
	range->vertices = mesh->vertices;
	range->index_count = count;
	range->check = check;
	range->first = low;
	range->count = high - low + 1;
	for (axis = 0; axis < 3; axis++)
	{
		range->centre[axis] = 0.5f * (least[axis] + most[axis]);
		point[axis] = 0.5f * (most[axis] - least[axis]);
	}
	range->radius = xr_sqrtf(point[0] * point[0] + point[1] * point[1] + point[2] * point[2]);
	return range;
}

/* The normals of the vertices a part uses, from its own triangles, in the normals' pool: the physical address as if the
whole buffer's were there (0: none). The level's buffers hold tens of thousands of vertices, a part a few hundred. */
static unsigned long part_normals(const struct xr_mesh *mesh, const struct part_range *range)
{
	struct xr_mesh part;
	unsigned long physical;

	part = *mesh;
	part.vertices = (const unsigned char *)mesh->vertices + range->first * mesh->vertex_stride;
	part.vertex_count = range->count;
	part.normal_level = 1;
	part.normal_base = range->first;
	physical = normals_for(&part);
	return physical ? physical - range->first * 4UL : 0;
}

static void passes_flush(void)
{
	/* (what the processor wrote for this draw, out of its cache before the GPU reads it) */
	if (xr_texture_cache_written)
	{
		__asm__ __volatile__("wbinvd" ::: "memory");
		xr_texture_cache_written = 0;
	}
	vertex_copy.dirty = 0;
}

/* What polished metal mirrors here: soft bright shapes with dark between them, as the original's own pictures for it
have (its cube maps are not on the console's discs: they are of no use to a renderer without a pass for them, and this
one needs a few kilobytes). Not a picture of the level: the surface's own colour comes with the draw. */
#define MIRROR_LOBES 22
static void mirror_fill(struct xr_texture *texture, unsigned long side, unsigned long levels)
{
	static unsigned long texels[32 * 32];
	float axis[MIRROR_LOBES][3], along[MIRROR_LOBES][3], across[MIRROR_LOBES][3], size[MIRROR_LOBES][2];
	unsigned long face, level, now, x, y;
	int lobe, i;

	for (lobe = 0; lobe < MIRROR_LOBES; lobe++)
	{
		/* spread over the ball in a spiral; long and narrow, each turned its own way */
		const float up = 1.0f - (2.0f * (float)lobe + 1.0f) / (float)MIRROR_LOBES;
		const float ring = xr_sqrtf(1.0f - up * up), turn = 2.3999632f * (float)lobe;
		const float lean = 0.9f * (float)lobe + 0.7f * (float)(lobe % 3);
		float side_way[3], up_way[3], length;

		axis[lobe][0] = ring * (float)cos(turn);
		axis[lobe][1] = ring * (float)sin(turn);
		axis[lobe][2] = up;
		side_way[0] = -axis[lobe][1];
		side_way[1] = axis[lobe][0];
		side_way[2] = 0.0f;
		length = xr_sqrtf(side_way[0] * side_way[0] + side_way[1] * side_way[1] + 1.0e-6f);
		side_way[0] /= length;
		side_way[1] /= length;
		up_way[0] = axis[lobe][1] * side_way[2] - axis[lobe][2] * side_way[1];
		up_way[1] = axis[lobe][2] * side_way[0] - axis[lobe][0] * side_way[2];
		up_way[2] = axis[lobe][0] * side_way[1] - axis[lobe][1] * side_way[0];
		for (i = 0; i < 3; i++)
		{
			along[lobe][i] = side_way[i] * (float)cos(lean) + up_way[i] * (float)sin(lean);
			across[lobe][i] = up_way[i] * (float)cos(lean) - side_way[i] * (float)sin(lean);
		}
		size[lobe][0] = 1.0f / (0.42f + 0.10f * (float)(lobe % 4));
		size[lobe][1] = 1.0f / (0.17f + 0.05f * (float)(lobe % 3));
	}
	for (face = 0; face < 6; face++)
	{
		for (y = 0; y < side; y++)
		{
			for (x = 0; x < side; x++)
			{
				const float s = ((float)x + 0.5f) * (2.0f / (float)side) - 1.0f, t = ((float)y + 0.5f) * (2.0f / (float)side) - 1.0f;
				float d[3], length, cool = 0.0f, warm = 0.0f, color[3];
				unsigned long word = 0xFF000000UL;

				switch (face)
				{
				case 0: d[0] = 1.0f; d[1] = -t; d[2] = -s; break;
				case 1: d[0] = -1.0f; d[1] = -t; d[2] = s; break;
				case 2: d[0] = s; d[1] = 1.0f; d[2] = t; break;
				case 3: d[0] = s; d[1] = -1.0f; d[2] = -t; break;
				case 4: d[0] = s; d[1] = -t; d[2] = 1.0f; break;
				default: d[0] = -s; d[1] = -t; d[2] = -1.0f; break;
				}
				length = 1.0f / xr_sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
				d[0] *= length;
				d[1] *= length;
				d[2] *= length;
				for (lobe = 0; lobe < MIRROR_LOBES; lobe++)
				{
					float a, b, value;

					if (d[0] * axis[lobe][0] + d[1] * axis[lobe][1] + d[2] * axis[lobe][2] <= 0.0f)
						continue;
					a = (d[0] * along[lobe][0] + d[1] * along[lobe][1] + d[2] * along[lobe][2]) * size[lobe][0];
					b = (d[0] * across[lobe][0] + d[1] * across[lobe][1] + d[2] * across[lobe][2]) * size[lobe][1];
					value = 1.0f - a * a - b * b;
					if (value <= 0.0f)
						continue;
					value = value * value * (3.0f - 2.0f * value) * (0.55f + 0.15f * (float)(lobe % 4));
					if (lobe % 3 == 1)
						warm += value;
					else
						cool += value;
				}
				/* (more light from above than from below, and never quite none) */
				length = 0.72f + 0.28f * d[2];
				/* a violet everywhere, which takes Snowbound's metal from pink to the original's purple, and lilac streaks
				over it, quiet ones */
				cool *= length;
				warm *= length;
				color[0] = 0.13f * length + 0.62f * cool + 0.68f * warm;
				color[1] = 0.05f * length + 0.54f * cool + 0.50f * warm;
				color[2] = 0.44f * length + 0.66f * cool + 0.62f * warm;
				for (i = 0; i < 3; i++)
					word |= (unsigned long)((color[i] > 1.0f ? 1.0f : color[i]) * 255.0f + 0.5f) << (16 - 8 * i);
				texels[y * side + x] = word;
			}
		}
		for (level = 0, now = side; level < levels; level++, now >>= 1)
		{
			unsigned long *destination = (unsigned long *)xr_texture_cube_level(texture, face, level);
			unsigned long mask_x, mask_y, at_y = 0;

			if (!destination)
				break;
			xr_swizzle_masks(now, now, &mask_x, &mask_y);
			for (y = 0; y < now; y++)
			{
				unsigned long at_x = 0;

				for (x = 0; x < now; x++)
				{
					destination[at_x | at_y] = texels[y * now + x];
					at_x = (at_x - mask_x) & mask_x;
				}
				at_y = (at_y - mask_y) & mask_y;
			}
			/* the next level, in place: the average of each four */
			for (y = 0; y < now / 2; y++)
			{
				for (x = 0; x < now / 2; x++)
				{
					const unsigned long a = texels[2 * y * now + 2 * x], b = texels[2 * y * now + 2 * x + 1];
					const unsigned long c = texels[(2 * y + 1) * now + 2 * x], e = texels[(2 * y + 1) * now + 2 * x + 1];
					unsigned long value = 0;
					int shift;

					for (shift = 0; shift < 32; shift += 8)
						value |= ((((a >> shift) & 255UL) + ((b >> shift) & 255UL) + ((c >> shift) & 255UL) +
							((e >> shift) & 255UL) + 2UL) >> 2) << shift;
					texels[y * (now / 2) + x] = value;
				}
			}
		}
	}
	xr_texture_cache_written = 1;
}

static struct xr_texture *mirror_texture(void)
{
	if (!passes.mirror_tried)
	{
		const unsigned long side = NORMAL_LARGE_ENTRIES >= 256 ? 32 : 16, levels = side == 32 ? 4 : 3;

		passes.mirror_tried = 1;
		passes.mirror = xr_texture_create_cube(side, levels, XR_FORMAT_A8R8G8B8);
		if (passes.mirror)
			mirror_fill(passes.mirror, side, levels);
		xr_log("shine: %s", passes.mirror ? "the level's polished metal mirrors" :
			"no room in the texture cache for what metal mirrors: it stays matte");
	}
	return passes.mirror;
}

/* A light's falling off, exp(-(x x + y y) / (reach reach)) less what is left at twice the reach, which the texture's
edge is: read once across the light and once along z, the product falls off alike in every direction. */
#define FALLOFF_SIDE 64
static struct xr_texture *falloff_texture(void)
{
	if (!passes.falloff_tried)
	{
		passes.falloff_tried = 1;
		passes.falloff = xr_texture_create(FALLOFF_SIDE, FALLOFF_SIDE, 1, XR_FORMAT_A8);
		if (passes.falloff)
		{
			const float edge = (float)exp(-4.0);
			unsigned long x, y;

			for (y = 0; y < FALLOFF_SIDE; y++)
			{
				unsigned char row[FALLOFF_SIDE];
				const float b = ((float)y + 0.5f) * (4.0f / FALLOFF_SIDE) - 2.0f;

				for (x = 0; x < FALLOFF_SIDE; x++)
				{
					const float a = ((float)x + 0.5f) * (4.0f / FALLOFF_SIDE) - 2.0f;
					const float value = ((float)exp(-(a * a + b * b)) - edge) / (1.0f - edge);

					row[x] = value <= 0.0f || x == 0 || y == 0 || x == FALLOFF_SIDE - 1 || y == FALLOFF_SIDE - 1 ? 0 :
						(unsigned char)(value * 255.0f + 0.5f);
				}
				xr_texture_write_row(passes.falloff, 0, y, row);
			}
			xr_texture_cache_written = 1;
		}
		else
			xr_log("lights: no room in the texture cache for a light's shape: none are drawn");
	}
	return passes.falloff;
}

/* the polish: what the mirrored way from the eye meets, times the metal's colour, the baked light and (sheen_mask) the
first texture's alpha */
static void gloss_pass(const struct xr_mesh *mesh, const unsigned long *base_formats, const unsigned long *base_offsets,
	int lit, int fogged)
{
	/* stage 0: R0 = T1 * V0, R1 = T2 (or one) * T0's alpha (or one); stage 1: R0 = 2 * R0 * R1 */
	unsigned long stages[2][4] =
	{
		{ 0x09042020UL, 0x30300000UL, 0x000000CDUL, 0x000000C0UL },
		{ 0x0C0D0000UL, 0x1C300000UL, 0x000100C0UL, 0x000000C0UL },
	};
	unsigned long formats[XR_SLOT_COUNT], offsets[XR_SLOT_COUNT];
	const struct part_range *range = part_range_of(mesh);
	struct xr_texture *mirror = mirror_texture();
	const float *eye = xr_view_eye();
	unsigned long normals_at;
	float constants[5][4];

	if (!mirror || !range)
		return;
	normals_at = part_normals(mesh, range);
	if (!normals_at)
	{
		passes.gloss_refused++;
		return;
	}
	set4(constants[0], -eye[0], -eye[1], -eye[2], 0.0f);
	set4(constants[1], 1.0f, -1.0f, 1.0f, 1.0f);
	set4(constants[2], 2.0f, -1.0f, 0.0f, 0.0f);
	set4(constants[3], mesh->gloss[0][0], mesh->gloss[0][1], mesh->gloss[0][2], 0.0f);
	set4(constants[4], mesh->gloss[1][0] - mesh->gloss[0][0], mesh->gloss[1][1] - mesh->gloss[0][1],
		mesh->gloss[1][2] - mesh->gloss[0][2], 0.0f);
	xr_state_constants(XR_MESH_CONSTANT_DETAIL_SCALE, &constants[0][0], 5);
	xr_state_overlay_program(program_mesh_gloss, sizeof(program_mesh_gloss) / sizeof(program_mesh_gloss[0]));
	xr_state_depth(XR_DEPTH_READ);
	xr_state_alpha_test(-1);
	xr_state_blend(XR_BLEND_ADDITIVE);
	xr_state_stage_modes_hold();
	xr_state_texture(0, mesh->texture, mesh->filter, mesh->address_u, mesh->address_v);
	xr_state_texture(1, mirror, XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	xr_state_texture(2, lit ? mesh->light_texture : NULL, XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	xr_state_texture(3, NULL, 0, 0, 0);
	/* (stage 0 and 2 projective, 1 a cube map) */
	xr_state_stage_modes(0x01UL | (0x03UL << 5) | (lit ? 0x01UL << 10 : 0UL), 0UL, 0UL);
	if (lit)
		stages[0][0] = (stages[0][0] & ~0xFF00UL) | 0x0A00UL;
	if (mesh->gloss_mask)
		stages[0][0] = (stages[0][0] & ~0xFFUL) | 0x18UL;
	xr_state_combiners(0xA00UL + (lit ? 2UL : 0UL) + (mesh->gloss_mask ? 1UL : 0UL), 2,
		(const unsigned long (*)[4])stages, 0x0000000CUL, 0x00001C80UL);
	xr_state_fog(fogged ? XR_FOG_VERTEX_BLACK : XR_FOG_NONE, 0);
	memcpy(formats, base_formats, sizeof(formats));
	memcpy(offsets, base_offsets, sizeof(offsets));
	formats[XR_SLOT_TEXCOORD2] = XR_SLOT_BYTES(4, 4);
	offsets[XR_SLOT_TEXCOORD2] = normals_at;
	passes_flush();
	xr_state_vertex_arrays(formats, offsets);
	push_triangles(mesh);
	xr_state_stage_modes_release();
	passes.gloss_draws++;
}

/* What a visor and armour mirror: a sky, a ground, and between them what stands round about, made up here from a few
numbers for each kind of place (the original's cube maps are pictures of each level, 128 and 256 texels a side, and are not
on the console's discs). Linear waves of a few lengths and leanings, multiplied, are uneven enough for trunks and leaves.
xr_game.c says which place it is (xr_surroundings): how much of the sky the trees leave, and the three colours. */
struct xr_surroundings xr_surroundings = { 0, 0, 0.0f, { 0.42f, 0.52f, 0.66f }, { 0.68f, 0.72f, 0.74f }, { 0.20f, 0.17f, 0.13f } };

static float surroundings_wave(float a, float b, float c)
{
	/* (0 to 1, without a table: a smooth triangle wave) */
	float t = a * 0.159155f + b * 0.5f + c;

	t -= (float)(long)t;
	if (t < 0.0f)
		t += 1.0f;
	t = t < 0.5f ? 2.0f * t : 2.0f - 2.0f * t;
	return t * t * (3.0f - 2.0f * t);
}

/* (0 to 1) a smooth noise in space: the trees' outline against the sky */
static float surroundings_noise(const float *d, float scale, float offset)
{
	long cell[3];
	float part[3], sum = 0.0f;
	int corner, axis;

	for (axis = 0; axis < 3; axis++)
	{
		const float at = d[axis] * scale + offset;

		cell[axis] = (long)at - (at < (float)(long)at);
		part[axis] = at - (float)cell[axis];
		part[axis] = part[axis] * part[axis] * (3.0f - 2.0f * part[axis]);
	}
	for (corner = 0; corner < 8; corner++)
	{
		unsigned long hash = (unsigned long)(cell[0] + (corner & 1)) * 374761393UL + (unsigned long)(cell[1] + (corner >> 1 & 1)) * 668265263UL +
			(unsigned long)(cell[2] + (corner >> 2 & 1)) * 1274126177UL;
		float share = 1.0f;

		for (axis = 0; axis < 3; axis++)
			share *= corner >> axis & 1 ? part[axis] : 1.0f - part[axis];
		hash = (hash ^ hash >> 13) * 1103515245UL;
		sum += share * (float)((hash ^ hash >> 16) & 0xFFFFUL) * (1.0f / 65536.0f);
	}
	return sum;
}

/* (build 110) a room twice as long as wide, seen from its middle: lamps in strips along its ceiling, pillars and dark panels
with small lights along its walls, a doorway's light at one end, the lamps again on a floor that is worn smooth */
static void surroundings_room(const struct xr_surroundings *place, const float *d, int halved, float *color)
{
	const float ax = d[0] < 0.0f ? -d[0] : d[0], ay = d[1] < 0.0f ? -d[1] : d[1], az = d[2] < 0.0f ? -d[2] : d[2];
	const float to_x = 1.0f / (ax + 0.0001f), to_y = 1.9f / (ay + 0.0001f), to_z = (d[2] > 0.0f ? 0.75f : 0.62f) / (az + 0.0001f);
	const float far = to_x < to_y ? (to_x < to_z ? to_x : to_z) : to_y < to_z ? to_y : to_z;
	const float x = d[0] * far, y = d[1] * far, z = d[2] * far;
	const float grain = surroundings_noise(d, 11.0f, 5.0f);
	float wall, lamp = 0.0f, part;
	int i;

	if (far == to_z)
	{
		/* (two strips along the room, broken by its beams) */
		const float strip = (x < 0.0f ? -x : x) - 0.42f, beam = surroundings_wave(9.0f * y, 0.0f, 0.0f);

		part = 1.0f - (strip < 0.0f ? -strip : strip) * 11.0f;
		lamp = part < 0.0f ? 0.0f : part;
		lamp = beam > 0.25f ? (lamp > 0.35f ? 1.0f : lamp) : 0.0f;
		if (d[2] < 0.0f)
			lamp *= 0.22f;
		wall = d[2] > 0.0f ? 0.35f + 0.25f * beam : 0.75f + 0.4f * grain;
	}
	else
	{
		const float along = far == to_x ? y : x * 1.3f, pillar = surroundings_wave(7.0f * along, 0.0f, 0.3f);

		wall = (0.45f + 0.65f * pillar) * (0.7f + 0.5f * (z + 0.62f)) * (0.8f + 0.4f * grain);
		/* (small lights in a band along the panels, and the doorway) */
		if (z > 0.02f && z < 0.10f && pillar > 0.55f)
			lamp = 0.65f;
		if (far == to_y && d[1] > 0.0f && (x < 0.0f ? -x : x) < 0.34f && z < 0.35f)
			lamp = 0.8f;
	}
	if (halved)
		lamp *= 1.3f;
	for (i = 0; i < 3; i++)
	{
		const float base = (far == to_z && d[2] < 0.0f ? place->ground[i] : place->horizon[i]) * wall;

		color[i] = base + lamp * place->zenith[i];
	}
}

/* (build 110) open land: clouds, a hazy sun with its glow, hills and buildings dark against the sky, uneven ground */
static void surroundings_land(const struct xr_surroundings *place, const float *d, int halved, float *color)
{
	const float up = d[2], high = up < 0.0f ? 0.0f : up;
	const float flat = 1.0f / (0.22f + (up < 0.0f ? -up : up)), at[3] = { d[0] * flat, d[1] * flat, 0.0f };
	const float level = xr_sqrtf(d[0] * d[0] + d[1] * d[1]) + 0.0001f, round[3] = { d[0] / level, d[1] / level, 0.0f };
	const float cloud = 0.65f * surroundings_noise(at, 1.7f, 9.0f) + 0.35f * surroundings_noise(at, 4.6f, 2.0f);
	/* (the outline: blocks over a rolling line) */
	const float block = surroundings_noise(round, 7.0f, 21.0f), roll = surroundings_noise(round, 2.1f, 5.0f);
	const float line = place->cover * (0.05f + 0.34f * roll * roll + (block > 0.55f ? 0.16f : 0.0f));
	/* (a sun at some way round, a third up) */
	const float sun = 0.62f * d[0] + 0.70f * d[1] + 0.355f * d[2];
	float glow = sun < 0.0f ? 0.0f : sun * sun, lit, stands = (line - up) * (halved ? 8.0f : 40.0f), under = -up * 9.0f;
	int i;

	glow *= glow;
	glow *= glow;
	lit = 0.35f * glow + (sun > 0.985f ? 1.0f : 0.0f);
	stands = stands < 0.0f ? 0.0f : stands > 1.0f ? 1.0f : stands;
	under = under < 0.0f ? 0.0f : under > 1.0f ? 1.0f : under;
	for (i = 0; i < 3; i++)
	{
		float sky = place->horizon[i] + (place->zenith[i] - place->horizon[i]) * (high < 0.6f ? high / 0.6f : 1.0f);
		const float dark = 0.30f * place->ground[i] + 0.12f * place->horizon[i];
		const float ground = place->ground[i] * (0.45f + 0.9f * surroundings_noise(at, 2.6f, 14.0f)) * (1.0f + 0.55f * up);

		sky += (cloud - 0.45f) * 0.55f * (0.35f + place->horizon[i]) + lit;
		sky = sky < 0.0f ? 0.0f : sky;
		sky = stands * (dark * (0.7f + 0.6f * block)) + (1.0f - stands) * sky;
		color[i] = under * ground + (1.0f - under) * sky;
	}
}

/* halved: how many times the picture is halved before the texture's largest level (armour's is a blur of it) */
static void surroundings_fill(struct xr_texture *texture, unsigned long side, unsigned long levels, unsigned long halved)
{
	static unsigned long texels[64 * 64];
	const struct xr_surroundings *place = &xr_surroundings;
	unsigned long face, level, now, x, y;
	int i;

	for (face = 0; face < 6; face++)
	{
		for (y = 0; y < side; y++)
		{
			for (x = 0; x < side; x++)
			{
				const float s = ((float)x + 0.5f) * (2.0f / (float)side) - 1.0f, t = ((float)y + 0.5f) * (2.0f / (float)side) - 1.0f;
				float d[3], length, round, up, trunk, leaves, gap, stand, sun = 0.0f;
				unsigned long word = 0xFF000000UL;

				switch (face)
				{
				case 0: d[0] = 1.0f; d[1] = -t; d[2] = -s; break;
				case 1: d[0] = -1.0f; d[1] = -t; d[2] = s; break;
				case 2: d[0] = s; d[1] = 1.0f; d[2] = t; break;
				case 3: d[0] = s; d[1] = -1.0f; d[2] = -t; break;
				case 4: d[0] = s; d[1] = -t; d[2] = 1.0f; break;
				default: d[0] = -s; d[1] = -t; d[2] = -1.0f; break;
				}
				length = 1.0f / xr_sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
				d[0] *= length;
				d[1] *= length;
				d[2] *= length;
				if (place->kind)
				{
					float color[3];

					if (place->kind == 1)
						surroundings_room(place, d, halved != 0, color);
					else
						surroundings_land(place, d, halved != 0, color);
					for (i = 0; i < 3; i++)
						word |= (unsigned long)((color[i] > 1.0f ? 1.0f : color[i]) * 255.0f + 0.5f) << (16 - 8 * i);
					texels[y * side + x] = word;
					continue;
				}
				up = d[2];
				round = (float)xr_atan2((double)d[1], (double)d[0]);
				/* trunks lean a little, each its own way, and end in the leaves; the leaves are thickest overhead */
				trunk = surroundings_wave(9.0f * round, 0.7f * up + 0.35f * surroundings_wave(3.0f * round, up, 0.2f), 0.1f) *
					(0.45f + 0.55f * surroundings_wave(4.0f * round, 0.4f * up, 0.63f));
				leaves = 0.6f * surroundings_noise(d, 9.0f, 3.0f) + 0.4f * surroundings_noise(d, 21.0f, 0.0f);
				/* how much of the sky is seen this way: open overhead, round about the crowns' outline before it, with a
				sharp edge (a visor shows it as it is; armour's own maps blur it) */
				gap = 0.0f;
				if (up > 0.0f)
					gap = 5.0f * (0.34f + 0.45f * up - 1.05f * surroundings_noise(d, 4.3f, 8.1f) - 0.75f * (leaves - 0.5f) -
						0.25f * trunk * (1.0f - up));
				gap = gap < 0.0f ? 0.0f : gap > 1.0f ? 1.0f : gap;
				gap = 1.0f - place->cover * (1.0f - gap);
				/* where the sun comes through the leaves: patches of it on the ground and the bushes (a visor's map only) */
				if (!halved && place->cover > 0.0f)
				{
					sun = 4.5f * (surroundings_noise(d, 3.3f, 17.0f) + 0.35f * (leaves - 0.5f) - 0.55f);
					sun = sun < 0.0f ? 0.0f : sun > 1.0f ? 1.0f : sun;
				}
				/* the ground begins under the horizon, what stands on it hides where */
				stand = (up + 0.10f) * 5.0f;
				stand = stand < 0.0f ? 0.0f : stand > 1.0f ? 1.0f : stand;
				for (i = 0; i < 3; i++)
				{
					const float high = up < 0.0f ? 0.0f : up;
					const float sky = place->horizon[i] + (place->zenith[i] - place->horizon[i]) * (high < 0.7f ? high / 0.7f : 1.0f);
					/* (leaves let some of the sky's light through, trunks none) */
					const float tree = place->ground[i] * (0.22f + 0.15f * trunk) + (i == 1 ? 0.09f : i == 0 ? 0.06f : 0.04f) * leaves +
						sun * (i == 1 ? 0.24f : i == 0 ? 0.20f : 0.10f);
					const float over = gap * sky + (1.0f - gap) * tree;
					const float under = place->ground[i] * (0.75f + 0.5f * leaves) * (0.6f + 0.4f * (1.0f + up)) * (halved || place->cover <= 0.0f ? 1.0f : 0.55f) +
						sun * (i == 0 ? 0.60f : i == 1 ? 0.52f : 0.34f) * (up < 0.0f ? 1.0f + 0.55f * up : 1.0f);
					const float value = stand * over + (1.0f - stand) * under;

					word |= (unsigned long)((value > 1.0f ? 1.0f : value) * 255.0f + 0.5f) << (16 - 8 * i);
				}
				texels[y * side + x] = word;
			}
		}
		for (level = 0, now = side; level < levels + halved; level++, now >>= 1)
		{
			unsigned long *destination = level < halved ? NULL : (unsigned long *)xr_texture_cube_level(texture, face, level - halved);
			unsigned long mask_x, mask_y, at_y = 0;

			if (!destination && level >= halved)
				break;
			xr_swizzle_masks(now, now, &mask_x, &mask_y);
			for (y = 0; destination && y < now; y++)
			{
				unsigned long at_x = 0;

				for (x = 0; x < now; x++)
				{
					destination[at_x | at_y] = texels[y * now + x];
					at_x = (at_x - mask_x) & mask_x;
				}
				at_y = (at_y - mask_y) & mask_y;
			}
			for (y = 0; y < now / 2; y++)
			{
				for (x = 0; x < now / 2; x++)
				{
					const unsigned long a = texels[2 * y * now + 2 * x], b = texels[2 * y * now + 2 * x + 1];
					const unsigned long c = texels[(2 * y + 1) * now + 2 * x], e = texels[(2 * y + 1) * now + 2 * x + 1];

					/* (four bytes' averages at once: near enough) */
					texels[y * (now / 2) + x] = ((a >> 2) & 0x3F3F3F3FUL) + ((b >> 2) & 0x3F3F3F3FUL) + ((c >> 2) & 0x3F3F3F3FUL) +
						((e >> 2) & 0x3F3F3F3FUL);
				}
			}
		}
	}
	xr_texture_cache_written = 1;
}

static struct xr_texture *surroundings_texture(int blurred)
{
	static struct xr_texture *textures[2];
	static int all_tried[2], all_made[2];
	const unsigned long side = NORMAL_LARGE_ENTRIES >= 256 ? 64 : 32, levels = blurred ? 1 : side == 64 ? 5 : 4;
	const unsigned long halved = blurred ? (side == 64 ? 3 : 2) : 0;
	struct xr_texture *texture = textures[blurred];
	int tried = all_tried[blurred], made = all_made[blurred];

	if (!tried)
	{
		all_tried[blurred] = 1;
		made = -1;
		textures[blurred] = texture = xr_texture_create_cube(side >> halved, levels, XR_FORMAT_A8R8G8B8);
		if (!texture)
			xr_log("shine: no room in the texture cache for what visors mirror: they stay matte");
	}
	if (texture && made != xr_surroundings.serial)
	{
		if (made >= 0)
			xr_fence_wait(xr_fence_after_draws());
		all_made[blurred] = xr_surroundings.serial;
		surroundings_fill(texture, side, levels, halved);
	}
	return texture;
}

/* (build 111; from JeBobs' pull request 2) Active camouflage (xr_camo.h): what the draw has in place of a material's. The
engine's shader (active_camo.fx, and the retail maps' compiled ones): the picture at the pixel, shifted by the normal's
share to the camera's left and up, times 1/4 of 1/16 and of 1/9 of the window, over the distance or 0.5, whichever is
more. The camera's axes are the projection's first two rows. */
static const unsigned long program_mesh_camo[] =
{
#include "programs/xr_mesh_camo.inl"
};
static const unsigned long program_mesh_skinned_camo[] =
{
#include "programs/xr_mesh_skinned_camo.inl"
};

#define CAMO_CONSTANTS 6
static void camo_state(const struct xr_mesh *mesh, int faces)
{
	const struct xr_camo *camo = mesh->camo;
	const struct xr_viewport *viewport = xr_viewport();
	const float half[2] = { (float)(viewport->right - viewport->left) * 0.5f, (float)(viewport->bottom - viewport->top) * 0.5f };
	const float corner[2] = { (float)viewport->left, (float)viewport->top };
	const float *eye = xr_view_eye();
	const unsigned long before = xr_state_node_table_writes();
	float constants[CAMO_CONSTANTS][4];
	int axis;

	set4(constants[0], 2.0f, -1.0f, 1.0f, 0.0f);
	for (axis = 0; axis < 2; axis++)
	{
		const float *row = mesh->view_projection + 4 * axis;
		const float length = xr_sqrtf(row[0] * row[0] + row[1] * row[1] + row[2] * row[2]);
		const float shift = faces && length > 0.0f ? 2.0f * half[axis] * camo->scale[axis] * (axis ? 0.25f / 9.0f : -0.25f / 16.0f) /
			length : 0.0f;

		set4(constants[1 + axis], row[0] * shift, row[1] * shift, row[2] * shift,
			(corner[axis] + half[axis] + PIXEL_CENTER - camo->corner[axis]) * camo->scale[axis]);
	}
	set4(constants[3], camo->scale[0], camo->scale[1], 0.0f, 1.0f / 0.5f);
	set4(constants[4], 1.0f, 1.0f, 1.0f, camo->amount);
	set4(constants[5], eye[0], eye[1], eye[2], 0.0f);
	xr_state_constants(XR_MESH_CONSTANT_SHADE + 1, &constants[0][0], CAMO_CONSTANTS);
	if (meshes.nodes_loaded && meshes.table_writes == before && meshes.node_count <= XR_MESH_SHADE_NODE_MAXIMUM)
		meshes.table_writes = xr_state_node_table_writes();
	if (mesh->kind == XR_MESH_SKINNED)
		xr_state_overlay_program(program_mesh_skinned_camo, sizeof(program_mesh_skinned_camo) / sizeof(program_mesh_skinned_camo[0]));
	else
		xr_state_overlay_program(program_mesh_camo, sizeof(program_mesh_camo) / sizeof(program_mesh_camo[0]));
	xr_state_texture(0, camo->picture, XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	xr_state_combine(XR_COMBINE_MODULATE, 1);
	/* (the picture has its fog already) */
	xr_state_fog(XR_FOG_NONE, 0);
}

/* A shaded part's polish, over it: what it mirrors by the way it faces, and the highlight of the light it stands in. The
Xbox 360's terms (cook_torrance and the like): the cube map times env_tint_color, the contribution and the specular colour,
and the light's lobe, whose width is the roughness; here in the display's terms, added. */
static void object_gloss_pass(const struct xr_mesh *mesh, const unsigned long *base_formats, const unsigned long *base_offsets,
	int fogged)
{
	/* stage 0: R0 = T1 (the mirror) * V0, R1 = T2's alpha (the lobe) * V0's alpha, R0's alpha = T0's alpha a by 2a - a^2
	(near its square root: the mask is meant for linear light); 1: R1 = R1 * C0 (the light); 2: R0 = (R0 + R1) * R0's alpha
	(or one), a visor's twice over */
	unsigned long stages[3][4] =
	{
		{ 0x09041A14UL, 0x18301838UL, 0x000000CDUL, 0x00000C00UL },
		{ 0x0D010000UL, 0x00000000UL, 0x000000D0UL, 0x00000000UL },
		{ 0x0C200D20UL, 0x30300000UL, 0x00000C00UL, 0x000000C0UL },
	};
	struct xr_texture *mirror = surroundings_texture(!mesh->shine_visor), *lobe = falloff_texture();
	const float *eye = xr_view_eye(), *way = mesh->shine_way;
	const float wide = 0.25f / (mesh->shine_rough > 0.05f ? mesh->shine_rough : 0.05f);
	const unsigned long before = xr_state_node_table_writes();
	float constants[8][4], across[3], other[3], length;
	unsigned long light = 0xFF000000UL;
	int i;

	if (!mirror || !lobe)
		return;
	/* two axes across the light's way */
	if (way[2] > 0.8f || way[2] < -0.8f)
		across[0] = 0.0f, across[1] = way[2], across[2] = -way[1];
	else
		across[0] = way[1], across[1] = -way[0], across[2] = 0.0f;
	length = across[0] * across[0] + across[1] * across[1] + across[2] * across[2];
	length = length > 1.0e-6f ? 1.0f / xr_sqrtf(length) : 0.0f;
	for (i = 0; i < 3; i++)
		across[i] *= length;
	other[0] = way[1] * across[2] - way[2] * across[1];
	other[1] = way[2] * across[0] - way[0] * across[2];
	other[2] = way[0] * across[1] - way[1] * across[0];
	set4(constants[0], -eye[0], -eye[1], -eye[2], 0.0f);
	set4(constants[1], 2.0f, -1.0f, 1.0f, 0.0f);
	set4(constants[2], 1.0f, -1.0f, 1.0f, 0.0f);
	set4(constants[3], mesh->shine_mirror[0][0], mesh->shine_mirror[0][1], mesh->shine_mirror[0][2], 0.0f);
	set4(constants[4], mesh->shine_mirror[1][0] - mesh->shine_mirror[0][0], mesh->shine_mirror[1][1] - mesh->shine_mirror[0][1],
		mesh->shine_mirror[1][2] - mesh->shine_mirror[0][2], 0.0f);
	set4(constants[5], wide * across[0], wide * across[1], wide * across[2], 1.02f);
	set4(constants[6], wide * other[0], wide * other[1], wide * other[2], 0.5f);
	set4(constants[7], way[0], way[1], way[2], 0.0f);
	xr_state_constants(XR_MESH_CONSTANT_SHADE, &constants[0][0], 8);
	if (meshes.nodes_loaded && meshes.table_writes == before && meshes.node_count <= XR_MESH_SHADE_NODE_MAXIMUM)
		meshes.table_writes = xr_state_node_table_writes();
	if (mesh->kind == XR_MESH_SKINNED)
		xr_state_overlay_program(program_mesh_skinned_gloss, sizeof(program_mesh_skinned_gloss) / sizeof(program_mesh_skinned_gloss[0]));
	else
		xr_state_overlay_program(program_mesh_object_gloss, sizeof(program_mesh_object_gloss) / sizeof(program_mesh_object_gloss[0]));
	xr_state_depth(XR_DEPTH_READ);
	xr_state_alpha_test(-1);
	xr_state_blend(XR_BLEND_ADDITIVE);
	xr_state_stage_modes_hold();
	xr_state_texture(0, mesh->texture, mesh->filter, mesh->address_u, mesh->address_v);
	xr_state_texture(1, mirror, XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	xr_state_texture(2, lobe, XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	xr_state_texture(3, NULL, 0, 0, 0);
	/* (stage 0 and 2 projective, 1 a cube map) */
	xr_state_stage_modes((mesh->texture ? 0x01UL : 0UL) | (0x03UL << 5) | (0x01UL << 10), 0UL, 0UL);
	/* (a visor mirrors all over, whatever its map says of it) */
	if (mesh->shine_mask && mesh->texture && !mesh->shine_visor)
		stages[2][0] = 0x0C1C0D1CUL;
	xr_state_combiners(0xA30UL + (mesh->shine_mask && mesh->texture && !mesh->shine_visor ? 1UL : 0UL), 3, (const unsigned long (*)[4])stages,
		0x0000000CUL, 0x00001C80UL);
	for (i = 0; i < 3; i++)
	{
		const float value = mesh->shine_light[i];

		light |= (unsigned long)((value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value) * 255.0f + 0.5f) << (16 - 8 * i);
	}
	xr_state_combiner_factors(light, 0UL);
	xr_state_fog(fogged ? XR_FOG_VERTEX_BLACK : XR_FOG_NONE, 0);
	passes_flush();
	xr_state_vertex_arrays(base_formats, base_offsets);
	push_triangles(mesh);
	xr_state_stage_modes_release();
	passes.object_gloss_draws++;
}

/* the part's ball in the world */
static void part_ball(const struct xr_mesh *mesh, const struct part_range *range, float centre[3], float *radius)
{
	float largest = 0.0f;
	int row;

	memcpy(centre, range->centre, 3 * sizeof(float));
	*radius = range->radius;
	if (mesh->kind == XR_MESH_WORLD || !mesh->nodes)
		return;
	for (row = 0; row < 3; row++)
	{
		const float *m = mesh->nodes + row * 4;
		const float square = m[0] * m[0] + m[1] * m[1] + m[2] * m[2];

		centre[row] = m[0] * range->centre[0] + m[1] * range->centre[1] + m[2] * range->centre[2] + m[3];
		largest = square > largest ? square : largest;
	}
	*radius *= xr_sqrtf(largest);
}

int xr_mesh_part_ball(const struct xr_mesh *mesh, float centre[3], float *radius)
{
	const struct part_range *range;
	struct xr_mesh here;

	/* (the campaign on 64 MB: from the copies its draw reads; 0 while they are on their way from the hard disk) */
	if (xr_view_cache_on())
	{
		if (!view_mesh(mesh, &here))
			return 0;
		mesh = &here;
	}
	range = mesh->kind == XR_MESH_SKINNED ? NULL : part_range_of(mesh);
	if (!range)
		return 0;
	part_ball(mesh, range, centre, radius);
	return 1;
}

/* The triangles of a part of the level that a light's box touches, so that a light redraws its corner of a room and not
all of it: 1 when they are in lamp_list, 0 when there are none, -1: draw the part as it is (an instance, whose corners
are not in the world's space, or more than the list holds). */
#define LAMP_LIST 6144
#define LAMP_CODES 8192
static unsigned short lamp_list[LAMP_LIST];
static unsigned char lamp_codes[LAMP_CODES];

static int lamp_triangles(const struct xr_mesh *mesh, const struct part_range *range, const struct xr_lamp *lamp,
	unsigned long *count)
{
	const float far = 2.0f * lamp->reach;
	const float low_x = lamp->position[0] - far, high_x = lamp->position[0] + far;
	const float low_y = lamp->position[1] - far, high_y = lamp->position[1] + far;
	const float low_z = lamp->position[2] - far, high_z = lamp->position[2] + far;
	const unsigned char *vertex = part_vertex(mesh, range->first);
	const unsigned short *indices = mesh->indices;
	unsigned long index, out = 0;
	int odd = 0;

	if (mesh->kind != XR_MESH_WORLD || range->count > LAMP_CODES)
		return -1;
	for (index = 0; index < range->count; index++, vertex += mesh->vertex_stride)
	{
		const float *p = (const float *)vertex;

		lamp_codes[index] = (unsigned char)((p[0] < low_x) | (p[0] > high_x) << 1 | (p[1] < low_y) << 2 |
			(p[1] > high_y) << 3 | (p[2] < low_z) << 4 | (p[2] > high_z) << 5);
	}
	for (index = 0; index + 2 < mesh->index_count; index += mesh->primitive == XR_TRIANGLE_STRIP ? 1 : 3)
	{
		const unsigned long a = indices[index], b = indices[index + 1], c = indices[index + 2];
		int flip = 0;

		/* (every second triangle of a strip is wound the other way) */
		if (mesh->primitive == XR_TRIANGLE_STRIP)
		{
			if (a == 0xFFFFUL)
			{
				odd = 0;
				continue;
			}
			flip = odd;
			odd ^= 1;
		}
		if (a == b || b == c || a == c || a - range->first >= range->count || b - range->first >= range->count ||
			c - range->first >= range->count)
			continue;
		if (lamp_codes[a - range->first] & lamp_codes[b - range->first] & lamp_codes[c - range->first])
			continue;
		if (out + 3 > LAMP_LIST)
			return -1;
		lamp_list[out + 0] = (unsigned short)(flip ? b : a);
		lamp_list[out + 1] = (unsigned short)(flip ? a : b);
		lamp_list[out + 2] = (unsigned short)c;
		out += 3;
	}
	*count = out;
	return out != 0;
}

/* the dynamic lights that reach the part, each added over it */
static void lamp_passes(const struct xr_mesh *mesh, const unsigned long *base_formats, const unsigned long *base_offsets)
{
	/* stage 0: R0 = T0 * V0, its alpha T1's * T2's (the falling off); stage 1: R0 = 2 * R0 * R0's alpha, the alpha
	T0's (a cut-out surface keeps its holes) */
	static const unsigned long stages[2][4] =
	{
		{ 0x08040000UL, 0x191A0000UL, 0x000000C0UL, 0x000000C0UL },
		{ 0x0C1C0000UL, 0x18300000UL, 0x000100C0UL, 0x000000C0UL },
	};
	const struct part_range *range = part_range_of(mesh);
	const struct xr_texture *texture = mesh->tint_texture && mesh->light_texture ? mesh->tint_texture : mesh->texture;
	struct xr_texture *falloff;
	float centre[3], radius;
	unsigned long normals_at = 0;
	int index, begun = 0, drawn = 0;
	/* (build 110: 3) a large thing in a cutscene: whichever of its lamps reach it, four at most */
	const int count = mesh->lamps == 3 ? xr_lamp_count : xr_lamp_level_count;

	if (!range || !texture)
		return;
	part_ball(mesh, range, centre, &radius);
	for (index = 0; index < count && drawn < 4; index++)
	{
		const struct xr_lamp *lamp = &xr_lamps[index];
		const float x = lamp->position[0] - centre[0], y = lamp->position[1] - centre[1], z = lamp->position[2] - centre[2];
		const float apart = radius + 2.0f * lamp->reach;
		float constants[5][4];
		unsigned long listed = 0;
		int which;

		if (x * x + y * y + z * z >= apart * apart)
			continue;
		which = lamp_triangles(mesh, range, lamp, &listed);
		if (!which)
			continue;
		drawn++;
		if (!begun)
		{
			unsigned long formats[XR_SLOT_COUNT], offsets[XR_SLOT_COUNT];

			falloff = falloff_texture();
			if (!falloff)
				return;
			normals_at = part_normals(mesh, range);
			begun = 1;
			xr_state_overlay_program(program_mesh_lamp, sizeof(program_mesh_lamp) / sizeof(program_mesh_lamp[0]));
			xr_state_depth(XR_DEPTH_READ);
			xr_state_alpha_test(mesh->alpha_test);
			xr_state_blend(XR_BLEND_ADDITIVE);
			if (texture != mesh->texture)
			{
				/* (a terrain's colour map lies once over the vertex's own coordinate) */
				float whole[2][4];

				set4(whole[0], 1.0f, 1.0f, 0.0f, 0.0f);
				set4(whole[1], 0.0f, 0.0f, 0.0f, 1.0f);
				xr_state_constants(XR_MESH_CONSTANT_TEXCOORD_SCALE, &whole[0][0], 2);
				xr_state_texture(0, texture, XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
			}
			else
				xr_state_texture(0, texture, mesh->filter, mesh->address_u, mesh->address_v);
			xr_state_texture(1, falloff, XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
			xr_state_texture(2, falloff, XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
			xr_state_texture(3, NULL, 0, 0, 0);
			xr_state_combiners(0xA10UL, 2, stages, 0x0000000CUL, 0x00001C80UL);
			xr_state_fog(XR_FOG_NONE, 0);
			memcpy(formats, base_formats, sizeof(formats));
			memcpy(offsets, base_offsets, sizeof(offsets));
			formats[XR_SLOT_TEXCOORD1] = XR_SLOT_DISABLED;
			offsets[XR_SLOT_TEXCOORD1] = 0;
			formats[XR_SLOT_DIFFUSE] = XR_SLOT_DISABLED;
			offsets[XR_SLOT_DIFFUSE] = 0;
			if (normals_at)
			{
				formats[XR_SLOT_TEXCOORD2] = XR_SLOT_BYTES(4, 4);
				offsets[XR_SLOT_TEXCOORD2] = normals_at;
			}
			passes_flush();
			xr_state_vertex_arrays(formats, offsets);
		}
		set4(constants[0], -lamp->position[0], -lamp->position[1], -lamp->position[2], 1.0f);
		set4(constants[1], 0.25f / lamp->reach, 0.0f, 0.0f, 0.5f);
		set4(constants[2], 2.0f, -1.0f, 0.0f, 1.0f);
		/* (what faces away takes nothing; without normals every surface takes most of it) */
		if (normals_at)
			set4(constants[3], 2.2f / lamp->reach, 0.45f, 0.0f, 0.0f);
		else
			set4(constants[3], 0.0f, 0.7f, 0.0f, 0.0f);
		{
			const int own = mesh->share[1] > 0.0f;

			set4(constants[4], lamp->color[0] * (own ? mesh->share[0] : 1.0f), lamp->color[1] * (own ? mesh->share[1] : 1.0f),
				lamp->color[2] * (own ? mesh->share[2] : 1.0f), 0.0f);
		}
		xr_state_constants(XR_MESH_CONSTANT_DETAIL_SCALE, &constants[0][0], 5);
		if (which > 0)
			push_indices(XR_TRIANGLES, lamp_list, listed);
		else
			push_triangles(mesh);
		passes.lamp_draws++;
		passes.lamp_indices += which > 0 ? listed : mesh->index_count;
	}
	if (begun)
	{
		xr_state_texture(1, NULL, 0, 0, 0);
		xr_state_texture(2, NULL, 0, 0, 0);
	}
}
