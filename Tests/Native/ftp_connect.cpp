// Production WWDownload FTP.cpp: Cftp::ConnectToServer's non-blocking connect
// against a local listening socket. A BSD non-blocking connect reports
// EINPROGRESS (WinSock: WSAEWOULDBLOCK); the connection must proceed to the
// server's 220 greeting rather than fail. The server listens on an ephemeral
// loopback port; ConnectToServer always dials port 21, so this executable's
// connect() redirects 127.0.0.1:21 to it and records what the real connect
// returned.
#include "WWDownload/ftp.h"
#include <arpa/inet.h>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #x); std::abort(); } } while (0)

static std::atomic<unsigned short> g_redirectPort{0};
static std::atomic<int> g_redirected{0};
static std::atomic<int> g_inProgress{0};

extern "C" int connect(int fd, const struct sockaddr* address, socklen_t length)
{
    typedef int (*Connect)(int, const struct sockaddr*, socklen_t);
    static Connect real = reinterpret_cast<Connect>(dlsym(RTLD_NEXT, "connect"));
    CHECK(real != nullptr);
    sockaddr_in target;
    if (g_redirectPort != 0 && address->sa_family == AF_INET && length >= sizeof(target)) {
        std::memcpy(&target, address, sizeof(target));
        if (ntohs(target.sin_port) == 21 && target.sin_addr.s_addr == htonl(INADDR_LOOPBACK)) {
            target.sin_port = htons(g_redirectPort);
            ++g_redirected;
            const int result = real(fd, reinterpret_cast<const sockaddr*>(&target), sizeof(target));
            if (result == -1 && errno == EINPROGRESS) ++g_inProgress;
            return result;
        }
    }
    return real(fd, address, length);
}

int main()
{
    const int listener = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(listener >= 0);
    sockaddr_in bound;
    std::memset(&bound, 0, sizeof(bound));
    bound.sin_family = AF_INET;
    bound.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bound.sin_port = 0;
    CHECK(bind(listener, reinterpret_cast<sockaddr*>(&bound), sizeof(bound)) == 0);
    CHECK(listen(listener, 1) == 0);
    socklen_t boundLength = sizeof(bound);
    CHECK(getsockname(listener, reinterpret_cast<sockaddr*>(&bound), &boundLength) == 0);
    g_redirectPort = ntohs(bound.sin_port);

    std::atomic<bool> served{false};
    std::atomic<bool> done{false};
    std::thread server([&] {
        const int client = accept(listener, nullptr, nullptr);
        CHECK(client >= 0);
        const char greeting[] = "220 native test server ready\r\n";
        CHECK(send(client, greeting, sizeof(greeting) - 1, 0) == (ssize_t)(sizeof(greeting) - 1));
        served = true;
        while (!done.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        close(client);
    });

    HRESULT result = FTP_TRYING;
    int calls = 0;
    {
        Cftp ftp;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (std::chrono::steady_clock::now() < deadline) {
            result = ftp.ConnectToServer("127.0.0.1");
            ++calls;
            if (result != FTP_TRYING) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        done = true;
        server.join();
    }
    close(listener);
    std::printf("ftp_connect: result 0x%08x after %d calls, %d redirected, %d EINPROGRESS\n",
        (unsigned)result, calls, g_redirected.load(), g_inProgress.load());
    CHECK(g_redirected == 1);
    CHECK(served.load());
    CHECK(result == FTP_SUCCEEDED);
    // Linux reports EINPROGRESS for a non-blocking TCP connect, loopback included;
    // the test covers the native error path only when it did.
    if (g_inProgress == 0) std::printf("ftp_connect: note: connect completed immediately\n");
    return 0;
}
