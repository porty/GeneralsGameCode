// Production udp.cpp natively over Utility/socket_compat.h: two sockets on the
// loopback interface, datagrams both ways, the non-blocking empty read, the
// WinSock-style status codes and the socket options.
#include "Utility/compat.h"
#include "Precompiled/BasePrecomp.h"
#include "Precompiled/PreRTSPortable.h"
#include "Common/GameMemory.h"
#include "Common/CriticalSection.h"
#include "GameNetwork/udp.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #x); std::abort(); } } while (0)
SubsystemInterfaceList *TheSubsystemList = nullptr;
CriticalSection poolLock, dmaLock, asciiLock, unicodeLock;
CriticalSection *TheMemoryPoolCriticalSection = &poolLock;
CriticalSection *TheDmaCriticalSection = &dmaLock;
CriticalSection *TheAsciiStringCriticalSection = &asciiLock;
CriticalSection *TheUnicodeStringCriticalSection = &unicodeLock;
#ifdef ALLOW_DEBUG_UTILS
DEBUG_EXTERN_C void GameDebugInit(int flags)
{
 if (DebugGetFlags() == 0) DebugInit(flags);
}
#endif
#ifndef DISABLE_GAMEMEMORY
void userMemoryAdjustPoolSize(const char *, Int&, Int&) {}
void userMemoryManagerGetDmaParms(Int *count, const PoolInitRec **params)
{ *count = 0; *params = nullptr; }
void userMemoryManagerInitPools() {}
#endif

static const UnsignedInt LOOPBACK = 0x7f000001; // host order, as the engine passes it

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
 initMemoryManager();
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
 shutdownMemoryManager();
 return 0;
}
