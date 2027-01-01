/*
NX_STALL.C

The stall watch: when the game's main loop stops, for how long, and where
its threads were. The first such stall was found the long way round: 35 to
46 seconds every minute and a half in which the main thread waited for a
Live sign-in that could not succeed (port/sdk/online/live.c), seen by three
agents as three different things. This keeps the answer at hand.

The main loop reads the controllers at the top of every pass
(XInputGetState: xbox_runtime.c's port_input_hardware_state calls
xbox_stall_alive). The vertical blank thread, above the game's threads,
looks sixty times a second (nx_pace.c's xbox_pace_blank calls
xbox_stall_blank): when the last sign of life is HALO3_XBOX_STALL_MS old
(1000; 0 turns the watch off) it notes, with the processor held so nothing
moves, every thread of the game that has code of the executable on its
stack: its state, what it waits on (and the thread that owns it, for a
mutant or a critical section) and the first return addresses from where the
kernel saved it (halo3.map names them; stale ones are among them). The pass
that ends the stall counts it: as a stall in play, or apart when a map was
loaded in between (xbox_tags_log tells) or no game's pass had run yet (the
start-up), where the loop stops by design. A wait the code timed itself (a
file call, a Live sign-in: xbox_stall_note) is named as the cause.

Also here: file calls slower than 100 ms, logged with the file and the size
(xbox_win32.c's wrappers call xbox_stall_file), frames that took over the
limit while the main loop ran, and, with HALO3_XBOX_STALL_PHYSICS=1, Havok's
weld penetrations (the override of tu/hkinternal/hkAgent1nMachine.cpp), every
five seconds.

The memory report (BACK and both sticks: nx_kernel.c) ends with the counts:
a tester's photograph then says how often the game stopped, for how long,
what the last stop waited for and whether Live is on.
*/

#include <xboxkrnl/xboxkrnl.h>
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nx.h"

#define STACK_ADDRESSES 8
#define SNAPSHOT_THREADS 16
#define LOGGED_STALLS 12        /* stalls whose every thread is logged; later ones get the main thread's line */
#define FILE_SLOW_US 100000ULL
#define NOTE_US 100000ULL
#define FILE_NAMES 24
#define FILE_NAME_LENGTH 44

/* KTHREAD.State */
#define THREAD_READY 1
#define THREAD_RUNNING 2
#define THREAD_STANDBY 3
#define THREAD_WAITING 5

struct thread_note
{
	PKTHREAD thread;
	unsigned long start;        /* its start routine */
	unsigned long object;       /* what it waits on (the first of them), or 0 */
	unsigned long owner;        /* the thread that owns that mutant or critical section, or 0 */
	unsigned long stack[STACK_ADDRESSES];
	int count;
	unsigned char state, reason, object_type;
	signed char priority;
};

static unsigned long code_low, code_high;
static PKTHREAD main_thread, render_thread;
static long threshold_us = -1, physics_on = -1;

static long setting_number(const char *name, long fallback)
{
	const char *text = port_xbox_getenv(name);

	return text && *text ? strtol(text, NULL, 10) : fallback;
}

/* the stall's length in microseconds; 0: the watch is off */
static long threshold(void)
{
	if (threshold_us < 0)
	{
		const long ms = setting_number("HALO3_XBOX_STALL_MS", 1000);

		threshold_us = ms > 0 ? (ms > 600000 ? 600000 : ms) * 1000L : 0;
	}
	return threshold_us;
}

/* at start-up, on the main thread (nx_crash.c): the executable's code, to know its addresses on a stack */
void xbox_stall_start(unsigned long low, unsigned long high)
{
	code_low = low;
	code_high = high;
	main_thread = KeGetCurrentThread();
}

/* ---------- where a thread is */

/* the addresses of the executable's code on a thread's stack, from where the kernel saved it: the return addresses
of what it is in, innermost first (with some stale ones among them) */
static int scan_stack(PKTHREAD thread, unsigned long *out, int maximum)
{
	const unsigned long *cursor = (const unsigned long *)thread->KernelStack;
	const unsigned long *top = (const unsigned long *)thread->StackBase;
	unsigned long previous = 0;
	int found = 0;

	if (!code_high || (unsigned long)cursor < (unsigned long)thread->StackLimit || cursor >= top)
		return 0;
	for (; cursor < top && found < maximum; cursor++)
	{
		const unsigned long value = *cursor;

		if (value >= code_low && value < code_high && value != previous)
			out[found++] = previous = value;
	}
	return found;
}

/* with the processor held: the thread's state, what it waits on and its stack */
static void note_thread(PKTHREAD thread, struct thread_note *note)
{
	memset(note, 0, sizeof(*note));
	note->thread = thread;
	note->start = (unsigned long)((PETHREAD)thread)->StartAddress;
	note->state = thread->State;
	note->reason = thread->WaitReason;
	note->priority = thread->Priority;
	note->object_type = 0xff;
	note->count = scan_stack(thread, note->stack, STACK_ADDRESSES);
	if (thread->State == THREAD_WAITING && thread->WaitBlockList)
	{
		/* KWAIT_BLOCK: the list's links, the thread, then the object; an object starts with its type */
		const unsigned long object = ((const unsigned long *)thread->WaitBlockList)[3];

		if (object >= 0x80000000UL)
		{
			note->object = object;
			note->object_type = *(const unsigned char *)object;
			/* a mutant's owner, and a critical section's (an event, then the lock and recursion counts, then the
			owner), both 24 bytes in; read only when that is on the object's own page, and believed only when it
			is one of the game's threads (snapshot_take) */
			if ((note->object_type == 1 || note->object_type == 2) && (object & 0xfffUL) <= 0x1000UL - 28UL)
				note->owner = ((const unsigned long *)object)[6];
		}
	}
}

static const char *object_name(unsigned char type)
{
	switch (type)
	{
	case 0: return "an event";
	case 1: return "an event or a critical section";
	case 2: return "a mutant";
	case 5: return "a semaphore";
	case 6: return "a thread";
	case 8: case 9: return "a timer (asleep)";
	default: return "an object";
	}
}

static const char *thread_name(const struct thread_note *note)
{
	return note->thread == main_thread ? "the main" : note->thread == render_thread ? "the render" : "a";
}

static void note_text(const struct thread_note *note, char *text, unsigned long size)
{
	int index;

	snprintf(text, size, "%s thread %08lx (start %08lx, priority %d) ", thread_name(note), (unsigned long)note->thread,
		note->start, (int)note->priority);
	if (note->state == THREAD_WAITING)
	{
		snprintf(text + strlen(text), size - strlen(text), "waits on %s %08lx", object_name(note->object_type),
			note->object);
		if (note->owner)
			snprintf(text + strlen(text), size - strlen(text), " owned by thread %08lx", note->owner);
	}
	else
		snprintf(text + strlen(text), size - strlen(text), "%s",
			note->state == THREAD_READY || note->state == THREAD_STANDBY ? "is ready to run" : "runs");
	snprintf(text + strlen(text), size - strlen(text), "; on its stack:");
	for (index = 0; index < note->count; index++)
		snprintf(text + strlen(text), size - strlen(text), " %08lx", note->stack[index]);
}

/* every thread of the game's process but this one that has the executable's code on its stack (and the main and
render threads whatever theirs hold), noted with the processor held: none of them moves meanwhile */
static struct thread_note snapshot[SNAPSHOT_THREADS];
static int snapshot_count;

static void snapshot_take(void)
{
	PKTHREAD self = KeGetCurrentThread();
	PKPROCESS process = self->ApcState.Process;
	PLIST_ENTRY head = &process->ThreadListHead, entry;
	PKTHREAD all[64];
	int count = 0, walked = 0, index, other;
	KIRQL irql = KeRaiseIrqlToDpcLevel();

	for (entry = head->Flink; entry && entry != head && walked < 64; entry = entry->Flink)
	{
		PKTHREAD thread = CONTAINING_RECORD(entry, KTHREAD, ThreadListEntry);

		all[walked++] = thread;
		if (thread == self || count >= SNAPSHOT_THREADS)
			continue;
		if (thread->State != THREAD_READY && thread->State != THREAD_STANDBY && thread->State != THREAD_WAITING)
			continue;
		note_thread(thread, &snapshot[count]);
		if (snapshot[count].count || thread == main_thread || thread == render_thread)
			count++;
	}
	/* an owner that is not a thread of the game's was no owner (the object was a plain event) */
	for (index = 0; index < count; index++)
	{
		for (other = 0; other < walked && (unsigned long)all[other] != snapshot[index].owner; other++)
			;
		if (other == walked)
			snapshot[index].owner = 0;
	}
	KfLowerIrql(irql);
	snapshot_count = count;
}

static const struct thread_note *snapshot_find(PKTHREAD thread)
{
	int index;

	for (index = 0; index < snapshot_count; index++)
		if (snapshot[index].thread == thread)
			return &snapshot[index];
	return NULL;
}

/* ---------- the main loop's stalls */

static volatile unsigned long long alive_last;     /* nx_microseconds at the main loop's last sign of life */
static volatile int loading;                       /* a map's tags were read since then */
static volatile int open_captured;                 /* the stall under way: 0 not noted, 1 noted, 2 noted again */
static struct thread_note open_main;
static long game_tick;

/* a wait the code timed itself on the main thread: the last one of NOTE_US or more */
static const char *note_what;
static unsigned long long note_started, note_ended;

static unsigned long stalls, stall_longest_ms, stall_total_ms, stall_last_ms;
static unsigned long load_stops, load_longest_ms;  /* the same during a level's load or the start-up: counted apart */
static volatile int played;                        /* a game's pass has run (the main menu's is one) */
static unsigned long long stall_last_at;
static struct thread_note stall_last_main;
static int stall_last_noted;
static char stall_last_cause[72];

/* frames */
static volatile unsigned long long frame_last;
static volatile int frame_captured;
static unsigned long frame_stalls, frame_longest_ms;

static void physics_line(unsigned long long now);
static void file_line(unsigned long long now);

/* a map's tags are being read (xbox_tags_log): the pass that does it is a load, not a stall */
void xbox_stall_load(void)
{
	loading = 1;
}

/* each pass of a game that measures its time (nx_pace.c's xbox_pace_frame; the main menu is a game too) */
void xbox_stall_game_time(long game_time)
{
	game_tick = game_time;
	if (!played)
		nx_clock_played();
	played = 1;
}

/* called by the thread that waited, after a wait it timed */
void xbox_stall_note(const char *what, unsigned long long started)
{
	const unsigned long long now = nx_microseconds();

	if (KeGetCurrentThread() != main_thread || now - started < NOTE_US)
		return;
	note_what = what;
	note_started = started;
	note_ended = now;
}

static void stall_close(unsigned long long now)
{
	const unsigned long long began = alive_last;
	const unsigned long ms = (unsigned long)((now - began) / 1000ULL);
	char text[420];

	if (loading || !played || game_tick < 2)
	{
		/* a level's load and its first pass after it, or the start-up before the first pass of any game: the loop
		stops for those by design */
		load_stops++;
		if (ms > load_longest_ms)
			load_longest_ms = ms;
		snprintf(text, sizeof(text), "halo3-xbox: stall: %lu ms between two passes of the main loop held %s: counted apart "
			"(%lu such so far)\n", ms, loading ? "a map's load" : played ? "a level's first pass" : "the start-up",
			load_stops);
		nx_log_quiet(text);
		return;
	}
	stalls++;
	stall_total_ms += ms;
	if (ms > stall_longest_ms)
		stall_longest_ms = ms;
	stall_last_ms = ms;
	stall_last_at = now;
	stall_last_noted = open_captured != 0;
	if (stall_last_noted)
		stall_last_main = open_main;
	if (note_what && note_ended > began)
		snprintf(stall_last_cause, sizeof(stall_last_cause), "%s of %lu ms", note_what,
			(unsigned long)((note_ended - note_started) / 1000ULL));
	else if (stall_last_noted)
		snprintf(stall_last_cause, sizeof(stall_last_cause), "the main thread %s",
			stall_last_main.state == THREAD_WAITING ? "waited" : "ran");
	else
		strcpy(stall_last_cause, "not noted");
	snprintf(text, sizeof(text), "halo3-xbox: stall: the main loop stopped for %lu ms (%s; game tick %ld): %lu stalls over "
		"%ld ms so far, the longest %lu ms, %lu ms in all\n", ms, stall_last_cause, game_tick, stalls,
		threshold_us / 1000L, stall_longest_ms, stall_total_ms);
	nx_log_quiet(text);
}

/* the main loop's sign of life: each time it reads the controllers (every pass) */
void xbox_stall_alive(void)
{
	unsigned long long now;
	long limit;

	if (!main_thread || KeGetCurrentThread() != main_thread)
		return;
	limit = threshold();
	if (limit <= 0)
		return;
	now = nx_microseconds();
	if (alive_last && now - alive_last >= (unsigned long long)limit)
		stall_close(now);
	/* (after a stop the render thread has its own time to draw a frame before one counts as late) */
	if (alive_last && now - alive_last >= (unsigned long long)limit / 2ULL)
		frame_last = now;
	alive_last = now;
	loading = 0;
	open_captured = 0;
	physics_line(now);
	file_line(now);
}

/* notes the threads of a stall under way and logs them */
static void stall_capture(unsigned long long now, int again)
{
	const struct thread_note *found;
	char text[420], line[320];
	int index;

	snapshot_take();
	found = snapshot_find(main_thread);
	if (found)
		open_main = *found;
	else
		memset(&open_main, 0, sizeof(open_main));
	snprintf(text, sizeof(text), "halo3-xbox: stall: no pass of the main loop for %lu ms%s (game tick %ld)\n",
		(unsigned long)((now - alive_last) / 1000ULL), again ? " still" : "", game_tick);
	nx_log_quiet(text);
	for (index = 0; index < snapshot_count; index++)
	{
		if (stalls >= LOGGED_STALLS && snapshot[index].thread != main_thread)
			continue;
		note_text(&snapshot[index], line, sizeof(line));
		snprintf(text, sizeof(text), "halo3-xbox: stall:   %s\n", line);
		nx_log_quiet(text);
	}
}

/* each frame the render thread finishes (nx_pace.c's xbox_pace_render_frame) */
void xbox_stall_frame(void)
{
	const unsigned long long now = nx_microseconds();

	if (!render_thread)
		render_thread = KeGetCurrentThread();
	if (frame_captured && frame_last)
	{
		const unsigned long ms = (unsigned long)((now - frame_last) / 1000ULL);

		if (ms > frame_longest_ms)
			frame_longest_ms = ms;
	}
	frame_last = now;
	frame_captured = 0;
}

/* each vertical blank, on the blank thread (nx_pace.c's xbox_pace_blank) */
void xbox_stall_blank(void)
{
	const long limit = threshold();
	unsigned long long now, quiet;

	if (limit <= 0 || !main_thread || !alive_last)
		return;
	now = nx_microseconds();
	quiet = now - alive_last;
	if (!loading && !open_captured && quiet >= (unsigned long long)limit)
	{
		stall_capture(now, 0);
		open_captured = 1;
	}
	else if (!loading && open_captured == 1 && quiet >= 10ULL * (unsigned long long)limit)
	{
		stall_capture(now, 1);
		open_captured = 2;
	}
	/* a frame that takes the limit or more while the main loop goes on */
	if (render_thread && frame_last && !frame_captured && quiet < (unsigned long long)limit / 2ULL &&
		now - frame_last >= (unsigned long long)limit)
	{
		frame_captured = 1;
		frame_stalls++;
		if (frame_stalls <= LOGGED_STALLS)
		{
			struct thread_note note;
			char text[420], line[320];
			KIRQL irql = KeRaiseIrqlToDpcLevel();

			note_thread(render_thread, &note);
			note.owner = 0;
			KfLowerIrql(irql);
			note_text(&note, line, sizeof(line));
			snprintf(text, sizeof(text), "halo3-xbox: stall: no frame for %lu ms while the main loop runs: %s\n",
				(unsigned long)((now - frame_last) / 1000ULL), line);
			nx_log_quiet(text);
		}
	}
}

/* ---------- slow file calls */

static struct
{
	void *handle;
	char name[FILE_NAME_LENGTH];
} file_names[FILE_NAMES];
static unsigned long file_next, file_slow, file_longest_ms;
static char file_longest_text[96];

/* a file was opened (xbox_win32.c's port_xbox_CreateFileA): its name's end, for the lines below */
void xbox_stall_file_opened(void *handle, const char *name)
{
	unsigned long slot, length;
	int index;

	if (threshold() <= 0 || !handle || handle == INVALID_HANDLE_VALUE || !name)
		return;
	/* (the kernel gives a closed file's handle to the next one opened: the older name goes) */
	for (index = 0; index < FILE_NAMES; index++)
		if (file_names[index].handle == handle)
			file_names[index].handle = NULL;
	slot = __sync_fetch_and_add(&file_next, 1) % FILE_NAMES;
	length = strlen(name);
	file_names[slot].handle = NULL;
	strncpy(file_names[slot].name, length >= FILE_NAME_LENGTH ? name + length - (FILE_NAME_LENGTH - 1) : name,
		FILE_NAME_LENGTH - 1);
	file_names[slot].name[FILE_NAME_LENGTH - 1] = 0;
	file_names[slot].handle = handle;
}

static const char *file_name_of(void *handle)
{
	int index;

	for (index = 0; index < FILE_NAMES; index++)
		if (file_names[index].handle == handle)
			return file_names[index].name;
	return "a file opened long ago or not by CreateFileA";
}

/* every read and write (xbox_win32.c's transfer), and every half minute a line of them: what the game reads and
writes while it plays, by whichever thread */
static unsigned long file_reads, file_read_bytes, file_writes, file_written_bytes, file_flushes;
static void *file_last_written;
static unsigned long long file_window;

void xbox_stall_file_count(void *handle, unsigned long bytes, int write)
{
	if (write)
	{
		__sync_fetch_and_add(&file_writes, 1);
		__sync_fetch_and_add(&file_written_bytes, bytes);
		file_last_written = handle;
	}
	else
	{
		__sync_fetch_and_add(&file_reads, 1);
		__sync_fetch_and_add(&file_read_bytes, bytes);
	}
}

static void file_line(unsigned long long now)
{
	char text[260];

	if (!file_window)
		file_window = now;
	if (now - file_window < 30000000ULL)
		return;
	if (file_reads || file_writes || file_flushes)
	{
		snprintf(text, sizeof(text), "halo3-xbox: file: in %lu s: %lu reads (%lu KB), %lu writes (%lu KB%s%s), %lu flushes; "
			"game tick %ld\n", (unsigned long)((now - file_window) / 1000000ULL), file_reads, file_read_bytes / 1024UL,
			file_writes, file_written_bytes / 1024UL, file_writes ? "; the last to " : "",
			file_writes ? file_name_of(file_last_written) : "", file_flushes, game_tick);
		nx_log_quiet(text);
	}
	file_reads = file_read_bytes = file_writes = file_written_bytes = file_flushes = 0;
	file_window = now;
}

/* after a file call (a read, a write, a flush) that was done when it returned */
void xbox_stall_file(const char *call, void *handle, unsigned long bytes, unsigned long long started)
{
	unsigned long long now;
	unsigned long ms, count;
	char text[260];
	PKTHREAD self;

	if (call[0] == 'F')
		__sync_fetch_and_add(&file_flushes, 1);
	if (threshold() <= 0)
		return;
	now = nx_microseconds();
	if (now - started < FILE_SLOW_US)
		return;
	ms = (unsigned long)((now - started) / 1000ULL);
	count = __sync_add_and_fetch(&file_slow, 1);
	if (ms > file_longest_ms)
	{
		file_longest_ms = ms;
		snprintf(file_longest_text, sizeof(file_longest_text), "%s of %lu bytes, %s", call, bytes, file_name_of(handle));
	}
	self = KeGetCurrentThread();
	if (count <= 80 || ms >= 1000)
	{
		snprintf(text, sizeof(text), "halo3-xbox: file: %s of %lu bytes (%s) took %lu ms on %s thread%s\n", call, bytes,
			file_name_of(handle), ms, self == main_thread ? "the main" : self == render_thread ? "the render" : "another",
			count == 80 ? " (the 80th: from here on only those of a second or more)" : "");
		nx_log_quiet(text);
	}
	xbox_stall_note(call, started);
}

/* ---------- Havok's weld penetrations (HALO3_XBOX_STALL_PHYSICS=1) */

static unsigned long physics_calls, physics_longest_us;
static unsigned long long physics_us, physics_window;
static long physics_at[3];

/* before one: the time, or 0 when they are not measured */
unsigned long long xbox_stall_physics_begin(void)
{
	if (physics_on < 0)
		physics_on = setting_number("HALO3_XBOX_STALL_PHYSICS", 0);
	return physics_on > 0 ? nx_microseconds() : 0;
}

/* after it: the penetrating body's place in hundredths of a world unit */
void xbox_stall_physics_end(unsigned long long started, long x, long y, long z)
{
	const unsigned long us = (unsigned long)(nx_microseconds() - started);

	physics_calls++;
	physics_us += us;
	if (us > physics_longest_us)
	{
		physics_longest_us = us;
		physics_at[0] = x;
		physics_at[1] = y;
		physics_at[2] = z;
	}
}

static void physics_line(unsigned long long now)
{
	char text[260];

	if (physics_on <= 0)
		return;
	if (!physics_window)
		physics_window = now;
	if (now - physics_window < 5000000ULL)
		return;
	if (physics_calls)
	{
		snprintf(text, sizeof(text), "halo3-xbox: physics: %lu weld penetrations in %lu ms took %lu ms (the longest %lu us, "
			"of the body at (%ld, %ld, %ld) hundredths of a world unit); game tick %ld\n", physics_calls,
			(unsigned long)((now - physics_window) / 1000ULL), (unsigned long)(physics_us / 1000ULL), physics_longest_us,
			physics_at[0], physics_at[1], physics_at[2], game_tick);
		nx_log_quiet(text);
	}
	physics_calls = physics_longest_us = 0;
	physics_us = 0;
	physics_window = now;
}

/* ---------- the memory report's lines (nx_kernel.c's xbox_show_memory_report) */

void xbox_stall_report(void)
{
	const char *server = port_xbox_getenv("HALO3_LIVE_SERVER");
	unsigned long handshakes[2], handshake_ms[2];
	char text[420];
	int index;

	if (threshold() <= 0)
		nx_print("halo3-xbox: STALLS: the watch is off (HALO3_XBOX_STALL_MS=0)\n");
	else
	{
		snprintf(text, sizeof(text), "halo3-xbox: STALLS of the main loop over %ld ms: %lu IN PLAY (the longest %lu ms, "
			"%lu ms in all); %lu during loads and the start-up (the longest %lu ms)\n", threshold_us / 1000L, stalls,
			stall_longest_ms, stall_total_ms, load_stops, load_longest_ms);
		nx_print(text);
		if (stalls)
		{
			snprintf(text, sizeof(text), "halo3-xbox:   the last: %lu ms, %lu s ago: %s; stack:", stall_last_ms,
				(unsigned long)((nx_microseconds() - stall_last_at) / 1000000ULL), stall_last_cause);
			for (index = 0; stall_last_noted && index < stall_last_main.count; index++)
				snprintf(text + strlen(text), sizeof(text) - strlen(text), " %08lx", stall_last_main.stack[index]);
			strcat(text, "\n");
			nx_print(text);
		}
		snprintf(text, sizeof(text), "halo3-xbox:   frames over %ld ms while the loop ran: %lu (the longest %lu ms); file "
			"calls over 100 ms: %lu", threshold_us / 1000L, frame_stalls, frame_longest_ms, file_slow);
		if (file_slow)
			snprintf(text + strlen(text), sizeof(text) - strlen(text), " (the longest %lu ms: %s)", file_longest_ms,
				file_longest_text);
		strcat(text, "\n");
		nx_print(text);
	}
	nx_tls_handshakes(handshakes, handshake_ms);
	if (server && *server)
	{
		/* the server without its scheme: what the settings file or halo3.ini put there */
		const char *host = strstr(server, "://");

		snprintf(text, sizeof(text), "halo3-xbox:   Xbox Live is ON, server %.60s; HTTPS handshakes: %lu whole (%lu ms of "
			"the processor each), %lu resumed (%lu ms); its threads raised %lu times\n", host ? host + 3 : server,
			handshakes[0], handshakes[0] ? handshake_ms[0] / handshakes[0] : 0, handshakes[1],
			handshakes[1] ? handshake_ms[1] / handshakes[1] : 0, nx_live_raises());
	}
	else
		snprintf(text, sizeof(text), "halo3-xbox:   Xbox Live is off (HALO3_LIVE_SERVER is empty)\n");
	nx_print(text);
}
