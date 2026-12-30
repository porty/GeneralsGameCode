// The LAN lobby's broadcast receiver alone (GameNetwork/NativeSocket.cpp;
// batch 53c), for broadcast_receiver.py, which sends to it on two networks:
//
//   native_broadcast_receiver_test kernel|wildcard IP PORT
//
// opens the two sockets of a lobby on IP: Linux's receiver ("kernel") or the one
// macOS needs ("wildcard"), prints "open INTERFACE SUBNET" ("closed ERRNO": no
// receiver), and for each line on its input what receiveFirst returns until
// nothing is left, the datagrams' texts with blanks between them.
#include "GameNetwork/NativeSocket.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

int main(int argc, char **argv)
{
	if (argc != 4)
		return 2;
	const uint32_t ip = ntohl(inet_addr(argv[2]));
	const uint16_t port = uint16_t(std::atoi(argv[3]));
	const int own = socket(AF_INET, SOCK_DGRAM, 0);
	const int on = 1;
	setsockopt(own, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
	sockaddr_in at = {};
	at.sin_family = AF_INET;
	at.sin_addr.s_addr = htonl(ip);
	at.sin_port = htons(port);
	fcntl(own, F_SETFL, O_NONBLOCK);
	bind(own, reinterpret_cast<const sockaddr *>(&at), sizeof(at));	// (fails for an address that is gone: the receiver's case)
	const NativeSocket::BroadcastReceiver receiver = std::strcmp(argv[1], "wildcard") == 0 ? NativeSocket::openWildcardReceiver(own, ip, port)
		: NativeSocket::openBroadcastReceiver(own, ip, port);
	if (receiver.fd < 0)
		std::printf("closed %s\n", errno == ENETDOWN ? "ENETDOWN" : std::strerror(errno));
	else
		std::printf("open %u %08x\n", receiver.interface, receiver.subnet);
	std::fflush(stdout);
	char line[64];
	while (std::fgets(line, sizeof(line), stdin))
	{
		char data[64];
		int n;
		while ((n = NativeSocket::receiveFirst(own, receiver, data, sizeof(data), nullptr)) > 0)
			std::printf("%.*s ", n, data);
		std::printf("%s\n", errno == EAGAIN || errno == EWOULDBLOCK ? "." : std::strerror(errno));
		std::fflush(stdout);
	}
	return 0;
}
