/*
XR_TEXTURE.C

Textures as the NV2A reads them, and the cache they live in.

The NV2A has three layouts. A texture whose sides are powers of two is
"swizzled": its texels in Morton order (x's and y's bits interleaved, the
longer side's spare bits on top), each mip level straight after the one
before. A block compressed texture (DXT1, 3, 5; powers of two as well) keeps
its blocks in rows, level after level. Any other size is a "linear" texture:
rows of a pitch, one level, addressed in texels and never repeating.

The cache is one contiguous block (the GPU reads physical memory), handed
out first fit in address order. When it is full, the least recently drawn
texture that has an owner to tell (xr_texture_create_evictable: the game's
bitmaps, xr_bitmap.c) goes, unless the frame being built has used it; its
memory is reused only after the GPU has passed the fence that followed its
last draw (the Halo CE device's per-resource fences: the console's GPU runs
a frame behind the CPU). Halo CE's console build worked this way with 12 MB;
here the block starts at 2 MB (xr_set_texture_cache_bytes) because the
console has that much to give until the game's own memory is cut down.
*/

#include <xboxkrnl/xboxkrnl.h>
#include <windows.h>

#include <string.h>

#include "xr_internal.h"

/* (a converted map's textures are wrapped where they lie, a slot each: a level has well over a thousand) */
#define TEXTURE_MAXIMUM 2048
/* a texture's place in the cache, and a linear texture's rows (the retail
runtime's alignments) */
#define TEXTURE_ALIGNMENT 128
#define PITCH_ALIGNMENT 64

/* the texture format register (xr_core.c sends it with the address): the
DMA window in bits 0-1 (1: the first, which pbkit makes span memory), bit 3
the border from the border colour register (without it the console samples
some texels off: the Halo CE device's lesson), the dimensions in bits 4-7,
the format in bits 8-15, the level count in bits 16-19, and the sides'
logarithms in bits 20-23 and 24-27 */
#define FORMAT_WORD_BASE (1UL | 8UL | (2UL << 4))

static const struct
{
	unsigned char swizzled, linear; /* the NV2A's format codes */
	unsigned char bytes;            /* a texel, or a block */
	unsigned char blocks;
} formats[XR_FORMAT_COUNT] =
{
	{ 0x06, 0x12, 4, 0 },  /* A8R8G8B8 */
	{ 0x07, 0x1E, 4, 0 },  /* X8R8G8B8 */
	{ 0x05, 0x11, 2, 0 },  /* R5G6B5 */
	{ 0x02, 0x10, 2, 0 },  /* A1R5G5B5 */
	{ 0x04, 0x1D, 2, 0 },  /* A4R4G4B4 */
	{ 0x00, 0x13, 1, 0 },  /* L8 */
	{ 0x19, 0x1F, 1, 0 },  /* A8 */
	{ 0x01, 0x1B, 1, 0 },  /* AL8 */
	{ 0x1A, 0x20, 2, 0 },  /* A8L8 */
	{ 0x0C, 0x00, 8, 1 },  /* DXT1 */
	{ 0x0E, 0x00, 16, 1 }, /* DXT3 */
	{ 0x0F, 0x00, 16, 1 }, /* DXT5 */
};

static struct
{
	unsigned char *base;
	unsigned long physical, bytes;
	struct xr_texture *lowest;      /* the textures in address order */
	struct xr_texture pool[TEXTURE_MAXIMUM];
	unsigned long used, count, evictions;
} cache;

/* (build 105) the view cache (xr_internal.h): its memory, its textures in address order, and slots of its own in its first
part (the pool's are few for a level's textures and vertex buffers together). given_*: what the pager gave, taken at the
next frame's start; leave: it wants the memory back */
#define VIEW_SLOTS 4096
static struct
{
	unsigned char *base;
	unsigned long physical, bytes;
	struct xr_texture *lowest;
	struct xr_texture *slots;
	unsigned long aged, next, made, made_kb, evicted, refused, deferred;
	/* the time the renderer may still wait for the disk: 2 s at a map's start, then up to an eighth of a second, 2 ms more a
	frame (a turn of the head, a cut in a cutscene: the most of what comes into view is there at once) */
	long patience;
	volatile int on, given, leave;
	unsigned char *given_base;
	unsigned long given_physical, given_bytes;
} view;

int xr_view_cache_on(void)
{
	return view.on;
}

/* where the GPU finds bytes of it (0: not its memory) */
unsigned long xr_view_cache_physical(const void *memory)
{
	const unsigned long offset = (unsigned long)((const unsigned char *)memory - view.base);

	return view.on && offset < view.bytes ? view.physical + offset : 0;
}

/* set when the processor may have written texels into the cache: the next bind writes its caches back first
(xr_core.c xr_state_texture) */
int xr_texture_cache_written;
void xbox_pager_copy_out(void *to, const void *from, unsigned long bytes); /* nx_pager.c */
int xbox_pager_copy_ready(const void *from, unsigned long bytes);
int xbox_pager_copy_start(void *to, const void *from, unsigned long bytes, volatile unsigned char *state);
void xbox_pager_copy_cancel(volatile unsigned char *state);
static unsigned long frame_now(void);

int xr_format_is_blocks(int format)
{
	return format >= 0 && format < XR_FORMAT_COUNT && formats[format].blocks;
}

unsigned long xr_format_bytes(int format)
{
	return format >= 0 && format < XR_FORMAT_COUNT ? formats[format].bytes : 0;
}

static unsigned long log2_of(unsigned long value)
{
	unsigned long result = 0;

	while (value > 1)
	{
		value >>= 1;
		result++;
	}
	return result;
}

static int power_of_two(unsigned long value)
{
	return value && !(value & (value - 1));
}

static unsigned long level_side(unsigned long side, unsigned long level)
{
	side >>= level;
	return side ? side : 1;
}

static unsigned long level_bytes(const struct xr_texture *texture, unsigned long level)
{
	unsigned long width = level_side(texture->width, level), height = level_side(texture->height, level);

	if (texture->linear)
		return texture->pitch * height;
	if (formats[texture->format].blocks)
		return ((width + 3) / 4) * ((height + 3) / 4) * formats[texture->format].bytes;
	return width * height * formats[texture->format].bytes;
}

unsigned char *xr_texture_level(const struct xr_texture *texture, unsigned long level, unsigned long *bytes)
{
	xr_texture_cache_written = 1;
	unsigned char *address = texture->memory;
	unsigned long index;

	if (level >= texture->levels)
		return NULL;
	for (index = 0; index < level; index++)
		address += level_bytes(texture, index);
	if (bytes)
		*bytes = level_bytes(texture, level);
	return address;
}

void xr_swizzle_masks(unsigned long width, unsigned long height, unsigned long *mask_x, unsigned long *mask_y)
{
	unsigned long x = 0, y = 0, bit = 1, index_bit = 1;
	int done;

	/* x takes the lowest bit, then y, in turn while each side still has
	bits; the longer side takes the rest */
	do
	{
		done = 1;
		if (bit < width)
		{
			x |= index_bit;
			index_bit <<= 1;
			done = 0;
		}
		if (bit < height)
		{
			y |= index_bit;
			index_bit <<= 1;
			done = 0;
		}
		bit <<= 1;
	} while (!done);
	*mask_x = x;
	*mask_y = y;
}

/* ---------- the cache */

/* (h3_vbcopy.py) the cache's last 512 KB kept for xr_mesh.c's vertex copies when the cache has 1.5 MB or more:
memory the renderer has had from its start. Disc 60's copies asked the kernel for a block of their own at the
first copy, and on consoles whose kernel had little left by then the main menu's map could no longer be opened
(the "dirty disc" stop). */
#define VERTEX_SPACE_BYTES (512UL * 1024UL)
static struct
{
	unsigned char *memory;
	unsigned long physical, bytes;
} vertex_space;

int xr_texture_cache_vertex_space(unsigned char **memory, unsigned long *physical, unsigned long *bytes)
{
	*memory = vertex_space.memory;
	*physical = vertex_space.physical;
	*bytes = vertex_space.bytes;
	return vertex_space.bytes != 0;
}

/* (main session, 2026-12-03) on a console whose title has 128 MB, 512 KB more after the cache for xr_mesh.c's
normals pool, taken with the cache at the renderer's start. The pool was asked of the kernel at the first shaded draw
(256 KB on disc 66, 512 KB since every object is shaded), and a kernel with little left by then is how disc 60's vertex
copies stopped the main menu's map from opening. */
/* (build 81) 1 MB: The Covenant's scenes need more than 512 KB of normals (xr_mesh.c). And the test of a 128 MB
title is also the pool's: since the pool moved into memory the kernel does not manage, nx_physical_top says 64 MB on
those consoles and they had none of this space (the normals were the kernel's 256 KB, asked at the first shaded draw). */
#define NORMAL_SPACE_BYTES (1024UL * 1024UL)
unsigned long nx_physical_top(void);
static int large_memory_title(void)
{
	return nx_physical_top() > 0x4000000UL || xbox_pool_leaves_low_memory();
}
static struct
{
	unsigned char *memory;
	unsigned long physical, bytes;
} normal_space;

int xr_texture_cache_normal_space(unsigned char **memory, unsigned long *physical, unsigned long *bytes)
{
	*memory = normal_space.memory;
	*physical = normal_space.physical;
	*bytes = normal_space.bytes;
	return normal_space.bytes != 0;
}

int xr_texture_cache_start(unsigned long bytes)
{
	unsigned long extra;

	if (cache.base)
		return 1;
	bytes = (bytes + 0xfffUL) & ~0xfffUL;
	/* ordinary cached memory, not write-combined like the push buffer:
	swizzling scatters its writes, which write combining makes slow, and on
	this bus a device's reads see what the processor's cache still holds
	(the same holds for the game's own memory under xr_texture_wrap). If a
	console ever shows stale texels, this flag is the first thing to try. */
	extra = large_memory_title() ? NORMAL_SPACE_BYTES : 0;
	cache.base = nx_physical_alloc(bytes + extra, 0xffffffffUL, 4096, PAGE_READWRITE);
	if (!cache.base && extra)
	{
		extra = 0;
		cache.base = nx_physical_alloc(bytes, 0xffffffffUL, 4096, PAGE_READWRITE);
	}
	if (!cache.base)
		return 0;
	cache.physical = nx_physical_address(cache.base);
	cache.bytes = bytes;
	xr_log("texture cache: %lu KB at physical %08lx", bytes / 1024, cache.physical);
	if (extra)
	{
		normal_space.memory = cache.base + bytes;
		normal_space.physical = cache.physical + bytes;
		normal_space.bytes = extra;
		xr_log("texture cache: %lu KB more after it for the objects' normals (xr_mesh.c)", extra / 1024);
	}
	/* (h3_vbcopy.py) its last 512 KB for the vertex copies */
	if (bytes >= 1536UL * 1024UL)
	{
		cache.bytes = bytes - VERTEX_SPACE_BYTES;
		vertex_space.memory = cache.base + cache.bytes;
		vertex_space.physical = cache.physical + cache.bytes;
		vertex_space.bytes = VERTEX_SPACE_BYTES;
		xr_log("texture cache: its last %lu KB kept for vertex copies (xr_mesh.c)", VERTEX_SPACE_BYTES / 1024);
	}
	return 1;
}

unsigned long xr_texture_cache_bytes(void)
{
	return cache.bytes;
}

void xr_texture_cache_usage(unsigned long *bytes, unsigned long *count, unsigned long *evictions)
{
	*bytes = cache.used;
	*count = cache.count;
	*evictions = cache.evictions;
}

static int view_slot_wanted;

static struct xr_texture *free_slot(void)
{
	static unsigned long next;
	unsigned long tries;

	/* (the view cache's own first: only what it can evict is asked for with them, create()) */
	if (view_slot_wanted && view.on)
	{
		for (tries = 0; tries < VIEW_SLOTS; tries++)
		{
			struct xr_texture *texture = &view.slots[(view.next + tries) % VIEW_SLOTS];

			if (!texture->in_use)
			{
				view.next = (view.next + tries + 1) % VIEW_SLOTS;
				memset(texture, 0, sizeof(*texture));
				return texture;
			}
		}
		return NULL;
	}

	for (tries = 0; tries < TEXTURE_MAXIMUM; tries++)
	{
		struct xr_texture *texture = &cache.pool[(next + tries) % TEXTURE_MAXIMUM];

		if (!texture->in_use)
		{
			next = (next + tries + 1) % TEXTURE_MAXIMUM;
			memset(texture, 0, sizeof(*texture));
			return texture;
		}
	}
	return NULL;
}

/* the first gap of this many bytes, and the texture below it (NULL: none) */
static unsigned char *find_room_in(int region, unsigned long bytes, struct xr_texture **below)
{
	unsigned char *const base = region ? view.base : cache.base, *cursor = base;
	const unsigned long size = region ? view.bytes : cache.bytes;
	struct xr_texture *previous = NULL, *texture;

	for (texture = region ? view.lowest : cache.lowest; texture; previous = texture, texture = texture->higher)
	{
		if ((unsigned long)(texture->memory - cursor) >= bytes)
			break;
		cursor = texture->memory + texture->bytes;
	}
	if (!texture && (unsigned long)(base + size - cursor) < bytes)
		return NULL;
	*below = previous;
	return cursor;
}

/* (the view cache's memory is for what can be evicted: the pager takes it back) */
static unsigned char *find_room(unsigned long bytes, struct xr_texture **below, int evictable, int *region)
{
	unsigned char *memory;

	/* (the cache's own is left to what cannot be evicted: the water's ripples, the skies) */
	*region = view.on && evictable;
	memory = find_room_in(*region, bytes, below);
	return memory;
}

static void unlink_texture(struct xr_texture *texture)
{
	if (texture->lower)
		texture->lower->higher = texture->higher;
	else if (texture->region && view.lowest == texture)
		view.lowest = texture->higher;
	else if (cache.lowest == texture)
		cache.lowest = texture->higher;
	if (texture->higher)
		texture->higher->lower = texture->lower;
	texture->lower = texture->higher = NULL;
	if (texture->bytes)
	{
		cache.used -= texture->bytes;
		cache.count--;
	}
}

/* frames are numbered from 1 here, so that 0 is "never drawn" */
static unsigned long frame_now(void)
{
	return xr_frame_count() + 1;
}

/* the least recently drawn texture that may go; 0 when none may */
static int evict_one(void)
{
	struct xr_texture *texture, *oldest = NULL;

	for (texture = cache.lowest; texture; texture = texture->higher)
	{
		/* not one made or drawn for the frame being built: its draws are
		in the push buffer, or about to be */
		if (!texture->owner || texture->used_frame == frame_now())
			continue;
		if (!oldest || texture->used_frame < oldest->used_frame)
			oldest = texture;
	}
	if (!oldest)
		return 0;
	/* the GPU may still be drawing with it */
	xr_fence_wait(oldest->fence);
	*oldest->owner = NULL;
	unlink_texture(oldest);
	oldest->in_use = 0;
	cache.evictions++;
	return 1;
}

static void evict(struct xr_texture *texture)
{
	if (texture->loading)
		xbox_pager_copy_cancel(&texture->loading);
	xr_fence_wait(texture->fence);
	*texture->owner = NULL;
	unlink_texture(texture);
	texture->in_use = 0;
	cache.evictions++;
	view.evicted++;
}

/* The view cache: room for bytes by putting out neighbours, the run of them whose most recently drawn one was drawn
longest ago (one at a time from the oldest leaves holes of a texture's size, and a mesh's vertices are a hundred of
those). 0: what this frame draws is in the way everywhere. */
static int view_make_room(unsigned long bytes)
{
	struct xr_texture *first, *best = NULL;
	unsigned long best_used = 0xffffffffUL, now = frame_now();

	for (first = view.lowest; first; first = first->higher)
	{
		unsigned char *const from = first->lower ? first->lower->memory + first->lower->bytes : view.base;
		struct xr_texture *last = first;
		unsigned long used = 0;

		for (;;)
		{
			unsigned char *end;

			if (!last->owner || last->used_frame == now || last->loading)
			{
				used = 0xffffffffUL;
				break;
			}
			if (last->used_frame > used)
				used = last->used_frame;
			if (used >= best_used)
				break;
			end = last->higher ? last->higher->memory : view.base + view.bytes;
			if ((unsigned long)(end - from) >= bytes)
				break;
			if (!(last = last->higher))
			{
				used = 0xffffffffUL;
				break;
			}
		}
		if (used < best_used)
		{
			best_used = used;
			best = first;
		}
	}
	if (!best)
		return 0;
	{
		unsigned char *const from = best->lower ? best->lower->memory + best->lower->bytes : view.base;

		while (best)
		{
			struct xr_texture *const higher = best->higher;
			unsigned char *const end = higher ? higher->memory : view.base + view.bytes;

			evict(best);
			if ((unsigned long)(end - from) >= bytes)
				break;
			best = higher;
		}
	}
	return 1;
}

/* a slot for a texture of an owner (evictable) or none */
static struct xr_texture *slot_for(struct xr_texture **owner)
{
	struct xr_texture *texture;

	view_slot_wanted = owner != NULL;
	texture = free_slot();
	if (!texture)
	{
		/* (every slot taken: one eviction frees one) */
		if (view_slot_wanted && view.on)
		{
			struct xr_texture *oldest = NULL, *at;

			for (at = view.lowest; at; at = at->higher)
				if (at->used_frame != frame_now() && !at->loading && (!oldest || at->used_frame < oldest->used_frame))
					oldest = at;
			if (oldest)
			{
				evict(oldest);
				texture = free_slot();
			}
		}
		else if (evict_one())
			texture = free_slot();
	}
	view_slot_wanted = 0;
	return texture;
}

/* memory of the cache for a slot, and its place in the list; 0: no room */
static int place(struct xr_texture *texture, unsigned long bytes, struct xr_texture **owner)
{
	struct xr_texture *below = NULL, **lowest;
	unsigned char *memory;
	int region = 0;

	while (!(memory = find_room(bytes, &below, owner != NULL, &region)))
	{
		if (view.on && owner ? !view_make_room(bytes) : !evict_one())
			return 0;
	}
	texture->memory = memory;
	texture->bytes = bytes;
	texture->region = (unsigned char)region;
	texture->physical = region ? view.physical + (unsigned long)(memory - view.base) :
		cache.physical + (unsigned long)(memory - cache.base);
	if (region)
		xbox_pager_view_take(texture->physical, bytes);
	texture->owner = owner;
	/* (made for the frame being built: not evicted before its first draw) */
	texture->used_frame = frame_now();
	lowest = region ? &view.lowest : &cache.lowest;
	texture->lower = below;
	texture->higher = below ? below->higher : *lowest;
	if (below)
		below->higher = texture;
	else
		*lowest = texture;
	if (texture->higher)
		texture->higher->lower = texture;
	texture->in_use = 1;
	cache.used += bytes;
	cache.count++;
	view.made++;
	view.made_kb += bytes >> 10;
	return 1;
}

struct xr_texture *xr_texture_create_block(unsigned long bytes, struct xr_texture **owner)
{
	struct xr_texture *texture = view.on && owner ? slot_for(owner) : NULL;

	if (!texture)
		return NULL;
	texture->block = 1;
	if (place(texture, (bytes + TEXTURE_ALIGNMENT - 1) & ~(unsigned long)(TEXTURE_ALIGNMENT - 1), owner))
		return texture;
	view.refused++;
	return NULL;
}

void xr_view_cache_load(struct xr_texture *texture, const void *from, unsigned long bytes)
{
	if (view.on && !xbox_pager_copy_ready(from, bytes))
	{
		if (view.patience <= 0 && xbox_pager_copy_start(texture->memory, from, bytes, &texture->loading))
		{
			view.deferred++;
			return;
		}
		{
			const unsigned long long began = nx_microseconds();

			xbox_pager_copy_out(texture->memory, from, bytes);
			view.patience -= (long)(nx_microseconds() - began);
		}
	}
	else
		xbox_pager_copy_out(texture->memory, from, bytes);
	xr_texture_cache_written = 1;
}

void xr_texture_keep(struct xr_texture *texture)
{
	texture->used_frame = frame_now();
}

/* ---------- the view cache's memory, given and taken back (nx_pager.c, the game's thread) */

void xr_view_cache_begin(void *memory, unsigned long physical, unsigned long bytes)
{
	view.given_base = memory;
	view.given_physical = physical;
	view.given_bytes = bytes;
	view.leave = 0;
	view.given = 1;
}

static void view_drop(void)
{
	unsigned long index;

	view.given = 0;
	if (!view.on)
		return;
	xr_mesh_streamed(0, 0xffffffffUL);
	while (view.lowest)
		evict(view.lowest);
	for (index = 0; index < VIEW_SLOTS; index++)
		if (view.slots[index].in_use)
			evict(&view.slots[index]);
	view.on = 0;
	xr_log("view cache: given up");
}

/* the memory goes back to the pager: dropped by the renderer's thread at its next frame, or, when no frame comes (a
map's load draws none), here */
void xr_view_cache_end(void)
{
	int waited;

	view.leave = 1;
	for (waited = 0; view.on && waited < 60; waited++)
		Sleep(5);
	if (view.on || view.given)
		view_drop();
	view.leave = 0;
}

/* (build 105) The view cache's memory that nothing is in goes to the pager's frames (nx_pager.c), but for its lowest
VIEW_RESERVE_BYTES, where the next placements land first; and, while the pager reads from the disk, what was not drawn
for VIEW_KEEP_MS to twice that goes too, a few at a time: a page of the game's stays that long only when it is used.
HALO3_XBOX_VIEW_LEND=0: neither. */
#define VIEW_RESERVE_BYTES 0xC0000L
#define VIEW_KEEP_MS 15000UL
#define VIEW_RANGES 48
static void view_lend(void)
{
	static int wanted = -1;
	static unsigned long mark, marked_at, marked_frame, reads;
	static unsigned long ranges[2 * VIEW_RANGES];
	const unsigned long now = GetTickCount();
	struct xr_texture *texture, *higher;
	unsigned char *cursor = view.base;
	unsigned long count = 0;
	long reserve = VIEW_RESERVE_BYTES;

	if (wanted < 0)
	{
		const char *setting = port_xbox_getenv("HALO3_XBOX_VIEW_LEND");

		wanted = !(setting && setting[0] == '0');
	}
	if (!wanted)
		return;
	if (now - marked_at >= VIEW_KEEP_MS)
	{
		const unsigned long all = xbox_pager_reads();

		/* (mark: the frame up to which a last draw is too long ago; 0: the disk is quiet, or a new map) */
		mark = marked_frame && frame_now() > marked_frame && all >= reads + 30 && now - marked_at < 4 * VIEW_KEEP_MS ? marked_frame : 0;
		reads = all;
		marked_frame = frame_now();
		marked_at = now;
	}
	if (mark)
	{
		int gone = 0;

		for (texture = view.lowest; texture && gone < 8; texture = higher)
		{
			higher = texture->higher;
			if (texture->owner && !texture->loading && texture->used_frame < mark)
			{
				evict(texture);
				view.aged++;
				gone++;
			}
		}
	}
	for (texture = view.lowest; ; texture = texture->higher)
	{
		unsigned char *const end = texture ? texture->memory : view.base + view.bytes;
		long gap = (long)(end - cursor);

		if (gap > 0 && reserve > 0)
		{
			const long kept = gap < reserve ? gap : reserve;

			cursor += kept;
			gap -= kept;
			reserve -= kept;
		}
		if (gap >= 0x8000 && count < VIEW_RANGES)
		{
			ranges[2 * count] = view.physical + (unsigned long)(cursor - view.base);
			ranges[2 * count + 1] = view.physical + (unsigned long)(end - view.base);
			count++;
		}
		if (!texture)
			break;
		cursor = texture->memory + texture->bytes;
	}
	xbox_pager_view_free(ranges, count);
}

void xr_view_cache_service(void)
{
	static unsigned long reported;

	if (view.leave)
	{
		view_drop();
		return;
	}
	if (view.given && !view.on)
	{
		const unsigned long slots = (VIEW_SLOTS * sizeof(struct xr_texture) + 4095) & ~4095UL;

		view.given = 0;
		if (view.given_bytes < slots + 0x100000UL)
			return;
		view.slots = (struct xr_texture *)view.given_base;
		memset(view.slots, 0, slots);
		view.base = view.given_base + slots;
		view.physical = view.given_physical + slots;
		view.bytes = view.given_bytes - slots;
		view.lowest = NULL;
		view.next = view.made = view.made_kb = view.evicted = view.refused = 0;
		view.deferred = 0;
		view.patience = 2000000;
		view.on = 1;
		xr_log("view cache: %lu KB at physical %08lx for the textures and vertices in view, %d slots", view.bytes / 1024,
			view.physical, VIEW_SLOTS);
	}
	if (view.on && xr_frame_count() % 32 == 0)
		view_lend();
	view.patience += 2000;
	if (view.patience > 120000 && xr_frame_count() % 64 == 0)
		view.patience = 120000;
	if (view.on && xr_frame_count() - reported >= 300)
	{
		struct xr_texture *texture;
		unsigned long textures = 0, texture_kb = 0, blocks = 0, block_kb = 0, now_kb = 0, now = frame_now();

		reported = xr_frame_count();
		for (texture = view.lowest; texture; texture = texture->higher)
		{
			if (texture->block)
			{
				blocks++;
				block_kb += texture->bytes >> 10;
			}
			else
			{
				textures++;
				texture_kb += texture->bytes >> 10;
			}
			if (texture->used_frame + 1 >= now)
				now_kb += texture->bytes >> 10;
		}
		xr_log("view cache: %lu textures (%lu KB) and %lu vertex buffers (%lu KB) of %lu KB, %lu KB drawn last frame; since "
			"the last line %lu made (%lu KB; %lu by the loader), %lu put out (%lu not drawn for long), %lu found no room", textures,
			texture_kb, blocks, block_kb, view.bytes / 1024, now_kb, view.made, view.made_kb, view.deferred, view.evicted, view.aged,
			view.refused);
		view.aged = view.deferred = view.made = view.made_kb = view.evicted = view.refused = 0;
	}
}

static struct xr_texture *create(unsigned long width, unsigned long height, unsigned long levels, int format,
	struct xr_texture **owner)
{
	struct xr_texture *texture;
	unsigned long bytes = 0, level, most_levels;

	if (!cache.base || format < 0 || format >= XR_FORMAT_COUNT || !width || !height || width > 4096 || height > 4096)
		return NULL;
	texture = slot_for(owner);
	if (!texture)
		return NULL;
	texture->width = (unsigned short)width;
	texture->height = (unsigned short)height;
	texture->format = (unsigned char)format;
	texture->linear = !(power_of_two(width) && power_of_two(height));
	if (texture->linear)
	{
		/* (no block format has a linear layout on the NV2A) */
		if (formats[format].blocks)
			return NULL;
		levels = 1;
		texture->pitch = (width * formats[format].bytes + PITCH_ALIGNMENT - 1) & ~(unsigned long)(PITCH_ALIGNMENT - 1);
	}
	most_levels = log2_of(width > height ? width : height) + 1;
	if (levels < 1)
		levels = 1;
	if (levels > most_levels)
		levels = most_levels;
	texture->levels = (unsigned char)levels;
	for (level = 0; level < levels; level++)
		bytes += level_bytes(texture, level);
	bytes = (bytes + TEXTURE_ALIGNMENT - 1) & ~(unsigned long)(TEXTURE_ALIGNMENT - 1);
	if (!place(texture, bytes, owner))
	{
		static int reports;

		if (reports++ < 8)
			xr_log("texture cache: no room for %lux%lu (%lu KB): %lu KB of %lu in use, %lu textures", width, height,
				bytes / 1024, cache.used / 1024, (cache.bytes + (view.on ? view.bytes : 0)) / 1024, cache.count);
		return NULL;
	}
	if (texture->linear)
		texture->format_word = FORMAT_WORD_BASE | ((unsigned long)formats[format].linear << 8) | (1UL << 16);
	else
		texture->format_word = FORMAT_WORD_BASE | ((unsigned long)formats[format].swizzled << 8) | (levels << 16) |
			(log2_of(width) << 20) | (log2_of(height) << 24);
	return texture;
}

struct xr_texture *xr_texture_create(unsigned long width, unsigned long height, unsigned long levels, int format)
{
	return create(width, height, levels, format, NULL);
}

struct xr_texture *xr_texture_create_evictable(unsigned long width, unsigned long height, unsigned long levels,
	int format, struct xr_texture **owner)
{
	return create(width, height, levels, format, owner);
}

struct xr_texture *xr_texture_wrap(const void *texels, unsigned long width, unsigned long height, unsigned long pitch,
	int format)
{
	struct xr_texture *texture;
	unsigned long physical;

	if (!texels || format < 0 || format >= XR_FORMAT_COUNT || formats[format].blocks || !width || !height ||
		width > 4096 || height > 4096 || pitch < width * formats[format].bytes || pitch > 0xffff)
		return NULL;
	/* The GPU reads physical memory: the rows must be one run of it, where
	the GPU reaches (xr_core.c). That turns away ordinary heap memory and the
	console layer's scratch window, where the game's unused render surfaces
	live. */
	physical = xr_physical_run(texels, pitch * height);
	if (!physical)
		return NULL;
	texture = free_slot();
	if (!texture)
		return NULL;
	texture->width = (unsigned short)width;
	texture->height = (unsigned short)height;
	texture->format = (unsigned char)format;
	texture->levels = 1;
	texture->linear = 1;
	texture->wrapped = 1;
	texture->pitch = pitch;
	texture->memory = (unsigned char *)texels;
	texture->physical = physical;
	texture->format_word = FORMAT_WORD_BASE | ((unsigned long)formats[format].linear << 8) | (1UL << 16);
	texture->in_use = 1;
	return texture;
}

/* A whole texture in the NV2A's own layout, where it lies: sides that are powers of two, swizzled or in blocks,
its levels one straight after another (the layout create() gives its own). The console's map converter writes
the maps' textures this way (port/xbox/tools/h3x_resources.py), so that a texture is drawn from the page the
resource pager read it into: nothing is converted and the texture cache holds no second copy. */
struct xr_texture *xr_texture_wrap_levels(const void *texels, unsigned long width, unsigned long height, unsigned long levels,
	int format)
{
	struct xr_texture *texture, layout;
	unsigned long physical, bytes = 0, level, most_levels;

	if (!texels || format < 0 || format >= XR_FORMAT_COUNT || !power_of_two(width) || !power_of_two(height) ||
		width > 4096 || height > 4096)
		return NULL;
	most_levels = log2_of(width > height ? width : height) + 1;
	if (levels < 1)
		levels = 1;
	if (levels > most_levels)
		levels = most_levels;
	memset(&layout, 0, sizeof(layout));
	layout.width = (unsigned short)width;
	layout.height = (unsigned short)height;
	layout.format = (unsigned char)format;
	for (level = 0; level < levels; level++)
		bytes += level_bytes(&layout, level);
	physical = xr_physical_run(texels, bytes);
	if (!physical)
		return NULL;
	texture = free_slot();
	if (!texture)
		return NULL;
	texture->width = (unsigned short)width;
	texture->height = (unsigned short)height;
	texture->format = (unsigned char)format;
	texture->levels = (unsigned char)levels;
	texture->wrapped = 1;
	texture->memory = (unsigned char *)texels;
	texture->physical = physical;
	texture->format_word = FORMAT_WORD_BASE | ((unsigned long)formats[format].swizzled << 8) | (levels << 16) |
		(log2_of(width) << 20) | (log2_of(height) << 24);
	texture->in_use = 1;
	return texture;
}

/* (h3_texcopy.py) A whole texture in the layout xr_texture_wrap_levels takes, copied into the cache: for a map's
texture whose memory is not one run of physical memory the GPU reaches (on a console whose kernel manages 128 MB the
game's pool is several pieces, and a texture read across a join was left out: the trees on real hardware). The
levels larger than side are skipped; they come first, one after another, as create() lays its own out. */
struct xr_texture *xr_texture_copy_levels(const void *texels, unsigned long width, unsigned long height,
	unsigned long levels, int format, unsigned long side, struct xr_texture **owner)
{
	struct xr_texture *texture, layout;
	const unsigned char *from = (const unsigned char *)texels;
	unsigned long first = 0, level, most_levels, bytes = 0;

	if (!texels || format < 0 || format >= XR_FORMAT_COUNT || !power_of_two(width) || !power_of_two(height) ||
		width > 4096 || height > 4096)
		return NULL;
	most_levels = log2_of(width > height ? width : height) + 1;
	if (levels < 1)
		levels = 1;
	if (levels > most_levels)
		levels = most_levels;
	memset(&layout, 0, sizeof(layout));
	layout.width = (unsigned short)width;
	layout.height = (unsigned short)height;
	layout.format = (unsigned char)format;
	while (side && first + 1 < levels && (level_side(width, first) > side || level_side(height, first) > side))
	{
		from += level_bytes(&layout, first);
		first++;
	}
	texture = create(level_side(width, first), level_side(height, first), levels - first, format, owner);
	if (!texture)
		return NULL;
	/* (create() keeps the sides of a power of two: its levels are the source's from the first on) */
	for (level = 0; level < texture->levels; level++)
		bytes += level_bytes(texture, level);
	xr_view_cache_load(texture, from, bytes);
	return texture;
}

/* (h3_texcopy.py) one level of plain rows (what xr_texture_wrap takes), copied into the cache likewise */
struct xr_texture *xr_texture_copy_rows(const void *texels, unsigned long width, unsigned long height,
	unsigned long pitch, int format, struct xr_texture **owner)
{
	struct xr_texture *texture;
	const unsigned char *from = (const unsigned char *)texels;
	unsigned long row, row_bytes;

	if (!texels || format < 0 || format >= XR_FORMAT_COUNT || formats[format].blocks || !width || !height ||
		width > 4096 || height > 4096 || pitch < width * formats[format].bytes)
		return NULL;
	/* (a texture whose sides are powers of two would be swizzled in the cache: not these rows) */
	if (power_of_two(width) && power_of_two(height))
		return NULL;
	texture = create(width, height, 1, format, owner);
	if (!texture)
		return NULL;
	row_bytes = width * formats[format].bytes;
	for (row = 0; row < height; row++)
		xbox_pager_copy_out(texture->memory + row * texture->pitch, from + row * pitch, row_bytes);
	xr_texture_cache_written = 1;
	return texture;
}

void xr_texture_destroy(struct xr_texture *texture)
{
	if (!texture || !texture->in_use)
		return;
	if (texture->loading)
		xbox_pager_copy_cancel(&texture->loading);
	/* its memory is free for the next texture: not while the GPU draws
	with it. (AUDIT 72: a texture wrapped where its texels lie owns no cache
	memory: no wait, which drained the GPU mid-frame) */
	if (!texture->wrapped)
	{
		xr_fence_wait(texture->fence);
		unlink_texture(texture);
	}
	texture->in_use = 0;
}

void xr_texture_touch(struct xr_texture *texture)
{
	texture->used_frame = frame_now();
	texture->fence = xr_fence_after_draws();
}

unsigned long xr_texture_width(const struct xr_texture *texture)
{
	return texture ? texture->width : 0;
}

unsigned long xr_texture_height(const struct xr_texture *texture)
{
	return texture ? texture->height : 0;
}

/* ---------- writing texels */

void xr_texture_write_row(struct xr_texture *texture, unsigned long level, unsigned long y, const void *texels)
{
	xr_texture_cache_written = 1;
	unsigned long width, bytes, mask_x, mask_y, offset_x = 0, offset_y = 0, bit, x;
	unsigned char *destination;

	if (!texture || !texels || texture->wrapped || level >= texture->levels || formats[texture->format].blocks)
		return;
	destination = xr_texture_level(texture, level, NULL);
	width = level_side(texture->width, level);
	bytes = formats[texture->format].bytes;
	if (y >= level_side(texture->height, level))
		return;
	if (texture->linear)
	{
		memcpy(destination + y * texture->pitch, texels, width * bytes);
		return;
	}
	xr_swizzle_masks(width, level_side(texture->height, level), &mask_x, &mask_y);
	/* y's bits into the index bits the mask gives them, lowest first */
	for (bit = 1; mask_y >= bit && bit; bit <<= 1)
	{
		if (mask_y & bit)
		{
			if (y & 1)
				offset_y |= bit;
			y >>= 1;
		}
	}
	switch (bytes)
	{
	case 1:
		for (x = 0; x < width; x++)
		{
			destination[offset_x | offset_y] = ((const unsigned char *)texels)[x];
			offset_x = (offset_x - mask_x) & mask_x;
		}
		break;
	case 2:
		for (x = 0; x < width; x++)
		{
			((unsigned short *)destination)[offset_x | offset_y] = ((const unsigned short *)texels)[x];
			offset_x = (offset_x - mask_x) & mask_x;
		}
		break;
	default:
		for (x = 0; x < width; x++)
		{
			((unsigned long *)destination)[offset_x | offset_y] = ((const unsigned long *)texels)[x];
			offset_x = (offset_x - mask_x) & mask_x;
		}
		break;
	}
}

void xr_texture_write(struct xr_texture *texture, unsigned long level, const void *texels, unsigned long pitch)
{
	xr_texture_cache_written = 1;
	const unsigned char *source = texels;
	unsigned long width, height, bytes, row, mask_x, mask_y, offset_x, offset_y, x;
	unsigned char *destination;

	if (!texture || !texels || texture->wrapped || level >= texture->levels)
		return;
	/* (a texture drawn before and written again: the GPU first) */
	if (texture->fence && !xr_fence_passed(texture->fence))
		xr_fence_wait(texture->fence);
	destination = xr_texture_level(texture, level, NULL);
	width = level_side(texture->width, level);
	height = level_side(texture->height, level);
	bytes = formats[texture->format].bytes;
	if (texture->linear)
	{
		for (row = 0; row < height; row++)
			memcpy(destination + row * texture->pitch, source + row * pitch, width * bytes);
		return;
	}
	if (formats[texture->format].blocks)
	{
		unsigned long row_bytes = ((width + 3) / 4) * bytes;

		for (row = 0; row < (height + 3) / 4; row++)
			memcpy(destination + row * row_bytes, source + row * pitch, row_bytes);
		return;
	}
	xr_swizzle_masks(width, height, &mask_x, &mask_y);
	offset_y = 0;
	for (row = 0; row < height; row++)
	{
		offset_x = 0;
		switch (bytes)
		{
		case 1:
			for (x = 0; x < width; x++)
			{
				destination[offset_x | offset_y] = source[x];
				offset_x = (offset_x - mask_x) & mask_x;
			}
			break;
		case 2:
			for (x = 0; x < width; x++)
			{
				((unsigned short *)destination)[offset_x | offset_y] = ((const unsigned short *)source)[x];
				offset_x = (offset_x - mask_x) & mask_x;
			}
			break;
		default:
			for (x = 0; x < width; x++)
			{
				((unsigned long *)destination)[offset_x | offset_y] = ((const unsigned long *)source)[x];
				offset_x = (offset_x - mask_x) & mask_x;
			}
			break;
		}
		offset_y = (offset_y - mask_y) & mask_y;
		source += pitch;
	}
}

/* h3_fx: cube maps */
/* ---------- cube maps (the water's sky: xr_water.c)

Six square faces, each a swizzled texture with its levels, one after another (+x, -x, +y, -y, +z, -z; a face's
bytes rounded up to 128, the retail runtime's alignment); bit 2 of the format register says so. Never evicted.
Not block compressed, sides powers of two. */

static unsigned long cube_face_bytes(const struct xr_texture *texture)
{
	unsigned long bytes = 0, level;

	for (level = 0; level < texture->levels; level++)
		bytes += level_bytes(texture, level);
	return (bytes + TEXTURE_ALIGNMENT - 1) & ~(unsigned long)(TEXTURE_ALIGNMENT - 1);
}

struct xr_texture *xr_texture_create_cube(unsigned long side, unsigned long levels, int format)
{
	struct xr_texture *texture;
	unsigned long bytes, most_levels;

	if (!cache.base || format < 0 || format >= XR_FORMAT_COUNT || formats[format].blocks || !power_of_two(side) ||
		side > 512)
		return NULL;
	texture = slot_for(NULL);
	if (!texture)
		return NULL;
	texture->width = texture->height = (unsigned short)side;
	texture->format = (unsigned char)format;
	most_levels = log2_of(side) + 1;
	if (levels < 1)
		levels = 1;
	if (levels > most_levels)
		levels = most_levels;
	texture->levels = (unsigned char)levels;
	bytes = 6 * cube_face_bytes(texture);
	if (!place(texture, bytes, NULL))
		return NULL;
	texture->format_word = FORMAT_WORD_BASE | 4UL | ((unsigned long)formats[format].swizzled << 8) | (levels << 16) |
		(log2_of(side) << 20) | (log2_of(side) << 24);
	return texture;
}

/* where a face's level is, as the CPU addresses it (its texels swizzled); NULL past the texture's faces or levels */
unsigned char *xr_texture_cube_level(const struct xr_texture *texture, unsigned long face, unsigned long level)
{
	unsigned char *address;
	unsigned long index;

	if (!texture || !(texture->format_word & 4UL) || face >= 6 || level >= texture->levels)
		return NULL;
	xr_texture_cache_written = 1;
	address = texture->memory + face * cube_face_bytes(texture);
	for (index = 0; index < level; index++)
		address += level_bytes(texture, index);
	return address;
}
/* h3_fx: end of cube maps */

void xr_texture_over(struct xr_texture *texture, unsigned long physical, unsigned long width, unsigned long height,
	unsigned long pitch)
{
	memset(texture, 0, sizeof(*texture));
	texture->physical = physical;
	texture->format_word = 0x29UL | 0x12UL << 8 | 1UL << 16;
	texture->width = (unsigned short)width;
	texture->height = (unsigned short)height;
	texture->format = XR_FORMAT_A8R8G8B8;
	texture->levels = 1;
	texture->linear = 1;
	texture->wrapped = 1;
	texture->pitch = pitch;
	texture->in_use = 1;
}
