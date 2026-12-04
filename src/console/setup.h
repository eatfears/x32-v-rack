#pragma once
#include "signal/mixer.h"
#include <string>

namespace x32 {
struct ConsoleSetup {
    int preferences = 0xaf, linkPreferences = 15;
    std::array<int,3> display{100,80,50};
    int protocol = 0, midiPort = 0, midiOptions = 1, remote = 0;
    int clockSource = 0, busPreset = 0;
    int clockOffsetMinutes = 0;
    std::array<std::array<int,4>,3> addresses{{{192,168,0,64},{255,255,255,0},{192,168,0,1}}};
    // OSC colors 0-7 select the hue. Bit 3 selects the inverted variant.
    struct Strip { std::string name; int color = 0, icon = 0; };
    std::array<Strip,stripCount> strips{};
};
} // namespace x32
