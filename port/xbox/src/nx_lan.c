/*
NX_LAN.C

System link's host side on the console: the services port/sdk/online/lan.c
asks of its host (lan_host.h), over nxdk's lwIP and the kernel, as
lan_linux.c gives them over POSIX and lan_windows.c over Winsock. lan.c
itself, the XNet of the System Link LAN and its wire format, is upstream's
and the same on every machine, so a console and the PC port's builds see
each other's games and join them.

Also the lock, condition and threads Xbox Live's client (live.c) uses
through nx_live.c: the nx_monitor_* functions below, one monitor each.

nxdk's own condition variables are not used: their waits take the timeout
as an absolute time (a positive count of milliseconds times 1000, which the
kernel reads as a moment in 1601: every timed wait returns at once) and a
waiter counts itself only after it has let go of the lock (a wake in
between is lost). The condition here is a semaphore and a count of the
waiters, both changed under the lock.
*/

#include <xboxkrnl/xboxkrnl.h>
#include <windows.h>
#include <lwip/sockets.h>
#include <lwip/netif.h>
#include <lwip/tcpip.h>
#include <lwip/ip4_addr.h>
#include <lwip/pbuf.h>
#include <lwip/inet_chksum.h>
#include <lwip/prot/ip.h>
#include <lwip/prot/ip4.h>
#include <lwip/prot/udp.h>
#include <netif/ethernet.h>

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "nx.h"
#include "../../sdk/online/lan_host.h"

/* the game's settings (xbox_runtime.c) and the log (nx_kernel.c) */
char *port_xbox_getenv(const char *name);
void port_write_error(const char *text);

/* nxdk's network interface (lib/nxdk/net.c) */
extern struct netif *g_pnetif;

/* ---------- monitors: a lock and a condition

Index 0 is system link's (lan_host_lock), 1 Xbox Live's (live_host_lock). */

#define MONITOR_COUNT 2

struct monitor
{
	volatile LONG state; /* 0 not made, 1 being made, 2 ready */
	RTL_CRITICAL_SECTION lock;
	HANDLE semaphore;
	unsigned long waiters;    /* sleeping in nx_monitor_wait, not yet released */
	unsigned long generation; /* wakes so far */
};

static struct monitor monitors[MONITOR_COUNT];

static struct monitor *monitor_get(int which)
{
	struct monitor *m = &monitors[which];

	if (__atomic_load_n(&m->state, __ATOMIC_ACQUIRE) == 2)
		return m;
	if (__sync_bool_compare_and_swap(&m->state, 0, 1))
	{
		RtlInitializeCriticalSection(&m->lock);
		if (!NT_SUCCESS(NtCreateSemaphore(&m->semaphore, NULL, 0, 0x7fffffff)))
			m->semaphore = NULL; /* then waits are sleeps of at most 10 ms */
		__atomic_store_n(&m->state, 2, __ATOMIC_RELEASE);
		return m;
	}
	while (__atomic_load_n(&m->state, __ATOMIC_ACQUIRE) != 2)
		SwitchToThread();
	return m;
}

void nx_monitor_enter(int which)
{
	RtlEnterCriticalSection(&monitor_get(which)->lock);
}

void nx_monitor_leave(int which)
{
	RtlLeaveCriticalSection(&monitors[which].lock);
}

/* under the lock: lets it go, sleeps until nx_monitor_wake_all or the
timeout (0xffffffff: none), takes it again. A wake meant for a waiter whose
time ran out first is left in the semaphore: the next waiter wakes for
nothing, which the callers allow for (they look again) */
void nx_monitor_wait(int which, unsigned int timeout_ms)
{
	struct monitor *m = &monitors[which];
	unsigned long generation = m->generation;
	LARGE_INTEGER timeout;
	NTSTATUS status;

	if (!m->semaphore)
	{
		LARGE_INTEGER pause;

		pause.QuadPart = -10000LL * (timeout_ms < 10 ? (LONGLONG)timeout_ms : 10);
		RtlLeaveCriticalSection(&m->lock);
		KeDelayExecutionThread(UserMode, FALSE, &pause);
		RtlEnterCriticalSection(&m->lock);
		return;
	}
	m->waiters++;
	RtlLeaveCriticalSection(&m->lock);
	timeout.QuadPart = -10000LL * (LONGLONG)timeout_ms;
	status = NtWaitForSingleObjectEx(m->semaphore, UserMode, FALSE, timeout_ms == 0xffffffffu ? NULL : &timeout);
	RtlEnterCriticalSection(&m->lock);
	if (status != STATUS_SUCCESS && m->generation == generation && m->waiters > 0)
		m->waiters--; /* never released: no longer waiting */
}

/* under the lock */
void nx_monitor_wake_all(int which)
{
	struct monitor *m = &monitors[which];

	if (m->waiters > 0 && m->semaphore)
		NtReleaseSemaphore(m->semaphore, (LONG)m->waiters, NULL);
	m->waiters = 0;
	m->generation++;
}

/* ---------- threads */

struct thread_start
{
	void (*entry)(void *);
	void *argument;
};

static unsigned long __stdcall thread_main(void *parameter)
{
	struct thread_start start = *(struct thread_start *)parameter;

	free(parameter);
	start.entry(start.argument);
	return 0;
}

/* a thread of the console layer's (nx_create_thread: under the crash
report's frame); its handle, or NULL */
void *nx_online_thread(void (*entry)(void *), void *argument, unsigned long stack_size)
{
	struct thread_start *start = malloc(sizeof(*start));
	void *thread;

	if (!start)
		return NULL;
	start->entry = entry;
	start->argument = argument;
	thread = nx_create_thread(stack_size, thread_main, start, 0, NULL);
	if (!thread)
		free(start);
	return thread;
}

/* ---------- lan_host.h: the host's sockets */

/* the interface nxdk's start-up made */
static struct netif *the_netif(void)
{
	return netif_default ? netif_default : g_pnetif;
}

static unsigned long netif_ipv4(struct netif *netif)
{
	return netif ? lwip_ntohl(ip4_addr_get_u32(netif_ip4_addr(netif))) : 0;
}

/* whether nxdk's network started (an adapter and the network library) */
int nx_network_present(void)
{
	return the_netif() != NULL;
}

/* ---------- peers by their Ethernet address (System Link over XLink Kai)

XLink Kai carries the Ethernet frames of the consoles in a game between
their homes: the consoles share a link but not a subnet (192.168.0.x and
192.168.1.x), and two of them may even have the same address. The Xbox's
own XNet addressed a System Link peer by its Ethernet address; lan.c
addresses it by IP. lwIP sends a peer off this console's subnet to the
router's Ethernet address, which Kai does not carry (the lobbies list, as
broadcasts get through, but no join does), and keeps a peer with the
console's own address on the console.

So the network driver's input is watched (driver_input, in the driver's
deferred call) for UDP to system link's port, and each sender's address and
port are recorded with the Ethernet address its frames came from. A send to
an address off the subnet, or to the console's own address, that has one
recorded is built here (UDP, IPv4, Ethernet) and given to the driver for
that Ethernet address. Everything to the subnet is lwIP's as before, and
what goes on the wire inside the UDP is lan.c's own: crossplay with the PC
port's builds on a LAN is unchanged. (A PC on Kai still needs an address
on the console's subnet: its own stack routes as lwIP does.) */

#define PEER_LIMIT 32

struct peer_address
{
	volatile unsigned long sequence; /* odd while the receive path writes it */
	unsigned long ip;                /* host order; 0: unused */
	unsigned short port;
	unsigned char mac[6];
};

static struct peer_address peers[PEER_LIMIT];
static unsigned int peer_next;          /* (written only by driver_input) */
static volatile unsigned short lan_port; /* system link's UDP port, 0 while it has none */
static netif_input_fn original_input;
static volatile long ip_identification;

/* driver_input only (one writer, at the driver's deferred-call level) */
static void peer_record(unsigned long ip, unsigned short port, const unsigned char *mac)
{
	struct peer_address *entry = NULL;
	unsigned int i;

	for (i = 0; i < PEER_LIMIT; i++)
	{
		if (peers[i].ip == ip && peers[i].port == port)
		{
			entry = &peers[i];
			break;
		}
	}
	if (entry && !memcmp(entry->mac, mac, 6))
		return;
	if (!entry)
	{
		entry = &peers[peer_next];
		peer_next = (peer_next + 1) % PEER_LIMIT;
	}
	__atomic_store_n(&entry->sequence, entry->sequence + 1, __ATOMIC_SEQ_CST);
	entry->ip = ip;
	entry->port = port;
	for (i = 0; i < 6; i++)
		entry->mac[i] = mac[i];
	__atomic_store_n(&entry->sequence, entry->sequence + 1, __ATOMIC_SEQ_CST);
}

/* the Ethernet address recorded for the address and port, else for the
address on another port: 1 if there is one */
static int peer_lookup(unsigned long ip, unsigned short port, unsigned char *mac)
{
	unsigned int i;
	int found = 0;

	for (i = 0; i < PEER_LIMIT; i++)
	{
		struct peer_address copy;
		unsigned long before;
		int tries;

		for (tries = 0; tries < 16; tries++)
		{
			before = __atomic_load_n(&peers[i].sequence, __ATOMIC_SEQ_CST);
			copy.ip = peers[i].ip;
			copy.port = peers[i].port;
			memcpy(copy.mac, peers[i].mac, 6);
			if (!(before & 1) && __atomic_load_n(&peers[i].sequence, __ATOMIC_SEQ_CST) == before)
				break;
		}
		if (tries == 16 || copy.ip != ip)
			continue;
		if (copy.port == port)
		{
			memcpy(mac, copy.mac, 6);
			return 1;
		}
		if (!found)
		{
			memcpy(mac, copy.mac, 6);
			found = 1;
		}
	}
	return found;
}

/* the driver's input (in its deferred call, for every frame received):
records the sender of UDP to system link's port, then gives the frame to lwIP */
static err_t driver_input(struct pbuf *p, struct netif *netif)
{
	unsigned short port = lan_port;

	if (port != 0 && p->len >= ETH_PAD_SIZE + 14 + 20 + 8)
	{
		const unsigned char *f = (const unsigned char *)p->payload + ETH_PAD_SIZE;
		unsigned int header = (f[14] & 15) * 4;

		if (f[12] == 0x08 && f[13] == 0x00 && (f[14] >> 4) == 4 && f[23] == 17 && header >= 20 &&
			p->len >= ETH_PAD_SIZE + 14 + header + 8 && (f[20] & 0x1f) == 0 && f[21] == 0 &&
			((unsigned short)(f[14 + header + 2] << 8) | f[14 + header + 3]) == port && !(f[6] & 1) &&
			memcmp(f + 6, netif->hwaddr, 6) != 0)
		{
			unsigned long source = ((unsigned long)f[26] << 24) | ((unsigned long)f[27] << 16) |
				((unsigned long)f[28] << 8) | f[29];

			if (source != 0)
				peer_record(source, (unsigned short)((f[14 + header] << 8) | f[14 + header + 1]), f + 6);
		}
	}
	return original_input(p, netif);
}

/* once system link has its port: the driver's input goes through driver_input */
static void watch_driver_input(unsigned short port)
{
	struct netif *netif = g_pnetif;

	lan_port = port;
	if (!netif)
		return;
	LOCK_TCPIP_CORE();
	if (netif->input != driver_input)
	{
		original_input = netif->input;
		__atomic_store_n(&netif->input, driver_input, __ATOMIC_SEQ_CST);
	}
	UNLOCK_TCPIP_CORE();
}

/* whether a send to address:port goes to an Ethernet address of its own
(the peer is off the subnet, or has this console's address, and its frames
have been seen); the address in mac */
static int sent_by_ethernet_address(unsigned long address, unsigned short port, unsigned char *mac)
{
	struct netif *netif = the_netif();
	unsigned long own = netif_ipv4(netif), mask;

	if (!netif || own == 0 || address == 0 || address == 0xffffffffUL || (address >> 24) == 127 ||
		address >= 0xe0000000UL)
		return 0;
	mask = lwip_ntohl(ip4_addr_get_u32(netif_ip4_netmask(netif)));
	if (address == (own | ~mask))
		return 0;
	if (address != own && ((address ^ own) & mask) == 0)
		return 0; /* on the subnet: lwIP, as always */
	return peer_lookup(address, port, mac);
}

/* the datagram as UDP in IPv4 in an Ethernet frame to that Ethernet address */
static int send_by_ethernet_address(const unsigned char *mac, unsigned long address, unsigned short port,
	const void *data, unsigned int size)
{
	static unsigned long logged_address;
	static unsigned short logged_port;
	struct netif *netif = the_netif();
	struct pbuf *p;
	struct udp_hdr *udp;
	struct ip_hdr *ip;
	ip4_addr_t source, destination;
	u16_t sum;
	err_t error;

	if (!netif || size > 1500 - IP_HLEN - UDP_HLEN)
		return LAN_HOST_FAILED;
	p = pbuf_alloc(PBUF_IP, (u16_t)(UDP_HLEN + size), PBUF_RAM);
	if (!p)
		return LAN_HOST_WOULD_BLOCK;
	memcpy((unsigned char *)p->payload + UDP_HLEN, data, size);
	udp = (struct udp_hdr *)p->payload;
	udp->src = lwip_htons(lan_port);
	udp->dest = lwip_htons(port);
	udp->len = lwip_htons((u16_t)(UDP_HLEN + size));
	udp->chksum = 0;
	ip4_addr_copy(source, *netif_ip4_addr(netif));
	ip4_addr_set_u32(&destination, lwip_htonl(address));
	sum = inet_chksum_pseudo(p, IP_PROTO_UDP, p->tot_len, &source, &destination);
	udp->chksum = sum ? sum : 0xffff;
	if (pbuf_add_header(p, IP_HLEN))
	{
		pbuf_free(p);
		return LAN_HOST_FAILED;
	}
	ip = (struct ip_hdr *)p->payload;
	IPH_VHL_SET(ip, 4, IP_HLEN / 4);
	IPH_TOS_SET(ip, 0);
	IPH_LEN_SET(ip, lwip_htons(p->tot_len));
	IPH_ID_SET(ip, lwip_htons((u16_t)__atomic_add_fetch(&ip_identification, 1, __ATOMIC_SEQ_CST)));
	IPH_OFFSET_SET(ip, 0);
	IPH_TTL_SET(ip, 64);
	IPH_PROTO_SET(ip, IP_PROTO_UDP);
	ip4_addr_copy(ip->src, source);
	ip4_addr_copy(ip->dest, destination);
	IPH_CHKSUM_SET(ip, 0);
	IPH_CHKSUM_SET(ip, inet_chksum(ip, IP_HLEN));
	LOCK_TCPIP_CORE();
	error = ethernet_output(netif, p, (const struct eth_addr *)netif->hwaddr, (const struct eth_addr *)mac,
		ETHTYPE_IP);
	UNLOCK_TCPIP_CORE();
	pbuf_free(p);
	if (address != logged_address || port != logged_port)
	{
		char text[200];

		logged_address = address;
		logged_port = port;
		snprintf(text, sizeof(text), "system link: %lu.%lu.%lu.%lu:%u is %s: sent to its Ethernet address "
			"%02x:%02x:%02x:%02x:%02x:%02x (XLink Kai and the like)", address >> 24, (address >> 16) & 255,
			(address >> 8) & 255, address & 255, port, address == netif_ipv4(netif) ? "at this console's own address"
			: "off this console's subnet", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
		lan_host_log(text);
	}
	if (error == ERR_OK)
		return LAN_HOST_OK;
	return error == ERR_MEM || error == ERR_BUF ? LAN_HOST_WOULD_BLOCK : LAN_HOST_FAILED;
}

int lan_host_startup(void)
{
	struct netif *netif = the_netif();
	unsigned long long until;

	/* nxNetInit failed (no network adapter, or no network library): no system link */
	if (!netif)
		return -1;
	/* an interface without its address yet (DHCP still asking, AutoIP not
	settled): the console's address in its XNADDR would be 127.0.0.1, so wait
	a little for one (the start-up's own wait is over by now in most cases) */
	until = nx_microseconds() + 5000000ULL;
	while (netif_ipv4(the_netif()) == 0 && nx_microseconds() < until)
	{
		LARGE_INTEGER pause;

		pause.QuadPart = -1000000LL; /* 100 ms */
		KeDelayExecutionThread(UserMode, FALSE, &pause);
	}
	nx_live_probe_start(); /* (a test of HTTPS to the Live server, when HALO3_XBOX_LIVE_PROBE asks) */
	return 0;
}

static void socket_address(struct sockaddr_in *to, unsigned int address, unsigned short port)
{
	memset(to, 0, sizeof(*to));
	to->sin_len = sizeof(*to);
	to->sin_family = AF_INET;
	to->sin_port = lwip_htons(port);
	to->sin_addr.s_addr = lwip_htonl(address);
}

/* lwIP's "would block" is its own number in nxdk's C library (EWOULDBLOCK
140, EAGAIN 11): both mean it */
static int would_block(int error)
{
	return error == EWOULDBLOCK || error == EAGAIN;
}

int lan_host_open(unsigned short port, lan_host_socket *socket_out)
{
	struct sockaddr_in local;
	int s, on = 1, flags, error;

	*socket_out = LAN_HOST_NO_SOCKET;
	s = lwip_socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (s < 0)
		return LAN_HOST_FAILED;
	flags = lwip_fcntl(s, F_GETFL, 0);
	if (lwip_setsockopt(s, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on)) != 0 || flags < 0 ||
		lwip_fcntl(s, F_SETFL, flags | O_NONBLOCK) < 0)
	{
		lwip_close(s);
		return LAN_HOST_FAILED;
	}
	socket_address(&local, 0, port);
	if (lwip_bind(s, (const struct sockaddr *)&local, sizeof(local)) != 0)
	{
		error = errno;
		lwip_close(s);
		return error == EADDRINUSE || error == EACCES ? LAN_HOST_IN_USE : LAN_HOST_FAILED;
	}
	*socket_out = (lan_host_socket)s;
	watch_driver_input(port); /* (peers off the subnet: the section above) */
	return LAN_HOST_OK;
}

void lan_host_close(lan_host_socket socket)
{
	if (socket != LAN_HOST_NO_SOCKET)
	{
		lan_port = 0;
		lwip_close((int)socket);
	}
}

int lan_host_send(lan_host_socket socket, const void *data, unsigned int size, unsigned int address,
	unsigned short port)
{
	struct sockaddr_in to;
	int sent, error;
	unsigned char mac[6];

	/* a peer off the subnet or at this console's own address (XLink Kai): to its Ethernet address */
	if (sent_by_ethernet_address(address, port, mac))
		return send_by_ethernet_address(mac, address, port, data, size);
	socket_address(&to, address, port);
	sent = lwip_sendto((int)socket, data, size, 0, (const struct sockaddr *)&to, sizeof(to));
	if (sent == (int)size)
		return LAN_HOST_OK;
	error = sent < 0 ? errno : 0;
	if (would_block(error) || error == ENOBUFS || error == ENOMEM)
		return LAN_HOST_WOULD_BLOCK;
	if (error == EHOSTUNREACH || error == ENETUNREACH || error == EADDRNOTAVAIL)
		return LAN_HOST_UNREACHABLE;
	return LAN_HOST_FAILED;
}

int lan_host_wait_readable(lan_host_socket socket, unsigned int timeout_ms)
{
	fd_set read;
	struct timeval timeout;
	int ready;

	FD_ZERO(&read);
	FD_SET((int)socket, &read);
	timeout.tv_sec = (long)(timeout_ms / 1000);
	timeout.tv_usec = (long)(timeout_ms % 1000) * 1000;
	ready = lwip_select((int)socket + 1, &read, NULL, NULL, timeout_ms == LAN_HOST_FOREVER ? NULL : &timeout);
	if (ready < 0)
		return errno == EINTR ? 0 : LAN_HOST_FAILED;
	return ready > 0 ? 1 : 0;
}

int lan_host_receive(lan_host_socket socket, void *buffer, unsigned int size, unsigned int *address,
	unsigned short *port)
{
	for (;;)
	{
		struct sockaddr_in from;
		socklen_t from_size = sizeof(from);
		int received = lwip_recvfrom((int)socket, buffer, size, MSG_DONTWAIT, (struct sockaddr *)&from, &from_size);

		if (received >= 0)
		{
			if (from_size < (socklen_t)sizeof(from) || from.sin_family != AF_INET)
				continue;
			*address = lwip_ntohl(from.sin_addr.s_addr);
			*port = lwip_ntohs(from.sin_port);
			return received;
		}
		if (errno == EINTR)
			continue;
		return would_block(errno) ? LAN_HOST_WOULD_BLOCK : LAN_HOST_FAILED;
	}
}

/* the interfaces that are up, broadcast and have an address: the network
adapter (lwIP's loopback interface is neither) */
int lan_host_interfaces(lan_host_interface *interfaces, int capacity)
{
	struct netif *netif;
	int count = 0;

	LOCK_TCPIP_CORE();
	NETIF_FOREACH(netif)
	{
		unsigned long address = netif_ipv4(netif);
		unsigned long netmask = lwip_ntohl(ip4_addr_get_u32(netif_ip4_netmask(netif)));

		if (count >= capacity)
			break;
		if (!netif_is_up(netif) || !(netif->flags & NETIF_FLAG_BROADCAST) || address == 0 ||
			(address >> 24) == 0x7f)
			continue;
		interfaces[count].address = address;
		interfaces[count].netmask = netmask ? netmask : 0xffffff00UL;
		interfaces[count].broadcast = address | ~interfaces[count].netmask;
		count++;
	}
	UNLOCK_TCPIP_CORE();
	return count;
}

/* ---------- lan_host.h: the rest */

unsigned long long lan_host_microseconds(void)
{
	return nx_microseconds();
}

const char *lan_host_getenv(const char *name)
{
	return port_xbox_getenv(name);
}

/* one line, as the PC's hosts write it */
void lan_host_log(const char *text)
{
	char line[640];

	snprintf(line, sizeof(line), "port: %s\n", text);
	port_write_error(line);
}

/* whole pages, zeroed (the kernel's virtual memory) */
void *lan_host_pages_alloc(unsigned int size)
{
	return nx_cpu_alloc(size);
}

void lan_host_pages_free(void *pages, unsigned int size)
{
	(void)size;
	nx_cpu_free(pages);
}

void lan_host_lock(void)
{
	nx_monitor_enter(0);
}

void lan_host_unlock(void)
{
	nx_monitor_leave(0);
}

void lan_host_wait(unsigned int timeout_ms)
{
	nx_monitor_wait(0, timeout_ms);
}

void lan_host_wake_all(void)
{
	nx_monitor_wake_all(0);
}

static void *lan_thread;

/* the System Link thread: receives every frame (lan.c lan_thread); a 64 KB
stack holds its frame buffers and the replies it sends from them */
int lan_host_thread_start(void (*entry)(void *), void *argument)
{
	lan_thread = nx_online_thread(entry, argument, 64 * 1024);
	if (!lan_thread)
		return -1;
	/* above the game's threads, as the console's own network stack: a busy
	game frame does not hold the replies to QoS probes and joins back */
	SetThreadPriority(lan_thread, THREAD_PRIORITY_ABOVE_NORMAL);
	return 0;
}

void lan_host_thread_join(void)
{
	if (lan_thread)
	{
		NtWaitForSingleObjectEx(lan_thread, UserMode, FALSE, NULL);
		NtClose(lan_thread);
		lan_thread = NULL;
	}
}
