/*
MESH_CHECK.C

A check of the mesh path on the build machine, without a GPU: the real
xr_mesh.c and xr_test.c are compiled for the host (with "long" made 32 bits,
as on the console), everything under them is stubbed here, and the vertex
program each cube is drawn with is run by a small interpreter of the NV2A's
instruction words over the vertices and constants the real code set. What the
program outputs for every vertex is compared with the same vertex worked out
directly from the mesh's description.

It proves the arithmetic (the constants' layout, the sign repair, the node
addressing, the screen and depth mapping, the indices that reach the push
buffer), not the hardware (how the NV2A fetches, rounds and clips).

Built and run by run.sh, inside the build image. Not part of the console build
(this folder is not compiled into it).
*/

#include <string.h>
#include <stdio.h>

#include "xr_internal.h"

double fabs(double value);
double floor(double value);

/* ---------- the push buffer, captured */

static unsigned long words[1 << 16];
unsigned long *nx_gpu_put = words;

unsigned long *nx_gpu_reserve(unsigned long dwords)
{
	(void)dwords;
	return nx_gpu_put;
}

void nx_gpu_end(unsigned long *end)
{
	nx_gpu_put = end;
}

/* ---------- memory the "GPU" reads: one arena, its offsets the physical addresses */

#define PHYSICAL_BASE 0x01000000UL
static unsigned char arena[16384];
static unsigned long arena_used;

void *nx_physical_alloc(unsigned long size, unsigned long physical_address, unsigned long alignment, unsigned long protect)
{
	void *memory = arena + arena_used;

	(void)physical_address;
	(void)alignment;
	(void)protect;
	arena_used += size;
	return memory;
}

unsigned long xr_physical_run(const void *memory, unsigned long bytes)
{
	(void)bytes;
	return PHYSICAL_BASE + (unsigned long)((const unsigned char *)memory - arena);
}

/* ---------- the core's state, recorded */

static float table[XR_CONSTANT_TABLE][4];
static int program;
static unsigned long formats[XR_SLOT_COUNT], offsets[XR_SLOT_COUNT];
static struct xr_viewport viewport = { 0, 0, 640, 480, 0.0f, 1.0f };
static unsigned long frame;
static int cull, depth;

int xr_in_frame(void) { return 1; }
int xr_scissor_empty(void) { return 0; }
const struct xr_viewport *xr_viewport(void) { return &viewport; }
float xr_depth_scale(void) { return 16777215.0f; }
unsigned long xr_frame_count(void) { return frame; }
unsigned long xr_screen_width(void) { return 640; }
unsigned long xr_screen_height(void) { return 480; }
void xr_frame_begin(void) {}
void xr_frame_end(void) {}
void xr_clear(unsigned long flags, unsigned long color, float z, unsigned long stencil) { (void)flags; (void)color; (void)z; (void)stencil; }
void xr_set_scissor(long left, long top, long right, long bottom) { (void)left; (void)top; (void)right; (void)bottom; }
void xr_reset_scissor(void) {}

void xr_set_viewport(long left, long top, long right, long bottom, float min_depth, float max_depth)
{
	viewport.left = left;
	viewport.top = top;
	viewport.right = right;
	viewport.bottom = bottom;
	viewport.min_depth = min_depth;
	viewport.max_depth = max_depth;
}

void xr_state_program(int value) { program = value; }
void xr_state_blend(int blend) { (void)blend; }
void xr_state_depth(int mode) { depth = mode; }
void xr_state_cull(int value) { cull = value; }
void xr_state_alpha_test(long reference) { (void)reference; }
void xr_state_combine(int combine, int textured) { (void)combine; (void)textured; }
void xr_state_forget_fetched_vertices(void) {}
unsigned long xr_state_node_table_writes(void) { return 0; }

void xr_state_texture(unsigned long stage, const struct xr_texture *texture, int filter, int address_u, int address_v)
{
	(void)stage; (void)texture; (void)filter; (void)address_u; (void)address_v;
}

void xr_state_constants(unsigned long first, const float *values, unsigned long count)
{
	memcpy(table[XR_CONSTANT_BASE + first], values, count * 4 * sizeof(float));
}

void xr_state_table_constants(unsigned long first, const float *values, unsigned long count)
{
	memcpy(table[first], values, count * 4 * sizeof(float));
}

void xr_state_vertex_arrays(const unsigned long new_formats[XR_SLOT_COUNT], const unsigned long new_offsets[XR_SLOT_COUNT])
{
	memcpy(formats, new_formats, sizeof(formats));
	memcpy(offsets, new_offsets, sizeof(offsets));
}

/* ---------- the rest of the renderer the test screen calls: nothing */

static struct xr_texture dummy_texture;

struct xr_texture *xr_texture_create(unsigned long width, unsigned long height, unsigned long levels, int format)
{
	(void)width; (void)height; (void)levels; (void)format;
	return &dummy_texture;
}

void xr_texture_write(struct xr_texture *texture, unsigned long level, const void *texels, unsigned long pitch)
{
	(void)texture; (void)level; (void)texels; (void)pitch;
}

void xr_2d_state_default(struct xr_2d_state *state) { memset(state, 0, sizeof(*state)); }
void xr_2d_draw(const struct xr_2d_state *state, int primitive, const struct xr_screen_vertex *vertices, unsigned long count)
{
	(void)state; (void)primitive; (void)vertices; (void)count;
}
void xr_2d_rectangle(const struct xr_2d_state *state, float left, float top, float right, float bottom, float u0, float v0,
	float u1, float v1, unsigned long color)
{
	(void)state; (void)left; (void)top; (void)right; (void)bottom; (void)u0; (void)v0; (void)u1; (void)v1; (void)color;
}
int xr_font_print(float x, float y, float scale, unsigned long color, const char *text)
{
	(void)x; (void)y; (void)scale; (void)color; (void)text;
	return 0;
}

/* ---------- the NV2A's vertex program, interpreted (the instruction's
fields as nxdk's vp20compiler lays them out, which is the emulator's layout) */

static const unsigned long words_mesh[] =
{
#include "programs/xr_mesh.inl"
};

static const unsigned long words_skinned[] =
{
#include "programs/xr_mesh_skinned.inl"
};

static unsigned long field(const unsigned long *w, int token, int start, int length)
{
	return (w[token] >> start) & ((1UL << length) - 1);
}

static void fetch(int slot, unsigned long vertex, float v[4])
{
	unsigned long type = formats[slot] & 15, count = (formats[slot] >> 4) & 15, stride = formats[slot] >> 8, index;
	const unsigned char *data = arena + (offsets[slot] - PHYSICAL_BASE) + vertex * stride;

	v[0] = v[1] = v[2] = 0.0f;
	v[3] = 1.0f;
	for (index = 0; index < count; index++)
	{
		if (type == 2)
			memcpy(&v[index], data + index * 4, 4);
		else if (type == 5)
		{
			short value;

			memcpy(&value, data + index * 2, 2);
			v[index] = (float)value;
		}
		else if (type == 4)
			v[index] = (float)data[index] / 255.0f;
		else
			printf("  ERROR: array type %lu in slot %d\n", type, slot);
	}
}

static int run_errors;

static void run_program(const unsigned long *w, unsigned long vertex, float out[16][4])
{
	float R[16][4];
	int A0 = 0;

	memset(R, 0, sizeof(R));
	memset(out, 0, 16 * 4 * sizeof(float));
	for (;; w += 4)
	{
		unsigned long mac = field(w, 1, 21, 4), ilu = field(w, 1, 25, 3);
		float in[3][4], mac_out[4] = { 0, 0, 0, 0 }, ilu_out[4] = { 0, 0, 0, 0 };
		int operand, component;

		for (operand = 0; operand < 3; operand++)
		{
			unsigned long negate, mux, reg, swizzle[4];
			float value[4] = { 0, 0, 0, 0 };

			if (operand == 0)
			{
				negate = field(w, 1, 8, 1);
				swizzle[0] = field(w, 1, 6, 2); swizzle[1] = field(w, 1, 4, 2); swizzle[2] = field(w, 1, 2, 2); swizzle[3] = field(w, 1, 0, 2);
				reg = field(w, 2, 28, 4);
				mux = field(w, 2, 26, 2);
			}
			else if (operand == 1)
			{
				negate = field(w, 2, 25, 1);
				swizzle[0] = field(w, 2, 23, 2); swizzle[1] = field(w, 2, 21, 2); swizzle[2] = field(w, 2, 19, 2); swizzle[3] = field(w, 2, 17, 2);
				reg = field(w, 2, 13, 4);
				mux = field(w, 2, 11, 2);
			}
			else
			{
				negate = field(w, 2, 10, 1);
				swizzle[0] = field(w, 2, 8, 2); swizzle[1] = field(w, 2, 6, 2); swizzle[2] = field(w, 2, 4, 2); swizzle[3] = field(w, 2, 2, 2);
				reg = (field(w, 2, 0, 2) << 2) | field(w, 3, 30, 2);
				mux = field(w, 3, 28, 2);
			}
			if (mux == 1)
				memcpy(value, R[reg], sizeof(value));
			else if (mux == 2)
				fetch((int)field(w, 1, 9, 4), vertex, value);
			else if (mux == 3)
			{
				long index = (long)field(w, 1, 13, 8) + (field(w, 3, 1, 1) ? A0 : 0);

				if (index < 0 || index >= XR_CONSTANT_TABLE)
				{
					if (run_errors++ < 5)
						printf("  ERROR: constant %ld outside the table (A0 %d)\n", index, A0);
					index = 0;
				}
				memcpy(value, table[index], sizeof(value));
			}
			for (component = 0; component < 4; component++)
				in[operand][component] = negate ? -value[swizzle[component]] : value[swizzle[component]];
		}
		switch (mac)
		{
		case 0: break;
		case 1: memcpy(mac_out, in[0], sizeof(mac_out)); break;                                           /* MOV */
		case 2: for (component = 0; component < 4; component++) mac_out[component] = in[0][component] * in[1][component]; break;
		case 3: for (component = 0; component < 4; component++) mac_out[component] = in[0][component] + in[2][component]; break;
		case 4: for (component = 0; component < 4; component++) mac_out[component] = in[0][component] * in[1][component] + in[2][component]; break;
		case 5: mac_out[0] = mac_out[1] = mac_out[2] = mac_out[3] = in[0][0] * in[1][0] + in[0][1] * in[1][1] + in[0][2] * in[1][2]; break;
		case 7: mac_out[0] = mac_out[1] = mac_out[2] = mac_out[3] = in[0][0] * in[1][0] + in[0][1] * in[1][1] + in[0][2] * in[1][2] + in[0][3] * in[1][3]; break;
		case 11: for (component = 0; component < 4; component++) mac_out[component] = in[0][component] < in[1][component] ? 1.0f : 0.0f; break;
		case 12: for (component = 0; component < 4; component++) mac_out[component] = in[0][component] >= in[1][component] ? 1.0f : 0.0f; break;
		case 13: A0 = (int)floor((double)in[0][0]); break;                                                 /* ARL */
		default:
			if (run_errors++ < 5)
				printf("  ERROR: MAC operation %lu not interpreted\n", mac);
		}
		switch (ilu)
		{
		case 0: break;
		case 1: memcpy(ilu_out, in[2], sizeof(ilu_out)); break;
		case 2: ilu_out[0] = ilu_out[1] = ilu_out[2] = ilu_out[3] = 1.0f / in[2][0]; break;
		case 3:                                                                                            /* RCC */
		{
			float value = in[2][0] == 0.0f ? 1.884467e19f : 1.0f / in[2][0];

			if (value > 0.0f)
				value = value < 5.42101e-20f ? 5.42101e-20f : value > 1.884467e19f ? 1.884467e19f : value;
			else
				value = value > -5.42101e-20f ? -5.42101e-20f : value < -1.884467e19f ? -1.884467e19f : value;
			ilu_out[0] = ilu_out[1] = ilu_out[2] = ilu_out[3] = value;
			break;
		}
		default:
			if (run_errors++ < 5)
				printf("  ERROR: ILU operation %lu not interpreted\n", ilu);
		}
		{
			unsigned long mac_mask = field(w, 3, 24, 4), ilu_mask = field(w, 3, 16, 4), out_mask = field(w, 3, 12, 4);
			unsigned long out_register = field(w, 3, 20, 4), address = field(w, 3, 3, 8);
			const float *value = field(w, 3, 2, 1) ? ilu_out : mac_out;

			for (component = 0; component < 4; component++)
			{
				unsigned long bit = 8UL >> component;

				if (mac_mask & bit)
					R[out_register][component] = mac_out[component];
				if (ilu_mask & bit)
					R[out_register][component] = ilu_out[component];
				if (out_mask & bit)
				{
					if (field(w, 3, 11, 1))
						out[address & 15][component] = value[component];
					else if (run_errors++ < 5)
						printf("  ERROR: a program writes a constant\n");
				}
			}
		}
		if (w[3] & 1)
			break;
	}
}

/* ---------- the same vertex, worked out directly */

struct expectation
{
	double x, y, depth, w, u, v;
};

static void expect(const struct xr_mesh *mesh, unsigned long index, struct expectation *out)
{
	const unsigned char *vertex = (const unsigned char *)mesh->vertices + index * mesh->vertex_stride;
	double p[3], t[2], world[3], clip[4];
	double half_width = (viewport.right - viewport.left) * 0.5, half_height = (viewport.bottom - viewport.top) * 0.5;
	int i, row;

	if (mesh->kind == XR_MESH_WORLD)
	{
		float f[3], g[2];

		memcpy(f, vertex + mesh->position_offset, sizeof(f));
		memcpy(g, vertex + mesh->texcoord_offset, sizeof(g));
		for (i = 0; i < 3; i++)
			p[i] = f[i];
		for (i = 0; i < 2; i++)
			t[i] = g[i];
	}
	else
	{
		unsigned short s[4], g[2];

		memcpy(s, vertex + mesh->position_offset, sizeof(s));
		memcpy(g, vertex + mesh->texcoord_offset, sizeof(g));
		for (i = 0; i < 3; i++)
			p[i] = s[i] / 65535.0 * mesh->position_scale[i] + mesh->position_shift[i];
		for (i = 0; i < 2; i++)
			t[i] = g[i] / 65535.0 * mesh->texcoord_scale[i] + mesh->texcoord_shift[i];
	}
	for (i = 0; i < 2; i++)
		t[i] = t[i] * mesh->texture_scale[i] + mesh->texture_shift[i];
	if (mesh->kind == XR_MESH_SKINNED)
	{
		const unsigned char *nodes = vertex + mesh->node_offset, *weights = vertex + mesh->weight_offset;

		world[0] = world[1] = world[2] = 0.0;
		for (i = 0; i < 4; i++)
		{
			const float *node = mesh->nodes + nodes[i] * 12;

			for (row = 0; row < 3; row++)
				world[row] += weights[i] / 255.0 * (node[row * 4] * p[0] + node[row * 4 + 1] * p[1] + node[row * 4 + 2] * p[2] + node[row * 4 + 3]);
		}
	}
	else if (mesh->kind == XR_MESH_RIGID && mesh->nodes)
	{
		for (row = 0; row < 3; row++)
			world[row] = mesh->nodes[row * 4] * p[0] + mesh->nodes[row * 4 + 1] * p[1] + mesh->nodes[row * 4 + 2] * p[2] + mesh->nodes[row * 4 + 3];
	}
	else
	{
		for (row = 0; row < 3; row++)
			world[row] = p[row];
	}
	for (row = 0; row < 4; row++)
	{
		const float *r = mesh->view_projection + row * 4;

		clip[row] = r[0] * world[0] + r[1] * world[1] + r[2] * world[2] + r[3];
	}
	out->w = clip[3];
	out->x = clip[0] / clip[3] * half_width + viewport.left + half_width + 0.53125;
	out->y = -clip[1] / clip[3] * half_height + viewport.top + half_height + 0.53125;
	/* the near plane (clip depth 1) at 0, the far one at the buffer's largest value */
	out->depth = (1.0 - clip[2] / clip[3]) * 16777215.0;
	out->u = t[0];
	out->v = t[1];
}

/* ---------- a draw: the real one, then the check */

static int failures;

static double worst(double a, double b)
{
	return a > b ? a : b;
}

int check_mesh_draw(const struct xr_mesh *mesh)
{
	static const char *const kinds[] = { "world", "rigid", "skinned" };
	unsigned long *from = nx_gpu_put, *p;
	unsigned long indices[256], index_count = 0, run_start = 0, triangles = 0, front = 0, back = 0;
	double error_xy = 0, error_depth = 0, error_w = 0, error_uv = 0, front_w = 0, back_w = 0;
	const unsigned long *program_words;
	int primitive = 0, result, i;

	memset(formats, 0, sizeof(formats));
	result = xr_mesh_draw(mesh);
	program_words = program == XR_PROGRAM_MESH_SKINNED ? words_skinned : words_mesh;
	printf("%s cube: drawn %d, program %d, viewport %ld,%ld-%ld,%ld, cull %d, depth %d\n", kinds[mesh->kind], result, program,
		viewport.left, viewport.top, viewport.right, viewport.bottom, cull, depth);
	for (p = from; p < nx_gpu_put;)
	{
		unsigned long header = *p++, count = (header >> 18) & 0x7ff, method = header & 0x1ffc, word;

		for (word = 0; word < count; word++, p++)
		{
			if (method == NV097_SET_BEGIN_END && *p)
			{
				primitive = (int)*p;
				run_start = index_count;
			}
			else if (method == NV097_ARRAY_ELEMENT16)
			{
				indices[index_count++] = *p & 0xffff;
				indices[index_count++] = *p >> 16;
			}
			else if (method == NV097_ARRAY_ELEMENT32)
				indices[index_count++] = *p;
			else if (method == NV097_SET_BEGIN_END)
			{
				/* the run's triangles */
				unsigned long first, step = primitive == XR_TRIANGLES ? 3 : 1;

				for (first = run_start; first + 3 <= index_count; first += step)
				{
					unsigned long corner[3];
					float out[3][16][4];
					double area;

					corner[0] = indices[first];
					corner[1] = indices[first + 1];
					corner[2] = indices[first + 2];
					/* (a strip's odd triangles turn the other way) */
					if (primitive == XR_TRIANGLE_STRIP && ((first - run_start) & 1))
					{
						unsigned long swap = corner[0];

						corner[0] = corner[1];
						corner[1] = swap;
					}
					for (i = 0; i < 3; i++)
					{
						struct expectation e;

						if (corner[i] >= mesh->vertex_count)
						{
							printf("  ERROR: index %lu of %lu vertices\n", corner[i], mesh->vertex_count);
							corner[i] = 0;
						}
						run_program(program_words, corner[i], out[i]);
						expect(mesh, corner[i], &e);
						error_xy = worst(error_xy, worst(fabs(out[i][0][0] - e.x), fabs(out[i][0][1] - e.y)));
						error_depth = worst(error_depth, fabs(out[i][0][2] - e.depth));
						error_w = worst(error_w, fabs(out[i][0][3] - e.w));
						error_uv = worst(error_uv, worst(fabs(out[i][9][0] - e.u), fabs(out[i][9][1] - e.v)));
					}
					/* which way the triangle turns on the screen (y runs down):
					positive is clockwise to the eye */
					area = (double)(out[1][0][0] - out[0][0][0]) * (out[2][0][1] - out[0][0][1]) -
						(double)(out[2][0][0] - out[0][0][0]) * (out[1][0][1] - out[0][0][1]);
					if (area < 0)
					{
						front++;
						front_w += (out[0][0][3] + out[1][0][3] + out[2][0][3]) / 3.0;
					}
					else
					{
						back++;
						back_w += (out[0][0][3] + out[1][0][3] + out[2][0][3]) / 3.0;
					}
					triangles++;
				}
			}
		}
	}
	printf("  %lu indices, %lu triangles; worst difference: %.4f pixels, %.1f of 16777215 depth units, %.6f w, %.6f texture coordinate\n",
		index_count, triangles, error_xy, error_depth, error_w, error_uv);
	printf("  %lu counterclockwise on the screen (mean distance %.3f), %lu clockwise (%.3f): the cull drops the %s\n", front,
		front ? front_w / front : 0.0, back, back ? back_w / back : 0.0, cull == XR_CULL_CLOCKWISE ? "clockwise ones" :
		cull == XR_CULL_COUNTERCLOCKWISE ? "counterclockwise ones" : "none");
	/* (a cube has 12 triangles; the ones that turn counterclockwise on the
	screen must be the near ones, the faces the game's cull mode keeps) */
	if (!result || error_xy > 0.01 || error_depth > 64.0 || error_w > 0.001 || error_uv > 0.001 || triangles != 12 ||
		(front && back && front_w / front >= back_w / back))
	{
		printf("  FAILED\n");
		failures++;
	}
	else
		printf("  ok\n");
	return result;
}

void xr_draw_test_screen(void);

int main(void)
{
	static const unsigned long frames[] = { 0, 37, 200, 333, 479 };
	unsigned long index;

	for (index = 0; index < sizeof(frames) / sizeof(frames[0]); index++)
	{
		frame = frames[index];
		printf("---- frame %lu\n", frame);
		xr_draw_test_screen();
	}
	printf("%d cubes failed, %d interpreter errors\n", failures, run_errors);
	return failures || run_errors ? 1 : 0;
}
