/*
NX_AUDIO.C

Sound output: the choice between the console's two paths, and the AC97 one
(after JackTulli/halo-ce-universal port/xbox/src/nx_audio.c).

nxdk's XAudio (hal/audio.h) feeds the AC97 controller's bus-master DMA
48 kHz 16-bit stereo PCM from a ring of buffers in memory; a thread of
its own fills them (the fill is xbox_sound.c's: one or more frames of the
XAudio engine) and queues them to the hardware, keeping three ahead (64 ms).
It learns what the hardware has played from the controller's current
descriptor index (the AC97 bus master's CIV register), not from nxdk's
callback: nxdk raises that only once both the analogue and the S/PDIF
channel completed a buffer, and the emulator does not run the S/PDIF one.

The emulator plays nothing this way at all: xemu's host sound comes from
the audio processor's voices, so it gets nx_apu.c's path, one looping
voice of the APU. HALO3_XBOX_AUDIO_PATH chooses ("ac97", "apu", or "auto",
which tells the emulator by its AC97 codec's identity: QEMU's SigmaTel
against the console's Analog Devices part; the CPU's signature is no help,
xemu presents the console's own). Memory: 16 KB of buffers.
*/

#include <hal/audio.h>
#include <xboxkrnl/xboxkrnl.h>
#include <windows.h>

#include <stdio.h>
#include <string.h>

#include "nx.h"

enum
{
	BUFFER_FRAMES = 1024,
	CHANNELS = 2,
	BUFFER_BYTES = BUFFER_FRAMES * CHANNELS * 2,
	BUFFERS = 4,
	QUEUE_DEPTH = 3,
	FILL_INTERVAL_MS = 8,
};

#define AC97_MMIO 0xFEC00000UL
#define AC97_PCM_OUT_CIV (*(volatile unsigned char *)(AC97_MMIO + 0x114))

static void (*fill_buffer)(short *samples, unsigned long frames);
static short *buffers;
static unsigned long fill_index, queued;
static unsigned char last_index;
static volatile unsigned long underruns, consumed;
static volatile unsigned long long mix_cycles;
static int apu_chosen;

/* nxdk's callback: unused (see above), and it must not touch the FPU */
static void consumed_callback(void *device, void *data)
{
	(void)device;
	(void)data;
}

static unsigned long __stdcall fill_thread(void *parameter)
{
	int started = 0;

	(void)parameter;
	for (;;)
	{
		if (started)
		{
			unsigned char index = AC97_PCM_OUT_CIV;
			unsigned long played = (unsigned char)(index - last_index) % 32;

			last_index = index;
			if (played > queued)
			{
				underruns += played - queued;
				played = queued;
			}
			consumed += played;
			queued -= played;
		}
		while (queued < QUEUE_DEPTH)
		{
			unsigned long long start = __builtin_ia32_rdtsc();

			fill_buffer(buffers + fill_index * BUFFER_FRAMES * CHANNELS, BUFFER_FRAMES);
			mix_cycles += __builtin_ia32_rdtsc() - start;
			/* the ring is write-combined: out to memory before the hardware reads it */
			__asm__ __volatile__("sfence" ::: "memory");
			XAudioProvideSamples((unsigned char *)(buffers + fill_index * BUFFER_FRAMES * CHANNELS), BUFFER_BYTES, 0);
			fill_index = (fill_index + 1) % BUFFERS;
			queued++;
		}
		if (!started)
		{
			started = 1;
			last_index = AC97_PCM_OUT_CIV;
			XAudioPlay();
		}
		Sleep(FILL_INTERVAL_MS);
	}
	return 0;
}

static int ac97_start(void (*fill)(short *samples, unsigned long frames), int small)
{
	HANDLE thread;

	if (buffers)
		return 1;
	/* read by physical address: contiguous; write-combined, since only written, in order */
	buffers = MmAllocateContiguousMemoryEx(BUFFER_BYTES * BUFFERS, 0, 0x03FFFFFF, 64, PAGE_READWRITE | PAGE_WRITECOMBINE);
	if (!buffers)
	{
		nx_print("halo3-xbox: sound: no memory for the AC97 buffers\n");
		return 0;
	}
	memset(buffers, 0, BUFFER_BYTES * BUFFERS);
	fill_buffer = fill;
	XAudioInit(16, CHANNELS, consumed_callback, NULL);
	/* the codec's master and PCM volumes: the AC97 reset state mutes both */
	*(volatile unsigned short *)(AC97_MMIO + 0x02) = 0x0000;
	*(volatile unsigned short *)(AC97_MMIO + 0x18) = 0x0808;
	/* (the fill runs the XAudio engine's frames and the game's voice callbacks; 32 KB on a console of 64 MB) */
	thread = nx_create_thread(small ? 32 * 1024 : 64 * 1024, fill_thread, NULL, 0, NULL);
	if (!thread)
	{
		nx_print("halo3-xbox: sound: cannot start the AC97 thread\n");
		return 0;
	}
	SetThreadPriority(thread, THREAD_PRIORITY_ABOVE_NORMAL);
	nx_print("halo3-xbox: sound: AC97, 48 kHz stereo, 4 buffers of 1024 frames (16 KB)\n");
	return 1;
}

/* the codec's identity: the console's is Analog Devices'; the emulator's AC97 (QEMU's) answers as a SigmaTel
STAC9700, 0x8384 0x7600 */
static int codec_is_the_emulators(unsigned long *identity)
{
	unsigned long id1 = *(volatile unsigned short *)(AC97_MMIO + 0x7C);
	unsigned long id2 = *(volatile unsigned short *)(AC97_MMIO + 0x7E);

	*identity = (id1 << 16) | id2;
	return id1 == 0x8384 && id2 == 0x7600;
}

int nx_audio_start(void (*fill)(short *samples, unsigned long frames), const char *path, int small)
{
	char text[160];
	unsigned long codec;
	int emulator = codec_is_the_emulators(&codec);
	int want_apu = emulator;

	if (path && strcmp(path, "ac97") == 0)
		want_apu = 0;
	else if (path && strcmp(path, "apu") == 0)
		want_apu = 1;
	snprintf(text, sizeof(text), "halo3-xbox: sound: codec %08lx (%s); path %s: the %s\n", codec,
		emulator ? "the emulator's" : "a console's", path && *path ? path : "auto",
		want_apu ? "audio processor's voice" : "AC97 DMA");
	nx_print(text);
	if (want_apu)
	{
		if (nx_apu_start(fill, small))
		{
			apu_chosen = 1;
			return 1;
		}
		nx_print("halo3-xbox: sound: the audio processor did not start; the AC97 path instead\n");
	}
	return ac97_start(fill, small);
}

/* frames (APU) or buffers (AC97) the hardware played, how often it ran out, the fill's cycles, the output's memory */
void nx_audio_statistics(unsigned long *consumed_count, unsigned long *underrun_count, unsigned long long *cycles,
	unsigned long *bytes)
{
	if (apu_chosen)
	{
		nx_apu_statistics(consumed_count, underrun_count, cycles, bytes);
		return;
	}
	*consumed_count = consumed * BUFFER_FRAMES;
	*underrun_count = underruns;
	*cycles = mix_cycles;
	*bytes = buffers ? BUFFER_BYTES * BUFFERS : 0;
}
