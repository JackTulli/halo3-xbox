/*
XR_CAMO.H

(build 111; from JeBobs' pull request 2) Active camouflage. The Xbox 360 copied the view's picture once, at the first
cloaked thing it drew, and drew each as that copy, shifted by the way its surfaces face
(c_object_renderer::render_active_camo_object_context). So here, into a texture of the cache, which takes the room back
once nothing is cloaked: the screen's size where the cache has that free, half its sides or less where not. A smaller one
takes the part of the view the cloaked things cover, in the screen's own pixels as far as that fits. The player's own
arms come last, in a pass of their own: while they are cloaked the view's first copy is of all of it, and they take that
one (the texture the last draws read is not written again at once: the GPU's texture cache may still hold it). Before
this a cloaked thing was not drawn at all. Included by xr_game.c.
*/

enum { CAMO_OBJECTS = 16 };
static struct
{
	struct xr_texture *picture;
	struct xr_camo setup;
	float spheres[CAMO_OBJECTS][4];
	int objects;                       /* since the last copy; more than CAMO_OBJECTS: the whole view */
	unsigned long first_person;        /* the last frame the player's own arms were cloaked in (from 1) */
	unsigned long whole;               /* the last frame all of a view was copied in, and that view's corner */
	unsigned long refused;             /* the frame the cache had no room in (from 1) */
	long whole_left, whole_top;
} camo;

void xr_game_camo_object(const float sphere[4], int first_person)
{
	if (first_person)
		camo.first_person = xr_frame_count() + 1;
	if (first_person || !(sphere[3] > 0.0f))
		camo.objects = CAMO_OBJECTS;
	if (camo.objects < CAMO_OBJECTS)
		memcpy(camo.spheres[camo.objects], sphere, sizeof(camo.spheres[0]));
	if (camo.objects <= CAMO_OBJECTS)
		camo.objects++;
}

static float camo_dot(const float *row, const float *point, float w)
{
	return row[0] * point[0] + row[1] * point[1] + row[2] * point[2] + row[3] * w;
}

/* the part of the window (one side of it, size pixels long) the cloaked things cover, with what their shift can reach */
static void camo_extent(const float *m, int axis, float size, float *low, float *high)
{
	const float *row = m + 4 * axis, *depth = m + 12;
	int index;

	*low = size;
	*high = 0.0f;
	for (index = 0; index < camo.objects; index++)
	{
		const float *sphere;
		float radius, reach, w, place, from, to, margin;

		if (camo.objects > CAMO_OBJECTS)
		{
			*low = 0.0f;
			*high = size;
			return;
		}
		sphere = camo.spheres[index];
		radius = sphere[3] * xr_sqrtf(camo_dot(depth, depth, 0.0f));
		reach = sphere[3] * xr_sqrtf(camo_dot(row, row, 0.0f));
		w = camo_dot(depth, sphere, 1.0f);
		place = camo_dot(row, sphere, 1.0f);
		if (w - radius < 0.5f)
		{
			*low = 0.0f;
			*high = size;
			return;
		}
		from = (place - reach) / (place < reach ? w - radius : w + radius);
		to = (place + reach) / (place + reach > 0.0f ? w - radius : w + radius);
		margin = 2.0f + size * (axis ? 0.25f / 9.0f : 0.25f / 16.0f) / (w - radius);
		if (axis)
		{
			const float over = from;

			from = -to;
			to = -over;
		}
		from = (0.5f + 0.5f * from) * size - margin;
		to = (0.5f + 0.5f * to) * size + margin;
		if (from < *low)
			*low = from;
		if (to > *high)
			*high = to;
	}
}

/* the copy's texture, made if there is none: 192 KB of the cache are left to its other textures, and the screen's own
size is taken only where that much is free */
static void camo_picture(void)
{
	const unsigned long width = xr_screen_width(), height = xr_screen_height(), total = xr_texture_cache_bytes();
	unsigned long used, count, evictions, divisor;

	if (camo.picture || (camo.refused && xr_frame_count() + 1 - camo.refused < 300))
		return;
	xr_texture_cache_usage(&used, &count, &evictions);
	for (divisor = 1; divisor <= 8 && !camo.picture; divisor++)
	{
		const unsigned long bytes = (width / divisor + 15) * (height / divisor) * 4;

		if (bytes + (divisor > 1 ? 192UL * 1024 : used) > total)
			continue;
		camo.picture = xr_texture_create_evictable(width / divisor, height / divisor, 1, XR_FORMAT_X8R8G8B8, &camo.picture);
	}
	if (camo.picture)
		xr_log("game: active camouflage: the picture behind it is copied to %lux%lu", xr_texture_width(camo.picture),
			xr_texture_height(camo.picture));
	else
	{
		camo.refused = xr_frame_count() + 1;
		xr_log("game: active camouflage: no room for a copy of the picture (%lu KB of %lu in use)", used / 1024, total / 1024);
	}
}

static void camo_copy(const float *view_projection)
{
	static struct xr_texture frame;
	const struct xr_viewport *viewport = xr_viewport();
	const long corner[2] = { viewport->left, viewport->top };
	const long size[2] = { viewport->right - viewport->left, viewport->bottom - viewport->top };
	struct xr_2d_state state;
	unsigned long width, height, pitch;
	long part[4];
	int axis;

	camo_picture();
	if (!camo.picture || !camo.picture->linear)
		return;
	if (camo.first_person && camo.first_person >= xr_frame_count())
		camo.objects = CAMO_OBJECTS + 1;
	if (camo.objects > CAMO_OBJECTS)
	{
		camo.whole = xr_frame_count() + 1;
		camo.whole_left = viewport->left;
		camo.whole_top = viewport->top;
	}
	for (axis = 0; axis < 2; axis++)
	{
		const long side = (long)(axis ? xr_texture_height(camo.picture) : xr_texture_width(camo.picture));
		float low, high;
		long length, start;

		camo_extent(view_projection, axis, (float)size[axis], &low, &high);
		if (low < 0.0f)
			low = 0.0f;
		if (high > (float)size[axis])
			high = (float)size[axis];
		if (high < low)
			high = low = 0.0f;
		/* (the whole texture is filled: past its edge it is clamped, as the Xbox 360's was past the window's) */
		length = (long)(high - low) + 1;
		if (length < side)
			length = side;
		if (length > size[axis])
			length = size[axis];
		start = (long)((low + high - (float)length) * 0.5f);
		if (start > size[axis] - length)
			start = size[axis] - length;
		if (start < 0)
			start = 0;
		part[axis] = corner[axis] + start;
		part[2 + axis] = part[axis] + length;
		camo.setup.corner[axis] = (float)part[axis];
		camo.setup.scale[axis] = (float)side / (float)length;
	}
	/* (as xr_screen.h copies the second camera's view) */
	xr_screen_size(&width, &height, &pitch);
	xr_texture_over(&frame, nx_gpu_back_buffer(), width, height, pitch);
	xr_state_render_target(camo.picture->physical, xr_texture_width(camo.picture), xr_texture_height(camo.picture),
		camo.picture->pitch);
	xr_2d_state_default(&state);
	state.texture = &frame;
	state.blend = XR_BLEND_OPAQUE;
	state.combine = XR_COMBINE_MODULATE;
	xr_2d_rectangle(&state, 0.0f, 0.0f, (float)xr_texture_width(camo.picture), (float)xr_texture_height(camo.picture),
		(float)part[0] / (float)width, (float)part[1] / (float)height, (float)part[2] / (float)width,
		(float)part[3] / (float)height, 0xFFFFFFFFUL);
	xr_state_render_target(0, 0, 0, 0);
	/* (the GPU writes it: its memory is the GPU's until this frame is done, as if it had been drawn with) */
	xr_texture_touch(camo.picture);
	game.camo_copies++;
}

/* a cloaked part: the mesh's vertices and transforms are set, nothing of its material */
static void draw_camo(const struct xr_game_mesh *source, struct xr_mesh *mesh)
{
	if (camo.objects)
	{
		if (!camo.picture || camo.whole != xr_frame_count() + 1 || camo.whole_left != xr_viewport()->left ||
			camo.whole_top != xr_viewport()->top)
			camo_copy(mesh->view_projection);
		camo.objects = 0;
	}
	if (!camo.picture)
		return;
	camo.setup.picture = camo.picture;
	camo.setup.amount = source->camo < 1.0f ? source->camo : 1.0f;
	mesh->camo = &camo.setup;
	mesh->alpha_test = -1;
	mesh->combine = XR_COMBINE_MODULATE;
	mesh->blend = XR_BLEND_ALPHA;
	mesh->cull = source->cull_mode == 2 ? XR_CULL_CLOCKWISE : source->cull_mode == 6 ? XR_CULL_COUNTERCLOCKWISE : XR_CULL_NONE;
	mesh->depth = !source->depth_test ? XR_DEPTH_OFF : source->depth_write ? XR_DEPTH_READ_WRITE : XR_DEPTH_READ;
	if (xr_mesh_draw(mesh))
	{
		game.frame_draws++;
		game.camo_draws++;
	}
	else
		mesh_skipped(MESH_SKIPPED_MEMORY, "a cloaked mesh whose vertices are not in memory the GPU can read, or of too many nodes",
			(long)mesh->node_count);
}
