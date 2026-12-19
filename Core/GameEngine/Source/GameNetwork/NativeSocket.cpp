// Native builds only (NativeSocket.h; batch 49).
#ifndef _WIN32

#include "GameNetwork/NativeSocket.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>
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
	uint32_t address;
	uint32_t mask;
	bool loopback;
};

std::vector<Interface> interfaces()
{
	std::vector<Interface> out;
	ifaddrs *list = nullptr;
	if (getifaddrs(&list) != 0)
		return out;
	for (const ifaddrs *i = list; i; i = i->ifa_next)
	{
		// (Running: a cable or a peer. WinSock lists no disconnected adapter;
		// a container bridge without containers would otherwise be offered.)
		if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || (i->ifa_flags & (IFF_UP | IFF_RUNNING)) != (IFF_UP | IFF_RUNNING))
			continue;
		sockaddr_in address = {}, mask = {};
		memcpy(&address, i->ifa_addr, sizeof(address));
		if (i->ifa_netmask)
			memcpy(&mask, i->ifa_netmask, sizeof(mask));
		out.push_back({ i->ifa_name, ntohl(address.sin_addr.s_addr), ntohl(mask.sin_addr.s_addr), (i->ifa_flags & IFF_LOOPBACK) != 0 });
	}
	freeifaddrs(list);
	return out;
}

/// The interface whose address IP is (the loopback's network: any of 127/8).
std::string interfaceOf(uint32_t ip)
{
	const std::vector<Interface> all = interfaces();
	for (const Interface &i : all)
		if (i.address == ip)
			return i.name;
	for (const Interface &i : all)
		if (i.loopback && (i.address & i.mask) == (ip & i.mask))
			return i.name;
	return std::string();
}

} // namespace

int openBroadcastReceiver(uint32_t ip, uint16_t port)
{
	const int fd = socket(AF_INET, SOCK_DGRAM, 0);
	if (fd < 0)
		return -1;
	const int on = 1;
	setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
	sockaddr_in at = {};
	at.sin_family = AF_INET;
	at.sin_port = htons(port);
	at.sin_addr.s_addr = htonl(INADDR_BROADCAST);
#ifdef __linux__
	// Only the chosen address's network, as WinSock (Linux 5.7 and later let
	// any process bind its own socket to a device; without it, every one).
	const std::string device = interfaceOf(ip);
	if (!device.empty())
		setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, device.c_str(), socklen_t(device.size() + 1));
	const bool bound = bind(fd, reinterpret_cast<const sockaddr *>(&at), sizeof(at)) == 0;
#else
	// (BSD and macOS, untested: a socket on the wildcard address beside the
	// one on the specific address, which keeps what is sent to it.)
#ifdef SO_REUSEPORT
	setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &on, sizeof(on));
#endif
	at.sin_addr.s_addr = htonl(INADDR_ANY);
	const bool bound = bind(fd, reinterpret_cast<const sockaddr *>(&at), sizeof(at)) == 0;
	(void)interfaceOf;
	(void)ip;
#endif
	const int flags = fcntl(fd, F_GETFL, 0);
	if (!bound || flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0 || fcntl(fd, F_SETFD, FD_CLOEXEC) < 0)
	{
		const int error = errno;
		close(fd);
		errno = error;
		return -1;
	}
	return fd;
}

std::vector<uint32_t> localAddresses()
{
	std::vector<uint32_t> out;
	for (const Interface &i : interfaces())
		if (!i.loopback && std::find(out.begin(), out.end(), i.address) == out.end())
			out.push_back(i.address);
	if (out.empty())
		out.push_back(INADDR_LOOPBACK);
	return out;
}

} // namespace NativeSocket

#endif // !_WIN32
