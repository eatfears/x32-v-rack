#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#endif

#include "host_network.h"
#include <algorithm>
#include <array>
#include <cstdint>

#ifdef _WIN32
#include <winsock2.h>
#include <mstcpip.h>
#include <iphlpapi.h>
#include <memory>
#else
#include <SystemConfiguration/SystemConfiguration.h>
#include <arpa/inet.h>
#include <cstring>
#include <ifaddrs.h>
#include <net/if.h>
#include <net/if_dl.h>
#include <netinet/in.h>
#endif

namespace x32 {
namespace {
std::array<int, 4> octetsFromHost(std::uint32_t host) {
    return {{int((host >> 24) & 0xff), int((host >> 16) & 0xff), int((host >> 8) & 0xff), int(host & 0xff)}};
}
enum class Priority { none, linkLocal, local, routed, requested };
Priority priority(const in_addr& address, bool routed) {
#ifdef _WIN32
    const bool linkLocal = IN4_IS_ADDR_LINKLOCAL(&address);
#else
    const bool linkLocal = IN_LINKLOCAL(ntohl(address.s_addr));
#endif
    if (linkLocal) return Priority::linkLocal;
    return routed ? Priority::routed : Priority::local;
}

#ifdef _WIN32
std::uint32_t adapterGateway(const IP_ADAPTER_ADDRESSES& adapter) {
    for (auto* entry = adapter.FirstGatewayAddress; entry; entry = entry->Next) {
        const auto* address = entry->Address.lpSockaddr;
        if (address && address->sa_family == AF_INET)
            return ntohl(reinterpret_cast<const sockaddr_in*>(address)->sin_addr.s_addr);
    }
    return INADDR_ANY;
}
#else
struct DefaultRoute {
    char interfaceName[IF_NAMESIZE]{};
    in_addr gateway{};
};
DefaultRoute defaultRoute() {
    DefaultRoute route;
    const auto value = SCDynamicStoreCopyValue(nullptr, CFSTR("State:/Network/Global/IPv4"));
    if (!value) return route;
    if (CFGetTypeID(value) == CFDictionaryGetTypeID()) {
        const auto dictionary = static_cast<CFDictionaryRef>(value);
        auto readString = [&](CFStringRef key, char* buffer, CFIndex capacity) {
            const auto field = static_cast<CFStringRef>(CFDictionaryGetValue(dictionary, key));
            return field && CFGetTypeID(field) == CFStringGetTypeID() &&
                   CFStringGetCString(field, buffer, capacity, kCFStringEncodingUTF8);
        };
        char router[INET_ADDRSTRLEN]{};
        if (readString(kSCDynamicStorePropNetPrimaryInterface, route.interfaceName, sizeof(route.interfaceName)) &&
            readString(kSCPropNetIPv4Router, router, sizeof(router)))
            inet_pton(AF_INET, router, &route.gateway);
    }
    CFRelease(value);
    return route;
}
#endif
} // namespace

HostAddress hostNetwork(IPv4 preferred) {
    HostAddress result;
    Priority best = Priority::none;
#ifdef _WIN32
    const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER |
                        GAA_FLAG_INCLUDE_GATEWAYS;
    ULONG size = 0;
    std::unique_ptr<BYTE[]> buffer;
    IP_ADAPTER_ADDRESSES* adapters = nullptr;
    auto status = GetAdaptersAddresses(AF_INET, flags, nullptr, adapters, &size);
    while (status == ERROR_BUFFER_OVERFLOW && size) {
        buffer = std::make_unique<BYTE[]>(size);
        adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.get());
        status = GetAdaptersAddresses(AF_INET, flags, nullptr, adapters, &size);
    }
    if (status != NO_ERROR) return result;
    for (auto* adapter = adapters; adapter; adapter = adapter->Next) {
        if (adapter->OperStatus != IfOperStatusUp) continue;
        const auto gateway = adapterGateway(*adapter);
        for (auto* address = adapter->FirstUnicastAddress; address; address = address->Next) {
            if (!address->Address.lpSockaddr || address->Address.lpSockaddr->sa_family != AF_INET) continue;
            auto* in = reinterpret_cast<const sockaddr_in*>(address->Address.lpSockaddr);
            if (address->DadState != IpDadStatePreferred && address->DadState != IpDadStateDeprecated) continue;
            const auto ip = octetsFromHost(ntohl(in->sin_addr.s_addr));
            if (adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK && ip != preferred) continue;
            const auto rank = ip == preferred ? Priority::requested : priority(in->sin_addr, gateway != INADDR_ANY);
            if (rank <= best) continue;
            ULONG mask;
            if (ConvertLengthToIpv4Mask(address->OnLinkPrefixLength, &mask) != NO_ERROR) continue;
            best = rank;
            result.ip = ip;
            result.interfaceIndex = adapter->IfIndex;
            result.mask = octetsFromHost(ntohl(mask));
            result.gateway = octetsFromHost(gateway);
            result.mac = {};
            if (adapter->PhysicalAddressLength == result.mac.size())
                std::copy_n(adapter->PhysicalAddress, result.mac.size(), result.mac.begin());
        }
    }
#else
    ifaddrs* interfaces = nullptr;
    if (getifaddrs(&interfaces) != 0) return result;
    const auto route = defaultRoute();
    auto macFor = [&](const char* name) {
        std::array<int, 6> mac{};
        for (auto* it = interfaces; it; it = it->ifa_next) {
            if (it->ifa_addr && it->ifa_addr->sa_family == AF_LINK && std::strcmp(it->ifa_name, name) == 0) {
                auto* dl = reinterpret_cast<const sockaddr_dl*>(it->ifa_addr);
                if (dl->sdl_alen == mac.size())
                    std::copy_n(reinterpret_cast<const unsigned char*>(LLADDR(dl)), mac.size(), mac.begin());
                break;
            }
        }
        return mac;
    };
    for (auto* it = interfaces; it; it = it->ifa_next) {
        if (!it->ifa_addr || it->ifa_addr->sa_family != AF_INET) continue;
        if (!(it->ifa_flags & IFF_UP) || !(it->ifa_flags & IFF_RUNNING)) continue;
        auto* in = reinterpret_cast<const sockaddr_in*>(it->ifa_addr);
        const auto ip = octetsFromHost(ntohl(in->sin_addr.s_addr));
        if ((it->ifa_flags & IFF_LOOPBACK) && ip != preferred) continue;
        const bool primary = std::strcmp(it->ifa_name, route.interfaceName) == 0;
        const auto rank = ip == preferred ? Priority::requested : priority(in->sin_addr, primary);
        if (rank <= best) continue;
        best = rank;
        result.ip = ip;
        result.interfaceIndex = if_nametoindex(it->ifa_name);
        result.mac = macFor(it->ifa_name);
        std::uint32_t mask = 0;
        if (it->ifa_netmask && it->ifa_netmask->sa_family == AF_INET)
            mask = ntohl(reinterpret_cast<const sockaddr_in*>(it->ifa_netmask)->sin_addr.s_addr);
        result.mask = octetsFromHost(mask);
        result.gateway = octetsFromHost(primary ? ntohl(route.gateway.s_addr) : INADDR_ANY);
    }
    freeifaddrs(interfaces);
#endif
    return result;
}
} // namespace x32
