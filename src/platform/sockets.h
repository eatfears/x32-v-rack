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
constexpr int INVALID_SOCKET = -1, SOCKET_ERROR = -1, FD_READ = 1;
struct WSADATA {};
inline int MAKEWORD(int, int) { return 0; }
inline int WSAStartup(int, WSADATA *) { return 0; }
inline void WSACleanup() {}
inline int closesocket(int fd) { return close(fd); }
inline int WSAAsyncSelect(int fd, HWND, UINT, int) {
    return fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
}
#endif
