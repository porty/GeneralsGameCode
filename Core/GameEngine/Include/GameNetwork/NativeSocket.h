// What WinSock does for the LAN games and BSD sockets do not (batch 49):
// native builds only, called by the native shadows of udp.cpp and
// IPEnumeration.cpp (Core/Libraries/Source/NativeShadow).
#pragma once

#ifndef _WIN32

#include <cstdint>
#include <vector>

namespace NativeSocket
{

/// A socket that receives the datagrams sent to 255.255.255.255:PORT on the
/// network of the local address IP (host byte order). A WinSock socket bound
/// to IP receives them itself; a BSD socket bound to an address receives only
/// what is sent to that address, so the LAN lobby needs this second one.
/// Other sockets may bind the same (another game, another instance): each
/// gets every broadcast. Not for sending. Non-blocking; -1: none (errno).
int openBroadcastReceiver(uint32_t ip, uint16_t port);

/// This machine's IPv4 addresses (host byte order), as WinSock's
/// gethostbyname(gethostname()) lists them: one or more per network
/// interface that is up and connected, 127.0.0.1 alone when there is none.
/// (The C library's answer to that question is the machine's name in
/// /etc/hosts: often 127.0.1.1, or nothing.)
std::vector<uint32_t> localAddresses();

} // namespace NativeSocket

#endif // !_WIN32
