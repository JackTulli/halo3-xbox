/*
XR_COPIES.C

Meshes drawn from copies, on a console of 64 MB, in a level whose largest
area does not fit (SMALL_CONSOLE.md, "Geometry drawn from copies"). Such a
level's models and its own geometry are in the pager's part of the page
cache, on the hard disk, where the GPU cannot read them; what its textures
leave of the graphics memory is one block, in which the vertices and
indices of what is drawn are kept (nx_pager.c, xbox_pager_copies). A frame
draws a small part of an area, so the block holds what the last many frames
drew. Every other level draws in place: xr_copy hands back what it is given.

The block is a ring tiled by copies, each behind a header of its own. A new
one goes over the oldest at the ring's hand; the hand passes over what was
drawn lately, and always over what this frame or the last drew, which the
GPU may still read.

Where a page of the cache is placed, its addresses get a new number
(xr_copies_placed, on the thread that places it); a copy is good while its
address's number is the one it was made at. Only the thread that draws
touches the ring.
*/

#include <string.h>

#include "xr_internal.h"
#include "xr_game.h"

unsigned long xbox_pager_copies(unsigned char **memory, unsigned long *physical, unsigned long *bytes);
unsigned long xbox_pager_copies_from(unsigned long *begin);

#define COPY_HEADS 1024
#define LONG_AGO(frame) ((frame) - 0x10000000UL)   /* a tile of nothing: the GPU reads none of it, also in the first frames */
#define PLACE_SHIFT 17
#define PLACES (0x07400000UL >> PLACE_SHIFT)   /* the pager's addresses, all of them (nx_pager.c) */

/* 32 bytes, so that what follows it starts on a line of the processor's cache */
struct copy
{
	const void *source;     /* NULL: a tile of nothing */
	unsigned long bytes;    /* asked for */
	unsigned long size;     /* of the tile, the header with it */
	unsigned long frame;    /* it was last drawn in */
	unsigned long placed;   /* the number of its source's place */
	struct copy *next;      /* of its head */
	unsigned long unused[2];
};

static struct
{
	unsigned char *memory;
	unsigned long physical, bytes, serial, hand;
	struct copy *heads[COPY_HEADS];
	/* since the last line */
	unsigned long line_frame, made, made_bytes, frame_made, frame_bytes, frame_us, worst_made, worst_bytes, worst_us, refused;
	unsigned long this_frame;
} copies;

static unsigned long placed[PLACES], placed_count;

void xr_copies_placed(unsigned long address, unsigned long bytes)
{
	unsigned long begin, place;
	const unsigned long size = xbox_pager_copies_from(&begin);

	if (!bytes || address - begin >= size)
		return;
	placed_count++;
	for (place = (address - begin) >> PLACE_SHIFT; place <= (address - begin + bytes - 1) >> PLACE_SHIFT && place < PLACES; place++)
		placed[place] = placed_count;
}

static struct copy *tile(unsigned long at)
{
	return (struct copy *)(copies.memory + at);
}

static struct copy **copy_head(const void *source)
{
	return &copies.heads[((unsigned long)source >> 2 ^ (unsigned long)source >> 12) % COPY_HEADS];
}

static void copy_unlink(struct copy *copy)
{
	struct copy **link = copy_head(copy->source);

	while (*link && *link != copy)
		link = &(*link)->next;
	if (*link)
		*link = copy->next;
	copy->source = NULL;
}

/* a tile of size bytes, over tiles not drawn in the last keep frames; NULL: none in one turn of the hand */
static struct copy *copy_take(unsigned long size, unsigned long frame, unsigned long keep)
{
	unsigned long begin = copies.hand, end = begin, walked = 0;

	while (walked <= copies.bytes)
	{
		struct copy *next;

		if (end - begin >= size)
		{
			if (end - begin - size >= sizeof(struct copy))
			{
				memset(tile(begin + size), 0, sizeof(struct copy));
				tile(begin + size)->size = end - begin - size;
				tile(begin + size)->frame = LONG_AGO(frame);
				end = begin + size;
			}
			tile(begin)->size = end - begin;
			copies.hand = end < copies.bytes ? end : 0;
			return tile(begin);
		}
		if (end >= copies.bytes)
		{
			begin = end = 0;
			continue;
		}
		next = tile(end);
		walked += next->size;
		end += next->size;
		if (frame - next->frame <= keep)
		{
			begin = end;
			continue;
		}
		if (next->source)
			copy_unlink(next);
		/* (what is gathered is one tile of nothing at every step, so the block stays tiled whatever comes next) */
		tile(begin)->source = NULL;
		tile(begin)->frame = LONG_AGO(frame);
		tile(begin)->size = end - begin;
	}
	/* (the tile at the hand may be part of another by now) */
	copies.hand = begin < copies.bytes ? begin : 0;
	return NULL;
}

static void copies_line(unsigned long frame)
{
	if (copies.frame_bytes > copies.worst_bytes)
	{
		copies.worst_made = copies.frame_made;
		copies.worst_bytes = copies.frame_bytes;
		copies.worst_us = copies.frame_us;
	}
	copies.frame_made = copies.frame_bytes = copies.frame_us = 0;
	copies.this_frame = frame;
	if (frame - copies.line_frame < 300)
		return;
	if (copies.made || copies.refused)
	{
		unsigned long at, count = 0, recent = 0, kept = 0;

		for (at = 0; at < copies.bytes; at += tile(at)->size)
			if (tile(at)->source)
			{
				count++;
				kept += tile(at)->size;
				if (frame - tile(at)->frame <= 2)
					recent += tile(at)->size;
			}
		xr_log("copies: %lu made in %lu frames, %lu KB (the most in a frame: %lu, %lu KB, %lu ms); %lu kept, %lu KB, of them %lu KB "
			"drawn now; the block %lu KB; %lu not drawn for want of room", copies.made, frame - copies.line_frame,
			copies.made_bytes / 1024, copies.worst_made, copies.worst_bytes / 1024, copies.worst_us / 1000, count, kept / 1024,
			recent / 1024, copies.bytes / 1024, copies.refused);
	}
	copies.line_frame = frame;
	copies.made = copies.made_bytes = copies.worst_made = copies.worst_bytes = copies.worst_us = copies.refused = 0;
}

const void *xr_copy(const void *data, unsigned long bytes)
{
	static const unsigned short keeps[] = { 900, 90, 1 };
	unsigned long begin, frame, number, size, place, began, turn;
	struct copy *copy, **head;
	const unsigned long from = xbox_pager_copies_from(&begin);

	if ((unsigned long)data - begin >= from || (unsigned long)data - begin >= PLACES << PLACE_SHIFT || !bytes)
		return data;
	frame = xr_frame_count();
	number = xbox_pager_copies(&copies.memory, &copies.physical, &copies.bytes);
	if (number != copies.serial)
	{
		/* another map's block: a tile of nothing */
		memset(copies.heads, 0, sizeof(copies.heads));
		memset(tile(0), 0, sizeof(struct copy));
		tile(0)->size = copies.bytes;
		tile(0)->frame = LONG_AGO(frame);
		copies.hand = 0;
		copies.serial = number;
		xr_log("copies: %lu KB at physical %08lx for the meshes this level is drawn from", copies.bytes / 1024, copies.physical);
	}
	if (frame != copies.this_frame)
		copies_line(frame);
	place = ((unsigned long)data - begin) >> PLACE_SHIFT;
	head = copy_head(data);
	for (copy = *head; copy; copy = copy->next)
	{
		if (copy->source != data || copy->bytes < bytes)
			continue;
		if (copy->placed != placed[place])
		{
			copy_unlink(copy);
			break;
		}
		copy->frame = frame;
		return copy + 1;
	}
	size = (sizeof(struct copy) + bytes + 31UL) & ~31UL;
	copy = NULL;
	for (turn = 0; !copy && turn < 3; turn++)
		copy = copy_take(size, frame, keeps[turn]);
	if (!copy)
	{
		if (copies.refused++ < 6)
			xr_log("copies: no room for %lu bytes at %08lx, frame %lu, the hand at %lu", bytes, (unsigned long)data, frame, copies.hand);
		return NULL;
	}
	began = (unsigned long)nx_microseconds();
	copy->bytes = bytes;
	copy->frame = frame;
	copy->placed = placed[place];
	memcpy(copy + 1, data, bytes);
	copy->source = data;
	copy->next = *head;
	*head = copy;
	/* (the GPU reads it at the next draw; next to the disk's read this costs nothing) */
	xr_write_back_caches();
	if (xr_in_frame())
		xr_state_forget_fetched_vertices();
	copies.frame_us += (unsigned long)nx_microseconds() - began;
	copies.made++;
	copies.frame_made++;
	copies.made_bytes += bytes;
	copies.frame_bytes += bytes;
	return copy + 1;
}

/* a copy's physical address (xr_physical_run); 0: not in the block */
unsigned long xr_copies_physical(const void *memory, unsigned long bytes)
{
	const unsigned long offset = (unsigned long)((const unsigned char *)memory - copies.memory);

	return copies.serial && offset < copies.bytes && bytes <= copies.bytes - offset ? copies.physical + offset : 0;
}
