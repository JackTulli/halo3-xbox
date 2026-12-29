/*
NX_PAGER.C

The hard disk as memory for a console of 64 MB, and the census that measured whether that was worth doing
(port/xbox/SMALL_CONSOLE.md, "A level on 64 MB").

The census (HALO3_XBOX_PAGE_CENSUS=<milliseconds a sample>, off by default): which 4 KB pages of four ranges the
processor touches, from the page table entries' accessed and dirty bits. Each sample reads the bits, clears them and
flushes the translations, so the next touch of a page sets its bit again. The ranges:

- the map's tags, the pool's last block (stage 5, at the window's top), from the moment they are loaded;
- the program's code, the XBE's first executable section, in the kernel's own page tables (their accessed bits are
  not used by the kernel; the dirty bits are left alone there);
- the page cache's block (stage 6): the processor's touches only, since the GPU reads by physical address;
- the rest of the pool below it (the game state, the runtime state, the shell's, the network's and the interface's
  blocks, the language pack): accessed bits only, since the game state's copy to its mirror reads the dirty bits
  (nx_kernel.c xbox_mirror_copy).

For every range, every ten seconds, a line: the pages touched in one sample (on average, and the most), in the ten s,
the pages touched for the first time, the pages ever touched, the pages written; and how many pages would have had to
be read back from the disk had the range had only 0.5, 1, 2 ... 12 MB of memory, least recently used out. That last
is from each touch's reuse distance at the sample's granularity: the number of other pages touched since the page's
own previous touch (a page touched in the same sample counts as more recent), so it errs on the side of more reads.
Every map's tags start the census over.
*/

#include <xboxkrnl/xboxkrnl.h>
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nx.h"
#include "xbox_memory.h"

#define PAGER_PTE_BASE 0xC0000000UL
#define PAGER_PDE_BASE 0xC0300000UL
#define PAGER_PRESENT 0x001UL
#define PAGER_ACCESSED 0x020UL
#define PAGER_DIRTY 0x040UL
#define PAGER_LARGE 0x080UL
#define PAGER_GLOBAL 0x100UL

static volatile unsigned long *pager_pde(unsigned long address)
{
	return (volatile unsigned long *)(PAGER_PDE_BASE + ((address >> 22) << 2));
}

static volatile unsigned long *pager_pte(unsigned long address)
{
	return (volatile unsigned long *)(PAGER_PTE_BASE + ((address >> 12) << 2));
}

static void pager_flush_page(unsigned long address)
{
	__asm__ __volatile__("invlpg (%0)" : : "r"(address) : "memory");
}

static void pager_flush_all(void)
{
	unsigned long directory;

	__asm__ __volatile__("movl %%cr3, %0\n\tmovl %0, %%cr3" : "=&r"(directory) : : "memory");
}

/* ---------- the census */

#define CENSUS_SAMPLES 4096
/* reuse distances in steps of 256 KB, up to 32 MB */
#define CENSUS_STEP_PAGES 64
#define CENSUS_STEPS 128

struct census
{
	const char *name;
	unsigned long begin, pages;
	int clear_dirty;
	unsigned short *last;            /* the sample of each page's last touch; 0: none yet */
	unsigned char *written;          /* each page ever written (a byte a page) */
	unsigned long *touched;          /* this sample's pages: index << 12 | previous sample */
	unsigned long touched_count;
	unsigned long tree[CENSUS_SAMPLES + 1]; /* pages by the sample of their last touch (a Fenwick tree) */
	unsigned long ever, ever_written;
	unsigned long interval_start, interval_samples, interval_touches, interval_most, interval_new, interval_written;
	unsigned long interval_distance[CENSUS_STEPS + 1];
	unsigned long absent, global, large;
	int primed;                      /* the first pass only clears the bits (the entries were made with them set) */
};

static unsigned long census_milliseconds;
static int census_asked;
/* the ranges as the game sets them; the census thread takes them up at its next sample */
static volatile unsigned long census_tags_begin, census_tags_size, census_tags_generation;
static volatile unsigned long census_cache_begin, census_cache_size, census_cache_generation;
static char census_map[64];

static int census_wanted(void)
{
	if (!census_asked)
	{
		const char *setting = port_xbox_getenv("HALO3_XBOX_PAGE_CENSUS");

		census_asked = 1;
		census_milliseconds = setting ? strtoul(setting, NULL, 10) : 0;
		if (census_milliseconds && census_milliseconds < 100)
			census_milliseconds = 100;
	}
	return census_milliseconds != 0;
}

static void tree_add(struct census *census, unsigned long sample, long amount)
{
	for (; sample <= CENSUS_SAMPLES; sample += sample & (~sample + 1))
		census->tree[sample] += (unsigned long)amount;
}

/* pages whose last touch was at or before the sample */
static unsigned long tree_prefix(const struct census *census, unsigned long sample)
{
	unsigned long sum = 0;

	for (; sample; sample -= sample & (~sample + 1))
		sum += census->tree[sample];
	return sum;
}

static void census_free(struct census *census)
{
	if (!census)
		return;
	free(census->last);
	free(census->written);
	free(census->touched);
	free(census);
}

static struct census *census_new(const char *name, unsigned long begin, unsigned long size, int clear_dirty)
{
	struct census *census = calloc(1, sizeof(*census));
	unsigned long pages = size >> 12;

	if (!census || !pages)
	{
		free(census);
		return NULL;
	}
	census->name = name;
	census->begin = begin & ~4095UL;
	census->pages = pages;
	census->clear_dirty = clear_dirty;
	census->last = calloc(pages, sizeof(*census->last));
	census->written = calloc(pages, 1);
	census->touched = calloc(pages, sizeof(*census->touched));
	if (!census->last || !census->written || !census->touched)
	{
		census_free(census);
		return NULL;
	}
	census->interval_start = 1;
	return census;
}

/* reads and clears the bits of every page; the touched pages are kept for census_account */
static void census_scan(struct census *census)
{
	unsigned long page;

	census->touched_count = 0;
	for (page = 0; page < census->pages; page++)
	{
		const unsigned long address = census->begin + (page << 12);
		const unsigned long directory = *pager_pde(address);
		volatile unsigned long *entry;
		unsigned long value, clear;

		if (!(directory & PAGER_PRESENT))
		{
			census->absent++;
			continue;
		}
		if (directory & PAGER_LARGE)
		{
			census->large++;
			continue;
		}
		entry = pager_pte(address);
		value = *entry;
		if (!(value & PAGER_PRESENT))
		{
			census->absent++;
			continue;
		}
		if (!(value & PAGER_ACCESSED))
			continue;
		clear = PAGER_ACCESSED | (census->clear_dirty ? PAGER_DIRTY : 0);
		value = __sync_fetch_and_and(entry, ~clear);
		if (value & PAGER_GLOBAL)
		{
			census->global++;
			pager_flush_page(address);
		}
		if (census->clear_dirty && (value & PAGER_DIRTY))
		{
			census->interval_written++;
			if (!census->written[page])
			{
				census->written[page] = 1;
				census->ever_written++;
			}
		}
		census->touched[census->touched_count++] = page << 12 | census->last[page];
	}
	if (!census->primed)
	{
		census->primed = 1;
		census->touched_count = 0;
		census->interval_written = census->ever_written = 0;
		memset(census->written, 0, census->pages);
	}
}

static void census_account(struct census *census, unsigned long sample)
{
	unsigned long index;

	/* the last touches first, then each touch's distance: the pages touched since its previous one */
	for (index = 0; index < census->touched_count; index++)
	{
		const unsigned long page = census->touched[index] >> 12, previous = census->touched[index] & 4095UL;

		if (previous)
			tree_add(census, previous, -1);
		else
		{
			census->ever++;
			census->interval_new++;
		}
		tree_add(census, sample, 1);
		census->last[page] = (unsigned short)sample;
	}
	for (index = 0; index < census->touched_count; index++)
	{
		const unsigned long previous = census->touched[index] & 4095UL;
		unsigned long distance, step;

		if (!previous)
			continue;
		distance = census->ever - tree_prefix(census, previous) - 1;
		step = distance / CENSUS_STEP_PAGES;
		census->interval_distance[step > CENSUS_STEPS ? CENSUS_STEPS : step]++;
	}
	census->interval_touches += census->touched_count;
	if (census->touched_count > census->interval_most)
		census->interval_most = census->touched_count;
	census->interval_samples++;
}

static const unsigned long census_sizes_kb[] = { 512, 1024, 2048, 3072, 4096, 6144, 8192, 12288 };

static void census_report(struct census *census, unsigned long sample)
{
	char text[512];
	unsigned long set, misses[sizeof(census_sizes_kb) / sizeof(census_sizes_kb[0])], size, step;

	if (!census->interval_samples)
		return;
	set = census->ever - tree_prefix(census, census->interval_start - 1);
	for (size = 0; size < sizeof(census_sizes_kb) / sizeof(census_sizes_kb[0]); size++)
	{
		misses[size] = census->interval_new;
		for (step = census_sizes_kb[size] / 4 / CENSUS_STEP_PAGES; step <= CENSUS_STEPS; step++)
			misses[size] += census->interval_distance[step];
	}
	snprintf(text, sizeof(text), "halo3-xbox: census %s %lu s: a sample %lu KB (most %lu), %lu samples %lu KB, new %lu KB, "
		"ever %lu of %lu KB; written %lu KB (ever %lu); reads at 0.5 1 2 3 4 6 8 12 MB: %lu %lu %lu %lu %lu %lu %lu %lu\n",
		census->name, sample * census_milliseconds / 1000, census->interval_touches * 4 / census->interval_samples,
		census->interval_most * 4, census->interval_samples, set * 4, census->interval_new * 4, census->ever * 4,
		census->pages * 4, census->interval_written * 4, census->ever_written * 4, misses[0], misses[1], misses[2],
		misses[3], misses[4], misses[5], misses[6], misses[7]);
	nx_log_quiet(text);
	/* a range of 8 MB and more: also each megabyte's pages touched in the ten seconds and ever, in KB (which of the
	pool's blocks a game uses: the pool's log says where each block is) */
	if (census->pages >= 2048)
	{
		unsigned long chunk, page, length;

		length = (unsigned long)snprintf(text, sizeof(text), "halo3-xbox: census %s %lu s, each MB (10 s/ever KB):", census->name,
			sample * census_milliseconds / 1000);
		for (chunk = 0; chunk < (census->pages + 255) / 256 && length < sizeof(text) - 16; chunk++)
		{
			unsigned long recent = 0, ever = 0;

			for (page = chunk * 256; page < (chunk + 1) * 256 && page < census->pages; page++)
			{
				ever += census->last[page] != 0;
				recent += census->last[page] >= census->interval_start;
			}
			length += (unsigned long)snprintf(text + length, sizeof(text) - length, " %lu/%lu", recent * 4, ever * 4);
		}
		snprintf(text + length, sizeof(text) - length, "\n");
		nx_log_quiet(text);
	}
	census->interval_start = sample + 1;
	census->interval_samples = census->interval_touches = census->interval_most = census->interval_new = 0;
	census->interval_written = 0;
	memset(census->interval_distance, 0, sizeof(census->interval_distance));
}

static void census_describe(const struct census *census)
{
	char text[200];

	if (!census)
		return;
	snprintf(text, sizeof(text), "halo3-xbox: census %s: %08lx, %lu KB; at the first sample %lu pages had no entry, %lu were "
		"in large pages, %lu global\n", census->name, census->begin, census->pages * 4, census->absent, census->large,
		census->global);
	nx_log_quiet(text);
}

/* the XBE's first executable section (its header stays mapped at the base) */
static void census_code_range(unsigned long *begin, unsigned long *end)
{
	const unsigned char *image = (const unsigned char *)0x00010000UL;
	const unsigned char *section = (const unsigned char *)*(const unsigned long *)(image + 0x120);
	unsigned long count = *(const unsigned long *)(image + 0x11C), index;

	*begin = *end = 0;
	if (memcmp(image, "XBEH", 4))
		return;
	for (index = 0; index < count && index < 64; index++, section += 0x38)
	{
		if (!(*(const unsigned long *)section & 0x4))
			continue;
		*begin = *(const unsigned long *)(section + 4);
		*end = *begin + *(const unsigned long *)(section + 8);
		return;
	}
}

/* the ranges: the tags, the code, the page cache's block less its last 8 MB, those 8 MB (where the resource manager
keeps its tables, at the block's far end), and the pool below the block */
enum { CENSUS_TAGS, CENSUS_CODE, CENSUS_CACHE, CENSUS_CACHE_END, CENSUS_POOL, CENSUS_RANGES };
static struct census *census_list[CENSUS_RANGES];
#define CENSUS_END_BYTES 0x00800000UL

static void census_set(int index, struct census *census)
{
	census_free(census_list[index]);
	census_list[index] = census;
}

static void census_cache_ranges(void)
{
	const unsigned long begin = census_cache_begin, size = census_cache_size;
	unsigned long game_begin, game_end;

	census_set(CENSUS_CACHE, NULL);
	census_set(CENSUS_CACHE_END, NULL);
	census_set(CENSUS_POOL, NULL);
	if (!size)
		return;
	if (size > 2 * CENSUS_END_BYTES)
	{
		census_set(CENSUS_CACHE, census_new("cache", begin, size - CENSUS_END_BYTES, 1));
		census_set(CENSUS_CACHE_END, census_new("cache-end", begin + size - CENSUS_END_BYTES, CENSUS_END_BYTES, 1));
	}
	else
		census_set(CENSUS_CACHE, census_new("cache", begin, size, 1));
	if (xbox_pool_bounds(&game_begin, &game_end) && begin > XBOX_WINDOW_BASE + game_begin)
		census_set(CENSUS_POOL, census_new("pool", XBOX_WINDOW_BASE + game_begin, begin - (XBOX_WINDOW_BASE + game_begin), 0));
}

static unsigned long __stdcall census_thread(void *parameter)
{
	unsigned long tags_generation = 0, cache_generation = 0, sample = 0, code_begin, code_end;
	int index;

	(void)parameter;
	census_code_range(&code_begin, &code_end);
	code_begin &= ~4095UL;
	code_end = (code_end + 4095UL) & ~4095UL;
	for (;;)
	{
		Sleep(census_milliseconds);
		if (tags_generation != census_tags_generation)
		{
			char text[160];

			/* everything over from this map on */
			tags_generation = census_tags_generation;
			census_set(CENSUS_TAGS, census_new("tags", census_tags_begin, census_tags_size, 1));
			census_set(CENSUS_CODE, code_end > code_begin ? census_new("code", code_begin, code_end - code_begin, 0) : NULL);
			cache_generation = census_cache_generation;
			census_cache_ranges();
			sample = 0;
			snprintf(text, sizeof(text), "halo3-xbox: census: %s: a sample every %lu ms from here\n", census_map,
				census_milliseconds);
			nx_log_quiet(text);
		}
		if (cache_generation != census_cache_generation)
		{
			cache_generation = census_cache_generation;
			census_cache_ranges();
		}
		if (sample >= CENSUS_SAMPLES - 1)
			continue;
		sample++;
		for (index = 0; index < CENSUS_RANGES; index++)
			if (census_list[index])
				census_scan(census_list[index]);
		pager_flush_all();
		for (index = 0; index < CENSUS_RANGES; index++)
			if (census_list[index])
				census_account(census_list[index], sample);
		for (index = 0; index < CENSUS_RANGES; index++)
		{
			if (!census_list[index])
				continue;
			if (sample == 2 || sample == 30)
				census_describe(census_list[index]);
			if (sample % (census_milliseconds >= 10000 ? 1 : 10000 / census_milliseconds) == 0)
				census_report(census_list[index], sample);
		}
	}
	return 0;
}

static void census_start(void)
{
	static int started;
	HANDLE thread;

	if (started)
		return;
	started = 1;
	thread = nx_create_thread(16 * 1024, census_thread, NULL, 0, NULL);
	if (thread)
		SetThreadPriority(thread, THREAD_PRIORITY_ABOVE_NORMAL);
}

static int pager_paged;

/* a map's tags are loaded (the override of cache_files.cpp): the census starts over on them (not on paged tags,
whose accessed bits are the pager's) */
void xbox_census_tags(const void *begin, unsigned long size, const char *path)
{
	if (!census_wanted())
		return;
	snprintf(census_map, sizeof(census_map), "%s", path ? path : "a map");
	census_tags_begin = (unsigned long)begin;
	census_tags_size = pager_paged ? 0 : size;
	census_tags_generation++;
	census_start();
}

/* the page cache's block (stage 6, from xbox_pool_log) */
void xbox_census_cache(const void *begin, unsigned long size)
{
	if (!census_wanted())
		return;
	census_cache_begin = (unsigned long)begin;
	census_cache_size = size;
	census_cache_generation++;
}

/* ---------- the pager

On a console of 64 MB (xbox_memory_small) some of the pool's memory holds what only the processor reads, and little of
it at a time: a level's tags above all (the GPU never reads them, and nothing reads a disk into them after their load),
and blocks such as the network's heap, which a local game does not touch. Those live on the hard disk, in a swap file,
with a few megabytes of memory for the pages in use; the memory they leave goes to the map's page cache, which the GPU
reads and which must be memory. HALO3_XBOX_TAG_PAGING: "auto" (the default) pages every map's tags but the main
menu's, which fit; "all" the main menu's too; "0" none, nothing else of this file's either, and the pool exactly as
before.

The window (nx_kernel.c reserve_pool). The pool's window is made PAGER_EXTRA bytes larger than the memory under it, at
its top, where every map's tags are prelinked, and PAGER_BLOCKS more addresses lie below its start (outside the pool
the game knows) for the blocks. The window's pages are then of three kinds: from its start, each the pool's memory page
at the same offset ("the bottom", where the game's fixed blocks, the language pack and the page cache are); the tags'
pages at the top, each in one of the pager's frames or not present; and between the two a hole of pages that are never
present. The game's stage is told of the hole: after a map's tags the override of cache_files.cpp takes it out of the
stage as one more block (the filler), so the language pack and the page cache come from the bottom, memory.

The frames are the pool's last pages, counted from its end: the first PAGER_BLOCK_MEMORY_KB (256) are always the
blocks', the others the tags' (all of a map's tags while it loads, or for good when its tags are not paged), or the
blocks' and the tags' alike once a map's tags are paged (HALO3_XBOX_TAG_MEMORY_KB in all, 3072).

The blocks (the override of physical_memory_map.cpp asks xbox_pager_relocate at each of the pool's blocks): one the
pager takes is given addresses in the block area instead of the stage's, so the stage does not move and every block
after it comes PAGER's size lower in memory. Its pages start absent; the first touch of one is a page of zeros, and a
page written is written back to the swap file when the clock takes it. Taken today (HALO3_XBOX_PAGED_BLOCKS=0 keeps
them in the pool): the network's heap (network_memory_initialize, 1.5 MB), the network's shared world
(network_memory_shared_initialize, 704 KB, made again with each map) and a game's interface pool (1 MB, announced by
user_interface_memory.cpp; the main menu's stays, its screens use it all the time): a local game touches almost none
of them (the census, port/xbox/SMALL_CONSOLE.md).

A map's tags, in three steps (the override of cache_files.cpp):

  placed:    the tags' block is [END - T, END). For the load every tag page is in memory, page i in the i-th frame of a
             run of T bytes just below the blocks' frames, and the bottom ends below that run. If the stage's blocks
             reach past it, the map does not fit (xbox_tags_do_not_fit). The conversion's working tables get the
             bottom's free part only (xbox_pager_scratch).
  converted: the tags are read and in the processor's order. For a paged map they are written whole to the swap file
             (<utility drive>:\halo3x.swp), the frames shrink to HALO3_XBOX_TAG_MEMORY_KB (the tags' last pages stay
             in them) and the rest goes back to the bottom. The filler is the hole: [END - EXTRA - W, END - T).
  in play:   a touch of a page that is not present is a page fault. The fault's entry (the IDT's gate 14, ours in front
             of the kernel's) takes a fault in the block area, the hole or the tags and passes every other to the
             kernel. A page is read from the swap file on the faulting thread (it waits on the disk as any read
             would), with the absent pages after it, up to HALO3_XBOX_TAG_READ_KB (32) in one read, each into a
             frame; its entry is made, and the instruction runs again. A frame comes free, or from the clock over the
             frames: a page whose accessed bit is set has it cleared and is passed over, the first without it is taken
             out; one whose dirty bit is set is written back to the swap file first. A fault where the thread cannot
             wait (interrupts off, a raised IRQL) and a touch of the hole go on to the kernel, whose access violation
             the crash report shows.

Why on the faulting thread, and through the IDT rather than the exception handlers: the kernel turns a fault it
cannot resolve into an access violation dispatched to the thread's chain of handler frames, innermost first, and the
game's own filters and the kernel's frames inside its calls see it before the console layer's; the fault's entry
sees every fault first, in any code, and costs no dispatch. Waiting there is what the NT kernel's own page fault does
(it enables interrupts and reads the page on the faulting thread).

The page cache split (HALO3_XBOX_PAGE_CACHE_SPLIT: "auto", on for a paged map on a console of 64 MB; "0" off; "1"
on). A paged map's hole is not a filler then: the stage's last block, the resource manager's, runs from the bottom's
free memory up to the tags, and the hole is the middle of it. Its top, just below the tags, is memory again
(HALO3_XBOX_SPLIT_TABLES_KB, 1024): the manager puts its tables at its block's far end, among them the buffer the disk
reads compressed pages into, which must be memory (a disk's transfer does not take a page fault). So the block is
[memory][the pager's][memory], and the page cache's buffer, from its start up to the tables, runs over the first two.
The override of tag_resource_cache_paging.cpp places a page only the processor reads (animations, collision) in the
pager's part first and one the GPU reads in place (textures, geometry) in the memory before it, never in the
pager's: xbox_page_cache_memory_end. The pager's part takes faults like the tags (zeros at first, then the swap
file), and xbox_pool_physical_address answers 0 there whether the page is present or not (a frame is lent, not given:
the renderer refuses, with a line). The swap file then holds the pages from PAGER_FRAMES_MAXIMUM below the extra
addresses up (the hole starts the frames' size below them). */

#define PAGER_EXTRA 0x01800000UL       /* 24 MB of addresses for the tags: more than any map's */
#define PAGER_EXTRA_SPLIT 0x02800000UL /* 40 MB with the split: the tags and the page cache's processor part */
#define PAGER_FRAMES_MAXIMUM 0x00E00000UL /* the frames' most with the split (the hole starts that far below) */
#define PAGER_SPLIT_TABLES_DEFAULT_KB 1024UL /* the tables touched 776 KB (Epitaph), 712 (Valhalla) */
#define PAGER_BLOCKS 0x01000000UL      /* 16 MB of addresses for blocks, below the window (12 until build 105: the two
                                          scratch areas and four blocks used 11 of them, and a campaign level's
                                          Havok pool wants 3.6) */
#define PAGER_BLOCKS_FIRST 0x00C00000UL /* what of it is in the first swap file: that file keeps the length it had (the
                                          cache drive is full of the map copies: it cannot grow there), the last 4 MB
                                          are at the end of the campaign's own (swap_low) */
#define PAGER_BLOCKS_MORE (PAGER_BLOCKS - PAGER_BLOCKS_FIRST)
#define PAGER_MEMORY_DEFAULT_KB 3072UL
#define PAGER_BLOCK_MEMORY_DEFAULT_KB 256UL
#define PAGER_BLOCK_MEMORY_LARGE_KB 1024UL
#define PAGER_WRITABLE 0x002UL
#define PAGER_BLOCK_PAGES (PAGER_BLOCKS >> 12)
/* A console of 128 MB with HALO3_XBOX_LARGE_PAGING=1, for a campaign level (Sierra 117: tags of 38 MB and a zone set
of 62.7 MB of resources against a pool of 86 MB, 30 of it the game's fixed blocks): the same paging over its pool.
The extra addresses hold the tags and the page cache's processor part; the frames' most is the memory those may
keep (HALO3_XBOX_TAG_MEMORY_KB, 20 MB by default there). A map whose tags are under HALO3_XBOX_LARGE_PAGING_FROM_KB
(24 MB: every multiplayer map) is not paged, as on such a console without the setting. */
/* DEEP PAGING (build 105, the campaign on a console of 64 MB). A campaign level has 14 to 53 MB of tags and up to 80 MB of
resources a zone set against some 25 MB of memory past the game's fixed blocks. For such a map (its scenario's type;
HALO3_XBOX_DEEP_PAGING: "0" never, "1" the campaign's, the default, "2" every map but the main menu, a test):

  the tags are never all in memory: they are read a megabyte at a time and written to the swap file, and put in the
  processor's order through the frames (all of the bottom's free memory while the map loads), as any paged memory is
  used; the conversion's tables are zeros of the hole;
  the whole page cache is the pager's, the GPU's pages too (no split in the resource manager's eyes:
  xbox_page_cache_memory_end answers 0), and the renderer is given the bottom's memory (xbox_pager_view_bytes): it
  draws textures and vertices from copies there, only those in view, the least recently drawn going out
  (render/xr_texture.c, the view cache). A copy is read from the swap file past the frames (xbox_pager_copy_out).

The addresses above the pool's memory are 112 MB for it (28 page tables, 72 KB more than the split's 40 MB), and the
addresses below the split's own 54 MB have a swap file of their own (swap_low), made at the first such map. */
#define PAGER_EXTRA_DEEP 0x07000000UL
#define PAGER_DEEP_LOW (PAGER_EXTRA_DEEP - PAGER_EXTRA_SPLIT)
#define PAGER_DEEP_FRAMES_DEFAULT_KB 13824UL
#define PAGER_BEFORE_DEFAULT_KB 0UL
#define PAGER_DEEP_BOUNCE 0x00100000UL
#define PAGER_DEEP_BUFFER 0x00020000UL /* (one for reads, one for writes, one for the loader) */
#define PAGER_DEEP_RUN (PAGER_DEEP_BUFFER >> 12)
#define PAGER_EXTRA_LARGE 0x05000000UL
#define PAGER_FRAMES_MAXIMUM_LARGE 0x01C00000UL
#define PAGER_MEMORY_LARGE_DEFAULT_KB 20480UL
#define PAGER_LARGE_FROM_DEFAULT_KB 24576UL
#define PAGER_PAGES ((PAGER_BLOCKS + PAGER_FRAMES_MAXIMUM + PAGER_EXTRA_DEEP) >> 12) /* (the large paging's are fewer) */

/* the fault entry's range (the block area up to the window's end), the kernel's own entry, and the C side (all named
by the entry) */
unsigned long xbox_pager_range_begin, xbox_pager_range_size, xbox_pager_chain;
int __cdecl xbox_pager_fault(unsigned long address, unsigned long *frame);

static unsigned long __stdcall pager_report_thread(void *parameter);
static int pager_asked, pager_mode;     /* 0 off, 1 auto, 2 all */
static int blocks_wanted;
static unsigned long pool_window, pool_physical, pool_bytes, pool_extra, extra_base;
static unsigned long block_base, block_used;
static unsigned long write_copy_buffer; /* (xbox_pager_write_copy: 128 KB after the loader's) */
static int pager_io_touches(unsigned long begin, unsigned long end);
static void write_copy_stop(void);
static unsigned long tags_begin, tags_bytes;
static unsigned long frames_bytes;      /* the frames: the pool's last frames_bytes, counted from its end */
static unsigned long frame_count, block_frames, hand, frame_maximum;
static unsigned short *frame_owner;     /* the page in each frame (page_id); 0 free */
static unsigned char page_valid[PAGER_PAGES / 8]; /* the swap file holds the page */
static HANDLE swap = INVALID_HANDLE_VALUE;
static char swap_path[48];
static RTL_CRITICAL_SECTION pager_lock;
static int entry_installed;
static HAL_SHUTDOWN_REGISTRATION pager_shutdown;
static unsigned long gate_low, gate_high;  /* the kernel's gate 14, restored at shutdown */
static char pager_map[64];
/* counters: since the map, and since the last line */
static unsigned long reads_total, writes_total, zeros_total, faults_line, block_faults_line, writes_line, read_us_line;
static unsigned long longest_us_line, read_ahead_line;
static unsigned long long line_at;
/* the split: wanted (0 off, 1 auto, 2 on), on now (a paged map's cache), the tag range's ids from paged_base (the
extra addresses, or PAGER_FRAMES_MAXIMUM below them with the split), the pager's part of the cache [split_begin,
split_end), the tables' memory at [split_end, tags_begin), counters */
static int split_wanted, split_active;
static unsigned long paged_base, split_begin, split_end, split_tables;
/* The large paging (a console of 128 MB, HALO3_XBOX_LARGE_PAGING=1): wanted, on; the frames' most; the pool's memory
pages by their offset in the window (the gathered pool is pieces of contiguous memory and single pages, some above
64 MB), and each pool page's offset + 1 by its physical page (pager_discard); a page of addresses of our own through
which a frame's bytes are reached (the kernel's map at 0x80000000 may stop at 64 MB), used under pager_lock one frame
at a time; contiguous buffers for every write to the swap file (a frame's page; the tags' first write) */
static int large_wanted, large_paging;
/* the deep paging: wanted (HALO3_XBOX_DEEP_PAGING), the next map is one of its kind (xbox_pager_deep_next), its tags are
loading, on for this map; the conversion's tables [deep_scratch_begin, deep_scratch_end); the renderer's memory; the
buffer a copy is read through (the view memory's first part) */
static int deep_wanted, deep_next, deep_loading, deep;
static unsigned long deep_scratch_begin, deep_scratch_end, view_begin, view_bytes, copy_buffer;
static HANDLE swap_low = INVALID_HANDLE_VALUE;
/* its reads and writes: up to 128 KB each through buffers in the memory it has (deep_buffers), a read's length doubling
while the reads go on where the last one ended */
static int learn_on;                    /* (learned pages, below) */
static unsigned long deep_read_run, deep_read_next;
static unsigned char *deep_read_buffer, *deep_write_buffer;
/* (HALO3_XBOX_DISK_TEST=<microseconds>: every transfer that does not go on where the last one ended takes that long, and
25 us a KB: a console's disk, for a test on a machine whose file is in memory) */
static unsigned long disk_test, disk_test_next, disk_test_debt, disk_seeks;
/* the loader (xbox_pager_copy_start): its buffer holds the swap file's bytes [loader_from, loader_to), stale once any of
them was written again */
static unsigned char *loader_buffer;
static volatile unsigned long loader_from, loader_to;
static volatile int loader_stale;
static unsigned long copy_reads, copy_read_kb, copy_us, copy_longest_us, copy_memory_kb;
static unsigned long frames_most = PAGER_FRAMES_MAXIMUM;
static unsigned long *pool_pages, pool_page_count, pool_physical_pages;
static unsigned short *pool_page_of_physical;
static unsigned long temp_page;
static void *evict_bounce, *bulk_bounce;
static unsigned long cache_faults_line, refusals_logged, forgotten_total;
/* pages the swap file did not take: they stay in their frames, so many of them leave the rest no memory */
static unsigned long evict_failures, evict_failures_told;
/* the faults of each 64 KB of the pager's addresses since the last line (the line names the busiest: which of the
tags' and the page cache's pages are hot, for the converter's grouping and for what to keep resident) */
#define PAGER_CHUNK_SHIFT 4
static unsigned short chunk_faults[(PAGER_PAGES >> PAGER_CHUNK_SHIFT) + 1];
/* a fault's read: up to HALO3_XBOX_TAG_READ_KB of absent pages from the faulting one on (32 KB), through a buffer of
contiguous memory, then copied to their frames */
#define PAGER_READ_MAXIMUM_PAGES 16
static unsigned long read_pages = 8;
/* (build 105) the same while a campaign map pages from the second file: 64 KB unless the setting names another */
static unsigned long deep_read_pages = 16;
static void *read_buffer;
/* PAGER WRITE RUNS (build 98): a page the clock takes out that was written goes to the swap file with the written pages
beside it, in one write of up to HALO3_XBOX_TAG_WRITE_KB (32): a disk's cost is the write, not its bytes, and pages are
written in runs (a resource decompressed into the page cache; a match on Valhalla wrote 1,667 pages in as many writes).
The others stay in their frames, no longer marked as written: the clock takes them later for nothing. */
#define PAGER_WRITE_MAXIMUM_PAGES 16
static unsigned long write_pages = 8, written_pages_total;
static unsigned char *write_buffer;
/* IO GUARD: the frames a file transfer keeps (a count each; the clock passes over them), all of them, and counters
for the lines: transfers kept, their pages, transfers left as they were (too large, or a page that could not be
kept), frames passed over because the kernel's own entry for them was not writable (a transfer of the kernel's still
holds them locked), the last of those */
static unsigned char *frame_pins;       /* frame_maximum of them */
static volatile unsigned long pins_total;
static unsigned long io_kept, io_kept_pages, io_left, kernel_busy_skips, kernel_busy_frame, kernel_busy_entry;

static int pager_setting(void)
{
	if (!pager_asked)
	{
		const char *setting = port_xbox_getenv("HALO3_XBOX_TAG_PAGING");

		pager_asked = 1;
		pager_mode = !setting || !setting[0] || !strcmp(setting, "auto") ? 1 : !strcmp(setting, "all") ? 2 : 0;
		/* HALO3_XBOX_PAGED_BLOCKS: "0" none, "1" all four on every console, "auto" all four on a console of 64 MB and
		on a larger one the runtime state and the interface pool (the network's heap and shared world stay in memory
		there: how often a network game touches them is not measured) */
		setting = port_xbox_getenv("HALO3_XBOX_PAGED_BLOCKS");
		blocks_wanted = setting && setting[0] == '0' ? 0 : setting && setting[0] == '1' ? 2 : 1;
		setting = port_xbox_getenv("HALO3_XBOX_PAGE_CACHE_SPLIT");
		split_wanted = setting && setting[0] == '0' ? 0 : setting && setting[0] == '1' ? 2 : 1;
		setting = port_xbox_getenv("HALO3_XBOX_LARGE_PAGING");
		large_wanted = setting && setting[0] == '1';
		setting = port_xbox_getenv("HALO3_XBOX_DISK_TEST");
		disk_test = setting ? strtoul(setting, NULL, 10) : 0;
		setting = port_xbox_getenv("HALO3_XBOX_DEEP_PAGING");
		deep_wanted = pager_mode && split_wanted && blocks_wanted ? (setting && setting[0] >= '0' && setting[0] <= '2' ?
			setting[0] - '0' : 1) : 0;
	}
	return pager_mode;
}

/* nx_kernel.c reserve_pool, on a console of 64 MB: the addresses to add above the pool's memory and below the window
(0: none) */
unsigned long xbox_pager_extra(void)
{
	return pager_setting() ? deep_wanted ? PAGER_EXTRA_DEEP : split_wanted ? PAGER_EXTRA_SPLIT : PAGER_EXTRA : 0;
}

unsigned long xbox_pager_blocks(void)
{
	return pager_setting() && blocks_wanted ? PAGER_BLOCKS : 0;
}

/* the same on a larger console (the pool in upper memory): the block area alone, HALO3_XBOX_PAGED_BLOCKS ("auto" or
"1": on; "0": off); the tags are not paged there */
unsigned long xbox_pager_blocks_large(void)
{
	pager_setting();
	return blocks_wanted ? PAGER_BLOCKS : 0;
}

/* nx_kernel.c reserve_pool, on a larger console: the addresses to add above the pool's memory for the large paging (0:
none; HALO3_XBOX_LARGE_PAGING=1, with the tags' paging and the page cache split not turned off) */
unsigned long xbox_pager_extra_large(void)
{
	return pager_setting() && large_wanted && split_wanted ? PAGER_EXTRA_LARGE : 0;
}

/* nx_kernel.c: a page of addresses with a page table of ours, for the large paging's view of a frame */
void xbox_pager_temp_area(unsigned long base)
{
	temp_page = base;
}

/* cache_files.cpp: the large paging is on for this boot (the tags' conversion then borrows the pool's free memory
for its tables, as on a console of 64 MB) */
int xbox_pager_large_active(void)
{
	return large_paging;
}

/* a page's number (block area, then the tags' addresses), 1 up; 0 for an address of neither; the swap file holds
page n at (n - 1) * 4096 */
static unsigned long page_id(unsigned long address)
{
	if (block_base && address - block_base < PAGER_BLOCKS)
		return ((address - block_base) >> 12) + 1;
	if (pool_extra && address - paged_base < XBOX_WINDOW_END - paged_base)
		return PAGER_BLOCK_PAGES + ((address - paged_base) >> 12) + 1;
	return 0;
}

static unsigned long page_address(unsigned long id)
{
	return id <= PAGER_BLOCK_PAGES ? block_base + ((id - 1) << 12) : paged_base + ((id - 1 - PAGER_BLOCK_PAGES) << 12);
}

static int page_is_tag(unsigned long id)
{
	return id > PAGER_BLOCK_PAGES && page_address(id) >= tags_begin;
}

/* a larger console's frames: a block of their own in the low 64 MB (its pool is upper memory, which the kernel does
not map at 0x80000000), its physical address; 0 on a console of 64 MB, whose frames are the pool's last pages */
static unsigned long frames_separate;

static unsigned long frame_physical(unsigned long frame)
{
	if (frames_separate)
		return frames_separate + (frame << 12);
	/* (the large paging: the pool's last pages by its table) */
	if (pool_pages)
		return pool_pages[pool_page_count - 1 - frame];
	return pool_physical + pool_bytes - ((frame + 1) << 12);
}

/* (frame_maximum: not a frame) */
static unsigned long frame_of_physical(unsigned long physical)
{
	if (frames_separate)
		return (physical - frames_separate) >> 12;
	if (pool_pages)
	{
		const unsigned long page = physical >> 12;

		return page < pool_physical_pages && pool_page_of_physical[page] ? pool_page_count - pool_page_of_physical[page] :
			frame_maximum;
	}
	return ((pool_physical + pool_bytes - physical) >> 12) - 1;
}

static void *frame_memory(unsigned long frame)
{
	/* (the large paging: through the pager's own page, under pager_lock, one frame at a time) */
	if (pool_pages)
	{
		*pager_pte(temp_page) = frame_physical(frame) | PAGER_PRESENT | PAGER_WRITABLE | PAGER_ACCESSED | PAGER_DIRTY;
		pager_flush_page(temp_page);
		return (void *)temp_page;
	}
	/* (the kernel maps all of memory at 0x80000000, as the pool block itself was given) */
	return (void *)(0x80000000UL | frame_physical(frame));
}

/* IO GUARD: whether the clock must pass over a frame: a file transfer keeps it, or the kernel's own entry for it in its
map at 0x80000000 (the page-frame database: a transfer's lock adds 2 to it, which clears the writable bit) is not
writable, so the pager's copy into it there would fault. Called under pager_lock, from a fault too: counts only. */
static int frame_kernel_busy(unsigned long frame)
{
	unsigned long address;

	/* (the large paging reaches a frame through a page of its own) */
	if (pool_pages)
		return 0;
	address = 0x80000000UL | frame_physical(frame);
	if (!(*pager_pde(address) & PAGER_PRESENT) || (*pager_pde(address) & PAGER_LARGE))
		return 0;
	return (*pager_pte(address) & (PAGER_PRESENT | PAGER_WRITABLE)) != (PAGER_PRESENT | PAGER_WRITABLE);
}

static int frame_kept(unsigned long frame)
{
	if (frame_pins[frame])
		return 1;
	if (frame_kernel_busy(frame))
	{
		kernel_busy_skips++;
		kernel_busy_frame = frame;
		kernel_busy_entry = *pager_pte(0x80000000UL | frame_physical(frame));
		return 1;
	}
	return 0;
}

static void pager_pause_ms(unsigned long milliseconds)
{
	LARGE_INTEGER wait;

	wait.QuadPart = -(LONGLONG)milliseconds * 10000;
	KeDelayExecutionThread(KernelMode, FALSE, &wait);
}

/* a map's tags placed or converted: the frames change hands, so no transfer may keep one (they are short: up to 3 s);
also the line on frames the kernel held since the last */
static void pager_io_drain(const char *what)
{
	unsigned long waited = 0;
	char text[220];

	while (pins_total && waited < 3000)
	{
		pager_pause_ms(1);
		waited++;
	}
	if (waited)
	{
		snprintf(text, sizeof(text), "halo3-xbox: pager: %s waited %lu ms for file transfers into the pager's addresses "
			"(%lu pages still kept) (IO GUARD)\n", what, waited, (unsigned long)pins_total);
		nx_print(text);
	}
	if (kernel_busy_skips)
	{
		snprintf(text, sizeof(text), "halo3-xbox: pager: %lu times the clock passed over a frame the kernel held locked for a "
			"drive's transfer (the last: frame %lu, the kernel's entry %08lx) (IO GUARD)\n", kernel_busy_skips,
			kernel_busy_frame, kernel_busy_entry);
		nx_print(text);
		kernel_busy_skips = 0;
	}
}

/* the pool's memory page at an offset of its window */
static unsigned long pool_memory_at(unsigned long offset)
{
	return pool_pages ? pool_pages[offset >> 12] : pool_physical + offset;
}

/* the bottom: each window page from the start up to the pool's last frames_bytes on its own memory page; from there
to the tags, the hole. With the split on: the bottom's last split_tables bytes of memory at the hole's top instead
([split_end, tags_begin): the manager's tables), the rest of the hole the pager's part of the cache */
static void map_bottom(void)
{
	const unsigned long bottom_end = pool_window + pool_bytes - frames_bytes;
	unsigned long address;

	for (address = pool_window; address < tags_begin; address += 4096)
	{
		volatile unsigned long *entry = pager_pte(address);
		unsigned long memory = 0;

		if (split_active ? address < split_begin : address < bottom_end)
			memory = pool_memory_at(address - pool_window);
		else if (split_active && address >= split_end && address < split_end + split_tables)
			memory = pool_memory_at((split_begin - pool_window) + (address - split_end));
		if (memory)
		{
			/* (the tables' pages without their accessed bit: the summary counts the ones the manager uses) */
			const unsigned long value = memory | PAGER_PRESENT | PAGER_WRITABLE |
				(split_active && address >= split_end ? 0 : PAGER_ACCESSED | PAGER_DIRTY);

			if ((*entry & 0xFFFFF001UL) != (value & 0xFFFFF001UL))
				*entry = value;
		}
		else
			*entry = 0;
	}
}

/* the split's answers: the first address of the page cache's pager part (0: no split now), for the override of
tag_resource_cache_paging.cpp; whether an address is in that part, for xbox_pool_physical_address (the GPU is never
given a page there: the first few asked about get a line) */
unsigned long xbox_page_cache_memory_end(void)
{
	/* (the deep paging: every page of the cache is the pager's, the GPU's too) */
	if (!split_active || deep)
		return 0;
	/* (the large paging: the GPU's pages in the gathered pool's contiguous pieces, not on its last single pages) */
	if (pool_pages)
	{
		const unsigned long back = xbox_pool_single_pages_back();

		if (back > pool_window && back < split_begin)
			return back;
	}
	return split_begin;
}

/* The GPU's pages the split could not place in memory: how many, the largest, the largest free run of memory at the
time (the memory report and the "does not fit" report print them: xbox_pager_split_report) */
static unsigned long refused_pages, refused_largest, refused_free_run;

/* a tag's name, from the map file's own table of names (the header's tag_name_* fields and its first section's
address-to-offset delta, in host order: the release game keeps no names in memory); "?" when it cannot be read */
static void pager_tag_name(const unsigned char *header, unsigned long tag_index, char *out, unsigned long size)
{
	char path[96];
	HANDLE file;
	unsigned char word[4];
	unsigned long count, buffer_at, buffer_size, indices_at, offset;
	long delta;
	DWORD got = 0;

	snprintf(out, size, "?");
	if (!header || !pager_map[0] || size < 2)
		return;
	count = *(const unsigned long *)(header + 0x2b4);
	buffer_at = *(const unsigned long *)(header + 0x2b8);
	buffer_size = *(const unsigned long *)(header + 0x2bc);
	indices_at = *(const unsigned long *)(header + 0x2c0);
	delta = *(const long *)(header + 0x46c);
	if ((tag_index & 0xFFFFUL) >= count)
		return;
	snprintf(path, sizeof(path), "%s.map", pager_map);
	file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE)
		return;
	if (SetFilePointer(file, (LONG)(indices_at + delta + 4 * (tag_index & 0xFFFFUL)), NULL, FILE_BEGIN) != INVALID_SET_FILE_POINTER &&
		ReadFile(file, word, 4, &got, NULL) && got == 4)
	{
		/* (the file's words are big-endian) */
		offset = ((unsigned long)word[0] << 24) | ((unsigned long)word[1] << 16) | ((unsigned long)word[2] << 8) | word[3];
		if (offset < buffer_size &&
			SetFilePointer(file, (LONG)(buffer_at + delta + offset), NULL, FILE_BEGIN) != INVALID_SET_FILE_POINTER &&
			ReadFile(file, out, size - 1, &got, NULL))
			out[got < size ? got : size - 1] = 0;
	}
	CloseHandle(file);
}

/* the override's lines (tag_resource_cache_paging.cpp: its unit has no printf of its own). A refused page of the
GPU's: counted always, a line for the first ones (header non-NULL) naming its tag */
void xbox_page_cache_refused(long page, unsigned long bytes, unsigned long resource, unsigned long group,
	unsigned long tag_index, unsigned long memory_bytes, unsigned long cache_bytes, unsigned long largest_free,
	const void *header)
{
	char text[400], name[160];

	refused_pages++;
	if (bytes > refused_largest)
	{
		refused_largest = bytes;
		refused_free_run = largest_free;
	}
	if (!header)
		return;
	pager_tag_name((const unsigned char *)header, tag_index, name, sizeof(name));
	snprintf(text, sizeof(text), "halo3-xbox: page cache split: A PAGE FOR THE GRAPHICS CHIP DID NOT FIT IN MEMORY: page %ld, "
		"%lu KB, resource %lu of %c%c%c%c %s; the memory part %lu KB of the cache's %lu KB, its largest free run %lu KB "
		"(%lu refused so far)\n", page, bytes / 1024, resource, (int)(group >> 24) & 0xFF, (int)(group >> 16) & 0xFF,
		(int)(group >> 8) & 0xFF, (int)group & 0xFF, name, memory_bytes / 1024, cache_bytes / 1024, largest_free / 1024,
		refused_pages);
	nx_print(text);
}

/* (build 101) What textures are to the picture, by their tags' names in the map file, two bits a tag: 0 what would
be missed at once (the baked light, the HUD, the weapons, the player, the sky), 1 the rest, 3 the menus' art. Read once a map, and
only when a zone set does not fit: the names lie in the tags' order, so the file is read from front to back. */
#define KIND_TAGS 32768
static unsigned char texture_kinds[KIND_TAGS / 4];

struct name_window
{
	HANDLE file;
	unsigned long at, bytes;
	unsigned char data[4096];
};

static int name_byte(struct name_window *window, unsigned long at)
{
	if (at < window->at || at - window->at >= window->bytes)
	{
		DWORD got = 0;

		window->at = at & ~2047UL;
		window->bytes = 0;
		if (SetFilePointer(window->file, (LONG)window->at, NULL, FILE_BEGIN) == INVALID_SET_FILE_POINTER ||
			!ReadFile(window->file, window->data, sizeof(window->data), &got, NULL) || at - window->at >= got)
			return -1;
		window->bytes = got;
	}
	return window->data[at - window->at];
}

const unsigned char *xbox_page_cache_texture_kinds(const void *map_header, unsigned int *tag_count)
{
	const unsigned char *header = (const unsigned char *)map_header;
	static unsigned long kinds_of;
	static struct name_window indices, letters;
	char path[96], name[160];
	unsigned long count, buffer_at, buffer_size, indices_at, checksum, tag;
	long delta;

	if (!header || !pager_map[0])
		return NULL;
	count = *(const unsigned long *)(header + 0x2b4);
	buffer_at = *(const unsigned long *)(header + 0x2b8);
	buffer_size = *(const unsigned long *)(header + 0x2bc);
	indices_at = *(const unsigned long *)(header + 0x2c0);
	checksum = *(const unsigned long *)(header + 0x2c4);
	delta = *(const long *)(header + 0x46c);
	if (count > KIND_TAGS)
		count = KIND_TAGS;
	*tag_count = (unsigned int)count;
	if (kinds_of == checksum && checksum)
		return texture_kinds;
	snprintf(path, sizeof(path), "%s.map", pager_map);
	indices.file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (indices.file == INVALID_HANDLE_VALUE)
		return NULL;
	letters.file = indices.file;
	indices.bytes = letters.bytes = 0;
	for (tag = 0; tag < count; tag++)
	{
		unsigned long word = 0, length = 0;
		int byte, letter, kind = 1;

		/* (the file's words are big-endian) */
		for (byte = 0; byte < 4; byte++)
			word = word << 8 | (unsigned long)(name_byte(&indices, indices_at + delta + 4 * tag + byte) & 0xFF);
		if (word < buffer_size)
			while (length < sizeof(name) - 1 && (letter = name_byte(&letters, buffer_at + delta + word + length)) > 0)
				name[length++] = (char)letter;
		name[length] = 0;
		if (strstr(name, "lightmap") || strstr(name, "masterchief") || strstr(name, "\\sky") || strstr(name, "\\skies") ||
			!strncmp(name, "ui\\chud\\", 8) || !strncmp(name, "objects\\weapons\\", 16))
			kind = 0;
		else if (!strncmp(name, "ui\\", 3))
			kind = 3;
		texture_kinds[tag >> 2] = (unsigned char)((texture_kinds[tag >> 2] & ~(3 << ((tag & 3) * 2))) | kind << ((tag & 3) * 2));
	}
	CloseHandle(indices.file);
	kinds_of = checksum;
	return texture_kinds;
}

/* one more tag whose texture is among the first (a sky's picture: tag_resource_cache_paging.cpp) */
void xbox_page_cache_texture_first(unsigned long tag_index)
{
	if (tag_index < KIND_TAGS)
		texture_kinds[tag_index >> 2] &= (unsigned char)~(3 << ((tag_index & 3) * 2));
}

/* HALO3_XBOX_SPLIT_LIST=1: after each load, a line for each of the page cache's blocks (where, how large, its tag), to
tell which page the pager's busiest addresses belong to */
int xbox_pager_split_list(void)
{
	static int asked, wanted;

	if (!asked)
	{
		const char *setting = port_xbox_getenv("HALO3_XBOX_SPLIT_LIST");

		asked = 1;
		wanted = setting && setting[0] == '1';
	}
	return wanted;
}

void xbox_page_cache_block_line(unsigned long address, unsigned long bytes, long page, int processor, unsigned long group,
	unsigned long tag_index, const void *header)
{
	char text[260], name[160];

	pager_tag_name((const unsigned char *)header, tag_index, name, sizeof(name));
	snprintf(text, sizeof(text), "halo3-xbox: page cache split: block %08lx-%08lx (%lu KB), page %ld, %s, %c%c%c%c %s\n", address,
		address + bytes - 1, bytes / 1024, page, processor ? "the processor's" : "the GPU's", (int)(group >> 24) & 0xFF,
		(int)(group >> 16) & 0xFF, (int)(group >> 8) & 0xFF, (int)group & 0xFF, name);
	nx_log_quiet(text);
}

/* (h3_seams) After a load: the page cache's memory part in runs of physical memory (the pool's pieces on a console whose
kernel manages 128 MB; one run in the emulator) and the GPU's pages placed so far, inside one run or across a join (no
run had room: the renderer copies those or leaves them out); test: HALO3_XBOX_SEAM_TEST's pretend walls */
void xbox_page_cache_seams_line(int runs, unsigned long largest, unsigned long smallest, long short_runs,
	long placed_inside, long placed_across, unsigned long test_bytes)
{
	char text[320], test[48];

	test[0] = 0;
	if (test_bytes)
		snprintf(test, sizeof(test), " with test walls every %lu KB", test_bytes / 1024);
	snprintf(text, sizeof(text), "halo3-xbox: page cache seams: the memory part is %d run%s of physical memory (the largest "
		"%lu KB, the smallest %lu KB, %ld too short or past the slots)%s; the GPU's pages kept inside one run %ld, placed "
		"ACROSS A JOIN %ld%s\n", runs, runs == 1 ? "" : "s", largest / 1024, smallest / 1024, short_runs, test,
		placed_inside, placed_across, placed_across ? " (the renderer copies those or leaves them out)" : "");
	nx_print(text);
}

/* for the memory report and the "does not fit" report (nx_kernel.c): one line, or "" when nothing was refused */
void xbox_pager_split_report(char *text, unsigned long size)
{
	if (!refused_pages)
	{
		if (size)
			text[0] = 0;
		return;
	}
	snprintf(text, size, "halo3-xbox: %lu pages for the graphics chip did not fit (the page cache split): the largest %lu KB, "
		"the largest free run of memory then %lu KB\n", refused_pages, refused_largest / 1024, refused_free_run / 1024);
}

/* a page of the GPU's refused while a map's required pages loaded: the map does not fit (nx_kernel.c's report, which
stops the game), not a load that succeeded */
void xbox_page_cache_required_refused(unsigned long necessary, unsigned long memory_bytes, long refused)
{
	char text[200];

	snprintf(text, sizeof(text), "halo3-xbox: page cache split: %ld of the map's REQUIRED pages for the graphics chip did not "
		"fit in its %lu KB of memory\n", refused, memory_bytes / 1024);
	nx_print(text);
	xbox_map_does_not_fit(necessary, memory_bytes);
}

/* (build 101) a zone set's pages for the GPU placed again, the geometry first (tag_resource_cache_paging.cpp) */
void xbox_page_cache_placed_again(unsigned long unloaded_bytes, long unloaded, long textures_without,
	unsigned long textures_without_bytes, long others_without)
{
	char text[260];

	snprintf(text, sizeof(text), "halo3-xbox: page cache split: a page for the graphics chip had no room: %ld pages (%lu KB) "
		"unloaded and all placed again, the geometry first; without room now: %ld textures (%lu KB), %ld others\n", unloaded,
		unloaded_bytes / 1024, textures_without, textures_without_bytes / 1024, others_without);
	nx_print(text);
}

/* PAGE INDEX FIT: the resource swap could not build its page index (the heap refused it): the converter's marks
place the pages instead, and the pages' byte swap cannot be made (port_resource_swap_page needs the index) */
void xbox_page_cache_index_missing(int marks_present)
{
	MM_STATISTICS statistics;
	char text[260];

	memset(&statistics, 0, sizeof(statistics));
	statistics.Length = sizeof(statistics);
	MmQueryStatistics(&statistics);
	snprintf(text, sizeof(text), "halo3-xbox: page cache split: NO PAGE INDEX (the heap had no room for it; the kernel's "
		"free memory %lu KB): %s\n", (unsigned long)statistics.AvailablePages * 4, marks_present ?
		"the converter's marks place the pages" : "the map has no marks: every page is placed as the GPU's");
	nx_print(text);
}

void xbox_page_cache_mismatch(long page, int marked, unsigned long resource)
{
	char text[240];

	snprintf(text, sizeof(text), "halo3-xbox: page cache split: PAGE %ld IS %s FOR THE PROCESSOR BY THE CONVERTER, BUT ITS "
		"RESOURCES SAY OTHERWISE (resource %lu): placed by its resources' types; convert the map again\n", page,
		marked ? "MARKED" : "NOT MARKED", resource);
	nx_print(text);
}

void xbox_page_cache_misplaced(long page, unsigned long resource, long cache_page, long memory_pages)
{
	char text[200];

	snprintf(text, sizeof(text), "halo3-xbox: page cache split: A PAGE OF THE GPU'S WAS READ INTO THE PAGER'S PART: page %ld "
		"(resource %lu) at the cache's page %ld, %ld of them memory\n", page, resource, cache_page, memory_pages);
	nx_print(text);
}

void xbox_page_cache_summary(unsigned long memory, unsigned long gpu, unsigned long processor_memory,
	unsigned long free_bytes, unsigned long largest_free, unsigned long pager_part, unsigned long processor_pager,
	unsigned long gpu_pager, long refused, unsigned long buffer, unsigned long buffer_size)
{
	char text[560];
	unsigned long address, tables_used = 0, spilled = 0;

	/* the tables' memory the manager has touched, and the pager's pages past the cache's buffer it touched (its tables
	beyond that memory) */
	for (address = split_end; split_active && address < split_end + split_tables; address += 4096)
		if (*pager_pte(address) & PAGER_ACCESSED)
			tables_used++;
	for (address = (buffer + buffer_size + 4095) & ~4095UL; split_active && address < split_end; address += 4096)
	{
		const unsigned long id = page_id(address);

		if ((*pager_pte(address) & PAGER_PRESENT) || (id && (page_valid[(id - 1) >> 3] & (1 << ((id - 1) & 7)))))
			spilled++;
	}
	snprintf(text, sizeof(text), "halo3-xbox: page cache split: memory %lu KB (the GPU's pages %lu KB, the processor's %lu KB; "
		"free %lu KB, the largest free run %lu KB), the pager's part %lu KB (the processor's pages %lu KB); the GPU's in the "
		"pager's part %lu KB; refused for want of memory %ld; the pager's memory %lu KB; the cache's buffer %08lx-%08lx; "
		"the tables' memory %lu KB, %lu KB of it used, %lu KB of the tables in the pager's part\n", memory / 1024, gpu / 1024,
		processor_memory / 1024, free_bytes / 1024, largest_free / 1024, pager_part / 1024, processor_pager / 1024,
		gpu_pager / 1024, refused, frames_bytes / 1024, buffer, buffer + buffer_size, split_tables / 1024, tables_used * 4,
		spilled * 4);
	nx_print(text);
}

int xbox_pager_gpu_refused(unsigned long address)
{
	if (!split_active || address - split_begin >= split_end - split_begin)
		return 0;
	/* (the deep paging: the renderer draws from its copy) */
	if (deep)
		return 1;
	if (refusals_logged < 8)
	{
		char text[160];

		refusals_logged++;
		snprintf(text, sizeof(text), "halo3-xbox: pager: THE GPU WAS ASKED TO READ THE PAGE CACHE'S PROCESSOR PART at %08lx: "
			"refused (a page of the GPU's placed there?)\n", address);
		nx_log_quiet(text);
	}
	return 1;
}

static int swap_io(int write, unsigned long offset, void *memory, unsigned long bytes)
{
	IO_STATUS_BLOCK io;
	LARGE_INTEGER at;
	NTSTATUS status;
	HANDLE file = swap;

	if (write && offset < loader_to && offset + bytes > loader_from)
		loader_stale = 1;
	/* (the block area's last 4 MB, a campaign level's physics: past the deep paging's addresses in the second file) */
	if (offset < PAGER_BLOCKS && offset + bytes > PAGER_BLOCKS_FIRST)
	{
		const unsigned long part = offset < PAGER_BLOCKS_FIRST ? PAGER_BLOCKS_FIRST : PAGER_BLOCKS;

		if (offset + bytes > part)
			return swap_io(write, offset, memory, part - offset) &&
				swap_io(write, part, (char *)memory + (part - offset), bytes - (part - offset));
		if (swap_low == INVALID_HANDLE_VALUE)
			return 0;
		file = swap_low;
		offset = PAGER_DEEP_LOW + (offset - PAGER_BLOCKS_FIRST);
	}
	/* (the deep paging's addresses, below the split's: the second file; the rest where they are without them) */
	else if (offset >= PAGER_BLOCKS && !(deep_wanted && pool_extra == PAGER_EXTRA_DEEP))
		offset -= PAGER_BLOCKS_MORE;
	else if (offset >= PAGER_BLOCKS)
	{
		const unsigned long low = PAGER_BLOCKS + PAGER_DEEP_LOW;

		/* (any other map's page cache lies where the split's 40 MB would put it, 72 MB lower: the first file, as before) */
		if (!deep && !deep_loading)
		{
			if (offset >= low)
				offset -= PAGER_DEEP_LOW;
			offset -= PAGER_BLOCKS_MORE;
		}
		else if (offset < low && offset + bytes > low)
			return swap_io(write, offset, memory, low - offset) &&
				swap_io(write, low, (char *)memory + (low - offset), bytes - (low - offset));
		else if (offset < low)
		{
			file = swap_low;
			offset -= PAGER_BLOCKS;
		}
		else
			offset -= PAGER_DEEP_LOW + PAGER_BLOCKS_MORE;
	}
	if (disk_test)
	{
		const unsigned long place = offset + (file == swap_low ? 0x40000000UL : 0);

		if (place != disk_test_next)
		{
			disk_test_debt += write ? disk_test / 2 : disk_test;
			disk_seeks++;
		}
		disk_test_next = place + bytes;
		disk_test_debt += (bytes >> 10) * 25;
		if (disk_test_debt >= 1000)
		{
			Sleep(disk_test_debt / 1000);
			disk_test_debt %= 1000;
		}
	}
	at.QuadPart = (LONGLONG)offset;
	io.Status = 0;
	io.Information = 0;
	status = write ? NtWriteFile(file, NULL, NULL, NULL, &io, memory, bytes, &at) :
		NtReadFile(file, NULL, NULL, NULL, &io, memory, bytes, &at);
	if (NT_SUCCESS(status) && io.Information == bytes)
		return 1;
	/* MAP CHANGE ROOM: a failed swap read or write is a line (the first 16) */
	{
		static unsigned long failures;

		failures++;
		if (failures <= 16)
		{
			char text[200];

			snprintf(text, sizeof(text), "halo3-xbox: pager: swap %s of %lu bytes at %lu FAILED (status %08lx, %lu bytes "
				"done; %lu so far)\n", write ? "write" : "read", bytes, offset, (unsigned long)status,
				(unsigned long)io.Information, failures);
			nx_log_quiet(text);
		}
	}
	return 0;
}

/* (at passive level, outside a fault: the first block or the first paged map) */
static int swap_open(void)
{
	FILE_END_OF_FILE_INFORMATION end;
	IO_STATUS_BLOCK io;
	extern const char *xbox_utility_root(void);
	const char *root;
	int attempt;

	if (swap != INVALID_HANDLE_VALUE)
		return 1;
	end.EndOfFile.QuadPart = (LONGLONG)PAGER_BLOCKS_FIRST + (pool_extra ? XBOX_WINDOW_END - paged_base : PAGER_EXTRA) -
		(deep_wanted && pool_extra == PAGER_EXTRA_DEEP ? PAGER_DEEP_LOW : 0);
	/* (the large paging's file is over 100 MB: the title's data folder first, T: on E:, since the utility drive's
	750 MB hold the console's map cache; a drive that cannot make it that long is passed over) */
	for (attempt = large_paging ? 0 : 1; attempt < 2; attempt++)
	{
		NTSTATUS status;

		if (attempt == 0)
			snprintf(swap_path, sizeof(swap_path), "T:\\halo3x.swp");
		else
		{
			/* beside the game's folder on the utility drive, not in it: the game empties its folder when it mounts it */
			root = xbox_utility_root();
			snprintf(swap_path, sizeof(swap_path), "%c:\\halo3x.swp", root && root[0] && root[1] == ':' ? root[0] : 'Z');
		}
		swap = CreateFileA(swap_path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
			FILE_ATTRIBUTE_NORMAL | FILE_FLAG_NO_BUFFERING, NULL);
		if (swap == INVALID_HANDLE_VALUE)
			continue;
		memset(&io, 0, sizeof(io));
		status = NtSetInformationFile(swap, &io, &end, sizeof(end), FileEndOfFileInformation);
		if (NT_SUCCESS(status) || attempt == 1)
			return 1;
		CloseHandle(swap);
		swap = INVALID_HANDLE_VALUE;
		DeleteFileA(swap_path);
	}
	return 0;
}

/* the deep paging's own swap file, at the first map that wants it: the title's data folder (T:, on E:), else beside the
other on the utility drive */
static void loader_begin(void);
static int swap_low_open(void)
{
	extern const char *xbox_utility_root(void);
	int attempt;
	char path[48], text[160];

	if (swap_low != INVALID_HANDLE_VALUE)
		return 1;
	for (attempt = 0; attempt < 2; attempt++)
	{
		FILE_END_OF_FILE_INFORMATION end;
		IO_STATUS_BLOCK io;
		const char *root = xbox_utility_root();

		if (attempt == 0)
			snprintf(path, sizeof(path), "T:\\halo3xd.swp");
		else
			snprintf(path, sizeof(path), "%c:\\halo3xd.swp", root && root[0] && root[1] == ':' ? root[0] : 'Z');
		end.EndOfFile.QuadPart = (LONGLONG)(PAGER_DEEP_LOW + PAGER_BLOCKS_MORE);
		swap_low = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
			FILE_ATTRIBUTE_NORMAL | FILE_FLAG_NO_BUFFERING, NULL);
		if (swap_low == INVALID_HANDLE_VALUE)
			continue;
		memset(&io, 0, sizeof(io));
		if (NT_SUCCESS(NtSetInformationFile(swap_low, &io, &end, sizeof(end), FileEndOfFileInformation)))
		{
			snprintf(text, sizeof(text), "halo3-xbox: pager: the campaign's swap file %s, %lu KB (HALO3_XBOX_DEEP_PAGING)\n",
				path, (PAGER_DEEP_LOW + PAGER_BLOCKS_MORE) / 1024);
			nx_print(text);
			return 1;
		}
		CloseHandle(swap_low);
		swap_low = INVALID_HANDLE_VALUE;
		DeleteFileA(path);
	}
	nx_print("halo3-xbox: pager: NO ROOM ON THE HARD DISK FOR THE CAMPAIGN'S SWAP FILE (76 MB on E: or the cache drive)\n");
	return 0;
}

/* the fault entry: a gate of ours for the page fault, in front of the kernel's */
__attribute__((naked)) static void pager_fault_entry(void)
{
	__asm__ __volatile__(
		"pushl %eax\n\t"
		"movl %cr2, %eax\n\t"
		"subl _xbox_pager_range_begin, %eax\n\t"
		"cmpl _xbox_pager_range_size, %eax\n\t"
		"jae 1f\n\t"
		"pushl %ecx\n\t"
		"pushl %edx\n\t"
		"leal 12(%esp), %eax\n\t"
		"pushl %eax\n\t"
		"movl %cr2, %eax\n\t"
		"pushl %eax\n\t"
		"cld\n\t"
		"call _xbox_pager_fault\n\t"
		"addl $8, %esp\n\t"
		"popl %edx\n\t"
		"popl %ecx\n\t"
		"testl %eax, %eax\n\t"
		"jz 1f\n\t"
		"popl %eax\n\t"
		"addl $4, %esp\n\t"
		"iret\n"
		"1:\n\t"
		"popl %eax\n\t"
		"jmp *_xbox_pager_chain\n\t");
}

struct gate_register
{
	unsigned short limit;
	unsigned long base;
} __attribute__((packed));

static void gate_write(unsigned long low, unsigned long high)
{
	struct gate_register idt;
	volatile unsigned long *gate;
	unsigned long flags, control;

	__asm__ __volatile__("sidt %0" : "=m"(idt));
	gate = (volatile unsigned long *)(idt.base + 14 * 8);
	__asm__ __volatile__("pushfl\n\tpopl %0\n\tcli" : "=r"(flags) : : "memory");
	/* (the kernel's pages may be read-only to the processor: write protection off for the two words) */
	__asm__ __volatile__("movl %%cr0, %0" : "=r"(control));
	if (control & 0x10000UL)
		__asm__ __volatile__("movl %0, %%cr0" : : "r"(control & ~0x10000UL) : "memory");
	gate[0] = low;
	gate[1] = high;
	if (control & 0x10000UL)
		__asm__ __volatile__("movl %0, %%cr0" : : "r"(control) : "memory");
	__asm__ __volatile__("pushl %0\n\tpopfl" : : "r"(flags) : "memory", "cc");
}

static void NTAPI pager_shutdown_notification(PHAL_SHUTDOWN_REGISTRATION registration)
{
	(void)registration;
	/* the kernel's own gate back, before this program's code is gone */
	xbox_pager_range_size = 0;
	if (entry_installed)
		gate_write(gate_low, gate_high);
}

static void install_fault_entry(void)
{
	struct gate_register idt;
	const volatile unsigned long *gate;
	const unsigned long handler = (unsigned long)pager_fault_entry;
	char text[224];

	if (entry_installed)
		return;
	__asm__ __volatile__("sidt %0" : "=m"(idt));
	gate = (const volatile unsigned long *)(idt.base + 14 * 8);
	gate_low = gate[0];
	gate_high = gate[1];
	xbox_pager_chain = (gate_low & 0xFFFFUL) | (gate_high & 0xFFFF0000UL);
	pager_shutdown.NotificationRoutine = pager_shutdown_notification;
	pager_shutdown.Priority = 200;
	HalRegisterShutdownNotification(&pager_shutdown, TRUE);
	/* every fault from the block area to the window's end comes to the C side, which takes its own */
	/* (without blocks: from the split's lowest page, the frames' most below the extra addresses) */
	xbox_pager_range_begin = block_base ? block_base : paged_base;
	xbox_pager_range_size = XBOX_WINDOW_END - xbox_pager_range_begin;
	gate_write((gate_low & 0xFFFF0000UL) | (handler & 0xFFFFUL), (handler & 0xFFFF0000UL) | (gate_high & 0xFFFFUL));
	entry_installed = 1;
	{
		HANDLE thread = nx_create_thread(16 * 1024, pager_report_thread, NULL, 0, NULL);

		if (thread)
			SetThreadPriority(thread, THREAD_PRIORITY_ABOVE_NORMAL);
	}
	{
		/* (cr0's write protection bit says whether a read-only page stops this program's writes: kernel mode) */
		unsigned long control;

		__asm__ __volatile__("movl %%cr0, %0" : "=r"(control));
		snprintf(text, sizeof(text), "halo3-xbox: pager: the page fault's gate is ours (%08lx; the kernel's %08lx, gate words %08lx "
			"%08lx, IDT at %08lx; cr0 %08lx)\n", handler, xbox_pager_chain, gate_low, gate_high, idt.base, control);
	}
	nx_print(text);
}

/* nx_kernel.c: the pool's window [window, END) over memory [physical, physical + bytes), extra bytes of addresses at
its top and the block area's PAGER_BLOCKS at blocks (0: none) below it; their page tables are there and empty */
static void swap_scratch_register(void); /* FIT64 SWAP SCRATCH */

void xbox_pager_pool(unsigned long window, unsigned long physical, unsigned long bytes, unsigned long extra,
	unsigned long blocks)
{
	const char *setting;
	char text[256];

	pool_window = window;
	pool_physical = physical;
	pool_bytes = bytes;
	pool_extra = extra;
	extra_base = XBOX_WINDOW_END - extra;
	/* the large paging (a console of 128 MB: no physical base, the pool's pages wherever they are): the pool's pages by
	their window entries, which the kernel layer just made */
	large_paging = extra && !physical;
	frames_most = large_paging ? PAGER_FRAMES_MAXIMUM_LARGE : PAGER_FRAMES_MAXIMUM;
	if (large_paging)
	{
		unsigned long page, highest = 0;

		pool_page_count = bytes >> 12;
		pool_pages = calloc(pool_page_count, sizeof(*pool_pages));
		for (page = 0; pool_pages && page < pool_page_count; page++)
		{
			pool_pages[page] = *pager_pte(window + (page << 12)) & 0xFFFFF000UL;
			if (pool_pages[page] > highest)
				highest = pool_pages[page];
		}
		pool_physical_pages = (highest >> 12) + 1;
		pool_page_of_physical = calloc(pool_physical_pages, sizeof(*pool_page_of_physical));
		for (page = 0; pool_page_of_physical && page < pool_page_count; page++)
			pool_page_of_physical[pool_pages[page] >> 12] = (unsigned short)(page + 1);
		evict_bounce = MmAllocateContiguousMemoryEx(4096, 0, XBOX_PHYSICAL_HIGHEST, 4096, PAGE_READWRITE);
		bulk_bounce = MmAllocateContiguousMemoryEx(0x10000UL, 0, XBOX_PHYSICAL_HIGHEST, 4096, PAGE_READWRITE);
		snprintf(text, sizeof(text), "halo3-xbox:   the large paging (HALO3_XBOX_LARGE_PAGING): %lu pool pages, the highest at physical "
			"%08lx; the view page at %08lx; %s\n", pool_page_count, highest, temp_page,
			pool_pages && pool_page_of_physical && evict_bounce && bulk_bounce && temp_page ? "ready" : "NO MEMORY FOR ITS TABLES");
		nx_print(text);
	}
	/* (with the split the ids start the frames' most below the extra addresses: the hole starts there at the lowest) */
	paged_base = extra && split_wanted && extra_base - window >= frames_most ? extra_base - frames_most : extra_base;
	block_base = blocks;
	tags_begin = XBOX_WINDOW_END;
	tags_bytes = 0;
	setting = port_xbox_getenv("HALO3_XBOX_SPLIT_TABLES_KB");
	split_tables = ((setting && setting[0] >= '1' && setting[0] <= '9' ? strtoul(setting, NULL, 10) :
		PAGER_SPLIT_TABLES_DEFAULT_KB) << 10) & ~0xFFFFUL;
	RtlInitializeCriticalSection(&pager_lock);
	setting = port_xbox_getenv("HALO3_XBOX_TAG_READ_KB");
	if (setting && setting[0] >= '0' && setting[0] <= '9')
		deep_read_pages = read_pages = strtoul(setting, NULL, 10) / 4;
	if (read_pages < 1)
		read_pages = 1;
	if (read_pages > PAGER_READ_MAXIMUM_PAGES)
		read_pages = PAGER_READ_MAXIMUM_PAGES;
	if (deep_read_pages < 1)
		deep_read_pages = 1;
	if (deep_read_pages > PAGER_READ_MAXIMUM_PAGES)
		deep_read_pages = PAGER_READ_MAXIMUM_PAGES;
	/* (the large paging reads only through it: a frame may be a page the kernel's map does not reach) */
	if (read_pages > 1 || large_paging)
		read_buffer = MmAllocateContiguousMemoryEx(read_pages << 12, 0, XBOX_PHYSICAL_HIGHEST, 4096, PAGE_READWRITE);
	setting = port_xbox_getenv("HALO3_XBOX_TAG_WRITE_KB");
	if (setting && setting[0] >= '0' && setting[0] <= '9')
		write_pages = strtoul(setting, NULL, 10) / 4;
	if (write_pages > PAGER_WRITE_MAXIMUM_PAGES)
		write_pages = PAGER_WRITE_MAXIMUM_PAGES;
	if (write_pages > 1)
		write_buffer = MmAllocateContiguousMemoryEx(write_pages << 12, 0, XBOX_PHYSICAL_HIGHEST, 4096, PAGE_READWRITE);
	/* the frames: on a console of 64 MB the pool's last pages, the blocks' own for good; on a larger one (no extra
	addresses: the blocks alone) a block of their own in the low 64 MB, 1 MB by default */
	setting = port_xbox_getenv("HALO3_XBOX_BLOCK_MEMORY_KB");
	block_frames = (setting && setting[0] >= '1' && setting[0] <= '9' ? strtoul(setting, NULL, 10) :
		extra && !large_paging ? PAGER_BLOCK_MEMORY_DEFAULT_KB : PAGER_BLOCK_MEMORY_LARGE_KB) >> 2;
	block_frames = (block_frames + 15) & ~15UL;
	if (extra)
		frame_maximum = bytes >> 12;
	else
	{
		void *frames = block_base ? MmAllocateContiguousMemoryEx(block_frames << 12, 0, XBOX_PHYSICAL_HIGHEST, 4096,
			PAGE_READWRITE) : NULL;

		frames_separate = frames ? MmGetPhysicalAddress(frames) : 0;
		frame_maximum = frames ? block_frames : 0;
	}
	frame_owner = frame_maximum ? calloc(frame_maximum, sizeof(*frame_owner)) : NULL;
	frame_pins = frame_maximum ? calloc(frame_maximum, 1) : NULL;
	if (!frame_owner || !frame_pins)
	{
		frame_owner = NULL;
		block_base = 0;
		block_frames = 0;
	}
	frame_count = block_frames;
	frames_bytes = frame_count << 12;
	if (extra)
	{
		map_bottom();
		pager_flush_all();
	}
	if (extra)
		snprintf(text, sizeof(text), "halo3-xbox:   the pager (nx_pager.c): %lu KB of addresses at %08lx-%08lx for the tags, %lu KB at "
			"%08lx for blocks moved out of the pool, %lu KB of the pool's memory for those blocks' pages "
			"(HALO3_XBOX_TAG_PAGING=0: none)\n", extra / 1024, extra_base, XBOX_WINDOW_END - 1, block_base ? PAGER_BLOCKS / 1024 : 0,
			block_base, frames_bytes / 1024);
	else
		snprintf(text, sizeof(text), "halo3-xbox:   the pager (nx_pager.c): %lu KB of addresses at %08lx for blocks moved out of the pool, "
			"%lu KB of memory at physical %08lx for their pages (HALO3_XBOX_PAGED_BLOCKS=0: none)\n",
			block_base ? PAGER_BLOCKS / 1024 : 0, block_base, frames_bytes / 1024, frames_separate);
	nx_print(text);
	swap_scratch_register();
}

/* the blocks taken, each at the same addresses whenever it is made again (the per-map ones: stage 4), its old pages
wiped then */
#define PAGER_SLOTS 8
static struct
{
	const char *what;
	unsigned long address, size;
} slots[PAGER_SLOTS];
static int slot_count;
/* the next block of the pool of at least this size is this one (its owner says so: xbox_pager_announce) */
static const char *announced_what;
static unsigned long announced_size;

void xbox_pager_announce(const char *what, unsigned long size)
{
	announced_what = block_base ? what : NULL;
	announced_size = size;
}

/* a block's pages out of memory and forgotten: the next touch of each is a page of zeros */
static void pager_discard(unsigned long address, unsigned long size)
{
	unsigned long at;

	RtlEnterCriticalSection(&pager_lock);
	for (at = address; at < address + size; at += 4096)
	{
		volatile unsigned long *entry = pager_pte(at);
		const unsigned long id = page_id(at);

		if (*entry & PAGER_PRESENT)
		{
			const unsigned long frame = frame_of_physical(*entry & 0xFFFFF000UL);

			if (frame < frame_maximum && frame_owner[frame] == id)
				frame_owner[frame] = 0;
			*entry = 0;
			pager_flush_page(at);
		}
		if (id)
			page_valid[(id - 1) >> 3] &= (unsigned char)~(1 << ((id - 1) & 7));
	}
	RtlLeaveCriticalSection(&pager_lock);
}

/* FIT64 SWAP SCRATCH: the visited bits of port/data's byte swap of a large resource page (page size / 8: Epitaph's
collision page 376 KB, Last Resort's 1.8 MB), which a 64 MB console's heap (340-400 KB free while a level loads) could
not give: such a page stayed in the disc's order and the collision BSP's first reader faulted. 2 MB of the block area's
addresses, reserved at start-up on a console with the pool's extra addresses and no large paging (64 MB; a larger
console keeps calloc alone): zeros at the first touch, frames from the clock, discarded after each page (no write to the
swap file, zeros again). One user at a time (another gets NULL and calloc). HALO3_XBOX_SWAP_SCRATCH=0: none.
FIT64 TAG SCRATCH (fit64_tag_scratch.py): the same addresses also serve the tags' byte swap when its own scratch and
the heap are used up (port_cache_swap_set_paged_scratch: High Ground's 19.3 MB of tags want 2.4 MB of visited bits),
handed out in order and discarded when the conversion ends; 3 MB, the bits of a 24 MB tag section. */
#define PAGER_SWAP_SCRATCH 0x00300000UL
extern void port_resource_swap_set_scratch(void *(*take)(size_t), void (*give)(void *, size_t), void (*failed)(size_t));
static unsigned long swap_scratch_address, swap_scratch_most, swap_scratch_uses;
static volatile long swap_scratch_busy, swap_scratch_lines;

static void swap_scratch_line(const char *what, size_t bytes)
{
	char text[200];

	if (__sync_add_and_fetch(&swap_scratch_lines, 1) > 24)
		return;
	snprintf(text, sizeof(text), "halo3-xbox: pager: %s (%lu KB of visited bits, a page of %lu KB; %lu uses so far)\n", what,
		(unsigned long)(bytes + 1023) / 1024, (unsigned long)(bytes * 8) / 1024, swap_scratch_uses);
	nx_print(text);
}

static void *swap_scratch_take(size_t bytes)
{
	if (bytes > PAGER_SWAP_SCRATCH)
	{
		swap_scratch_line("swap scratch: a request larger than the scratch, left to calloc", bytes);
		return NULL;
	}
	if (__sync_lock_test_and_set(&swap_scratch_busy, 1))
		return NULL;
	swap_open();
	install_fault_entry();
	swap_scratch_uses++;
	if (bytes > swap_scratch_most)
	{
		swap_scratch_most = bytes;
		swap_scratch_line("swap scratch: the largest request so far", bytes);
	}
	return (void *)swap_scratch_address;
}

static void swap_scratch_give(void *memory, size_t bytes)
{
	(void)memory;
	pager_discard(swap_scratch_address, (bytes + 4095) & ~(size_t)4095);
	__sync_lock_release(&swap_scratch_busy);
}

static void swap_scratch_failed(size_t bytes)
{
	swap_scratch_line("NO MEMORY for the visited bits of a resource page's byte swap: the page stays in the disc's order",
		bytes);
}

extern void port_cache_swap_set_paged_scratch(void *(*take)(size_t), void (*release)(void));
static unsigned long tag_scratch_used, tag_scratch_most;
/* FIT64 TAG OWNERS (fit64_tag_scratch.py): refusals, logged at the 1st, 2nd, 4th, 8th... */
static unsigned long tag_scratch_refused;
/* BUILD 90 (High Ground on a real 64 MB console: "the tags could not be put in the processor's byte order", while
xemu loaded it from the menu and at start): the only map whose conversion needs this scratch is High Ground (19.3 MB
of tags, 2472 KB of visited bits; the others' fit their own scratch or the heap), and the scratch was the resource
swap's too, one user at a time, so a resource page still being converted (the main menu's pages, read from a real
drive) made the tags' first request a refusal. The tags' conversion now has addresses of its own in the block area
(PAGER_TAG_SCRATCH, after the swap scratch; the blocks of a 64 MB console take 5632 KB of the other 9216), shared as
before only when the area has no room. tag_scratch_why: the last refusal's reason, for the failure's line
(xbox_pager_tags_conversion_failed); tag_scratch_last: the KB the last conversion used; own_scratch_last: what the
conversion's own scratch was (xbox_pager_scratch). */
#define PAGER_TAG_SCRATCH 0x00300000UL
static unsigned long tag_scratch_address, tag_scratch_last, own_scratch_last;
static int tag_scratch_shared;
static const char *tag_scratch_why = "none";

/* the tags' byte swap: the next bytes of the scratch (zeros: nothing has touched them since the last discard) */
static void *tag_scratch_take(size_t bytes)
{
	char text[200];
	unsigned long memory;

	bytes = (bytes + 15) & ~(size_t)15;
	if (tag_scratch_used + bytes > PAGER_TAG_SCRATCH)
	{
		tag_scratch_refused++;
		tag_scratch_why = "full";
		if (!(tag_scratch_refused & (tag_scratch_refused - 1)))
		{
			snprintf(text, sizeof(text), "halo3-xbox: pager: the tags' conversion asks for %lu KB more than its "
				"scratch has left (%lu KB used; %lu refusals so far)\n", (unsigned long)(bytes + 1023) / 1024,
				tag_scratch_used / 1024, tag_scratch_refused);
			nx_print(text);
		}
		return NULL;
	}
	if (!tag_scratch_used)
	{
		if (tag_scratch_shared && __sync_lock_test_and_set(&swap_scratch_busy, 1))
		{
			tag_scratch_refused++;
			tag_scratch_why = "in use by a resource page";
			nx_print("halo3-xbox: pager: THE TAGS' CONVERSION WAS REFUSED THE SWAP SCRATCH: a resource page's conversion "
				"has it\n");
			return NULL;
		}
		swap_open();
		install_fault_entry();
	}
	memory = tag_scratch_address + tag_scratch_used;
	tag_scratch_used += bytes;
	if (tag_scratch_used > tag_scratch_most)
	{
		tag_scratch_most = tag_scratch_used;
		snprintf(text, sizeof(text), "halo3-xbox: pager: the tags' conversion takes %lu KB of its paged scratch (%lu KB in "
			"all; its own scratch and the heap had no room)\n", (unsigned long)(bytes + 1023) / 1024,
			(tag_scratch_used + 1023) / 1024);
		nx_print(text);
	}
	return (void *)memory;
}

/* the conversion is over: every page of it discarded (zeros again), the scratch free for the resource swap */
static void tag_scratch_release(void)
{
	if (!tag_scratch_used)
		return;
	pager_discard(tag_scratch_address, (tag_scratch_used + 4095) & ~4095UL);
	tag_scratch_last = (tag_scratch_used + 1023) / 1024;
	tag_scratch_used = 0;
	if (tag_scratch_shared)
		__sync_lock_release(&swap_scratch_busy);
}

/* BUILD 90: why a map's tags could not be converted, in ONE line the exit screen keeps (the screen shows the last
dozen rows, and the old two lines scrolled the check's line off): the failing check's line in port/data/cache_swap.cpp,
the tags' size, and the scratch the conversion had */
void xbox_pager_tags_conversion_failed(unsigned long line, unsigned long size, unsigned long header, unsigned long base)
{
	char text[320];

	snprintf(text, sizeof(text), "halo3-xbox: tags: CONVERSION FAILED, cache_swap.cpp line %lu; tags %lu KB, header %08lx, "
		"base %08lx; own scratch %lu KB; paged scratch %s at %08lx, %lu KB last used, %lu refused (%s)\n", line,
		size / 1024, header, base, own_scratch_last / 1024, !tag_scratch_address ? "NONE" : tag_scratch_shared ? "shared" :
		"own", tag_scratch_address, tag_scratch_last, tag_scratch_refused, tag_scratch_why);
	nx_print(text);
}

static void swap_scratch_register(void)
{
	const char *setting = port_xbox_getenv("HALO3_XBOX_SWAP_SCRATCH");
	char text[300];

	if (!pool_extra || large_paging || !block_base || (setting && setting[0] == '0') ||
		block_used + PAGER_SWAP_SCRATCH > PAGER_BLOCKS)
	{
		/* (still told of a page left unconverted) */
		port_resource_swap_set_scratch(NULL, NULL, swap_scratch_failed);
		return;
	}
	swap_scratch_address = block_base + block_used;
	block_used += PAGER_SWAP_SCRATCH;
	/* BUILD 90: the tags' conversion's own addresses after it, if the area has room (else the swap scratch, shared) */
	if (block_used + PAGER_TAG_SCRATCH <= PAGER_BLOCKS)
	{
		tag_scratch_address = block_base + block_used;
		block_used += PAGER_TAG_SCRATCH;
		tag_scratch_shared = 0;
	}
	else
	{
		tag_scratch_address = swap_scratch_address;
		tag_scratch_shared = 1;
	}
	port_resource_swap_set_scratch(swap_scratch_take, swap_scratch_give, swap_scratch_failed);
	port_cache_swap_set_paged_scratch(tag_scratch_take, tag_scratch_release);
	snprintf(text, sizeof(text), "halo3-xbox: pager: the resource swap's scratch (a large page's visited bits), %lu KB of the "
		"block area at %08lx; the tags' byte swap's when its own has no room, %lu KB at %08lx (%s)\n", PAGER_SWAP_SCRATCH / 1024,
		swap_scratch_address, (tag_scratch_shared ? PAGER_SWAP_SCRATCH : PAGER_TAG_SCRATCH) / 1024, tag_scratch_address,
		tag_scratch_shared ? "shared: the block area has no room for its own" : "its own");
	nx_print(text);
}

/* the override of physical_memory_map.cpp, at each block the pool is asked for: a block the pager takes gets
addresses in the block area instead of the stage's (NULL: the stage's, as always). Taken: the network's heap (the
large block of network_memory_initialize; its views, 64 KB, stay), the network's shared world (the large block of
network_memory_shared_initialize, made again with each map), and what an owner announces (a game's interface pool:
user_interface_memory.cpp). */
extern void network_memory_initialize(void);
extern void network_memory_shared_initialize(void);

void *xbox_pager_relocate(unsigned long size, long stage, void *caller)
{
	const unsigned long from = (unsigned long)caller;
	const char *what = NULL;
	unsigned long address;
	char text[200];
	int slot;

	if (!block_base)
		return NULL;
	if (announced_what && size >= announced_size)
	{
		const char *setting = port_xbox_getenv("HALO3_XBOX_PAGED_RUNTIME");

		what = announced_what;
		announced_what = NULL;
		if (!strcmp(what, "the runtime state") && setting && setting[0] == '0')
			return NULL;
	}
	else if (stage == 1 && from - (unsigned long)network_memory_initialize < 0x400UL && size >= 0x40000UL)
		what = "the network's heap";
	else if (from - (unsigned long)network_memory_shared_initialize < 0x400UL && size >= 0x40000UL)
		what = "the network's shared world";
	if (!what)
		return NULL;
	/* (on a larger console the network's two stay unless HALO3_XBOX_PAGED_BLOCKS=1) */
	if (!pool_extra && blocks_wanted == 1 && !strncmp(what, "the network", 11))
		return NULL;
	size = (size + 0xFFFFUL) & ~0xFFFFUL;
	for (slot = 0; slot < slot_count; slot++)
	{
		if (slots[slot].what == what && size <= slots[slot].size)
		{
			pager_discard(slots[slot].address, slots[slot].size);
			return (void *)slots[slot].address;
		}
	}
	if (slot_count == PAGER_SLOTS || block_used + size > PAGER_BLOCKS || !swap_open())
	{
		snprintf(text, sizeof(text), "halo3-xbox: pager: %s (%lu KB) stays in the pool: %s\n", what, size / 1024,
			slot_count == PAGER_SLOTS || block_used + size > PAGER_BLOCKS ? "the block area is full" : "no swap file");
		nx_print(text);
		return NULL;
	}
	address = block_base + block_used;
	block_used += size;
	slots[slot_count].what = what;
	slots[slot_count].address = address;
	slots[slot_count++].size = size;
	install_fault_entry();
	snprintf(text, sizeof(text), "halo3-xbox: pager: %s, %lu KB, is out of the pool's memory at %08lx (paged, from %s)\n", what,
		size / 1024, address, swap_path);
	nx_print(text);
	return (void *)address;
}

/* havok_memory.cpp, as it makes Havok's runtime pool (at a map's start and each reset of the physics): addresses for all
of it on a deep map, zeros at the first touch, frames as they are used; NULL for any other map (the 512 KB of the
program's zeroed data that a console of 64 MB keeps: enough for a match, not for The Covenant's fights) */
void *xbox_pager_physics(unsigned long bytes)
{
	if (!deep || !block_base)
		return NULL;
	xbox_pager_announce("the physics' memory", bytes);
	return xbox_pager_relocate(bytes, 0, NULL);
}

/* the memory a map's tags could have for their load: from the stage's free part to the blocks' frames */
static unsigned long room_from(unsigned long free_begin)
{
	const unsigned long end = pool_window + pool_bytes - (block_frames << 12);

	return free_begin < end ? end - free_begin : 0;
}

static unsigned long pager_room_kept, free_begin_kept;
/* (night camp 05) the last map's pages found in the blocks' frames at a map change, and evictions whose page's entry
maps another frame or memory now: both are logged at the next map change */
static unsigned long stale_dropped, stale_skipped;

unsigned long xbox_pager_room(void)
{
	return pager_room_kept;
}

/* ---------- lent memory (build 99)

The page cache's memory part holds the GPU's pages, and a level is given as much of it as its largest zone set needs:
in play some of it is empty (The Covenant 13 to 26 MB of 48, Sierra 117 16.5) while the level's tags and the cache's
processor part take turns in the pager's frames. The empty pages are lent: they become frames of the pager until the
game places something there.

The resource manager offers its empty ranges after each change of the zone set (xbox_pager_lend: a whole new list),
under its own lock. They are taken LEND_WAIT_US later, at a fault that wants a frame: until then the GPU may still be
drawing from what was there. A lent page has no entry at its own address. xbox_pager_lend_take, at every placement in
the memory part (tag_resource_cache_paging.cpp, before anything is read or written there), and at a file transfer's
start, puts the frame's page out and the memory back at its address; a touch that comes without that is a fault, and
does the same (counted: there should be none).

A frame's number counts the pool's pages from its end, so the memory part's pages have numbers past the frames': their
owners say what they are (the cache's, offered, or lent as any frame: 0 free, or the page in it), and the clock goes on
over them up to lend_limit. HALO3_XBOX_LEND=0: none. */
#define LEND_CACHE 0xFFFFU
#define LEND_OFFERED 0xFFFEU
#define LEND_WAIT_US 1500000ULL
void xbox_pager_lend_take(unsigned long begin, unsigned long bytes);
static int lend_wanted = -1, lend_ready;
static unsigned long lend_limit, lend_offered, lend_pages, lend_most, lend_returned, lend_touched;
static unsigned long long lend_at;

/* the frames the clock goes over: the pager's own, and up to the last one lent */
static unsigned long frames_all(void)
{
	return lend_limit > frame_count ? lend_limit : frame_count;
}

/* the frame number of an address in the memory part (frame_maximum: none) */
static unsigned long lend_frame(unsigned long address)
{
	if (!lend_ready || address - pool_window >= split_begin - pool_window)
		return frame_maximum;
	return (pool_bytes >> 12) - 1 - ((address - pool_window) >> 12);
}

static unsigned long lend_address(unsigned long frame)
{
	return pool_window + (((pool_bytes >> 12) - 1 - frame) << 12);
}

/* the memory back at its own address; under pager_lock, the frame empty */
static void lend_restore(unsigned long frame)
{
	const unsigned long address = lend_address(frame);

	frame_owner[frame] = LEND_CACHE;
	*pager_pte(address) = frame_physical(frame) | PAGER_PRESENT | PAGER_WRITABLE | PAGER_ACCESSED | PAGER_DIRTY;
	pager_flush_page(address);
	lend_pages--;
	lend_returned++;
}

/* the offered pages become frames, the clock's hand on the first of them; under pager_lock */
static void lend_begin(void)
{
	unsigned long frame, first = 0;

	for (frame = frame_count; frame < frame_maximum && lend_offered; frame++)
	{
		if (frame_owner[frame] != LEND_OFFERED)
			continue;
		*pager_pte(lend_address(frame)) = 0;
		frame_owner[frame] = 0;
		lend_offered--;
		lend_pages++;
		if (!first)
			first = frame;
		if (frame >= lend_limit)
			lend_limit = frame + 1;
	}
	lend_offered = 0;
	pager_flush_all();
	if (first)
		hand = first;
	if (lend_pages > lend_most)
		lend_most = lend_pages;
}

/* every lent page back, at a map change: the blocks' pages written out, the last map's dropped; under pager_lock */
static int frame_evict(unsigned long frame);
static void lend_end(void)
{
	unsigned long frame;

	if (!lend_ready)
		return;
	for (frame = frame_count; frame < frame_maximum; frame++)
	{
		const unsigned long id = frame_owner[frame];

		if (id < LEND_OFFERED)
		{
			if (id && id <= PAGER_BLOCK_PAGES && !frame_evict(frame))
				nx_print("halo3-xbox: pager: A BLOCK'S PAGE COULD NOT BE WRITTEN TO THE SWAP FILE: its contents are lost\n");
			if (frame_owner[frame])
			{
				volatile unsigned long *entry = pager_pte(page_address(frame_owner[frame]));

				if ((*entry & PAGER_PRESENT) && frame_of_physical(*entry & 0xFFFFF000UL) == frame)
					*entry = 0;
			}
			lend_restore(frame);
		}
		frame_owner[frame] = 0;
	}
	pager_flush_all();
	lend_ready = 0;
	lend_limit = lend_offered = lend_pages = 0;
	hand = 0;
}

static void lend_offer(const unsigned long *ranges, unsigned long count)
{
	unsigned long index, frame, address;

	if (lend_wanted < 0)
	{
		const char *setting = port_xbox_getenv("HALO3_XBOX_LEND");

		lend_wanted = !(setting && setting[0] == '0');
	}
	if (!lend_wanted || !split_active || !frame_owner)
		return;
	RtlEnterCriticalSection(&pager_lock);
	if (split_active)
	{
		if (!lend_ready)
		{
			for (frame = frame_count; frame < frame_maximum; frame++)
				frame_owner[frame] = LEND_CACHE;
			lend_ready = 1;
		}
		else
			for (frame = frame_count; frame < frame_maximum && lend_offered; frame++)
				if (frame_owner[frame] == LEND_OFFERED)
				{
					frame_owner[frame] = LEND_CACHE;
					lend_offered--;
				}
		lend_offered = 0;
		for (index = 0; index < count; index++)
			for (address = (ranges[2 * index] + 4095) & ~4095UL; address + 4096 <= ranges[2 * index + 1]; address += 4096)
			{
				frame = lend_frame(address);
				if (frame < frame_count || frame >= frame_maximum || frame_owner[frame] != LEND_CACHE)
					continue;
				frame_owner[frame] = LEND_OFFERED;
				lend_offered++;
			}
		lend_at = nx_microseconds() + LEND_WAIT_US;
	}
	RtlLeaveCriticalSection(&pager_lock);
}

/* the page cache's empty ranges now (pairs of addresses, begin and end), in place of the last list; under the resource
manager's lock. (A deep map's page cache has no memory of its own: there the list is the renderer's, below.) */
void xbox_pager_lend(const unsigned long *ranges, unsigned long count)
{
	if (!deep)
		lend_offer(ranges, count);
}

/* (build 105) a deep map: the free ranges of the renderer's memory, which the pages in use want more (The Storm drew
from 7.6 of its 12 MB while its pages waited for the disk); pairs of physical addresses, a whole new list. The renderer
takes them back at each placement (xbox_pager_view_take). */
void xbox_pager_view_free(unsigned long *ranges, unsigned long count)
{
	unsigned long index;

	if (!deep || !view_bytes)
		return;
	for (index = 0; index < 2 * count; index++)
		ranges[index] = ranges[index] - pool_physical + pool_window;
	lend_offer(ranges, count);
}

void xbox_pager_view_take(unsigned long physical, unsigned long bytes)
{
	if (deep && view_bytes)
		xbox_pager_lend_take(physical - pool_physical + pool_window, bytes);
}

/* the reads of the swap file since the map began: whether the pages want memory */
unsigned long xbox_pager_reads(void)
{
	return reads_total;
}

/* the game takes these addresses of the memory part: memory again, whatever a frame there held put out first */
void xbox_pager_lend_take(unsigned long begin, unsigned long bytes)
{
	unsigned long address, frame, tries;

	if (!lend_ready || !bytes)
		return;
	RtlEnterCriticalSection(&pager_lock);
	for (address = begin & ~4095UL; address < begin + bytes; address += 4096)
	{
		for (tries = 0; tries < 4000; tries++)
		{
			frame = lend_frame(address);
			if (frame < frame_count || frame >= frame_maximum || frame_owner[frame] == LEND_CACHE)
				break;
			if (frame_owner[frame] == LEND_OFFERED)
			{
				frame_owner[frame] = LEND_CACHE;
				lend_offered--;
				break;
			}
			if (!frame_kept(frame) && (!frame_owner[frame] || frame_evict(frame)))
			{
				lend_restore(frame);
				break;
			}
			/* (a file transfer keeps it, or the swap file did not take it: again in a millisecond) */
			RtlLeaveCriticalSection(&pager_lock);
			pager_pause_ms(1);
			RtlEnterCriticalSection(&pager_lock);
		}
		if (tries == 4000)
		{
			char text[160];

			snprintf(text, sizeof(text), "halo3-xbox: pager: A LENT PAGE AT %08lx DID NOT COME BACK in four seconds\n", address);
			nx_print(text);
		}
	}
	RtlLeaveCriticalSection(&pager_lock);
}

/* whether this address is a lent page's own */
static int lend_absent(unsigned long address)
{
	const unsigned long frame = lend_frame(address);

	return frame >= frame_count && frame < frame_maximum && frame_owner[frame] < LEND_OFFERED;
}

/* a lent page's own memory, for xbox_pool_physical_address (the runs of physical memory are worked out over all of the
memory part, whatever is lent); 0: not a lent page */
unsigned long xbox_pager_lent_physical(unsigned long address)
{
	return lend_absent(address) ? frame_physical(lend_frame(address)) : 0;
}

static void lend_report(void)
{
	char text[240];

	if (evict_failures != evict_failures_told)
	{
		evict_failures_told = evict_failures;
		snprintf(text, sizeof(text), "halo3-xbox: pager: %lu TIMES A PAGE COULD NOT BE WRITTEN TO THE SWAP FILE: it keeps its "
			"memory\n", evict_failures);
		nx_print(text);
	}
	if (!lend_ready)
		return;
	snprintf(text, sizeof(text), "halo3-xbox: pager: lent: %lu KB of the page cache's empty memory are frames (at most %lu KB; "
		"%lu KB offered), %lu KB came back, %lu pages of it at a touch\n", lend_pages * 4, lend_most * 4, lend_offered * 4,
		lend_returned * 4, lend_touched);
	nx_log_quiet(text);
}

/* PAGER WRITE RUNS: a neighbour of the page being written back that may go with it: in a frame of its own, written since
the swap file had it, and not held by a transfer */
static int page_joins_write(unsigned long id, unsigned long address)
{
	unsigned long entry, frame;

	if (id < 1 || id > PAGER_PAGES || page_address(id) != address || (!pager_paged && page_is_tag(id)))
		return 0;
	entry = *pager_pte(address);
	if ((entry & (PAGER_PRESENT | PAGER_DIRTY)) != (PAGER_PRESENT | PAGER_DIRTY))
		return 0;
	frame = frame_of_physical(entry & 0xFFFFF000UL);
	return frame < frames_all() && frame_owner[frame] == id && !frame_kept(frame);
}

/* the page (already out of its address, in this frame) and its neighbours into the swap file; under pager_lock */
static int pages_write(unsigned long frame, unsigned long id, unsigned long address)
{
	unsigned long before = 0, after = 0, index;
	int written;

	while (before + 1 < (deep_write_buffer ? PAGER_DEEP_RUN : write_pages) && id > before + 1 && page_joins_write(id - before - 1, address - ((before + 1) << 12)))
		before++;
	while (before + after + 1 < (deep_write_buffer ? PAGER_DEEP_RUN : write_pages) && page_joins_write(id + after + 1, address + ((after + 1) << 12)))
		after++;
	for (index = 0; index <= before + after; index++)
	{
		const unsigned long page = address + (index << 12) - (before << 12);

		if (index != before)
		{
			/* (the mark off before the copy: a write from here on marks the page again, and it goes out again) */
			__sync_fetch_and_and(pager_pte(page), ~PAGER_DIRTY);
			pager_flush_page(page);
			/* (through its frame: a look at the page itself would mark it as used) */
			memcpy((deep_write_buffer ? deep_write_buffer : write_buffer) + (index << 12), frame_memory(frame_of_physical(*pager_pte(page) & 0xFFFFF000UL)), 4096);
		}
		else
			memcpy((deep_write_buffer ? deep_write_buffer : write_buffer) + (index << 12), frame_memory(frame), 4096);
	}
	written = swap_io(1, (id - before - 1) << 12, deep_write_buffer ? deep_write_buffer : write_buffer, (before + after + 1) << 12);
	for (index = 0; index <= before + after; index++)
	{
		const unsigned long other = id + index - before;

		if (index == before)
			continue;
		if (written)
			page_valid[(other - 1) >> 3] |= (unsigned char)(1 << ((other - 1) & 7));
		else
			__sync_fetch_and_or(pager_pte(address + (index << 12) - (before << 12)), PAGER_DIRTY);
	}
	if (written)
		written_pages_total += before + after;
	return written;
}

/* a page out of its frame: written back first if its dirty bit says it was written (0: it could not be, and stays) */
static int frame_evict(unsigned long frame)
{
	const unsigned long id = frame_owner[frame], address = page_address(id);
	volatile unsigned long *entry = pager_pte(address);
	unsigned long flags, old;

	/* (night camp 05) an owner whose address another frame or memory has now is stale (a map change): forget it and
	leave the entry, and the swap file's copy, alone */
	if ((*entry & PAGER_PRESENT) && frame_of_physical(*entry & 0xFFFFF000UL) != frame)
	{
		frame_owner[frame] = 0;
		stale_skipped++;
		return 1;
	}
	/* out, with no other thread between the look and the removal */
	__asm__ __volatile__("pushfl\n\tpopl %0\n\tcli" : "=r"(flags) : : "memory");
	old = __sync_lock_test_and_set(entry, 0UL);
	pager_flush_page(address);
	__asm__ __volatile__("pushl %0\n\tpopfl" : : "r"(flags) : "memory", "cc");
	if (old & PAGER_DIRTY)
	{
		void *from = write_buffer ? NULL : frame_memory(frame);

		/* (the large paging writes from contiguous memory only) */
		if (evict_bounce && from)
		{
			memcpy(evict_bounce, from, 4096);
			from = evict_bounce;
		}
		if (from ? !swap_io(1, (id - 1) << 12, from, 4096) : !pages_write(frame, id, address))
		{
			evict_failures++;
			*entry = old;
			return 0;
		}
		written_pages_total++;
		page_valid[(id - 1) >> 3] |= (unsigned char)(1 << ((id - 1) & 7));
		writes_total++;
		writes_line++;
	}
	frame_owner[frame] = 0;
	return 1;
}

/* BUILD 75: every map's load counts here. What keeps pointers into a map's tags or page cache from frame to frame
(the renderer's particle looks hold texture headers) lets them go when the count moves on. */
static volatile unsigned long map_generation;

unsigned long xbox_map_generation(void)
{
	return map_generation;
}

/* a map's tags have their block [tags, END), and the stage's free part starts at free_begin: every tag page in memory
for the load. 0: there is not memory enough for that. */
int xbox_pager_tags_placed(void *tags, unsigned long size, void *free_begin, const char *path)
{
	unsigned long frame, page, pages;

	map_generation++;
	/* (the deep paging) the renderer's copies of the last map's textures and vertices, before their memory is taken */
	if (view_bytes)
		xr_view_cache_end();
	/* MAP CHANGE ROOM: the C heap gives back what the last map left unused */
	nx_heap_room(path ? path : "a map");
	/* MEMORY LEDGER: what the last map left behind, at each map's load */
	nx_memory_ledger_line(path);
	if (!pool_extra)
		return 1;
	(void)size;
	pager_io_drain("a map's tags placed");
	write_copy_stop();
	RtlEnterCriticalSection(&pager_lock);
	/* the last map's paging off; a late touch of its tags is then the kernel's fault, not a stale frame (its page cache's
	pager part too: the frames below drop its pages, as the tags') */
	pager_paged = 0;
	deep = deep_loading = 0;
	learn_on = 0;
	view_begin = view_bytes = copy_buffer = 0;
	deep_read_buffer = deep_write_buffer = loader_buffer = NULL;
	loader_from = loader_to = 0;
	lend_end();
	split_active = 0;
	free_begin_kept = (unsigned long)free_begin;
	/* (night camp 05) the blocks' own frames too: the clock gives any page any frame, so one of them may hold a page of
	the last map (a tag, or one of its page cache's pager part), dead now as the others. Left there, its owner outlived
	the map, and the clock's eviction of the frame emptied the entry of that old address, whatever the new map had
	there (Sierra 117 -> Crow's Nest: the split tables' memory, and an access violation in the resource manager's
	initialize_for_new_map) */
	for (frame = 0; frame < block_frames && frame < frame_count; frame++)
	{
		const unsigned long id = frame_owner[frame];
		volatile unsigned long *entry;

		if (id <= PAGER_BLOCK_PAGES)
			continue;
		entry = pager_pte(page_address(id));
		if ((*entry & PAGER_PRESENT) && frame_of_physical(*entry & 0xFFFFF000UL) == frame)
			*entry = 0;
		frame_owner[frame] = 0;
		stale_dropped++;
	}
	/* every frame past the blocks' own emptied: the last map's tags (dead now) and blocks' pages the clock put there
	(written back) */
	for (frame = block_frames; frame < frame_count; frame++)
	{
		if (!frame_owner[frame])
			continue;
		if (frame_owner[frame] <= PAGER_BLOCK_PAGES && !frame_evict(frame))
			nx_print("halo3-xbox: pager: A BLOCK'S PAGE COULD NOT BE WRITTEN TO THE SWAP FILE: its contents are lost\n");
		if (frame_owner[frame])
			*pager_pte(page_address(frame_owner[frame])) = 0;
		frame_owner[frame] = 0;
	}
	/* the last map's tag pages that were out: the swap file's copies are stale from here */
	memset(page_valid + PAGER_BLOCK_PAGES / 8, 0, sizeof(page_valid) - PAGER_BLOCK_PAGES / 8);
	snprintf(pager_map, sizeof(pager_map), "%s", path ? path : "a map");
	tags_begin = (unsigned long)tags;
	tags_bytes = XBOX_WINDOW_END - tags_begin;
	pager_room_kept = room_from((unsigned long)free_begin);
	/* the deep paging: no page of the tags in memory yet, the frames all of the bottom's free memory but a megabyte the
	file is read through (xbox_pager_deep_bounce), and paging on from here: xbox_pager_deep_store puts the tags in the swap
	file, the conversion takes its pages as it goes */
	if (deep_wanted && !large_paging && pool_extra == PAGER_EXTRA_DEEP && tags_begin > extra_base &&
		(deep_wanted == 2 || deep_next) && !strstr(pager_map, "mainmenu"))
	{
		const unsigned long pool_end = pool_window + pool_bytes;
		const unsigned long bounce_end = ((unsigned long)free_begin + PAGER_DEEP_BOUNCE + 0xFFFFUL) & ~0xFFFFUL;

		RtlLeaveCriticalSection(&pager_lock);
		if (!swap_open() || !swap_low_open() || bounce_end + 0x400000UL > pool_end)
			return 0;
		install_fault_entry();
		RtlEnterCriticalSection(&pager_lock);
		frames_bytes = pool_end - bounce_end;
		frame_count = frames_bytes >> 12;
		hand = 0;
		map_bottom();
		for (page = 0; page < tags_bytes >> 12; page++)
			*pager_pte(tags_begin + (page << 12)) = 0;
		pager_flush_all();
		deep_scratch_begin = bounce_end > paged_base ? bounce_end : paged_base;
		deep_scratch_end = tags_begin;
		deep_loading = 1;
		pager_paged = 1;
		reads_total = writes_total = written_pages_total = zeros_total = faults_line = block_faults_line = writes_line = read_us_line = 0;
		longest_us_line = read_ahead_line = cache_faults_line = 0;
		line_at = nx_microseconds();
		RtlLeaveCriticalSection(&pager_lock);
		{
			char text[240];

			snprintf(text, sizeof(text), "halo3-xbox: pager: %s: the deep paging: %lu KB of tags through %lu KB of memory; %lu KB of "
				"addresses for the conversion's tables (HALO3_XBOX_DEEP_PAGING)\n", pager_map, tags_bytes / 1024,
				frames_bytes / 1024, (deep_scratch_end - deep_scratch_begin) / 1024);
			nx_print(text);
		}
		return 1;
	}
	if (tags_bytes > pager_room_kept || tags_begin < extra_base || ((block_frames << 12) + tags_bytes) >> 12 > frame_maximum)
	{
		RtlLeaveCriticalSection(&pager_lock);
		return 0;
	}
	/* page i of the tags in the frame (blocks' + tags' frames) - 1 - i: one ascending run, just below the blocks' */
	frames_bytes = (block_frames << 12) + tags_bytes;
	frame_count = frames_bytes >> 12;
	/* (AUDIT 72: the hand starts over: left past a smaller map's frames, the next take gave the frame at the hand,
	outside the frames, as free) */
	hand = 0;
	pages = tags_bytes >> 12;
	map_bottom();
	for (page = 0; page < pages; page++)
	{
		frame = frame_count - 1 - page;
		frame_owner[frame] = (unsigned short)page_id(tags_begin + (page << 12));
		*pager_pte(tags_begin + (page << 12)) = frame_physical(frame) | PAGER_PRESENT | PAGER_WRITABLE | PAGER_ACCESSED |
			PAGER_DIRTY;
	}
	pager_flush_all();
	RtlLeaveCriticalSection(&pager_lock);
	if (stale_dropped || stale_skipped)
	{
		char text[160];

		snprintf(text, sizeof(text), "halo3-xbox: pager: %lu pages of the last map in the blocks' frames dropped, %lu stale "
			"evictions skipped (night camp 05)\n", stale_dropped, stale_skipped);
		nx_print(text);
		stale_dropped = stale_skipped = 0;
	}
	return 1;
}

/* ---------- the deep paging, for cache_files.cpp and the renderer */

/* before a map's tags are placed: whether its scenario is the campaign's */
void xbox_pager_deep_next(int campaign)
{
	deep_next = campaign;
}

/* while a deep map's tags load: the memory its file is read into, a piece at a time (0: the map is not one) */
void *xbox_pager_deep_bounce(unsigned long *bytes)
{
	*bytes = PAGER_DEEP_BOUNCE;
	return deep_loading ? (void *)((free_begin_kept + 0xFFFUL) & ~0xFFFUL) : NULL;
}

/* a piece of the tags (whole pages) from that memory to the swap file */
int xbox_pager_deep_store(unsigned long address, const void *from, unsigned long bytes)
{
	const unsigned long physical = pool_physical + ((unsigned long)from - pool_window);
	unsigned long offset, page;

	bytes = (bytes + 0xFFFUL) & ~0xFFFUL;
	if (address < tags_begin || address + bytes > tags_begin + tags_bytes)
		return 0;
	for (offset = 0; offset < bytes; offset += 0x40000UL)
		if (!swap_io(1, ((page_id(address) - 1) << 12) + offset, (void *)(0x80000000UL | (physical + offset)),
			bytes - offset < 0x40000UL ? bytes - offset : 0x40000UL))
			return 0;
	RtlEnterCriticalSection(&pager_lock);
	for (page = 0; page < bytes >> 12; page++)
	{
		const unsigned long id = page_id(address + (page << 12));

		page_valid[(id - 1) >> 3] |= (unsigned char)(1 << ((id - 1) & 7));
	}
	RtlLeaveCriticalSection(&pager_lock);
	return 1;
}

/* (the memory's first 256 KB: at the load's middle piece memory the stage has not given out, then the renderer's) */
static void deep_buffers(void)
{
	const unsigned long at = 0x80000000UL | (pool_physical + (((free_begin_kept + 0xFFFUL) & ~0xFFFUL) - pool_window));

	deep_read_buffer = (unsigned char *)at;
	deep_write_buffer = (unsigned char *)(at + PAGER_DEEP_BUFFER);
}

/* the conversion's tables: zeros of the hole, as many as there are addresses */
void *xbox_pager_deep_scratch(unsigned long *bytes)
{
	if (deep_loading)
		deep_buffers();
	*bytes = deep_scratch_end - deep_scratch_begin;
	return deep_loading ? (void *)deep_scratch_begin : NULL;
}

/* ---------- the loader: the renderer's copies that a disk must be asked for, on a thread of their own. The next one is the
nearest one on in the swap file, and one read takes in the others that lie within its 128 KB. */
#define LOADER_JOBS 1536
static struct loader_job
{
	unsigned char *to;
	unsigned long from, bytes;
	volatile unsigned char *state;
} loader_jobs[LOADER_JOBS];
static volatile unsigned long loader_count;
static volatile unsigned char *volatile loader_active;
static unsigned long loader_place, loader_done, loader_reads, loader_read_kb, loader_most;
static RTL_CRITICAL_SECTION loader_lock;
static RTL_CRITICAL_SECTION write_copy_lock;
static HANDLE loader_event;

/* a piece's bytes into the renderer's memory: from the page where it is in memory (through its frame: no use of it by the
game), else from the loader's buffer, read again where it does not hold them */
static void loader_copy(unsigned char *to, unsigned long address, unsigned long bytes)
{
	while (bytes)
	{
		const unsigned long page = address & ~0xFFFUL, id = page_id(address), offset = (id - 1) << 12;
		unsigned long part = 0x1000UL - (address & 0xFFFUL), end, index, entry;
		int have = 1;

		if (part > bytes)
			part = bytes;
		RtlEnterCriticalSection(&pager_lock);
		entry = *pager_pte(page);
		if (entry & PAGER_PRESENT)
			memcpy(to, (const char *)frame_memory(frame_of_physical(entry & 0xFFFFF000UL)) + (address & 0xFFFUL), part);
		else if (!(page_valid[(id - 1) >> 3] & (1 << ((id - 1) & 7))))
			memset(to, 0, part);
		else if (!loader_stale && offset >= loader_from && offset < loader_to)
			memcpy(to, loader_buffer + (offset - loader_from) + (address & 0xFFFUL), part);
		else
		{
			/* the read: this piece, and the waiting ones it can take in */
			have = 0;
			end = ((address + bytes + 0xFFFUL) & ~0xFFFUL) - page;
			if (end < 0x8000UL)
				end = 0x8000UL;
			RtlEnterCriticalSection(&loader_lock);
			for (index = 0; index < loader_count; index++)
			{
				const unsigned long from = loader_jobs[index].from;

				if (from >= page && from < page + PAGER_DEEP_BUFFER && from + loader_jobs[index].bytes > page + end)
					end = ((from + loader_jobs[index].bytes + 0xFFFUL) & ~0xFFFUL) - page;
			}
			RtlLeaveCriticalSection(&loader_lock);
			if (end > PAGER_DEEP_BUFFER)
				end = PAGER_DEEP_BUFFER;
			if (page + end > split_end)
				end = split_end - page;
			loader_from = offset;
			loader_to = offset + end;
			loader_stale = 0;
		}
		RtlLeaveCriticalSection(&pager_lock);
		if (!have)
		{
			loader_reads++;
			loader_read_kb += end >> 10;
			if (swap_io(0, offset, loader_buffer, end))
				continue;
			loader_from = loader_to = 0;
			memset(to, 0, part);
		}
		to += part;
		address += part;
		bytes -= part;
	}
}

static DWORD __stdcall loader_thread(LPVOID unused)
{
	(void)unused;
	for (;;)
	{
		struct loader_job job;
		unsigned long index, best = 0, lowest = 0;
		int ahead = 0;

		if (!loader_count)
			WaitForSingleObject(loader_event, INFINITE);
		RtlEnterCriticalSection(&loader_lock);
		if (!loader_count)
		{
			RtlLeaveCriticalSection(&loader_lock);
			continue;
		}
		for (index = 0; index < loader_count; index++)
		{
			const unsigned long from = loader_jobs[index].from;

			if (from >= loader_place && (!ahead || from < loader_jobs[best].from))
			{
				best = index;
				ahead = 1;
			}
			if (from < loader_jobs[lowest].from)
				lowest = index;
		}
		if (!ahead)
			best = lowest;
		job = loader_jobs[best];
		loader_jobs[best] = loader_jobs[--loader_count];
		loader_active = job.state;
		loader_place = job.from;
		RtlLeaveCriticalSection(&loader_lock);
		loader_copy(job.to, job.from, job.bytes);
		/* the bytes out of the processor's cache, then the word that they are there */
		__asm__ __volatile__("wbinvd" ::: "memory");
		*job.state = 0;
		loader_active = NULL;
		loader_done++;
	}
	return 0;
}

static void loader_begin(void)
{
	DWORD id;

	if (loader_event)
		return;
	RtlInitializeCriticalSection(&loader_lock);
	RtlInitializeCriticalSection(&write_copy_lock);
	loader_event = CreateEventA(NULL, FALSE, FALSE, NULL);
	if (!CreateThread(NULL, 16384, loader_thread, NULL, 0, &id))
		nx_print("halo3-xbox: pager: NO THREAD FOR THE LOADER\n");
}

int xbox_pager_deep_active(void)
{
	return deep;
}

/* whether a copy of these bytes needs nothing of the disk */
int xbox_pager_copy_ready(const void *from, unsigned long bytes)
{
	unsigned long page = (unsigned long)from & ~0xFFFUL;
	const unsigned long end = (unsigned long)from + bytes;

	if (!xbox_pager_deep_page(from))
		return 1;
	for (; page < end; page += 0x1000UL)
	{
		const unsigned long id = page_id(page);

		if (!(*pager_pte(page) & PAGER_PRESENT) && (page_valid[(id - 1) >> 3] & (1 << ((id - 1) & 7))))
			return 0;
	}
	return 1;
}

/* a copy asked of the loader: *state is 1 until its bytes are there. 0: too many wait already */
int xbox_pager_copy_start(void *to, const void *from, unsigned long bytes, volatile unsigned char *state)
{
	int asked = 0;

	RtlEnterCriticalSection(&loader_lock);
	if (loader_count < LOADER_JOBS)
	{
		struct loader_job *job = &loader_jobs[loader_count];

		job->to = to;
		job->from = (unsigned long)from;
		job->bytes = bytes;
		job->state = state;
		*state = 1;
		loader_count++;
		if (loader_count > loader_most)
			loader_most = loader_count;
		asked = 1;
	}
	RtlLeaveCriticalSection(&loader_lock);
	if (asked)
		SetEvent(loader_event);
	return asked;
}

/* a copy not wanted any more: its memory is the caller's again when this returns */
void xbox_pager_copy_cancel(volatile unsigned char *state)
{
	unsigned long index;

	RtlEnterCriticalSection(&loader_lock);
	for (index = 0; index < loader_count; index++)
		if (loader_jobs[index].state == state)
		{
			loader_jobs[index] = loader_jobs[--loader_count];
			*state = 0;
			break;
		}
	RtlLeaveCriticalSection(&loader_lock);
	while (loader_active == state && *state)
		Sleep(1);
}

/* after the tags' conversion: the bytes of memory the renderer gets, from the stage's free part on (0: the map is not a
deep one); the block the stage gave for them, to the renderer */
unsigned long xbox_pager_view_bytes(void)
{
	return deep && split_begin > free_begin_kept ? split_begin - free_begin_kept : 0;
}

void xbox_pager_view(void *block, unsigned long bytes)
{
	char text[220];

	if (!deep || (unsigned long)block != free_begin_kept || !bytes)
	{
		snprintf(text, sizeof(text), "halo3-xbox: pager: THE RENDERER'S MEMORY IS NOT WHERE THE BOTTOM IS FREE: %08lx, not %08lx\n",
			(unsigned long)block, free_begin_kept);
		nx_print(text);
		return;
	}
	view_begin = (unsigned long)block;
	view_bytes = bytes;
	copy_buffer = (unsigned long)deep_read_buffer;
	loader_from = loader_to = 0;
	loader_buffer = deep_write_buffer + PAGER_DEEP_BUFFER;
	loader_begin();
	write_copy_buffer = copy_buffer + 3 * PAGER_DEEP_BUFFER;
	xr_view_cache_begin((void *)(copy_buffer + 4 * PAGER_DEEP_BUFFER), pool_physical + (view_begin - pool_window) + 4 * PAGER_DEEP_BUFFER,
		view_bytes - 4 * PAGER_DEEP_BUFFER);
	snprintf(text, sizeof(text), "halo3-xbox: pager: %s: %lu KB of memory for the textures and vertices in view, %lu KB for the "
		"pages in use\n", pager_map, view_bytes / 1024, frames_bytes / 1024);
	nx_print(text);
}

/* bytes the renderer copies out of the game's addresses: from the page itself where it is in memory, else from the
swap file through a buffer of its own, up to 128 KB in one read, past the frames (a copy is not a use of the page by
the game). Any other address: a plain copy. */
void xbox_pager_copy_out(void *to, const void *from, unsigned long bytes)
{
	unsigned long address = (unsigned long)from;
	unsigned char *out = to;

	while (bytes)
	{
		const unsigned long page = address & ~0xFFFUL, id = deep ? page_id(address) : 0;
		unsigned long part = 0x1000UL - (address & 0xFFFUL), run, most;
		unsigned long long began;

		if (part > bytes)
			part = bytes;
		if (!id || !copy_buffer || (*pager_pte(page) & PAGER_PRESENT) || !(page_valid[(id - 1) >> 3] & (1 << ((id - 1) & 7))))
		{
			memcpy(out, (const void *)address, part);
			copy_memory_kb += part >> 10;
		}
		else
		{
			most = ((address & 0xFFFUL) + bytes + 0xFFFUL) >> 12;
			if (most > PAGER_DEEP_BUFFER >> 12)
				most = PAGER_DEEP_BUFFER >> 12;
			began = nx_microseconds();
			RtlEnterCriticalSection(&pager_lock);
			for (run = 0; run < most && id + run <= PAGER_PAGES && !(*pager_pte(page + (run << 12)) & PAGER_PRESENT) &&
				(page_valid[(id + run - 1) >> 3] & (1 << ((id + run - 1) & 7))); run++)
				;
			if (!run)
			{
				/* (another thread brought it in meanwhile) */
				RtlLeaveCriticalSection(&pager_lock);
				continue;
			}
			if (!swap_io(0, (id - 1) << 12, (void *)copy_buffer, run << 12))
			{
				RtlLeaveCriticalSection(&pager_lock);
				memcpy(out, (const void *)address, part);
			}
			else
			{
				part = (run << 12) - (address & 0xFFFUL);
				if (part > bytes)
					part = bytes;
				memcpy(out, (const void *)(copy_buffer + (address & 0xFFFUL)), part);
				RtlLeaveCriticalSection(&pager_lock);
				began = nx_microseconds() - began;
				copy_reads++;
				copy_read_kb += run << 2;
				copy_us += (unsigned long)began;
				if ((unsigned long)began > copy_longest_us)
					copy_longest_us = (unsigned long)began;
			}
		}
		out += part;
		address += part;
		bytes -= part;
	}
}

/* The deep paging: a write whose bytes are the pager's (a checkpoint: the game's 8 MB state to cache1:, and to the
player's profile) goes from a buffer of its own. Brought into their frames, as any other map's are, the state's pages
put out most of what the game had in use, which it then read back: 6 to 8 s of a real disk's time after each
checkpoint. A page the pager never held anything of is zeros, and is not made for it. The copy is the caller's until
xbox_pager_write_copy_end. */
const void *xbox_pager_write_copy(const void *buffer, unsigned long bytes)
{
	const unsigned long begin = (unsigned long)buffer, end = begin + bytes;
	unsigned long at = begin;
	unsigned char *out;

	if (!deep || !write_copy_buffer || !bytes || bytes > PAGER_DEEP_BUFFER || end < begin || !pager_io_touches(begin, end))
		return NULL;
	RtlEnterCriticalSection(&write_copy_lock);
	if (!deep || !write_copy_buffer)
	{
		RtlLeaveCriticalSection(&write_copy_lock);
		return NULL;
	}
	out = (unsigned char *)write_copy_buffer;
	while (at < end)
	{
		const unsigned long page = at & ~0xFFFUL, id = page_id(page);
		unsigned long next = page + 0x1000UL;
		int zeros = 0;

		if (id)
		{
			RtlEnterCriticalSection(&pager_lock);
			zeros = !(*pager_pte(page) & PAGER_PRESENT) && !(page_valid[(id - 1) >> 3] & (1 << ((id - 1) & 7)));
			RtlLeaveCriticalSection(&pager_lock);
		}
		if (next > end)
			next = end;
		if (zeros)
			memset(out + (at - begin), 0, next - at);
		else
		{
			/* (with the pages after it that are no such, for one read of the disk) */
			while (next < end)
			{
				const unsigned long other = page_id(next);

				if (other && !(*pager_pte(next) & PAGER_PRESENT) && !(page_valid[(other - 1) >> 3] & (1 << ((other - 1) & 7))))
					break;
				next = next + 0x1000UL < end ? next + 0x1000UL : end;
			}
			xbox_pager_copy_out(out + (at - begin), (const void *)at, next - at);
		}
		at = next;
	}
	return (const void *)write_copy_buffer;
}

void xbox_pager_write_copy_end(void)
{
	RtlLeaveCriticalSection(&write_copy_lock);
}

/* (a map goes: once no write is under way) */
static void write_copy_stop(void)
{
	if (!write_copy_buffer)
		return;
	RtlEnterCriticalSection(&write_copy_lock);
	write_copy_buffer = 0;
	RtlLeaveCriticalSection(&write_copy_lock);
}

/* whether an address is the page cache's of a deep map: what the renderer keeps copies of */
int xbox_pager_deep_page(const void *address)
{
	return deep && split_active && (unsigned long)address - split_begin < split_end - split_begin;
}

static void deep_report(void)
{
	char text[240];

	if (!deep || !(copy_reads | copy_memory_kb | loader_done))
		return;
	if (loader_done)
	{
		snprintf(text, sizeof(text), "halo3-xbox: pager: the loader: %lu copies in %lu reads (%lu KB), at most %lu waiting, %lu now\n",
			loader_done, loader_reads, loader_read_kb, loader_most, loader_count);
		loader_done = loader_reads = loader_read_kb = loader_most = 0;
		nx_log_quiet(text);
	}
	snprintf(text, sizeof(text), "halo3-xbox: pager: the renderer's copies: %lu reads (%lu KB, %lu ms, the longest %lu us), %lu KB "
		"from pages in memory\n", copy_reads, copy_read_kb, copy_us / 1000, copy_longest_us, copy_memory_kb);
	copy_reads = copy_read_kb = copy_us = copy_longest_us = copy_memory_kb = 0;
	nx_log_quiet(text);
	if (disk_test)
	{
		snprintf(text, sizeof(text), "halo3-xbox: pager: the disk's test: %lu seeks of %lu us\n", disk_seeks, disk_test);
		disk_seeks = 0;
		nx_log_quiet(text);
	}
}

/* the conversion's working tables: the part of [begin, begin + size) that is memory */
unsigned long xbox_pager_scratch(void *begin, unsigned long size)
{
	const unsigned long bottom_end = pool_window + pool_bytes - frames_bytes, from = (unsigned long)begin;

	if (!pool_extra)
		return own_scratch_last = size;
	if (from >= bottom_end)
		return own_scratch_last = 0;
	return own_scratch_last = size < bottom_end - from ? size : bottom_end - from;
}

/* FIT64 MAP MEMORY (fit64_map_memory.py): the map's own entry in HALO3_XBOX_TAG_MEMORY_MAPS ("deadlock=4224
chill=6144 ...": the map's file name without ".map", any case, "=" and its KB, separated by spaces or commas), which
takes the place of HALO3_XBOX_TAG_MEMORY_KB for it: on a console of 64 MB the memory the tags' frames keep comes out
of the page cache's memory part, which must hold the map's GPU pages, so the most a map can have is its own (the
converter's tools work it out per map). NULL when the map is not on the list. */
static const char *map_tag_memory(void)
{
	const char *list = port_xbox_getenv("HALO3_XBOX_TAG_MEMORY_MAPS"), *name = pager_map, *at;
	unsigned long length;

	if (!list)
		return NULL;
	for (at = pager_map; *at; at++)
		if (*at == '\\' || *at == '/' || *at == ':')
			name = at + 1;
	length = strlen(name);
	if (length > 4 && name[length - 4] == '.')
		length -= 4;
	for (at = list; *at; )
	{
		unsigned long index;

		while (*at == ' ' || *at == ',' || *at == ';' || *at == '\t')
			at++;
		for (index = 0; index < length && at[index]; index++)
		{
			char a = name[index], b = at[index];

			if (a >= 'A' && a <= 'Z')
				a = (char)(a - 'A' + 'a');
			if (b >= 'A' && b <= 'Z')
				b = (char)(b - 'A' + 'a');
			if (a != b)
				break;
		}
		if (index == length && at[index] == '=' && at[index + 1] >= '1' && at[index + 1] <= '9')
			return at + index + 1;
		while (*at && *at != ' ' && *at != ',' && *at != ';' && *at != '\t')
			at++;
	}
	return NULL;
}

/* AUDIT 72 (MENU BLOCK ROOM): the main menu's tags are never paged ("auto"), so the blocks' pages (the runtime state,
written every pass, the network's heap and shared world, the interface pool) had only the blocks' own frames, 256 KB:
the 64 MB main menu took 3000-3400 faults every 10 s, half its time waiting on the swap file (the user's build 68
log). The menu's page cache sizes itself to 8 MB of the 13.4 MB the bottom gives it, so the blocks get more frames
just below the tags' run, out of the bottom's free part: HALO3_XBOX_MENU_BLOCK_MEMORY_KB (2048; 0 none), only while
PAGER_MENU_BOTTOM_KEEP_KB stay free for the page cache. The hole (the filler) grows by as much. The next map's
placement empties them as it empties every frame past the blocks' own (their pages written back). */
#define PAGER_MENU_BLOCK_DEFAULT_KB 2048UL
#define PAGER_MENU_BOTTOM_KEEP_KB 10240UL
static void menu_block_room(void)
{
	const char *setting = port_xbox_getenv("HALO3_XBOX_MENU_BLOCK_MEMORY_KB");
	const unsigned long want = ((setting && setting[0] >= '0' && setting[0] <= '9' ? strtoul(setting, NULL, 10) :
		PAGER_MENU_BLOCK_DEFAULT_KB) << 10) & ~0xFFFFUL;
	const unsigned long bottom_end = pool_window + pool_bytes - frames_bytes;
	const unsigned long room = bottom_end > free_begin_kept ? bottom_end - free_begin_kept : 0;
	unsigned long frame;
	char text[256];

	if (!want || large_paging || !block_frames || pager_paged || !strstr(pager_map, "mainmenu"))
		return;
	if (room < want + (PAGER_MENU_BOTTOM_KEEP_KB << 10) || ((frames_bytes + want) >> 12) > frame_maximum)
	{
		snprintf(text, sizeof(text), "halo3-xbox: pager: %s: no more frames for the blocks (the bottom's free part "
			"%lu KB, HALO3_XBOX_MENU_BLOCK_MEMORY_KB %lu)\n", pager_map, room / 1024, want / 1024);
		nx_print(text);
		return;
	}
	RtlEnterCriticalSection(&pager_lock);
	for (frame = frame_count; frame < frame_count + (want >> 12); frame++)
		if (frame_owner[frame])
		{
			RtlLeaveCriticalSection(&pager_lock);
			snprintf(text, sizeof(text), "halo3-xbox: pager: %s: frame %lu past the frames has an owner (%u): no more "
				"frames for the blocks\n", pager_map, frame, (unsigned)frame_owner[frame]);
			nx_print(text);
			return;
		}
	frames_bytes += want;
	frame_count += want >> 12;
	map_bottom();
	pager_flush_all();
	RtlLeaveCriticalSection(&pager_lock);
	snprintf(text, sizeof(text), "halo3-xbox: pager: %s: its tags stay in memory; %lu KB more of the bottom's free part "
		"(%lu KB) for the blocks' pages, %lu KB in all (AUDIT 72, HALO3_XBOX_MENU_BLOCK_MEMORY_KB)\n", pager_map,
		want / 1024, room / 1024, (frames_bytes - tags_bytes) / 1024);
	nx_print(text);
}

/* the map's tags are read and in the processor's order: for a paged map, to the swap file and down to their working
set. Returns the filler's size (the hole), for the stage; 0 when the pool has no extra addresses. */
unsigned long xbox_pager_tags_converted(void)
{
	unsigned long hole = 0;
	unsigned long memory_bytes, frame, kept, began, offset, page;
	const char *setting;
	char text[256];

	if (!pool_extra)
		return 0;
	pager_io_drain("a map's tags converted");
	pager_setting();
	setting = port_xbox_getenv("HALO3_XBOX_TAG_MEMORY_KB");
	/* (FIT64 MAP MEMORY: the map's own value first, where the tags are paged with the split's frames) */
	if (!large_paging && map_tag_memory())
	{
		setting = map_tag_memory();
		snprintf(text, sizeof(text), "halo3-xbox: pager: %s: %lu KB of memory for its tags and the blocks "
			"(HALO3_XBOX_TAG_MEMORY_MAPS; HALO3_XBOX_TAG_MEMORY_KB gives the others theirs)\n", pager_map,
			strtoul(setting, NULL, 10));
		nx_print(text);
	}
	memory_bytes = (setting && setting[0] >= '1' && setting[0] <= '9' ? strtoul(setting, NULL, 10) :
		large_paging ? PAGER_MEMORY_LARGE_DEFAULT_KB : PAGER_MEMORY_DEFAULT_KB) << 10;
	memory_bytes = (memory_bytes + 0xFFFFUL) & ~0xFFFFUL;
	/* (build 98, nx_demand.c) the pool is larger by the program's zeroed data that nothing uses: all of that for the
	frames, whose lack is what a 64 MB console waits for (Last Resort in a fight: 150 faults a second with 2.8 MB) */
	if (!large_paging && xbox_demand_pool_growth())
	{
		memory_bytes += xbox_demand_pool_growth() & ~0xFFFFUL;
		snprintf(text, sizeof(text), "halo3-xbox: pager: %s: and %lu KB more from the program's unused memory: %lu KB\n",
			pager_map, (xbox_demand_pool_growth() & ~0xFFFFUL) / 1024, memory_bytes / 1024);
		nx_print(text);
	}
	/* the deep paging: its own share for the frames (HALO3_XBOX_DEEP_FRAMES_KB, or the map's in HALO3_XBOX_TAG_MEMORY_MAPS),
	the rest the renderer's */
	if (deep_loading)
	{
		const char *frames = port_xbox_getenv("HALO3_XBOX_DEEP_FRAMES_KB");

		if (map_tag_memory())
			frames = map_tag_memory();
		memory_bytes = ((frames && frames[0] >= '1' && frames[0] <= '9' ? strtoul(frames, NULL, 10) :
			PAGER_DEEP_FRAMES_DEFAULT_KB) << 10) & ~0xFFFFUL;
	}
	/* (build 110) The Storm between its factories (zone set 3): its pictures and geometry are 0.9 MB more than the page cache's
	memory had, and three pictures (937 KB) stayed out. 832 KB of what is given back here lie next to that memory and join it:
	one of 254 KB is still out. (2 MB in place of 1.5 joined no more.) The memory build 98 gave the frames is more than this
	level reads. */
	if (large_paging && strstr(pager_map, "040_voi") && memory_bytes > 0x01600000UL)
		memory_bytes -= 0x180000UL;
	if (memory_bytes < (block_frames << 12) + 0x10000UL)
		memory_bytes = (block_frames << 12) + 0x10000UL;
	/* (with the split the hole starts at most the frames' most below the extra addresses: the swap file's ids) */
	if (paged_base < extra_base && memory_bytes > extra_base - paged_base)
		memory_bytes = extra_base - paged_base;
	/* FIT64 MAP MEMORY CAP (fit64_map_memory.py): and the split's start (the pool's end less the frames and the tables'
	memory) no lower than paged_base, or the split is off and the page cache must fit in memory alone (Orbital with
	8192 KB: "THE PAGE CACHE COULD NOT BE SIZED"): the frames take at most the frames' most less the tables, 7168 KB */
	if (paged_base < extra_base && split_wanted && memory_bytes + split_tables > extra_base - paged_base)
	{
		memory_bytes = (extra_base - paged_base - split_tables) & ~0xFFFFUL;
		snprintf(text, sizeof(text), "halo3-xbox: pager: %s: the tags' memory capped at %lu KB (the page cache split's "
			"most: the frames' most less its tables' memory)\n", pager_map, memory_bytes / 1024);
		nx_print(text);
	}
	/* (the large paging: a map whose tags are under HALO3_XBOX_LARGE_PAGING_FROM_KB, every multiplayer map, stays as on
	such a console without the setting) */
	if (large_paging)
	{
		const char *from = port_xbox_getenv("HALO3_XBOX_LARGE_PAGING_FROM_KB");
		const unsigned long from_bytes = (from && from[0] >= '0' && from[0] <= '9' ? strtoul(from, NULL, 10) :
			PAGER_LARGE_FROM_DEFAULT_KB) << 10;

		if (tags_bytes < from_bytes)
			return (XBOX_WINDOW_END - tags_bytes) - (pool_window + pool_bytes - frames_bytes);
	}
	if (deep_loading)
	{
		unsigned long dropped = 0;

		began = (unsigned long)(nx_microseconds() / 1000);
		if (memory_bytes > frames_bytes)
			memory_bytes = frames_bytes;
		/* the conversion's tables out, unwritten; then the frames past the play's share, their pages written back */
		deep_loading = 0;
		pager_discard(deep_scratch_begin, deep_scratch_end - deep_scratch_begin);
		RtlEnterCriticalSection(&pager_lock);
		kept = memory_bytes >> 12;
		for (frame = kept; frame < frame_count; frame++)
			if (frame_owner[frame])
			{
				if (!frame_evict(frame))
					nx_print("halo3-xbox: pager: A PAGE OF THE TAGS COULD NOT BE WRITTEN TO THE SWAP FILE: its contents are lost\n");
				else
					dropped++;
				frame_owner[frame] = 0;
			}
		frames_bytes = memory_bytes;
		frame_count = kept;
		hand = 0;
		split_begin = pool_window + pool_bytes - frames_bytes - split_tables;
		split_end = tags_begin - split_tables;
		split_active = split_begin > free_begin_kept && split_begin >= paged_base && split_end > split_begin;
		deep = split_active;
		map_bottom();
		pager_flush_all();
		RtlLeaveCriticalSection(&pager_lock);
		snprintf(text, sizeof(text), "halo3-xbox: pager: %s: its tags are in order: %lu reads and %lu writes (%lu pages), %lu pages "
			"of zeros; %lu pages put out in %lu ms; the page cache's addresses %08lx-%08lx (%lu KB)%s\n", pager_map, reads_total,
			writes_total, written_pages_total, zeros_total, dropped, (unsigned long)(nx_microseconds() / 1000) - began, split_begin, split_end - 1,
			(split_end - split_begin) / 1024, deep ? "" : ": NOT USED, THE MAP CANNOT RUN");
		nx_print(text);
		return 0;
	}
	if (pager_mode == 0 || (pager_mode == 1 && strstr(pager_map, "mainmenu")) || memory_bytes >= frames_bytes)
	{
		menu_block_room(); /* (AUDIT 72) */
		return (XBOX_WINDOW_END - tags_bytes) - (pool_window + pool_bytes - frames_bytes);
	}
	if (!swap_open())
	{
		snprintf(text, sizeof(text), "halo3-xbox: pager: no swap file (%s): the tags stay in memory\n", swap_path);
		nx_print(text);
		return (XBOX_WINDOW_END - tags_bytes) - (pool_window + pool_bytes - frames_bytes);
	}
	/* the whole of the tags, from their frames (one run: the load's), 256 KB a write */
	began = (unsigned long)(nx_microseconds() / 1000);
	for (offset = 0; offset < tags_bytes; offset += large_paging ? 0x10000UL : 0x40000UL)
	{
		const unsigned long chunk = large_paging ? 0x10000UL : 0x40000UL;
		const unsigned long bytes = tags_bytes - offset < chunk ? tags_bytes - offset : chunk;
		void *from = (void *)(0x80000000UL | (pool_physical + pool_bytes - frames_bytes + offset));

		/* (the large paging: from the tags' own addresses, all in their frames now, through contiguous memory) */
		if (large_paging)
		{
			memcpy(bulk_bounce, (const void *)(tags_begin + offset), bytes);
			from = bulk_bounce;
		}
		if (!swap_io(1, ((page_id(tags_begin) - 1) << 12) + offset, from, bytes))
		{
			snprintf(text, sizeof(text), "halo3-xbox: pager: the swap file %s could not be written at %lu KB: the tags stay in memory\n",
				swap_path, offset / 1024);
			nx_print(text);
			return (XBOX_WINDOW_END - tags_bytes) - (pool_window + pool_bytes - frames_bytes);
		}
	}
	RtlEnterCriticalSection(&pager_lock);
	for (page = 0; page < tags_bytes >> 12; page++)
	{
		const unsigned long id = page_id(tags_begin + (page << 12));

		page_valid[(id - 1) >> 3] |= (unsigned char)(1 << ((id - 1) & 7));
	}
	/* the frames down to memory_bytes: the frames past it held the tags' first pages, which go out */
	kept = memory_bytes >> 12;
	for (frame = kept; frame < frame_count; frame++)
	{
		if (frame_owner[frame])
			*pager_pte(page_address(frame_owner[frame])) = 0;
		frame_owner[frame] = 0;
	}
	for (frame = block_frames; frame < kept; frame++)
	{
		/* (the tags' pages kept: no access since the load, and as on the disk, so they go first) */
		if (frame_owner[frame])
			*pager_pte(page_address(frame_owner[frame])) = frame_physical(frame) | PAGER_PRESENT | PAGER_WRITABLE;
	}
	frames_bytes = memory_bytes;
	frame_count = kept;
	hand = 0;
	/* the split: the hole is the page cache's from here (no filler), its top memory for the manager's tables */
	if (paged_base < extra_base && split_wanted)
	{
		const unsigned long bottom_end = pool_window + pool_bytes - frames_bytes;

		/* (the campaign's 72 MB more of addresses are not this map's: they are filler, above the tables) */
		hole = deep_wanted && pool_extra == PAGER_EXTRA_DEEP ? PAGER_DEEP_LOW : 0;
		split_begin = bottom_end - split_tables;
		split_end = tags_begin - hole - split_tables;
		split_active = split_begin > free_begin_kept && split_begin >= paged_base && split_end > split_begin;
	}
	map_bottom();
	pager_flush_all();
	reads_total = writes_total = written_pages_total = zeros_total = faults_line = block_faults_line = writes_line = read_us_line = 0;
	longest_us_line = read_ahead_line = cache_faults_line = 0;
	line_at = nx_microseconds();
	pager_paged = 1;
	RtlLeaveCriticalSection(&pager_lock);
	install_fault_entry();
	snprintf(text, sizeof(text), "halo3-xbox: pager: %s: its %lu KB of tags written to %s in %lu ms; %lu KB of memory keep "
		"them and the blocks (HALO3_XBOX_TAG_MEMORY_KB), %lu KB go back to the pool for the page cache\n", pager_map,
		tags_bytes / 1024, swap_path, (unsigned long)(nx_microseconds() / 1000) - began, frames_bytes / 1024,
		(tags_bytes + (block_frames << 12) - frames_bytes) / 1024);
	nx_print(text);
	if (split_active)
	{
		snprintf(text, sizeof(text), "halo3-xbox: pager: the page cache split (HALO3_XBOX_PAGE_CACHE_SPLIT): its memory up to "
			"%08lx, the pager's part %08lx-%08lx (%lu KB, the processor's pages), the tables' memory %08lx-%08lx (%lu KB, "
			"HALO3_XBOX_SPLIT_TABLES_KB)\n", split_begin, split_begin, split_end - 1, (split_end - split_begin) / 1024,
			split_end, split_end + split_tables - 1, split_tables / 1024);
		nx_print(text);
		return hole;
	}
	return (XBOX_WINDOW_END - tags_bytes) - (pool_window + pool_bytes - frames_bytes);
}

/* the filler the override took out of the stage: where the hole is, or something is wrong */
void xbox_pager_filler(void *block, unsigned long size)
{
	const unsigned long expected = pool_window + pool_bytes - frames_bytes;

	if ((unsigned long)block != expected)
	{
		char text[200];

		snprintf(text, sizeof(text), "halo3-xbox: pager: THE FILLER IS NOT WHERE THE HOLE IS: %08lx (%lu KB), the hole at %08lx\n",
			(unsigned long)block, size / 1024, expected);
		nx_print(text);
	}
}

/* a frame for a page: a free one, else the clock's; the page it held out (written back if it was written). A frame
holding a tag page while the map's tags are not paged is passed over. */
static int learn_on;                    /* 1: the pages used are being written down */
static unsigned long learn_count;
static unsigned char learn_bits[PAGER_PAGES / 8 + 1];
#define LEARN_MOST 2700UL

static void learn_mark(unsigned long id)
{
	if (learn_on != 1 || !id || id > PAGER_PAGES || (learn_bits[(id - 1) >> 3] & (1 << ((id - 1) & 7))))
		return;
	learn_bits[(id - 1) >> 3] |= (unsigned char)(1 << ((id - 1) & 7));
	if (++learn_count >= LEARN_MOST)
		learn_on = 2;
}

static long take_frame(void)
{
	unsigned long looked, all;

	/* (build 99) memory offered long enough ago becomes frames now */
	if (lend_offered && nx_microseconds() >= lend_at)
		lend_begin();
	all = frames_all();
	/* (AUDIT 72: never a frame past the frames) */
	if (hand >= all)
		hand = 0;
	for (looked = 0; looked < 3 * all; looked++)
	{
		const unsigned long frame = hand, id = frame_owner[frame];
		unsigned long address;
		volatile unsigned long *entry;

		hand = hand + 1 < all ? hand + 1 : 0;
		/* (build 99: the page cache's own, not lent) */
		if (id >= LEND_OFFERED)
			continue;
		/* (IO GUARD) a frame a file transfer keeps, or one the kernel holds locked for a drive's transfer */
		if (frame_kept(frame))
			continue;
		if (!id)
			return (long)frame;
		if (!pager_paged && page_is_tag(id))
			continue;
		address = page_address(id);
		entry = pager_pte(address);
		if ((*entry & PAGER_ACCESSED) && looked < 2 * all)
		{
			__sync_fetch_and_and(entry, ~PAGER_ACCESSED);
			pager_flush_page(address);
			learn_mark(id);
			continue;
		}
		if (frame_evict(frame))
			return (long)frame;
	}
	return -1;
}

/* HALO3_XBOX_FAULT_CALLERS=1: the code whose faults waited for the disk the longest, eight lines every ten seconds */
#define CALLERS 512
static struct caller
{
	unsigned long code, part, count, us;
} callers[CALLERS];
static int callers_on;

static void caller_note(unsigned long code, unsigned long address, unsigned long us)
{
	const unsigned long part = address >> 20;
	unsigned long slot = (code * 2654435761UL ^ part * 40503UL) >> 7 & (CALLERS - 1), probe;

	for (probe = 0; probe < 16; probe++, slot = (slot + 1) & (CALLERS - 1))
		if (!callers[slot].count || (callers[slot].code == code && callers[slot].part == part))
		{
			callers[slot].code = code;
			callers[slot].part = part;
			callers[slot].count++;
			callers[slot].us += us;
			return;
		}
}

/* the frames, one by one: what holds them (with HALO3_XBOX_FAULT_CALLERS=1) */
static void frames_census(void)
{
	unsigned long frame, empty = 0, pinned = 0, busy = 0, lost = 0, used = 0, unused = 0, cache = 0, tags = 0, blocks = 0;
	char text[320];

	RtlEnterCriticalSection(&pager_lock);
	for (frame = 0; frame < frames_all(); frame++)
	{
		const unsigned long id = frame_owner[frame];
		unsigned long entry;

		if (id >= LEND_OFFERED)
		{
			cache++;
			continue;
		}
		if (frame_pins[frame])
			pinned++;
		if (frame_kernel_busy(frame))
			busy++;
		if (!id)
		{
			empty++;
			continue;
		}
		if (id <= PAGER_BLOCK_PAGES)
			blocks++;
		else if (page_address(id) >= tags_begin)
			tags++;
		entry = *pager_pte(page_address(id));
		if (!(entry & PAGER_PRESENT) || frame_of_physical(entry & 0xFFFFF000UL) != frame)
			lost++;
		else if (entry & PAGER_ACCESSED)
			used++;
		else
			unused++;
	}
	RtlLeaveCriticalSection(&pager_lock);
	snprintf(text, sizeof(text), "halo3-xbox: pager: frames: %lu of its own and up to %lu: %lu empty, %lu used, %lu not since, %lu "
		"lost; %lu blocks', %lu tags'; %lu pinned (%lu in all), %lu the kernel's (%lu passed over); %lu the page cache's own\n",
		frame_count, frames_all(), empty, used, unused, lost, blocks, tags, pinned, (unsigned long)pins_total, busy,
		kernel_busy_skips, cache);
	nx_log_quiet(text);
}

static void callers_report(void)
{
	unsigned long line, index;
	char text[200];

	frames_census();

	for (line = 0; line < 40; line++)
	{
		struct caller *most = NULL;

		for (index = 0; index < CALLERS; index++)
			if (callers[index].count && (!most || callers[index].us > most->us))
				most = &callers[index];
		if (!most)
			break;
		snprintf(text, sizeof(text), "halo3-xbox: pager: fault caller %08lx at %03lx: %lu faults, %lu ms\n", most->code, most->part,
			most->count, most->us / 1000);
		nx_log_quiet(text);
		most->count = 0;
	}
	memset(callers, 0, sizeof(callers));
}

/* Every ten seconds with faults in them, a line, from a thread of its own: the log is not written from a fault, whose
thread may be inside the log's own code (a line made from a tag's text) */
/* ---------- (build 105) learned pages

A campaign level's tags and page cache are read a few pages at a time as the game touches them, each read a seek of the
hard disk: the seconds after a zone set's load are full of them. The pages used in that time are written down (a fault's
page; a page the clock finds touched; those touched at the end), and kept as a file of one bit a page. At the zone set's
next load they are read in one pass over the swap file, in its order. A list that does not fit what is played costs that
pass and nothing else: the pages come in without their touched bit and go first. The lists are looked for on T:, then in
the disc's folder hot. HALO3_XBOX_LEARN=0: off; 2: a new list is also written to the log. */
#define LEARN_MAGIC 0x3130484CUL
#define LEARN_SECONDS 45
struct learn_file
{
	unsigned long magic, tags_begin, page_count, count;
	unsigned char bits[PAGER_PAGES / 8 + 1];
};
static struct learn_file learn_list;
static char learn_name[40];
static unsigned long long learn_since;

static int learn_setting(void)
{
	static int setting = -1;

	if (setting < 0)
	{
		const char *const text = port_xbox_getenv("HALO3_XBOX_LEARN");

		setting = text && *text ? atoi(text) : 1;
	}
	return setting;
}

/* the pages used are complete (or another zone set comes): into the list's file */
static void learn_save(void)
{
	char path[64], text[200];
	unsigned long frame, all, done = 0;
	HANDLE file;

	RtlEnterCriticalSection(&pager_lock);
	if (!learn_on)
	{
		RtlLeaveCriticalSection(&pager_lock);
		return;
	}
	all = frames_all();
	for (frame = 0; frame < all; frame++)
	{
		const unsigned long id = frame_owner[frame];

		if (id && id < LEND_OFFERED && (*pager_pte(page_address(id)) & PAGER_ACCESSED))
			learn_mark(id);
	}
	learn_on = 0;
	learn_list.magic = LEARN_MAGIC;
	learn_list.tags_begin = tags_begin;
	learn_list.page_count = PAGER_PAGES;
	learn_list.count = learn_count;
	memcpy(learn_list.bits, learn_bits, sizeof(learn_bits));
	RtlLeaveCriticalSection(&pager_lock);
	if (learn_count < 200)
		return;
	snprintf(path, sizeof(path), "T:\\%s", learn_name);
	file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file != INVALID_HANDLE_VALUE)
	{
		if (!WriteFile(file, &learn_list, sizeof(learn_list), &done, NULL))
			done = 0;
		CloseHandle(file);
	}
	snprintf(text, sizeof(text), "halo3-xbox: pager: learned pages: %s: %lu used in %lu s, %s\n", learn_name, learn_count,
		(unsigned long)((nx_microseconds() - learn_since) / 1000000), done == sizeof(learn_list) ? "kept" : "NOT KEPT");
	nx_log_quiet(text);
	if (learn_setting() == 2)
	{
		const unsigned char *const bytes = (const unsigned char *)&learn_list;
		unsigned long at, index;

		for (at = 0; at < sizeof(learn_list); at += 64)
		{
			int length = snprintf(text, sizeof(text), "halo3-xbox: hot %s %04lx ", learn_name, at);

			for (index = at; index < at + 64 && index < sizeof(learn_list); index++)
				length += snprintf(text + length, sizeof(text) - length, "%02x", bytes[index]);
			snprintf(text + length, sizeof(text) - length, "\n");
			nx_log_quiet(text);
			if (!(at & 0x3FF))
				Sleep(20);
		}
	}
}

/* a page the list names, held by the swap file and not in memory */
static int learn_absent(unsigned long id)
{
	return (learn_list.bits[(id - 1) >> 3] & (1 << ((id - 1) & 7))) && (page_valid[(id - 1) >> 3] & (1 << ((id - 1) & 7))) &&
		!(*pager_pte(page_address(id)) & PAGER_PRESENT);
}

/* the list's pages into memory, in the swap file's order */
static void learn_sweep(const char *from)
{
	const unsigned long long began = nx_microseconds();
	unsigned long frame, all, first, pages = 0, reads = 0, read_kb = 0, kept = 0;
	int through = 0;
	char text[200];

	RtlEnterCriticalSection(&pager_lock);
	/* what the list does not name goes first; what it names and is here stays */
	all = frames_all();
	for (frame = 0; frame < all; frame++)
	{
		const unsigned long id = frame_owner[frame];
		volatile unsigned long *entry;

		if (!id || id >= LEND_OFFERED)
			continue;
		entry = pager_pte(page_address(id));
		if (!(*entry & PAGER_PRESENT))
			continue;
		if (learn_list.bits[(id - 1) >> 3] & (1 << ((id - 1) & 7)))
		{
			__sync_fetch_and_or(entry, PAGER_ACCESSED);
			kept++;
		}
		else
			__sync_fetch_and_and(entry, ~PAGER_ACCESSED);
	}
	pager_flush_all();
	RtlLeaveCriticalSection(&pager_lock);
	for (first = 1; first <= PAGER_PAGES; first += PAGER_DEEP_RUN)
	{
		unsigned long low = 0, high = 0, id;
		int next = 0;

		RtlEnterCriticalSection(&pager_lock);
		if (!deep_read_buffer || !deep)
		{
			RtlLeaveCriticalSection(&pager_lock);
			break;
		}
		for (id = first; id < first + PAGER_DEEP_RUN && id <= PAGER_PAGES; id++)
		{
			if (learn_absent(id))
			{
				if (!low)
					low = id;
				high = id;
			}
		}
		for (; low && id < first + 2 * PAGER_DEEP_RUN && id <= PAGER_PAGES && !next; id++)
			next = learn_absent(id);
		if (low)
		{
			/* (a run of blocks without a seek between them) */
			if (through)
				low = first;
			if (next)
				high = first + PAGER_DEEP_RUN - 1;
			if (swap_io(0, (low - 1) << 12, deep_read_buffer, (high - low + 1) << 12))
			{
				reads++;
				read_kb += (high - low + 1) * 4;
				for (id = low; id <= high; id++)
				{
					long into;

					if (!learn_absent(id))
						continue;
					if ((into = take_frame()) < 0)
						break;
					/* (the eviction may have waited on a write: another thread may have faulted the page in meanwhile) */
					if (*pager_pte(page_address(id)) & PAGER_PRESENT)
						continue;
					memcpy(frame_memory((unsigned long)into), deep_read_buffer + ((id - low) << 12), 4096);
					frame_owner[into] = (unsigned short)id;
					*pager_pte(page_address(id)) = frame_physical((unsigned long)into) | PAGER_PRESENT | PAGER_WRITABLE;
					pager_flush_page(page_address(id));
					pages++;
				}
			}
			deep_read_next = 0;
		}
		through = next;
		RtlLeaveCriticalSection(&pager_lock);
	}
	snprintf(text, sizeof(text), "halo3-xbox: pager: learned pages: %s from %s: %lu of %lu read in %lu reads (%lu KB), %lu were here; "
		"%lu ms\n", learn_name, from, pages, learn_list.count, reads, read_kb, kept, (unsigned long)((nx_microseconds() - began) / 1000));
	nx_log_quiet(text);
}

/* a zone set's required pages are loaded (tag_resource_cache_external_access.cpp), on the main thread */
void xbox_pager_learn(long zone_set)
{
	static unsigned long last_generation;
	static long last_zone_set;
	const char *name = strrchr(pager_map, '\\');
	unsigned long frame, all;
	int attempt;

	if (!deep || !learn_setting() || zone_set < 0 || (last_generation == map_generation && last_zone_set == zone_set))
		return;
	learn_save();
	last_generation = map_generation;
	last_zone_set = zone_set;
	snprintf(learn_name, sizeof(learn_name), "h%.12s_%ld.hot", name ? name + 1 : pager_map, zone_set);
	for (attempt = 0; attempt < 2; attempt++)
	{
		const char *const from = attempt ? "D:\\hot\\" : "T:\\";
		unsigned long done = 0;
		char path[64];
		HANDLE file;

		snprintf(path, sizeof(path), "%s%s", from, learn_name);
		file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
		if (file == INVALID_HANDLE_VALUE)
			continue;
		if (!ReadFile(file, &learn_list, sizeof(learn_list), &done, NULL))
			done = 0;
		CloseHandle(file);
		if (done == sizeof(learn_list) && learn_list.magic == LEARN_MAGIC && learn_list.tags_begin == tags_begin &&
			learn_list.page_count == PAGER_PAGES && learn_list.count <= LEARN_MOST)
		{
			learn_sweep(from);
			break;
		}
	}
	RtlEnterCriticalSection(&pager_lock);
	memset(learn_bits, 0, sizeof(learn_bits));
	learn_count = 0;
	learn_since = nx_microseconds();
	all = frames_all();
	for (frame = 0; frame < all; frame++)
	{
		const unsigned long id = frame_owner[frame];

		if (id && id < LEND_OFFERED && (*pager_pte(page_address(id)) & PAGER_PRESENT))
			__sync_fetch_and_and(pager_pte(page_address(id)), ~PAGER_ACCESSED);
	}
	pager_flush_all();
	learn_on = 1;
	RtlLeaveCriticalSection(&pager_lock);
}

static unsigned long __stdcall pager_report_thread(void *parameter)
{
	(void)parameter;
	for (;;)
	{
		unsigned long faults, block_faults, cache_faults, writes, reading, longest, ahead, reads, written, zeros, seconds;
		unsigned long hot[4] = { 0, 0, 0, 0 }, hot_count[4] = { 0, 0, 0, 0 }, chunk, rank;
		char text[480];

	{
		const char *const setting = port_xbox_getenv("HALO3_XBOX_FAULT_CALLERS");

		callers_on = setting && setting[0] == '1';
	}

		Sleep(10000);
		if (learn_on && (learn_on == 2 || nx_microseconds() - learn_since > LEARN_SECONDS * 1000000ULL))
			learn_save();
		if (!faults_line && !writes_line)
			continue;
		RtlEnterCriticalSection(&pager_lock);
		faults = faults_line;
		block_faults = block_faults_line;
		cache_faults = cache_faults_line;
		writes = writes_line;
		reading = read_us_line;
		longest = longest_us_line;
		ahead = read_ahead_line;
		reads = reads_total;
		written = writes_total;
		zeros = zeros_total;
		seconds = (unsigned long)((nx_microseconds() - line_at) / 1000000);
		faults_line = block_faults_line = cache_faults_line = writes_line = read_us_line = longest_us_line = read_ahead_line = 0;
		line_at = nx_microseconds();
		/* the four busiest 64 KB of addresses, and the counts cleared */
		for (chunk = 0; chunk < sizeof(chunk_faults) / sizeof(chunk_faults[0]); chunk++)
		{
			const unsigned long count = chunk_faults[chunk];

			chunk_faults[chunk] = 0;
			for (rank = 0; rank < 4 && count; rank++)
			{
				if (count > hot_count[rank])
				{
					unsigned long move;

					for (move = 3; move > rank; move--)
					{
						hot[move] = hot[move - 1];
						hot_count[move] = hot_count[move - 1];
					}
					hot[rank] = page_address((chunk << PAGER_CHUNK_SHIFT) + 1);
					hot_count[rank] = count;
					break;
				}
			}
		}
		RtlLeaveCriticalSection(&pager_lock);
		if (callers_on)
			callers_report();
		snprintf(text, sizeof(text), "halo3-xbox: pager: %lu faults in the last %lu s, %lu of them blocks', %lu the page cache's (%lu ms "
			"reading, the longest %lu us; %lu pages more read ahead), %lu written back; %lu reads, %lu writes (%lu pages) and %lu pages of "
			"zeros since the map; the busiest 64 KB: %08lx %lu, %08lx %lu, %08lx %lu, %08lx %lu\n", faults, seconds, block_faults,
			cache_faults, reading / 1000, longest, ahead, writes, reads, written, written_pages_total, zeros, hot[0], hot_count[0], hot[1], hot_count[1],
			hot[2], hot_count[2], hot[3], hot_count[3]);
		nx_log_quiet(text);
		deep_report();
		lend_report();
		xbox_demand_report();
	}
	return 0;
}

/* (build 105) the pages before a touched one of a deep map's tags that come with it: those of its block of this many
pages (a tag's parts lie on both sides of what is touched of it) */
static unsigned long before_pages(void)
{
	static unsigned long pages = 0xFFFFFFFFUL;

	if (pages == 0xFFFFFFFFUL)
	{
		const char *const setting = port_xbox_getenv("HALO3_XBOX_TAG_BEFORE_KB");

		pages = setting && *setting ? strtoul(setting, NULL, 10) / 4 : PAGER_BEFORE_DEFAULT_KB / 4;
		if (pages > 16)
			pages = 16;
		while (pages & (pages - 1))
			pages &= pages - 1;
	}
	return pages;
}

/* a page into memory; on the faulting thread, interrupts on */
static int pager_take(unsigned long id)
{
	const unsigned long address = page_address(id);
	volatile unsigned long *entry = pager_pte(address);
	unsigned long long began = nx_microseconds();
	unsigned long took, run = 1;
	long frame;
	int done = 0;

	RtlEnterCriticalSection(&pager_lock);
	if (*entry & PAGER_PRESENT)
		done = 1; /* (another thread brought it in) */
	else if (!(page_valid[(id - 1) >> 3] & (1 << ((id - 1) & 7))))
	{
		/* never written out: a page of zeros (a block's first touch) */
		if ((frame = take_frame()) >= 0)
		{
			memset(frame_memory((unsigned long)frame), 0, 4096);
			frame_owner[frame] = (unsigned short)id;
			*entry = frame_physical((unsigned long)frame) | PAGER_PRESENT | PAGER_WRITABLE | PAGER_ACCESSED;
			pager_flush_page(address);
			zeros_total++;
			done = 1;
		}
	}
	else
	{
		/* The page and the absent ones after it that the swap file holds, up to the read's size, in one read: a disk's
		cost is its seek, and pages are touched in runs (a map's load walks its tags). The others come in without
		their accessed bit, so the clock takes them first unless they are used. */
		void *const buffer = deep_read_buffer ? deep_read_buffer : read_buffer;
		unsigned long most = read_pages, before = 0, first;

		if (deep_read_buffer)
		{
			deep_read_run = id != deep_read_next ? deep_read_pages : deep_read_run * 2 < PAGER_DEEP_RUN ? deep_read_run * 2 : PAGER_DEEP_RUN;
			most = deep_read_run;
		}
		while (run < most && id + run <= PAGER_PAGES && run < frame_count / 4 &&
			(page_valid[(id + run - 1) >> 3] & (1 << ((id + run - 1) & 7))) &&
			!(*pager_pte(page_address(id + run)) & PAGER_PRESENT) && page_address(id + run) == address + (run << 12))
			run++;
		deep_read_next = id + run;
		if (deep_read_buffer && deep && !deep_loading && address >= tags_begin && before_pages())
		{
			const unsigned long back = (address >> 12) & (before_pages() - 1);

			while (before < back && before + run < PAGER_DEEP_RUN && address - ((before + 1) << 12) >= tags_begin &&
				(page_valid[(id - before - 2) >> 3] & (1 << ((id - before - 2) & 7))) &&
				!(*pager_pte(address - ((before + 1) << 12)) & PAGER_PRESENT))
				before++;
		}
		first = address - (before << 12);
		if (buffer && swap_io(0, (id - before - 1) << 12, buffer, (before + run) << 12))
		{
			unsigned long turn;

			for (turn = 0; turn < before + run; turn++)
			{
				/* (the touched page before the others) */
				const unsigned long place = turn == 0 ? before : turn <= before ? turn - 1 : turn;
				volatile unsigned long *other = pager_pte(first + (place << 12));

				/* (a frame's eviction may wait on a write: another thread may have faulted the page in meanwhile) */
				if (turn && (*other & PAGER_PRESENT))
					continue;
				if ((frame = take_frame()) < 0)
					break;
				memcpy(frame_memory((unsigned long)frame), (const char *)buffer + (place << 12), 4096);
				frame_owner[frame] = (unsigned short)(id - before + place);
				*other = frame_physical((unsigned long)frame) | PAGER_PRESENT | PAGER_WRITABLE | (turn ? 0 : PAGER_ACCESSED);
				pager_flush_page(first + (place << 12));
				if (!turn)
					done = 1;
				else
					read_ahead_line++;
			}
			reads_total++;
		}
		else if ((frame = take_frame()) >= 0 && swap_io(0, (id - 1) << 12, frame_memory((unsigned long)frame), 4096))
		{
			/* (no read buffer: the page alone, straight into its frame) */
			frame_owner[frame] = (unsigned short)id;
			*entry = frame_physical((unsigned long)frame) | PAGER_PRESENT | PAGER_WRITABLE | PAGER_ACCESSED;
			pager_flush_page(address);
			reads_total++;
			done = 1;
		}
	}
	if (done)
	{
		learn_mark(id);
		took = (unsigned long)(nx_microseconds() - began);
		faults_line++;
		if (id <= PAGER_BLOCK_PAGES)
			block_faults_line++;
		else if (address < tags_begin)
			cache_faults_line++;
		if (chunk_faults[(id - 1) >> PAGER_CHUNK_SHIFT] < 0xFFFFU)
			chunk_faults[(id - 1) >> PAGER_CHUNK_SHIFT]++;
		read_us_line += took;
		if (took > longest_us_line)
			longest_us_line = took;
	}
	RtlLeaveCriticalSection(&pager_lock);
	return done;
}

/* one line on how the pager holds an address, for a report from the game's code (collision_bsp.cpp's bad edge
rings): which part, its page table entry, its frame and that frame's owner, whether the swap file holds a copy */
void xbox_pager_describe(unsigned long address, char *text, unsigned long size)
{
	const unsigned long id = page_id(address);
	unsigned long entry, frame = 0xFFFFFFFFUL, owner = 0;
	const char *part;

	if (!id || !pool_extra)
	{
		snprintf(text, size, "%08lx not the pager's", address);
		return;
	}
	if (id <= PAGER_BLOCK_PAGES)
		part = "the blocks'";
	else if (address >= tags_begin)
		part = "the tags'";
	else if (split_active && address - split_begin < split_end - split_begin)
		part = "the page cache's processor part";
	else
		part = "the hole";
	entry = *pager_pte(address);
	if (entry & PAGER_PRESENT)
	{
		frame = frame_of_physical(entry & 0xFFFFF000UL);
		owner = frame < frame_maximum ? frame_owner[frame] : 0xFFFFFFFFUL;
	}
	snprintf(text, size, "%08lx page %lu (%s), entry %08lx%s%s, frame %ld owned by page %ld, %s", address, id, part, entry,
		entry & PAGER_PRESENT ? (entry & PAGER_DIRTY ? " present dirty" : " present") : " absent",
		entry & PAGER_ACCESSED ? " accessed" : "", (long)frame, (long)owner,
		page_valid[(id - 1) >> 3] & (1 << ((id - 1) & 7)) ? "the swap file has a copy" : "no copy in the swap file");
}

/* whether an address of ours is one the pager gives a page for now */
static int pager_servable(unsigned long address, unsigned long id)
{
	return id <= PAGER_BLOCK_PAGES ? address - block_base < block_used : pager_paged && (address >= tags_begin ||
		(split_active && address - split_begin < split_end - split_begin) ||
		(deep_loading && address - deep_scratch_begin < deep_scratch_end - deep_scratch_begin));
}

/* the fault entry's C side, on the faulting thread with interrupts off: frame is the processor's error code, eip, cs
and eflags. 1: the page is there now, run the instruction again; 0: the kernel's (with cr2 as it was). */
/* (fpu_guard.py) the handler's work, between the wrapper's saving of the faulting thread's x87/MMX/SSE state and
its restoring: the work copies and clears pages through memcpy/memset's vector registers */
static __attribute__((noinline)) int pager_fault_work(unsigned long address, unsigned long *frame, unsigned long id)
{
	const unsigned long long began = callers_on ? nx_microseconds() : 0;
	int done = 0;

	/* (build 99) a lent page's own address: its memory back */
	if (!id)
	{
		lend_touched++;
		xbox_pager_lend_take(address, 1);
		return (*pager_pte(address) & PAGER_PRESENT) != 0;
	}
	if (pager_servable(address, id))
	{
		done = pager_take(id);
		if (callers_on)
			caller_note(frame[1], address, (unsigned long)(nx_microseconds() - began));
	}
	else
	{
		char text[200];

		snprintf(text, sizeof(text), "halo3-xbox: pager: a touch of addresses with no memory (the pool's hole, between the page "
			"cache and the tags, or the block area's unused part) at %08lx from %08lx\n", address, frame[1]);
		nx_print(text);
	}
	return done;
}

int __cdecl xbox_pager_fault(unsigned long address, unsigned long *frame)
{
	const unsigned long id = page_id(address);
	/* the faulting thread's x87, MMX and SSE registers: memcpy's 64-byte loop holds a block in xmm0-xmm3 between
	its loads and its stores, and the game keeps floats there; the handler's own copies would overwrite them */
	unsigned char registers[512 + 16] __attribute__((uninitialized)); /* (not zero-filled on entry: memset's vector loop
	would overwrite xmm0 before the fxsave) */
	unsigned char *saved = (unsigned char *)(((unsigned long)registers + 15) & ~15UL);
	int done;

	/* (not a page of ours, a protection fault on a page that is present, a fault with interrupts off or above APC
	level: the kernel's) */
	if ((!id && !lend_absent(address)) || (frame[0] & 1) || !(frame[3] & 0x200UL) || KeGetCurrentIrql() > APC_LEVEL)
		return 0;
	__asm__ __volatile__("sti" : : : "memory");
	__asm__ __volatile__("fxsave (%0)" : : "r"(saved) : "memory");
	done = pager_fault_work(address, frame, id);
	__asm__ __volatile__("fxrstor (%0)" : : "r"(saved) : "memory");
	__asm__ __volatile__("cli" : : : "memory");
	if (!done)
		__asm__ __volatile__("movl %0, %%cr2" : : "r"(address) : "memory");
	return done;
}


/* IO GUARD. A drive moves a transfer's bytes by their physical addresses, and the kernel locks the transfer's pages
first (2 more in each one's entry of its page-frame database, which for the pool's memory is also its map at
0x80000000: not writable there while locked) and unlocks them as the transfer completes, finding the pages through
the page tables each time. A page of ours that the clock took out between the two was written by the drive after it
had another owner, its unlock went to whatever frame held the address by then, and the pager's next copy into a
frame left locked faulted (the 64 MB rig: Last Resort after two games of Epitaph; END GAME after Last Resort). So the
file layer asks here first: each of the transfer's pages that is the pager's is brought in (a read's written to, so
the clock writes it back: the drive's own writes set no dirty bit) and kept in its frame, which the clock then passes
over, until xbox_pager_io_end; an overlapped transfer is waited for on the thread that started it (xbox_pager_io_wait:
it completes as it would have, its event and completion port as the kernel gives them). Only the pager's addresses:
every other transfer goes as before. */
/* (pager_servable: above the fault's work, which asks it too) */

static const char *pager_part(unsigned long address)
{
	const unsigned long id = page_id(address);

	if (id <= PAGER_BLOCK_PAGES)
		return "the blocks'";
	if (address >= tags_begin)
		return "the tags'";
	if (split_active && address - split_begin < split_end - split_begin)
		return "the page cache's processor part";
	return "the split's tables or the hole";
}

static int pager_io_touches(unsigned long begin, unsigned long end)
{
	if (block_base && end > block_base && begin < block_base + PAGER_BLOCKS)
		return 1;
	return pool_extra && end > paged_base && begin < XBOX_WINDOW_END;
}

/* 1: kept in its frame; 2: nothing to keep (not the pager's, or memory of its own); 0: could not be kept */
/* the deep paging: addresses whose bytes are about to be written over whole (a page of the page cache given to another
resource, a drive's read): what they held is not read from the disk again, nor written to it */
void xbox_pager_forget(const void *memory, unsigned long bytes)
{
	const unsigned long begin = ((unsigned long)memory + 0xFFFUL) & ~0xFFFUL, end = ((unsigned long)memory + bytes) & ~0xFFFUL;
	unsigned long at;

	if (!deep || end <= begin || ((begin < split_begin || end > split_end) &&
		(!block_base || begin < block_base || end > block_base + PAGER_BLOCKS)))
		return;
	RtlEnterCriticalSection(&pager_lock);
	for (at = begin; at < end; at += 4096)
	{
		volatile unsigned long *entry = pager_pte(at);
		const unsigned long id = page_id(at), was = *entry;

		if (was & PAGER_PRESENT)
		{
			const unsigned long frame = frame_of_physical(was & 0xFFFFF000UL);

			if (frame >= frame_maximum || frame_owner[frame] != id || frame_pins[frame])
				continue;
			frame_owner[frame] = 0;
			*entry = 0;
			pager_flush_page(at);
		}
		if (page_valid[(id - 1) >> 3] & (1 << ((id - 1) & 7)))
			forgotten_total++;
		page_valid[(id - 1) >> 3] &= (unsigned char)~(1 << ((id - 1) & 7));
	}
	RtlLeaveCriticalSection(&pager_lock);
}

static int pager_page_keep(unsigned long page, int read)
{
	const unsigned long id = page_id(page);
	int tries;

	if (!id)
		return 2;
	for (tries = 0; tries < 16; tries++)
	{
		unsigned long entry = *pager_pte(page), frame;

		if (!(entry & PAGER_PRESENT))
		{
			if (!pager_servable(page, id))
				return 0;
			/* (a touch brings it in as any other would; a read's page is written to (an atomic or of 0: its bytes stay),
			so its dirty bit is set) */
			if (read)
				__asm__ __volatile__("lock orb $0, (%0)" : : "r"(page) : "memory", "cc");
			else
				(void)*(volatile const unsigned char *)page;
		}
		RtlEnterCriticalSection(&pager_lock);
		entry = *pager_pte(page);
		if (entry & PAGER_PRESENT)
		{
			frame = frame_of_physical(entry & 0xFFFFF000UL);
			if (frame >= frames_all() || frame_owner[frame] != id)
			{
				RtlLeaveCriticalSection(&pager_lock);
				return 2;
			}
			if (frame_pins[frame] == 0xFF)
			{
				RtlLeaveCriticalSection(&pager_lock);
				return 0;
			}
			frame_pins[frame]++;
			pins_total++;
			if (read)
				__sync_fetch_and_or(pager_pte(page), PAGER_ACCESSED | PAGER_DIRTY);
			RtlLeaveCriticalSection(&pager_lock);
			return 1;
		}
		RtlLeaveCriticalSection(&pager_lock);
	}
	return 0;
}

/* the page kept by xbox_pager_io_begin let go, once the kernel has unlocked its frame (its entry writable again: a
short wait, *waited ms of a 20 ms budget for the transfer) */
static void pager_page_release(unsigned long page, int read, unsigned long *waited)
{
	const unsigned long id = page_id(page);
	unsigned long entry, frame;

	if (!id)
		return;
	entry = *pager_pte(page);
	if (!(entry & PAGER_PRESENT))
		return;
	frame = frame_of_physical(entry & 0xFFFFF000UL);
	if (frame >= frames_all() || frame_owner[frame] != id || !frame_pins[frame])
		return;
	while (frame_kernel_busy(frame) && *waited < 20)
	{
		pager_pause_ms(1);
		(*waited)++;
	}
	RtlEnterCriticalSection(&pager_lock);
	if (frame_pins[frame])
	{
		frame_pins[frame]--;
		pins_total--;
	}
	if (read && (*pager_pte(page) & PAGER_PRESENT))
		__sync_fetch_and_or(pager_pte(page), PAGER_DIRTY);
	RtlLeaveCriticalSection(&pager_lock);
}

int xbox_pager_io_begin(const void *buffer, unsigned long bytes, int read)
{
	const unsigned long begin = (unsigned long)buffer, end = begin + bytes;
	unsigned long page, pages, waited = 0, kept = 0;
	char text[240];

	if (lend_ready && end > begin)
		xbox_pager_lend_take(begin, bytes);
	xbox_demand_touch(buffer, bytes); /* (nx_demand.c: a buffer in the game's zeroed data) */
	if (!bytes || end < begin || !pager_io_touches(begin, end))
		return 0;
	pages = ((end + 4095) >> 12) - (begin >> 12);
	/* (more than a quarter of the frames: left as it was; the clock must keep frames to give) */
	if (pages > (deep ? frame_count / 2 : frame_count / 4))
	{
		io_left++;
		if (io_left <= 8 || !(io_left & (io_left - 1)))
		{
			snprintf(text, sizeof(text), "halo3-xbox: pager: a %s of %lu KB at %08lx (%s) is more than a quarter of the "
				"pager's %lu frames: not kept (%lu such) (IO GUARD)\n", read ? "read" : "write", bytes >> 10, begin,
				pager_part(begin), frame_count, io_left);
			nx_print(text);
		}
		return 0;
	}
	/* (other transfers' pages first: at most a third of the frames kept at once) */
	while (pins_total && pins_total + pages > (deep ? frame_count * 5 / 8 : frame_count / 3) && waited < 2000)
	{
		pager_pause_ms(1);
		waited++;
	}
	if (read)
		xbox_pager_forget(buffer, bytes);
	for (page = begin & ~4095UL; page < end; page += 4096)
	{
		const int result = pager_page_keep(page, read);

		if (result == 1)
			kept++;
		else if (!result)
		{
			unsigned long back, ignored = 20;

			for (back = begin & ~4095UL; back < page; back += 4096)
				pager_page_release(back, read, &ignored);
			io_left++;
			snprintf(text, sizeof(text), "halo3-xbox: pager: a %s of %lu KB at %08lx (%s): its page %08lx could not be kept "
				"in memory, so the transfer goes as it was (IO GUARD)\n", read ? "read" : "write", bytes >> 10, begin,
				pager_part(begin), page);
			nx_print(text);
			return 0;
		}
	}
	if (!kept)
		return 0;
	io_kept++;
	io_kept_pages += kept;
	if (io_kept <= 12 || !(io_kept & (io_kept - 1)))
	{
		snprintf(text, sizeof(text), "halo3-xbox: pager: a %s of %lu bytes at %08lx (%s): %lu of its pages kept in their "
			"frames until the drive is done (%lu transfers, %lu pages so far; %lu not kept) (IO GUARD)\n",
			read ? "read" : "write", bytes, begin, pager_part(begin), kept, io_kept, io_kept_pages, io_left);
		nx_print(text);
	}
	return 1;
}

/* an overlapped transfer that began kept: the thread that started it waits for its status (the kernel writes it once
the drive is done, in a kernel APC, which a wait that is not alertable still lets run) */
void xbox_pager_io_wait(volatile long *status)
{
	unsigned long waited = 0;

	while (*status == STATUS_PENDING && waited < 60000)
	{
		pager_pause_ms(1);
		waited++;
	}
	if (*status == STATUS_PENDING)
		nx_print("halo3-xbox: pager: a kept transfer still pending after 60 s: its pages let go (IO GUARD)\n");
}

void xbox_pager_io_end(const void *buffer, unsigned long bytes, int read)
{
	const unsigned long begin = (unsigned long)buffer, end = begin + bytes;
	unsigned long page, waited = 0;

	for (page = begin & ~4095UL; page < end; page += 4096)
		pager_page_release(page, read, &waited);
}
