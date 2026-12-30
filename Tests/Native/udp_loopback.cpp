// Production udp.cpp natively over Utility/socket_compat.h: two sockets on the
// loopback interface, datagrams both ways, the non-blocking empty read, the
// WinSock-style status codes and the socket options; a datagram longer than the
// buffer, an error as in WinSock, and receiveFirst's order of two sockets'
// datagrams (GameNetwork/NativeSocket.h, batch 51b), and a pending error of
// either before the other's datagram (batch 51c); the broadcast receiver's
// filter of interfaces and destinations (batches 53b and 53c, macOS's), here on
// one interface: on two, broadcast_receiver.py.
#include "Utility/compat.h"
#include "Headless/headless_startup.h"
#include "Precompiled/BasePrecomp.h"
#include "Precompiled/PreRTSPortable.h"
#include "Common/GameMemory.h"
#include "Common/CriticalSection.h"
#include "GameNetwork/udp.h"
#include "GameNetwork/NativeSocket.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <arpa/inet.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #x); std::abort(); } } while (0)
// The engine's WinMain memory setup: critical sections, then initMemoryManager
// with the production pool tables and GameDebugInit (headless::Startup).

static const UnsignedInt LOOPBACK = 0x7f000001; // host order, as the engine passes it

// A non-blocking UDP socket of the loopback's on a port of its own.
static int rawLoopbackSocket()
{
 const int fd = socket(AF_INET, SOCK_DGRAM, 0);
 sockaddr_in at = {};
 at.sin_family = AF_INET;
 at.sin_addr.s_addr = htonl(LOOPBACK);
 if (fd < 0 || bind(fd, reinterpret_cast<const sockaddr *>(&at), sizeof(at)) != 0 || fcntl(fd, F_SETFL, O_NONBLOCK) != 0)
  return -1;
 return fd;
}

static sockaddr_in boundTo(int fd)
{
 sockaddr_in at = {};
 socklen_t length = sizeof(at);
 CHECK(getsockname(fd, reinterpret_cast<sockaddr *>(&at), &length) == 0);
 return at;
}

static Int readWithin(UDP &socket, unsigned char *buffer, UnsignedInt size, sockaddr_in *from)
{
 for (int i = 0; i < 200; ++i)
 {
  const Int n = socket.Read(buffer, size, from);
  if (n != 0)
   return n;
  usleep(5000);
 }
 return 0;
}

int main()
{
 headless::Startup startup;
 startup.initMemory();
 {
  UDP a, b;
  CHECK(a.Bind(LOOPBACK, 0) == UDP::OK);
  CHECK(b.Bind("127.0.0.1", 0) == UDP::OK); // the dotted-name overload
  UnsignedInt ip = 0; UnsignedShort aPort = 0, bPort = 0;
  CHECK(a.getLocalAddr(ip, aPort) == UDP::OK && ip == LOOPBACK && aPort != 0);
  CHECK(b.getLocalAddr(ip, bPort) == UDP::OK && ip == LOOPBACK && bPort != 0 && bPort != aPort);

  // Nothing queued: the non-blocking read is 0 (WSAEWOULDBLOCK), not an error.
  unsigned char buffer[512];
  sockaddr_in from;
  b.ClearStatus();
  CHECK(b.Read(buffer, sizeof(buffer), &from) == 0);
  CHECK(b.Read(buffer, sizeof(buffer), nullptr) == 0);
  CHECK(b.GetStatus() == UDP::OK);

  const char hello[] = "generals";
  CHECK(a.Write((const unsigned char *)hello, sizeof(hello), LOOPBACK, bPort) == (Int)sizeof(hello));
  memset(&from, 0, sizeof(from));
  CHECK(readWithin(b, buffer, sizeof(buffer), &from) == (Int)sizeof(hello));
  CHECK(memcmp(buffer, hello, sizeof(hello)) == 0);
  CHECK(ntohl(from.sin_addr.s_addr) == LOOPBACK && ntohs(from.sin_port) == aPort);

  const unsigned char reply[3] = { 0, 0xff, 7 };
  CHECK(b.Write(reply, sizeof(reply), ntohl(from.sin_addr.s_addr), ntohs(from.sin_port)) == (Int)sizeof(reply));
  CHECK(readWithin(a, buffer, sizeof(buffer), nullptr) == (Int)sizeof(reply));
  CHECK(memcmp(buffer, reply, sizeof(reply)) == 0);

  // A datagram longer than the buffer: WinSock's recvfrom fails (WSAEMSGSIZE)
  // and drops it, where a BSD socket hands out its first bytes as a whole
  // one; the next datagram is read whole. With and without the sender.
  unsigned char longer[64];
  memset(longer, 0x5a, sizeof(longer));
  for (int withFrom = 0; withFrom < 2; ++withFrom)
  {
   CHECK(a.Write(longer, sizeof(longer), LOOPBACK, bPort) == (Int)sizeof(longer));
   CHECK(a.Write((const unsigned char *)hello, sizeof(hello), LOOPBACK, bPort) == (Int)sizeof(hello));
   sockaddr_in *at = withFrom ? &from : nullptr;
   Int n = 0;
   for (int i = 0; i < 200 && (n = b.Read(buffer, 16, at)) == 0; ++i)
    usleep(5000);
   CHECK(n == -1 && b.GetStatus() == UDP::UNKNOWN); // (EMSGSIZE, which GetStatus has no name for natively)
   b.ClearStatus();
   memset(buffer, 0, sizeof(buffer));
   CHECK(readWithin(b, buffer, 16, at) == (Int)sizeof(hello) && memcmp(buffer, hello, sizeof(hello)) == 0);
  }
  b.ClearStatus();

  // receiveFirst's choice (-1: no datagram, 0: no time known): a datagram
  // before none, a known time before an unknown one, the earlier of two, the
  // socket's own on a tie.
  CHECK(!NativeSocket::broadcastFirst(-1, -1));
  CHECK(!NativeSocket::broadcastFirst(5, -1) && !NativeSocket::broadcastFirst(0, -1));
  CHECK(NativeSocket::broadcastFirst(-1, 5) && NativeSocket::broadcastFirst(-1, 0));
  CHECK(!NativeSocket::broadcastFirst(5, 0) && NativeSocket::broadcastFirst(0, 5));
  CHECK(!NativeSocket::broadcastFirst(0, 0));
  CHECK(NativeSocket::broadcastFirst(6, 5) && !NativeSocket::broadcastFirst(5, 6) && !NativeSocket::broadcastFirst(5, 5));

  // The broadcast receiver's filter where the kernel has none (macOS; batch 53b): the interface it is there
  // for, and only what was sent to everybody. 0: an interface that is not known, never the one (batch 53c).
  CHECK(NativeSocket::isBroadcastFor(4, 4, INADDR_BROADCAST, 0) && NativeSocket::isBroadcastFor(4, 4, INADDR_BROADCAST, 0xC0A800FF));
  CHECK(!NativeSocket::isBroadcastFor(4, 5, INADDR_BROADCAST, 0) && !NativeSocket::isBroadcastFor(4, 0, INADDR_BROADCAST, 0));
  CHECK(!NativeSocket::isBroadcastFor(0, 4, INADDR_BROADCAST, 0xC0A800FF) && !NativeSocket::isBroadcastFor(0, 0, INADDR_BROADCAST, 0));
  CHECK(!NativeSocket::isBroadcastFor(4, 4, 0xC0A80005, 0xC0A800FF) && !NativeSocket::isBroadcastFor(4, 4, 0xC0A80005, 0));
  // The network's own broadcast address counts on its interface; another network's, or an unknown one, does not.
  CHECK(NativeSocket::isBroadcastFor(4, 4, 0xC0A800FF, 0xC0A800FF) && !NativeSocket::isBroadcastFor(4, 5, 0xC0A800FF, 0xC0A800FF));
  CHECK(!NativeSocket::isBroadcastFor(4, 4, 0xC0A801FF, 0xC0A800FF) && !NativeSocket::isBroadcastFor(4, 4, 0xC0A800FF, 0) && !NativeSocket::isBroadcastFor(4, 4, 0, 0));
  // That address: by the mask, on an interface that broadcasts; none on the loopback, a tunnel (point to point,
  // also one that claims to broadcast), without a mask, and on networks of one or two addresses.
  {
   const UnsignedInt at = 0xC0A80005, lan = IFF_UP | IFF_RUNNING | IFF_BROADCAST;
   CHECK(NativeSocket::subnetBroadcast(at, 0xffffff00, lan) == 0xC0A800FF && NativeSocket::subnetBroadcast(at, 0xffff0000, lan) == 0xC0A8FFFF);
   CHECK(NativeSocket::subnetBroadcast(at, 0xfffffffc, lan) == 0xC0A80007);
   CHECK(NativeSocket::subnetBroadcast(at, 0xfffffffe, lan) == 0 && NativeSocket::subnetBroadcast(at, 0xffffffff, lan) == 0);
   CHECK(NativeSocket::subnetBroadcast(at, 0, lan) == 0);
   CHECK(NativeSocket::subnetBroadcast(at, 0xffffff00, lan & ~IFF_BROADCAST) == 0);
   CHECK(NativeSocket::subnetBroadcast(at, 0xffffff00, lan | IFF_POINTOPOINT) == 0);
   CHECK(NativeSocket::subnetBroadcast(LOOPBACK, 0xff000000, lan | IFF_LOOPBACK) == 0);
  }
  // And the receiver itself, on the wildcard address and for the loopback interface: macOS's, which works here too.
  // What is sent to 127.0.0.1 is seen for what it is, and dropped by receiveFirst before and between what was
  // sent to everybody; the own socket's datagram is not held up by it.
  {
#ifdef __APPLE__
   const char *const loopbackName = "lo0";
#else
   const char *const loopbackName = "lo";
#endif
   const unsigned index = if_nametoindex(loopbackName);
   const int own = rawLoopbackSocket(), spare = rawLoopbackSocket(), sender = socket(AF_INET, SOCK_DGRAM, 0);
   const int on = 1;
   CHECK(index != 0 && own >= 0 && spare >= 0 && sender >= 0 && setsockopt(sender, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on)) == 0);
   const UnsignedShort port = ntohs(boundTo(spare).sin_port);	// (a port of its own: what is sent to it at 127.0.0.1 comes to the receiver too)
   close(spare);
   const NativeSocket::BroadcastReceiver receiver = NativeSocket::openWildcardReceiver(own, LOOPBACK, port);
   const int all = receiver.fd;
   CHECK(all >= 0 && receiver.interface == index && receiver.subnet == 0);
   // No interface has the address: no receiver, rather than one for every network (batch 53c).
   errno = 0;
   CHECK(NativeSocket::openWildcardReceiver(own, 0xC6336401, port).fd == -1 && errno == ENETDOWN);	// (198.51.100.1, for documentation)
   CHECK(NativeSocket::openBroadcastReceiver(own, 0xC6336401, port).fd == -1);
   // (Bound to the loopback interface: nothing of this leaves the machine.)
#ifdef __APPLE__
   CHECK(setsockopt(sender, IPPROTO_IP, IP_BOUND_IF, &index, sizeof(index)) == 0);
   const bool confined = true;
#else
   const bool confined = setsockopt(sender, SOL_SOCKET, SO_BINDTODEVICE, loopbackName, socklen_t(strlen(loopbackName) + 1)) == 0;
#endif
   sockaddr_in toUs = boundTo(all), toAll = toUs;
   toUs.sin_addr.s_addr = htonl(LOOPBACK);
   toAll.sin_addr.s_addr = htonl(INADDR_BROADCAST);
   const auto send1 = [&](const sockaddr_in &to, unsigned char byte) {
    return sendto(sender, &byte, 1, 0, reinterpret_cast<const sockaddr *>(&to), sizeof(to)) == 1;
   };
   pollfd wait = { all, POLLIN, 0 };
   CHECK(send1(toUs, 1) && poll(&wait, 1, 5000) == 1);
   NativeSocket::Arrival arrival;
   CHECK(NativeSocket::nextArrival(all, arrival) && arrival.destination == LOOPBACK && arrival.interface == index);
   CHECK(NativeSocket::receiveFirst(own, receiver, buffer, sizeof(buffer), &from) == -1 && (errno == EAGAIN || errno == EWOULDBLOCK));
   CHECK(!NativeSocket::nextArrival(all, arrival)); // (it is gone)
   CHECK(send1(toUs, 2) && send1(boundTo(own), 3) && poll(&wait, 1, 5000) == 1);
   for (int i = 0; i < 200 && !NativeSocket::nextArrival(own, arrival); ++i)
    usleep(5000);
   CHECK(NativeSocket::receiveFirst(own, receiver, buffer, sizeof(buffer), &from) == 1 && buffer[0] == 3);
   const bool heard = confined && send1(toAll, 4);
   const bool came = heard && poll(&wait, 1, 1000) == 1 && NativeSocket::nextArrival(all, arrival) && arrival.destination == INADDR_BROADCAST;
#ifdef __linux__
   CHECK(came || !confined); // (Darwin may refuse to send one there, or send a subnet's in its place)
#endif
   if (came)
   {
    CHECK(arrival.interface == index);
    CHECK(send1(toUs, 5) && send1(toAll, 6));
    usleep(50000);
    CHECK(NativeSocket::receiveFirst(own, receiver, buffer, sizeof(buffer), &from) == 1 && buffer[0] == 4);
    CHECK(NativeSocket::receiveFirst(own, receiver, buffer, sizeof(buffer), &from) == 1 && buffer[0] == 6);
    CHECK(NativeSocket::receiveFirst(own, receiver, buffer, sizeof(buffer), &from) == -1);
    printf("udp_loopback: the receiver's filter: broadcasts on %s taken, 127.0.0.1's dropped\n", loopbackName);
   }
   else
    printf("udp_loopback: no broadcast on %s here: the receiver's filter checked with 127.0.0.1's datagrams only\n", loopbackName);
   close(own);
   close(all);
   close(sender);
  }

  // A pending error of the second socket (batch 51c): an ICMP port
  // unreachable on a connected UDP socket is ECONNREFUSED, which looking at
  // the socket takes. With a datagram waiting on the first one, receiveFirst
  // returns the error at once, as one WinSock socket would, and the datagram
  // at the next call; with none, the error alike.
  for (int withDatagram = 1; withDatagram >= 0; --withDatagram)
  {
   const int own = rawLoopbackSocket(), other = rawLoopbackSocket(), closed = rawLoopbackSocket();
   NativeSocket::BroadcastReceiver second;	// (as the kernel filters it: no interface)
   second.fd = other;
   CHECK(own >= 0 && other >= 0 && closed >= 0);
   const sockaddr_in closedAt = boundTo(closed);
   close(closed); // (nothing listens there now)
   CHECK(connect(other, reinterpret_cast<const sockaddr *>(&closedAt), sizeof(closedAt)) == 0);
   CHECK(send(other, hello, sizeof(hello), 0) == (ssize_t)sizeof(hello));
   if (withDatagram)
   {
    const sockaddr_in ownAt = boundTo(own);
    UDP sender;
    CHECK(sender.Bind(LOOPBACK, 0) == UDP::OK);
    CHECK(sender.Write(reply, sizeof(reply), LOOPBACK, ntohs(ownAt.sin_port)) == (Int)sizeof(reply));
   }
#ifdef __APPLE__
   const short failed = POLLIN; // (Darwin's poll calls a socket with a pending error readable, not POLLERR)
#else
   const short failed = POLLERR;
#endif
   pollfd waits[2] = { { own, POLLIN, 0 }, { other, POLLIN, 0 } };
   for (int i = 0; i < 200; ++i)
   {
    poll(waits, 2, 5);
    if ((waits[1].revents & failed) && (!withDatagram || (waits[0].revents & POLLIN)))
     break;
   }
   CHECK((waits[1].revents & failed) && (!withDatagram || (waits[0].revents & POLLIN)));
   errno = 0;
   CHECK(NativeSocket::receiveFirst(own, second, buffer, sizeof(buffer), &from) == -1 && errno == ECONNREFUSED);
   errno = 0;
   const int next = NativeSocket::receiveFirst(own, second, buffer, sizeof(buffer), &from);
   if (withDatagram)
    CHECK(next == (int)sizeof(reply) && memcmp(buffer, reply, sizeof(reply)) == 0);
   else
    CHECK(next == -1 && (errno == EAGAIN || errno == EWOULDBLOCK));
   close(own);
   close(other);
  }

  // No address or port: refused before sending, as on Windows.
  CHECK(a.Write(reply, sizeof(reply), 0, bPort) == UDP::ADDRNOTAVAIL);
  CHECK(a.Write(reply, sizeof(reply), LOOPBACK, 0) == UDP::ADDRNOTAVAIL);

  // Socket options.
  CHECK(a.AllowBroadcasts(TRUE) == TRUE);
  CHECK(a.SetInputBuffer(65536) == TRUE && a.GetInputBuffer() >= 65536);
  CHECK(a.SetOutputBuffer(65536) == TRUE && a.GetOutputBuffer() >= 65536);

  // A port in use: Bind fails with a status that is not OK.
  UDP c;
  CHECK(c.Bind(LOOPBACK, aPort) != UDP::OK);
 }
 startup.shutdownFileSystems(); // GlobalData, which GameDebugInit created
 startup.shutdownMemory();
 return 0;
}
