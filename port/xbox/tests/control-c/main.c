/*
Control C: nxdk's hello sample shaped like the console build's executable:
19 MB of zeroed data, 3 KB of thread-local data with an initial value, and
512 KB stacks (Makefile), with nothing else of the game in it. It reports
the memory left and the largest contiguous block, which is what the
console build's video mode and pool need. If stock hello (control A) shows
its text and this does not, the size or layout of the image is what stops
the console build's start-up.
*/

#include <hal/debug.h>
#include <hal/video.h>
#include <string.h>
#include <threads.h>
#include <windows.h>
#include <xboxkrnl/xboxkrnl.h>

static volatile char zeroed[19 * 1024 * 1024];
static thread_local int thread_value = 0x12345678;
static thread_local volatile char thread_block[3000];

int main(void)
{
	MM_STATISTICS statistics;
	unsigned long size;
	void *block = NULL;
	int count = 0;

	XVideoSetMode(640, 480, 32, REFRESH_DEFAULT);
	debugPrint("control C: hello with a 19 MB zeroed image, 3 KB thread-local data, 512 KB stacks\n");
	zeroed[0] = 1;
	zeroed[sizeof(zeroed) - 1] = 2;
	thread_block[sizeof(thread_block) - 1] = 3;
	debugPrint("thread-local value %08x (expect 12345678), zeroed data at %p\n", thread_value, (void *)zeroed);
	memset(&statistics, 0, sizeof(statistics));
	statistics.Length = sizeof(statistics);
	MmQueryStatistics(&statistics);
	debugPrint("memory: %lu pages, %lu free (%lu KB)\n", (unsigned long)statistics.TotalPhysicalPages,
		(unsigned long)statistics.AvailablePages, (unsigned long)statistics.AvailablePages * 4);
	for (size = (unsigned long)statistics.AvailablePages * 4096UL; size >= 0x100000UL; size -= 0x100000UL)
	{
		block = MmAllocateContiguousMemoryEx(size, 0, 0x03FFAFFF, 0x10000, PAGE_READWRITE);
		if (block)
			break;
	}
	if (block)
	{
		debugPrint("largest contiguous block: %lu KB at physical %08lx\n", size / 1024,
			(unsigned long)MmGetPhysicalAddress(block));
		MmFreeContiguousMemory(block);
	}
	else
		debugPrint("no contiguous block of 1 MB or more\n");
	debugPrint("page directory entries for bc000000-bfffffff:");
	for (size = 0xBC000000UL; size < 0xC0000000UL; size += 0x400000UL)
		debugPrint(" %08lx", *(volatile unsigned long *)(0xC0300000UL + ((size >> 22) << 2)));
	debugPrint("\n");
	for (;;)
	{
		debugPrint("alive %d\n", count++);
		Sleep(2000);
	}
	return 0;
}
