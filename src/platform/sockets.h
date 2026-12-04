#pragma once
#ifdef _WIN32
#include <winsock2.h>
using SocketLength = int;
#else
#include "native.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
using SOCKET = int;
using SocketLength = socklen_t;
constexpr int INVALID_SOCKET = -1, SOCKET_ERROR = -1, FD_READ = 1, SIO_ROUTING_INTERFACE_QUERY = 1;
struct WSADATA {};
inline int MAKEWORD(int, int) { return 0; }
inline int WSAStartup(int, WSADATA *) { return 0; }
inline void WSACleanup() {}
inline int closesocket(int fd) { return close(fd); }
inline int WSAAsyncSelect(int fd, HWND, UINT, int) {
    return fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
}
inline int WSAIoctl(int, int, void *input, DWORD, void *output, DWORD, DWORD *bytes, void *, void *) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return -1;
    auto address = static_cast<sockaddr_in *>(input);
    socklen_t n = sizeof(sockaddr_in);
    int ok = connect(fd, reinterpret_cast<sockaddr *>(address), n);
    if (!ok)
        ok = getsockname(fd, static_cast<sockaddr *>(output), &n);
    close(fd);
    *bytes = n;
    return ok;
}
#endif
