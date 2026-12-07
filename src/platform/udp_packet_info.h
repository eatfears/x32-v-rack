#pragma once
#include "sockets.h"
#ifdef _WIN32
#include <mswsock.h>
#include <ws2tcpip.h>
#endif

// A wildcard UDP socket receives both unicast and broadcast discovery. Keep
// the destination and incoming interface so the console can enforce its route.
class UdpPacketInfo {
public:
    bool enablePacketInfo(SOCKET socket) {
        int enabled = 1;
#ifdef _WIN32
        GUID id = WSAID_WSARECVMSG;
        DWORD bytes = 0;
        if (WSAIoctl(socket, SIO_GET_EXTENSION_FUNCTION_POINTER, &id, sizeof(id),
                     &receiveMessage, sizeof(receiveMessage), &bytes, nullptr, nullptr) == SOCKET_ERROR) return false;
#endif
        return setsockopt(socket, IPPROTO_IP, IP_PKTINFO, reinterpret_cast<const char*>(&enabled), sizeof(enabled)) == 0;
    }

    int receive(SOCKET socket, char* buffer, int capacity, sockaddr_in& peer,
                in_addr& destination, unsigned& interfaceIndex) const {
        Message packet(buffer, capacity, peer);
        auto& message = packet.header;
#ifdef _WIN32
        DWORD received = 0;
        if (receiveMessage(socket, &message, &received, nullptr, nullptr) == SOCKET_ERROR) return SOCKET_ERROR;
        for (auto* item = WSA_CMSG_FIRSTHDR(&message); item; item = WSA_CMSG_NXTHDR(&message, item)) {
            if (item->cmsg_level != IPPROTO_IP || item->cmsg_type != IP_PKTINFO) continue;
            const auto* info = reinterpret_cast<const IN_PKTINFO*>(WSA_CMSG_DATA(item));
#else
        const auto received = recvmsg(socket, &message, 0);
        if (received < 0) return SOCKET_ERROR;
        if (message.msg_flags & MSG_TRUNC) return 0;
        for (auto* item = CMSG_FIRSTHDR(&message); item; item = CMSG_NXTHDR(&message, item)) {
            if (item->cmsg_level != IPPROTO_IP || item->cmsg_type != IP_PKTINFO) continue;
            const auto* info = reinterpret_cast<const in_pktinfo*>(CMSG_DATA(item));
#endif
            destination = info->ipi_addr;
            interfaceIndex = info->ipi_ifindex;
            return static_cast<int>(received);
        }
        return 0;
    }

    static int send(SOCKET socket, const char* buffer, int size, sockaddr_in peer, in_addr source) {
        Message packet(const_cast<char*>(buffer), size, peer);
#ifdef _WIN32
        auto* item = WSA_CMSG_FIRSTHDR(&packet.header);
        item->cmsg_len = WSA_CMSG_LEN(sizeof(IN_PKTINFO));
        auto* info = reinterpret_cast<IN_PKTINFO*>(WSA_CMSG_DATA(item));
        info->ipi_addr = source;
#else
        auto* item = CMSG_FIRSTHDR(&packet.header);
        item->cmsg_len = CMSG_LEN(sizeof(in_pktinfo));
        auto* info = reinterpret_cast<in_pktinfo*>(CMSG_DATA(item));
        info->ipi_spec_dst = source;
#endif
        item->cmsg_type = IP_PKTINFO;
        item->cmsg_level = IPPROTO_IP;
#ifdef _WIN32
        DWORD sent = 0;
        if (WSASendMsg(socket, &packet.header, 0, &sent, nullptr, nullptr) == SOCKET_ERROR) return SOCKET_ERROR;
        return static_cast<int>(sent);
#else
        return static_cast<int>(sendmsg(socket, &packet.header, 0));
#endif
    }
private:
    struct Message {
#ifdef _WIN32
        WSAMSG header{};
        WSABUF data;
        alignas(WSACMSGHDR) char control[WSA_CMSG_SPACE(sizeof(IN_PKTINFO))]{};
        Message(char* buffer, int size, sockaddr_in& peer) : data{static_cast<ULONG>(size), buffer} {
            header.name = reinterpret_cast<sockaddr*>(&peer);
            header.namelen = sizeof(peer);
            header.lpBuffers = &data;
            header.dwBufferCount = 1;
            header.Control = {sizeof(control), control};
        }
#else
        msghdr header{};
        iovec data;
        alignas(cmsghdr) char control[CMSG_SPACE(sizeof(in_pktinfo))]{};
        Message(char* buffer, int size, sockaddr_in& peer) : data{buffer, static_cast<size_t>(size)} {
            header.msg_name = &peer;
            header.msg_namelen = sizeof(peer);
            header.msg_iov = &data;
            header.msg_iovlen = 1;
            header.msg_control = control;
            header.msg_controllen = sizeof(control);
        }
#endif
    };
#ifdef _WIN32
    LPFN_WSARECVMSG receiveMessage = nullptr;
#endif
};
