/*
NX_DEMAND.C

The program's zeroed data, given only as it is touched (build 98; a console of 64 MB).

The kernel commits a title's whole image as it loads it: this program's zeroed data (.bss, 13.7 MB) among it, 10.8 MB
of them the game's own globals, sized for the Xbox 360 (Havok's pools, the network's sessions, every service's
tables). Much of it a match on this console never writes. So its pages go back to the kernel at start-up, before the
pool is measured, and the first touch of one commits it again: a page fault, taken here in front of the kernel's
handler (a gate of ours, as the pager's, which comes later and passes on what is not its own). A page once touched
stays. The pool is larger by what stays untouched (nx_kernel.c reserve_pool).

Only pages that lie wholly in the game's own units' data: the console's side (the USB, network and sound drivers, the
renderer's push buffer) is touched above APC level, where the kernel gives no page. Which those are only the finished
link knows: port/xbox/tools/xbe_demand_table.py writes their ranges into xbox_demand_table from the link's map. A
program whose table is empty does as before.

A touch with interrupts off or above APC level is not expected, nor a kernel without a page left; it takes one of a few
frames kept for it, and the line says so. A file read or write brings its buffer's pages in first (xbox_demand_touch): the kernel locks a transfer's
pages and wants them there.

THE COLD CODE (build 99). Of the program's 7 MB of code a match, the menus and a campaign level run about half: the
rest is the Xbox 360's (its network's services, saved films, the tools' paths) or runs in some games only. The link puts
the functions that were seen to run first (port/xbox/build/function-order.txt), and the pages that hold only others, all
of the game's own units, go back to the kernel at start-up too (xbox_code_table, written by the same tool). The first
run of one reads it again: from the program's own file when that is on the hard disk, or from a copy of those pages made
there at start-up when the game runs from a disc, whose drive would take a tenth of a second for each. The page is
filled before anything can see it: it is read and copied in a page of our own, which then gets the code's address by
hand. HALO3_XBOX_CODE=0: all of the code stays.

HALO3_XBOX_DEMAND=0: off, both.
HALO3_XBOX_DEMAND_LIST=1 (a measuring aid): the log names each page of zeroed data taken and the code that touched it.
*/

#include <xboxkrnl/xboxkrnl.h>
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nx.h"

#define DEMAND_RANGES 32
#define DEMAND_KEPT 16

struct demand_table
{
	unsigned long magic[4];
	unsigned long count;
	unsigned long range[DEMAND_RANGES][2];
};

/* (filled in the linked program; volatile: the compiler must not know it is empty) */
__attribute__((used, section(".data"))) volatile struct demand_table xbox_demand_table =
	{ { 0x4E4D4544UL, 0x41542D44UL, 0x2D454C42UL, 0x38394248UL }, 0, { { 0, 0 } } };

#define CODE_RANGES 120

struct code_table
{
	unsigned long magic[4];
	unsigned long count;
	unsigned long range[CODE_RANGES][2];
};

__attribute__((used, section(".data"))) volatile struct code_table xbox_code_table =
	{ { 0x45444F43UL, 0x41542D44UL, 0x2D454C42UL, 0x39394248UL }, 0, { { 0, 0 } } };

unsigned long xbox_demand_begin, xbox_demand_size, xbox_demand_chain;

/* the cold code: its end (the zeroed data lies above it), the file that has it (offset: address less code_file_base),
our own pages for it, and counters */
#define CODE_READ_MOST 16384UL
static unsigned long code_end, code_file_base, code_given, code_taken, code_reads, code_failed, code_longest;
static unsigned long code_read_bytes = 8192UL;
static unsigned long long code_microseconds;
static HANDLE code_file = INVALID_HANDLE_VALUE;
static unsigned char *code_buffer;

/* a bit a page from xbox_demand_begin on: given back, and not touched since */
#define DEMAND_PAGES 8192
static unsigned char demand_given[DEMAND_PAGES / 8];
static RTL_CRITICAL_SECTION demand_lock;
static unsigned long given_back, taken_up, taken_high, refused, gate_low, gate_high;
static int installed;
static unsigned char *kept_frames;
static unsigned long kept_used, kept_page[DEMAND_KEPT];
static HAL_SHUTDOWN_REGISTRATION demand_shutdown;

#define DEMAND_PTE(address) ((volatile unsigned long *)(0xC0000000UL + (((address) >> 12) << 2)))

#define DEMAND_PDE(address) ((volatile unsigned long *)(0xC0300000UL + (((address) >> 22) << 2)))

/* (the kernel may take a page table back with the last page in it: the directory first) */
static int page_present(unsigned long address)
{
	return (*DEMAND_PDE(address) & 1UL) && (*DEMAND_PTE(address) & 1UL);
}

/* (HALO3_XBOX_DEMAND_LIST) each page of zeroed data taken: its address, the instruction that touched it, and the first
two return addresses on that thread's stack */
#define LIST_MOST 2048
static unsigned long (*list)[4], list_count, list_shown;

static void list_add(unsigned long page, const unsigned long *frame)
{
	unsigned long index, found = 2;

	if (!list || list_count >= LIST_MOST)
		return;
	list[list_count][0] = page;
	list[list_count][1] = frame[1];
	list[list_count][2] = list[list_count][3] = 0;
	/* (the stack of the code that faulted goes on above the processor's four words) */
	for (index = 4; index < 64 && found < 4; index++)
		if (frame[index] >= 0x11000UL && frame[index] < code_end)
			list[list_count][found++] = frame[index];
	list_count++;
}

static int page_is_given(unsigned long address)
{
	const unsigned long page = (address - xbox_demand_begin) >> 12;

	return address - xbox_demand_begin < xbox_demand_size && (demand_given[page >> 3] >> (page & 7) & 1);
}

static int cold_is_filed(unsigned long page);

/* (a page of the cold data is not zeros: its bytes are in the file) */
int xbox_demand_absent(unsigned long address)
{
	return installed && page_is_given(address) && !cold_is_filed(address & ~4095UL);
}

static void page_mark(unsigned long address, int given)
{
	const unsigned long page = (address - xbox_demand_begin) >> 12;

	if (given)
		demand_given[page >> 3] |= (unsigned char)(1U << (page & 7));
	else
		demand_given[page >> 3] &= (unsigned char)~(1U << (page & 7));
}

/* the cold code's pages that are there, the oldest first: when the kernel is short of memory they go out again (the
file has them), so that a page of code or of zeroed data is never refused for want of memory. A page that something
wrote to (its dirty bit) stays. With the lock held. */
#define CODE_RING 2048
#define CODE_NEWEST 24
static unsigned long code_ring[CODE_RING], code_ring_begin, code_ring_end, code_evicted;
static unsigned long code_floor = 192; /* (the kernel's free pages that a page of ours leaves alone: 768 KB) */

static unsigned long kernel_free_pages(void)
{
	MM_STATISTICS statistics;

	memset(&statistics, 0, sizeof(statistics));
	statistics.Length = sizeof(statistics);
	MmQueryStatistics(&statistics);
	return statistics.AvailablePages;
}

static unsigned long code_evict(unsigned long pages)
{
	unsigned long done = 0;

	while (done < pages && code_ring_end - code_ring_begin > CODE_NEWEST)
	{
		const unsigned long page = code_ring[code_ring_begin++ % CODE_RING];
		PVOID base = (PVOID)page;
		SIZE_T size = 4096;

		if (!page_present(page) || (*DEMAND_PTE(page) & 0x40UL))
			continue;
		page_mark(page, 1);
		if (NT_SUCCESS(NtFreeVirtualMemory(&base, &size, MEM_DECOMMIT)))
		{
			done++;
			code_evicted++;
		}
		else
			page_mark(page, 0);
	}
	return done;
}

/* room for this many pages more: out of the kernel's memory while it has some to spare, else out of the oldest code */
static void demand_room(unsigned long pages)
{
	const unsigned long free_pages = code_given ? kernel_free_pages() : 0xFFFFFFFFUL;

	if (free_pages < code_floor + pages)
		code_evict(code_floor + pages - free_pages < pages ? code_floor + pages - free_pages : pages);
}

/* ---------- the cold data (build 100)

What the game fills at start-up and a match never looks at again: the online sessions' and services' tables with their
default values, the saved preferences twice over, the menus' error lists (1.5 MB of the 4.2 MB of zeroed data in use).
A page of those tables that nothing has touched for some twenty seconds goes to a file on the hard disk and its memory
back to the kernel; the next touch of it reads it again, checked by its sum. A page that is zeros throughout needs no
file. One that came back twice stays from then on.

Only tables named in port/xbox/tools/xbe_demand_table.py (xbox_cold_table): the game's own threads alone use them, at
passive level, and none holds an object of the kernel's (an event, a critical section), which the kernel would touch
where no page can be read. HALO3_XBOX_COLD=0: all of it stays. */

#define COLD_RANGES 24
#define COLD_PAGES 1024
#define COLD_SCAN_MS 4000
#define COLD_SCANS 5
#define COLD_RETURNS 2
#define COLD_READ_PAGES 4

struct cold_table
{
	unsigned long magic[4];
	unsigned long count;
	unsigned long range[COLD_RANGES][2];
};

__attribute__((used, section(".data"))) volatile struct cold_table xbox_cold_table =
	{ { 0x444C4F43UL, 0x41542D44UL, 0x2D454C42UL, 0x30304248UL }, 0, { { 0, 0 } } };

static unsigned char cold_page[COLD_READ_PAGES * 4096] __attribute__((aligned(4096)));
static unsigned char cold_filed[COLD_PAGES / 8], cold_age[COLD_PAGES], cold_returns[COLD_PAGES];
static unsigned long cold_sum[COLD_PAGES];
static HANDLE cold_file = INVALID_HANDLE_VALUE;
static unsigned long cold_out_pages, cold_zero_pages, cold_in_pages, cold_reads, cold_failed, cold_longest;
static int cold_running;

/* the page's place in the file, or -1 for a page of no cold table */
static long cold_slot(unsigned long page)
{
	unsigned long index, slot = 0;

	if (!cold_running)
		return -1;
	for (index = 0; index < xbox_cold_table.count; index++)
	{
		const unsigned long begin = xbox_cold_table.range[index][0], end = xbox_cold_table.range[index][1];

		if (page >= begin && page < end)
			return (long)(slot + ((page - begin) >> 12));
		slot += (end - begin) >> 12;
	}
	return -1;
}

static int cold_is_filed(unsigned long page)
{
	const long slot = cold_slot(page);

	return slot >= 0 && (cold_filed[slot >> 3] >> (slot & 7) & 1);
}

static unsigned long page_sum(const unsigned long *words)
{
	unsigned long index, sum = 0x9E3779B9UL;

	for (index = 0; index < 1024; index++)
		sum = ((sum << 5) | (sum >> 27)) + words[index];
	return sum;
}

static int cold_io(int write, long slot, void *memory, unsigned long bytes)
{
	IO_STATUS_BLOCK io;
	LARGE_INTEGER at;
	NTSTATUS status;

	at.QuadPart = (LONGLONG)slot * 4096;
	io.Status = 0;
	io.Information = 0;
	status = write ? NtWriteFile(cold_file, NULL, NULL, NULL, &io, memory, bytes, &at) :
		NtReadFile(cold_file, NULL, NULL, NULL, &io, memory, bytes, &at);
	return NT_SUCCESS(status) && io.Information == bytes;
}

static unsigned long code_evict(unsigned long pages);
static void demand_room(unsigned long pages);

/* a filed page (and those filed after it) there again, with the lock held; nonzero if it is */
static int cold_commit(unsigned long page)
{
	const unsigned long long began = nx_microseconds();
	const long slot = cold_slot(page);
	unsigned long pages = 1, index, tries;
	int done = 0;

	while (pages < COLD_READ_PAGES && page_is_given(page + pages * 4096) && cold_slot(page + pages * 4096) == slot + (long)pages &&
		cold_is_filed(page + pages * 4096))
		pages++;
	demand_room(pages);
	for (tries = 0; tries < 4 && !done; tries++)
	{
		done = cold_io(0, slot, cold_page, pages * 4096);
		for (index = 0; done && index < pages; index++)
			done = page_sum((const unsigned long *)(cold_page + index * 4096)) == cold_sum[slot + (long)index];
	}
	cold_reads++;
	if (!done)
		cold_failed++;
	for (index = 0; done && index < pages; index++)
	{
		const unsigned long at = page + index * 4096;
		PVOID base = (PVOID)at;
		SIZE_T size = 4096;
		unsigned long flags, frame;

		/* (without access until it has its bytes: code_commit) */
		if (!NT_SUCCESS(NtAllocateVirtualMemory(&base, 0, &size, MEM_COMMIT, PAGE_NOACCESS)) && !(code_evict(4) &&
			NT_SUCCESS(NtAllocateVirtualMemory(&base, 0, &size, MEM_COMMIT, PAGE_NOACCESS))))
			break;
		__asm__ __volatile__("pushfl\n\tpopl %0\n\tcli" : "=r"(flags) : : "memory");
		frame = (*DEMAND_PDE(at) & 1UL) ? *DEMAND_PTE(at) & 0x7FFFF000UL : 0;
		if (frame)
		{
			*DEMAND_PTE(at) = frame | 0x63UL;
			__asm__ __volatile__("invlpg (%0)" : : "r"(at) : "memory");
			memcpy((void *)at, cold_page + index * 4096, 4096);
			page_mark(at, 0);
			cold_filed[(slot + (long)index) >> 3] &= (unsigned char)~(1U << ((slot + (long)index) & 7));
			cold_age[slot + (long)index] = 0;
			cold_in_pages++;
		}
		__asm__ __volatile__("pushl %0\n\tpopfl" : : "r"(flags) : "memory", "cc");
		if (!frame)
			break;
	}
	if (cold_returns[slot] < 255)
		cold_returns[slot]++;
	if (nx_microseconds() - began > cold_longest)
		cold_longest = (unsigned long)(nx_microseconds() - began);
	/* (the faulting page itself must be there; those after it can wait) */
	return done && index != 0;
}

/* a page out, with the lock held: its bytes taken and its access away in one step that nothing comes between */
static void cold_out(unsigned long page, long slot)
{
	const unsigned long *words = (const unsigned long *)cold_page;
	PVOID base = (PVOID)page;
	SIZE_T size = 4096;
	unsigned long flags, entry, word = 0;
	int kept = 0;

	__asm__ __volatile__("pushfl\n\tpopl %0\n\tcli" : "=r"(flags) : : "memory");
	entry = *DEMAND_PTE(page);
	if ((entry & 0x21UL) != 1UL)
		kept = 1;
	else
	{
		memcpy(cold_page, (const void *)page, 4096);
		cold_filed[slot >> 3] |= (unsigned char)(1U << (slot & 7));
		page_mark(page, 1);
		*DEMAND_PTE(page) = entry & ~1UL;
		__asm__ __volatile__("invlpg (%0)" : : "r"(page) : "memory");
	}
	__asm__ __volatile__("pushl %0\n\tpopfl" : : "r"(flags) : "memory", "cc");
	if (kept)
	{
		cold_age[slot] = 0;
		return;
	}
	while (word < 1024 && !words[word])
		word++;
	if (word < 1024)
	{
		cold_sum[slot] = page_sum(words);
		kept = cold_file == INVALID_HANDLE_VALUE || !cold_io(1, slot, cold_page, 4096);
	}
	if (!kept && NT_SUCCESS(NtFreeVirtualMemory(&base, &size, MEM_DECOMMIT)))
	{
		if (word < 1024)
			cold_out_pages++;
		else
		{
			cold_filed[slot >> 3] &= (unsigned char)~(1U << (slot & 7));
			cold_zero_pages++;
		}
		return;
	}
	/* it stays */
	__asm__ __volatile__("pushfl\n\tpopl %0\n\tcli" : "=r"(flags) : : "memory");
	*DEMAND_PTE(page) = entry;
	__asm__ __volatile__("invlpg (%0)" : : "r"(page) : "memory");
	page_mark(page, 0);
	cold_filed[slot >> 3] &= (unsigned char)~(1U << (slot & 7));
	cold_returns[slot] = COLD_RETURNS;
	__asm__ __volatile__("pushl %0\n\tpopfl" : : "r"(flags) : "memory", "cc");
}

/* (a frame kept, put in the page's place above APC level, is not the kernel's to take back) */
static int cold_kept(unsigned long page)
{
	unsigned long index;

	for (index = 0; index < kept_used; index++)
		if (kept_page[index] == page)
			return 1;
	return 0;
}

static unsigned long cold_free_before;

static unsigned long kernel_free_kb(void)
{
	MM_STATISTICS memory;

	memory.Length = sizeof(memory);
	return NT_SUCCESS(MmQueryStatistics(&memory)) ? memory.AvailablePages * 4 : 0;
}

static void cold_scan(void)
{
	unsigned long index, page, flags;
	long slot = 0;

	for (index = 0; index < xbox_cold_table.count; index++)
		for (page = xbox_cold_table.range[index][0]; page < xbox_cold_table.range[index][1]; page += 4096, slot++)
		{
			int out = 0;

			if (cold_returns[slot] >= COLD_RETURNS || page_is_given(page))
				continue;
			RtlEnterCriticalSection(&demand_lock);
			if (!page_is_given(page) && page_present(page) && !cold_kept(page))
			{
				__asm__ __volatile__("pushfl\n\tpopl %0\n\tcli" : "=r"(flags) : : "memory");
				if (*DEMAND_PTE(page) & 0x20UL)
				{
					*DEMAND_PTE(page) &= ~0x20UL;
					__asm__ __volatile__("invlpg (%0)" : : "r"(page) : "memory");
					cold_age[slot] = 0;
				}
				else
					out = ++cold_age[slot] >= COLD_SCANS;
				__asm__ __volatile__("pushl %0\n\tpopfl" : : "r"(flags) : "memory", "cc");
				if (out)
				{
					if (!cold_free_before)
						cold_free_before = kernel_free_kb();
					cold_out(page, slot);
				}
			}
			RtlLeaveCriticalSection(&demand_lock);
			/* (the game's threads between the writes) */
			if (out)
				Sleep(10);
		}
}

static unsigned long __stdcall cold_thread(void *parameter)
{
	(void)parameter;
	for (;;)
	{
		Sleep(COLD_SCAN_MS);
		cold_scan();
	}
	return 0;
}

#define COLD_FOLDER "\\Device\\Harddisk0\\Partition1\\TDATA"

static void code_folder(const char *path);

/* once, from the game's main loop */
void xbox_cold_start(void)
{
	static int asked;
	const char *setting;
	const unsigned long count = xbox_cold_table.count;
	unsigned long index, page, pages = 0;
	FILE_END_OF_FILE_INFORMATION end_of_file;
	OBJECT_ATTRIBUTES attributes;
	IO_STATUS_BLOCK io;
	ANSI_STRING name;
	HANDLE thread;
	char text[224];

	if (asked)
		return;
	asked = 1;
	setting = port_xbox_getenv("HALO3_XBOX_COLD");
	if ((setting && setting[0] == '0') || !installed || !count || count > COLD_RANGES)
		return;
	for (index = 0; index < count; index++)
	{
		const unsigned long begin = xbox_cold_table.range[index][0], end = xbox_cold_table.range[index][1];

		if (begin >= end || (begin & 4095) || (end & 4095) || begin < code_end || begin < xbox_demand_begin ||
			end > xbox_demand_begin + xbox_demand_size)
			return;
		pages += (end - begin) >> 12;
		/* (none of the frames kept, which are not the kernel's to take back) */
		for (page = 0; page < kept_used; page++)
			if (kept_page[page] >= begin && kept_page[page] < end)
				return;
	}
	if (pages > COLD_PAGES)
		return;
	code_folder(COLD_FOLDER);
	code_folder(COLD_FOLDER "\\4d5307e6");
	RtlInitAnsiString(&name, COLD_FOLDER "\\4d5307e6\\halo3d.swp");
	InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
	if (NT_SUCCESS(NtCreateFile(&cold_file, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &attributes, &io, NULL,
		FILE_ATTRIBUTE_NORMAL, 0, FILE_OPEN_IF, FILE_SYNCHRONOUS_IO_NONALERT | FILE_NO_INTERMEDIATE_BUFFERING |
		FILE_NON_DIRECTORY_FILE)))
	{
		end_of_file.EndOfFile.QuadPart = (LONGLONG)pages * 4096;
		if (!NT_SUCCESS(NtSetInformationFile(cold_file, &io, &end_of_file, sizeof(end_of_file), FileEndOfFileInformation)))
		{
			NtClose(cold_file);
			cold_file = INVALID_HANDLE_VALUE;
		}
	}
	else
		cold_file = INVALID_HANDLE_VALUE;
	cold_running = 1;
	thread = CreateThread(NULL, 16384, cold_thread, NULL, 0, NULL);
	if (thread)
		CloseHandle(thread);
	else
		cold_running = 0;
	snprintf(text, sizeof(text), "halo3-xbox: cold data: %lu KB of tables that a match seldom touches: %s (HALO3_XBOX_COLD=0: they stay)\n",
		pages * 4, !cold_running ? "no thread: they stay" : cold_file == INVALID_HANDLE_VALUE ? "no file: only their zeros go" :
		"to the hard disk while nothing does");
	nx_print(text);
}

/* the page there again, of zeros; nonzero if it is */
static __attribute__((noinline)) int page_commit(unsigned long page)
{
	int done = 1;

	RtlEnterCriticalSection(&demand_lock);
	if (page_is_given(page) && cold_is_filed(page))
		done = cold_commit(page);
	else if (page_is_given(page))
	{
		PVOID base = (PVOID)page;
		SIZE_T size = 4096;

		demand_room(1);
		if (NT_SUCCESS(NtAllocateVirtualMemory(&base, 0, &size, MEM_COMMIT, PAGE_READWRITE)) || (code_evict(4) &&
			NT_SUCCESS(NtAllocateVirtualMemory(&base, 0, &size, MEM_COMMIT, PAGE_READWRITE))))
		{
			page_mark(page, 0);
			taken_up++;
		}
		else
		{
			refused++;
			done = 0;
		}
	}
	RtlLeaveCriticalSection(&demand_lock);
	return done;
}

static int code_file_io(int write, unsigned long address, void *memory, unsigned long bytes)
{
	IO_STATUS_BLOCK io;
	LARGE_INTEGER at;
	NTSTATUS status;

	at.QuadPart = (LONGLONG)(address - code_file_base);
	io.Status = 0;
	io.Information = 0;
	status = write ? NtWriteFile(code_file, NULL, NULL, NULL, &io, memory, bytes, &at) :
		NtReadFile(code_file, NULL, NULL, NULL, &io, memory, bytes, &at);
	return NT_SUCCESS(status) && io.Information == bytes;
}

/* a page of the cold code (and the one after it) there again; nonzero if it is */
static __attribute__((noinline)) int code_commit(unsigned long page)
{
	unsigned long bytes = 4096, index;
	unsigned long long began;
	int done = 1;

	RtlEnterCriticalSection(&demand_lock);
	if (page_is_given(page))
	{
		began = nx_microseconds();
		while (bytes < code_read_bytes && page + bytes < code_end && page_is_given(page + bytes))
			bytes += 4096;
		demand_room(bytes >> 12);
		done = code_file_io(0, page, code_buffer, bytes);
		/* (a second try: a drive that was busy) */
		if (!done)
			done = code_file_io(0, page, code_buffer, bytes);
		for (index = 0; done && index < bytes; index += 4096)
		{
			PVOID base = (PVOID)(page + index);
			SIZE_T size = 4096;
			unsigned long flags, frame;

			/* (the kernel's own page of the image, so that the kernel knows its one address: it moves pages to make
			contiguous memory, and a second address of ours would stay at the old frame. Without access until it has
			its bytes: another thread that runs it meanwhile faults and waits for the lock) */
			if (!NT_SUCCESS(NtAllocateVirtualMemory(&base, 0, &size, MEM_COMMIT, PAGE_NOACCESS)) && !(code_evict(4) &&
				NT_SUCCESS(NtAllocateVirtualMemory(&base, 0, &size, MEM_COMMIT, PAGE_NOACCESS))))
			{
				/* (the faulting page itself must be there; the one after it can wait) */
				done = index != 0;
				break;
			}
			__asm__ __volatile__("pushfl\n\tpopl %0\n\tcli" : "=r"(flags) : : "memory");
			frame = (*DEMAND_PDE(page + index) & 1UL) ? *DEMAND_PTE(page + index) & 0x7FFFF000UL : 0;
			if (frame)
			{
				*DEMAND_PTE(page + index) = frame | 0x63UL;
				__asm__ __volatile__("invlpg (%0)" : : "r"(page + index) : "memory");
				memcpy((void *)(page + index), code_buffer + index, 4096);
				/* (not dirty from here on: a page that is stays there for good) */
				*DEMAND_PTE(page + index) = frame | 0x23UL;
				__asm__ __volatile__("invlpg (%0)" : : "r"(page + index) : "memory");
				page_mark(page + index, 0);
				code_taken++;
				if (code_ring_end - code_ring_begin < CODE_RING)
					code_ring[code_ring_end++ % CODE_RING] = page + index;
			}
			__asm__ __volatile__("pushl %0\n\tpopfl" : : "r"(flags) : "memory", "cc");
			if (!frame)
			{
				done = index != 0;
				break;
			}
		}
		began = nx_microseconds() - began;
		code_reads++;
		code_microseconds += began;
		if (began > code_longest)
			code_longest = (unsigned long)began;
		if (!done)
			code_failed++;
	}
	RtlLeaveCriticalSection(&demand_lock);
	return done;
}

/* above APC level the kernel gives nothing: one of the frames kept, put in the page's place by hand */
static int page_from_kept(unsigned long page)
{
	unsigned long flags, index;
	int done = 0;

	__asm__ __volatile__("pushfl\n\tpopl %0\n\tcli" : "=r"(flags) : : "memory");
	if (!page_is_given(page))
		done = 1;
	/* (nor is there a page of zeros for one whose bytes are in the file) */
	else if (cold_is_filed(page))
		done = 0;
	else if (kept_frames && kept_used < DEMAND_KEPT && (*DEMAND_PDE(page) & 1UL))
	{
		index = kept_used++;
		*DEMAND_PTE(page) = ((unsigned long)MmGetPhysicalAddress(kept_frames + index * 4096) & 0xFFFFF000UL) | 0x63UL;
		__asm__ __volatile__("invlpg (%0)" : : "r"(page) : "memory");
		kept_page[index] = page;
		page_mark(page, 0);
		taken_high++;
		done = 1;
	}
	__asm__ __volatile__("pushl %0\n\tpopfl" : : "r"(flags) : "memory", "cc");
	return done;
}

int __cdecl xbox_demand_fault(unsigned long address, unsigned long *frame)
{
	/* (the faulting thread's x87, MMX and SSE registers: nx_pager.c xbox_pager_fault) */
	unsigned char registers[512 + 16] __attribute__((uninitialized));
	unsigned char *saved = (unsigned char *)(((unsigned long)registers + 15) & ~15UL);
	const unsigned long page = address & ~4095UL;
	int done;

	/* (a protection fault on a page that is there, or a page that was never ours: the kernel's) */
	if (frame[0] & 1)
		return 0;
	if (!page_is_given(address))
		/* (another thread's touch committed it since this one faulted) */
		return page_present(address);
	if (!(frame[3] & 0x200UL) || KeGetCurrentIrql() > APC_LEVEL)
	{
		/* (code: nothing can be read there; the kernel's access violation, which the crash report shows) */
		done = address < code_end ? 0 : page_from_kept(page);
	}
	else
	{
		__asm__ __volatile__("sti" : : : "memory");
		__asm__ __volatile__("fxsave (%0)" : : "r"(saved) : "memory");
		if (list && address >= code_end)
			list_add(page, frame);
		done = address < code_end ? code_commit(page) : page_commit(page) || page_from_kept(page);
		__asm__ __volatile__("fxrstor (%0)" : : "r"(saved) : "memory");
		__asm__ __volatile__("cli" : : : "memory");
	}
	if (!done)
		__asm__ __volatile__("movl %0, %%cr2" : : "r"(address) : "memory");
	return done;
}

/* the page fault's gate: ours in front of the kernel's (nx_pager.c pager_fault_entry, which comes in front of this) */
__attribute__((naked)) static void demand_fault_entry(void)
{
	__asm__ __volatile__(
		"pushl %eax\n\t"
		"movl %cr2, %eax\n\t"
		"subl _xbox_demand_begin, %eax\n\t"
		"cmpl _xbox_demand_size, %eax\n\t"
		"jae 1f\n\t"
		"pushl %ecx\n\t"
		"pushl %edx\n\t"
		"leal 12(%esp), %eax\n\t"
		"pushl %eax\n\t"
		"movl %cr2, %eax\n\t"
		"pushl %eax\n\t"
		"cld\n\t"
		"call _xbox_demand_fault\n\t"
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
		"jmp *_xbox_demand_chain\n\t");
}

struct demand_idt
{
	unsigned short limit;
	unsigned long base;
} __attribute__((packed));

static void demand_gate(unsigned long low, unsigned long high)
{
	struct demand_idt idt;
	volatile unsigned long *gate;
	unsigned long flags, control;

	__asm__ __volatile__("sidt %0" : "=m"(idt));
	gate = (volatile unsigned long *)(idt.base + 14 * 8);
	__asm__ __volatile__("pushfl\n\tpopl %0\n\tcli" : "=r"(flags) : : "memory");
	__asm__ __volatile__("movl %%cr0, %0" : "=r"(control));
	if (control & 0x10000UL)
		__asm__ __volatile__("movl %0, %%cr0" : : "r"(control & ~0x10000UL) : "memory");
	gate[0] = low;
	gate[1] = high;
	if (control & 0x10000UL)
		__asm__ __volatile__("movl %0, %%cr0" : : "r"(control) : "memory");
	__asm__ __volatile__("pushl %0\n\tpopfl" : : "r"(flags) : "memory", "cc");
}

static void NTAPI demand_shutdown_notification(PHAL_SHUTDOWN_REGISTRATION registration)
{
	unsigned long index;

	(void)registration;
	/* the kernel's own gate back (after the pager's notification, which puts this one's back), and the frames kept out
	of the image's pages, which the kernel frees as its own */
	xbox_demand_size = 0;
	if (installed)
		demand_gate(gate_low, gate_high);
	for (index = 0; index < kept_used; index++)
	{
		if (*DEMAND_PDE(kept_page[index]) & 1UL)
			*DEMAND_PTE(kept_page[index]) = 0;
		__asm__ __volatile__("invlpg (%0)" : : "r"(kept_page[index]) : "memory");
	}
}

static int code_open(const char *path, int write)
{
	OBJECT_ATTRIBUTES attributes;
	IO_STATUS_BLOCK io;
	ANSI_STRING name;

	RtlInitAnsiString(&name, path);
	InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
	return NT_SUCCESS(NtCreateFile(&code_file, GENERIC_READ | SYNCHRONIZE | (write ? GENERIC_WRITE : 0), &attributes, &io, NULL,
		FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ, write ? FILE_OPEN_IF : FILE_OPEN,
		FILE_SYNCHRONOUS_IO_NONALERT | FILE_NO_INTERMEDIATE_BUFFERING | FILE_NON_DIRECTORY_FILE));
}

static void code_folder(const char *path)
{
	OBJECT_ATTRIBUTES attributes;
	IO_STATUS_BLOCK io;
	ANSI_STRING name;
	HANDLE folder;

	RtlInitAnsiString(&name, path);
	InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
	if (NT_SUCCESS(NtCreateFile(&folder, GENERIC_READ | SYNCHRONIZE, &attributes, &io, NULL, FILE_ATTRIBUTE_NORMAL,
		FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN_IF, FILE_SYNCHRONOUS_IO_NONALERT | FILE_DIRECTORY_FILE)))
		NtClose(folder);
}

/* the ranges' pages as the file has them, some of them compared with the memory's: a file that is not this program
gives nothing back */
static int code_file_checked(unsigned long count)
{
	unsigned long index;

	for (index = 0; index < count; index++)
	{
		const unsigned long begin = xbox_code_table.range[index][0], end = xbox_code_table.range[index][1];

		/* (the first, the last, and one in eight of the ranges between) */
		if (index && index + 1 < count && (index & 7))
			continue;
		if (!code_file_io(0, begin, code_buffer, 4096) || memcmp(code_buffer, (const void *)begin, 4096) ||
			!code_file_io(0, end - 4096, code_buffer, 4096) || memcmp(code_buffer, (const void *)(end - 4096), 4096))
			return 0;
	}
	return 1;
}

#define CODE_FOLDER "\\Device\\Harddisk0\\Partition1\\TDATA"

/* the pages of the code that no run so far has used, back to the kernel; returns their bytes */
static unsigned long code_give_back(void)
{
	const char *setting = port_xbox_getenv("HALO3_XBOX_CODE");
	const unsigned long count = xbox_code_table.count;
	const unsigned long *section = *(const unsigned long *const *)(0x00010000UL + 0x120);
	const unsigned long long started = nx_microseconds();
	const char *where = "the program's own file";
	unsigned long index, runs = 0;
	char path[256], text[256];
	SIZE_T size;

	if ((setting && setting[0] == '0') || !count || count > CODE_RANGES || !XeImageFileName->Buffer)
		return 0;
	for (index = 0; index < count; index++)
	{
		const unsigned long begin = xbox_code_table.range[index][0], end = xbox_code_table.range[index][1];

		/* (the first section is the code: its address, and its size in the file) */
		if (begin < section[1] || end > section[1] + section[4] || begin >= end || (begin & 4095) || (end & 4095))
			return 0;
	}
	code_buffer = MmAllocateContiguousMemoryEx(CODE_READ_MOST, 0, 0x03FFFFFFUL, 4096, PAGE_READWRITE);
	if (!code_buffer)
		return 0;
	snprintf(path, sizeof(path), "%.*s", (int)XeImageFileName->Length, XeImageFileName->Buffer);
	code_file_base = section[1] - section[3];
	if (strncmp(path, "\\Device\\Harddisk0\\", 18))
	{
		FILE_END_OF_FILE_INFORMATION end_of_file;
		IO_STATUS_BLOCK io;
		int copied = 0;

		/* from a disc: the pages to the title's folder on the hard disk */
		code_folder(CODE_FOLDER);
		code_folder(CODE_FOLDER "\\4d5307e6");
		if (code_open(CODE_FOLDER "\\4d5307e6\\halo3c.swp", 1))
		{
			code_file_base = section[1];
			end_of_file.EndOfFile.QuadPart = (LONGLONG)((section[4] + 4095UL) & ~4095UL);
			copied = NT_SUCCESS(NtSetInformationFile(code_file, &io, &end_of_file, sizeof(end_of_file), FileEndOfFileInformation));
			for (index = 0; copied && index < count; index++)
				copied = code_file_io(1, xbox_code_table.range[index][0], (void *)xbox_code_table.range[index][0],
					xbox_code_table.range[index][1] - xbox_code_table.range[index][0]);
			copied = copied && code_file_checked(count);
			if (!copied)
			{
				NtClose(code_file);
				code_file = INVALID_HANDLE_VALUE;
			}
		}
		where = "a copy on the hard disk";
		if (!copied)
		{
			code_file_base = section[1] - section[3];
			where = "the disc";
			if (!code_open(path, 0))
				return 0;
		}
	}
	else if (!code_open(path, 0))
		return 0;
	if (!code_file_checked(count))
	{
		nx_print("halo3-xbox:   the program's file does not have its code as it is in memory: all of it stays\n");
		return 0;
	}
	setting = port_xbox_getenv("HALO3_XBOX_CODE_READ_KB");
	if (setting && setting[0] >= '1' && setting[0] <= '9')
		code_read_bytes = strtoul(setting, NULL, 10) << 10;
	code_read_bytes &= ~4095UL;
	if (code_read_bytes < 4096 || code_read_bytes > CODE_READ_MOST)
		code_read_bytes = code_read_bytes > CODE_READ_MOST ? CODE_READ_MOST : 4096;
	code_end = xbox_code_table.range[count - 1][1];
	for (index = 0; index < count; index++)
	{
		PVOID base = (PVOID)xbox_code_table.range[index][0];
		unsigned long page;

		size = xbox_code_table.range[index][1] - xbox_code_table.range[index][0];
		for (page = xbox_code_table.range[index][0]; page < xbox_code_table.range[index][1]; page += 4096)
			page_mark(page, 1);
		if (NT_SUCCESS(NtFreeVirtualMemory(&base, &size, MEM_DECOMMIT)))
		{
			code_given += (xbox_code_table.range[index][1] - xbox_code_table.range[index][0]) >> 12;
			runs++;
		}
		else
		{
			for (page = xbox_code_table.range[index][0]; page < xbox_code_table.range[index][1]; page += 4096)
				page_mark(page, 0);
		}
	}
	snprintf(text, sizeof(text), "halo3-xbox:   %lu KB of code no game has run so far given back to the kernel in %lu runs (up to "
		"%08lx), read again from %s when it is run (%lu ms; HALO3_XBOX_CODE=0: none)\n", code_given * 4, runs, code_end, where,
		(unsigned long)((nx_microseconds() - started) / 1000));
	nx_print(text);
	return code_given * 4096UL;
}

/* the pages of the game's zeroed data that are still zero, back to the kernel; returns their bytes. At start-up, before
the game has a thread. */
unsigned long xbox_demand_give_back(void)
{
	const char *setting = port_xbox_getenv("HALO3_XBOX_DEMAND");
	const unsigned long count = xbox_demand_table.count;
	unsigned long index, first = 0xFFFFFFFFUL, last = 0, runs = 0;
	struct demand_idt idt;
	const volatile unsigned long *gate;
	const unsigned long handler = (unsigned long)demand_fault_entry;
	char text[224];

	/* (asked again by a console of 64 MB, after it looked for more memory than that) */
	if (installed)
		return (given_back + code_given) * 4096UL;
	if ((setting && setting[0] == '0') || !count || count > DEMAND_RANGES)
		return 0;
	for (index = 0; index < count; index++)
	{
		if (xbox_demand_table.range[index][0] < first)
			first = xbox_demand_table.range[index][0];
		if (xbox_demand_table.range[index][1] > last)
			last = xbox_demand_table.range[index][1];
	}
	/* (the code lies below the data) */
	if (xbox_code_table.count && xbox_code_table.count <= CODE_RANGES && xbox_code_table.range[0][0] < first)
		first = xbox_code_table.range[0][0];
	if (first >= last || last - first > DEMAND_PAGES * 4096UL || (first & 4095) || (last & 4095))
		return 0;
	RtlInitializeCriticalSection(&demand_lock);
	kept_frames = MmAllocateContiguousMemoryEx(DEMAND_KEPT * 4096UL, 0, 0x03FFFFFFUL, 4096, PAGE_READWRITE);
	if (kept_frames)
		memset(kept_frames, 0, DEMAND_KEPT * 4096UL);
	/* the gate first: a page is touched again as soon as it is gone */
	__asm__ __volatile__("sidt %0" : "=m"(idt));
	gate = (const volatile unsigned long *)(idt.base + 14 * 8);
	gate_low = gate[0];
	gate_high = gate[1];
	xbox_demand_chain = (gate_low & 0xFFFFUL) | (gate_high & 0xFFFF0000UL);
	demand_shutdown.NotificationRoutine = demand_shutdown_notification;
	demand_shutdown.Priority = 100;
	HalRegisterShutdownNotification(&demand_shutdown, TRUE);
	xbox_demand_begin = first;
	xbox_demand_size = last - first;
	setting = port_xbox_getenv("HALO3_XBOX_DEMAND_LIST");
	if (setting && setting[0] == '1')
		list = VirtualAlloc(NULL, LIST_MOST * sizeof(*list), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	installed = 1;
	demand_gate((gate_low & 0xFFFF0000UL) | (handler & 0xFFFFUL), (handler & 0xFFFF0000UL) | (gate_high & 0xFFFFUL));
	for (index = 0; index < count; index++)
	{
		const unsigned long end = xbox_demand_table.range[index][1];
		unsigned long page = xbox_demand_table.range[index][0], run = 0;

		for (; page <= end; page += 4096)
		{
			int zero = 0;

			if (page < end && !page_present(page))
			{
				/* (given back already: Havok's pool, xbox_release_pages; a touch now commits it) */
				page_mark(page, 1);
			}
			else if (page < end)
			{
				const unsigned long *words = (const unsigned long *)page;
				unsigned long word = 0;

				while (word < 1024 && !words[word])
					word++;
				zero = word == 1024;
			}
			if (zero)
			{
				run += 4096;
				continue;
			}
			if (run)
			{
				PVOID base = (PVOID)(page - run);
				SIZE_T size = run;
				unsigned long back;

				for (back = page - run; back < page; back += 4096)
					page_mark(back, 1);
				if (NT_SUCCESS(NtFreeVirtualMemory(&base, &size, MEM_DECOMMIT)))
				{
					given_back += run >> 12;
					runs++;
				}
				else
				{
					for (back = page - run; back < page; back += 4096)
						page_mark(back, 0);
				}
				run = 0;
			}
		}
	}
	snprintf(text, sizeof(text), "halo3-xbox:   %lu KB of the game's own zeroed data given back to the kernel in %lu runs "
		"(%08lx-%08lx), each page its own again at its first touch (HALO3_XBOX_DEMAND=0: none)\n", given_back * 4, runs, first, last);
	nx_print(text);
	code_give_back();
	return (given_back + code_given) * 4096UL;
}

/* a transfer's buffer: its pages there before the kernel locks them */
void xbox_demand_touch(const void *buffer, unsigned long bytes)
{
	const unsigned long begin = (unsigned long)buffer, end = begin + bytes;
	unsigned long page;

	if (!installed || !bytes || end < begin || end <= xbox_demand_begin || begin >= xbox_demand_begin + xbox_demand_size)
		return;
	for (page = begin & ~4095UL; page < end; page += 4096)
	{
		if (page_is_given(page))
		{
			if (page < code_end)
				code_commit(page);
			else
				page_commit(page);
		}
		/* (the transfer itself does not mark its pages as touched, and the cold data must not take one from under it) */
		if (page_present(page))
			(void)*(const volatile unsigned char *)page;
	}
}

void xbox_demand_report(void)
{
	static unsigned long last = 0xFFFFFFFFUL, last_code = 0xFFFFFFFFUL, last_cold;
	char text[320];

	if (installed && code_given && last_code != code_reads)
	{
		last_code = code_reads;
		snprintf(text, sizeof(text), "halo3-xbox: code on demand: of %lu KB of cold code %lu KB have run since, in %lu reads: "
			"%lu ms in all, the longest %lu ms; %lu failed; %lu KB went out again for want of memory, %lu KB are there\n",
			code_given * 4, code_taken * 4, code_reads, (unsigned long)(code_microseconds / 1000), code_longest / 1000,
			code_failed, code_evicted * 4, (code_taken - code_evicted) * 4);
		nx_print(text);
	}
	if (installed && last_cold != cold_out_pages + cold_zero_pages + cold_reads)
	{
		last_cold = cold_out_pages + cold_zero_pages + cold_reads;
		snprintf(text, sizeof(text), "halo3-xbox: cold data: %lu KB went to the hard disk and %lu KB of zeros back to the kernel; %lu KB "
			"read again in %lu reads (the longest %lu ms), %lu failed; the kernel's free memory %lu KB (%lu KB before the first)\n",
			cold_out_pages * 4, cold_zero_pages * 4, cold_in_pages * 4, cold_reads, cold_longest / 1000, cold_failed,
			kernel_free_kb(), cold_free_before);
		nx_print(text);
	}
	if (!installed || last == taken_up)
		return;
	last = taken_up;
	while (list && list_shown < list_count)
	{
		unsigned long shown = 0, at = snprintf(text, sizeof(text), "demand pages:");

		for (; shown < 5 && list_shown < list_count; shown++, list_shown++)
			at += snprintf(text + at, sizeof(text) - at, " %lx/%lx/%lx/%lx", list[list_shown][0], list[list_shown][1],
				list[list_shown][2], list[list_shown][3]);
		snprintf(text + at, sizeof(text) - at, "\n");
		nx_print(text);
	}
	snprintf(text, sizeof(text), "halo3-xbox: memory on demand: of %lu KB of zeroed data given back %lu KB are in use since, %lu KB "
		"are still free; %lu pages above APC level, %lu refused\n", given_back * 4, taken_up * 4, (given_back - taken_up) * 4,
		taken_high, refused);
	nx_print(text);
}
