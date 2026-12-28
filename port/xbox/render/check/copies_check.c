/*
COPIES_CHECK.C

The copies meshes are drawn from (xr_copies.c): the block stays tiled, a copy holds its source's bytes, none that this
frame or the last drew is written over, a source whose page was placed again is copied again, and a block too small
says so. Built and run by run.sh; not part of the console build.
*/

#include <stdio.h>
#include "../xr_copies.c"

#define BLOCK (1024UL * 1024UL)
#define SOURCES 600

static unsigned long frame_now = 10, serial_now = 1;
static unsigned char block[BLOCK] __attribute__((aligned(4096))), source[4 * BLOCK] __attribute__((aligned(4096)));

unsigned long xbox_pager_copies(unsigned char **memory, unsigned long *physical, unsigned long *bytes)
{
	*memory = block;
	*physical = 0x1000000UL;
	*bytes = BLOCK;
	return serial_now;
}
unsigned long xbox_pager_copies_from(unsigned long *begin) { *begin = (unsigned long)source; return sizeof(source); }
unsigned long xr_frame_count(void) { return frame_now; }
int xr_in_frame(void) { return 1; }
void xr_write_back_caches(void) { }
void xr_state_forget_fetched_vertices(void) { }
void xr_log(const char *format, ...) { (void)format; }
unsigned long long nx_microseconds(void) { return 0; }

#define FAIL(text) do { printf("copies_check: %s (frame %lu, step %d)\n", text, frame_now, step); return 1; } while (0)

static unsigned long random_state = 1;
static unsigned long roll(unsigned long below) { random_state = random_state * 1103515245UL + 12345UL; return (random_state >> 8) % below; }

int main(void)
{
	static struct { unsigned long at, bytes; const unsigned char *copy; unsigned long frame; } piece[SOURCES];
	unsigned long k, at = 0, made = 0, refused = 0;
	int step;

	for (k = 0; k < sizeof(source); k++)
		source[k] = (unsigned char)(k * 7 + (k >> 8));
	for (k = 0; k < SOURCES; k++)
	{
		piece[k].at = at;
		piece[k].bytes = 4 + 4 * roll(k % 50 ? 1500 : 12000);
		at += (piece[k].bytes + 15) & ~15UL;
	}
	if (at > sizeof(source)) { printf("copies_check: the pieces do not fit\n"); return 1; }
	for (step = 0; step < 200000; step++)
	{
		const unsigned char *copy;
		unsigned long tiled;

		if (!roll(40))
			frame_now++;
		if (!roll(20000))
		{
			serial_now++;
			frame_now += 3;
		}
		k = (frame_now / 50 * 60 + roll(100)) % SOURCES;   /* (a view that moves over the pieces) */
		if (!roll(300))
		{
			/* its page placed again, with other bytes */
			for (at = piece[k].at; at < piece[k].at + piece[k].bytes; at++)
				source[at] ^= 0x55;
			xr_copies_placed((unsigned long)source + piece[k].at, piece[k].bytes);
			piece[k].frame = 0;
		}
		copy = xr_copy(source + piece[k].at, piece[k].bytes);
		if (!copy) { refused++; continue; }
		if (copy != piece[k].copy) made++;
		piece[k].copy = copy;
		piece[k].frame = frame_now;
		if (memcmp(copy, source + piece[k].at, piece[k].bytes)) FAIL("a copy is not its source");
		if (!xr_copies_physical(copy, piece[k].bytes) || ((unsigned long)copy & 31)) FAIL("a copy the GPU cannot read");
		if (step % 50)
			continue;
		for (tiled = 0; tiled < BLOCK; tiled += tile(tiled)->size)
			if (!tile(tiled)->size || (tile(tiled)->size & 31)) FAIL("the block is not tiled");
		if (tiled != BLOCK) FAIL("the last tile leaves the block");
		for (k = 0; k < SOURCES; k++)
			if (piece[k].frame && frame_now - piece[k].frame <= 1 && memcmp(piece[k].copy, source + piece[k].at, piece[k].bytes))
				FAIL("a copy still drawn from was written over");
	}
	step = 0;
	if (refused) FAIL("no room though a view takes less than the block");
	if (made > 60000) FAIL("copies are not kept");
	if (xr_copy(block, 64) != block) FAIL("memory the GPU reads was copied");
	frame_now += 3;
	if (xr_copy(source, BLOCK)) FAIL("a mesh larger than the block was given room");
	for (k = 0; k < 100; k++)      /* one frame that needs more than the block: refused, and the block still sound */
		(void)xr_copy(source + k * 20480, 20480);
	frame_now += 3;
	if (!xr_copy(source + 20480, 20480)) FAIL("no room after a frame that needed too much");
	printf("copies_check: ok (%lu copies for 200000 draws)\n", made);
	return 0;
}
