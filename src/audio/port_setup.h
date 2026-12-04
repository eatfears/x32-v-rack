#pragma once
#include "signal/ports.h"
#include <string>

struct PortSetup {
    x32::Connections cables;
    bool asio = false;
    unsigned inputDevice = 0, outputDevice = 0;
    std::string inputName, outputName;
    bool connected() const { return cables.used(true) || cables.used(false); }
};
