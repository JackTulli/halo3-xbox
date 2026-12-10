/* h3x_deflate.c: h3x_hash.deflate's raw deflate stream through a zlib of our own choosing (built with zlib 1.3's
 * deflate.c, trees.c, adler32.c, crc32.c and zutil.c), so that the converter writes the same bytes on every
 * computer: Python's own zlib differs between builds (Python 3.14 for Windows has zlib-ng, whose streams are as valid
 * but not the same). The calls are the ones Python's zlib.compressobj(level, DEFLATED, -15) makes for
 * compress(data) + flush(Z_BLOCK) + flush(Z_FINISH).
 *
 *     long h3x_deflate(const unsigned char *in, unsigned long size, int level, unsigned char *out, unsigned long capacity)
 *         -> the stream's length, or -1 (an error, or out too small)
 */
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
