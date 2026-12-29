/* h3x_deflate.c: h3x_hash.deflate's raw deflate stream through a zlib of our own choosing (built with zlib 1.3's
 * deflate.c, trees.c, adler32.c, crc32.c and zutil.c), so that the converter writes the same bytes on every
 * computer: Python's own zlib differs between builds (Python 3.14 for Windows has zlib-ng, whose streams are as valid
 * but not the same). The calls are the ones Python's zlib.compressobj(level, DEFLATED, -15) makes for
 * compress(data) + flush(Z_BLOCK) + flush(Z_FINISH).
 *
 *     long h3x_deflate(const unsigned char *in, unsigned long size, int level, unsigned char *out, unsigned long capacity)
 *         -> the stream's length, or -1 (an error, or out too small)
 *
 * And h3x_animpack.py's choice of the keys to keep (_greedy with its two tests), the slowest part of packing long
 * animations: the same arithmetic step by step (float32 products and sums, the rest in double), so the same keys.
 */
#include <math.h>
#include <string.h>
#include "zlib.h"

#ifdef _WIN32
#define H3X_EXPORT __declspec(dllexport)
#else
#define H3X_EXPORT __attribute__((visibility("default")))
#endif

H3X_EXPORT const char *h3x_deflate_version(void)
{
	return zlibVersion();
}

#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif

/* rotation: `keys` is frames x 4 float32 (decoded keys), `original` frames x 4 doubles (normalised), `cos_full` the smallest
 * dot product allowed, `span` the most frames between two kept ones; `kept` takes up to frames numbers -> how many */
H3X_EXPORT int h3x_greedy_rotation(int frames, const float *keys, const double *original, double cos_full, int span, int *kept)
{
	int count = 1, a = 0;

	kept[0] = 0;
	while (a < frames - 1)
	{
		int best = a + 1, b;

		for (b = a + 2; b < frames && b - a <= span; b++)
		{
			const float *from = keys + 4 * a, *to = keys + 4 * b;
			const double distance = (double)(b - a);
			int frame, within = 1, c;

			for (frame = a + 1; frame < b; frame++)
			{
				const volatile float t = (float)((double)(frame - a) / distance);
				const volatile float u = (float)(1.0 - (double)t);
				double v[4];
				volatile double sum, length, dot, product;

				for (c = 0; c < 4; c++)
				{
					volatile float x = to[c] * t, y = from[c] * u;
					volatile float z = x + y;

					v[c] = z;
				}
				sum = v[0] * v[0];
				for (c = 1; c < 4; c++)
				{
					product = v[c] * v[c];
					sum = sum + product;
				}
				length = sqrt(sum);
				product = v[0] / length;
				dot = product * original[4 * frame];
				for (c = 1; c < 4; c++)
				{
					product = v[c] / length;
					product = product * original[4 * frame + c];
					dot = dot + product;
				}
				if (!(dot >= cos_full))
				{
					within = 0;
					break;
				}
			}
			if (!within)
				break;
			best = b;
		}
		kept[count++] = best;
		a = best;
	}
	return count;
}

/* translations and scales: `components` (1 to 3) float32 a frame, the originals as doubles, `tolerance` the farthest allowed */
H3X_EXPORT int h3x_greedy_linear(int frames, int components, const float *keys, const double *original, double tolerance,
	int span, int *kept)
{
	int count = 1, a = 0;

	kept[0] = 0;
	while (a < frames - 1)
	{
		int best = a + 1, b;

		for (b = a + 2; b < frames && b - a <= span; b++)
		{
			const float *from = keys + components * a, *to = keys + components * b;
			const double distance = (double)(b - a);
			volatile float difference[3];
			int frame, within = 1, c;

			for (c = 0; c < components; c++)
				difference[c] = to[c] - from[c];
			for (frame = a + 1; frame < b; frame++)
			{
				const volatile float t = (float)((double)(frame - a) / distance);
				volatile double sum = 0, product;

				for (c = 0; c < components; c++)
				{
					volatile float x = difference[c] * t;
					volatile float z = x + from[c];
					const volatile double d = (double)z - original[components * frame + c];

					product = d * d;
					sum = c ? sum + product : product;
				}
				if (!(sqrt(sum) <= tolerance))
				{
					within = 0;
					break;
				}
			}
			if (!within)
				break;
			best = b;
		}
		kept[count++] = best;
		a = best;
	}
	return count;
}

H3X_EXPORT long h3x_deflate(const unsigned char *in, unsigned long size, int level, unsigned char *out,
	unsigned long capacity)
{
	z_stream s;
	int status;

	memset(&s, 0, sizeof(s));
	if (deflateInit2(&s, level, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK)
		return -1;
	s.next_in = (Bytef *)in;
	s.avail_in = (uInt)size;
	s.next_out = out;
	s.avail_out = (uInt)capacity;
	if (size != (unsigned long)s.avail_in || capacity != (unsigned long)s.avail_out)
		goto fail;
	status = deflate(&s, Z_NO_FLUSH);
	if (status != Z_OK && status != Z_BUF_ERROR)
		goto fail;
	if (s.avail_in != 0)
		goto fail;
	if (deflate(&s, Z_BLOCK) != Z_OK || s.avail_out == 0)
		goto fail;
	if (deflate(&s, Z_FINISH) != Z_STREAM_END)
		goto fail;
	capacity -= s.avail_out;
	deflateEnd(&s);
	return (long)capacity;
fail:
	deflateEnd(&s);
	return -1;
}
