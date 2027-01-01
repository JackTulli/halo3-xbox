/*
XR_EXPOSURE.C

How bright a view's picture is, for the game's own exposure to follow it (c_camera_fx_values::update, render_objects.cpp
port_xbox_adapt_exposure). check/exposure_check.c checks it.
*/

#include <math.h>

#include "nx.h"
#include "xr_game.h"

/* (xr_game.h) The Xbox 360's way (rasterizer\shaders\exposure_downsample, from its microcode): the picture, already at the
exposure's 0.669, brought down to 18 by 10 blocks, and of the blocks' brightness, weighed by the bitmap
auto_exposure_weight, the logarithm of the mean and the mean of the logarithms, mixed by the sensitivity. The bitmap's
first and last rows are nothing, and it is the same on both sides. */
int xr_game_meter(const float window[4], float sensitivity, float *stops)
{
	static const unsigned char weights[8][9] =
	{
		{ 0x01, 0x03, 0x06, 0x0D, 0x19, 0x28, 0x3A, 0x49, 0x52 },
		{ 0x02, 0x04, 0x0A, 0x14, 0x25, 0x3C, 0x56, 0x6C, 0x7A },
		{ 0x03, 0x06, 0x0E, 0x1D, 0x34, 0x54, 0x79, 0x99, 0xAC },
		{ 0x04, 0x08, 0x11, 0x25, 0x43, 0x6C, 0x9B, 0xC4, 0xDD },
		{ 0x05, 0x09, 0x15, 0x2B, 0x4F, 0x7F, 0xB5, 0xE5, 0xFF },
		{ 0x05, 0x0A, 0x15, 0x2D, 0x51, 0x83, 0xBC, 0xEE, 0xFF },
		{ 0x05, 0x08, 0x13, 0x26, 0x46, 0x71, 0xA1, 0xCC, 0xE5 },
		{ 0x03, 0x06, 0x0D, 0x1C, 0x33, 0x52, 0x75, 0x94, 0xA6 },
	};
	static float linear[256];
	const unsigned long *picture = nx_gpu_picture();
	double sum = 0.0, logs = 0.0, weight = 0.0;
	int row, column, i;

	if (!picture)
		return 0;
	if (linear[255] == 0.0f)
		for (i = 0; i < 256; i++)
			linear[i] = 0.66943294f * (float)pow(i / 255.0, 2.2);
	for (row = 0; row < 8; row++)
	{
		const int y = (int)((window[1] + (window[3] - window[1]) * ((float)row + 1.25f) / 10.0f) * NX_PICTURE_ROWS);

		for (column = 0; column < 18; column++)
		{
			const int x = (int)((window[0] + (window[2] - window[0]) * ((float)column + 0.25f) / 18.0f) * NX_PICTURE_COLUMNS);
			const double w = weights[row][column < 9 ? column : 17 - column];
			double block = 0.0;

			/* a block: two places by two */
			for (i = 0; i < 4; i++)
			{
				int at_x = x + (i & 1), at_y = y + (i >> 1);
				unsigned long texel;

				at_x = at_x < 0 ? 0 : at_x < NX_PICTURE_COLUMNS ? at_x : NX_PICTURE_COLUMNS - 1;
				at_y = at_y < 0 ? 0 : at_y < NX_PICTURE_ROWS ? at_y : NX_PICTURE_ROWS - 1;
				texel = picture[at_y * NX_PICTURE_COLUMNS + at_x];
				block += 0.299f * linear[texel >> 16 & 255] + 0.587f * linear[texel >> 8 & 255] + 0.114f * linear[texel & 255];
			}
			block *= 0.25;
			sum += w * block;
			logs += w * log(block + 1e-5);
			weight += w;
		}
	}
	*stops = (float)((sensitivity * log(sum / weight + 1e-5) + (1.0f - sensitivity) * logs / weight) / 0.69314718056);
	return 1;
}
