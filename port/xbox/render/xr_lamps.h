/*
XR_LAMPS.H

The game's dynamic lights, a muzzle flash, an explosion or plasma, with shadows: whenever the stencil shadows are on
(HALO3_XBOX_SHADOWS), over the baked light as over the realtime one (xr_sun.h). While the view's opaque parts are drawn,
those that one of the lights reaches are written down (sun_note). After the objects' shadows, for each light: the stencil's
count is cleared, what stands near it is drawn out away from it into volumes (the objects, the player's own body and weapon,
and the level's triangles that face away from it), and the parts are drawn again, adding it where nothing was counted.
Included by xr_mesh.c after xr_shadows.h.
*/

#define LAMP_LEVEL_TRIANGLES 1200UL      /* of one part of the level, at most, that cast one light's shadows */

static int lamp_told;                    /* (HALO3_XBOX_LAMP_DEBUG) lines of what each part did, once */
#define LAMP_TELL(...) do { if (lamp_told > 0 && lamp_told < 120) { lamp_told++; xr_log(__VA_ARGS__); } } while (0)
#define LAMP_C(x) (long)((x) * 100.0f)

static float lamp_apart(const struct xr_lamp *lamp, const float *place)
{
	const float x = lamp->position[0] - place[0], y = lamp->position[1] - place[1], z = lamp->position[2] - place[2];

	return x * x + y * y + z * z;
}

static int lamp_debug_on(void)
{
	static int setting = -1;

	if (setting < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_LAMP_DEBUG");

		setting = text && text[0] >= '1' && text[0] <= '4' ? text[0] - '0' : 0;
	}
	return setting;
}

/* The game puts the flash of the player's own weapon at the weapon in the third-person body's hands, which may point
elsewhere than the one the player sees: to that one's muzzle, ahead of the eye. projection: the view's, whose last row is
the way it looks. */
static void lamp_place_own(const float *projection)
{
	const float *eye = xr_view_eye();
	int index, axis;

	for (index = 0; index < xr_lamp_level_count; index++)
	{
		struct xr_lamp *lamp = &xr_lamps[index];
		const float across = xr_sqrtf(projection[0] * projection[0] + projection[1] * projection[1] + projection[2] * projection[2]);
		const float up = xr_sqrtf(projection[4] * projection[4] + projection[5] * projection[5] + projection[6] * projection[6]);

		if (lamp_apart(lamp, eye) > 0.6f * 0.6f || !(across > 0.0f) || !(up > 0.0f))
			continue;
		for (axis = 0; axis < 3; axis++)
			lamp->position[axis] = eye[axis] + 0.42f * projection[12 + axis] + 0.07f * projection[axis] / across -
				0.05f * projection[4 + axis] / up;
		{
			static int told;

			if (!told && lamp_debug_on())
			{
				told = lamp_told = 1;
				LAMP_TELL("lamp: eye %ld %ld %ld looks %ld %ld %ld; put at %ld %ld %ld", LAMP_C(eye[0]), LAMP_C(eye[1]), LAMP_C(eye[2]),
					LAMP_C(projection[12]), LAMP_C(projection[13]), LAMP_C(projection[14]), LAMP_C(lamp->position[0]),
					LAMP_C(lamp->position[1]), LAMP_C(lamp->position[2]));
			}
		}
	}
}

/* (xr_game.c, before it is drawn) an object that the lights are added to afterwards, with their shadows; 0: it takes them as
a part of its own light, as without shadows */
int xr_lamp_takes(const struct xr_mesh *mesh)
{
	return xr_lamp_shadows && xr_shadow_marking && sun.note_count < SUN_NOTES && mesh->texture && !mesh->texture->linear &&
		(mesh->kind != XR_MESH_SKINNED || (mesh->node_count && mesh->node_count <= XR_MESH_SHADE_NODE_MAXIMUM &&
		shadows.node_rows + mesh->node_count * 3UL <= SHADOW_NODE_ROWS));
}

/* an opaque part that was just drawn (after xr_shadows_note, whose nodes a skinned one's may be); 0: there is no place for
it, and its lights are to be added without shadows */
static int sun_note_part(const struct xr_mesh *mesh)
{
	struct sun_note *note;
	float centre[3], radius;
	int index, view;

	if (!sun.notes || !mesh->texture || mesh->texture->linear || mesh->node_first)
	{
		LAMP_TELL("lamp: part kind %d lit %d of %lu indices: no texture for it (linear %d, first node %d)", mesh->kind, mesh->lamps,
			mesh->index_count, mesh->texture ? mesh->texture->linear : -1, (int)mesh->node_first);
		return 0;
	}
	if (mesh->lamps == 2)
	{
		if (!mesh->nodes || !mesh->node_count)
			return 0;
		/* (a person or a vehicle about its first node; the first-person parts stand about the eye) */
		memcpy(centre, xr_view_eye(), sizeof(centre));
		if (!mesh->own)
		{
			centre[0] = mesh->nodes[3];
			centre[1] = mesh->nodes[7];
			centre[2] = mesh->nodes[11];
		}
		radius = mesh->own ? 1.0f : 2.0f;
	}
	else
	{
		const struct part_range *range = part_range_of(mesh);

		if (!range)
		{
			LAMP_TELL("lamp: part kind %d of %lu indices: no range", mesh->kind, mesh->index_count);
			return 0;
		}
		part_ball(mesh, range, centre, &radius);
	}
	for (index = 0; index < xr_lamp_level_count; index++)
	{
		const float apart = radius + 2.0f * xr_lamps[index].reach;

		if (lamp_apart(&xr_lamps[index], centre) < apart * apart)
			break;
	}
	LAMP_TELL("lamp: part kind %d lit %d own %d of %lu indices about %ld %ld %ld radius %ld: %s", mesh->kind, mesh->lamps, mesh->own,
		mesh->index_count, LAMP_C(centre[0]), LAMP_C(centre[1]), LAMP_C(centre[2]), LAMP_C(radius),
		index == xr_lamp_level_count ? "too far" : "noted");
	if (index == xr_lamp_level_count)
		return 1;
	view = shadow_view_of(mesh);
	if (view < 0 || sun.note_count >= SUN_NOTES || (mesh->kind == XR_MESH_SKINNED && !shadow_nodes(mesh, mesh->node_count * 3UL)))
	{
		sun.notes_lost++;
		return 0;
	}
	note = &sun.notes[sun.note_count++];
	note->mesh = *mesh;
	note->view = view;
	note->radius = radius;
	note->row = mesh->kind == XR_MESH_SKINNED ? shadows.nodes_row : 0;
	memcpy(note->centre, centre, sizeof(centre));
	if (mesh->kind == XR_MESH_RIGID && mesh->nodes)
		memcpy(note->nodes, mesh->nodes, sizeof(note->nodes));
	return 1;
}

/* the volumes of a part of the level (in the world's own places) that a light meets: each triangle that faces away from it
drawn out by itself, as the parts have no list of what lies beside what */
static void lamp_level_volumes(const struct sun_note *note, const struct xr_lamp *lamp)
{
	const struct xr_mesh *mesh = &note->mesh;
	const struct part_range *range = part_range_of(mesh);
	unsigned short *out = shadows.room->indices;
	const float far = 2.1f * lamp->reach;
	unsigned long listed = 0, index, count = 0, m = 0, triangles = 0;
	float *ring = shadows.ring[shadows.frame & 1] + shadows.ring_used * 3;

	if (!range || lamp_triangles(mesh, range, lamp, &listed) <= 0)
		return;
	for (index = 0; index + 2 < listed && triangles < LAMP_LEVEL_TRIANGLES; index += 3)
	{
		static const unsigned char faces[24] = { 0, 2, 1, 3, 4, 5, 0, 1, 4, 0, 4, 3, 1, 2, 5, 1, 5, 4, 2, 0, 3, 2, 3, 5 };
		const float *corner[3];
		float ux, uy, uz, vx, vy, vz, nx, ny, nz, x, y, z, along;
		int k;

		for (k = 0; k < 3; k++)
			corner[k] = (const float *)part_vertex(mesh, lamp_list[index + k]);
		ux = corner[1][0] - corner[0][0], uy = corner[1][1] - corner[0][1], uz = corner[1][2] - corner[0][2];
		vx = corner[2][0] - corner[0][0], vy = corner[2][1] - corner[0][1], vz = corner[2][2] - corner[0][2];
		nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
		x = lamp->position[0] - corner[0][0], y = lamp->position[1] - corner[0][1], z = lamp->position[2] - corner[0][2];
		along = nx * x + ny * y + nz * z;
		if (!(along < 0.0f) || along * along <= 0.002f * (nx * nx + ny * ny + nz * nz) * (x * x + y * y + z * z))
			continue;
		if (shadows.ring_used + m + 6 > shadows.ring_vertices || m + 6 > 0xFFF0UL || count + 24 > SHADOW_PART_TRIANGLES * 6)
			break;
		for (k = 0; k < 3; k++)
		{
			float *near_at = ring + (m + (unsigned long)k) * 3, *far_at = near_at + 9;
			const float dx = corner[k][0] - lamp->position[0], dy = corner[k][1] - lamp->position[1];
			const float dz = corner[k][2] - lamp->position[2], length = xr_sqrtf(dx * dx + dy * dy + dz * dz) + 1.0e-4f;
			const float begin = 1.0f + 0.03f / length, end = (length + 0.1f > far ? length + 0.1f : far) / length;

			near_at[0] = lamp->position[0] + dx * begin, near_at[1] = lamp->position[1] + dy * begin;
			near_at[2] = lamp->position[2] + dz * begin;
			far_at[0] = lamp->position[0] + dx * end, far_at[1] = lamp->position[1] + dy * end;
			far_at[2] = lamp->position[2] + dz * end;
		}
		for (k = 0; k < 24; k++)
			out[count++] = (unsigned short)(m + faces[k]);
		m += 6;
		triangles++;
	}
	if (!count)
		return;
	sun.lamp_casters += triangles;
	shadows.ring_used += m;
	shadow_push_volume(ring, m, out, count, note->view, 0, 1);
}

/* a rigid piece of the level near a light: its volume as an object's */
static void lamp_piece_volume(const struct sun_note *note)
{
	const struct xr_mesh *mesh = &note->mesh;
	struct shadow_part part;

	if (mesh->index_count > 6000 || shadows.node_rows + 3 > SHADOW_NODE_ROWS || !mesh->nodes)
		return;
	memset(&part, 0, sizeof(part));
	part.kind = XR_MESH_RIGID;
	part.view = note->view;
	part.primitive = mesh->primitive;
	part.vertices = mesh->vertices;
	part.stride = mesh->vertex_stride;
	part.vertex_count = mesh->vertex_count;
	part.position_offset = mesh->position_offset;
	part.indices = mesh->indices;
	part.index_count = mesh->index_count;
	part.node_row = shadows.node_rows;
	part.node_count = 1;
	memcpy(shadows.room->nodes[shadows.node_rows], note->nodes, sizeof(note->nodes));
	memcpy(part.scale, mesh->position_scale, sizeof(part.scale));
	memcpy(part.shift, mesh->position_shift, sizeof(part.shift));
	shadow_draw_part(&part);
}

/* a noted part drawn again for one light */
static void lamp_add(const struct sun_note *note, int which, unsigned long serial)
{
	const struct xr_lamp *lamp = &xr_lamps[which];
	const float apart = note->radius + 2.0f * lamp->reach;
	const struct part_range *range;
	struct xr_mesh mesh;
	int channel;

	if (lamp_apart(lamp, note->centre) >= apart * apart)
		return;
	mesh = note->mesh;
	/* (the level's: the realtime light's file has them; else from the part's own triangles, as an object's) */
	if (mesh.lamps == 2)
		sun.lamp_normals = normals_for(&note->mesh);
	else if (xr_sun.on)
		sun.lamp_normals = sun_normals(&note->mesh);
	else
	{
		range = part_range_of(&note->mesh);
		sun.lamp_normals = range ? part_normals(&note->mesh, range) : 0;
	}
	if (mesh.kind == XR_MESH_WORLD)
	{
		unsigned long listed = 0;
		int listing;

		range = part_range_of(&note->mesh);
		listing = range ? lamp_triangles(&note->mesh, range, lamp, &listed) : 0;
		LAMP_TELL("lamp: %lu indices: %d, %lu listed", mesh.index_count, listing, listed);
		if (!listing)
			return;
		if (listing > 0)
		{
			mesh.indices = lamp_list;
			mesh.index_count = listed;
			mesh.primitive = XR_TRIANGLES;
		}
	}
	/* (a terrain's colour map lies once over the vertex's own coordinate) */
	if (mesh.tint_texture && mesh.light_texture)
	{
		mesh.texture = mesh.tint_texture;
		mesh.texture_scale[0] = mesh.texture_scale[1] = 1.0f;
		mesh.texture_shift[0] = mesh.texture_shift[1] = 0.0f;
		mesh.filter = XR_FILTER_LINEAR;
		mesh.address_u = mesh.address_v = XR_ADDRESS_CLAMP;
	}
	for (channel = 0; channel < 3; channel++)
		sun.lamp_tint[channel] = mesh.change_texture ? mesh.change_colors[0][channel] : 1.0f;
	if (mesh.kind == XR_MESH_RIGID && mesh.nodes)
		mesh.nodes = &note->nodes[0][0];
	else if (mesh.kind == XR_MESH_SKINNED)
		mesh.nodes = &shadows.room->nodes[note->row][0];
	mesh.nodes_serial = serial;
	mesh.view_projection = shadows.views[note->view].projection;
	mesh.lamp = which + 1;
	mesh.blend = XR_BLEND_ADDITIVE;
	mesh.depth = XR_DEPTH_READ;
	mesh.combine = XR_COMBINE_MODULATE;
	mesh.light_texture = mesh.tint_texture = mesh.terrain_weights = mesh.change_texture = mesh.alpha_texture = NULL;
	mesh.detail_texture = mesh.detail2_texture = NULL;
	mesh.vertex_colors = NULL;
	mesh.sheen[0] = mesh.sheen[1] = mesh.sheen[2] = 0.0f;
	mesh.terrain_layer_count = 0;
	mesh.shade = mesh.fog = mesh.gloss_set = mesh.lamps = mesh.caster = mesh.sunlit = 0;
	xr_state_stencil(XR_STENCIL_WHERE_NOT_COUNTED);
	channel = xr_mesh_draw(&mesh);
	LAMP_TELL("lamp: drawn %d (kind %d, %lu indices, normals %d, cull %d, depth reversed %d, alpha %d)", channel, mesh.kind,
		mesh.index_count, sun.lamp_normals != 0, mesh.cull, mesh.reversed_depth, (int)mesh.alpha_test);
	sun.lamp_parts += (unsigned long)channel;
}

/* (build 110) a cutscene's small lamps over a part of a person or of a skinned thing that was just drawn (xr_game.c,
lamps_close): each pixel by pixel, three at most */
static void lamp_close_passes(const struct xr_mesh *mesh)
{
	const struct xr_mesh *const whole = mesh->whole ? mesh->whole : mesh;
	const float around = mesh->lamp_close > 7.0f ? 2.5f : 0.6f;
	int index, drawn = 0, channel;

	if (!mesh->texture || mesh->texture->linear || !mesh->nodes || !mesh->node_count ||
		mesh->blend != XR_BLEND_OPAQUE || mesh->depth == XR_DEPTH_OFF ||
		(mesh->kind == XR_MESH_SKINNED && mesh->node_count > XR_MESH_SHADE_NODE_MAXIMUM))
		return;
	for (index = 0; index < xr_lamp_count && drawn < 3; index++)
	{
		const struct xr_lamp *lamp = &xr_lamps[index];
		const float near = 3.2f * lamp->reach + around;
		struct xr_mesh part;
		unsigned long node;

		if (lamp->record[13] != 0.0f || lamp->record[16] >= mesh->lamp_close)
			continue;
		for (node = 0; node < mesh->node_count; node++)
		{
			const float place[3] = { mesh->nodes[12 * node + 3], mesh->nodes[12 * node + 7], mesh->nodes[12 * node + 11] };

			if (lamp_apart(lamp, place) < near * near)
				break;
		}
		if (node == mesh->node_count)
			continue;
		part = *mesh;
		if (!drawn++)
			sun.lamp_normals = normals_for(whole);
		for (channel = 0; channel < 3; channel++)
			sun.lamp_tint[channel] = part.change_texture ? part.change_colors[0][channel] : 1.0f;
		part.lamp = index + 1;
		part.lamp_close = 0.0f;
		part.blend = XR_BLEND_ADDITIVE;
		part.depth = XR_DEPTH_READ;
		part.combine = XR_COMBINE_MODULATE;
		part.light_texture = part.tint_texture = part.terrain_weights = part.change_texture = part.alpha_texture = NULL;
		part.detail_texture = part.detail2_texture = NULL;
		part.vertex_colors = NULL;
		part.sheen[0] = part.sheen[1] = part.sheen[2] = 0.0f;
		part.terrain_layer_count = 0;
		part.shade = part.fog = part.gloss_set = part.shine_set = part.lamps = part.caster = part.sunlit = 0;
		sun.lamp_wide = 1.6f;
		channel = xr_mesh_draw(&part);
		sun.lamp_wide = 0.0f;
		{
			static int told;

			if (lamp_debug_on() && told < 200)
			{
				told++;
				xr_log("lamp: a small one (%d) over a part of %lu indices, %lu nodes: %d, normals %d, shaded %d", index, part.index_count,
					part.node_count, channel, sun.lamp_normals != 0, mesh->shade);
			}
		}
	}
	if (drawn)
	{
		xr_state_texture(1, NULL, 0, 0, 0);
		xr_state_texture(2, NULL, 0, 0, 0);
	}
}

/* (HALO3_XBOX_LAMP_DEBUG=1) forty frames each: as they are, without shadows, what the stencil counted; 2, 3: the last two;
4: as they are, with each caster of one frame in 200 in the log */
static int lamp_debug_step(void)
{
	static unsigned long frames;

	return lamp_debug_on() == 1 ? (int)(frames++ / 40 % 3) : lamp_debug_on() ? lamp_debug_on() - 1 : 0;
}

/* the view's dynamic lights, over the picture the sun's shadows are already on. parts: how many of shadows.parts there are */
void xr_sun_lamps(void)
{
	static unsigned long serial, logged, used[3], without;
	const unsigned long parts = sun.shadow_parts;
	const struct xr_viewport *viewport = xr_viewport();
	struct xr_2d_state state;
	unsigned long index;
	int which, step;

	sun.shadow_parts = 0;
	if (!xr_lamp_shadows || !sun.note_count || !xr_in_frame() || xr_scissor_empty())
	{
		sun.note_count = 0;
		return;
	}
	serial++;
	step = lamp_debug_step();
	if (lamp_debug_on() == 4 && serial % 200 == 60)
		lamp_told = 1;
	for (which = 0; which < xr_lamp_level_count; which++)
	{
		const struct xr_lamp *lamp = &xr_lamps[which];
		const unsigned long rows = shadows.node_rows;

		xr_2d_state_default(&state);
		state.blend = XR_BLEND_OPAQUE;
		xr_state_stencil(XR_STENCIL_CLEAR_COUNT);
		xr_2d_rectangle(&state, (float)viewport->left, (float)viewport->top, (float)viewport->right, (float)viewport->bottom,
			0.0f, 0.0f, 0.0f, 0.0f, 0xFFFFFFFFUL);
		shadow_lamp = lamp;
		/* (the walls first: where the frame's room for volumes runs out, by a base's vehicles, some object goes without) */
		used[0] = shadows.ring_used;
		for (index = 0; index < sun.note_count && step != 1; index++)
		{
			const struct sun_note *note = &sun.notes[index];
			const float apart = note->radius + 2.0f * lamp->reach;

			/* (leaves and grills cast none: their triangles are far larger than what is seen of them) */
			if (note->mesh.lamps != 1 || note->mesh.alpha_test >= 0 || lamp_apart(lamp, note->centre) >= apart * apart)
				continue;
			if (note->mesh.kind == XR_MESH_WORLD)
				lamp_level_volumes(note, lamp);
			else
				lamp_piece_volume(note);
		}
		used[1] = shadows.ring_used;
		for (index = 0; index < parts && step != 1; index++)
		{
			const struct shadow_part *part = &shadows.parts[index];
			const float (*row)[4] = (const float (*)[4])shadows.room->nodes[part->node_row];
			const float place[3] = { row[0][3], row[1][3], row[2][3] };
			const float apart = 2.0f * lamp->reach + 1.5f;

			if (part->own || lamp_apart(lamp, place) < apart * apart)
			{
				if (!part->own && lamp_told > 0)
				{
					const struct shadow_table *table = shadow_table_of(part);

					LAMP_TELL("caster %lu: hidden %d, %lu away, %lu indices of %lu vertices, kind %d, primitive %d, %d nodes, row %lu: table %d, "
						"%d vertices, %d triangles, pool %lu of %lu", index, (int)part->hidden, (unsigned long)(100.0f * lamp_apart(lamp, place)),
						(unsigned long)part->index_count, (unsigned long)part->vertex_count, (int)part->kind, (int)part->primitive,
						(int)part->node_count, (unsigned long)part->node_row, table != NULL, table ? (int)table->vertex_count : 0,
						table ? (int)table->triangle_count : 0, (unsigned long)shadows.pool_used, (unsigned long)shadows.pool_shorts);
				}
				if (!shadow_draw_part(part))
				{
					LAMP_TELL("caster %lu: no room", index);
					without++;
				}
			}
		}
		used[2] = shadows.ring_used;
		shadow_lamp = NULL;
		if (step == 2)
		{
			sun_debug_show(1);
			break;
		}
		for (index = 0; index < sun.note_count; index++)
			lamp_add(&sun.notes[index], which, 0x90000000UL | serial);
		shadows.node_rows = rows;
		sun.lamps_drawn++;
	}
	xr_state_stencil(XR_STENCIL_OFF);
	xr_state_texture(1, NULL, 0, 0, 0);
	xr_state_texture(2, NULL, 0, 0, 0);
	if (logged < 6)
	{
		logged++;
		xr_log("lights: %d with shadows over %lu parts (%lu lost): %lu draws; shadows of %lu parts of objects and %lu of the "
			"level's triangles; room for volumes: %lu used before them, %lu with the level's, %lu with the objects', of %lu; %lu went "
			"without", xr_lamp_level_count, sun.note_count, sun.notes_lost, sun.lamp_parts, parts, sun.lamp_casters, used[0], used[1],
			used[2], shadows.ring_vertices, without);
		sun.lamp_parts = sun.lamp_casters = sun.notes_lost = without = 0;
	}
	sun.note_count = 0;
	lamp_told = lamp_told > 0 ? 200 : 0;
}
