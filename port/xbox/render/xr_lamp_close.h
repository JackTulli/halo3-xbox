/*
XR_LAMP_CLOSE.H

(Build 110) A cutscene's small lamps over a person or a skinned thing, pixel by pixel: the cabin lights of a Pelican, the
flashes and screens beside a face. xr_game.c says which parts take them (struct xr_mesh, lamp_close); each lamp is the part
drawn once more, its light added. The 128 MB console's xr_lamps.h and xr_sun.h have the same beside the lamps' shadows and
the realtime light, which are not here. Included by xr_mesh.c.
*/

static const unsigned long program_mesh_skinned_lamp[] =
{
#include "programs/xr_mesh_skinned_lamp.inl"
};

static struct
{
	unsigned long normals;               /* physical: those of the part that a light is added to */
	float tint[3];                       /* the part's own colour, where its map leaves it out */
	float wide;                          /* a small lamp in a cabin: how much further it is seen (0: no more) */
} lamp_close;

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

/* a dynamic light's constants for a draw that adds it (programs/xr_mesh_lamp.vp and xr_mesh_skinned_lamp.vp: c[65] to
c[69]), its falling off in the second and third stage and its combiners, as lamp_passes has them */
static int lamp_state(const struct xr_mesh *mesh, int with_normals)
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
	set4(c[1], 0.25f / (lamp_close.wide > 0.0f ? lamp->reach * lamp_close.wide : lamp->reach), 0.0f, 0.0f, 0.5f);
	set4(c[2], 2.0f, -1.0f, 0.0f, 1.0f);
	/* (all of it from a tenth of the reach on, less the nearer the surface faces along it) */
	if (with_normals)
		set4(c[3], 2.2f / lamp->reach, mesh->own ? 0.25f : lamp_close.wide > 0.0f ? 0.18f : 0.0f, 0.0f, 0.0f);     /* (the gun, a cabin: what its flash sends back) */
	else
		set4(c[3], 0.0f, 0.5f, 0.0f, 0.0f);
	set4(c[4], lamp->color[0] * lamp_close.tint[0], lamp->color[1] * lamp_close.tint[1], lamp->color[2] * lamp_close.tint[2], 0.0f);
	xr_state_constants(XR_MESH_CONSTANT_DETAIL_SCALE, &c[0][0], 5);
	if (meshes.nodes_loaded && meshes.table_writes == before && meshes.node_count <= XR_MESH_SHADE_NODE_MAXIMUM)
		meshes.table_writes = xr_state_node_table_writes();
	xr_state_texture(1, falloff, XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	xr_state_texture(2, falloff, XR_FILTER_LINEAR, XR_ADDRESS_CLAMP, XR_ADDRESS_CLAMP);
	xr_state_texture(3, NULL, 0, 0, 0);
	xr_state_combiners(0xA10UL, 2, stages, 0x0000000CUL, 0x00001C80UL);
	return 1;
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
			lamp_close.normals = normals_for(whole);
		for (channel = 0; channel < 3; channel++)
			lamp_close.tint[channel] = part.change_texture ? part.change_colors[0][channel] : 1.0f;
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
		part.shade = part.fog = part.gloss_set = part.shine_set = part.lamps = part.caster = 0;
		lamp_close.wide = 1.6f;
		channel = xr_mesh_draw(&part);
		lamp_close.wide = 0.0f;
		{
			static int told;

			if (lamp_debug_on() && told < 200)
			{
				told++;
				xr_log("lamp: a small one (%d) over a part of %lu indices, %lu nodes: %d, normals %d, shaded %d", index, part.index_count,
					part.node_count, channel, lamp_close.normals != 0, mesh->shade);
			}
		}
	}
	if (drawn)
	{
		xr_state_texture(1, NULL, 0, 0, 0);
		xr_state_texture(2, NULL, 0, 0, 0);
	}
}
