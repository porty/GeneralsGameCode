/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 TheSuperHackers
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// The WinSock 1.1 names the engine's networking uses (udp, Transport,
// FirewallHelper, DownloadManager, WWDownload's FTP), over BSD sockets, for
// native (non-Windows) builds. Windows includes <winsock.h> instead.
//
// - Sockets are file descriptors: SOCKET is int, INVALID_SOCKET and
//   SOCKET_ERROR are -1, closesocket is close.
// - WSAGetLastError is errno; each WSAExxx with a POSIX counterpart is that
//   errno value, so comparisons with the result work. Codes with no errno
//   counterpart (resolver and WSAStartup codes, WSAEPROCLIM, WSAEDISCON) keep
//   their WinSock numbers, which no errno value reaches.
// - WSAStartup/WSACleanup succeed without doing anything and report the
//   requested version.
#pragma once

#ifndef _WIN32

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

typedef int SOCKET;
#ifndef INVALID_SOCKET
#define INVALID_SOCKET (-1)
#endif
#ifndef SOCKET_ERROR
#define SOCKET_ERROR (-1)
#endif
typedef struct hostent HOSTENT;
typedef struct hostent *LPHOSTENT;
typedef struct sockaddr SOCKADDR;
typedef struct sockaddr_in SOCKADDR_IN;
typedef struct in_addr IN_ADDR;

// The GameSpy SDK's gsplatformsocket.h defines closesocket as close and
// ioctlsocket as ioctl on Unix. Where it comes first, these definitions would
// instead define close() (calling itself, and with C linkage taking the C
// library's place in the whole program) and an ioctl() overload; its macros
// already make the right calls, so the functions are only defined without them.
#ifndef closesocket
inline int closesocket(SOCKET s) { return close(s); }
#endif

#ifndef ioctlsocket
// FIONBIO is the only command the engine sends: nonzero *argp makes the socket
// non-blocking. Any other command fails with EINVAL.
inline int ioctlsocket(SOCKET s, long command, unsigned long *argp)
{
	if (command != (long)FIONBIO)
	{
		errno = EINVAL;
		return SOCKET_ERROR;
	}
	const int flags = fcntl(s, F_GETFL, 0);
	if (flags < 0)
		return SOCKET_ERROR;
	const int wanted = *argp ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK);
	return fcntl(s, F_SETFL, wanted) < 0 ? SOCKET_ERROR : 0;
}
#endif

inline int WSAGetLastError() { return errno; }
inline void WSASetLastError(int error) { errno = error; }

typedef unsigned short WORD;
#ifndef MAKEWORD
#define MAKEWORD(low, high) ((WORD)(((unsigned char)(low)) | ((WORD)((unsigned char)(high))) << 8))
#endif
#ifndef LOBYTE
#define LOBYTE(w) ((unsigned char)((w) & 0xff))
#endif
#ifndef HIBYTE
#define HIBYTE(w) ((unsigned char)(((w) >> 8) & 0xff))
#endif

struct WSADATA
{
	WORD wVersion;
	WORD wHighVersion;
	char szDescription[257];
	char szSystemStatus[129];
	unsigned short iMaxSockets;
	unsigned short iMaxUdpDg;
	char *lpVendorInfo;
};
typedef WSADATA *LPWSADATA;

inline int WSAStartup(WORD version, WSADATA *data)
{
	if (data != nullptr)
	{
		*data = WSADATA();
		data->wVersion = version;
		data->wHighVersion = version;
	}
	return 0;
}
inline int WSACleanup() { return 0; }

// Error codes. WinSock numbers where POSIX has no counterpart.
#define WSABASEERR 10000
#define WSAEINTR EINTR
#define WSAEBADF EBADF
#define WSAEACCES EACCES
#define WSAEFAULT EFAULT
#define WSAEINVAL EINVAL
#define WSAEMFILE EMFILE
#define WSAEWOULDBLOCK EWOULDBLOCK
#define WSAEINPROGRESS EINPROGRESS
#define WSAEALREADY EALREADY
#define WSAENOTSOCK ENOTSOCK
#define WSAEDESTADDRREQ EDESTADDRREQ
#define WSAEMSGSIZE EMSGSIZE
#define WSAEPROTOTYPE EPROTOTYPE
#define WSAENOPROTOOPT ENOPROTOOPT
#define WSAEPROTONOSUPPORT EPROTONOSUPPORT
#define WSAESOCKTNOSUPPORT ESOCKTNOSUPPORT
#define WSAEOPNOTSUPP EOPNOTSUPP
#define WSAEPFNOSUPPORT EPFNOSUPPORT
#define WSAEAFNOSUPPORT EAFNOSUPPORT
#define WSAEADDRINUSE EADDRINUSE
#define WSAEADDRNOTAVAIL EADDRNOTAVAIL
#define WSAENETDOWN ENETDOWN
#define WSAENETUNREACH ENETUNREACH
#define WSAENETRESET ENETRESET
#define WSAECONNABORTED ECONNABORTED
#define WSAECONNRESET ECONNRESET
#define WSAENOBUFS ENOBUFS
#define WSAEISCONN EISCONN
#define WSAENOTCONN ENOTCONN
#define WSAESHUTDOWN ESHUTDOWN
#define WSAETOOMANYREFS ETOOMANYREFS
#define WSAETIMEDOUT ETIMEDOUT
#define WSAECONNREFUSED ECONNREFUSED
#define WSAELOOP ELOOP
#define WSAENAMETOOLONG ENAMETOOLONG
#define WSAEHOSTDOWN EHOSTDOWN
#define WSAEHOSTUNREACH EHOSTUNREACH
#define WSAENOTEMPTY ENOTEMPTY
#define WSAEUSERS EUSERS
#define WSAEDQUOT EDQUOT
#define WSAESTALE ESTALE
#define WSAEREMOTE EREMOTE
#define WSAEPROCLIM 10067
#define WSAEDISCON 10101
#define WSASYSNOTREADY 10091
#define WSAVERNOTSUPPORTED 10092
#define WSANOTINITIALISED 10093
#define WSAHOST_NOT_FOUND 11001
#define WSATRY_AGAIN 11002
#define WSANO_RECOVERY 11003
#define WSANO_DATA 11004

#endif // !_WIN32
