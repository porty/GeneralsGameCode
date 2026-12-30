// Production udp.cpp natively over Utility/socket_compat.h: two sockets on the
// loopback interface, datagrams both ways, the non-blocking empty read, the
// WinSock-style status codes and the socket options; a datagram longer than the
// buffer, an error as in WinSock, and receiveFirst's order of two sockets'
// datagrams (GameNetwork/NativeSocket.h, batch 51b), and a pending error of
// either before the other's datagram (batch 51c).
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

  // A pending error of the second socket (batch 51c): an ICMP port
  // unreachable on a connected UDP socket is ECONNREFUSED, which looking at
  // the socket takes. With a datagram waiting on the first one, receiveFirst
  // returns the error at once, as one WinSock socket would, and the datagram
  // at the next call; with none, the error alike.
  for (int withDatagram = 1; withDatagram >= 0; --withDatagram)
  {
   const int own = rawLoopbackSocket(), other = rawLoopbackSocket(), closed = rawLoopbackSocket();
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
   CHECK(NativeSocket::receiveFirst(own, other, buffer, sizeof(buffer), &from) == -1 && errno == ECONNREFUSED);
   errno = 0;
   const int next = NativeSocket::receiveFirst(own, other, buffer, sizeof(buffer), &from);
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
