#pragma once
#include <array>

namespace x32 {
using IPv4 = std::array<int, 4>;
// Prefer the requested local address, otherwise select the primary external
// interface. An empty result means no active IPv4 interface is available.
struct HostAddress {
    IPv4 ip{}, mask{}, gateway{};
    std::array<int, 6> mac{};
    unsigned interfaceIndex = 0;
};
HostAddress hostNetwork(IPv4 preferred = {});
} // namespace x32
