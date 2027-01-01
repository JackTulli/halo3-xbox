/*
EXPOSURE_CHECK.C

xr_exposure.c: an even picture measures as its own light whatever the sensitivity, the middle counts for more than the
sides, a view's window only sees its own part, and the original's mix lies between the logarithms' mean and the mean's.
Built and run by run.sh; not part of the console build.
*/

#include <math.h>
#include <stdio.h>

#include "nx.h"
#include "xr_game.h"

static unsigned long picture[NX_PICTURE_ROWS * NX_PICTURE_COLUMNS];
const unsigned long *nx_gpu_picture(void) { return picture; }

static float measure(const float *window, float sensitivity)
{
	float stops = 1000.0f;

	return xr_game_meter(window, sensitivity, &stops) ? stops : 1000.0f;
}

static void fill(int left, int right, unsigned long inside, unsigned long outside)
{
	int i;

	for (i = 0; i < NX_PICTURE_ROWS * NX_PICTURE_COLUMNS; i++)
		picture[i] = (i % NX_PICTURE_COLUMNS >= left && i % NX_PICTURE_COLUMNS < right ? inside : outside) * 0x010101UL;
}

#define CHECK(true_thing) do { if (!(true_thing)) { printf("exposure_check: line %d: %s\n", __LINE__, #true_thing); return 1; } } while (0)

int main(void)
{
	static const float whole[4] = { 0.0f, 0.0f, 1.0f, 1.0f }, left_half[4] = { 0.0f, 0.0f, 0.5f, 1.0f };
	const float even = (float)(log(0.66943294 * pow(100 / 255.0, 2.2)) / log(2.0));
	float middle, sides, logs, mean;

	fill(0, 0, 0, 100);
	CHECK(fabs(measure(whole, 0.0f) - even) < 0.01 && fabs(measure(whole, 1.0f) - even) < 0.01);
	fill(12, 24, 200, 50);
	middle = measure(whole, 0.5f);
	fill(12, 24, 50, 200);
	sides = measure(whole, 0.5f);
	CHECK(middle > sides + 0.5f);
	logs = measure(whole, 0.0f);
	mean = measure(whole, 1.0f);
	CHECK(mean > logs && fabs(sides - (logs + mean) * 0.5f) < 0.01);
	fill(0, 18, 100, 255);
	CHECK(fabs(measure(left_half, 0.5f) - even) < 0.01);
	puts("exposure_check: as the original measures");
	return 0;
}
