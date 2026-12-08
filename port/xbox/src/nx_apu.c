/*
NX_APU.C

Sound output through the console's audio processor (the MCPX APU), as one
hardware voice (after JackTulli/halo-ce-universal port/xbox/src/nx_apu.c,
where it is proven in xemu).

xemu makes its host sound from the audio processor's voices alone (with
DSP emulation off, its default, it sums every audible voice straight to the
speakers; with it on, from the global processor's mix buffers) and its
AC97 DMA has no host output, so in the emulator the mixer's 48 kHz 16-bit
stereo output (xbox_sound.c) goes into one looping voice: a ring of frames
in contiguous memory that the voice reads by its scatter-gather table, which
a thread keeps filled a little ahead of the voice's read position (the
current buffer offset the hardware writes back into the voice's structure).
On a console nx_audio.c takes the AC97 path instead: there the voice's mix
would reach the codec only through the encode processor's program.

For the emulator's DSP mode the global processor runs a three-word program
that ends each frame at once (its mix buffers for bins 0 and 1 are then the
output); the encode processor stays in reset. Register and voice-structure
layout after the NV_PAPU/NV_PAVS names of the hardware.

Memory: one contiguous allocation, the ring first (anything written past
it lands in the tables here, never in someone else's memory: a ring write
past its end once broke the controllers' USB memory in the Halo CE port),
then the voice structures up to this voice only, the tables, two pages of
notifiers (the front end's notifier for voice 64 lies below 8 KB), the
segment list page and the global processor's two scratch pages: 48 KB on a
console of 64 MB (a ring of 4096 frames, 85 ms), 64 KB with 128 MB (8192).
The writer moves in chunks of 256 frames, which divide the ring, so no
chunk straddles its end.
*/

#include <xboxkrnl/xboxkrnl.h>
#include <windows.h>

#include <stdio.h>
#include <string.h>

#include "nx.h"

#define APU_BASE 0xFE800000UL
#define APU_REG(offset) (*(volatile unsigned long *)(APU_BASE + (offset)))
#define VP_METHOD(offset) (*(volatile unsigned long *)(APU_BASE + 0x20000UL + (offset)))
#define GP_REG(offset) (*(volatile unsigned long *)(APU_BASE + 0x30000UL + (offset)))
#define EP_REG(offset) (*(volatile unsigned long *)(APU_BASE + 0x50000UL + (offset)))

enum
{
	NV_PAPU_ISTS = 0x1000,
	NV_PAPU_IEN = 0x1004,
	NV_PAPU_FECTL = 0x1100,
	NV_PAPU_FENADDR = 0x115C,
	NV_PAPU_FETFORCE1 = 0x1504,
	NV_PAPU_SECTL = 0x2000,
	NV_PAPU_VPVADDR = 0x202C,
	NV_PAPU_VPSGEADDR = 0x2030,
	NV_PAPU_VPSSLADDR = 0x2034,
	NV_PAPU_GPSADDR = 0x2040,
	NV_PAPU_GPFADDR = 0x2044,
	NV_PAPU_EPSADDR = 0x2048,
	NV_PAPU_EPFADDR = 0x204C,
	NV_PAPU_TVL2D = 0x2054,
	NV_PAPU_TVL3D = 0x2060,
	NV_PAPU_TVLMP = 0x206C,
	NV_PAPU_GPSMAXSGE = 0x20D4,
	NV_PAPU_GPFMAXSGE = 0x20D8,
	NV_PAPU_EPSMAXSGE = 0x20DC,
	NV_PAPU_EPFMAXSGE = 0x20E0,
	NV_PAPU_SECTL_XCNTMODE_RUN = 1 << 3,
	NV_PAPU_FETFORCE1_SE2FE_IDLE_VOICE = 1 << 15,
	NV_PAPU_GPRST = 0xFFFC,
	NV_PAPU_GPRST_RUN = 3,

	NV1BA0_PIO_FREE = 0x0010,
	NV1BA0_PIO_SET_ANTECEDENT_VOICE = 0x0120,
	NV1BA0_PIO_SET_ANTECEDENT_VOICE_LIST_2D_TOP = 1 << 16,
	NV1BA0_PIO_VOICE_ON = 0x0124,
	NV1BA0_PIO_SET_SUBMIX_HEADROOM = 0x0200,
	NV1BA0_PIO_SET_CURRENT_VOICE = 0x02F8,
	NV1BA0_PIO_SET_VOICE_CFG_VBIN = 0x0300,
	NV1BA0_PIO_SET_VOICE_CFG_FMT = 0x0304,
	NV1BA0_PIO_SET_VOICE_CFG_ENV0 = 0x0308,
	NV1BA0_PIO_SET_VOICE_CFG_ENVA = 0x030C,
	NV1BA0_PIO_SET_VOICE_CFG_ENV1 = 0x0310,
	NV1BA0_PIO_SET_VOICE_CFG_ENVF = 0x0314,
	NV1BA0_PIO_SET_VOICE_CFG_MISC = 0x0318,
	NV1BA0_PIO_SET_VOICE_TAR_VOLA = 0x0360,
	NV1BA0_PIO_SET_VOICE_TAR_VOLB = 0x0364,
	NV1BA0_PIO_SET_VOICE_TAR_VOLC = 0x0368,
	NV1BA0_PIO_SET_VOICE_LFO_ENV = 0x036C,
	NV1BA0_PIO_SET_VOICE_TAR_FCA = 0x0374,
	NV1BA0_PIO_SET_VOICE_TAR_FCB = 0x0378,
	NV1BA0_PIO_SET_VOICE_TAR_PITCH = 0x037C,
	NV1BA0_PIO_SET_VOICE_CFG_BUF_BASE = 0x03A0,
	NV1BA0_PIO_SET_VOICE_CFG_BUF_LBO = 0x03A4,
	NV1BA0_PIO_SET_VOICE_BUF_CBO = 0x03D8,
	NV1BA0_PIO_SET_VOICE_CFG_BUF_EBO = 0x03DC,

	NV_PAVS_SIZE = 0x80,
	NV_PAVS_VOICE_PAR_OFFSET = 0x58,
	NV_PAVS_VOICE_PAR_OFFSET_CBO = 0x00FFFFFF,
	NV_PAVS_VOICE_CFG_FMT_SAMPLES_PER_BLOCK_2 = 1 << 16,
	NV_PAVS_VOICE_CFG_FMT_LOOP = 1 << 25,
	NV_PAVS_VOICE_CFG_FMT_STEREO = 1 << 27,
	NV_PAVS_VOICE_CFG_FMT_SAMPLE_SIZE_S16 = 1 << 28,
	NV_PAVS_VOICE_CFG_FMT_CONTAINER_SIZE_B16 = 1 << 30,

	/* voices below 64 are the 3D ones (HRTF); this is the first plain one */
	VOICE_HANDLE = 64,
	MIXBIN_COUNT = 32,

	PAGE = 4096,
	CHUNK_FRAMES = 256,
	FILL_INTERVAL_MS = 8,
	VOICES_BYTES = ((VOICE_HANDLE + 1) * NV_PAVS_SIZE + PAGE - 1) / PAGE * PAGE,
	TABLES_BYTES = PAGE,
	GP_SGE_OFFSET = 0x800,
	NOTIFIERS_BYTES = 2 * PAGE,
	SSL_BYTES = PAGE,
	GP_SCRATCH_PAGES = 2,
	GP_SCRATCH_BYTES = GP_SCRATCH_PAGES * PAGE,
	TAIL_BYTES = VOICES_BYTES + TABLES_BYTES + NOTIFIERS_BYTES + SSL_BYTES + GP_SCRATCH_BYTES,
};

static void (*fill_buffer)(short *samples, unsigned long frames);
static unsigned char *memory;
static unsigned long memory_physical, memory_bytes;
static unsigned long ring_frames, target_lead, overrun_lead;
static unsigned long voices_offset, tables_offset, notifiers_offset, ssl_offset, scratch_offset;
static short *ring;
static volatile unsigned long *voice;
static unsigned long write_frame, last_cbo;
static volatile unsigned long consumed, underruns;
static volatile unsigned long long mix_cycles;
static int started;

static unsigned long physical(unsigned long offset)
{
	return memory_physical + offset;
}

static void vp_method(unsigned long method, unsigned long value)
{
	unsigned long spins = 100000;

	while (VP_METHOD(NV1BA0_PIO_FREE) < 8 && spins-- > 0)
		;
	VP_METHOD(method) = value;
}

static unsigned long voice_cbo(void)
{
	return voice[NV_PAVS_VOICE_PAR_OFFSET / 4] & NV_PAVS_VOICE_PAR_OFFSET_CBO;
}

/* the global processor's program: end the frame at once, forever
	loop: movep #>1,x:<<$FFFFC4  ; the frame-done request
	      jmp loop */
static const unsigned long gp_program[] = { 0x08F484, 0x000001, 0x0C0000 };

static void program_hardware(void)
{
	unsigned long *tables = (unsigned long *)(memory + tables_offset);
	unsigned long *scratch = (unsigned long *)(memory + scratch_offset);
	unsigned long index, ring_pages = ring_frames * 4 / PAGE;

	APU_REG(NV_PAPU_SECTL) = 0;
	APU_REG(NV_PAPU_IEN) = 0;
	GP_REG(NV_PAPU_GPRST) = 0;
	EP_REG(NV_PAPU_GPRST) = 0;
	APU_REG(NV_PAPU_FECTL) = 0;
	Sleep(10);
	APU_REG(NV_PAPU_ISTS) = 0xFFFFFFFF;

	for (index = 0; index < ring_pages; index++)
	{
		tables[index * 2] = physical(index * PAGE);
		tables[index * 2 + 1] = 0;
	}
	for (index = 0; index < GP_SCRATCH_PAGES; index++)
	{
		tables[GP_SGE_OFFSET / 4 + index * 2] = physical(scratch_offset + index * PAGE);
		tables[GP_SGE_OFFSET / 4 + index * 2 + 1] = 0;
	}
	for (index = 0; index < sizeof(gp_program) / sizeof(gp_program[0]); index++)
		scratch[index] = gp_program[index];

	APU_REG(NV_PAPU_VPVADDR) = physical(voices_offset);
	APU_REG(NV_PAPU_VPSGEADDR) = physical(tables_offset);
	APU_REG(NV_PAPU_VPSSLADDR) = physical(ssl_offset);
	APU_REG(NV_PAPU_FENADDR) = physical(notifiers_offset);
	APU_REG(NV_PAPU_GPSADDR) = physical(tables_offset + GP_SGE_OFFSET);
	APU_REG(NV_PAPU_GPSMAXSGE) = GP_SCRATCH_PAGES - 1;
	APU_REG(NV_PAPU_GPFADDR) = physical(tables_offset + GP_SGE_OFFSET);
	APU_REG(NV_PAPU_GPFMAXSGE) = GP_SCRATCH_PAGES - 1;
	APU_REG(NV_PAPU_EPSADDR) = physical(tables_offset + GP_SGE_OFFSET);
	APU_REG(NV_PAPU_EPSMAXSGE) = GP_SCRATCH_PAGES - 1;
	APU_REG(NV_PAPU_EPFADDR) = physical(tables_offset + GP_SGE_OFFSET);
	APU_REG(NV_PAPU_EPFMAXSGE) = GP_SCRATCH_PAGES - 1;
	APU_REG(NV_PAPU_TVL2D) = 0xFFFF;
	APU_REG(NV_PAPU_TVL3D) = 0xFFFF;
	APU_REG(NV_PAPU_TVLMP) = 0xFFFF;
	APU_REG(NV_PAPU_FETFORCE1) |= NV_PAPU_FETFORCE1_SE2FE_IDLE_VOICE;

	for (index = 0; index < MIXBIN_COUNT; index++)
		vp_method(NV1BA0_PIO_SET_SUBMIX_HEADROOM + index * 4, 0);

	/* the voice: left to bin 0 and right to bin 1 at full volume, its other
	sends muted (0xFFF); 16-bit stereo frames in a looping buffer; no
	envelopes, filters or pitch shift */
	vp_method(NV1BA0_PIO_SET_CURRENT_VOICE, VOICE_HANDLE);
	vp_method(NV1BA0_PIO_SET_VOICE_CFG_VBIN, 0 | (1 << 5) | (2 << 10) | (3 << 16) | (4 << 21) | (5 << 26));
	vp_method(NV1BA0_PIO_SET_VOICE_CFG_FMT,
		6 | (7 << 5) | NV_PAVS_VOICE_CFG_FMT_SAMPLES_PER_BLOCK_2 | NV_PAVS_VOICE_CFG_FMT_LOOP |
		NV_PAVS_VOICE_CFG_FMT_STEREO | NV_PAVS_VOICE_CFG_FMT_SAMPLE_SIZE_S16 |
		NV_PAVS_VOICE_CFG_FMT_CONTAINER_SIZE_B16);
	vp_method(NV1BA0_PIO_SET_VOICE_CFG_ENV0, 0);
	vp_method(NV1BA0_PIO_SET_VOICE_CFG_ENVA, 0);
	vp_method(NV1BA0_PIO_SET_VOICE_CFG_ENV1, 0);
	vp_method(NV1BA0_PIO_SET_VOICE_CFG_ENVF, 0);
	vp_method(NV1BA0_PIO_SET_VOICE_CFG_MISC, 0);
	vp_method(NV1BA0_PIO_SET_VOICE_TAR_VOLA, 0x000F000F);
	vp_method(NV1BA0_PIO_SET_VOICE_TAR_VOLB, 0xFFFFFFFF);
	vp_method(NV1BA0_PIO_SET_VOICE_TAR_VOLC, 0xFFFFFFFF);
	vp_method(NV1BA0_PIO_SET_VOICE_LFO_ENV, 0);
	vp_method(NV1BA0_PIO_SET_VOICE_TAR_FCA, 0);
	vp_method(NV1BA0_PIO_SET_VOICE_TAR_FCB, 0);
	vp_method(NV1BA0_PIO_SET_VOICE_TAR_PITCH, 0);
	vp_method(NV1BA0_PIO_SET_VOICE_CFG_BUF_BASE, 0);
	vp_method(NV1BA0_PIO_SET_VOICE_CFG_BUF_LBO, 0);
	vp_method(NV1BA0_PIO_SET_VOICE_BUF_CBO, 0);
	vp_method(NV1BA0_PIO_SET_VOICE_CFG_BUF_EBO, ring_frames - 1);

	GP_REG(NV_PAPU_GPRST) = NV_PAPU_GPRST_RUN;
}

static void start_voice(void)
{
	APU_REG(NV_PAPU_SECTL) = NV_PAPU_SECTL_XCNTMODE_RUN;
	vp_method(NV1BA0_PIO_SET_ANTECEDENT_VOICE, NV1BA0_PIO_SET_ANTECEDENT_VOICE_LIST_2D_TOP);
	vp_method(NV1BA0_PIO_VOICE_ON, VOICE_HANDLE);
}

static unsigned long __stdcall fill_thread(void *parameter)
{
	(void)parameter;
	for (;;)
	{
		unsigned long cbo = voice_cbo() % ring_frames;
		unsigned long lead;

		if (started)
		{
			unsigned long chunk = last_cbo / CHUNK_FRAMES, now = cbo / CHUNK_FRAMES;

			consumed += (cbo - last_cbo + ring_frames) % ring_frames;
			last_cbo = cbo;
			/* the chunks the voice has finished go silent: a voice that runs past the writer (a thread late by more
			than the lead) plays a gap, not the ring's last lap over again */
			while (chunk != now)
			{
				memset(ring + chunk * CHUNK_FRAMES * 2, 0, CHUNK_FRAMES * 4);
				chunk = (chunk + 1) % (ring_frames / CHUNK_FRAMES);
			}
		}
		lead = (write_frame - cbo + ring_frames) % ring_frames;
		if (started && lead > overrun_lead)
		{
			/* the voice ran past the writer: stale frames went out; start
			again at the next chunk ahead of it */
			underruns++;
			write_frame = (cbo / CHUNK_FRAMES + 1) * CHUNK_FRAMES % ring_frames;
			lead = (write_frame - cbo + ring_frames) % ring_frames;
		}
		while (lead < target_lead)
		{
			unsigned long long start = __builtin_ia32_rdtsc();

			if (write_frame + CHUNK_FRAMES > ring_frames)
				write_frame = 0;
			fill_buffer(ring + write_frame * 2, CHUNK_FRAMES);
			mix_cycles += __builtin_ia32_rdtsc() - start;
			write_frame = (write_frame + CHUNK_FRAMES) % ring_frames;
			lead += CHUNK_FRAMES;
		}
		if (!started)
		{
			started = 1;
			last_cbo = 0;
			start_voice();
		}
		Sleep(FILL_INTERVAL_MS);
	}
	return 0;
}

int nx_apu_start(void (*fill)(short *samples, unsigned long frames), int small)
{
	char text[160];
	void *thread;

	if (memory)
		return 1;
	ring_frames = small ? 4096 : 8192;
	target_lead = small ? 2048 : 3072;
	overrun_lead = target_lead + 1024;
	voices_offset = ring_frames * 4;
	tables_offset = voices_offset + VOICES_BYTES;
	notifiers_offset = tables_offset + TABLES_BYTES;
	ssl_offset = notifiers_offset + NOTIFIERS_BYTES;
	scratch_offset = ssl_offset + SSL_BYTES;
	memory_bytes = scratch_offset + GP_SCRATCH_BYTES;
	memory = MmAllocateContiguousMemoryEx(memory_bytes, 0, 0x03FFFFFF, PAGE, PAGE_READWRITE | PAGE_NOCACHE);
	if (!memory)
	{
		nx_print("halo3-xbox: sound: no memory for the audio processor's voice\n");
		return 0;
	}
	memset(memory, 0, memory_bytes);
	memory_physical = (unsigned long)MmGetPhysicalAddress(memory);
	ring = (short *)memory;
	voice = (volatile unsigned long *)(memory + voices_offset + VOICE_HANDLE * NV_PAVS_SIZE);
	fill_buffer = fill;
	program_hardware();
	/* the fill runs the XAudio engine's frame, and with it the game's voice callbacks: the engine thread's work */
	thread = nx_create_thread(small ? 32 * 1024 : 64 * 1024, fill_thread, NULL, 0, NULL);
	if (!thread)
	{
		nx_print("halo3-xbox: sound: cannot start the audio processor's thread\n");
		return 0;
	}
	/* ahead of the game's threads: the voice waits for no one */
	SetThreadPriority(thread, THREAD_PRIORITY_ABOVE_NORMAL);
	snprintf(text, sizeof(text),
		"halo3-xbox: sound: the audio processor's voice %d, a ring of %lu frames ahead by %lu, %lu KB at physical %08lx\n",
		VOICE_HANDLE, ring_frames, target_lead, memory_bytes / 1024, memory_physical);
	nx_print(text);
	return 1;
}

void nx_apu_statistics(unsigned long *consumed_count, unsigned long *underrun_count, unsigned long long *cycles,
	unsigned long *bytes)
{
	*consumed_count = consumed;
	*underrun_count = underruns;
	*cycles = mix_cycles;
	*bytes = memory_bytes;
}
