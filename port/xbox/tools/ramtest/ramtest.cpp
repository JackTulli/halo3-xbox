/* ramtest: fills and checks the console's memory with the processor while the graphics chip copies pictures from place to
place in it, at the console's own clock or with the front side bus (and so the processor and the memory) faster.
Without D:\ramtest.txt it looks for this console's highest good clock and writes it to T:\clock.txt (THE FINDER, below).
With it: D:\ramtest.txt: <n> <minutes> <inject> <pc address> <port>   n: the bus is n x 4.1667 MHz (32: the console's own 133; the
memory runs at one and a half times it), 0: left alone, and at the end back to the launcher; inject 1: two errors made on purpose.
nothing is written to the drive then, and it ends by the console being switched off. The drive is never written but at the
console's own clock. */
#include <xboxkrnl/xboxkrnl.h>
#include <d3d8.h>
#include <winsockx.h>
#include <xfont.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SIDE 1024
#define PICTURE (SIDE * SIDE)          /* words */
#define BLOCK (1UL << 18)              /* words: 1 MB */
#define BLOCKS 48

static IDirect3DTexture8 *picture[3];
static unsigned long *picture_bits[3];
static XFONT *font;
static unsigned long *block[BLOCKS];
static int blocks;
static SOCKET out = INVALID_SOCKET;
static sockaddr_in to;
static unsigned long errors, processor_errors, graphics_errors, rounds, copies, checked_mb;
static char first_error[200] = "none";
static int stage;                      /* 0: the console's own clock, 1: the faster one */
static int inject;
static char foot[80] = "nothing is written to the drive";
static int fail_at;                    /* (a check of the finder: errors made on purpose from this clock on) */
static IDirect3DDevice8 *device;

static unsigned __int64 microseconds() { return KeQueryPerformanceCounter() * 1000000ULL / KeQueryPerformanceFrequency(); }

static void say(const char *text)
{
	if (out != INVALID_SOCKET)
		sendto(out, text, (int)strlen(text), 0, (sockaddr *)&to, sizeof(to));
}

/* ---------- the clock (GXTX/XboxOverclock's register; one step of 4.17 MHz at a time) */

static unsigned long clock_read()
{
	unsigned long c = 0;
	HalReadWritePCISpace(0, 0x60, 0x6C, &c, 4, FALSE);
	return c;
}
static void clock_put(unsigned long c)
{
	KIRQL irql = KeRaiseIrqlToDpcLevel();
	__asm__ __volatile__("cli; sfence; nop; nop; nop; nop; nop" ::: "memory");
	HalReadWritePCISpace(0, 0x60, 0x6C, &c, 4, TRUE);
	__asm__ __volatile__("nop; nop; nop; nop; nop; sfence; sti" ::: "memory");
	KfLowerIrql(irql);
	KeStallExecutionProcessor(50000);
}
#define HIGHEST 37                     /* 231 MHz of memory: XboxOverclock's author found about 235 the end */
static unsigned long clock_own;        /* the console's own setting, found at the start */
static int clock_at() { const unsigned long c = clock_read(); return (c & 255) == 4 ? (int)(c >> 8 & 255) : 32; }
static int clock_to(int n)             /* 32: the console's own, exactly as it was */
{
	int at = clock_at();
	if ((clock_own & 0xFFFFFF) != 0x230801 || n < 28 || n > HIGHEST)
		return 0;
	device->BlockUntilIdle();
	Sleep(100);
	if (clock_read() == clock_own && n != 32)
		clock_put((clock_own & 0xFFFF0000UL) | 32 << 8 | 4);
	while (at != n)
		at += at < n ? 1 : -1, clock_put((clock_own & 0xFFFF0000UL) | (unsigned long)at << 8 | 4);
	if (n == 32 && clock_read() != clock_own)
		clock_put(clock_own);
	stage = n != 32;
	return 1;
}
static unsigned long clock_khz()       /* the processor's cycles against the 3.375 MHz timer, which does not follow the bus */
{
	unsigned __int64 a = __builtin_ia32_rdtsc(), t = microseconds(), u;
	do u = microseconds(); while (u - t < 20000);
	return (unsigned long)((__builtin_ia32_rdtsc() - a) * 1000ULL / (u - t));
}

/* ---------- the patterns: the word at a place, for a seed */

static __forceinline unsigned long word_of(int pattern, unsigned long place, unsigned long seed)
{
	unsigned long x;
	switch (pattern)
	{
	case 0: x = place * 0x9E3779B1UL + seed; return x ^ x >> 15;           /* anything */
	case 1: return (place & 4 ? 0xFFFFFFFFUL : 0) ^ (seed & 1 ? 0xFFFFFFFFUL : 0);  /* every line of the 128 bit bus turns over at each beat */
	case 2: return (place & 4 ? 0xAAAAAAAAUL : 0x55555555UL) ^ (seed & 1 ? 0xFFFFFFFFUL : 0);  /* neighbours apart */
	default: return place * 4 + seed;                                      /* its own address */
	}
}
template<int P> static void fill(unsigned long *at, unsigned long from, unsigned long words, unsigned long seed)
{
	__declspec(align(16)) unsigned long line[8];
	for (unsigned long i = 0; i < words; i += 8)
	{
		for (int k = 0; k < 8; k++)
			line[k] = word_of(P, from + i + k, seed);
		__asm__ __volatile__("movaps (%1), %%xmm0; movaps 16(%1), %%xmm1; movntps %%xmm0, (%0); movntps %%xmm1, 16(%0)" : : "r"(at + i), "r"(line) : "xmm0", "xmm1", "memory");
	}
	__asm__ __volatile__("sfence" ::: "memory");
}
static void note(const char *who, unsigned long *at, unsigned long want, unsigned long got)
{
	unsigned long again;
	errors++;
	if (errors > 40)
		return;
	for (unsigned long i = 0, sum = 0; i < 65536; i += 8) { sum += ((volatile unsigned long *)block[(unsigned long)at / 4 / BLOCK % 2 ? 0 : blocks - 1])[i]; }
	again = *(volatile unsigned long *)at;
	char text[200];
	_snprintf(text, sizeof(text), "%s, %s clock: at %08lx %08lx for %08lx (bits %08lx), read again %08lx: %s", who, stage ? "fast" : "own",
		(unsigned long)MmGetPhysicalAddress(at), got, want, got ^ want, again, again == want ? "a wrong read" : "wrong in memory");
	if (errors == 1)
		strcpy(first_error, text);
	char line[230];
	_snprintf(line, sizeof(line), "ramtest: ERROR %lu: %s\n", errors, text);
	say(line);
}
template<int P> static void check(const char *who, unsigned long *at, unsigned long from, unsigned long words, unsigned long seed)
{
	for (unsigned long i = 0; i < words; i += 8)
	{
		unsigned long wrong = 0;
		__builtin_prefetch(at + i + 32, 0, 0);
		for (int k = 0; k < 8; k++)
			wrong |= at[i + k] ^ word_of(P, from + i + k, seed);
		if (wrong)
			for (int k = 0; k < 8; k++)
				if (at[i + k] != word_of(P, from + i + k, seed))
					note(who, at + i + k, word_of(P, from + i + k, seed), at[i + k]);
	}
}

/* ---------- the graphics chip's share */

struct corner { float x, y, z, w, u, v; };
static void copy_picture(int from, int into)
{
	/* (a quarter of a pixel in: the nearest point is the pixel's own, wherever in a pixel the chip samples) */
	const float s = (float)SIDE, a = 0.25f / SIDE, b = 1.0f + 0.25f / SIDE;
	const corner quad[4] = { { 0, 0, 0, 1, a, a }, { s, 0, 0, 1, b, a }, { s, s, 0, 1, b, b }, { 0, s, 0, 1, a, b } };
	IDirect3DSurface8 *surface;
	picture[into]->GetSurfaceLevel(0, &surface);
	device->SetRenderTarget(surface, NULL);
	device->SetTexture(0, picture[from]);
	device->DrawVerticesUP(D3DPT_QUADLIST, 4, quad, sizeof(corner));
	device->SetTexture(0, NULL);
	surface->Release();
	copies++;
}
static void copy_some(int n)
{
	static int last = 0;
	for (int i = 0; i < n; i++)
	{
		const int into = last == 1 ? 2 : 1;
		copy_picture(i || last ? last : 0, into);
		last = into;
	}
	device->KickPushBuffer();
}

static void show(unsigned long minutes_x10, unsigned long wanted_x10, const char *state)
{
	static unsigned long khz; static IDirect3DSurface8 *back;
	unsigned long cpu = 0, board = 0;
	char line[8][220]; wchar_t wide[220]; int n = 0;
	khz = clock_khz();
	HalReadSMBusValue(0x20, 0x09, FALSE, &cpu);
	HalReadSMBusValue(0x20, 0x0A, FALSE, &board);
	const unsigned long c = clock_read(), ram_x10 = (unsigned long)(16666.7f / (c & 255) * (c >> 8 & 255) * (c >> 16 & 15) / (c >> 20 & 15) / 100.0f + 0.5f);
	_snprintf(line[n++], 220, "MEMORY TEST   %s", state);
	_snprintf(line[n++], 220, "processor %lu MHz (733)   memory %lu.%lu MHz (200)", (khz + 500) / 1000, ram_x10 / 10, ram_x10 % 10);
	_snprintf(line[n++], 220, "%lu.%lu of %lu.%lu minutes   round %lu", minutes_x10 / 10, minutes_x10 % 10, wanted_x10 / 10, wanted_x10 % 10, rounds);
	_snprintf(line[n++], 220, "checked %lu GB   moved by graphics %lu GB", checked_mb / 1024, copies / 128);
	_snprintf(line[n++], 220, "processor %lu C   board %lu C", cpu & 255, board & 255);
	_snprintf(line[n++], 220, "ERRORS: %lu   (processor %lu, graphics chip %lu)", errors, processor_errors, graphics_errors);
	_snprintf(line[n++], 220, "first: %.44s", first_error);
	_snprintf(line[n++], 220, "%s", foot);
	char text[700];
	_snprintf(text, sizeof(text), "ramtest: %s | %lu kHz, memory %lu.%lu MHz | %lu.%lu min, round %lu | %lu MB checked, %lu copies | cpu %lu C board %lu C | errors %lu (processor %lu, graphics %lu)\n",
		state, khz, ram_x10 / 10, ram_x10 % 10, minutes_x10 / 10, minutes_x10 % 10, rounds, checked_mb, copies, cpu & 255, board & 255, errors, processor_errors, graphics_errors);
	say(text);
	device->BlockUntilIdle();
	device->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &back);
	device->SetRenderTarget(back, NULL);
	device->Clear(0, NULL, D3DCLEAR_TARGET, errors ? 0x00601010 : stage ? 0x00103020 : 0x00101840, 1.0f, 0);
	device->BlockUntilIdle();
	for (int i = 0; i < n; i++)
	{
		int k = 0;
		for (; line[i][k]; k++)
			wide[k] = (unsigned char)line[i][k];
		XFONT_TextOut(font, back, wide, k, 48, 60 + i * 40);
	}
	back->Release();
	device->Present(NULL, NULL, NULL, NULL);
}

/* one round: every block filled and checked with a pattern, then with its opposite, the graphics chip copying all the
while; then its last picture against the first */
template<int P> static void round_of(unsigned long seed)
{
	for (int turn = 0; turn < 2; turn++)
	{
		const unsigned long s = P == 1 || P == 2 ? (unsigned long)turn : seed + turn * 0x5bd1e995UL;
		for (int i = 0; i < blocks; i++)
		{
			fill<P>(block[i], i * BLOCK, BLOCK, s);
			if (i % 2 == 0)
				copy_some(1);
		}
		if ((inject && rounds == 3 || fail_at && clock_at() >= fail_at) && !turn)
			block[blocks / 2][12345] ^= 0x00010000;
		const unsigned long before = errors;
		for (int i = 0; i < blocks; i++)
		{
			check<P>("processor", block[i], i * BLOCK, BLOCK, s);
			copy_some(1);
		}
		processor_errors += errors - before;
		checked_mb += blocks;
	}
}
static void pictures_new(unsigned long seed)
{
	device->BlockUntilIdle();
	fill<0>(picture_bits[0], 0, PICTURE, seed);
	copy_picture(0, 1); copy_picture(1, 2); copy_picture(2, 1);
}
static void pictures_check(unsigned long seed)
{
	const unsigned long before = errors;
	device->BlockUntilIdle();
	if (inject && rounds == 5)
		picture_bits[2][54321] ^= 0x80;
	for (int i = 0; i < 3; i++)
		check<0>(i ? "graphics chip" : "picture at rest", picture_bits[i], 0, PICTURE, seed);
	graphics_errors += errors - before;
}
static int seconds_stop;               /* the first error ends a run */
static void run_seconds(unsigned long seconds, const char *state)
{
	const unsigned __int64 from = microseconds();
	unsigned __int64 shown = 0;
	unsigned long seed = 1;
	for (;;)
	{
		const unsigned __int64 now = microseconds();
		if (now - shown > 3000000)
			show((unsigned long)((now - from) / 6000000), (seconds + 3) / 6, state), shown = now;
		if (now - from >= (unsigned __int64)seconds * 1000000ULL || errors && seconds_stop)
			break;
		seed = seed * 1664525UL + 1013904223UL;
		pictures_new(seed);
		round_of<0>(seed); round_of<1>(seed); round_of<2>(seed); round_of<3>(seed);
		pictures_check(seed);
		rounds++;
	}
	device->BlockUntilIdle();
}

static void to_launcher();
static void run(unsigned long minutes, const char *state) { run_seconds(minutes * 60, state); }

/* ---------- THE FINDER

T:\\clock.txt (E:\\TDATA\\4d5307e6 on the console's own drive: the game has the same T:), one line:
  bus <n> passed <n> failed <n> trying <n>
bus: what the game may use, 0 none; passed, failed: the highest that held, the lowest that did not; trying: written before
the clock changes. A start that finds it set knows that the console froze there. Every write is made at the console's own clock. */

struct found_clock { int bus, passed, failed, trying; };
static found_clock found;
static int found_read()
{
	HANDLE file = CreateFileA("T:\\clock.txt", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	char text[120] = ""; DWORD got = 0;
	memset(&found, 0, sizeof(found));
	if (file == INVALID_HANDLE_VALUE)
		return 0;
	ReadFile(file, text, sizeof(text) - 1, &got, NULL); CloseHandle(file);
	return sscanf(text, "bus %d passed %d failed %d trying %d", &found.bus, &found.passed, &found.failed, &found.trying) == 4;
}
static int found_write()
{
	char text[120], line[160]; DWORD put = 0; const int length = _snprintf(text, sizeof(text), "bus %d passed %d failed %d trying %d\r\n", found.bus, found.passed, found.failed, found.trying);
	if (clock_read() != clock_own)
		return 0;
	DeleteFileA("T:\\clock.on");      /* (the game's mark of a start with the clock that got nowhere: tested again now) */
	HANDLE file = CreateFileA("T:\\clock.txt", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	const int good = file != INVALID_HANDLE_VALUE && WriteFile(file, text, length, &put, NULL) && put == (DWORD)length && FlushFileBuffers(file);
	if (file != INVALID_HANDLE_VALUE)
		CloseHandle(file);
	_snprintf(line, sizeof(line), "ramtest: finder: %s%s", good ? "" : "NOT WRITTEN: ", text); say(line);
	return good;
}
static int memory_x10(int n) { return (int)(n * 62.5f + 0.5f); }
/* one clock: 1: it held */
static int step_holds(int n, int seconds, const char *what)
{
	char state[80];
	found.trying = n;
	if (!found_write())
		return 0;
	_snprintf(foot, sizeof(foot), "if this stands still: off and on, start it again");
	_snprintf(state, sizeof(state), "%s %d.%d MHz", what, memory_x10(n) / 10, memory_x10(n) % 10);
	errors = processor_errors = graphics_errors = 0; strcpy(first_error, "none");
	seconds_stop = 1;
	clock_to(n);
	run_seconds(seconds, state);
	const int held = !errors;
	clock_to(32);
	seconds_stop = 0;
	/* wrong memory: anything may be damaged, the kernel's too, and nothing is written. As after a freeze: a new start finds "trying" */
	if (!held)
	{
		strcpy(foot, "errors at this clock: starting again");
		show(0, 0, state); Sleep(3000);
		XLaunchNewImageA("D:\\default.xbe", NULL);
		for (;;) show(0, 0, "ERRORS: off and on, start it again"), Sleep(5000);
	}
	found.trying = 0;
	if (n > found.passed)
		found.passed = n;
	return found_write();
}
static void finder(int step_seconds, int last_seconds)
{
	int n;
	found_read();
	if (found.trying)      /* it froze there */
	{
		if (!found.failed || found.trying < found.failed)
			found.failed = found.trying;
		if (found.passed >= found.failed)
			found.passed = found.failed - 1;
		found.trying = 0;
	}
	if (found.passed < 32)
		found.passed = 32;
	found.bus = 0;
	if (!found_write())
	{
		show(0, 0, "the drive cannot be written: nothing done"); Sleep(8000); to_launcher();
	}
	run_seconds(step_seconds / 5, "at the normal clock");
	if (errors)
	{
		for (;;) show(0, 0, "ERRORS AT THE NORMAL CLOCK: no overclock here"), Sleep(5000);
	}
	while (found.passed < HIGHEST && (!found.failed || found.passed + 1 < found.failed))
		if (!step_holds(found.passed + 1, step_seconds, "trying"))
			break;
	/* one step below the highest that held, and that one for longer */
	for (n = found.passed - 1; n > 32; n--)
		if (step_holds(n, last_seconds, "the long test at"))
			break;
	found.bus = n > 32 ? n : 0;
	found_write();
	errors = processor_errors = graphics_errors = 0; strcpy(first_error, "none");
	char state[90];
	if (found.bus)
		_snprintf(state, sizeof(state), "DONE: %d.%d MHz is kept for the game", memory_x10(found.bus) / 10, memory_x10(found.bus) % 10);
	else
		_snprintf(state, sizeof(state), "DONE: no faster clock is good on this console");
	strcpy(foot, "back to the launcher in 20 seconds");
	show(0, 0, state); Sleep(20000);
	to_launcher();
}
/* the clock up and down again and again with nothing else running, a short check at each: does changing it hold? */
static void changes(int n, int times)
{
	for (int i = 1; i <= times; i++)
	{
		char line[120];
		_snprintf(foot, sizeof(foot), "change %d of %d", i, times);
		clock_to(n); run_seconds(1, "changing the clock");
		_snprintf(line, sizeof(line), "ramtest: change %d up held, errors %lu\n", i, errors); say(line);
		clock_to(32); run_seconds(1, "changing the clock");
		_snprintf(line, sizeof(line), "ramtest: change %d down held, errors %lu, clock register %08lx\n", i, errors, clock_read()); say(line);
	}
	show(0, 0, errors ? "CHANGES DONE, WITH ERRORS" : "CHANGES DONE, all held"); Sleep(4000);
	to_launcher();
}
static void to_launcher()
{
	ANSI_STRING link, target;
	RtlInitAnsiString(&link, "\\??\\D:");
	RtlInitAnsiString(&target, "\\Device\\Harddisk0\\Partition1\\DEVKIT\\0_NXLauncher");
	IoDeleteSymbolicLink(&link);
	IoCreateSymbolicLink(&link, &target);
	XLaunchNewImageA("D:\\default.xbe", NULL);
}

int __cdecl main()
{
	int n = 0, minutes = 1, port = 9999, set = 0; char address[32] = "255.255.255.255", mode = 0; int a1 = 0, a2 = 0;
	{
		HANDLE file = CreateFileA("D:\\ramtest.txt", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
		char text[120] = ""; DWORD got = 0;
		if (file != INVALID_HANDLE_VALUE)
			ReadFile(file, text, sizeof(text) - 1, &got, NULL), CloseHandle(file);
		/* (f <seconds a step> <seconds at the end> <fail from> <address> <port>: the finder, for a check of it; c <n> <times> <0> <address> <port>: changes) */
		if (text[0] == 'f' || text[0] == 'c')
			mode = text[0], sscanf(text + 1, "%d %d %d %31s %d", &a1, &a2, &fail_at, address, &port);
		else
			set = sscanf(text, "%d %d %d %31s %d", &n, &minutes, &inject, address, &port);
	}
	/* the network, all of it before the clock changes */
	{
		XNetStartupParams p; WSADATA w; XNADDR a; BOOL yes = TRUE;
		memset(&p, 0, sizeof(p)); p.cfgSizeOfStruct = sizeof(p); p.cfgFlags = XNET_STARTUP_BYPASS_SECURITY;
		if (!XNetStartup(&p) && !WSAStartup(MAKEWORD(2, 2), &w))
		{
			for (int i = 0; i < 100 && XNetGetTitleXnAddr(&a) == XNET_GET_XNADDR_PENDING; i++)
				Sleep(100);
			out = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
			setsockopt(out, SOL_SOCKET, SO_BROADCAST, (const char *)&yes, sizeof(yes));
			memset(&to, 0, sizeof(to)); to.sin_family = AF_INET; to.sin_port = htons((u_short)port); to.sin_addr.s_addr = inet_addr(address);
			if (!strcmp(address, "255.255.255.255")) to.sin_addr.s_addr = 0xFFFFFFFFUL;
		}
	}
	D3DPRESENT_PARAMETERS pp;
	memset(&pp, 0, sizeof(pp));
	pp.BackBufferWidth = 640; pp.BackBufferHeight = 480; pp.BackBufferFormat = D3DFMT_LIN_X8R8G8B8; pp.BackBufferCount = 1;
	pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.FullScreen_RefreshRateInHz = D3DPRESENT_RATE_DEFAULT; pp.FullScreen_PresentationInterval = D3DPRESENT_INTERVAL_ONE;
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	if (!d3d || FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, NULL, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &device)))
	{
		say("ramtest: no display\n"); Sleep(2000); to_launcher();
	}
	for (int i = 0; i < 3; i++)
	{
		D3DLOCKED_RECT r;
		if (FAILED(device->CreateTexture(SIDE, SIDE, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, 0, &picture[i])))
		{
			say("ramtest: no memory for the pictures\n"); Sleep(2000); to_launcher();
		}
		picture[i]->LockRect(0, &r, NULL, 0);
		picture_bits[i] = (unsigned long *)r.pBits;
	}
	XFONT_OpenDefaultFont(&font);
	font->SetTextColor(0xFFFFFFFF); font->SetTextHeight(20); font->SetBkMode(XFONT_TRANSPARENT);
	device->SetVertexShader(D3DFVF_XYZRHW | D3DFVF_TEX1);
	device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
	device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
	device->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE); device->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
	device->SetTextureStageState(0, D3DTSS_MINFILTER, D3DTEXF_POINT); device->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTEXF_POINT); device->SetTextureStageState(0, D3DTSS_MIPFILTER, D3DTEXF_NONE);
	device->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP); device->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
	device->SetRenderState(D3DRS_ZENABLE, FALSE); device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE); device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
	device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); device->SetRenderState(D3DRS_DITHERENABLE, FALSE);
	/* all the memory there is but 1 MB, the processor's cache used: 1 MB pieces, many times its size apart */
	for (; blocks < BLOCKS; blocks++)
	{
		MM_STATISTICS m; memset(&m, 0, sizeof(m)); m.Length = sizeof(m); MmQueryStatistics(&m);
		if (m.AvailablePages < 512 || !(block[blocks] = (unsigned long *)MmAllocateContiguousMemoryEx(BLOCK * 4, 0, 0xFFFFFFFF, 0x1000, PAGE_READWRITE)))
			break;
	}
	char text[200];
	_snprintf(text, sizeof(text), "ramtest: start: n %d, %d minutes, clock register %08lx, %d MB for the processor, 12 MB for the graphics chip\n", n, minutes, clock_read(), blocks);
	say(text);
	clock_own = clock_read();
	if ((clock_own & 0xFFFFFF) != 0x230801)
	{
		for (;;) show(0, 0, "the clock is not the console's own: off and on, then again"), Sleep(5000);
	}
	if (mode == 'c')
		changes(a1, a2);
	if (mode == 'f' || !set)
		finder(mode ? a1 : 300, mode ? a2 : 1200);
	run(1, "at the normal clock");
	if (!n)
	{
		show(10, 10, errors ? "ERRORS" : "done, no errors: back to the launcher"); Sleep(4000);
		to_launcher();
	}
	if (!errors)
	{
		say("ramtest: the clock changes now\n"); Sleep(300);
		if (clock_to(n))
		{
			Sleep(300);
			run((unsigned long)minutes, "FASTER CLOCK");
		}
		else
			say("ramtest: the clock was not changed\n");
	}
	for (;;)
	{
		show(minutes * 10, minutes * 10, errors ? "ENDED WITH ERRORS: switch the console off" : stage ? "PASSED: switch the console off" : "clock not changed: switch it off");
		Sleep(5000);
	}
}
