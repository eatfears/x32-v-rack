#include "setup.h"
#include <tuple>

namespace x32 {
namespace {
std::uint32_t addressValue(const IPv4& address) {
    std::uint32_t value = 0;
    for (auto octet : address) value = (value << 8) | static_cast<unsigned>(octet);
    return value;
}
}

int ConsoleSetup::midiIoEnable() const {
    return midiControls | (midiOptions&3) | ((midiOptions&24)>>1);
}

void ConsoleSetup::setMidiIoEnable(int mask) {
    midiControls=mask & (midiMask & ~15);
    midiOptions=(midiOptions&4) | (mask&3) | ((mask&12)<<1);
}

NetworkRoute ConsoleSetup::networkRoute() const {
    if (!networkLink || !host.interfaceIndex || addresses[0] != host.ip) return {};
    const auto ip = addressValue(addresses[0]);
    const auto mask = addressValue(addresses[1]);
    const auto hostBits = ~mask;
    if (!ip || !mask || (hostBits & (hostBits + 1))) return {};
    // Both endpoints of a /31 and the single address of a /32 are usable.
    if (hostBits > 1 && ((ip & hostBits) == 0 || (ip & hostBits) == hostBits)) return {};
    auto gateway = addressValue(addresses[2]);
    if (addresses[2] != host.gateway || (gateway & mask) != (ip & mask)) gateway = 0;
    return {ip, mask, gateway, host.interfaceIndex};
}

bool NetworkRoute::accepts(std::uint32_t peer, std::uint32_t destination, unsigned incomingInterface) const {
    if (!ip || ((peer & mask) != (ip & mask) && !gateway)) return false;
    if (destination == ip) return true;
    return incomingInterface == interfaceIndex && (destination == UINT32_MAX || destination == (ip | ~mask));
}

bool NetworkRoute::operator!=(const NetworkRoute& other) const {
    return std::tie(ip, mask, gateway, interfaceIndex) != std::tie(other.ip, other.mask, other.gateway, other.interfaceIndex);
}

void ConsoleSetup::refreshNetwork() {
    host = hostNetwork(dhcp ? IPv4{} : addresses[0]);
    if (dhcp) {
        addresses = {};
        if (networkLink) addresses = {host.ip, host.mask, host.gateway};
    }
}

void ConsoleSetup::setDhcp(bool enabled) {
    dhcp = enabled;
    addressDraft.reset();
    refreshNetwork();
}

void ConsoleSetup::assignAddress(std::size_t field, IPv4 address) {
    addresses.at(field) = address;
    setDhcp(false);
}
} // namespace x32
