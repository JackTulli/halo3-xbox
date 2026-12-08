/*
XR_TEST.C

The renderer's test screen: one whole frame that needs nothing of the game.
It draws through the same 2D path the menus and text will use, so the first
disc that calls it shows whether that path works on the NV2A: each kind of
texture (swizzled, linear, block compressed, with mip levels), tinting,
vertex colours, repeating, the blend modes, the scissor, the game's clip
space positions, and text in the stand-in font, with a block that moves and
a frame counter so a stopped or torn frame shows.

What each cell should look like is in its label and in README.md.
*/

#include <xboxkrnl/xboxkrnl.h>
#include <windows.h>

#include <stdio.h>
#include <string.h>

#include "xr_internal.h"

static struct xr_texture *checker, *stripes, *blocks, *levels;

/* 64x64, 32 bits: an 8x8 checker of light and dark squares with a red
border one texel wide and an "F" in the top left, so that a flipped, rotated
or wrongly swizzled texture is plain to see */
static void make_checker(void)
{
	static unsigned long texels[64][64];
	/* the F: 5 columns by 7 rows of 4x4-texel dots, from (6, 6) */
	static const unsigned char letter[7] = { 0x1F, 0x01, 0x01, 0x0F, 0x01, 0x01, 0x01 };
	int x, y;

	for (y = 0; y < 64; y++)
	{
		for (x = 0; x < 64; x++)
		{
			unsigned long color = ((x >> 3) ^ (y >> 3)) & 1 ? 0xFFE0E0E0UL : 0xFF404858UL;

			if (x == 0 || y == 0 || x == 63 || y == 63)
				color = 0xFFFF2020UL;
			if (x >= 6 && x < 26 && y >= 6 && y < 34 && (letter[(y - 6) / 4] & (1 << ((x - 6) / 4))))
				color = 0xFF20C020UL;
			texels[y][x] = color;
		}
	}
	checker = xr_texture_create(64, 64, 1, XR_FORMAT_A8R8G8B8);
	if (checker)
		xr_texture_write(checker, 0, texels, sizeof(texels[0]));
}

/* 100x60, 16 bits: not powers of two, so a linear texture. Diagonal stripes
of blue and orange, a white line along the top and left edges. */
static void make_stripes(void)
{
	static unsigned short texels[60][100];
	int x, y;

	for (y = 0; y < 60; y++)
	{
		for (x = 0; x < 100; x++)
		{
			unsigned short color = ((x + y) / 10) & 1 ? 0xFD00 : 0x235F; /* orange, blue (5:6:5) */

			if (x < 2 || y < 2)
				color = 0xFFFF;
			texels[y][x] = color;
		}
	}
	stripes = xr_texture_create(100, 60, 1, XR_FORMAT_R5G6B5);
	if (stripes)
		xr_texture_write(stripes, 0, texels, sizeof(texels[0]));
}

/* 32x32 DXT1: 8x8 blocks, each of two colours (a bright one and its half)
in four horizontal bands (the first colour, the second, and the two mixes),
the bright colour running from red at the left to blue at the right and
greener downwards */
static void make_blocks(void)
{
	static unsigned char texels[8][8][8];
	int x, y;

	for (y = 0; y < 8; y++)
	{
		for (x = 0; x < 8; x++)
		{
			unsigned long red = 31 - (unsigned long)x * 3, green = 20 + (unsigned long)y * 6, blue = 8 + (unsigned long)x * 3;
			/* (the first colour the larger number: the four-colour kind of block) */
			unsigned short bright = (unsigned short)((red << 11) | (green << 5) | blue);
			unsigned short dark = (unsigned short)(((red >> 1) << 11) | ((green >> 1) << 5) | (blue >> 1));
			unsigned char *block = texels[y][x];

			block[0] = (unsigned char)bright;
			block[1] = (unsigned char)(bright >> 8);
			block[2] = (unsigned char)dark;
			block[3] = (unsigned char)(dark >> 8);
			/* two bits a texel, a byte a row: all 0, all 2, all 3, all 1 */
			block[4] = 0x00;
			block[5] = 0xAA;
			block[6] = 0xFF;
			block[7] = 0x55;
		}
	}
	blocks = xr_texture_create(32, 32, 1, XR_FORMAT_DXT1);
	if (blocks)
		xr_texture_write(blocks, 0, texels, sizeof(texels[0]));
}

/* 64x64, 16 bits with alpha, every mip level a colour of its own (green,
yellow, orange, red, magenta, blue, white from the largest down), level 0
with darker squares: drawn smaller and smaller, the levels' colours show
which one the hardware picks */
static void make_levels(void)
{
	static unsigned short texels[64][64];
	static const unsigned short colors[7] = { 0xF0F0, 0xFFF0, 0xFF80, 0xFF00, 0xFF0F, 0xF00F, 0xFFFF };
	int level, x, y;

	levels = xr_texture_create(64, 64, 7, XR_FORMAT_A4R4G4B4);
	if (!levels)
		return;
	for (level = 0; level < 7; level++)
	{
		int side = 64 >> level;

		for (y = 0; y < side; y++)
		{
			for (x = 0; x < side; x++)
				texels[y][x] = level == 0 && (((x >> 3) ^ (y >> 3)) & 1) ? 0xF080 : colors[level];
		}
		xr_texture_write(levels, (unsigned long)level, texels, sizeof(texels[0]));
	}
}

static void label(float x, float y, const char *text)
{
	xr_font_print(x, y, 1.0f, 0xFFC0C8D0UL, text);
}

/* ---------- the mesh path's cells: one cube in each of the game's three
vertex layouts, drawn through xr_mesh_draw as the game's meshes will be. The
vertices are written once, in the layouts the game's buffers have, into a
page of memory the GPU reads in place. */

/* the game's layouts (xr_game.c): 32, 24 and 32 bytes a vertex */
struct world_vertex
{
	float position[3];
	float texcoord[2];
	unsigned long normal, tangent, binormal; /* (not read) */
};

struct rigid_vertex
{
	unsigned short position[4];
	unsigned short texcoord[2];
	unsigned long normal, tangent, binormal;
};

struct skinned_vertex
{
	unsigned short position[4];
	unsigned short texcoord[2];
	unsigned long normal, tangent, binormal;
	unsigned char nodes[4], weights[4];
};

#define CUBE_VERTICES 24

static struct
{
	int made;
	struct world_vertex *world;
	struct rigid_vertex *rigid;
	struct skinned_vertex *skinned;
	unsigned short list[36];
	/* the faces as strips of four, 0xFFFF between them */
	unsigned short strip[29];
} cube;

static void make_cube(void)
{
	/* each face: its normal, and the right and up directions seen from
	outside; its corners go counterclockwise from the lower left */
	static const signed char faces[6][3][3] =
	{
		{ { 0, 0, 1 }, { 1, 0, 0 }, { 0, 1, 0 } },
		{ { 0, 0, -1 }, { -1, 0, 0 }, { 0, 1, 0 } },
		{ { 1, 0, 0 }, { 0, 0, -1 }, { 0, 1, 0 } },
		{ { -1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 } },
		{ { 0, 1, 0 }, { 1, 0, 0 }, { 0, 0, -1 } },
		{ { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } },
	};
	static const signed char corners[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
	unsigned char *memory;
	int face, corner, axis, count = 0;

	cube.made = 1;
	/* (4 KB holds the three: 768 + 576 + 768 bytes) */
	memory = nx_physical_alloc(4096, 0xffffffffUL, 4096, PAGE_READWRITE);
	if (!memory)
		return;
	memset(memory, 0, 4096);
	cube.world = (struct world_vertex *)memory;
	cube.rigid = (struct rigid_vertex *)(cube.world + CUBE_VERTICES);
	cube.skinned = (struct skinned_vertex *)(cube.rigid + CUBE_VERTICES);
	for (face = 0; face < 6; face++)
	{
		for (corner = 0; corner < 4; corner++)
		{
			int index = face * 4 + corner;
			int top = 0;

			for (axis = 0; axis < 3; axis++)
			{
				int value = faces[face][0][axis] + corners[corner][0] * faces[face][1][axis] +
					corners[corner][1] * faces[face][2][axis];

				cube.world[index].position[axis] = (float)value;
				/* packed into the box -1 to 1: 0 or 65535, the latter one
				of the numbers the vertex program's sign repair is for */
				cube.rigid[index].position[axis] = cube.skinned[index].position[axis] = value > 0 ? 65535 : 0;
				if (axis == 1 && value > 0)
					top = 1;
			}
			/* the texture upright on each face (v runs down) */
			cube.world[index].texcoord[0] = corners[corner][0] > 0 ? 1.0f : 0.0f;
			cube.world[index].texcoord[1] = corners[corner][1] > 0 ? 0.0f : 1.0f;
			cube.rigid[index].texcoord[0] = cube.skinned[index].texcoord[0] = corners[corner][0] > 0 ? 65535 : 0;
			cube.rigid[index].texcoord[1] = cube.skinned[index].texcoord[1] = corners[corner][1] > 0 ? 0 : 65535;
			/* the lower corners wholly the first node's; the upper ones
			three quarters the second's */
			cube.skinned[index].nodes[0] = (unsigned char)top;
			cube.skinned[index].weights[0] = top ? 192 : 255;
			cube.skinned[index].nodes[1] = 0;
			cube.skinned[index].weights[1] = top ? 63 : 0;
		}
		cube.list[face * 6 + 0] = (unsigned short)(face * 4);
		cube.list[face * 6 + 1] = (unsigned short)(face * 4 + 1);
		cube.list[face * 6 + 2] = (unsigned short)(face * 4 + 2);
		cube.list[face * 6 + 3] = (unsigned short)(face * 4);
		cube.list[face * 6 + 4] = (unsigned short)(face * 4 + 2);
		cube.list[face * 6 + 5] = (unsigned short)(face * 4 + 3);
		if (face)
			cube.strip[count++] = 0xFFFF;
		cube.strip[count++] = (unsigned short)(face * 4);
		cube.strip[count++] = (unsigned short)(face * 4 + 1);
		cube.strip[count++] = (unsigned short)(face * 4 + 3);
		cube.strip[count++] = (unsigned short)(face * 4 + 2);
	}
}

/* the sine of an angle given in turns (Bhaskara's approximation: near
enough for a cube that only has to turn; the build has no use for a maths
library otherwise) */
static float sine(float turns)
{
	float sign = 1.0f, product;

	turns -= (float)(long)turns;
	if (turns < 0.0f)
		turns += 1.0f;
	if (turns >= 0.5f)
	{
		turns -= 0.5f;
		sign = -1.0f;
	}
	product = turns * (0.5f - turns);
	return sign * 64.0f * product / (5.0f - 16.0f * product);
}

/* a node: turned about the vertical by one angle, then tipped towards the
viewer by another, and moved */
static void make_node(float node[3][4], float turn, float tip, float x, float y, float z)
{
	float s = sine(turn), c = sine(turn + 0.25f), st = sine(tip), ct = sine(tip + 0.25f);

	node[0][0] = c;
	node[0][1] = 0.0f;
	node[0][2] = s;
	node[0][3] = x;
	node[1][0] = st * s;
	node[1][1] = ct;
	node[1][2] = -st * c;
	node[1][3] = y;
	node[2][0] = -ct * s;
	node[2][1] = st;
	node[2][2] = ct * c;
	node[2][3] = z;
}

static void draw_cubes(float x, float y, unsigned long frame)
{
	/* The camera as the game's: it looks down -z from 5 away, the near plane
	(1) at clip depth 1 and the far one (20) at 0, w the distance. Rows of
	world to clip space. */
	static const float camera[4][4] =
	{
		{ 2.2f, 0.0f, 0.0f, 0.0f },
		{ 0.0f, 2.2f, 0.0f, 0.0f },
		{ 0.0f, 0.0f, 1.0f / 19.0f, 20.0f / 19.0f - 5.0f / 19.0f },
		{ 0.0f, 0.0f, -1.0f, 5.0f },
	};
	float turn = (float)(frame % 480) / 480.0f;
	float nodes[2][3][4], turned[4][4];
	struct xr_mesh mesh;
	int row, column;

	if (!cube.made)
		make_cube();
	if (!cube.world || !checker)
	{
		label(x, y + 12.0f, "no memory");
		return;
	}
	make_node(nodes[0], turn, 0.07f, 0.0f, 0.0f, 0.0f);
	/* the second node a twelfth of a turn ahead of the first: the skinned
	cube's top is twisted against its base */
	make_node(nodes[1], turn + 0.08f, 0.07f, 0.0f, 0.0f, 0.0f);

	memset(&mesh, 0, sizeof(mesh));
	mesh.vertex_count = CUBE_VERTICES;
	mesh.reversed_depth = 1;
	mesh.texture = checker;
	mesh.texture_scale[0] = mesh.texture_scale[1] = 1.0f;
	mesh.filter = XR_FILTER_LINEAR;
	mesh.address_u = mesh.address_v = XR_ADDRESS_CLAMP;
	mesh.color[0] = mesh.color[1] = mesh.color[2] = mesh.color[3] = 1.0f;
	mesh.combine = XR_COMBINE_MODULATE;
	mesh.blend = XR_BLEND_OPAQUE;
	mesh.alpha_test = -1;
	mesh.depth = XR_DEPTH_READ_WRITE;
	/* the faces are counterclockwise seen from outside, as the game's: its
	passes drop the clockwise ones */
	mesh.cull = XR_CULL_CLOCKWISE;

	/* world vertices have no node: the turn goes into the camera's rows */
	for (row = 0; row < 4; row++)
	{
		for (column = 0; column < 4; column++)
		{
			turned[row][column] = camera[row][0] * nodes[0][0][column] + camera[row][1] * nodes[0][1][column] +
				camera[row][2] * nodes[0][2][column] + (column == 3 ? camera[row][3] : 0.0f);
		}
	}
	xr_set_viewport((long)x, (long)y, (long)x + 40, (long)y + 40, 0.0f, 1.0f);
	mesh.kind = XR_MESH_WORLD;
	mesh.vertices = cube.world;
	mesh.vertex_stride = sizeof(cube.world[0]);
	mesh.texcoord_offset = 12;
	mesh.indices = cube.list;
	mesh.index_count = 36;
	mesh.primitive = XR_TRIANGLES;
	mesh.view_projection = &turned[0][0];
	xr_mesh_draw(&mesh);

	/* rigid: packed positions and texture coordinates, one node, strips */
	xr_set_viewport((long)x + 52, (long)y, (long)x + 92, (long)y + 40, 0.0f, 1.0f);
	mesh.kind = XR_MESH_RIGID;
	mesh.vertices = cube.rigid;
	mesh.vertex_stride = sizeof(cube.rigid[0]);
	mesh.texcoord_offset = 8;
	mesh.indices = cube.strip;
	mesh.index_count = sizeof(cube.strip) / sizeof(cube.strip[0]);
	mesh.primitive = XR_TRIANGLE_STRIP;
	mesh.view_projection = &camera[0][0];
	mesh.position_scale[0] = mesh.position_scale[1] = mesh.position_scale[2] = 2.0f;
	mesh.position_shift[0] = mesh.position_shift[1] = mesh.position_shift[2] = -1.0f;
	mesh.texcoord_scale[0] = mesh.texcoord_scale[1] = 1.0f;
	mesh.nodes = &nodes[0][0][0];
	mesh.node_count = 1;
	xr_mesh_draw(&mesh);

	/* skinned: two nodes, the upper corners mostly the second's */
	xr_set_viewport((long)x + 104, (long)y, (long)x + 144, (long)y + 40, 0.0f, 1.0f);
	mesh.kind = XR_MESH_SKINNED;
	mesh.vertices = cube.skinned;
	mesh.vertex_stride = sizeof(cube.skinned[0]);
	mesh.node_offset = 24;
	mesh.weight_offset = 28;
	mesh.indices = cube.list;
	mesh.index_count = 36;
	mesh.primitive = XR_TRIANGLES;
	mesh.node_count = 2;
	mesh.nodes_serial = frame;
	xr_mesh_draw(&mesh);

	xr_set_viewport(0, 0, (long)xr_screen_width(), (long)xr_screen_height(), 0.0f, 1.0f);
}

void xr_draw_test_screen(void)
{
	static int made;
	struct xr_2d_state state, plain;
	struct xr_screen_vertex vertices[4];
	unsigned long frame, width, height;
	char text[96];
	float x, y;
	int index;

	xr_frame_begin();
	if (!xr_in_frame())
		return;
	if (!made)
	{
		made = 1;
		make_checker();
		make_stripes();
		make_blocks();
		make_levels();
	}
	frame = xr_frame_count();
	width = xr_screen_width();
	height = xr_screen_height();
	xr_clear(XR_CLEAR_COLOR | XR_CLEAR_DEPTH | XR_CLEAR_STENCIL, 0xFF101828UL, 1.0f, 0);

	xr_2d_state_default(&plain);
	plain.blend = XR_BLEND_OPAQUE;

	/* a yellow line one pixel wide along each edge of the frame buffer (a
	television's overscan may hide them) */
	xr_2d_rectangle(&plain, 0.0f, 0.0f, (float)width, 1.0f, 0, 0, 0, 0, 0xFFFFE000UL);
	xr_2d_rectangle(&plain, 0.0f, (float)height - 1.0f, (float)width, (float)height, 0, 0, 0, 0, 0xFFFFE000UL);
	xr_2d_rectangle(&plain, 0.0f, 0.0f, 1.0f, (float)height, 0, 0, 0, 0, 0xFFFFE000UL);
	xr_2d_rectangle(&plain, (float)width - 1.0f, 0.0f, (float)width, (float)height, 0, 0, 0, 0, 0xFFFFE000UL);

	xr_font_print(40.0f, 28.0f, 2.0f, 0xFFFFFFFFUL, "HALO 3 XBOX: RENDERER TEST");
	snprintf(text, sizeof(text), "frame %lu   %lux%lu   stand-in font", frame, width, height);
	label(40.0f, 48.0f, text);

	/* the mesh path: three turning cubes at the top right, the texture's F
	upright on every face; the third one's top twisted against its base */
	draw_cubes(456.0f, 20.0f, frame);
	label(372.0f, 24.0f, "MESH: world,\nrigid, skinned");

	/* ---- the first row: one texture four ways */
	y = 68.0f;

	/* as it is: each texel four pixels, sharp; the F upright, red border */
	xr_2d_state_default(&state);
	state.texture = checker;
	state.blend = XR_BLEND_OPAQUE;
	state.filter = XR_FILTER_POINT;
	xr_2d_rectangle(&state, 40.0f, y, 168.0f, y + 128.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFFUL);
	label(40.0f, y + 132.0f, "TEXTURE 64X64\nsharp, F upright");

	/* tinted orange by the state's tint, smoothed */
	state.filter = XR_FILTER_LINEAR;
	state.tint[1] = 0.6f;
	state.tint[2] = 0.2f;
	xr_2d_rectangle(&state, 184.0f, y, 312.0f, y + 128.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFFUL);
	label(184.0f, y + 132.0f, "TINT + LINEAR\norange, smooth");
	state.tint[1] = state.tint[2] = 1.0f;

	/* a colour a corner: red, green, blue, white, clockwise from the left top */
	vertices[0].x = 328.0f;
	vertices[0].y = y;
	vertices[0].u = 0.0f;
	vertices[0].v = 0.0f;
	vertices[0].color = 0xFFFF0000UL;
	vertices[1].x = 456.0f;
	vertices[1].y = y;
	vertices[1].u = 1.0f;
	vertices[1].v = 0.0f;
	vertices[1].color = 0xFF00FF00UL;
	vertices[2].x = 456.0f;
	vertices[2].y = y + 128.0f;
	vertices[2].u = 1.0f;
	vertices[2].v = 1.0f;
	vertices[2].color = 0xFF0000FFUL;
	vertices[3].x = 328.0f;
	vertices[3].y = y + 128.0f;
	vertices[3].u = 0.0f;
	vertices[3].v = 1.0f;
	vertices[3].color = 0xFFFFFFFFUL;
	state.space = XR_SPACE_PIXELS;
	xr_2d_draw(&state, XR_QUADS, vertices, 4);
	label(328.0f, y + 132.0f, "VERTEX COLOURS\nR G / W B");

	/* three by three of it, repeating */
	state.address_u = state.address_v = XR_ADDRESS_WRAP;
	xr_2d_rectangle(&state, 472.0f, y, 600.0f, y + 128.0f, 0.0f, 0.0f, 3.0f, 3.0f, 0xFFFFFFFFUL);
	label(472.0f, y + 132.0f, "WRAP 3X3");

	/* ---- the second row: blending */
	y = 228.0f;

	/* a white bar under three half transparent squares: red, green, blue */
	xr_2d_rectangle(&plain, 40.0f, y + 24.0f, 168.0f, y + 56.0f, 0, 0, 0, 0, 0xFFFFFFFFUL);
	xr_2d_state_default(&state);
	xr_2d_rectangle(&state, 40.0f, y, 104.0f, y + 64.0f, 0, 0, 0, 0, 0x80FF0000UL);
	xr_2d_rectangle(&state, 72.0f, y + 8.0f, 136.0f, y + 72.0f, 0, 0, 0, 0, 0x8000FF00UL);
	xr_2d_rectangle(&state, 104.0f, y + 16.0f, 168.0f, y + 80.0f, 0, 0, 0, 0, 0x800000FFUL);
	label(40.0f, y + 84.0f, "ALPHA BLEND\nhalf see-through");

	/* red, green and blue added: yellow, cyan where two overlap, white where all three */
	state.blend = XR_BLEND_ADDITIVE;
	xr_2d_rectangle(&state, 184.0f, y, 264.0f, y + 56.0f, 0, 0, 0, 0, 0xFFFF0000UL);
	xr_2d_rectangle(&state, 216.0f, y + 12.0f, 296.0f, y + 68.0f, 0, 0, 0, 0, 0xFF00FF00UL);
	xr_2d_rectangle(&state, 200.0f, y + 24.0f, 280.0f, y + 80.0f, 0, 0, 0, 0, 0xFF0000FFUL);
	label(184.0f, y + 84.0f, "ADDITIVE\nwhite in middle");

	/* the texture, its right half darkened to a half by a grey multiply */
	xr_2d_state_default(&state);
	state.texture = checker;
	state.blend = XR_BLEND_OPAQUE;
	xr_2d_rectangle(&state, 328.0f, y, 408.0f, y + 80.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFFUL);
	xr_2d_state_default(&state);
	state.blend = XR_BLEND_MULTIPLY;
	xr_2d_rectangle(&state, 368.0f, y, 408.0f, y + 80.0f, 0, 0, 0, 0, 0xFF808080UL);
	label(328.0f, y + 84.0f, "MULTIPLY\nright half dark");

	/* the linear texture, texel for pixel */
	xr_2d_state_default(&state);
	state.texture = stripes;
	state.blend = XR_BLEND_OPAQUE;
	state.filter = XR_FILTER_POINT;
	xr_2d_rectangle(&state, 472.0f, y, 572.0f, y + 60.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFFUL);
	label(472.0f, y + 84.0f, "LINEAR 100X60\ndiagonal stripes");

	/* ---- the third row */
	y = 340.0f;

	/* the block compressed texture: banded squares, red to blue */
	xr_2d_state_default(&state);
	state.texture = blocks;
	state.blend = XR_BLEND_OPAQUE;
	state.filter = XR_FILTER_POINT;
	xr_2d_rectangle(&state, 40.0f, y, 104.0f, y + 64.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFFUL);
	label(40.0f, y + 68.0f, "DXT1 32X32\nbanded");

	/* the texture with coloured levels at 64, 32, 16, 8 and 4 pixels:
	green squares, then yellow, orange, red, magenta */
	xr_2d_state_default(&state);
	state.texture = levels;
	state.blend = XR_BLEND_OPAQUE;
	x = 120.0f;
	for (index = 0; index < 5; index++)
	{
		float side = (float)(64 >> index);

		xr_2d_rectangle(&state, x, y, x + side, y + side, 0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFFUL);
		x += side + 8.0f;
	}
	label(120.0f, y + 68.0f, "MIP LEVELS\ngreen yellow orange red");

	/* a magenta rectangle far larger than the 80x48 the scissor lets through */
	xr_set_scissor(328, (long)y, 408, (long)y + 48);
	xr_2d_rectangle(&plain, 300.0f, y - 30.0f, 460.0f, y + 90.0f, 0, 0, 0, 0, 0xFFFF00FFUL);
	xr_reset_scissor();
	label(328.0f, y + 68.0f, "SCISSOR\n80x48 magenta");

	/* a quad placed as the game places its own: clip space, with the half
	pixel taken off, drawn as a fan. It should cover the same 128x64 as a
	rectangle given in pixels would: the white outline around it is exact. */
	xr_2d_rectangle(&plain, 471.0f, y - 1.0f, 601.0f, y + 65.0f, 0, 0, 0, 0, 0xFFFFFFFFUL);
	{
		static const float corners[4][2] = { { 472.0f, 0.0f }, { 600.0f, 0.0f }, { 600.0f, 64.0f }, { 472.0f, 64.0f } };

		for (index = 0; index < 4; index++)
		{
			vertices[index].x = (corners[index][0] - 0.5f) * 2.0f / (float)width - 1.0f;
			vertices[index].y = 1.0f - (y + corners[index][1] - 0.5f) * 2.0f / (float)height;
			vertices[index].u = corners[index][0] > 500.0f ? 1.0f : 0.0f;
			vertices[index].v = corners[index][1] > 0.0f ? 1.0f : 0.0f;
			vertices[index].color = 0xFFFFFFFFUL;
		}
	}
	xr_2d_state_default(&state);
	state.texture = checker;
	state.blend = XR_BLEND_OPAQUE;
	xr_2d_draw(&state, XR_TRIANGLE_FAN, vertices, 4);
	label(472.0f, y + 68.0f, "CLIP SPACE FAN\nthin white outline");

	/* ---- something moving: a white block along the bottom, two pixels a frame */
	x = 40.0f + (float)((frame * 2) % 544);
	xr_2d_rectangle(&plain, 40.0f, 440.0f, 600.0f, 442.0f, 0, 0, 0, 0, 0xFF405060UL);
	xr_2d_rectangle(&plain, x, 432.0f, x + 16.0f, 448.0f, 0, 0, 0, 0, 0xFFFFFFFFUL);

	xr_frame_end();
}
