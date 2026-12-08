/*
Control B: nxdk's hello sample with the pieces of the C runtime that the
console build replaces under nxdk's own code: the block memory functions
(port/xbox/src/nx_string.c) and the 64-bit division helpers
(port/sdk/runtime/crt_divide.c), linked as the very objects the game's link
uses (Makefile). If stock hello (control A) shows its text and this does
not, one of those is what stops the console build's start-up.
*/

#include <hal/debug.h>
#include <hal/video.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <xboxkrnl/xboxkrnl.h>

/* what crt_divide.c calls on a division by zero */
void port_write_error(const char *text)
{
	debugPrint("%s", text);
}

void port_exit(int code)
{
	(void)code;
	for (;;)
		Sleep(1000);
}

int main(void)
{
	MM_STATISTICS statistics;
	volatile unsigned long long large = 1234567890123ULL;
	char text[160];
	char filled[64];
	int count = 0;

	XVideoSetMode(640, 480, 32, REFRESH_DEFAULT);
	debugPrint("control B: hello with Halo 3's memset/memcpy and 64-bit division\n");
	memset(&statistics, 0, sizeof(statistics));
	statistics.Length = sizeof(statistics);
	MmQueryStatistics(&statistics);
	debugPrint("memory: %lu pages, %lu free (%lu KB)\n", (unsigned long)statistics.TotalPhysicalPages,
		(unsigned long)statistics.AvailablePages, (unsigned long)statistics.AvailablePages * 4);
	memset(filled, 'x', sizeof(filled) - 1);
	filled[sizeof(filled) - 1] = 0;
	memcpy(text, filled, sizeof(filled));
	debugPrint("copied: %s\n", text);
	snprintf(text, sizeof(text), "numbers: %lu %08lx %llu %d (expect 4000000000 bfc00000 1234567890 123)\n",
		4000000000UL, 0xBFC00000UL, large / 1000, (int)(large % 1000));
	debugPrint("%s", text);
	for (;;)
	{
		debugPrint("alive %d\n", count++);
		Sleep(2000);
	}
	return 0;
}
