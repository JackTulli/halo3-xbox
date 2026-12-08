/*
NX_LIVE.C

Xbox Live's host side on the console: the TCP, name lookup, lock, thread,
sleep and file services upstream's client of the Live server
(port/sdk/online/live.c: HTTP/1.1 and JSON to slopboxlive.com or a server of
one's own) asks of its host (live_host.h), over nxdk's lwIP and the kernel,
as live_linux.c gives them over POSIX and live_windows.c over Winsock. The
lock and the condition are nx_lan.c's monitor 1.

HTTPS (live_host_tls_*) is nx_tls.c's.

live.c is off unless HALO3_LIVE_SERVER names a server (halo3.ini, or the
disc's halo3-xbox.txt); then it signs in the console's profiles there, as
the PC port's builds do.
*/

#include <xboxkrnl/xboxkrnl.h>
#include <windows.h>
#include <lwip/sockets.h>

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "nx.h"
#include "posix.h"
#include "../../sdk/online/live_host.h"
#include "../../sdk/online/lan_host.h"

#define LIVE_MONITOR 1

int live_host_startup(void)
{
	/* the network library came up (nx_lan.c) */
	return nx_network_present() ? 0 : -1;
}

/* a dotted quad, or a name through lwIP's DNS (the servers DHCP gave) */
int live_host_resolve(const char *host, unsigned int *ipv4_out)
{
	posix_ulong address = posix_resolve_ipv4(host);

	if (address == 0)
		return -1;
	*ipv4_out = lwip_ntohl(address);
	return 0;
}

/* lwIP's "would block" is its own number in nxdk's C library (EWOULDBLOCK
140, EAGAIN 11): both mean it */
static int would_block(int error)
{
	return error == EWOULDBLOCK || error == EAGAIN;
}

int live_host_tcp_set_nonblocking(live_host_socket sock, int nonblocking)
{
	int flags = lwip_fcntl((int)sock, F_GETFL, 0);

	if (flags < 0)
		return LIVE_HOST_FAILED;
	flags = nonblocking ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK);
	return lwip_fcntl((int)sock, F_SETFL, flags) < 0 ? LIVE_HOST_FAILED : LIVE_HOST_OK;
}

int live_host_tcp_open(int nonblocking, live_host_socket *sock_out)
{
	int s, on = 1;

	*sock_out = LIVE_HOST_NO_SOCKET;
	s = lwip_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (s < 0)
		return LIVE_HOST_FAILED;
	lwip_setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
	if (nonblocking && live_host_tcp_set_nonblocking(s, 1) != LIVE_HOST_OK)
	{
		lwip_close(s);
		return LIVE_HOST_FAILED;
	}
	*sock_out = s;
	return LIVE_HOST_OK;
}

int live_host_tcp_connect(live_host_socket sock, unsigned int ipv4, unsigned short port)
{
	struct sockaddr_in address;

	memset(&address, 0, sizeof(address));
	address.sin_len = sizeof(address);
	address.sin_family = AF_INET;
	address.sin_port = lwip_htons(port);
	address.sin_addr.s_addr = lwip_htonl(ipv4);
	if (lwip_connect((int)sock, (const struct sockaddr *)&address, sizeof(address)) == 0)
		return LIVE_HOST_OK;
	if (errno == EINPROGRESS || errno == EALREADY || would_block(errno))
		return LIVE_HOST_IN_PROGRESS;
	return LIVE_HOST_FAILED;
}

int live_host_tcp_send(live_host_socket sock, const void *data, int size)
{
	int sent = lwip_send((int)sock, data, (size_t)size, 0);

	if (sent >= 0)
		return sent;
	return would_block(errno) ? LIVE_HOST_WOULD_BLOCK : LIVE_HOST_FAILED;
}

int live_host_tcp_recv(live_host_socket sock, void *buffer, int size)
{
	int received = lwip_recv((int)sock, buffer, (size_t)size, 0);

	if (received >= 0)
		return received;
	return would_block(errno) ? LIVE_HOST_WOULD_BLOCK : LIVE_HOST_FAILED;
}

/* select on one socket: which of read and write are ready (and whether it
has an error) within timeout_ms (0: now) */
static int select_one(int s, int *readable, int *writable, int *failed, unsigned int timeout_ms)
{
	fd_set read_set, write_set, error_set;
	struct timeval timeout;
	int ready;

	FD_ZERO(&read_set);
	FD_ZERO(&write_set);
	FD_ZERO(&error_set);
	if (readable)
		FD_SET(s, &read_set);
	if (writable)
		FD_SET(s, &write_set);
	FD_SET(s, &error_set);
	timeout.tv_sec = (long)(timeout_ms / 1000);
	timeout.tv_usec = (long)(timeout_ms % 1000) * 1000;
	ready = lwip_select(s + 1, readable ? &read_set : NULL, writable ? &write_set : NULL, &error_set,
		timeout_ms == LIVE_HOST_FOREVER ? NULL : &timeout);
	if (ready < 0)
		return -1;
	if (readable)
		*readable = FD_ISSET(s, &read_set) != 0;
	if (writable)
		*writable = FD_ISSET(s, &write_set) != 0;
	if (failed)
		*failed = FD_ISSET(s, &error_set) != 0;
	return ready;
}

static int socket_error(int s)
{
	int error = 0;
	socklen_t length = sizeof(error);

	if (lwip_getsockopt(s, SOL_SOCKET, SO_ERROR, &error, &length) != 0)
		return 1;
	return error;
}

int live_host_tcp_poll(live_host_socket sock, int *readable, int *writable, int *error)
{
	int r = 0, w = 0, e = 0;

	if (select_one((int)sock, &r, &w, &e, 0) < 0)
		return LIVE_HOST_FAILED;
	if (readable)
		*readable = r || e;
	if (writable)
		*writable = w;
	if (error)
		*error = e || socket_error((int)sock) != 0;
	return LIVE_HOST_OK;
}

int live_host_tcp_wait_connect(live_host_socket sock, unsigned int timeout_ms)
{
	int writable = 0, failed = 0;

	if (select_one((int)sock, NULL, &writable, &failed, timeout_ms) <= 0 || !writable)
		return LIVE_HOST_FAILED;
	return socket_error((int)sock) == 0 ? LIVE_HOST_OK : LIVE_HOST_FAILED;
}

int live_host_tcp_wait_readable(live_host_socket sock, unsigned int timeout_ms)
{
	int readable = 0, failed = 0;
	int ready = select_one((int)sock, &readable, NULL, &failed, timeout_ms);

	if (ready < 0)
		return LIVE_HOST_FAILED;
	return readable || failed ? 1 : 0;
}

/* FIONREAD needs LWIP_SO_RCVBUF, which nxdk's lwIP is built without: what a
look at the next segment holds (at least 1 when anything has come, 0 when
nothing has) */
int live_host_tcp_pending(live_host_socket sock, unsigned int *bytes_out)
{
	char look[1460];
	int available = 0;
	int count;

	if (lwip_ioctl((int)sock, FIONREAD, &available) == 0)
	{
		*bytes_out = available > 0 ? (unsigned int)available : 0;
		return LIVE_HOST_OK;
	}
	count = lwip_recv((int)sock, look, sizeof(look), MSG_PEEK | MSG_DONTWAIT);
	if (count < 0 && !would_block(errno))
		return LIVE_HOST_FAILED;
	*bytes_out = count > 0 ? (unsigned int)count : 0;
	return LIVE_HOST_OK;
}

int live_host_tcp_shutdown(live_host_socket sock, int how)
{
	return lwip_shutdown((int)sock, how) == 0 ? LIVE_HOST_OK : LIVE_HOST_FAILED;
}

void live_host_tcp_close(live_host_socket sock)
{
	if (sock != LIVE_HOST_NO_SOCKET)
		lwip_close((int)sock);
}

/* ---------- lock, condition, threads */

void live_host_lock(void)
{
	nx_monitor_enter(LIVE_MONITOR);
}

void live_host_unlock(void)
{
	nx_monitor_leave(LIVE_MONITOR);
}

void live_host_wait(unsigned int timeout_ms)
{
	nx_monitor_wait(LIVE_MONITOR, timeout_ms);
}

void live_host_wake_all(void)
{
	nx_monitor_wake_all(LIVE_MONITOR);
}

/* the worker and the heartbeat: detached, 32 KB of stack each (live.c's
largest frames hold a 4 KB response and 1 KB of request head) */
struct live_thread
{
	void (*entry)(void *);
	void *argument;
	int number;
};

/* HALO3_XBOX_LIVE_LEAN (xbox_runtime.c): Live's economies for one processor; 0 is upstream's way */
static int live_lean(void)
{
	const char *text = port_xbox_getenv("HALO3_XBOX_LIVE_LEAN");

	return !(text && text[0] == '0');
}

/* Live's threads that run below the main thread, for the blank thread's look at them (nx_live_blank) */
#define LIVE_THREADS 4
#define LIVE_STARVED_US 250000ULL
#define LIVE_THREAD_WAITING 5   /* KTHREAD.State */

static struct
{
	PKTHREAD volatile thread;
	unsigned long long ready_since;   /* nx_microseconds when it was last seen to have run, or to be newly ready */
	unsigned long time;               /* its processor time then */
	int raised;
} live_low[LIVE_THREADS];
static unsigned long live_raises;

static void live_thread_main(void *parameter)
{
	struct live_thread start = *(struct live_thread *)parameter;
	PKTHREAD self = KeGetCurrentThread();
	char name[16];
	int slot = LIVE_THREADS;

	free(parameter);
	snprintf(name, sizeof(name), "LIVE_%d", start.number);
	nx_profile_register(name);
	/* The console has one processor, and a whole TLS handshake is a second or so of it: Live's threads run level
	with the render thread when that runs below the main thread (nx_pace.c), so what they compute comes out of the
	frames and the idle time first, not out of the simulation. Not lower: the render thread is always ready, and
	nothing below it would ever run. Even so they can go without: the render thread is put level with the main
	thread whenever a frame takes too long, and a game that cannot keep its pace leaves the main thread always
	ready. nx_live_blank sees to that. */
	if (live_lean() && xbox_pace_render_below())
	{
		KeSetBasePriorityThread(self, -1);
		for (slot = 0; slot < LIVE_THREADS; slot++)
			if (__sync_bool_compare_and_swap(&live_low[slot].thread, NULL, self))
				break;
	}
	start.entry(start.argument);
	if (slot < LIVE_THREADS)
		live_low[slot].thread = NULL;
}

/* Each vertical blank, on the blank thread (nx_pace.c's xbox_pace_blank), which runs above every thread here: a Live
thread that has been ready for LIVE_STARVED_US without the processor is put level with the main thread, as the render
thread is when it finishes no frame (the same quarter second), and back below it at its next wait. So a heartbeat or
a sign-in is at worst a quarter second late and then shares the processor with the game, as upstream's did all the
time; it is never left to time out behind a game that uses the whole processor. */
void nx_live_blank(void)
{
	unsigned long long now = 0;
	int slot;

	for (slot = 0; slot < LIVE_THREADS; slot++)
	{
		PKTHREAD thread = live_low[slot].thread;

		if (!thread)
		{
			live_low[slot].ready_since = 0;
			live_low[slot].raised = 0;
			continue;
		}
		if (thread->State == LIVE_THREAD_WAITING)
		{
			if (live_low[slot].raised)
			{
				live_low[slot].raised = 0;
				KeSetBasePriorityThread(thread, -1);
			}
			live_low[slot].ready_since = 0;
			continue;
		}
		if (live_low[slot].raised)
			continue;
		if (!now)
			now = nx_microseconds();
		if (!live_low[slot].ready_since || thread->KernelTime != live_low[slot].time)
		{
			live_low[slot].ready_since = now;
			live_low[slot].time = thread->KernelTime;
		}
		else if (now - live_low[slot].ready_since >= LIVE_STARVED_US)
		{
			live_low[slot].raised = 1;
			live_raises++;
			KeSetBasePriorityThread(thread, 0);
		}
	}
}

/* how often a Live thread had to be raised (the memory report: nx_stall.c) */
unsigned long nx_live_raises(void)
{
	return live_raises;
}

int live_host_thread_start(void (*entry)(void *), void *argument)
{
	static int started;
	struct live_thread *start = malloc(sizeof(*start));
	void *thread;

	if (!start)
		return -1;
	start->entry = entry;
	start->argument = argument;
	start->number = ++started;
	thread = nx_online_thread(live_thread_main, start, 64 * 1024);
	if (!thread)
	{
		free(start);
		return -1;
	}
	NtClose(thread);
	return 0;
}

unsigned long live_host_thread_id(void)
{
	return (unsigned long)KeGetCurrentThread();
}

void live_host_sleep_ms(unsigned int ms)
{
	LARGE_INTEGER pause;

	pause.QuadPart = -10000LL * (LONGLONG)ms;
	KeDelayExecutionThread(UserMode, FALSE, &pause);
}

/* ---------- HALO3_XBOX_LIVE_PROBE=<http(s)://host[:port]/path>: one GET of that
URL, logged, for testing the console's DNS, TCP and TLS against a Live server
without signing in and without HALO3_LIVE_SERVER (which would sign the
console's profiles in): the title servers' list,
/xlive/v1/titles/4D5307E6/servers, needs no account. Started with system link
(nx_lan.c lan_host_startup). */

static char probe_url[200];
static const char *probe_path = "/";

static void probe_log(const char *what, int value)
{
	char text[240];

	snprintf(text, sizeof(text), "live probe: %s %d", what, value);
	lan_host_log(text);
}

static void probe_thread(void *unused)
{
	const char *server = probe_url;
	char host[128], request[512], response[1024], text[300];
	unsigned int address = 0, port, total = 0;
	unsigned long long started;
	live_host_socket sock;
	live_host_tls *tls = NULL;
	int https, length, n, status;
	const char *p;

	(void)unused;
	https = !strncmp(server, "https://", 8);
	p = server + (https ? 8 : !strncmp(server, "http://", 7) ? 7 : 0);
	for (length = 0; p[length] && p[length] != '/' && p[length] != ':' && length < (int)sizeof(host) - 1; length++)
		host[length] = p[length];
	host[length] = 0;
	port = p[length] == ':' ? (unsigned int)strtoul(p + length + 1, NULL, 10) : (https ? 443 : 80);
	probe_path = strchr(p, '/') ? strchr(p, '/') : "/";
	started = nx_microseconds();
	if (live_host_resolve(host, &address) != 0)
	{
		snprintf(text, sizeof(text), "live probe: cannot resolve %s", host);
		lan_host_log(text);
		return;
	}
	snprintf(text, sizeof(text), "live probe: %s is %u.%u.%u.%u, port %u, %s", host, address >> 24, (address >> 16) & 255,
		(address >> 8) & 255, address & 255, port, https ? "HTTPS" : "HTTP");
	lan_host_log(text);
	if (live_host_tcp_open(1, &sock) != LIVE_HOST_OK)
	{
		lan_host_log("live probe: no socket");
		return;
	}
	status = live_host_tcp_connect(sock, address, (unsigned short)port);
	if (status == LIVE_HOST_IN_PROGRESS)
		status = live_host_tcp_wait_connect(sock, 10000);
	if (status != LIVE_HOST_OK)
	{
		lan_host_log("live probe: the TCP connection failed");
		live_host_tcp_close(sock);
		return;
	}
	probe_log("connected (ms):", (int)((nx_microseconds() - started) / 1000));
	if (https)
	{
		const char *error = live_host_tls_connect(sock, host, NULL, 15000, &tls);

		if (error)
		{
			lan_host_log(error);
			live_host_tcp_close(sock);
			return;
		}
		probe_log("TLS handshake done (ms since the start):", (int)((nx_microseconds() - started) / 1000));
	}
	else
		live_host_tcp_set_nonblocking(sock, 0);
	length = snprintf(request, sizeof(request),
		"GET %s HTTP/1.1\r\nHost: %s\r\nX-Halo3-Protocol-Version: 1\r\nAccept: application/json\r\n"
		"Connection: close\r\n\r\n", probe_path, host);
	n = tls ? live_host_tls_send(tls, request, length) : live_host_tcp_send(sock, request, length);
	if (n != length)
		probe_log("the request did not go out whole:", n);
	for (;;)
	{
		if (!tls && live_host_tcp_wait_readable(sock, 10000) <= 0)
			break;
		n = tls ? live_host_tls_recv(tls, response + total, (int)(sizeof(response) - 1 - total))
			: live_host_tcp_recv(sock, response + total, (int)(sizeof(response) - 1 - total));
		if (n <= 0)
			break;
		total += (unsigned int)n;
		if (total >= sizeof(response) - 1)
			break;
	}
	response[total] = 0;
	probe_log("response bytes (first 1 KB):", (int)total);
	for (n = 0; n < (int)total; n++)
		if (response[n] == '\r' || response[n] == '\n')
			response[n] = ' ';
	snprintf(text, sizeof(text), "live probe: %.280s", response);
	lan_host_log(text);
	if (tls)
		live_host_tls_close(tls);
	live_host_tcp_close(sock);
}

void nx_live_probe_start(void)
{
	static volatile long started;
	const char *url = lan_host_getenv("HALO3_XBOX_LIVE_PROBE");
	void *thread;

	if (!url || !*url || !__sync_bool_compare_and_swap(&started, 0, 1))
		return;
	snprintf(probe_url, sizeof(probe_url), "%s", url);
	thread = nx_online_thread(probe_thread, NULL, 64 * 1024);
	if (thread)
		NtClose(thread);
}

/* ---------- the account files: live.c names them under HALO3_DATA ("T:" on
the console, so "T:/live_account.<profile>.<hash>.json") */

/* The console's file system (FATX) takes names of at most 42 characters, and
live.c names a profile's account "live_account.<profile>.<16 hex digits>.json"
(up to 55): a longer name is kept as "live_<16 hex digits of its FNV-1a
hash>.json", the same name every time. */
#define FATX_NAME_LIMIT 42

static int native_path(const char *path, char *out, unsigned long size)
{
	unsigned long length = strlen(path), i, name_start = 0;

	if (length == 0 || length + 5 > size)
		return 0;
	for (i = 0; i <= length; i++)
	{
		out[i] = path[i] == '/' ? '\\' : path[i];
		if (out[i] == '\\')
			name_start = i + 1;
	}
	if (length - name_start > FATX_NAME_LIMIT)
	{
		unsigned long long hash = 0xcbf29ce484222325ULL;

		for (i = name_start; i < length; i++)
			hash = (hash ^ (unsigned char)out[i]) * 0x100000001b3ULL;
		snprintf(out + name_start, size - name_start, "live_%08lx%08lx.json", (unsigned long)(hash >> 32),
			(unsigned long)hash);
	}
	return 1;
}

int live_host_read_file(const char *path, char *buffer, unsigned int capacity)
{
	char name[MAX_PATH];
	HANDLE file;
	DWORD got = 0;
	unsigned int total = 0;

	if (capacity == 0 || !native_path(path, name, sizeof(name)))
		return -1;
	file = CreateFileA(name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE)
		return -1;
	while (total + 1 < capacity && ReadFile(file, buffer + total, capacity - 1 - total, &got, NULL) && got > 0)
		total += got;
	buffer[total] = 0;
	CloseHandle(file);
	return (int)total;
}

/* <path>.tmp written and flushed, then moved over the file: a reset leaves
the old account or the new one */
int live_host_write_file(const char *path, const char *data, unsigned int size)
{
	char name[MAX_PATH], temporary[MAX_PATH];
	HANDLE file;
	DWORD wrote = 0;
	int ok;

	if (!native_path(path, name, sizeof(name) - 4))
		return -1;
	/* the temporary name: "<name less json>tmp" (a name that fits the file system still fits), else <name>.tmp */
	snprintf(temporary, sizeof(temporary), "%s", name);
	if (strlen(temporary) > 5 && !strcmp(temporary + strlen(temporary) - 5, ".json"))
		strcpy(temporary + strlen(temporary) - 4, "tmp");
	else
		strcat(temporary, ".tmp");
	file = CreateFileA(temporary, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	ok = file != INVALID_HANDLE_VALUE;
	if (ok)
	{
		ok = WriteFile(file, data, size, &wrote, NULL) && wrote == size && nx_flush_file(file);
		CloseHandle(file);
	}
	if (ok)
	{
		DeleteFileA(name);
		ok = MoveFileA(temporary, name);
	}
	if (!ok)
	{
		char text[MAX_PATH + 80];

		snprintf(text, sizeof(text), "live: the account file %s cannot be written (error %lu)", name,
			(unsigned long)GetLastError());
		lan_host_log(text);
		DeleteFileA(temporary);
		return -1;
	}
	return (int)size;
}

/* LIVE UI: an account file the SlopBox Live screen forgets (nx_liveui.c) */
int live_host_delete_file(const char *path)
{
	char name[MAX_PATH];

	if (!native_path(path, name, sizeof(name)))
		return -1;
	return DeleteFileA(name) ? 0 : -1;
}
