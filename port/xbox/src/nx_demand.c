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

HALO3_XBOX_DEMAND=0: off.
*/

#include <xboxkrnl/xboxkrnl.h>
#include <windows.h>

#include <stdio.h>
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

unsigned long xbox_demand_begin, xbox_demand_size, xbox_demand_chain;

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

static int page_is_given(unsigned long address)
{
	const unsigned long page = (address - xbox_demand_begin) >> 12;

	return address - xbox_demand_begin < xbox_demand_size && (demand_given[page >> 3] >> (page & 7) & 1);
}

int xbox_demand_absent(unsigned long address)
{
	return installed && page_is_given(address);
}

static void page_mark(unsigned long address, int given)
{
	const unsigned long page = (address - xbox_demand_begin) >> 12;

	if (given)
		demand_given[page >> 3] |= (unsigned char)(1U << (page & 7));
	else
		demand_given[page >> 3] &= (unsigned char)~(1U << (page & 7));
}

/* the page there again, of zeros; nonzero if it is */
static __attribute__((noinline)) int page_commit(unsigned long page)
{
	int done = 1;

	RtlEnterCriticalSection(&demand_lock);
	if (page_is_given(page))
	{
		PVOID base = (PVOID)page;
		SIZE_T size = 4096;

		if (NT_SUCCESS(NtAllocateVirtualMemory(&base, 0, &size, MEM_COMMIT, PAGE_READWRITE)))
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

/* above APC level the kernel gives nothing: one of the frames kept, put in the page's place by hand */
static int page_from_kept(unsigned long page)
{
	unsigned long flags, index;
	int done = 0;

	__asm__ __volatile__("pushfl\n\tpopl %0\n\tcli" : "=r"(flags) : : "memory");
	if (!page_is_given(page))
		done = 1;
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
		done = page_from_kept(page);
	}
	else
	{
		__asm__ __volatile__("sti" : : : "memory");
		__asm__ __volatile__("fxsave (%0)" : : "r"(saved) : "memory");
		done = page_commit(page) || page_from_kept(page);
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

	if (installed || (setting && setting[0] == '0') || !count || count > DEMAND_RANGES)
		return 0;
	for (index = 0; index < count; index++)
	{
		if (xbox_demand_table.range[index][0] < first)
			first = xbox_demand_table.range[index][0];
		if (xbox_demand_table.range[index][1] > last)
			last = xbox_demand_table.range[index][1];
	}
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
	return given_back * 4096UL;
}

/* a transfer's buffer: its pages there before the kernel locks them */
void xbox_demand_touch(const void *buffer, unsigned long bytes)
{
	const unsigned long begin = (unsigned long)buffer, end = begin + bytes;
	unsigned long page;

	if (!installed || !bytes || end < begin || end <= xbox_demand_begin || begin >= xbox_demand_begin + xbox_demand_size)
		return;
	for (page = begin & ~4095UL; page < end; page += 4096)
		if (page_is_given(page))
			page_commit(page);
}

void xbox_demand_report(void)
{
	static unsigned long last = 0xFFFFFFFFUL;
	char text[224];

	if (!installed || last == taken_up)
		return;
	last = taken_up;
	snprintf(text, sizeof(text), "halo3-xbox: memory on demand: of %lu KB of zeroed data given back %lu KB are in use since, %lu KB "
		"are still free; %lu pages above APC level, %lu refused\n", given_back * 4, taken_up * 4, (given_back - taken_up) * 4,
		taken_high, refused);
	nx_print(text);
}
