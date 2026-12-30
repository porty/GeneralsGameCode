// Native builds only (NativeSocket.h; batch 49).
#ifndef _WIN32

#include "GameNetwork/NativeSocket.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#ifdef __APPLE__
#include <net/if_dl.h>
#endif
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <string>

namespace NativeSocket
{

namespace
{

struct Interface
{
	std::string name;
	uint32_t address = 0;
	uint32_t mask = 0;
	unsigned flags = 0;	///< IFF_...
};

/// The interfaces with an IPv4 address; CONNECTED: those that are up and connected.
std::vector<Interface> interfaces(bool connected)
{
	std::vector<Interface> out;
	ifaddrs *list = nullptr;
	if (getifaddrs(&list) != 0)
		return out;
	for (const ifaddrs *i = list; i; i = i->ifa_next)
	{
		// (Running: a cable or a peer. WinSock lists no disconnected adapter;
		// a container bridge without containers would otherwise be offered.)
		if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || (connected && (i->ifa_flags & (IFF_UP | IFF_RUNNING)) != (IFF_UP | IFF_RUNNING)))
			continue;
		sockaddr_in address = {}, mask = {};
		memcpy(&address, i->ifa_addr, sizeof(address));
		if (i->ifa_netmask)
			memcpy(&mask, i->ifa_netmask, sizeof(mask));
		out.push_back({ i->ifa_name, ntohl(address.sin_addr.s_addr), ntohl(mask.sin_addr.s_addr), unsigned(i->ifa_flags) });
	}
	freeifaddrs(list);
	return out;
}

/// The interface whose address IP is (the loopback's network: any of 127/8); no name: none. One without its
/// cable too: it keeps its address, and a lobby on it hears its network once the cable is back.
Interface interfaceOf(uint32_t ip)
{
	const std::vector<Interface> all = interfaces(false);
	for (const Interface &i : all)
		if (i.address == ip)
			return i;
	for (const Interface &i : all)
		if ((i.flags & IFF_LOOPBACK) && (i.address & i.mask) == (ip & i.mask))
			return i;
	return Interface();
}

/// Has the kernel keep each datagram's time of arrival.
void stampArrivals(int fd)
{
	const int on = 1;
#ifdef SO_TIMESTAMPNS
	setsockopt(fd, SOL_SOCKET, SO_TIMESTAMPNS, &on, sizeof(on));
#else
	setsockopt(fd, SOL_SOCKET, SO_TIMESTAMP, &on, sizeof(on));
#endif
}

/// When the next datagram of the broadcast receiver came, as nextArrival. One of another interface or not
/// sent to everybody (a receiver on the wildcard address gets both; batch 53b) is taken off the queue first.
int64_t nextBroadcast(const BroadcastReceiver &receiver)
{
	Arrival arrival;
	if (receiver.interface == 0)
		return nextArrival(receiver.fd, arrival) ? arrival.time : -1;	// (the kernel has done that)
	for (int dropped = 0; dropped < 1000; ++dropped)	// (a flood of others' datagrams does not hold the game up)
	{
		if (!nextArrival(receiver.fd, arrival))
			return -1;
		if (isBroadcastFor(receiver.interface, arrival.interface, arrival.destination, receiver.subnet))
			return arrival.time;
		char byte;
		if (recv(receiver.fd, &byte, 1, 0) < 0 && errno != EMSGSIZE)
			return -1;
	}
	errno = EAGAIN;
	return -1;
}

} // namespace

bool isBroadcastFor(unsigned wanted, unsigned arrivedOn, uint32_t destination, uint32_t subnet)
{
	return wanted != 0 && arrivedOn == wanted && (destination == INADDR_BROADCAST || (subnet != 0 && destination == subnet));
}

uint32_t subnetBroadcast(uint32_t address, uint32_t mask, unsigned flags)
{
	if ((flags & (IFF_BROADCAST | IFF_POINTOPOINT | IFF_LOOPBACK)) != IFF_BROADCAST || mask == 0 || mask >= 0xfffffffeu)
		return 0;	// (a network of one or two addresses, /32 and /31, has none)
	return address | ~mask;
}

namespace
{

/// Has the kernel tell each datagram's destination and interface (macOS: IP_RECVDSTADDR and IP_RECVIF; Linux:
/// IP_PKTINFO).
bool showDestinations(int fd)
{
	const int on = 1;
#if defined(IP_RECVDSTADDR) && defined(IP_RECVIF)
	return setsockopt(fd, IPPROTO_IP, IP_RECVDSTADDR, &on, sizeof(on)) == 0
		&& setsockopt(fd, IPPROTO_IP, IP_RECVIF, &on, sizeof(on)) == 0;
#elif defined(IP_PKTINFO)
	return setsockopt(fd, IPPROTO_IP, IP_PKTINFO, &on, sizeof(on)) == 0;
#else
	(void)on;
	(void)fd;
	errno = ENOPROTOOPT;
	return false;
#endif
}

} // namespace

bool nextArrival(int fd, Arrival &arrival)
{
	arrival = Arrival();
	char byte = 0;
	alignas(cmsghdr) char control[256];
	iovec part = { &byte, 1 };
	msghdr message = {};
	message.msg_iov = &part;
	message.msg_iovlen = 1;
	message.msg_control = control;
	message.msg_controllen = sizeof(control);
	if (recvmsg(fd, &message, MSG_PEEK) < 0)
	{
#ifdef __APPLE__
		// (Batch 53) Darwin's peek leaves a pending error on the socket, where
		// every later look would find it again: taken here, as Linux's does.
		const int error = errno;
		int pending = 0;
		socklen_t length = sizeof(pending);
		if (error != EAGAIN && error != EWOULDBLOCK)
			getsockopt(fd, SOL_SOCKET, SO_ERROR, &pending, &length);
		errno = error;
#endif
		return false;
	}
	for (cmsghdr *c = CMSG_FIRSTHDR(&message); c; c = CMSG_NXTHDR(&message, c))
	{
		if (c->cmsg_level == IPPROTO_IP)
		{
#if defined(IP_RECVDSTADDR) && defined(IP_RECVIF)
			if (c->cmsg_type == IP_RECVDSTADDR)
			{
				in_addr to = {};
				memcpy(&to, CMSG_DATA(c), sizeof(to));
				arrival.destination = ntohl(to.s_addr);
			}
			else if (c->cmsg_type == IP_RECVIF)
			{
				// (A sockaddr_dl, cut to what its lengths say: the index lies in its first bytes.)
				unsigned short index = 0;
				static_assert(sizeof(index) == sizeof(sockaddr_dl::sdl_index), "sdl_index");
				memcpy(&index, CMSG_DATA(c) + offsetof(sockaddr_dl, sdl_index), sizeof(index));
				arrival.interface = index;
			}
#elif defined(IP_PKTINFO)
			if (c->cmsg_type == IP_PKTINFO)
			{
				in_pktinfo info = {};
				memcpy(&info, CMSG_DATA(c), sizeof(info));
				arrival.destination = ntohl(info.ipi_addr.s_addr);
				arrival.interface = unsigned(info.ipi_ifindex);
			}
#endif
			continue;
		}
		if (c->cmsg_level != SOL_SOCKET)
			continue;
#ifdef SO_TIMESTAMPNS
		if (c->cmsg_type == SCM_TIMESTAMPNS)
		{
			timespec t = {};
			memcpy(&t, CMSG_DATA(c), sizeof(t));
			arrival.time = int64_t(t.tv_sec) * 1000000000 + t.tv_nsec;
		}
#else
		if (c->cmsg_type == SCM_TIMESTAMP)
		{
			timeval t = {};
			memcpy(&t, CMSG_DATA(c), sizeof(t));
			arrival.time = int64_t(t.tv_sec) * 1000000000 + int64_t(t.tv_usec) * 1000;
		}
#endif
	}
	return true;
}

bool broadcastFirst(int64_t toUs, int64_t toAll)
{
	if (toAll < 0 || toUs < 0)
		return toUs < 0 && toAll >= 0;	// the socket that has one
	if (toUs == 0 || toAll == 0)
		return toUs == 0 && toAll != 0;	// a known time before an unknown one
	return toAll < toUs;	// (on a tie, the socket's own)
}

int receive(int fd, void *data, size_t size, sockaddr_in *from)
{
	iovec part = { data, size };
	msghdr message = {};
	message.msg_name = from;
	message.msg_namelen = from ? socklen_t(sizeof(*from)) : 0;
	message.msg_iov = &part;
	message.msg_iovlen = 1;
	const ssize_t got = recvmsg(fd, &message, 0);
	if (got >= 0 && (message.msg_flags & MSG_TRUNC))
	{
		errno = EMSGSIZE;
		return -1;
	}
	return int(got);
}

int receiveFirst(int own, const BroadcastReceiver &broadcast, void *data, size_t size, sockaddr_in *from)
{
	if (broadcast.fd < 0)
		return receive(own, data, size, from);
	Arrival first;
	const int64_t toUs = nextArrival(own, first) ? first.time : -1;
	if (toUs < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
		return -1;	// (an error of the socket, which the look has taken from it)
	const int64_t toAll = nextBroadcast(broadcast);	// (a datagram left on the queue is one for the game)
	if (toAll < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
		return -1;	// (the same, of the broadcast socket: now, as one WinSock socket would report it, the own datagram left queued; batch 51c)
	return receive(broadcastFirst(toUs, toAll) ? broadcast.fd : own, data, size, from);
}

bool isLocalAddress(uint32_t ip)
{
	if (ip == INADDR_ANY)
		return true;
	ifaddrs *list = nullptr;
	if (getifaddrs(&list) != 0)
		return true;
	bool found = (ip >> 24) == 127;
	for (const ifaddrs *i = list; i && !found; i = i->ifa_next)
	{
		// (Of any interface, up or not: one without its cable keeps the address.)
		sockaddr_in address = {};
		if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET)
		{
			memcpy(&address, i->ifa_addr, sizeof(address));
			found = ntohl(address.sin_addr.s_addr) == ip;
		}
	}
	freeifaddrs(list);
	return found;
}

namespace
{

/// openBroadcastReceiver and openWildcardReceiver.
BroadcastReceiver openReceiver(int own, uint32_t ip, uint16_t port, bool wildcard)
{
	// The network IP is on, now: what the receiver hears is held to it from here on, whatever becomes of the
	// interface. None (the address went since it was chosen): no receiver, rather than one that hears every
	// network's games (batch 53c).
	BroadcastReceiver receiver;
	const Interface device = interfaceOf(ip);
	const unsigned index = device.name.empty() ? 0 : if_nametoindex(device.name.c_str());
	if (index == 0)
	{
		errno = ENETDOWN;
		return receiver;
	}
	const int fd = socket(AF_INET, SOCK_DGRAM, 0);
	if (fd < 0)
		return receiver;
	const int on = 1;
	setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
	sockaddr_in at = {};
	at.sin_family = AF_INET;
	at.sin_port = htons(port);
	at.sin_addr.s_addr = htonl(wildcard ? INADDR_ANY : INADDR_BROADCAST);
	bool filter = wildcard;
	bool bound = true;
#ifdef __linux__
	// Only the chosen address's network, as WinSock (Linux 5.7 and later let any process bind its own socket to a
	// device; before, the filter does it).
	if (!wildcard && setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, device.name.c_str(), socklen_t(device.name.size() + 1)) != 0)
		filter = true;
#else
#ifdef SO_REUSEPORT
	bound = setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &on, sizeof(on)) == 0;
#endif
#ifdef IP_BOUND_IF
	bound = bound && setsockopt(fd, IPPROTO_IP, IP_BOUND_IF, &index, sizeof(index)) == 0;
#endif
#endif
	// Without the datagrams' destinations and interfaces the socket would hear other networks' games: no receiver.
	bound = bound && (!filter || showDestinations(fd));
	bound = bound && bind(fd, reinterpret_cast<const sockaddr *>(&at), sizeof(at)) == 0;
	const int flags = fcntl(fd, F_GETFL, 0);
	if (!bound || flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0 || fcntl(fd, F_SETFD, FD_CLOEXEC) < 0)
	{
		const int error = errno;
		close(fd);
		errno = error;
		return receiver;
	}
	stampArrivals(own);
	stampArrivals(fd);
	receiver.fd = fd;
	if (filter)
	{
		receiver.interface = index;
		receiver.subnet = subnetBroadcast(device.address, device.mask, device.flags);
	}
	return receiver;
}

} // namespace

BroadcastReceiver openBroadcastReceiver(int own, uint32_t ip, uint16_t port)
{
#ifdef __linux__
	return openReceiver(own, ip, port, false);
#else
	return openWildcardReceiver(own, ip, port);
#endif
}

BroadcastReceiver openWildcardReceiver(int own, uint32_t ip, uint16_t port)
{
	return openReceiver(own, ip, port, true);
}

std::vector<uint32_t> localAddresses()
{
	std::vector<uint32_t> out;
	for (const Interface &i : interfaces(true))
		if (!(i.flags & IFF_LOOPBACK) && std::find(out.begin(), out.end(), i.address) == out.end())
			out.push_back(i.address);
	if (out.empty())
		out.push_back(INADDR_LOOPBACK);
	return out;
}

} // namespace NativeSocket

#endif // !_WIN32
