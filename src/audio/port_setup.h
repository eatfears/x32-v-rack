#pragma once
#include "signal/ports.h"
#include <array>
#include <string>

struct PortSetup {
    static constexpr std::array<unsigned, 6> frameOptions{64, 128, 256, 512, 1024, 2048};
    unsigned frames = 128;
    x32::Connections cables;
    bool asio = false;
    unsigned inputDevice = 0, outputDevice = 0;
    std::string inputName, outputName;
    bool connected() const { return cables.used(true) || cables.used(false); }
};
