// What WinSock does for the LAN games and BSD sockets do not (batch 49):
// native builds only, called by the native shadows of udp.cpp and
// IPEnumeration.cpp (Core/Libraries/Source/NativeShadow).
#pragma once

#ifndef _WIN32

#include <cstddef>
#include <cstdint>
#include <vector>

struct sockaddr_in;

namespace NativeSocket
{

/// The socket a LAN game hears broadcasts on.
struct BroadcastReceiver
{
	int fd = -1;			///< -1: none
	unsigned interface = 0;	///< not 0: receiveFirst drops what isBroadcastFor refuses for this interface; 0: the kernel does
	uint32_t subnet = 0;	///< with INTERFACE: the broadcast address of the local address's own network (0: none)
};

/// A socket that receives the datagrams sent to 255.255.255.255:PORT on the
/// network of the local address IP (host byte order). A WinSock socket bound
/// to IP receives them itself; a BSD socket bound to an address receives only
/// what is sent to that address, so the LAN lobby needs this second one.
/// Other sockets may bind the same (another game, another instance): each
/// gets every broadcast. Not for sending. Non-blocking; fd -1: none (errno;
/// ENETDOWN: IP is on no interface that is up).
/// OWN is the socket bound to IP itself: the datagrams of both are stamped with
/// the time of their arrival, for receiveFirst.
/// Linux: bound to 255.255.255.255 and the interface, the kernel's filter. Elsewhere openWildcardReceiver.
BroadcastReceiver openBroadcastReceiver(int own, uint32_t ip, uint16_t port);

/// The same as macOS needs it: a socket on the wildcard address beside the one
/// on the specific address, which keeps what is sent to it (255.255.255.255 is
/// no address to bind to there). It also gets what is sent to the machine's
/// other addresses and what comes on its other interfaces (IP_BOUND_IF is only
/// known to restrict what is sent), so receiveFirst asks each datagram's
/// destination and interface and drops the others (batch 53b); one whose
/// interface the kernel does not tell, too (53c). Works on Linux for the tests.
BroadcastReceiver openWildcardReceiver(int own, uint32_t ip, uint16_t port);

/// recvfrom on whichever of the two non-blocking sockets has the datagram that
/// came first: one WinSock socket would hold both in that order (batch 49b).
/// BROADCAST without a socket: OWN alone. As receive, a datagram longer than SIZE is an error.
/// A pending error of either socket (an ICMP error such as ECONNREFUSED, which
/// looking at the socket takes from it) is returned at once (-1, errno), the
/// other socket's datagram left queued for the next call (batch 51c).
int receiveFirst(int own, const BroadcastReceiver &broadcast, void *data, size_t size, sockaddr_in *from);

/// What the kernel says of a socket's next datagram.
struct Arrival
{
	int64_t time = 0;			///< when it came, in nanoseconds (0: not known)
	unsigned interface = 0;		///< the interface it came on (0: not known); a wildcard receiver's only
	uint32_t destination = 0;	///< the address it was sent to (host byte order); the same
};

/// Looks at FD's next datagram, which stays queued; false: there is none, or an error (errno).
bool nextArrival(int fd, Arrival &arrival);

/// Whether a datagram that came on the interface ARRIVEDON (0: not known), sent to DESTINATION, is one the
/// broadcast receiver of the interface WANTED is there for. SUBNET is the broadcast address of its network
/// (0: none), which counts too: BSD kernels may put it in 255.255.255.255's place when they send, and WinSock
/// takes both.
bool isBroadcastFor(unsigned wanted, unsigned arrivedOn, uint32_t destination, uint32_t subnet);

/// The broadcast address of the network of ADDRESS and MASK on an interface with FLAGS (IFF_...): 0 when it has
/// none (the loopback's, a tunnel's, a network of one or two addresses).
uint32_t subnetBroadcast(uint32_t address, uint32_t mask, unsigned flags);

/// Whether receiveFirst reads the broadcast socket's next datagram first, from
/// the two arrival times (nanoseconds; -1: no datagram, 0: none known, as a
/// kernel that did not stamp it): a datagram before none, a known time before
/// an unknown one, the earlier of two known times, and the socket's own on a
/// tie (batch 51b). The kernel stamps them by CLOCK_REALTIME (no monotonic
/// stamp exists for sockets outside hardware time stamping): a step of the
/// clock between two arrivals that wait unread together can order them wrong.
bool broadcastFirst(int64_t toUs, int64_t toAll);

/// recvfrom (FROM may be null) as WinSock's: a datagram longer than SIZE is an
/// error, EMSGSIZE (WSAEMSGSIZE), and is gone from the socket, where a BSD
/// socket returns its first SIZE bytes as a whole datagram (batch 51b).
int receive(int fd, void *data, size_t size, sockaddr_in *from);

/// Whether IP (host byte order) still is an address of this machine, or one it
/// answers to (127/8); also when that cannot be told.
bool isLocalAddress(uint32_t ip);

/// This machine's IPv4 addresses (host byte order), as WinSock's
/// gethostbyname(gethostname()) lists them: one or more per network
/// interface that is up and connected, 127.0.0.1 alone when there is none.
/// (The C library's answer to that question is the machine's name in
/// /etc/hosts: often 127.0.1.1, or nothing.)
std::vector<uint32_t> localAddresses();

} // namespace NativeSocket

#endif // !_WIN32
