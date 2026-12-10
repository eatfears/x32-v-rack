#pragma once
#include "signal/mixer.h"
#include "platform/host_network.h"
#include <optional>
#include <cstdint>
#include <string>

namespace x32 {
// IPv4 values are in host byte order. A zero address disables remote control.
struct NetworkRoute {
    std::uint32_t ip = 0, mask = 0, gateway = 0;
    unsigned interfaceIndex = 0;
    bool accepts(std::uint32_t peer, std::uint32_t destination, unsigned incomingInterface) const;
    bool operator!=(const NetworkRoute& other) const;
};

struct Dp48Config {
    static constexpr int groups=12, lanes=48, nameLength=8;
    std::array<std::string,groups> names{};
    std::array<int,lanes> assign{};
    std::array<int,lanes/2> link{};
    int scope=0, port=0;
    void setScope(int bits) { scope=(bits&12) ? bits|2 : bits; }
};

struct ConsoleSetup {
    Dp48Config dp48;
    int preferences = 0xaf, linkPreferences = 15;
    std::array<int,3> display{100,80,50};
    int protocol = 0, midiPort = 0, midiOptions = 1, remote = 0;
    int clockSource = 0, busPreset = 0;
    int extraPreferences = 0, midiControls = 0, preampOptions = 0, clockSeconds = 0;
    int clockOffsetMinutes = 0;
    // 1 = DHCP (auto: mirror the detected host address), 0 = static manual address.
    int dhcp = 1;
    std::array<IPv4,3> addresses{};
    // Runtime network state, excluded from settings files.
    HostAddress host{};
    bool networkLink = false;
    std::optional<std::array<int,4>> addressDraft;
    // OSC ioenable bits 0..3 also have controls in the Classic profile.
    static constexpr int midiMask = (1<<14)-1;
    int midiIoEnable() const;
    void setMidiIoEnable(int mask);
    int haFlags() const { return (preampOptions<<1) | ((preferences>>8)&1); }
    void setHaFlags(int flags) {
        preampOptions=flags>>1;
        preferences=(preferences&255) | ((flags&1)<<8);
    }
    void refreshNetwork();
    NetworkRoute networkRoute() const;
    void setDhcp(bool enabled);
    void assignAddress(std::size_t field, IPv4 address);
    // OSC colors 0-7 select the hue. Bit 3 selects the inverted variant.
    struct Strip { std::string name; int color = 0, icon = 0; };
    std::array<Strip,stripCount> strips{};
};
} // namespace x32
