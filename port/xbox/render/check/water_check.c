/*
WATER_CHECK.C

The memory of the water's meshes (xr_water.c, mesh_for): no two arrays overlap, a mesh of this frame or the last keeps
its own, and water that stays in view in every block never keeps a new piece out. Built and run by run.sh; not part of
the console build.
*/

unsigned long xbox_gpu_memory_top(void);
#include "../xr_water.c"

static unsigned long frame_now = 10;
static unsigned char blocks[ARENA_COUNT][ARENA_BYTES + 4096];
static int blocks_given;

unsigned long xr_frame_count(void) { return frame_now; }
void *nx_physical_alloc(unsigned long size, unsigned long address, unsigned long alignment, unsigned long protect)
{
	(void)size; (void)address; (void)alignment; (void)protect;
	return blocks[blocks_given++];
}
void nx_physical_free(void *address) { (void)address; }
unsigned long xr_physical_run(const void *base, unsigned long size) { (void)size; return (unsigned long)base; }
void xr_state_forget_fetched_vertices(void) { }
void xr_log(const char *format, ...) { (void)format; }
int xr_texture_cache_written;

#define FAIL(text) do { printf("water_check: %s (frame %lu)\n", text, frame_now); return 1; } while (0)

static unsigned short triangles[256][6];
static float water_vertices[256][2048 * 9];
static float positions[8][3];

static struct water_mesh *draw(int piece, long vertices, long count)
{
	static unsigned short numbers[4096 * 6];
	struct xr_game_water source;
	struct water_mesh *mesh;

	(void)numbers;
	memset(&source, 0, sizeof(source));
	source.triangles = count == 2 ? triangles[piece] : numbers;
	source.triangle_count = count;
	source.water_vertices = water_vertices[piece];
	source.water_vertex_count = vertices;
	source.vertices = positions;
	source.vertex_count = 8;
	source.vertex_stride = 12;
	mesh = mesh_for(&source);
	if (mesh)
		mesh->used_frame = frame_now;
	return mesh;
}

static int sound(void)
{
	unsigned long a, b;

	for (a = 0; a < water.mesh_count; a++)
	{
		const unsigned char *from = (const unsigned char *)water.meshes[a].vertices;
		const unsigned long bytes = water.meshes[a].water_vertex_count * 16UL;
		const struct water_mesh kept = water.meshes[a];

		if (kept.vertices_physical != (unsigned long)from)
			return 0;
		for (b = 0; b < water.mesh_count; b++)
		{
			const unsigned char *vertices = (const unsigned char *)water.meshes[b].vertices, *indices = (const unsigned char *)water.meshes[b].indices;

			if (b != a && from < vertices + water.meshes[b].water_vertex_count * 16UL && vertices < from + bytes)
				return 0;
			if (from < indices + water.meshes[b].triangle_count * 6UL && indices < from + bytes)
				return 0;
		}
	}
	return 1;
}

int main(void)
{
	unsigned long turn, index;
	int piece;

	/* four pieces, one a block, in view all the time; a new one of a third of a block in every frame beside them */
	for (piece = 0; piece < 4; piece++)
	{
		if (!draw(piece, 2048, 2) || !draw(4 + piece, 700, 2))
			FAIL("the first pieces found no room");
	}
	for (turn = 0; turn < 300; turn++)
	{
		frame_now++;
		for (piece = 0; piece < 4; piece++)
		{
			if (!draw(piece, 2048, 2))
				FAIL("a piece in view lost its memory");
		}
		if (!draw(8 + turn % 100, 300 + (long)(turn * 37 % 900), 2))
			FAIL("a new piece was kept out by old ones");
		if (!sound())
			FAIL("two arrays overlap");
	}
	/* any pieces in any order: those of this frame stay, and what is refused is refused for want of room alone */
	for (turn = 0; turn < 20000; turn++)
	{
		const unsigned long count = water.mesh_count;
		struct water_mesh kept[WATER_MESHES];
		struct water_mesh *mesh;

		if (rand() % 6 == 0)
			frame_now++;
		memcpy(kept, water.meshes, sizeof(kept));
		mesh = draw(rand() % 200, 3 + rand() % 2045, rand() % 3 ? 2 : 1 + rand() % 3000);
		if (!sound())
			FAIL("two arrays overlap");
		for (index = 0; index < count; index++)
		{
			unsigned long other;

			if (kept[index].used_frame + 2 <= frame_now)
				continue;
			for (other = 0; other < water.mesh_count && water.meshes[other].vertices != kept[index].vertices; other++)
				;
			if (other == water.mesh_count)
				FAIL("a piece in view lost its memory");
		}
		if (!mesh)
		{
			for (index = 0; index < water.mesh_count; index++)
			{
				if (water.meshes[index].used_frame + 2 <= frame_now)
					FAIL("a piece was refused with old ones left");
			}
		}
	}
	printf("water_check: ok\n");
	return 0;
}
